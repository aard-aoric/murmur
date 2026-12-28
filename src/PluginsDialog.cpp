#include "PluginsDialog.h"
#include <algorithm>
#include "Plugin.h"
#include "World.h"

#include <QCoreApplication>
#include <QDateTime>
#include <QDesktopServices>
#include <QFileDialog>
#include <QFileInfo>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QInputDialog>
#include <QMessageBox>
#include <QPlainTextEdit>
#include <QPointer>
#include <QProcess>
#include <QProcessEnvironment>
#include <QPushButton>
#include <QRandomGenerator>
#include <QRegularExpression>
#include <QSettings>
#include <QTableWidget>
#include <QTimer>
#include <QUrl>
#include <QVBoxLayout>

namespace {
enum Column { On, Name, Version, Memory, File, Purpose };

QString sizeText(qint64 bytes)
{
    if (bytes < 1024 * 1024) return QString("%1 KB").arg((bytes + 1023) / 1024);
    return QString("%1 MB").arg(bytes / (1024.0 * 1024.0), 0, 'f', 1);
}

// the Lua memory column sorts by bytes, not by its text
struct SizeItem : QTableWidgetItem {
    explicit SizeItem(qint64 bytes) : QTableWidgetItem(sizeText(bytes)), bytes(bytes)
    { setTextAlignment(Qt::AlignRight | Qt::AlignVCenter); }
    bool operator<(const QTableWidgetItem &other) const override
    { return bytes < static_cast<const SizeItem &>(other).bytes; }
    qint64 bytes;
};

// A regex alias as the command a player types:
//   ^greet(?:[ ]+(on|off|help|\?|))?$  ->  greet [on|off|help|?]
//   ^shout(\s(.+?))?$                 ->  shout [<text>]
// Empty when the pattern is too complex: the caller shows it as written.
// Markers 1-6 keep our own brackets apart from regex syntax; escaped characters (\? \.) are parked
// in the private use area until the end, so they never read as syntax.
const QChar OptOpen(1), OptClose(2), ArgOpen(3), ArgClose(4), GrpOpen(5), GrpClose(6);
const QString Escapable = ".?*+()[]{}|^$-/\\:!#@=";

QString stripMarkers(QString s)   // our bracketed parts gone: what is left bare
{
    for (auto [open, close] : {std::pair{OptOpen, OptClose}, {ArgOpen, ArgClose}, {GrpOpen, GrpClose}})
        s.remove(QRegularExpression(QString("%1[^%2]*%2").arg(open, close)));
    return s;
}

QString readableRegex(const QString &pattern)
{
    QString s;
    for (int i = 0; i < pattern.size(); ++i) {
        if (pattern[i] == '\\' && i + 1 < pattern.size() && Escapable.contains(pattern[i + 1]))
            s += QChar(char16_t(0xE000 + Escapable.indexOf(pattern[++i])));
        else
            s += pattern[i];
    }
    s.replace("[ ]+", " ").replace("[ ]", " ").replace(QRegularExpression(R"(\\s[+*]?)"), " ").replace(" +", " ");

    const QRegularExpression group(R"(\(([^()]*)\)([?*+]?))");
    for (int round = 0; round < 40; ++round) {
        const QRegularExpressionMatch m = group.match(s);
        if (!m.hasMatch()) break;
        QString c = m.captured(1), q = m.captured(2), name, repl;
        if (q == "+" || q == "*") return {};
        if (c.startsWith("?:")) {
            c = c.mid(2);
        } else if (c.startsWith("?P<")) {
            const QRegularExpressionMatch n = QRegularExpression(R"(^\?P<([A-Za-z0-9]+)>(.*)$)").match(c);
            if (!n.hasMatch()) return {};
            name = n.captured(1);
            c = n.captured(2);
        } else if (c.startsWith('?')) {
            return {};
        }
        const QString base = QString(c).replace(QRegularExpression(R"(([+*])\?$)"), "\\1");
        const auto arg = [&](const char *what) { return ArgOpen + (name.isEmpty() ? what : name) + ArgClose; };
        if (base == ".+" || base == ".*") {
            repl = arg("text");
        } else if (QRegularExpression(R"(^\\d[+*]$)").match(base).hasMatch()) {
            repl = arg("number");
        } else if (QRegularExpression(R"(^\\[wS][+*]$)").match(base).hasMatch()) {
            repl = arg("word");
        } else if (stripMarkers(c).contains('|')) {
            if (c.count('|') != stripMarkers(c).count('|')) return {};   // alternation nested in alternation
            QStringList opts;
            bool optional = q == "?";
            for (const QString &opt : c.split('|')) {
                if (opt.isEmpty()) optional = true;
                else opts << opt;
            }
            // options that all start with a space ("( on| off)"): the space stays outside the brackets
            QString lead;
            if (!opts.isEmpty() && std::all_of(opts.begin(), opts.end(), [](const QString &o) { return o[0].isSpace(); })) {
                lead = " ";
                for (QString &o : opts) o.remove(QRegularExpression(R"(^\s+)"));
            }
            const QString body = opts.join('|');
            repl = lead + (optional ? OptOpen + body + OptClose : GrpOpen + body + GrpClose);
            q.clear();
        } else {
            repl = c;
        }
        if (q == "?") {
            QRegularExpressionMatch b = QRegularExpression(QString(R"(^(\s*)%1([^%1%2]*)%2$)").arg(OptOpen, OptClose)).match(repl);
            if (!b.hasMatch()) b = QRegularExpression(QString(R"(^(\s*)%1([^%1%2]*)%2$)").arg(GrpOpen, GrpClose)).match(repl);
            repl = b.hasMatch() ? b.captured(1) + OptOpen + b.captured(2) + OptClose : OptOpen + repl + OptClose;
        }
        s = s.left(m.capturedStart()) + repl + s.mid(m.capturedEnd());
    }

    // anything regex-like left bare (or a "|" outside an option list): not understood
    const QRegularExpression syntax(R"([()\[\]*+?{}\\^$])");
    if (stripMarkers(s).contains(QRegularExpression(R"([()\[\]*+?{}|\\^$])"))) return {};
    if (QString(s).remove('|').contains(syntax)) return {};

    s.replace(QRegularExpression(QString(R"(%1(\s+))").arg(OptOpen)), QString("\\1") + OptOpen);   // "[ <x>]" -> " [<x>]"
    s = s.simplified();
    s.replace(OptOpen, '[').replace(OptClose, ']').replace(ArgOpen, '<').replace(ArgClose, '>')
     .replace(GrpOpen, '(').replace(GrpClose, ')');
    for (int i = 0; i < Escapable.size(); ++i) s.replace(QChar(char16_t(0xE000 + i)), Escapable[i]);
    return s;
}

// Commands: a plugin's aliases as a player types them, by group. Menu items are not typed: left out.
QString commandsText(const Plugin &p)
{
    QVector<std::pair<QString, QString>> rows;   // group, line
    for (const Matcher &a : p.aliases) {
        if (a.menu) continue;
        QString shown = a.match, tag;
        if (a.regexp) {
            shown.remove(QRegularExpression(R"(^\^)")).remove(QRegularExpression(R"(\$$)"));
            const QString readable = readableRegex(shown);
            if (readable.isEmpty()) tag = "   (regex, as written)";
            else { shown = readable; tag = "   (regex)"; }
        }
        rows.append({a.group, "  " + shown + tag + (a.enabled ? "" : "   (off)")});
    }
    std::sort(rows.begin(), rows.end(), [](const auto &a, const auto &b) {
        const int g = a.first.compare(b.first, Qt::CaseInsensitive);
        return g ? g < 0 : a.second.compare(b.second, Qt::CaseInsensitive) < 0;
    });
    QString out = QString("%1: %2 command(s)\n").arg(p.name).arg(rows.size());
    if (rows.isEmpty()) return out + "\nThis plugin has no aliases, so it has no typed commands.\n";
    QString group = QChar(0);   // no group yet
    for (const auto &[g, line] : rows) {
        if (g != group) out += "\n[" + (g.isEmpty() ? QString("no group") : g) + "]\n";
        group = g;
        out += line + "\n";
    }
    return out + "\nWhat each command does: Info, or the plugin's own help command.\n";
}
}

