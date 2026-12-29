#include <functional>
#include "Plugin.h"
#include "WinCompat.h"
#include "LuaApi.h"
#include "World.h"

#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QXmlStreamReader>
#include <QXmlStreamWriter>
#include <algorithm>
#include <cstring>

extern "C" {
#include <lauxlib.h>
#include <lua.h>
#include <lualib.h>
}

// MUSHclient's ConvertToRegularExpression: escape everything, '*' = non-greedy wildcard.
QString Plugin::wildcardToRegex(const QString &match)
{
    QString out = "^";
    for (const QChar c : match) {
        if (c == '\n') out += "\\n";
        else if (c.unicode() < 0x20) out += QString("\\x%1").arg(uint(c.unicode()), 2, 16, QChar('0'));
        else if (c.isLetterOrNumber() || c == ' ' || c.unicode() >= 0x80) out += c;
        else if (c == '*') out += "(.*?)";
        else { out += '\\'; out += c; }
    }
    return out + "$";
}

bool Matcher::compile()
{
    QRegularExpression::PatternOptions opts;
    if (ignoreCase) opts |= QRegularExpression::CaseInsensitiveOption;
    re = QRegularExpression(regexp ? match : Plugin::wildcardToRegex(match), opts);
    return re.isValid();
}

// MUSHclient's FixSendText for '@name': the variable's contents (none if it does not exist).
// In a pattern: control characters dropped, and escaped for a regexp or with '*' removed for a
// plain match; '@!name' skips that. Sent to script: escaped for a Lua string (FixWildcard).
QString Plugin::expandVariable(const QString &name, bool forMatch, bool regexp, bool forScript) const
{
    const bool raw = name.startsWith('!');
    const auto it = variables.find(varKey(raw ? name.mid(1) : name));
    if (it == variables.end()) return {};
    const QString value = QString::fromUtf8(it.value());
    if (!forMatch) {
        QString v = value;
        if (forScript) v.replace('\\', "\\\\").replace('"', "\\\"");
        return v;
    }
    if (raw) return value;
    QString out;
    for (const QChar c : value) {
        if (c.unicode() < ' ') continue;
        if (regexp) { if (!c.isLetterOrNumber() && c != ' ') out += '\\'; out += c; }
        else if (c != '*') out += c;
    }
    return out;
}

// Each '@name' (or '@!name') in text, replaced; '@@' is one '@'.
static QString expandAt(const QString &text, const std::function<QString(const QString &)> &value)
{
    QString out;
    for (int i = 0; i < text.size(); ++i) {
        if (text[i] != '@') { out += text[i]; continue; }
        if (i + 1 < text.size() && text[i + 1] == '@') { out += '@'; ++i; continue; }
        int j = i + 1;
        const bool raw = j < text.size() && text[j] == '!';
        if (raw) ++j;
        const int start = j;
        while (j < text.size() && (text[j].isLetterOrNumber() || text[j] == '_')) ++j;
        if (j == start) { out += '@'; continue; }
        out += value((raw ? "!" : "") + text.mid(start, j - start));
        i = j - 1;
    }
    return out;
}

const QRegularExpression &Plugin::matcherRe(const Matcher &m)
{
    if (!m.expandVariables || !m.match.contains('@')) return m.re;
    const QString pattern = expandAt(m.match, [&](const QString &n) { return expandVariable(n, true, m.regexp, false); });
    const QString key = QString::number(int(m.regexp)) + QString::number(int(m.ignoreCase)) + pattern;
    auto it = expandedPatterns.find(key);
    if (it == expandedPatterns.end()) {
        if (expandedPatterns.size() > 500) expandedPatterns.clear();   // values change: keep it small
        Matcher copy = m;
        copy.match = pattern;
        copy.compile();
        it = expandedPatterns.insert(key, copy.re);
    }
    return it.value();
}

// As MUSHclient's ResetOneTimer: "at" timers fire at that time of day (today or tomorrow),
// "every" timers fire one interval (minus the offset) from now.
void Timer::reset(qint64 nowMs)
{
    if (atTime) {
        const QDateTime now = QDateTime::fromMSecsSinceEpoch(nowMs);
        QDateTime at(now.date(), QTime(hour, minute).addMSecs(qint64(second * 1000)));
        if (at < now) at = at.addDays(1);
        fireAt = at.toMSecsSinceEpoch();
    } else {
        const double every = hour * 3600 + minute * 60 + second;
        const double offset = offsetHour * 3600 + offsetMinute * 60 + offsetSecond;
        fireAt = nowMs + qint64((every - offset) * 1000);
    }
}

