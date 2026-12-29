#include "World.h"
#include "WinCompat.h"
#include "LuaUtil.h"
#include "MiniWindow.h"
#include "Notepad.h"
#include "Plugin.h"

#include <QDateTime>
#include <QDir>
#include <QSettings>
#include <QFile>
#include <QFileInfo>
#include <QLocale>
#include <QSaveFile>
#include <QXmlStreamWriter>
#include <QXmlStreamReader>
#include <algorithm>
#include <ctime>

using namespace TelnetCode;

World::World(QObject *parent) : QObject(parent), m_worldScript(std::make_unique<Plugin>(this, true))
{
    // MUSHclient's default custom colours, until the world file says otherwise
    static const QRgb custom[16] = {qRgb(255, 128, 128), qRgb(255, 255, 128), qRgb(128, 255, 128), qRgb(128, 255, 255),
        qRgb(0, 128, 255), qRgb(255, 128, 192), qRgb(255, 0, 0), qRgb(0, 128, 192), qRgb(255, 0, 255), qRgb(128, 64, 64),
        qRgb(255, 128, 64), qRgb(0, 128, 128), qRgb(0, 64, 128), qRgb(255, 0, 128), qRgb(0, 128, 0), qRgb(0, 0, 255)};
    for (int i = 0; i < 16; ++i) { customText[i] = QColor(custom[i]); customBack[i] = Qt::black; }
    connect(&m_telnet, &Telnet::text, this, &World::onText);
    connect(&m_telnet, &Telnet::negotiation, this, &World::onNegotiation);
    connect(&m_telnet, &Telnet::subnegotiation, this, &World::onSubnegotiation);
    connect(&m_telnet, &Telnet::packet, this, [this](const QByteArray &raw) {
        callAll("OnPluginPacketReceived", {raw});
    });
    connect(&m_telnet, &Telnet::progress, this, &World::warn);
    connect(&m_telnet, &Telnet::failed, this, [this](const QString &why) { error("Connection failed: " + why); });
    connect(&m_telnet, &Telnet::connected, this, [this] {
        m_serverEcho = false;
        m_agreedDo.clear();
        m_agreedWill.clear();
        m_ansi.reset();
        warn(QString("Connected to %1:%2").arg(host).arg(port));
        autoLog();   // before logging in, as MUSHclient
        autoLogin();
        // timers start counting from the connection (MUSHclient's ResetAllTimers)
        const qint64 now = QDateTime::currentMSecsSinceEpoch();
        for (Timer &t : m_worldScript->timers) t.reset(now);
        for (auto &p : m_plugins) for (Timer &t : p->timers) t.reset(now);
        emit connectionChanged(true);
        callAll("OnPluginConnect", {});
    });
    connect(&m_telnet, &Telnet::disconnected, this, [this] {
        if (m_serverEcho) { m_serverEcho = false; emit serverEcho(false); }
        discardQueue();
        warn("Disconnected");
        emit connectionChanged(false);
        callAll("OnPluginDisconnect", {});
    });
    connect(&m_timerTick, &QTimer::timeout, this, qOverload<>(&World::checkTimers));
    m_timerTick.start(100);
    connect(&m_queueTimer, &QTimer::timeout, this, [this] {   // the command queue: one line per speed walk delay
        if (m_queue.empty() || !isConnected()) { discardQueue(); return; }
        const Queued q = m_queue.front();
        m_queue.pop_front();
        sendNow(q.line, q.echo);
        if (m_queue.empty()) m_queueTimer.stop();
        else m_queueTimer.setInterval(qMax(1, speedWalkDelay()));
    });
    connect(&m_pluginTick, &QTimer::timeout, this, [this] { callAll("OnPluginTick", {}); });
    m_pluginTick.start(40);
}

World::~World()
{
    // Members go in reverse order, so the plugins are gone before m_telnet, whose socket then
    // still emits disconnected(): its handler would call into freed Lua states (crashed on Linux)
    QObject::disconnect(&m_telnet, nullptr, this, nullptr);
}

// ---------------------------------------------------------------- miniwindows

MiniWindow *World::window(const QString &name) const
{
    const auto it = miniWindows.find(name);
    return it == miniWindows.end() ? nullptr : it->second.get();
}

// MUSHclient's SortWindows: by Z-order, then by name.
std::vector<std::pair<QString, MiniWindow *>> World::windowsInZOrder() const
{
    std::vector<std::pair<QString, MiniWindow *>> v;
    for (const auto &[name, w] : miniWindows) v.emplace_back(name, w.get());
    std::stable_sort(v.begin(), v.end(), [](const auto &a, const auto &b) { return a.second->zOrder < b.second->zOrder; });
    return v;
}

void World::callHotspot(const QString &pluginId, const QString &function, long flags, const QString &hotspotId)
{
    if (function.isEmpty()) return;
    Plugin *p = plugin(pluginId);
    if (!p || (!p->isWorldScript && !p->enabled)) return;
    p->call(function, {double(flags), hotspotId.toUtf8()});
}

bool World::connectToMud()
{
    if (offline) { warn("Offline (--offline): not connecting"); return false; }
    if (!m_telnet.isIdle()) return false;   // a second Connect() must not restart the first
    m_telnet.connectTo(host, port);
    return true;
}

// ---------------------------------------------------------------- world file

const QStringList &World::keypadKeys()
{
    static const QStringList keys = [] {
        QStringList k{"0", "1", "2", "3", "4", "5", "6", "7", "8", "9", ".", "/", "*", "-", "+"};
        for (int i = 0; i < 15; ++i) k << "Ctrl+" + k[i];
        return k;
    }();
    return keys;
}

// Named macros MUSHclient fires with keys (its accelerator table: ID_GAME_LOOK Ctrl+L, ...); the other
// named ones (east, down, say, who, ...) have no key there and are kept unused
static const QList<QPair<QString, QString>> kNamedMacroKeys = {
    {"look", "Ctrl+L"}, {"take", "Ctrl+T"}, {"whisper", "Ctrl+W"}, {"north", "Shift+Ctrl+N"},
    {"south", "Shift+Ctrl+S"}, {"up", "Shift+Ctrl+U"}, {"west", "Shift+Ctrl+W"}, {"quit", "Shift+Ctrl+Q"}};

// As MUSHclient's Configure > Macros (its MacroF2 ... commands); Ctrl+F4 is its own key (close the window).
// F1, Shift+F1, Ctrl+F1, F6 and Ctrl+F6 came in its 3.44 (Fiendish's fork, prefspropertypages.cpp); there F1 is a macro
// only with "F1 for macros" on (else help): Murmur has no F1 help, so they are always macros (27 Dec, Arch: no F6)
const QStringList &World::macroKeys()
{
    static const QStringList keys = [] {
        QStringList k;
        for (int f = 1; f <= 12; ++f) k << QString("F%1").arg(f);
        for (int f = 1; f <= 12; ++f) k << QString("F%1+Shift").arg(f);
        for (int f : {1, 2, 3, 5, 6, 7, 8, 9, 10, 11, 12}) k << QString("F%1+Ctrl").arg(f);
        for (const auto &named : kNamedMacroKeys) k << named.first;
        return k;
    }();
    return keys;
}

QString World::macroAccelerator(const QString &name)
{
    for (const auto &named : kNamedMacroKeys)
        if (named.first == name) return named.second;
    const QStringList parts = name.split('+');
    return parts.size() == 2 ? parts[1] + "+" + parts[0] : name;
}

QList<World::WorldKey> World::worldKeys() const
{
    QList<WorldKey> out;
    if (keypadOn())
        for (const QString &key : keypadKeys())
            if (!keypad.value(key).isEmpty()) out.append({keypadAccelerator(key), keypad.value(key), 10});
    for (const Macro &m : macros)
        if (macroKeys().contains(m.name) && !m.send.isEmpty())
            out.append({macroAccelerator(m.name), m.send, m.type == "replace" ? 1 : m.type == "insert" ? -1 : 10});
    return out;
}