PluginsDialog::PluginsDialog(World *world, QWidget *parent) : QDialog(parent), m_world(world)
{
    resize(760, 460);
    m_table = new QTableWidget(0, 6, this);
    m_table->setHorizontalHeaderLabels({"On", "Name", "Version", "Lua memory", "File", "Purpose"});
    m_table->horizontalHeaderItem(Memory)->setToolTip("What the plugin's Lua uses now, garbage not yet collected "
        "included (Collect garbage shows what it really keeps). Click a heading to sort.");
    m_table->horizontalHeader()->setSortIndicator(-1, Qt::AscendingOrder);   // load order until a heading is clicked
    m_table->setSelectionBehavior(QAbstractItemView::SelectRows);
    m_table->setSelectionMode(QAbstractItemView::SingleSelection);
    m_table->setEditTriggers(QAbstractItemView::NoEditTriggers);
    m_table->verticalHeader()->hide();
    m_table->horizontalHeader()->setStretchLastSection(true);

    auto *buttons = new QHBoxLayout;
    auto button = [&](const QString &text, const QString &tip, void (PluginsDialog::*slot)()) {
        auto *b = new QPushButton(text);
        b->setToolTip(tip);
        connect(b, &QPushButton::clicked, this, slot);
        buttons->addWidget(b);
    };
    button("New...", "Make a new plugin from a template, load it and open it in your editor", &PluginsDialog::create);
    button("Add...", "Load a plugin file; it is loaded again next time", &PluginsDialog::add);
    button("Remove", "Unload the selected plugin; it is not loaded next time", &PluginsDialog::remove);
    button("Edit", "Open the selected plugin's file in your editor (murmur.ini [editor] command=)", &PluginsDialog::edit);
    button("Reload", "Load the selected plugin's file again (after editing it)", &PluginsDialog::reload);
    button("Test", "Run the selected plugin's file alone, offline, and list its errors", &PluginsDialog::test);
    button("Info", "The selected plugin's description", &PluginsDialog::showInfo);
    button("Commands", "The selected plugin's typed commands (its aliases), as you type them", &PluginsDialog::showCommands);
    button("Collect garbage", "Run Lua's garbage collector in every plugin, then show what each really keeps",
           &PluginsDialog::collectGarbage);
    buttons->addStretch();
    auto *close = new QPushButton("Close");
    connect(close, &QPushButton::clicked, this, &QDialog::close);
    buttons->addWidget(close);

    auto *layout = new QVBoxLayout(this);
    layout->addWidget(m_table);
    layout->addLayout(buttons);

    // the On checkbox: on/off now, remembered for next time
    connect(m_table, &QTableWidget::itemChanged, this, [this](QTableWidgetItem *item) {
        if (m_filling || item->column() != On) return;
        const QString id = item->data(Qt::UserRole).toString();
        const bool on = item->checkState() == Qt::Checked;
        m_world->enablePlugin(id, on);
        m_world->pluginsDisabled.removeAll(id);
        if (!on) m_world->pluginsDisabled << id;
        m_world->savePluginChoices();
    });
    connect(m_table, &QTableWidget::cellDoubleClicked, this, &PluginsDialog::showInfo);
    connect(world, &World::pluginsChanged, this, [this] { refresh(); });
    refresh();
}