Plugin::Plugin(World *w, bool worldScript) : world(w), isWorldScript(worldScript)
{
    L = luaL_newstate();
    luaL_openlibs(L);
    LuaApi::install(L, this);
}

Plugin::~Plugin()
{
    if (L) lua_close(L);
}

// XML attributes: when absent they are false / 0, unless the list said defaults="y"
// (same as MUSHclient's Get_XML_boolean / Get_XML_number).
static bool boolAttr(const QXmlStreamAttributes &a, const char *name, bool dflt)
{
    if (!a.hasAttribute(name)) return dflt;
    const QString v = a.value(name).toString().trimmed().toLower();
    return !(v.isEmpty() || v == "0" || v == "n" || v == "no" || v == "f" || v == "false");
}

static int intAttr(const QXmlStreamAttributes &a, const char *name, int dflt)
{
    return a.hasAttribute(name) ? a.value(name).toInt() : dflt;
}

static double doubleAttr(const QXmlStreamAttributes &a, const char *name, double dflt)
{
    return a.hasAttribute(name) ? a.value(name).toDouble() : dflt;
}

// Reads the text of the child <send> element, skipping any others.
static QString readSend(QXmlStreamReader &xml)
{
    QString send;
    while (xml.readNextStartElement()) {
        if (xml.name() == u"send") {   // trim="y": without the surrounding blank space (MUSHclient)
            const bool trim = xml.attributes().value("trim") == u"y";
            send = xml.readElementText();
            if (trim) send = send.trimmed();
        }
        else xml.skipCurrentElement();
    }
    return send;
}

// <!DOCTYPE x [ <!ENTITY name "value"> ]>: MUSHclient expands these itself (and accepts a file
// with two DOCTYPEs, like the GMCP mapper's). Here: drop the DOCTYPEs, expand &name; outside CDATA.
static QByteArray expandEntities(const QByteArray &in)
{
    static const QRegularExpression doctype("<!DOCTYPE[^\\[>]*(\\[(.*?)\\])?\\s*>", QRegularExpression::DotMatchesEverythingOption);
    static const QRegularExpression entity("<!ENTITY\\s+(\\w+)\\s+\"([^\"]*)\"\\s*>");
    QString text = QString::fromLatin1(in);
    QMap<QString, QString> entities;
    QRegularExpressionMatchIterator it = doctype.globalMatch(text);
    while (it.hasNext()) {
        const QRegularExpressionMatch m = it.next();
        QRegularExpressionMatchIterator e = entity.globalMatch(m.captured(2));
        while (e.hasNext()) { const auto em = e.next(); entities[em.captured(1)] = em.captured(2); }
    }
    text.remove(doctype);
    if (entities.isEmpty()) return text.toLatin1();
    QString out;
    qsizetype pos = 0;
    while (pos < text.size()) {   // leave CDATA alone
        const qsizetype cdata = text.indexOf("<![CDATA[", pos);
        QString chunk = text.mid(pos, cdata < 0 ? -1 : cdata - pos);
        for (auto e = entities.cbegin(); e != entities.cend(); ++e) chunk.replace("&" + e.key() + ";", e.value());
        out += chunk;
        if (cdata < 0) break;
        const qsizetype end = text.indexOf("]]>", cdata);
        out += text.mid(cdata, end < 0 ? -1 : end + 3 - cdata);
        if (end < 0) break;
        pos = end + 3;
    }
    return out.toLatin1();
}