// MUSHclient keypad key names ("8", "Ctrl+.", "Ctrl++") as Accelerator names ("Numpad8", "Ctrl+Decimal", "Ctrl+Add")
QString World::keypadAccelerator(QString name)
{
    const bool ctrl = name.startsWith("Ctrl+");
    if (ctrl) name = name.mid(5);
    static const QMap<QString, QString> signs{{".", "Decimal"}, {"/", "Divide"}, {"*", "Multiply"}, {"-", "Subtract"}, {"+", "Add"}};
    return (ctrl ? "Ctrl+" : "") + signs.value(name, "Numpad" + name);
}

// Reads the <world> element of a MUSHclient world file (.mcl), its keypad, and its own aliases, triggers,
// timers and variables (into the world script, as ImportXML). Plugins are not loaded from it.
bool World::loadWorldFile(const QString &path, QString *error)
{
    QFile f(path);
    if (!f.open(QIODevice::ReadOnly)) {
        *error = "cannot open " + path;
        return false;
    }
    worldFile = QFileInfo(path).absoluteFilePath();
    const QByteArray data = f.readAll();
    QXmlStreamReader xml(Plugin::lenientXml(data));
    bool inColours = false;   // <colours>: its <ansi> has the ANSI palette (<printing> has an <ansi> too)
    int ansiOffset = 0;       // in <normal> 0, in <bold> 8
    while (!xml.atEnd()) {
        xml.readNext();
        if (xml.isEndElement() && xml.name() == u"colours") inColours = false;
        if (!xml.isStartElement()) continue;
        if (xml.name() == u"colours") inColours = true;
        else if (inColours && (xml.name() == u"normal" || xml.name() == u"bold")) ansiOffset = xml.name() == u"bold" ? 8 : 0;
        else if (xml.name() == u"world") {
            const QXmlStreamAttributes a = xml.attributes();
            for (const QXmlStreamAttribute &attr : a) options[attr.name().toString()] = attr.value().toString();
            worldId = a.value("id").toString();
            worldName = a.value("name").toString();
            host = a.value("site").toString();
            port = quint16(a.value("port").toUInt());
            if (a.hasAttribute("display_my_input")) echoInput = a.value("display_my_input").toString() == "y";
        } else if (xml.name() == u"connect_text") {
            connectText = xml.readElementText();
        } else if (xml.name() == u"keypad") {   // <key name="8"><send>north</send></key>; empty ones too
            while (xml.readNextStartElement()) {
                const QString name = xml.attributes().value("name").toString();
                QString send;
                while (xml.readNextStartElement())
                    if (xml.name() == u"send") send = xml.readElementText();
                    else xml.skipCurrentElement();
                keypad[name] = send;
            }
        } else if (xml.name() == u"macros") {   // <macro name="F2" type="send_now"><send>...</send></macro>
            while (xml.readNextStartElement()) {
                Macro m{xml.attributes().value("name").toString(), xml.attributes().value("type").toString(), QString()};
                while (xml.readNextStartElement())
                    if (xml.name() == u"send") m.send = xml.readElementText();
                    else xml.skipCurrentElement();
                macros.append(m);
            }
        } else if (xml.name() == u"include") {
            const QXmlStreamAttributes a = xml.attributes();
            if (a.value("plugin").toString() == "y") worldPlugins << a.value("name").toString();
        } else if (xml.name() == u"colour" && xml.attributes().hasAttribute("seq")) {
            const QXmlStreamAttributes a = xml.attributes();   // <custom><colour seq="1" text= back= />
            const int seq = a.value("seq").toInt();
            if (inColours && a.hasAttribute("rgb")) {          // <ansi><normal><colour seq="1" rgb="black" />
                const QColor c = LuaUtil::parseColour(a.value("rgb").toString());
                if (seq >= 1 && seq <= 8 && c.isValid()) AnsiParser::setPaletteColour(seq - 1 + ansiOffset, c);
            } else if (seq >= 1 && seq <= 16) {
                if (a.hasAttribute("text")) customText[seq - 1] = QColor::fromString(a.value("text").toString());
                if (a.hasAttribute("back")) customBack[seq - 1] = QColor::fromString(a.value("back").toString());
            }
        }
    }
    if (xml.hasError()) {
        *error = QString("%1 line %2: %3").arg(path).arg(xml.lineNumber()).arg(xml.errorString());
        return false;
    }
    m_worldScript->importXml(data);   // the world's own aliases, triggers, timers and variables
    m_savedWorldItems = worldItems();
    m_savedSettings = worldSettings();
    return true;
}

// As MUSHclient: method 1 sends "connect name password", method 2 the name then the
// password (never echoed); then the connect text with %name% / %password% filled in.
QString World::loginPassword() const
{
    const QString stored = options.value("password");
    return options.value("password_base64") == "y" ? QString::fromUtf8(QByteArray::fromBase64(stored.toLatin1())) : stored;
}

void World::setLogin(const QString &name, const QString &password, int method, const QString &text)
{
    options["player"] = name;
    options["password"] = QString::fromLatin1(password.toUtf8().toBase64());
    options["password_base64"] = "y";
    options["connect_method"] = QString::number(method);
    connectText = text;
}

void World::autoLogin()
{
    const QString player = loginName(), password = loginPassword();
    const int connectMethod = options.value("connect_method").toInt();
    if (connectMethod == 1 && !password.isEmpty())
        send(QString("connect %1 %2").arg(player, password).toUtf8(), false);
    else if (connectMethod == 2 && !player.isEmpty()) {
        send(player.toUtf8(), true);
        if (!password.isEmpty()) send(password.toUtf8(), false);
    }
    if (!connectText.isEmpty()) {
        QString text = connectText;
        text.replace("%name%", player).replace("%password%", password);
        send(text.toUtf8(), false);
    }
}

// ---------------------------------------------------------------- plugins

bool World::loadPlugin(const QString &pathAsGiven)
{
    const QString path = onDisk(pathAsGiven);   // world files list plugins in Windows' any-case names
    const QString fileName = QFileInfo(path).fileName();
    // [plugins] skip (Windows-only plugins): an inert, disabled placeholder, so plugins that
    // require it (aard_requirements) see it installed and stay quiet; nothing in it runs
    if (skipPlugins.contains(fileName, Qt::CaseInsensitive)) {
        auto stub = std::make_unique<Plugin>(this, false);
        if (stub->loadHeader(path) && !plugin(stub->id)) {
            m_plugins.push_back(std::move(stub));
            pluginListChanged();
            return true;
        }
        return false;
    }
    auto p = std::make_unique<Plugin>(this, false);
    QString err;
    m_loading = p.get();           // it can already see itself (GetPluginInfo) while loading
    const bool ok = p->load(path, &err);
    m_loading = nullptr;
    if (!ok) {
        error("Plugin load failed: " + QFileInfo(path).fileName() + "\n" + err);
        return false;
    }
    if (plugin(p->id)) {
        error(QString("Plugin %1 (%2) is already installed").arg(p->name, p->id));
        return false;
    }
    Plugin *raw = p.get();
    m_plugins.push_back(std::move(p));
    raw->call("OnPluginInstall");
    pluginListChanged();
    return true;
}

void World::shutdown()
{
    m_timerTick.stop();
    m_pluginTick.stop();
    saveAllState();
    for (auto &p : m_plugins) p->call("OnPluginClose");
}

void World::saveAllState()
{
    saveWorldFile();
    for (auto &p : m_plugins)
        if (p->saveState) p->saveStateNow();
}

// ---------------------------------------------------------------- saving the world's own items

// A world file item as MUSHclient writes it: the attributes it was read with (Murmur keeps the ones
// it does not use, such as a trigger's colour or sound), with the ones Murmur knows set from the item.
class ItemWriter {
public:
    explicit ItemWriter(const QXmlStreamAttributes &read) { for (const auto &a : read) m_attrs << a; }
    void set(const QString &name, const QString &value)   // empty: left out
    {
        for (qsizetype i = 0; i < m_attrs.size(); ++i)
            if (m_attrs[i].qualifiedName() == name) {
                if (value.isEmpty()) m_attrs.removeAt(i);
                else m_attrs[i] = QXmlStreamAttribute(name, value);
                return;
            }
        if (!value.isEmpty()) m_attrs.append(name, value);
    }
    void flag(const QString &name, bool on) { set(name, on ? "y" : QString()); }
    void number(const QString &name, double value, bool always = false)
    {
        set(name, value || always ? QString::number(value, 'f', value == int(value) ? 0 : 2) : QString());
    }
    void write(QXmlStreamWriter &xml, const QString &element, const QString &send) const
    {
        xml.writeStartElement(element);
        xml.writeAttributes(m_attrs);
        if (!send.isEmpty()) xml.writeTextElement("send", send);
        xml.writeEndElement();
    }
private:
    QXmlStreamAttributes m_attrs;
};