void PluginsDialog::showEvent(QShowEvent *event)
{
    QDialog::showEvent(event);
    refresh();   // the Lua memory as it is now
}

void PluginsDialog::collectGarbage()
{
    refresh(true);
}

void PluginsDialog::refresh(bool collect)
{
    const QString keep = selectedId();
    m_filling = true;
    m_table->setSortingEnabled(false);   // rows stay where they are put while filling
    m_table->setRowCount(0);
    qint64 total = 0;
    for (const auto &p : m_world->plugins()) {
        const int row = m_table->rowCount();
        m_table->insertRow(row);
        auto *on = new QTableWidgetItem;
        on->setData(Qt::UserRole, p->id);
        if (p->inert) {
            on->setFlags(Qt::ItemIsSelectable | Qt::ItemIsEnabled);   // skipped (murmur.ini): nothing to switch
            on->setToolTip("Skipped in murmur.ini (Windows-only): installed, but nothing in it runs");
        } else {
            on->setFlags(Qt::ItemIsSelectable | Qt::ItemIsEnabled | Qt::ItemIsUserCheckable);
            on->setCheckState(p->enabled ? Qt::Checked : Qt::Unchecked);
        }
        m_table->setItem(row, On, on);
        m_table->setItem(row, Name, new QTableWidgetItem(p->name + (p->inert ? " (skipped)" : "")));
        m_table->setItem(row, Version, new QTableWidgetItem(p->versionText));
        m_table->setItem(row, File, new QTableWidgetItem(m_world->pluginListName(p->file)));
        const qint64 bytes = p->luaMemory(collect);
        total += bytes;
        m_table->setItem(row, Memory, new SizeItem(bytes));
        m_table->setItem(row, Purpose, new QTableWidgetItem(p->purpose));
    }
    m_table->setSortingEnabled(true);
    for (int row = 0; row < m_table->rowCount(); ++row)
        if (m_table->item(row, On)->data(Qt::UserRole).toString() == keep) m_table->selectRow(row);
    m_table->resizeColumnsToContents();
    setWindowTitle(QString("Plugins - Lua memory %1 in all").arg(sizeText(total)));
    m_filling = false;
}