QByteArray Plugin::lenientXml(const QByteArray &raw)
{
    const QByteArray in = expandEntities(raw);
    QByteArray out;
    out.reserve(in.size() + 64);
    // copies a construct that must stay as it is (CDATA, comment, <? ?>, <!DOCTYPE ...>)
    auto copyThrough = [&](qsizetype &i, const char *end) {
        const qsizetype stop = in.indexOf(end, i);
        const qsizetype to = stop < 0 ? in.size() : stop + qsizetype(std::strlen(end));
        out.append(in.mid(i, to - i));
        i = to;
    };
    auto at = [&](qsizetype i, const char *s) {
        const auto n = qsizetype(std::strlen(s));
        return in.size() - i >= n && std::memcmp(in.constData() + i, s, size_t(n)) == 0;
    };
    static const QRegularExpression entity("^&(#[0-9]+|#x[0-9a-fA-F]+|[A-Za-z][A-Za-z0-9]*);");
    qsizetype i = 0;
    while (i < in.size()) {
        if (in[i] != '<') { out.append(in[i++]); continue; }
        if (at(i, "<![CDATA[")) { copyThrough(i, "]]>"); continue; }
        if (at(i, "<!--")) { copyThrough(i, "-->"); continue; }
        if (at(i, "<?")) { copyThrough(i, "?>"); continue; }
        if (at(i, "<!")) {   // DOCTYPE, maybe with an [internal subset]
            const qsizetype close = in.indexOf('>', i), bracket = in.indexOf('[', i);
            copyThrough(i, bracket >= 0 && bracket < close ? "]>" : ">");
            continue;
        }
        // a tag: copy it, escaping '<' and stray '&' inside quoted attribute values
        out.append(in[i++]);
        char quote = 0;
        while (i < in.size()) {
            const char c = in[i];
            if (quote) {
                if (c == quote) quote = 0;
                if (c == '<') out.append("&lt;");
                else if (c == '&' && !entity.match(QString::fromLatin1(in.mid(i, 16))).hasMatch()) out.append("&amp;");
                else out.append(c);
                ++i;
                continue;
            }
            out.append(c);
            ++i;
            if (c == '"' || c == '\'') quote = c;
            else if (c == '>') break;
        }
    }
    return out;
}

bool Plugin::load(const QString &xmlPath, QString *error)
{
    file = QFileInfo(xmlPath).absoluteFilePath();
    QString script;
    if (!parseXml(xmlPath, &script, error, 0)) return false;
    sortMatchers();
    if (!language.isEmpty() && language.compare("Lua", Qt::CaseInsensitive) != 0) {
        *error = QString("script language %1 is not supported (Murmur runs Lua plugins)").arg(language);
        return false;
    }
    if (!script.isEmpty() && !runCode(script.toUtf8(), "Plugin: " + name)) {
        *error = "script failed to load";
        return false;
    }
    return true;
}

// One XML file: the plugin itself, or a file it includes (<include name="constants.lua"/>),
// whose triggers, aliases, timers, variables and script join this plugin's.
bool Plugin::parseXml(const QString &path, QString *script, QString *error, int depth)
{
    QFile f(onDisk(path));   // includes name files as on Windows, in any case
    if (!f.open(QIODevice::ReadOnly)) {
        *error = "cannot open " + path;
        return false;
    }
    return parseXmlData(f.readAll(), path, script, error, depth);
}

bool Plugin::loadHeader(const QString &xmlPath)
{
    QFile f(xmlPath);
    if (!f.open(QIODevice::ReadOnly)) return false;
    QXmlStreamReader xml(lenientXml(f.readAll()));
    while (!xml.atEnd()) {
        xml.readNext();
        if (!xml.isStartElement() || xml.name() != u"plugin") continue;
        const QXmlStreamAttributes a = xml.attributes();
        file = QFileInfo(xmlPath).absoluteFilePath();
        name = a.value("name").toString();
        author = a.value("author").toString();
        id = a.value("id").toString();
        purpose = a.value("purpose").toString();
        language = a.value("language").toString();
        versionText = a.value("version").toString();
        version = versionText.toDouble();
        description = "Skipped by Murmur (Windows-only): listed so plugins that require it are satisfied; nothing in it runs.";
        enabled = true;   // checkplugin wants it enabled; with no script, triggers or timers it does nothing
        inert = true;
        return !id.isEmpty();
    }
    return false;
}

int Plugin::importXml(const QByteArray &data)
{
    const qsizetype before = triggers.size() + aliases.size() + timers.size() + variables.size();
    QString script, error;
    if (!parseXmlData(data, file, &script, &error, 1)) { world->error("ImportXML: " + error); return 0; }
    sortMatchers();
    return int(triggers.size() + aliases.size() + timers.size() + variables.size() - before);
}