static void writeMatcher(QXmlStreamWriter &xml, const Matcher &m, const char *element)
{
    ItemWriter w(m.xml);
    w.set("name", m.name.startsWith('*') ? QString() : m.name);   // *alias0000000001: made up for an unnamed one
    w.set("match", m.match);
    w.set("enabled", m.enabled ? "y" : "n");
    w.set("group", m.group);
    w.flag("regexp", m.regexp);
    w.number("send_to", m.sendTo);
    w.number("sequence", m.sequence, true);
    w.flag("ignore_case", m.ignoreCase);
    w.flag("keep_evaluating", m.keepEvaluating);
    w.flag("omit_from_output", m.omitFromOutput);
    w.flag("one_shot", m.oneShot);
    w.flag("expand_variables", m.expandVariables);
    w.flag("menu", m.menu);
    w.set("script", m.script);
    w.set("variable", m.variable);
    w.write(xml, element, m.send);
}

static void writeTimer(QXmlStreamWriter &xml, const Timer &t)
{
    ItemWriter w(t.xml);
    w.set("name", t.name.startsWith('*') ? QString() : t.name);
    w.set("enabled", t.enabled ? "y" : "n");
    w.flag("at_time", t.atTime);
    w.number("hour", t.hour);
    w.number("minute", t.minute);
    w.number("second", t.second);
    w.number("offset_hour", t.offsetHour);
    w.number("offset_minute", t.offsetMinute);
    w.number("offset_second", t.offsetSecond);
    w.number("send_to", t.sendTo);
    w.flag("one_shot", t.oneShot);
    w.flag("active_closed", t.activeWhenClosed);
    w.set("group", t.group);
    w.set("script", t.script);
    w.set("variable", t.variable);
    w.write(xml, "timer", t.send);
}

static void writeVariable(QXmlStreamWriter &xml, const QString &name, const QByteArray &value)
{
    xml.writeStartElement("variable");
    xml.writeAttribute("name", name);
    xml.writeCharacters(QString::fromUtf8(value));
    xml.writeEndElement();
}

static void writeMacro(QXmlStreamWriter &xml, const World::Macro &m)
{
    ItemWriter w({});
    w.set("name", m.name);
    w.set("type", m.type);
    w.write(xml, "macro", m.send);
}

static void writeKey(QXmlStreamWriter &xml, const QString &key, const QString &send)
{
    xml.writeStartElement("key");
    xml.writeAttribute("name", key);
    if (!send.isEmpty()) xml.writeTextElement("send", send);
    xml.writeEndElement();
}

// The world file's encoding is iso-8859-1: other characters as &#N; (whole code points: an emoji is one, not two halves)
static QString asciiXml(const QString &text)
{
    QString out;
    for (const char32_t c : text.toUcs4()) out += c < 128 ? QString(QChar(char16_t(c))) : QString("&#%1;").arg(uint(c));
    return out;
}

static QString xmlAttribute(const QString &value)   // escaped for name="value"
{
    return asciiXml(QString(value).replace('&', "&amp;").replace('<', "&lt;").replace('>', "&gt;").replace('"', "&quot;"));
}

// Each section's inside, ASCII only (asciiXml).
// Temporary items are left out, as MUSHclient does.
QMap<QString, QString> World::worldItems() const
{
    QMap<QString, QString> out;
    auto section = [&out](const QString &name, const std::function<void(QXmlStreamWriter &)> &items) {
        QString text;
        QXmlStreamWriter xml(&text);
        xml.setAutoFormatting(true);
        xml.setAutoFormattingIndent(2);
        xml.writeStartElement("x");   // only for the indentation; not written out
        items(xml);
        xml.writeEndElement();
        text = text.section('\n', 1, -2);   // without <x> and </x>
        const QString ascii = asciiXml(text);
        out[name] = ascii.isEmpty() ? QString() : ascii + "\n";
    };
    const Plugin *w = m_worldScript.get();
    section("aliases", [w](QXmlStreamWriter &xml) { for (const Matcher &m : w->aliases) if (!m.temporary) writeMatcher(xml, m, "alias"); });
    section("triggers", [w](QXmlStreamWriter &xml) { for (const Matcher &m : w->triggers) if (!m.temporary) writeMatcher(xml, m, "trigger"); });
    section("timers", [w](QXmlStreamWriter &xml) { for (const Timer &t : w->timers) if (!t.temporary) writeTimer(xml, t); });
    if (!keypad.isEmpty())   // all 30 keys, empty ones too, as MUSHclient writes them
        section("keypad", [this](QXmlStreamWriter &xml) {
            for (const QString &key : keypadKeys()) writeKey(xml, key, keypad.value(key));
        });
    if (!macros.isEmpty())
        section("macros", [this](QXmlStreamWriter &xml) {
            for (const Macro &m : macros) writeMacro(xml, m);
        });
    section("variables", [w](QXmlStreamWriter &xml) {
        for (auto it = w->variables.cbegin(); it != w->variables.cend(); ++it) writeVariable(xml, it.key(), it.value());
    });
    return out;
}

// As MUSHclient's ExportXML: <triggers><trigger .../></triggers> etc., for ImportXML.
QString World::exportXml(const Plugin *p, int type, const QString &name) const
{
    static const char *kSection[] = {"triggers", "aliases", "timers", "macros", "variables", "keypad"};
    if (!p || type < 0 || type > 5) return QString();
    std::function<void(QXmlStreamWriter &)> item;
    if (type == 0 || type == 1) {
        const int i = type == 0 ? p->findTrigger(name) : p->findAlias(name);
        if (i < 0) return QString();
        const Matcher m = (type == 0 ? p->triggers : p->aliases)[i];
        item = [m, type](QXmlStreamWriter &xml) { writeMatcher(xml, m, type == 0 ? "trigger" : "alias"); };
    } else if (type == 2) {
        const int i = p->findTimer(name);
        if (i < 0) return QString();
        const Timer t = p->timers[i];
        item = [t](QXmlStreamWriter &xml) { writeTimer(xml, t); };
    } else if (type == 3) {
        const auto it = std::find_if(macros.cbegin(), macros.cend(),
                                     [&](const Macro &m) { return m.name.compare(name, Qt::CaseInsensitive) == 0; });
        if (it == macros.cend()) return QString();
        const Macro m = *it;
        item = [m](QXmlStreamWriter &xml) { writeMacro(xml, m); };
    } else if (type == 4) {
        QString key;
        for (auto v = p->variables.cbegin(); v != p->variables.cend(); ++v)
            if (v.key().compare(name, Qt::CaseInsensitive) == 0) key = v.key();
        if (key.isEmpty()) return QString();
        const QByteArray value = p->variables.value(key);
        item = [key, value](QXmlStreamWriter &xml) { writeVariable(xml, key, value); };
    } else {
        QString key;
        for (const QString &k : keypadKeys()) if (k.compare(name, Qt::CaseInsensitive) == 0) key = k;
        if (key.isEmpty()) return QString();
        const QString send = keypad.value(key);
        item = [key, send](QXmlStreamWriter &xml) { writeKey(xml, key, send); };
    }
    QString text;
    QXmlStreamWriter xml(&text);
    xml.setAutoFormatting(true);
    xml.setAutoFormattingIndent(2);
    xml.writeStartElement(kSection[type]);
    item(xml);
    xml.writeEndElement();
    return text + "\n";
}