QString PluginsDialog::selectedId() const
{
    const QList<QTableWidgetItem *> items = m_table->selectedItems();
    if (items.isEmpty()) return QString();
    const QTableWidgetItem *on = m_table->item(items.first()->row(), On);
    return on ? on->data(Qt::UserRole).toString() : QString();
}

// A sheet on this window (window-modal), not the application-modal getOpenFileName: on macOS that one's closing gave
// the main window the keyboard first, and the Plugins window flickered behind it and back (28 Dec).
void PluginsDialog::add()
{
    auto *picker = new QFileDialog(this, "Add plugin", m_world->pluginsDir, "Plugins (*.xml)");
    picker->setFileMode(QFileDialog::ExistingFile);
    picker->setAttribute(Qt::WA_DeleteOnClose);
    connect(picker, &QFileDialog::fileSelected, this, &PluginsDialog::addFile);
    picker->open();
}

void PluginsDialog::addFile(const QString &path)
{
    if (!m_world->loadPlugin(path)) return;   // a failed load shows its error
    const QString name = m_world->pluginListName(path);
    if (!m_world->pluginsRemoved.removeAll(name)
        && !m_world->worldPlugins.contains(QString(name), Qt::CaseInsensitive))
        m_world->pluginsAdded << name;
    m_world->savePluginChoices();
}

void PluginsDialog::remove()
{
    const Plugin *p = m_world->plugin(selectedId());
    if (!p || p->isWorldScript) return;
    if (QMessageBox::question(this, "Remove plugin", QString("Unload %1? It is not loaded next time either "
            "(Add... loads it again).").arg(p->name)) != QMessageBox::Yes) return;
    const QString name = m_world->pluginListName(p->file);
    if (!m_world->pluginsAdded.removeAll(name)) m_world->pluginsRemoved << name;
    m_world->pluginsDisabled.removeAll(p->id);
    m_world->savePluginChoices();
    m_world->unloadPlugin(p->id);
}

void PluginsDialog::reload()
{
    const Plugin *p = m_world->plugin(selectedId());
    if (!p || p->isWorldScript) return;
    const QString id = p->id;
    m_world->reloadPlugin(id);
    // a plugin that is off stays off: after the reload (queued behind it)
    if (m_world->pluginsDisabled.contains(id))
        QTimer::singleShot(0, m_world, [w = m_world, id] { w->enablePlugin(id, false); });
}

QPlainTextEdit *PluginsDialog::showText(const QString &title, const QString &content)
{
    auto *info = new QDialog(this);
    info->setAttribute(Qt::WA_DeleteOnClose);
    info->setWindowTitle(title);
    info->resize(640, 420);
    auto *text = new QPlainTextEdit(info);
    text->setReadOnly(true);
    text->setPlainText(content);
    (new QVBoxLayout(info))->addWidget(text);
    info->show();
    return text;
}

void PluginsDialog::showInfo()
{
    const Plugin *p = m_world->plugin(selectedId());
    if (!p) return;
    showText(p->name, QString("%1 %2 by %3\nid %4\nfile %5\n\n%6\n\n%7")
        .arg(p->name, p->versionText, p->author, p->id, p->file,
             p->purpose, p->description));
}

void PluginsDialog::showCommands()
{
    if (const Plugin *p = m_world->plugin(selectedId())) showText("Commands: " + p->name, commandsText(*p));
}