bool Plugin::parseXmlData(const QByteArray &data, const QString &path, QString *script, QString *error, int depth)
{
    QXmlStreamReader xml(lenientXml(data));
    bool listDefaults = false;
    while (!xml.atEnd()) {
        xml.readNext();
        if (!xml.isStartElement()) continue;
        const auto tag = xml.name();
        const QXmlStreamAttributes a = xml.attributes();
        if (tag == u"plugin") {
            name = a.value("name").toString();
            author = a.value("author").toString();
            id = a.value("id").toString();
            purpose = a.value("purpose").toString();
            language = a.value("language").toString();
            versionText = a.value("version").toString();
            version = versionText.toDouble();
            saveState = boolAttr(a, "save_state", false);
            if (saveState) loadState();   // before <variables> and the script, as MUSHclient does
        } else if (tag == u"description") {
            description = xml.readElementText().trimmed();
        } else if (tag == u"triggers" || tag == u"aliases") {
            listDefaults = boolAttr(a, "defaults", false);
        } else if (tag == u"timers") {
            listDefaults = true;   // timers keep their defaults unless told otherwise
            if (a.hasAttribute("defaults")) listDefaults = boolAttr(a, "defaults", true);
        } else if (tag == u"trigger" || tag == u"alias") {
            const bool isTrigger = tag == u"trigger";
            Matcher m;
            m.xml = a;
            m.name = a.value("name").toString().trimmed();
            m.group = a.value("group").toString();
            m.script = a.value("script").toString().trimmed();
            m.variable = a.value("variable").toString();
            m.sendTo = intAttr(a, "send_to", 0);
            m.sequence = intAttr(a, "sequence", listDefaults ? 100 : 0);
            m.enabled = boolAttr(a, "enabled", listDefaults);
            m.keepEvaluating = boolAttr(a, "keep_evaluating", false);
            m.omitFromOutput = boolAttr(a, "omit_from_output", false);
            m.oneShot = boolAttr(a, "one_shot", false);
            m.regexp = boolAttr(a, "regexp", false);
            m.ignoreCase = boolAttr(a, "ignore_case", false);
            m.expandVariables = boolAttr(a, "expand_variables", false);
            m.menu = boolAttr(a, "menu", false);
            m.match = a.value("match").toString();
            if (!m.compile())
                world->warn(QString("%1: bad %2 pattern '%3': %4").arg(name, isTrigger ? "trigger" : "alias", m.match, m.re.errorString()));
            m.send = readSend(xml);
            auto &list = isTrigger ? triggers : aliases;
            const int old = m.name.isEmpty() ? -1 : (isTrigger ? findTrigger(m.name) : findAlias(m.name));
            if (old >= 0) list.removeAt(old);   // the same name replaces it (ImportXML again)
            if (m.name.isEmpty()) m.name = LuaApi::uniqueName(isTrigger ? "trigger" : "alias");   // as MUSHclient
            list.append(m);
        } else if (tag == u"timer") {
            Timer t;
            t.xml = a;
            t.name = a.value("name").toString().trimmed();
            t.group = a.value("group").toString();
            t.script = a.value("script").toString().trimmed();
            t.variable = a.value("variable").toString();
            t.sendTo = intAttr(a, "send_to", 0);
            t.enabled = boolAttr(a, "enabled", listDefaults);
            t.atTime = boolAttr(a, "at_time", false);
            t.oneShot = boolAttr(a, "one_shot", false);
            t.activeWhenClosed = boolAttr(a, "active_closed", false);
            t.hour = intAttr(a, "hour", 0);
            t.minute = intAttr(a, "minute", 0);
            t.second = doubleAttr(a, "second", 0);
            t.offsetHour = intAttr(a, "offset_hour", 0);
            t.offsetMinute = intAttr(a, "offset_minute", 0);
            t.offsetSecond = doubleAttr(a, "offset_second", 0);
            t.send = readSend(xml);
            t.reset(QDateTime::currentMSecsSinceEpoch());
            const int old = t.name.isEmpty() ? -1 : findTimer(t.name);
            if (old >= 0) timers.removeAt(old);
            if (t.name.isEmpty()) t.name = LuaApi::uniqueName("timer");
            timers.append(t);
        } else if (tag == u"variable") {
            const QString var = varKey(a.value("name").toString());
            variables[var] = xml.readElementText().toUtf8();
        } else if (tag == u"script") {
            *script += xml.readElementText() + "\n";
        } else if (tag == u"include" && !boolAttr(a, "plugin", false)) {   // plugin="y": a world file's plugin
            // as MUSHclient's Load_One_Include_XML: $-names, else relative to the plugins folder
            QString inc = a.value("name").toString().trimmed();
            inc.replace("$PLUGINSDEFAULTDIR", world->pluginsDir.chopped(1))
               .replace("$PROGRAMDIR", world->appDir.chopped(1))
               .replace("$WORLDDIR", world->appDir + "worlds")
               .replace("$PLUGINDIR", QFileInfo(file).absolutePath())
               .replace('\\', '/');
            if (QFileInfo(inc).isRelative() && !inc.startsWith("./") && !inc.startsWith("../"))
                inc = world->pluginsDir + inc;
            if (depth > 10) { *error = "includes nested too deeply: " + inc; return false; }
            if (!parseXml(inc, script, error, depth + 1)) return false;
        }
    }
    if (xml.hasError()) {
        *error = QString("%1 line %2: %3").arg(path).arg(xml.lineNumber()).arg(xml.errorString());
        return false;
    }
    return true;
}