// The inside of <name ...>...</name> in a world file replaced (its opening tag kept); added before
// </muclient> when the file has none.
static QByteArray replaceSection(QByteArray file, const QString &name, const QByteArray &inside)
{
    const QByteArray open = "<" + name.toLatin1();
    for (qsizetype at = file.indexOf(open); at >= 0; at = file.indexOf(open, at + 1)) {
        const char next = at + open.size() < file.size() ? file[at + open.size()] : 0;
        if (next != '>' && next != '/' && !QChar(next).isSpace()) continue;   // <aliasesX
        const qsizetype openEnd = file.indexOf('>', at);
        if (openEnd < 0) break;
        if (file[openEnd - 1] == '/')   // <aliases />
            return file.replace(at, openEnd + 1 - at, open + ">\n" + inside + "</" + name.toLatin1() + ">");
        const qsizetype close = file.indexOf("</" + name.toLatin1() + ">", openEnd);
        if (close < 0) break;
        return file.replace(openEnd + 1, close - openEnd - 1, "\n" + inside);
    }
    const qsizetype end = file.lastIndexOf("</muclient>");
    return file.insert(end < 0 ? file.size() : end, open + ">\n" + inside + "</" + name.toLatin1() + ">\n");
}

// The inside of <colours><ansi>, as MUSHclient writes it: the palette in use (Configure > ANSI Colours,
// SetNormalColour / SetBoldColour)
static QString ansiColoursXml()
{
    QString out;
    for (const char *part : {"normal", "bold"}) {
        out += QString("\n <%1>\n").arg(part);
        for (int i = 0; i < 8; ++i)
            out += QString("   <colour seq=\"%1\" rgb=\"%2\" />\n")
                       .arg(i + 1).arg(LuaUtil::colourName(AnsiParser::paletteColour(i + (part[0] == 'b' ? 8 : 0))));
        out += QString("\n </%1>\n").arg(part);
    }
    return out + "\n";
}

// <ansi> inside <colours>: its inside replaced, or added (with <colours> when there is none)
static QByteArray setAnsiColours(QByteArray file, const QString &inside)
{
    const QByteArray ansi = "<ansi>" + inside.toLatin1() + "</ansi>";
    const qsizetype colours = file.indexOf("<colours"), coloursEnd = file.indexOf("</colours>", colours);
    if (colours < 0 || coloursEnd < 0) {
        const qsizetype end = file.lastIndexOf("</muclient>");
        return file.insert(end < 0 ? file.size() : end, "<colours>\n\n" + ansi + "\n\n</colours>\n");
    }
    const qsizetype at = file.indexOf("<ansi>", colours), close = file.indexOf("</ansi>", at);
    if (at >= 0 && close >= 0 && close < coloursEnd) return file.replace(at, close + 7 - at, ansi);
    return file.insert(file.indexOf('>', colours) + 1, "\n\n" + ansi);
}

// The <world> attributes Murmur writes (the Configuration window's Keys and Connecting tabs, Input >
// Auto-repeat Command, or SetOption / SetAlphaOption for them), the connect text and the ANSI colours. Other options are not written: plugins
// set display options that must not end up in the world file.
QMap<QString, QString> World::worldSettings() const
{
    QMap<QString, QString> out;
    for (const char *name : {"player", "password", "password_base64", "connect_method", "keypad_enable", "max_output_lines", "auto_repeat",
                             "auto_log_file_name", "log_output", "log_input", "log_notes", "write_world_name_to_log",
                             "log_line_preamble_output", "log_line_preamble_input", "log_line_preamble_notes"})
        if (options.contains(name)) out[name] = options.value(name);
    for (const char *name : {"keypad_enable", "auto_repeat", "log_output", "log_input", "log_notes", "write_world_name_to_log"})
        if (out.contains(name)) out[name] = optionOn(name) ? "y" : "n";   // SetOption gives 1 / 0
    out["<connect_text>"] = connectText;
    out["<ansi>"] = ansiColoursXml();
    return out;
}

// name="value" in the <world ...> opening tag: replaced, or added before its end
static QByteArray setWorldAttribute(QByteArray file, const QString &name, const QString &value)
{
    const qsizetype start = file.indexOf("<world");
    if (start < 0) return file;
    qsizetype end = start;
    for (bool quoted = false; end < file.size() && (quoted || file[end] != '>'); ++end)   // a value may hold a '>'
        if (file[end] == '"') quoted = !quoted;
    const QByteArray attr = name.toLatin1() + "=\"", text = xmlAttribute(value).toLatin1();
    for (qsizetype at = file.indexOf(attr, start); at >= 0 && at < end; at = file.indexOf(attr, at + 1)) {
        if (!QChar(file[at - 1]).isSpace()) continue;   // password_base64= is not password=
        const qsizetype from = at + attr.size(), to = file.indexOf('"', from);
        return file.replace(from, to - from, text);
    }
    qsizetype before = end;   // before the whitespace that ends the attribute list, as MUSHclient's layout
    while (before > start && QChar(file[before - 1]).isSpace()) --before;
    return file.insert(before, "\n   " + attr + text + "\"");
}

// <connect_text> inside <world>: replaced, added before </world>, or removed when empty
static QByteArray setConnectText(QByteArray file, const QString &text)
{
    const qsizetype at = file.indexOf("<connect_text>"), close = file.indexOf("</connect_text>");
    QString escaped = QString(text).replace('&', "&amp;").replace('<', "&lt;").replace('>', "&gt;");
    const QByteArray element = text.isEmpty() ? QByteArray() : ("<connect_text>" + asciiXml(escaped).toLatin1() + "</connect_text>");
    if (at >= 0 && close > at) {
        const qsizetype end = close + qsizetype(strlen("</connect_text>"));
        return file.replace(at, end - at, element);
    }
    const qsizetype worldEnd = file.indexOf("</world>");
    return element.isEmpty() || worldEnd < 0 ? file : file.insert(worldEnd, element + "\n");
}

// As MUSHclient's world save, but only what Murmur changes: the world's own items (their sections)
// and its login and keypad settings; every other part of the file stays as it is. Nothing is
// written when none of them changed since the file was read or last written.
void World::saveWorldFile()
{
    if (worldFile.isEmpty()) return;
    const QMap<QString, QString> items = worldItems(), settings = worldSettings();
    if (items == m_savedWorldItems && settings == m_savedSettings) return;
    QFile in(worldFile);
    if (!in.open(QIODevice::ReadOnly)) { error("Cannot read the world file to save it: " + worldFile); return; }
    QByteArray data = in.readAll();
    in.close();
    for (auto it = items.cbegin(); it != items.cend(); ++it)
        if (it.value() != m_savedWorldItems.value(it.key())) data = replaceSection(data, it.key(), it.value().toLatin1());
    for (auto it = settings.cbegin(); it != settings.cend(); ++it) {
        if (it.value() == m_savedSettings.value(it.key())) continue;
        data = it.key() == "<connect_text>" ? setConnectText(data, it.value())
             : it.key() == "<ansi>"         ? setAnsiColours(data, it.value())
                                            : setWorldAttribute(data, it.key(), it.value());
    }
    QSaveFile out(worldFile);   // a new file, then renamed: a crash never leaves half a world file
    if (!out.open(QIODevice::WriteOnly) || out.write(data) != data.size() || !out.commit()) {
        error("Cannot save the world file: " + worldFile);
        return;
    }
    m_savedWorldItems = items;
    m_savedSettings = settings;
}

void World::applyOutputLines()
{
    while (lines.size() > size_t(outputLines())) lines.pop_front();
    if (view) view->applyOutputLines();
}

// Later, not now: the caller may be running inside the plugin being replaced.
void World::reloadPlugin(const QString &id)
{
    QTimer::singleShot(0, this, [this, id] {
        for (size_t i = 0; i < m_plugins.size(); ++i) {
            Plugin *p = m_plugins[i].get();
            if (p->id.compare(id, Qt::CaseInsensitive) != 0) continue;
            const QString file = p->file;
            if (p->saveState) p->saveStateNow();
            p->call("OnPluginClose");
            m_plugins.erase(m_plugins.begin() + qsizetype(i));
            loadPlugin(file);
            return;
        }
    });
}