// New...: a plugin from the built-in template (src/templates/plugin.xml), loaded and opened
void PluginsDialog::create()
{
    bool ok = false;
    const QString name = QInputDialog::getText(this, "New plugin",
        "Name (letters, digits and _, starting with a letter; it is also the file name):",
        QLineEdit::Normal, QString(), &ok).trimmed();
    if (!ok || name.isEmpty()) return;
    if (!QRegularExpression("^[A-Za-z]\\w*$").match(name).hasMatch()) {
        QMessageBox::warning(this, "New plugin", "Use only letters, digits and _, starting with a letter.");
        return;
    }
    const QString path = m_world->pluginsDir + name + ".xml";
    if (QFileInfo::exists(path)) {
        QMessageBox::warning(this, "New plugin", path + " already exists.");
        return;
    }
    const QString purpose = QInputDialog::getText(this, "New plugin", "What it does (one line):",
        QLineEdit::Normal, QString(), &ok).trimmed();
    if (!ok) return;
    if (purpose.contains(QRegularExpression("[\"<>&]"))) {
        QMessageBox::warning(this, "New plugin", "Leave out \" < > and & (they need escaping in XML); add them in the editor.");
        return;
    }
    QFile templ(":/templates/plugin.xml");
    if (!templ.open(QIODevice::ReadOnly)) return;   // built in: always there
    QString id;
    for (int i = 0; i < 24; ++i) id += "0123456789abcdef"[QRandomGenerator::system()->bounded(16)];
    const QString text = QString::fromLatin1(templ.readAll())
        .replace("@NAME@", name).replace("@COMMAND@", name.toLower()).replace("@ID@", id)
        .replace("@PURPOSE@", purpose)
        .replace("@DATE@", QDateTime::currentDateTime().toString("yyyy-MM-dd hh:mm:ss"));
    QFile out(path);
    if (!out.open(QIODevice::WriteOnly) || out.write(text.toLatin1()) < 0) {
        QMessageBox::warning(this, "New plugin", "Cannot write " + path);
        return;
    }
    out.close();
    addFile(path);
    openInEditor(path);
}

void PluginsDialog::edit()
{
    const Plugin *p = m_world->plugin(selectedId());
    if (p && !p->isWorldScript) openInEditor(p->file);
}

// murmur.ini [editor] command= (for example: code, or open -a BBEdit); without it the system's
// text editor on macOS (open -t: TextEdit unless changed), the default app for .xml elsewhere
void PluginsDialog::openInEditor(const QString &file)
{
    QStringList command = QProcess::splitCommand(
        QSettings(m_world->appDir + "murmur.ini", QSettings::IniFormat).value("editor/command").toString());
    bool ok;
    if (!command.isEmpty()) {
        const QString program = command.takeFirst();
        ok = QProcess::startDetached(program, command << file);
    } else {
#ifdef Q_OS_MACOS
        ok = QProcess::startDetached("open", {"-t", file});
#else
        ok = QDesktopServices::openUrl(QUrl::fromLocalFile(file));
#endif
    }
    if (!ok) QMessageBox::warning(this, "Edit plugin", "Could not open an editor for " + file
                                                      + "\n(murmur.ini [editor] command= chooses one)");
}

// Test: this program again with --check (PluginCheck.h), hidden; its report in a window
void PluginsDialog::test()
{
    const Plugin *p = m_world->plugin(selectedId());
    if (!p || p->isWorldScript || p->inert) return;
    QPlainTextEdit *text = showText("Test: " + p->name, "Testing " + p->name + " (a few seconds)...");
    auto *run = new QProcess(this);
    QProcessEnvironment env = QProcessEnvironment::systemEnvironment();
    env.insert("QT_QPA_PLATFORM", "offscreen");   // no window
    env.remove("MURMUR_STDOUT");
    run->setProcessEnvironment(env);
    run->setWorkingDirectory(m_world->appDir);
    connect(run, &QProcess::finished, this, [run, text = QPointer<QPlainTextEdit>(text)](int, QProcess::ExitStatus status) {
        QString report = QString::fromUtf8(run->readAllStandardOutput());
        if (status != QProcess::NormalExit || report.isEmpty())
            report += "The test run crashed or printed nothing:\n" + QString::fromUtf8(run->readAllStandardError());
        if (text) text->setPlainText(report);
        run->deleteLater();
    });
    run->start(QCoreApplication::applicationFilePath(), {"--check", p->file});
}