void Plugin::sortMatchers()
{
    auto bySequence = [](const Matcher &x, const Matcher &y) { return x.sequence < y.sequence; };
    std::stable_sort(triggers.begin(), triggers.end(), bySequence);
    std::stable_sort(aliases.begin(), aliases.end(), bySequence);
}

template <typename T>
static int findByName(const QVector<T> &list, const QString &name)
{
    for (int i = 0; i < list.size(); ++i)
        if (list[i].name.compare(name, Qt::CaseInsensitive) == 0) return i;
    return -1;
}
int Plugin::findTrigger(const QString &n) const { return findByName(triggers, n); }
int Plugin::findAlias(const QString &n) const { return findByName(aliases, n); }
int Plugin::findTimer(const QString &n) const { return findByName(timers, n); }

// ---------------------------------------------------------------- saved state

QString Plugin::stateFile() const
{
    return world->stateDir + world->worldId + "-" + id + "-state.xml";
}

// Our own state file; the first time, MUSHclient's state file for this plugin (read only).
void Plugin::loadState()
{
    QFile f(stateFile());
    if (!f.exists() && !world->importStateDir.isEmpty())
        f.setFileName(world->importStateDir + world->worldId + "-" + id + "-state.xml");
    if (!f.open(QIODevice::ReadOnly)) return;
    QXmlStreamReader xml(lenientXml(f.readAll()));
    while (!xml.atEnd()) {
        xml.readNext();
        if (xml.isStartElement() && xml.name() == u"variable") {
            const QString var = varKey(xml.attributes().value("name").toString());
            variables[var] = xml.readElementText().toUtf8();
        }
    }
}

bool Plugin::saveStateNow()
{
    if (isWorldScript || world->worldId.isEmpty()) return false;
    call("OnPluginSaveState");
    QDir().mkpath(world->stateDir);
    QFile f(stateFile());
    if (!f.open(QIODevice::WriteOnly | QIODevice::Truncate)) {
        world->error("Cannot save plugin state: " + f.fileName());
        return false;
    }
    QXmlStreamWriter xml(&f);
    xml.setAutoFormatting(true);
    xml.writeStartDocument();
    xml.writeComment(QString(" Plugin state saved. Plugin: \"%1\". ").arg(name));
    xml.writeStartElement("muclient");
    xml.writeStartElement("variables");
    for (auto it = variables.cbegin(); it != variables.cend(); ++it) {
        xml.writeStartElement("variable");
        xml.writeAttribute("name", it.key());
        xml.writeCharacters(QString::fromUtf8(it.value()));
        xml.writeEndElement();
    }
    xml.writeEndElement();
    xml.writeEndElement();
    xml.writeEndDocument();
    return true;
}

static int traceback(lua_State *L)
{
    lua_getglobal(L, "debug");
    lua_getfield(L, -1, "traceback");
    lua_pushvalue(L, 1);
    lua_pushinteger(L, 2);
    lua_call(L, 2, 1);
    return 1;
}

void Plugin::showLuaError(const QString &what, const QString &message)
{
    const QString who = isWorldScript ? "World script" : "Plugin: " + name;
    world->error(QString("%1\n%2\n%3").arg(what, who, message));
}

bool Plugin::runCode(const QByteArray &code, const QString &chunkName)
{
    // Work above whatever is on the stack: we may be called from inside a running
    // Lua function of this same state (re-entrant), so never clear the stack.
    const int base = lua_gettop(L);
    Plugin *saved = world->setCurrent(this);
    lua_pushcfunction(L, traceback);
    bool ok = luaL_loadbuffer(L, code.constData(), code.size(), chunkName.toUtf8().constData()) == 0;
    if (!ok) showLuaError("Compile error", QString::fromUtf8(lua_tostring(L, -1)));
    else if (lua_pcall(L, 0, 0, base + 1) != 0) {
        ok = false;
        showLuaError("Run-time error", QString::fromUtf8(lua_tostring(L, -1)));
    }
    lua_settop(L, base);
    world->setCurrent(saved);
    return ok;
}