void World::emitRun(const QString &text, const Style &style, bool note)
{
    emit outputRun(text, style);
    (note ? m_noteStyles : m_mudStyles) << StyleRun{text, style.fg, style.bg, style.underline, style.link, style.hint, style.url};
}

// MUSHclient tells every plugin when plugins come or go; several changes in a row give one call.
void World::pluginListChanged()
{
    if (m_listChangePending) return;
    m_listChangePending = true;
    QTimer::singleShot(0, this, [this] {
        m_listChangePending = false;
        callAll("OnPluginListChanged", {});
        emit pluginsChanged();
    });
}

bool World::enablePlugin(const QString &id, bool on)
{
    Plugin *p = plugin(id);
    if (!p || p->isWorldScript) return false;
    if (p->inert) return true;   // a skipped Windows-only placeholder: nothing to switch
    if (p->enabled != on) {
        p->enabled = on;
        p->call(on ? "OnPluginEnable" : "OnPluginDisable");
    }
    return true;
}

void World::loadPluginChoices()
{
    const QSettings ini(appDir + "plugins.ini", QSettings::IniFormat);
    auto get = [&ini](const QString &key) {   // trimmed: "a.xml, b.xml" by hand
        QStringList list;
        for (const QString &s : ini.value(key).toStringList())
            if (!s.trimmed().isEmpty()) list << s.trimmed();
        return list;
    };
    pluginsAdded = get("plugins/added");
    pluginsRemoved = get("plugins/removed");
    pluginsDisabled = get("plugins/disabled");
}

void World::savePluginChoices() const
{
    QSettings ini(appDir + "plugins.ini", QSettings::IniFormat);
    // an empty list loses its line (QSettings would write it as @Invalid())
    auto put = [&ini](const QString &key, const QStringList &list) {
        if (list.isEmpty()) ini.remove(key); else ini.setValue(key, list);
    };
    put("plugins/added", pluginsAdded);
    put("plugins/removed", pluginsRemoved);
    put("plugins/disabled", pluginsDisabled);
}

QString World::pluginListName(const QString &path) const
{
    const QString name = QDir(pluginsDir).relativeFilePath(path);
    return name.startsWith("../") ? QFileInfo(path).absoluteFilePath() : name;
}

void World::unloadPlugin(const QString &id)
{
    QTimer::singleShot(0, this, [this, id] {
        for (size_t i = 0; i < m_plugins.size(); ++i) {
            Plugin *p = m_plugins[i].get();
            if (p->id.compare(id, Qt::CaseInsensitive) != 0) continue;
            if (p->saveState) p->saveStateNow();
            p->call("OnPluginClose");
            m_plugins.erase(m_plugins.begin() + qsizetype(i));
            pluginListChanged();
            return;
        }
    });
}

// strftime codes (%H, %Y-%m-%d, ...) filled in with the time now
static QByteArray timeFormat(const QString &format)
{
    if (format.isEmpty()) return {};
    const std::time_t now = std::time(nullptr);
    char buf[1024];
    const size_t n = std::strftime(buf, sizeof buf, format.toUtf8().constData(), std::localtime(&now));
    return QByteArray(buf, qsizetype(n));
}

// A relative name is in the client folder; folders are made as needed.
const char *World::openLog(QString name, bool append)
{
    if (log) return "eLogFileAlreadyOpen";
    name.replace('\\', '/');
    if (name.isEmpty()) name = appDir + "logs/" + worldName + ".txt";
    else if (QDir::isRelativePath(name)) name = appDir + name;
    QDir().mkpath(QFileInfo(name).absolutePath());
    auto f = std::make_unique<QFile>(name);
    if (!f->open(QIODevice::WriteOnly | (append ? QIODevice::Append : QIODevice::Truncate))) return "eCouldNotOpenFile";
    log = std::move(f);
    return "eOK";
}

// As MUSHclient's ConnectionEstablished: auto_log_file_name opens a log on each connect, added to.
// In the name %N is the world, %P the character, %L the logs folder, %E the client folder, %F the
// worlds folder; then strftime codes. write_world_name_to_log (on unless "n") heads it "World - date".
void World::autoLog()
{
    QString name = options.value("auto_log_file_name");
    if (name.isEmpty() || log) return;
    const auto literal = [](QString s) { return s.replace('%', "%%"); };
    name.replace("%E", literal(appDir)).replace("%N", literal(worldName)).replace("%P", literal(loginName()))
        .replace("%F", literal(appDir + "worlds/")).replace("%L", literal(appDir + "logs/"));
    name = QString::fromUtf8(timeFormat(name));
    if (QByteArray(openLog(name, true)) != "eOK") { error("Could not open log file \"" + name + "\""); return; }
    if (optionOn("write_world_name_to_log")) {
        const QString head = worldName + " - "
            + QLocale(QLocale::English).toString(QDateTime::currentDateTime(), "dddd, MMMM dd, yyyy, h:mm AP");
        log->write(("\n" + head + "\n" + QString(head.size(), '-') + "\n\n").toUtf8());
        log->flush();
    }
}

// As MUSHclient: log_output / log_notes / log_input say which lines go in, and
// log_line_preamble_<kind> is put in front, with strftime codes (lg sets "[%H:%M:%S] ").
void World::writeLog(const QString &text, const QString &kind)
{
    if (!logs(kind)) return;
    QByteArray line = timeFormat(options.value("log_line_preamble_" + kind));
    line += text.toUtf8() + "\n";
    log->write(line);
    log->flush();   // on disk at once: a log is read while playing (and survives a crash)
}

bool World::lineAt(long n, Line *out, bool *finished) const
{
    const long count = long(lines.size());
    if (n >= 1 && n <= count) {
        *out = lines[size_t(n - 1)];
        if (finished) *finished = true;
        return true;
    }
    if (n == count + 1 && !partialLine().isEmpty()) {
        *out = Line{partialLine(), m_lineIsNote, false, QDateTime::currentDateTime(), m_lineIsNote ? m_noteStyles : m_mudStyles};
        if (finished) *finished = false;
        return true;
    }
    return false;
}

void World::addLine(const QString &text, bool note, bool input)
{
    QList<StyleRun> styles;
    if (input) styles << StyleRun{text, QColor(255, 255, 128), QColor()};
    else styles.swap(note ? m_noteStyles : m_mudStyles);
    if (styles.isEmpty()) styles << StyleRun{QString(), AnsiParser::defaultForeground(), QColor()};   // MUSHclient: one empty run
    lines.push_back(Line{text, note, input, QDateTime::currentDateTime(), styles});
    ++linesReceived;
    while (lines.size() > size_t(outputLines())) lines.pop_front();
    if (log) writeLog(text, note ? "notes" : input ? "input" : "output");
    // OnPluginScreendraw(type, log, text): 1 note, 2 command; a MUD line (0) only once its
    // triggers did not omit it (endMudLine)
    if (note || input) screendraw(note ? 1 : 2, text);
}

// OnPluginScreendraw, but never from inside itself (a note it prints is a new line too)
void World::screendraw(int type, const QString &text)
{
    if (m_inScreendraw) return;
    m_inScreendraw = true;
    callAll("OnPluginScreendraw", {type, bool(log), text.toUtf8()});
    m_inScreendraw = false;
}

Plugin *World::plugin(const QString &id) const
{
    if (id.isEmpty()) return m_worldScript.get();
    if (m_loading && m_loading->id.compare(id, Qt::CaseInsensitive) == 0) return m_loading;
    for (const auto &p : m_plugins)
        if (p->id.compare(id, Qt::CaseInsensitive) == 0) return p.get();
    return nullptr;
}

void World::callAll(const char *function, const QVariantList &args)
{
    for (size_t i = 0; i < m_plugins.size(); ++i)   // index: a callback may load plugins
        m_plugins[i]->call(function, args);
}

int World::broadcast(int message, const QString &text)
{
    Plugin *caller = m_current;
    const QByteArray callerId = caller && !caller->isWorldScript ? caller->id.toUtf8() : QByteArray();
    const QByteArray callerName = caller && !caller->isWorldScript ? caller->name.toUtf8() : QByteArray();
    int count = 0;
    for (size_t i = 0; i < m_plugins.size(); ++i) {
        Plugin *p = m_plugins[i].get();
        if (p == caller || !p->enabled) continue;   // never to ourselves (MUSHclient does the same)
        bool found = false;
        p->call("OnPluginBroadcast", {message, callerId, callerName, text.toUtf8()}, nullptr, &found);
        if (found) ++count;
    }
    return count;
}

// ---------------------------------------------------------------- output

void World::ensureLineStart()
{
    if (m_lineOpen) {
        emit outputNewline();
        m_lineOpen = false;
    }
}

void World::noteRun(const QString &text, const QColor &fg, const QColor &bg,
                    const QString &link, const QString &hint, bool url)
{
    if (!m_lineIsNote) {   // a note never continues a MUD line
        ensureLineStart();
        if (m_mudLineStarted && !m_mudLineCut) { emit mudLineEnd(m_mudLineNumber); m_mudLineCut = true; }
    }
    const QStringList lines = text.split('\n');
    for (int i = 0; i < lines.size(); ++i) {
        if (i > 0) finishNoteLine();
        m_noteLine += lines[i];
        if (!lines[i].isEmpty()) {
            Style s{fg.isValid() ? fg : noteColour(), bg};
            s.link = link;
            s.hint = hint;
            s.url = url;
            s.underline = !link.isEmpty();
            emitRun(lines[i], s, true);
            m_lineOpen = true;
        }
    }
    m_lineIsNote = true;
}

void World::traceOut(Plugin *p, const QString &message)
{
    if (!trace || m_inTrace) return;
    m_inTrace = true;
    const QString who = p && !p->isWorldScript ? QString("Plugin \"%1\": ").arg(p->name) : QString();
    noteRun("TRACE: " + who + message, noteColour());
    noteEnd();
    m_inTrace = false;
}

void World::noteEnd()
{
    m_lineIsNote = false;
    finishNoteLine();
}

// As MUSHclient: a Tell before it keeps its own line; the rule is an empty note line of its own.
void World::noteHr()
{
    if (m_lineIsNote && m_lineOpen) finishNoteLine();
    noteRun(QString(), noteColour());   // starts a note line (and cuts an arriving MUD line, as a note does)
    emit outputRule();
    noteEnd();
}

void World::setNoteColourIndex(int n)
{
    if (n < 0 || n > 16) return;
    m_noteColour = n ? customText[n - 1] : AnsiParser::defaultForeground();
    m_noteBack = n ? customBack[n - 1] : QColor();
    m_noteColourIndex = n;
}

// MUSHclient keeps the recent MUD lines for multi-line triggers; ours are the line list's MUD lines.
QString World::recentLines(int count) const
{
    QStringList out;
    for (auto it = lines.rbegin(); it != lines.rend() && out.size() < count; ++it)
        if (!it->note && !it->input) out.prepend(it->text);
    return out.join('\n');
}

void World::deleteLines(int count)
{
    count = qMin(count, int(lines.size()));
    if (count <= 0) return;
    lines.erase(lines.end() - count, lines.end());
    if (view) view->deleteLastLines(count);
}

void World::deleteOutput()
{
    lines.clear();
    if (view) view->deleteOutput();
}

// The note line ends first, then it is recorded: callbacks that run for it (OnPluginScreendraw)
// must see it once, as a finished line, not again as the unfinished last one.
void World::finishNoteLine()
{
    const QString text = m_noteLine;
    m_noteLine.clear();
    emit outputNewline();
    m_lineOpen = false;
    addLine(text, true, false);
}

void World::warn(const QString &text)
{
    noteRun(text, QColor(128, 128, 128));
    noteEnd();
}

void World::say(const QString &text)
{
    noteRun("[murmur] " + text, QColor(Qt::cyan));
    noteEnd();
}

void World::error(const QString &text)
{
    if (errorLog) *errorLog << text;
    noteRun(text, QColor(255, 80, 80));
    noteEnd();
}

// ---------------------------------------------------------------- incoming text

void World::onText(const QByteArray &bytes)
{
    m_ansi.feed(m_decoder.decode(bytes), [this](const QString &t, const Style &s) { appendMud(t, s); });
}

void World::appendMud(const QString &text, const Style &style)
{
    if (m_lineIsNote) { ensureLineStart(); m_lineIsNote = false; }
    const QStringList parts = text.split('\n');
    for (int i = 0; i < parts.size(); ++i) {
        if (i > 0) endMudLine();
        if (!m_mudLineStarted) { ensureLineStart(); emit mudLineBegin(++m_mudLineNumber); m_mudLineStarted = true; m_mudLineCut = false; }
        else if (m_mudLineCut) { emit mudLineBegin(m_mudLineNumber); m_mudLineCut = false; }   // the rest, after a note
        if (!parts[i].isEmpty()) {
            emitRun(parts[i], style, false);
            m_mudLine += parts[i];
            m_lineOpen = true;
        }
    }
}

// The line is shown while it arrives (prompts too); once it is complete the triggers
// run, and one with omit_from_output takes it off the screen again.
void World::endMudLine()
{
    emit outputNewline();
    const long number = m_mudLineNumber;
    emit mudLineEnd(number);
    m_lineOpen = false;
    m_mudLineStarted = false;
    const QString line = m_mudLine;
    m_mudLine.clear();
    // the line's colour runs, as MUSHclient gives them to triggers: {text, length, textcolour, backcolour, style}
    QVariantList styles;
    for (const StyleRun &r : m_mudStyles) {
        const QByteArray text = r.text.toUtf8();
        styles << QVariantMap{{"text", text}, {"length", double(text.size())},
                              {"textcolour", double(LuaUtil::toBgr(r.fg))}, {"backcolour", double(r.bg.isValid() ? LuaUtil::toBgr(r.bg) : 0)},
                              {"style", double(r.underline ? 2 : 0)}};
    }
    bool omit = false;
    // As MUSHclient: the line is in the buffer while its triggers run (GetLinesInBufferCount,
    // GetLineInfo see it), and leaves it again if a trigger omits it.
    addLine(line, false, false);
    const long lineNumber = linesReceived;
    runMatchers(false, line, &omit, styles);
    if (omit) {
        const long newer = linesReceived - lineNumber;   // notes the triggers added after it
        const long index = long(lines.size()) - 1 - newer;
        if (index >= 0) lines.erase(lines.begin() + index);
    }
    emit mudLineDone(number, omit);
    if (!omit) screendraw(0, line);
}

// ---------------------------------------------------------------- triggers / aliases

// Each plugin's list is checked on its own; a match that does not keep evaluating
// only stops the rest of that plugin's list (as in MUSHclient). The world's own list (the world
// file's, AddAlias from the command line) goes first, as MUSHclient's comes before every plugin
// whose sequence is not negative (Murmur has no plugin sequence: all are 5000).
bool World::runMatchers(bool aliases, const QString &text, bool *omit, const QVariantList &styles)
{
    if (!optionOn(aliases ? "enable_aliases" : "enable_triggers")) return false;   // the world's and the plugins', as MUSHclient
    bool matched = false;
    m_stopTriggers = 0;
    for (int i = -1; i < int(m_plugins.size()); ++i) {   // by index: a script may unload a plugin
        Plugin *p = i < 0 ? m_worldScript.get() : m_plugins[size_t(i)].get();
        if (!p->isWorldScript && !p->enabled) continue;
        const QVector<Matcher> list = aliases ? p->aliases : p->triggers;  // copy: scripts may edit
        for (const Matcher &m : list) {
            if (!m.enabled) continue;
            const QRegularExpressionMatch match = p->matcherRe(m).match(text);
            if (!match.hasMatch()) continue;
            matched = true;
            if (omit && m.omitFromOutput) *omit = true;
            {
                auto &live = aliases ? p->aliases : p->triggers;
                const int idx = aliases ? p->findAlias(m.name) : p->findTrigger(m.name);
                if (idx >= 0) {
                    if (m.oneShot) live.removeAt(idx);   // gone before it runs, so it cannot fire twice
                    else live[idx].lastMatch = match;
                }
            }
            // as MUSHclient: an unlabelled item is shown by its pattern (its name here is made up: "*alias12")
            traceOut(p, QString("Matched %1 %2").arg(aliases ? "alias" : "trigger",
                                                     m.name.startsWith('*') ? '"' + m.match + '"' : m.name));
            fire(p, m, match, text, aliases, styles);
            if (!m.keepEvaluating || m_stopTriggers) break;
        }
        if (m_stopTriggers == 2) break;
        m_stopTriggers = 0;
    }
    m_stopTriggers = 0;
    return matched;
}