qint64 Plugin::luaMemory(bool collect)
{
    if (!L) return 0;
    if (collect) lua_gc(L, LUA_GCCOLLECT, 0);
    return qint64(lua_gc(L, LUA_GCCOUNT, 0)) * 1024 + lua_gc(L, LUA_GCCOUNTB, 0);
}

bool Plugin::pushFunction(lua_State *L, const QString &dottedName)
{
    lua_pushvalue(L, LUA_GLOBALSINDEX);
    for (const QString &part : dottedName.split('.')) {
        if (!lua_istable(L, -1)) { lua_pop(L, 1); return false; }
        lua_getfield(L, -1, part.toUtf8().constData());
        lua_remove(L, -2);
    }
    if (lua_isfunction(L, -1)) return true;
    lua_pop(L, 1);
    return false;
}

void Plugin::setGlobal(const char *name, const QVariant &value)
{
    pushVariant(value);
    lua_setglobal(L, name);
}

bool Plugin::hasFunction(const QString &function)
{
    if (!pushFunction(L, function)) return false;
    lua_pop(L, 1);
    return true;
}

void Plugin::pushVariant(const QVariant &v)
{
    switch (v.typeId()) {
    case QMetaType::UnknownType: lua_pushnil(L); break;
    case QMetaType::Bool: lua_pushboolean(L, v.toBool()); break;
    case QMetaType::Int: case QMetaType::LongLong: case QMetaType::UInt: case QMetaType::Double:
        lua_pushnumber(L, v.toDouble()); break;
    case QMetaType::QByteArray: {
        const QByteArray b = v.toByteArray();
        lua_pushlstring(L, b.constData(), b.size());
        break;
    }
    case QMetaType::QVariantList: {   // an array: t[1], t[2], ...
        lua_newtable(L);
        const QVariantList list = v.toList();
        for (int i = 0; i < list.size(); ++i) { pushVariant(list[i]); lua_rawseti(L, -2, i + 1); }
        break;
    }
    case QMetaType::QVariantMap: {   // keys made of digits become numbers (wildcards[1])
        lua_newtable(L);
        const QVariantMap m = v.toMap();
        for (auto it = m.cbegin(); it != m.cend(); ++it) {
            bool isNumber = false;
            const int n = it.key().toInt(&isNumber);
            if (isNumber) lua_pushnumber(L, n);
            else lua_pushstring(L, it.key().toUtf8().constData());
            pushVariant(it.value());
            lua_settable(L, -3);
        }
        break;
    }
    default: {
        const QByteArray b = v.toString().toUtf8();
        lua_pushlstring(L, b.constData(), b.size());
    }
    }
}

QVariant Plugin::toVariant(int index)
{
    switch (lua_type(L, index)) {
    case LUA_TBOOLEAN: return bool(lua_toboolean(L, index));
    case LUA_TNUMBER: return lua_tonumber(L, index);
    case LUA_TSTRING: {
        size_t len;
        const char *s = lua_tolstring(L, index, &len);
        return QByteArray(s, int(len));
    }
    default: return {};
    }
}

bool Plugin::call(const QString &function, const QVariantList &args, QVariantList *results, bool *found)
{
    if (found) *found = false;
    if (!enabled && !isWorldScript) return false;
    if (brokenCallbacks.contains(function)) return false;   // failed before: not called again
    const int base = lua_gettop(L);   // see runCode: never clear the stack
    lua_pushcfunction(L, traceback);
    if (!pushFunction(L, function)) { lua_settop(L, base); return false; }
    if (found) *found = true;
    for (const QVariant &a : args) pushVariant(a);

    Plugin *saved = world->setCurrent(this);
    const bool ok = lua_pcall(L, int(args.size()), LUA_MULTRET, base + 1) == 0;
    world->setCurrent(saved);
    if (!ok) {
        // As MUSHclient: a plugin callback (OnPlugin...) that raised an error is not called again,
        // so one bug cannot flood the screen (or call itself through the error note it causes)
        const bool callback = function.startsWith("OnPlugin");
        if (callback) brokenCallbacks.insert(function);
        showLuaError("Run-time error in " + function + (callback ? " (not called again until the plugin reloads)" : ""),
                     QString::fromUtf8(lua_tostring(L, -1)));
    } else if (results)
        for (int i = base + 2; i <= lua_gettop(L); ++i) results->append(toVariant(i));
    lua_settop(L, base);
    return ok;
}