// %1, %<name>: the wildcards. Sent to script (12, 14) each one is escaped for a Lua string, as
// MUSHclient's FixWildcard (\ to \\, " to \"): send code like get("%1") must compile whatever
// the line holds.
static QString substitute(const QString &send, const QRegularExpressionMatch &match, bool forScript,
                         const Plugin *vars = nullptr)
{
    auto wildcard = [forScript](QString w) {
        if (forScript) w.replace('\\', "\\\\").replace('"', "\\\"");
        return w;
    };
    QString out;
    for (int i = 0; i < send.size(); ++i) {
        const QChar c = send[i];
        if (c == '@' && vars) {   // expand_variables: @name, @!name, @@ (one pass with %, as MUSHclient)
            if (i + 1 < send.size() && send[i + 1] == '@') { out += '@'; ++i; continue; }
            int j = i + 1;
            if (j < send.size() && send[j] == '!') ++j;
            const int start = j;
            while (j < send.size() && (send[j].isLetterOrNumber() || send[j] == '_')) ++j;
            if (j == start) { out += c; continue; }
            out += vars->expandVariable(send.mid(start, j - start), false, false, forScript);
            i = j - 1;
            continue;
        }
        if (c != '%' || i + 1 >= send.size()) { out += c; continue; }
        const QChar n = send[i + 1];
        if (n == '%') { out += '%'; ++i; }
        else if (n.isDigit()) { out += wildcard(match.captured(n.digitValue())); ++i; }
        else if (n == '<') {
            const int close = send.indexOf('>', i + 2);
            if (close < 0) { out += c; continue; }
            out += wildcard(match.captured(send.mid(i + 2, close - i - 2)));
            i = close;
        } else out += c;
    }
    return out;
}

const QList<QPair<int, QString>> &World::sendToChoices()
{
    static const QList<QPair<int, QString>> choices{
        {0, "World"}, {1, "Command window"}, {2, "Output"}, {3, "Status line"}, {4, "Notepad (new)"},
        {5, "Notepad (append)"}, {6, "Log file"}, {7, "Notepad (replace)"}, {8, "World (send queue)"},
        {9, "Variable"}, {10, "Execute"}, {11, "Speedwalk"}, {12, "Script"}, {13, "World (immediate)"},
        {14, "Script (after omit)"}};
    return choices;
}

// As runMatchers for aliases (the world's first, then each plugin's; a match that does not keep
// evaluating ends that list), but only says what would happen.
QStringList World::testAlias(const QString &command)
{
    QStringList out;
    for (int i = -1; i < int(m_plugins.size()); ++i) {
        Plugin *p = i < 0 ? m_worldScript.get() : m_plugins[size_t(i)].get();
        if (!p->isWorldScript && !p->enabled) continue;
        for (const Matcher &m : p->aliases) {
            if (!m.enabled) continue;
            const QRegularExpressionMatch match = p->matcherRe(m).match(command);
            if (!match.hasMatch()) continue;
            QString where = "?";
            for (const auto &[n, label] : sendToChoices()) if (n == m.sendTo) where = label;
            const QString name = m.name.startsWith('*') ? '"' + m.match + '"' : m.name;   // *alias0000000001: made up
            out << QString("%1 alias %2 -> %3:\n%4").arg(p->isWorldScript ? "World" : p->name, name, where,
                       substitute(m.send, match, m.sendTo == 12 || m.sendTo == 14, m.expandVariables ? p : nullptr));
            if (!m.keepEvaluating) break;
        }
    }
    return out;
}

// MUSHclient's SendTo: where a trigger, alias or timer sends its text.
void World::sendTo(Plugin *p, int where, const QString &text, const QString &what, const QString &variable)
{
    switch (where) {
    case 0: send(text.toUtf8(), false); break;                    // world
    case 8: send(text.toUtf8(), false, true); break;              // command queue
    case 13: sendImmediate(text.toUtf8(), false); break;          // world (immediate)
    case 1: emit commandText(text); break;                        // command window
    case 2: noteRun(text, noteColour()); noteEnd(); break;        // output
    case 4: if (view) view->newNotepad(what, true)->write(text + "\r\n", false); break;   // new notepad
    case 5: case 7: Notepad::write(view, what, text + "\r\n", where == 7); break;          // append, replace
    case 9: p->variables[variable] = text.toUtf8(); break;        // variable
    case 10: execute(text); break;                                // execute
    case 12: case 14: p->runCode(text.toUtf8(), what); break;     // script
    default: warn(QString("%1: send_to=%2 not supported yet").arg(p->name).arg(where));
    }
}

void World::fire(Plugin *p, const Matcher &m, const QRegularExpressionMatch &match, const QString &text, bool alias,
                 const QVariantList &styles)
{
    if (!alias && (m.sendTo == 12 || m.sendTo == 14)) p->setGlobal("TriggerStyleRuns", styles);   // as MUSHclient
    if (!m.send.isEmpty()) {
        const QString what = QString("%1: %2").arg(alias ? "Alias" : "Trigger", m.name);
        const QString sendText = substitute(m.send, match, m.sendTo == 12 || m.sendTo == 14,
                                            m.expandVariables ? p : nullptr);
        if (alias && m.sendTo == 0) send(sendText.toUtf8(), true);   // alias text sent to the world is echoed
        else sendTo(p, m.sendTo, sendText, what, m.variable);
    }
    if (!m.script.isEmpty()) {
        QVariantMap wildcards;
        // every group gets a slot, "" when it did not take part, as MUSHclient (BidX ^bx(?: (\d+))?$)
        for (int i = 0; i <= match.regularExpression().captureCount(); ++i)
            wildcards[QString::number(i)] = match.captured(i).toUtf8();
        for (const QString &name : match.regularExpression().namedCaptureGroups())
            if (!name.isEmpty()) wildcards[name] = match.captured(name).toUtf8();
        bool found = false;
        QVariantList args{m.name.toUtf8(), text.toUtf8(), wildcards};
        if (!alias) args << QVariant(styles);   // triggers get the colour runs too
        p->call(m.script, args, nullptr, &found);
        if (!found) error(QString("%1: script function '%2' not found").arg(p->name, m.script));
    }
}

// ---------------------------------------------------------------- timers

void World::checkTimers()
{
    if (!optionOn("enable_timers")) return;
    const qint64 now = QDateTime::currentMSecsSinceEpoch();
    checkTimers(m_worldScript.get(), now);
    for (size_t i = 0; i < m_plugins.size(); ++i)
        if (m_plugins[i]->enabled) checkTimers(m_plugins[i].get(), now);
}

// As MUSHclient's CheckTimerList: due timers fire; "every" timers move on one interval,
// one-shot timers are removed before they run.
void World::checkTimers(Plugin *p, qint64 now)
{
    QStringList due;
    for (Timer &t : p->timers) {
        if (!t.enabled || t.fireAt > now) continue;
        if (!t.activeWhenClosed && !isConnected()) continue;
        due << t.name;
    }
    for (const QString &name : due) {
        const int idx = p->findTimer(name);
        if (idx < 0) continue;            // deleted by an earlier timer's script
        Timer t = p->timers[idx];
        if (t.oneShot) p->timers.removeAt(idx);
        else {
            Timer &live = p->timers[idx];
            live.fireAt += t.atTime ? qint64(86400) * 1000
                                    : qint64((t.hour * 3600 + t.minute * 60 + t.second) * 1000);
            if (live.fireAt <= now) live.reset(now);
        }
        traceOut(p, t.name.startsWith('*') ? "Fired unlabelled timer" : "Fired timer " + t.name);
        if (!t.send.isEmpty()) sendTo(p, t.sendTo, t.send, "Timer: " + t.name, t.variable);
        if (!t.script.isEmpty()) {
            bool found = false;
            p->call(t.script, {t.name.toUtf8()}, nullptr, &found);
            if (!found) error(QString("%1: timer script '%2' not found").arg(p->name, t.script));
        }
    }
}

// ---------------------------------------------------------------- commands

// As MUSHclient (DoSendMsg): every plugin's OnPluginSend may refuse the line (returns false),
// then it goes out, then OnPluginSent. Sends from inside OnPluginSent are dropped; sends from
// inside OnPluginSend skip that hook.
void World::send(const QByteArray &text, bool echo, bool queue)
{
    if (m_inSent || !isConnected()) return;   // offline: scripts sending fail quietly
    const int delay = speedWalkDelay();
    for (const QByteArray &line : text.split('\n')) {
        if (delay > 0 && (queue || !m_queue.empty())) {
            m_queue.push_back({line, echo});
            if (!m_queueTimer.isActive()) m_queueTimer.start(delay);
        } else {
            sendNow(line, echo);
        }
        if (!isConnected()) return;   // a callback may have disconnected
    }
}

void World::sendImmediate(const QByteArray &text, bool echo)
{
    if (m_inSent || !isConnected()) return;
    for (const QByteArray &line : text.split('\n')) {
        sendNow(line, echo);
        if (!isConnected()) return;
    }
}

QStringList World::queuedCommands() const
{
    QStringList out;
    for (const Queued &q : m_queue) out << QString::fromUtf8(q.line);
    return out;
}

int World::discardQueue()
{
    const int n = int(m_queue.size());
    m_queue.clear();
    m_queueTimer.stop();
    return n;
}

void World::sendNow(const QByteArray &line, bool echo)
{
    if (m_inSent || !isConnected()) return;
    if (!m_inSend) {
        m_inSend = true;
        bool allowed = true;
        for (size_t i = 0; i < m_plugins.size(); ++i) {
            QVariantList r;
            if (m_plugins[i]->call("OnPluginSend", {line}, &r) && !r.isEmpty()
                && r[0].typeId() == QMetaType::Bool && !r[0].toBool())
                allowed = false;
        }
        m_inSend = false;
        if (!allowed) return;
        if (!isConnected()) return;   // a callback may have disconnected
    }
    m_telnet.sendLine(line);
    if (echo && echoInput && !m_serverEcho) {
        emit outputRun(QString::fromUtf8(line), Style{QColor(255, 255, 128), QColor()});
        addLine(QString::fromUtf8(line), false, true);
        emit outputNewline();
        m_lineOpen = false;
        m_lineIsNote = false;
        m_mudLine.clear();          // a prompt ended by our echo is not a trigger line
        m_mudStyles.clear();
        if (m_mudLineStarted) emit mudLineDone(m_mudLineNumber, false);
        m_mudLineStarted = false;
    }
    m_inSent = true;
    callAll("OnPluginSent", {line});
    m_inSent = false;
}

// As MUSHclient (CSendView): a typed line (not Execute) goes through every plugin's
// OnPluginCommandEntered in turn; a string result replaces it. "\t" = not sent, the command
// box left as it is; "\r" = not sent, box cleared. Plugins that watch for idle time count
// typed input here (without it, a "no input for 30 minutes" check fires while you are typing).
QString World::commandEntered(const QString &command)
{
    QByteArray text = command.toUtf8();
    for (size_t i = 0; i < m_plugins.size(); ++i) {
        QVariantList r;
        if (m_plugins[i]->call("OnPluginCommandEntered", {text}, &r) && !r.isEmpty()
            && r[0].typeId() == QMetaType::QByteArray) {
            text = r[0].toByteArray();
            if (text == "\t" || text == "\r") break;
        }
    }
    return QString::fromUtf8(text);
}

void World::execute(const QString &command)
{
    static const QString scriptPrefix = "\\\\\\";
    if (command.startsWith(scriptPrefix)) {
        m_worldScript->runCode(command.mid(scriptPrefix.size()).toUtf8(), "Command line");
        return;
    }
    // command stack: ';' separates commands, ';;' is a literal ';'; as MUSHclient, each line of a
    // multi-line text (an alias <send> written over several lines) is a command of its own too
    QString part;
    for (int i = 0; i < command.size(); ++i) {
        if (command[i] == '\r') continue;
        if (command[i] == '\n') { executeOne(part); part.clear(); }
        else if (command[i] == ';') {
            if (i + 1 < command.size() && command[i + 1] == ';') { part += ';'; ++i; continue; }
            executeOne(part);
            part.clear();
        } else part += command[i];
    }
    executeOne(part);
}

void World::executeOne(const QString &command)
{
    if (!runMatchers(true, command))
        send(command.toUtf8(), true);
}

// ---------------------------------------------------------------- telnet options

bool World::askPlugins(int option, const char *what)
{
    bool yes = false;
    for (size_t i = 0; i < m_plugins.size(); ++i) {
        QVariantList r;
        if (m_plugins[i]->call("OnPluginTelnetRequest", {option, QByteArray(what)}, &r) && !r.isEmpty() && r[0].toBool())
            yes = true;
    }
    return yes;
}

void World::onNegotiation(unsigned char verb, unsigned char option)
{
    if (option == ECHO) {
        if (verb == WILL && !m_serverEcho) { m_serverEcho = true; m_telnet.sendNegotiation(DO, ECHO); emit serverEcho(true); }
        if (verb == WONT && m_serverEcho) { m_serverEcho = false; m_telnet.sendNegotiation(DONT, ECHO); emit serverEcho(false); }
        return;
    }
    // As MUSHclient (telnet_phases.cpp): it always agrees to SGA and to Aardwolf's option 102
    // (room name tags, statmon, ... the package turns on with TelnetOptionOn), and it sends a
    // terminal type when asked; everything else is up to the plugins.
    const bool always = option == SGA || option == AARDWOLF;
    switch (verb) {
    case WILL:
        if (m_agreedDo.contains(option)) return;
        if (always || option == MCCP2 || askPlugins(option, "WILL")) {   // we handle compression ourselves
            m_telnet.sendNegotiation(DO, option);
            m_agreedDo.insert(option);
            if (!always && option != MCCP2) callAll("OnPluginTelnetRequest", {int(option), QByteArray("SENT_DO")});
        } else m_telnet.sendNegotiation(DONT, option);
        break;
    case WONT: m_agreedDo.remove(option); break;
    case DO:
        if (m_agreedWill.contains(option)) return;
        if (always || option == TTYPE) {
            if (option == TTYPE) m_ttypeStep = 0;
            m_telnet.sendNegotiation(WILL, option);
            m_agreedWill.insert(option);
        } else if (askPlugins(option, "DO")) {
            m_telnet.sendNegotiation(WILL, option);
            m_agreedWill.insert(option);
            callAll("OnPluginTelnetRequest", {int(option), QByteArray("SENT_WILL")});
        } else m_telnet.sendNegotiation(WONT, option);
        break;
    case DONT: m_agreedWill.remove(option); break;
    }
}

void World::onSubnegotiation(unsigned char option, const QByteArray &data)
{
    if (option == MCCP2) return;   // Telnet already switched to decompressing
    if (option == TTYPE) {         // SEND: the world's terminal id, then ANSI, then MTTS
        if (data.isEmpty() || data[0] != 1) return;
        QByteArray reply;
        if (m_ttypeStep == 0) reply = options.value("terminal_identification", "MUSHclient").left(20).toUtf8();
        else if (m_ttypeStep == 1) reply = "ANSI";
        else reply = "MTTS " + QByteArray::number(265 | (options.value("utf_8", "y") == "y" ? 4 : 0));
        if (m_ttypeStep < 2) ++m_ttypeStep;
        m_telnet.sendRaw(QByteArray("\xff\xfa\x18\x00", 4) + reply + QByteArray("\xff\xf0", 2));
        return;
    }
    if (option == AARDWOLF) callAll("OnPluginTelnetOption", {data});   // then also as a subnegotiation, as MUSHclient
    callAll("OnPluginTelnetSubnegotiation", {int(option), data});
}
