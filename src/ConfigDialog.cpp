#include "ConfigDialog.h"
#include "LuaApi.h"
#include "Plugin.h"
#include "World.h"

#include <QCheckBox>
#include <QColorDialog>
#include <QComboBox>
#include <QDateTime>
#include <QDoubleSpinBox>
#include <QFileDialog>
#include <QFormLayout>
#include <QGridLayout>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QLabel>
#include <QLineEdit>
#include <QMessageBox>
#include <QPlainTextEdit>
#include <QPushButton>
#include <QScrollArea>
#include <QSpinBox>
#include <QSplitter>
#include <QTabWidget>
#include <QTableWidget>
#include <QVBoxLayout>

namespace {

// A tab; refresh() shows the world's current values (a one-shot may have fired, a plugin changed a key)
class Page : public QWidget {
public:
    virtual void refresh() {}
    virtual QString runTest(const QString &) { return QString(); }
};

// One tab: the list of the world's items of one kind, a form for the selected one, and (aliases,
// triggers) a test box. Items are found by name, so a list that changed meanwhile (a one-shot
// that fired) never gets the wrong one edited.
class ItemsPage : public Page {
public:
    ItemsPage(World *world, ConfigDialog::Tab kind, bool narrow);
    void refresh() override;
    QString runTest(const QString &text) override;

private:
    bool isTimer() const { return m_kind == ConfigDialog::Timers; }
    QVector<Matcher> &matchers() { return m_kind == ConfigDialog::Aliases ? plugin()->aliases : plugin()->triggers; }
    Plugin *plugin() const { return m_world->worldScript(); }
    int find(const QString &name) const;
    QString kindName() const { return m_kind == ConfigDialog::Aliases ? "alias" : m_kind == ConfigDialog::Triggers ? "trigger" : "timer"; }
    void selected();
    void fill(const Matcher *m, const Timer *t);   // both null: a new item's defaults
    void save();
    void remove();
    bool fail(const QString &why) { QMessageBox::warning(this, "Configuration", why); return false; }

    World *m_world;
    ConfigDialog::Tab m_kind;
    QString m_current;   // the name of the item in the form; empty: a new one
    bool m_filling = false;
    QTableWidget *m_table;
    QLineEdit *m_name, *m_match = nullptr, *m_group, *m_variable, *m_script;
    QPlainTextEdit *m_send;
    QComboBox *m_sendTo;
    QSpinBox *m_sequence = nullptr, *m_hour = nullptr, *m_minute = nullptr;
    QDoubleSpinBox *m_second = nullptr;
    QCheckBox *m_enabled, *m_oneShot, *m_regexp = nullptr, *m_ignoreCase = nullptr, *m_keepEvaluating = nullptr,
              *m_omit = nullptr, *m_expand = nullptr, *m_atTime = nullptr, *m_activeClosed = nullptr;
    QLineEdit *m_testInput = nullptr;
    QPlainTextEdit *m_testResult = nullptr;
};

QString timerWhen(const Timer &t)
{
    return QString("%1 %2:%3:%4").arg(t.atTime ? "at" : "every").arg(t.hour)
        .arg(t.minute, 2, 10, QChar('0')).arg(QString::number(t.second, 'f', t.second == int(t.second) ? 0 : 2).rightJustified(2, '0'));
}

ItemsPage::ItemsPage(World *world, ConfigDialog::Tab kind, bool narrow) : m_world(world), m_kind(kind)
{
    m_table = new QTableWidget(0, 4);
    m_table->setHorizontalHeaderLabels({"On", "Name", isTimer() ? "When" : "Match", "Send"});
    m_table->setSelectionBehavior(QAbstractItemView::SelectRows);
    m_table->setSelectionMode(QAbstractItemView::SingleSelection);
    m_table->setEditTriggers(QAbstractItemView::NoEditTriggers);
    m_table->verticalHeader()->hide();
    m_table->horizontalHeader()->setStretchLastSection(true);
    auto *newButton = new QPushButton("New");
    auto *deleteButton = new QPushButton("Delete");
    auto *listButtons = new QHBoxLayout;
    listButtons->addWidget(newButton);
    listButtons->addWidget(deleteButton);
    listButtons->addStretch();
    auto *listSide = new QWidget;
    auto *listLayout = new QVBoxLayout(listSide);
    listLayout->setContentsMargins(0, 0, 0, 0);
    listLayout->addWidget(m_table);
    listLayout->addLayout(listButtons);

    auto *form = new QFormLayout;
    m_name = new QLineEdit;
    m_name->setPlaceholderText("optional");
    form->addRow("Name", m_name);
    if (!isTimer()) {
        m_match = new QLineEdit;
        m_match->setPlaceholderText(m_kind == ConfigDialog::Aliases ? "what you type; * is a wildcard" : "a line from the MUD; * is a wildcard");
        form->addRow("Match", m_match);
    } else {
        m_atTime = new QCheckBox("At a time of day (else: every)");
        m_hour = new QSpinBox;
        m_hour->setRange(0, 23);
        m_minute = new QSpinBox;
        m_minute->setRange(0, 59);
        m_second = new QDoubleSpinBox;
        m_second->setRange(0, 59.99);
        auto *time = new QHBoxLayout;
        for (auto [label, box] : {std::pair<const char *, QWidget *>{"h", m_hour}, {"m", m_minute}, {"s", m_second}}) {
            time->addWidget(box);
            time->addWidget(new QLabel(label));
        }
        time->addStretch();
        form->addRow("", m_atTime);
        form->addRow("Time", time);
    }
    m_send = new QPlainTextEdit;
    m_send->setTabChangesFocus(true);
    m_send->setPlaceholderText(isTimer() ? "" : "%1, %2, ... are the wildcards");
    form->addRow("Send", m_send);
    m_sendTo = new QComboBox;
    for (const auto &[n, label] : World::sendToChoices()) m_sendTo->addItem(label, n);
    form->addRow("Send to", m_sendTo);
    m_variable = new QLineEdit;
    m_variable->setPlaceholderText("for Send to: Variable");
    form->addRow("Variable", m_variable);
    m_script = new QLineEdit;
    m_script->setPlaceholderText("a function in the world script");
    form->addRow("Script", m_script);
    m_group = new QLineEdit;
    form->addRow("Group", m_group);
    if (!isTimer()) {
        m_sequence = new QSpinBox;
        m_sequence->setRange(0, 10000);
        m_sequence->setToolTip("Lower sequences are checked first");
        form->addRow("Sequence", m_sequence);
    }
    auto *flags = new QVBoxLayout;
    auto check = [flags](const QString &text, const QString &tip = QString()) {
        auto *c = new QCheckBox(text);
        c->setToolTip(tip);
        flags->addWidget(c);
        return c;
    };
    m_enabled = check("Enabled");
    if (!isTimer()) {
        m_regexp = check("Regular expression");
        m_ignoreCase = check("Ignore case");
        m_keepEvaluating = check("Keep evaluating", "Check the next ones in the list too");
        m_omit = check(m_kind == ConfigDialog::Aliases ? "Omit from output (do not echo)" : "Omit from output (hide the line)");
        m_expand = check("Expand variables", "@name in Match and Send is the world's variable");
    } else {
        m_activeClosed = check("Active when disconnected");
    }
    m_oneShot = check("One shot", "Deleted after it fires once");
    form->addRow("", flags);
    auto *saveButton = new QPushButton("Save");
    saveButton->setToolTip("Keep this " + kindName() + " and save it into the world file");
    saveButton->setDefault(true);
    form->addRow("", saveButton);
    auto *formWidget = new QWidget;
    formWidget->setLayout(form);
    auto *scroll = new QScrollArea;   // a phone screen is not tall enough for the whole form
    scroll->setWidgetResizable(true);
    scroll->setWidget(formWidget);

    auto *split = new QSplitter(narrow ? Qt::Vertical : Qt::Horizontal);
    split->addWidget(listSide);
    split->addWidget(scroll);
    auto *layout = new QVBoxLayout(this);
    layout->addWidget(split, 1);

    if (!isTimer()) {   // the test: MUSHclient's Test command (aliases) and Test Trigger
        m_testInput = new QLineEdit;
        m_testInput->setPlaceholderText(m_kind == ConfigDialog::Aliases ? "a command, as you would type it: shown, not sent"
                                                                        : "a line, as if the MUD sent it: goes through all triggers");
        auto *testButton = new QPushButton("Test");
        auto *testRow = new QHBoxLayout;
        testRow->addWidget(new QLabel("Test"));
        testRow->addWidget(m_testInput, 1);
        testRow->addWidget(testButton);
        m_testResult = new QPlainTextEdit;
        m_testResult->setReadOnly(true);
        m_testResult->setMaximumHeight(56);
        layout->addLayout(testRow);
        layout->addWidget(m_testResult);
        connect(testButton, &QPushButton::clicked, this, [this] { runTest(m_testInput->text()); });
        connect(m_testInput, &QLineEdit::returnPressed, this, [this] { runTest(m_testInput->text()); });
    }

    connect(m_table, &QTableWidget::itemSelectionChanged, this, &ItemsPage::selected);
    connect(newButton, &QPushButton::clicked, this, [this] {
        m_table->clearSelection();
        m_current.clear();
        fill(nullptr, nullptr);
        (m_match ? m_match : static_cast<QWidget *>(m_name))->setFocus();
    });
    connect(deleteButton, &QPushButton::clicked, this, &ItemsPage::remove);
    connect(saveButton, &QPushButton::clicked, this, &ItemsPage::save);
    connect(m_table, &QTableWidget::itemChanged, this, [this](QTableWidgetItem *item) {   // the On checkbox
        if (m_filling || item->column() != 0) return;
        const int at = find(item->data(Qt::UserRole).toString());
        if (at < 0) return;
        const bool on = item->checkState() == Qt::Checked;
        if (isTimer()) plugin()->timers[at].enabled = on;
        else matchers()[at].enabled = on;
        if (item->data(Qt::UserRole).toString() == m_current) m_enabled->setChecked(on);
        m_world->saveWorldFile();
    });
    refresh();
    fill(nullptr, nullptr);
}

int ItemsPage::find(const QString &name) const
{
    Plugin *p = plugin();
    return isTimer() ? p->findTimer(name) : m_kind == ConfigDialog::Aliases ? p->findAlias(name) : p->findTrigger(name);
}

void ItemsPage::refresh()
{
    m_filling = true;
    auto row = [this](int r, const QString &name, bool on, const QString &what, const QString &send) {
        auto *check = new QTableWidgetItem;
        check->setFlags(Qt::ItemIsUserCheckable | Qt::ItemIsEnabled | Qt::ItemIsSelectable);
        check->setCheckState(on ? Qt::Checked : Qt::Unchecked);
        check->setData(Qt::UserRole, name);
        m_table->setItem(r, 0, check);
        m_table->setItem(r, 1, new QTableWidgetItem(name.startsWith('*') ? QString() : name));
        m_table->setItem(r, 2, new QTableWidgetItem(what));
        m_table->setItem(r, 3, new QTableWidgetItem(QString(send).replace('\n', " ")));
    };
    if (isTimer()) {
        const QVector<Timer> &list = plugin()->timers;
        m_table->setRowCount(int(list.size()));
        for (int r = 0; r < list.size(); ++r) row(r, list[r].name, list[r].enabled, timerWhen(list[r]), list[r].send);
    } else {
        const QVector<Matcher> &list = matchers();
        m_table->setRowCount(int(list.size()));
        for (int r = 0; r < list.size(); ++r) row(r, list[r].name, list[r].enabled, list[r].match, list[r].send);
    }
    m_table->resizeColumnToContents(0);
    for (int r = 0; r < m_table->rowCount(); ++r)
        if (m_table->item(r, 0)->data(Qt::UserRole).toString() == m_current && !m_current.isEmpty()) m_table->selectRow(r);
    m_filling = false;
}

void ItemsPage::selected()
{
    if (m_filling) return;
    const QList<QTableWidgetItem *> rows = m_table->selectedItems();
    if (rows.isEmpty()) return;
    m_current = m_table->item(rows.first()->row(), 0)->data(Qt::UserRole).toString();
    const int at = find(m_current);
    if (at < 0) return;
    if (isTimer()) fill(nullptr, &plugin()->timers[at]);
    else fill(&matchers()[at], nullptr);
}

void ItemsPage::fill(const Matcher *m, const Timer *t)
{
    const QString name = m ? m->name : t ? t->name : QString();
    m_name->setText(name.startsWith('*') ? QString() : name);
    m_send->setPlainText(m ? m->send : t ? t->send : QString());
    m_sendTo->setCurrentIndex(qMax(0, m_sendTo->findData(m ? m->sendTo : t ? t->sendTo : 0)));
    m_variable->setText(m ? m->variable : t ? t->variable : QString());
    m_script->setText(m ? m->script : t ? t->script : QString());
    m_group->setText(m ? m->group : t ? t->group : QString());
    m_enabled->setChecked(m ? m->enabled : t ? t->enabled : true);
    m_oneShot->setChecked(m ? m->oneShot : t ? t->oneShot : false);
    if (!isTimer()) {
        m_match->setText(m ? m->match : QString());
        m_sequence->setValue(m ? m->sequence : 100);
        m_regexp->setChecked(m && m->regexp);
        m_ignoreCase->setChecked(m && m->ignoreCase);
        m_keepEvaluating->setChecked(m && m->keepEvaluating);
        m_omit->setChecked(m && m->omitFromOutput);
        m_expand->setChecked(m && m->expandVariables);
    } else {
        m_atTime->setChecked(t && t->atTime);
        m_hour->setValue(t ? t->hour : 0);
        m_minute->setValue(t ? t->minute : 0);
        m_second->setValue(t ? t->second : 0);
        m_activeClosed->setChecked(t && t->activeWhenClosed);
    }
}

// Takes the form as the selected item (keeping what the form does not show, such as attributes
// Murmur does not use) or as a new one, then saves the world file.
void ItemsPage::save()
{
    const int at = m_current.isEmpty() ? -1 : find(m_current);
    if (!m_current.isEmpty() && at < 0) { fail("This " + kindName() + " is gone (a one-shot that fired?)."); return; }
    QString name = m_name->text().trimmed();
    if (name.isEmpty()) name = at >= 0 && m_current.startsWith('*') ? m_current : LuaApi::uniqueName(kindName().toLatin1());
    const int other = find(name);
    if (other >= 0 && other != at) { fail(QString("There is already a %1 named \"%2\".").arg(kindName(), name)); return; }

    auto common = [&](auto &item) {
        item.name = name;
        item.send = m_send->toPlainText();
        item.sendTo = m_sendTo->currentData().toInt();
        item.variable = m_variable->text().trimmed();
        item.script = m_script->text().trimmed();
        item.group = m_group->text().trimmed();
        item.enabled = m_enabled->isChecked();
        item.oneShot = m_oneShot->isChecked();
    };
    if (isTimer()) {
        Timer t = at >= 0 ? plugin()->timers[at] : Timer();
        common(t);
        t.atTime = m_atTime->isChecked();
        t.hour = m_hour->value();
        t.minute = m_minute->value();
        t.second = m_second->value();
        t.activeWhenClosed = m_activeClosed->isChecked();
        if (!t.atTime && t.hour == 0 && t.minute == 0 && t.second <= 0) { fail("Every 0 seconds: give the timer a time."); return; }
        t.reset(QDateTime::currentMSecsSinceEpoch());
        if (at >= 0) plugin()->timers[at] = t;
        else plugin()->timers.append(t);
    } else {
        Matcher m = at >= 0 ? matchers()[at] : Matcher();
        common(m);
        m.match = m_match->text();
        m.sequence = m_sequence->value();
        m.regexp = m_regexp->isChecked();
        m.ignoreCase = m_ignoreCase->isChecked();
        m.keepEvaluating = m_keepEvaluating->isChecked();
        m.omitFromOutput = m_omit->isChecked();
        m.expandVariables = m_expand->isChecked();
        if (m.match.isEmpty()) { fail("Match is empty."); return; }
        if (!m.compile()) { fail("Match: " + m.re.errorString()); return; }
        if (at >= 0) matchers()[at] = m;
        else matchers().append(m);
        plugin()->sortMatchers();
    }
    m_current = name;
    refresh();
    m_world->saveWorldFile();
}

void ItemsPage::remove()
{
    const int at = m_current.isEmpty() ? -1 : find(m_current);
    if (at < 0) return;
    const QString shown = m_current.startsWith('*') ? (isTimer() ? QString() : matchers()[at].match) : m_current;
    if (QMessageBox::question(this, "Configuration", QString("Delete the %1 \"%2\"?").arg(kindName(), shown)) != QMessageBox::Yes)
        return;
    if (isTimer()) plugin()->timers.removeAt(at);
    else matchers().removeAt(at);
    m_current.clear();
    refresh();
    fill(nullptr, nullptr);
    m_world->saveWorldFile();
}

QString ItemsPage::runTest(const QString &text)
{
    if (!m_testResult) return QString();
    m_testInput->setText(text);
    QString result;
    if (m_kind == ConfigDialog::Aliases) {
        const QStringList hits = m_world->testAlias(text);
        result = hits.isEmpty() ? "No alias matches: it would be sent to the world as typed." : hits.join("\n\n");
    } else {
        m_world->simulate((text + "\n").toUtf8());
        result = "Sent through the triggers as if the MUD sent it: see the output.";
    }
    m_testResult->setPlainText(result);
    return result;
}

// The numpad: each key's command, with and without Ctrl (MUSHclient's Configure > Keypad), and the
// keys plugins use, so a clash shows. A plugin's key wins over the keypad.
// The world's own variables (MUSHclient's Configure > Variables): name and value, New, Delete,
// Save. Values are kept as bytes: one saved without a change keeps its bytes even when they are
// not UTF-8.
class VariablesPage : public Page {
public:
    explicit VariablesPage(World *world, bool narrow);
    void refresh() override;
    // Tests (--config Variables:name=value): saves the form as that variable, returns the list
    QString runTest(const QString &text) override;

private:
    QMap<QString, QByteArray> &vars() { return m_world->worldScript()->variables; }
    void selected();
    void fill(const QString &name);   // empty: a new one
    bool save();
    void remove();

    World *m_world;
    QString m_current;   // the variable in the form; empty: a new one
    bool m_filling = false;
    QTableWidget *m_table;
    QLineEdit *m_name;
    QPlainTextEdit *m_value;
};

VariablesPage::VariablesPage(World *world, bool narrow) : m_world(world)
{
    m_table = new QTableWidget(0, 2);
    m_table->setHorizontalHeaderLabels({"Name", "Value"});
    m_table->setSelectionBehavior(QAbstractItemView::SelectRows);
    m_table->setSelectionMode(QAbstractItemView::SingleSelection);
    m_table->setEditTriggers(QAbstractItemView::NoEditTriggers);
    m_table->verticalHeader()->hide();
    m_table->horizontalHeader()->setStretchLastSection(true);
    auto *newButton = new QPushButton("New");
    auto *deleteButton = new QPushButton("Delete");
    auto *listButtons = new QHBoxLayout;
    listButtons->addWidget(newButton);
    listButtons->addWidget(deleteButton);
    listButtons->addStretch();
    auto *listSide = new QWidget;
    auto *listLayout = new QVBoxLayout(listSide);
    listLayout->setContentsMargins(0, 0, 0, 0);
    listLayout->addWidget(m_table);
    listLayout->addLayout(listButtons);

    auto *form = new QFormLayout;
    m_name = new QLineEdit;
    m_name->setPlaceholderText("@name in an alias or trigger; GetVariable(\"name\")");
    form->addRow("Name", m_name);
    m_value = new QPlainTextEdit;
    m_value->setTabChangesFocus(true);
    form->addRow("Value", m_value);
    auto *saveButton = new QPushButton("Save");
    saveButton->setToolTip("Keep this variable and save it into the world file");
    saveButton->setDefault(true);
    form->addRow("", saveButton);
    auto *formWidget = new QWidget;
    formWidget->setLayout(form);

    auto *split = new QSplitter(narrow ? Qt::Vertical : Qt::Horizontal);
    split->addWidget(listSide);
    split->addWidget(formWidget);
    auto *layout = new QVBoxLayout(this);
    layout->addWidget(split, 1);

    connect(m_table, &QTableWidget::itemSelectionChanged, this, &VariablesPage::selected);
    connect(newButton, &QPushButton::clicked, this, [this] {
        m_table->clearSelection();
        fill(QString());
        m_name->setFocus();
    });
    connect(deleteButton, &QPushButton::clicked, this, &VariablesPage::remove);
    connect(saveButton, &QPushButton::clicked, this, &VariablesPage::save);
    refresh();
    fill(QString());
}

// Scripts change variables all the time: the list is read again whenever the tab is shown
void VariablesPage::refresh()
{
    m_filling = true;
    const QMap<QString, QByteArray> &list = vars();
    m_table->setRowCount(int(list.size()));
    int r = 0;
    for (auto it = list.cbegin(); it != list.cend(); ++it, ++r) {
        m_table->setItem(r, 0, new QTableWidgetItem(it.key()));
        m_table->setItem(r, 1, new QTableWidgetItem(QString::fromUtf8(it.value()).replace('\n', " ")));
        if (it.key() == m_current) m_table->selectRow(r);
    }
    m_table->resizeColumnToContents(0);
    m_filling = false;
}

void VariablesPage::selected()
{
    if (m_filling) return;
    const QList<QTableWidgetItem *> rows = m_table->selectedItems();
    if (!rows.isEmpty()) fill(m_table->item(rows.first()->row(), 0)->text());
}

void VariablesPage::fill(const QString &name)
{
    m_current = name;
    m_name->setText(name);
    m_value->setPlainText(QString::fromUtf8(vars().value(name)));
}

bool VariablesPage::save()
{
    auto fail = [this](const QString &why) { QMessageBox::warning(this, "Configuration", why); return false; };
    const QString name = Plugin::varKey(m_name->text());
    if (name.isEmpty()) return fail("Give the variable a name.");
    if (name.contains(QRegularExpression("\\s"))) return fail("A variable's name has no spaces.");
    if (name != m_current && vars().contains(name)) return fail(QString("There is already a variable named \"%1\".").arg(name));
    const QString text = m_value->toPlainText();
    const QByteArray old = vars().value(m_current);
    const QByteArray value = !m_current.isEmpty() && text == QString::fromUtf8(old) ? old : text.toUtf8();
    if (!m_current.isEmpty() && name != m_current) vars().remove(m_current);   // renamed
    vars()[name] = value;
    m_current = name;
    refresh();
    m_world->saveWorldFile();
    return true;
}

void VariablesPage::remove()
{
    if (m_current.isEmpty() || !vars().contains(m_current)) return;
    if (QMessageBox::question(this, "Configuration", QString("Delete the variable \"%1\"?").arg(m_current)) != QMessageBox::Yes) return;
    vars().remove(m_current);
    refresh();
    fill(QString());
    m_world->saveWorldFile();
}

QString VariablesPage::runTest(const QString &text)
{
    const int eq = int(text.indexOf('='));
    fill(QString());
    m_name->setText(text.left(eq));
    m_value->setPlainText(text.mid(eq + 1));
    save();
    QStringList rows;
    for (int r = 0; r < m_table->rowCount(); ++r) rows << m_table->item(r, 0)->text() + " = " + m_table->item(r, 1)->text();
    return rows.join("\n");
}

class KeysPage : public Page {
public:
    explicit KeysPage(World *world) : m_world(world)
    {
        m_on = new QCheckBox("Keypad on: the numpad keys send these commands (as if typed)");
        m_table = new QTableWidget(15, 3);
        m_table->setHorizontalHeaderLabels({"Key", "Command", "With Ctrl"});
        m_table->verticalHeader()->hide();
        m_table->horizontalHeader()->setSectionResizeMode(1, QHeaderView::Stretch);
        m_table->horizontalHeader()->setSectionResizeMode(2, QHeaderView::Stretch);
        m_plugins = new QPlainTextEdit;
        m_plugins->setReadOnly(true);
        m_plugins->setMaximumHeight(110);
        auto *save = new QPushButton("Save");
        save->setToolTip("Use these keys now and save them into the world file");
        connect(save, &QPushButton::clicked, this, [this] {
            for (int r = 0; r < 15; ++r) {
                m_world->keypad[World::keypadKeys()[r]] = m_table->item(r, 1)->text().trimmed();
                m_world->keypad[World::keypadKeys()[r + 15]] = m_table->item(r, 2)->text().trimmed();
            }
            m_world->options["keypad_enable"] = m_on->isChecked() ? "y" : "n";
            if (m_world->view) m_world->view->applyWorldKeys();
            m_world->saveWorldFile();
            refresh();
        });
        auto *layout = new QVBoxLayout(this);
        layout->addWidget(m_on);
        layout->addWidget(m_table, 1);
        layout->addWidget(new QLabel("Keys plugins use (Accelerator); these win over the keypad:"));
        layout->addWidget(m_plugins);
        auto *row = new QHBoxLayout;
        row->addStretch();
        row->addWidget(save);
        layout->addLayout(row);
        refresh();
    }
    void refresh() override
    {
        m_on->setChecked(m_world->keypadOn());
        for (int r = 0; r < 15; ++r) {
            const QString key = World::keypadKeys()[r];
            auto *label = new QTableWidgetItem("Numpad " + key);
            label->setFlags(Qt::ItemIsEnabled);
            m_table->setItem(r, 0, label);
            m_table->setItem(r, 1, new QTableWidgetItem(m_world->keypad.value(key)));
            m_table->setItem(r, 2, new QTableWidgetItem(m_world->keypad.value("Ctrl+" + key)));
        }
        m_table->resizeColumnToContents(0);
        QStringList world;   // the keypad's and the macros' own accelerators, left out of the plugins' list
        for (const World::WorldKey &k : m_world->worldKeys()) world << k.key.toLower() + " = " + k.send;
        QStringList used;
        for (const QString &a : m_world->view ? m_world->view->accelerators() : QStringList())
            if (!world.contains(a)) used << a;
        m_plugins->setPlainText(used.isEmpty() ? "(none)" : used.join('\n'));
    }

private:
    World *m_world;
    QCheckBox *m_on;
    QTableWidget *m_table;
    QPlainTextEdit *m_plugins;
};

// The macros with a key (MUSHclient's Configure > Macros): the F-keys and the named ones MUSHclient binds
// (look Ctrl+L, ...): a command, and what the key does with it. Named ones without a key are kept as they are.
class MacrosPage : public Page {
public:
    explicit MacrosPage(World *world) : m_world(world)
    {
        const int rows = int(World::macroKeys().size());
        m_table = new QTableWidget(rows, 3);
        m_table->setHorizontalHeaderLabels({"Key", "Command", "Does"});
        m_table->verticalHeader()->hide();
        m_table->horizontalHeader()->setSectionResizeMode(1, QHeaderView::Stretch);
        for (int r = 0; r < rows; ++r) {
            const QString name = World::macroKeys()[r], key = World::macroAccelerator(name);
            auto *label = new QTableWidgetItem(key == name ? key : key + "  (" + name + ")");   // "Ctrl+L  (look)"
            label->setFlags(Qt::ItemIsEnabled);
            m_table->setItem(r, 0, label);
            auto *does = new QComboBox;
            does->addItem("Send now", "send_now");
            does->addItem("Replace the command line", "replace");
            does->addItem("Insert at the cursor", "insert");
            m_table->setCellWidget(r, 2, does);
        }
        auto *save = new QPushButton("Save");
        save->setToolTip("Use these keys now and save them into the world file");
        connect(save, &QPushButton::clicked, this, [this] {
            for (int r = 0; r < m_table->rowCount(); ++r) {
                const QString name = World::macroKeys()[r], send = m_table->item(r, 1)->text();   // not trimmed: "say " waits for the rest
                const QString type = static_cast<QComboBox *>(m_table->cellWidget(r, 2))->currentData().toString();
                auto it = std::find_if(m_world->macros.begin(), m_world->macros.end(), [&](const World::Macro &m) { return m.name == name; });
                if (send.isEmpty()) { if (it != m_world->macros.end()) m_world->macros.erase(it); }
                else if (it != m_world->macros.end()) { it->send = send; it->type = type; }
                else m_world->macros.append({name, type, send});
            }
            if (m_world->view) m_world->view->applyWorldKeys();
            m_world->saveWorldFile();
        });
        auto *note = new QLabel("A plugin's key wins over a macro (Keys tab). On a Mac laptop, hold Fn for the "
                                "F-keys, unless they are set as standard function keys in the keyboard settings.");
        note->setWordWrap(true);
        auto *layout = new QVBoxLayout(this);
        layout->addWidget(m_table, 1);
        layout->addWidget(note);
        auto *row = new QHBoxLayout;
        row->addStretch();
        row->addWidget(save);
        layout->addLayout(row);
        refresh();
    }
    void refresh() override
    {
        for (int r = 0; r < m_table->rowCount(); ++r) {
            World::Macro m{World::macroKeys()[r], "send_now", QString()};
            for (const World::Macro &f : m_world->macros) if (f.name == m.name) m = f;
            m_table->setItem(r, 1, new QTableWidgetItem(m.send));
            auto *does = static_cast<QComboBox *>(m_table->cellWidget(r, 2));
            does->setCurrentIndex(qMax(0, does->findData(m.type)));
        }
        m_table->resizeColumnToContents(0);
        m_table->resizeColumnToContents(2);
    }

private:
    World *m_world;
    QTableWidget *m_table;
};

// The output buffer (MUSHclient's Configure > Output: lines in the output buffer).
class OutputPage : public Page {
public:
    explicit OutputPage(World *world) : m_world(world)
    {
        m_lines = new QSpinBox;
        m_lines->setRange(200, 500000);
        m_lines->setSingleStep(1000);
        m_lines->setGroupSeparatorShown(true);
        auto *save = new QPushButton("Save");
        save->setToolTip("Use it now and save it into the world file");
        connect(save, &QPushButton::clicked, this, [this] {
            m_world->options["max_output_lines"] = QString::number(m_lines->value());
            m_world->applyOutputLines();
            m_world->saveWorldFile();
        });
        auto *form = new QFormLayout;
        form->addRow("Lines in output buffer", m_lines);
        auto *note = new QLabel("How many lines you can scroll back (200 to 500,000; MUSHclient's default is 5,000). "
                                "Fewer lines drops the oldest at once.");
        note->setWordWrap(true);
        auto *layout = new QVBoxLayout(this);
        layout->addLayout(form);
        layout->addWidget(note);
        layout->addStretch();
        auto *row = new QHBoxLayout;
        row->addStretch();
        row->addWidget(save);
        layout->addLayout(row);
        refresh();
    }
    void refresh() override { m_lines->setValue(m_world->outputLines()); }

private:
    World *m_world;
    QSpinBox *m_lines;
};

// The ANSI palette (MUSHclient's Configure > ANSI Colours): the 8 normal and 8 bold colours the MUD's
// colour codes show as. A swatch opens a colour picker; Save uses them for new text and saves them.
class AnsiColoursPage : public Page {
public:
    explicit AnsiColoursPage(World *world) : m_world(world)
    {
        static const char *names[8] = {"Black", "Red", "Green", "Yellow", "Blue", "Magenta", "Cyan", "White"};
        auto *grid = new QGridLayout;
        for (int i = 0; i < 16; ++i) {
            if (i % 8 == 0) grid->addWidget(new QLabel(i ? "Bold" : "Normal"), i / 8 + 1, 0);
            if (i < 8) grid->addWidget(new QLabel(QString::number(i + 1)), 0, i + 1, Qt::AlignHCenter);
            auto *swatch = m_swatch[i] = new QPushButton;
            swatch->setFixedSize(36, 28);
            swatch->setAutoDefault(false);
            swatch->setToolTip(QString("%1 %2").arg(i < 8 ? "Normal" : "Bold", names[i % 8]));
            connect(swatch, &QPushButton::clicked, this, [this, i] {
                const QColor c = QColorDialog::getColor(m_colour[i], this, m_swatch[i]->toolTip());
                if (c.isValid()) setColour(i, c);
            });
            grid->addWidget(swatch, i / 8 + 1, i % 8 + 1);
        }
        grid->setColumnStretch(9, 1);
        auto *defaults = new QPushButton("Defaults");
        defaults->setToolTip("MUSHclient's own colours (Save to use them)");
        connect(defaults, &QPushButton::clicked, this, [this] {
            for (int i = 0; i < 16; ++i) setColour(i, AnsiParser::defaultPaletteColour(i));
        });
        auto *save = new QPushButton("Save");
        save->setToolTip("Use them now and save them into the world file");
        connect(save, &QPushButton::clicked, this, [this] {
            for (int i = 0; i < 16; ++i) AnsiParser::setPaletteColour(i, m_colour[i]);
            m_world->saveWorldFile();
        });
        auto *note = new QLabel("The colours the MUD's colour codes show as. New text uses them; text already on the "
                                "screen keeps its colours.");
        note->setWordWrap(true);
        auto *layout = new QVBoxLayout(this);
        layout->addLayout(grid);
        layout->addWidget(note);
        layout->addStretch();
        auto *row = new QHBoxLayout;
        row->addWidget(defaults);
        row->addStretch();
        row->addWidget(save);
        layout->addLayout(row);
        refresh();
    }
    void refresh() override { for (int i = 0; i < 16; ++i) setColour(i, AnsiParser::paletteColour(i)); }

private:
    void setColour(int i, const QColor &c)
    {
        m_colour[i] = c;
        m_swatch[i]->setStyleSheet(QString("background: %1; border: 1px solid gray;").arg(c.name()));
    }
    World *m_world;
    QPushButton *m_swatch[16];
    QColor m_colour[16];
};

// Logging (MUSHclient's Configure > Logging): the automatic log on connect, which lines go in, and
// what goes in front of each line. File > Log Session's job is done by OpenLog.
class LoggingPage : public Page {
public:
    explicit LoggingPage(World *world) : m_world(world)
    {
        m_file = new QLineEdit;
        m_file->setPlaceholderText("empty = off, e.g. %Laardwolf %Y-%m-%d.txt");
        auto *browse = new QPushButton("Browse...");
        connect(browse, &QPushButton::clicked, this, [this] {   // a sheet on this window, as Plugins > Add...
            auto *picker = new QFileDialog(this, "Automatic log file", m_world->appDir + "logs/", "Text files (*.txt);;All files (*)");
            picker->setAcceptMode(QFileDialog::AcceptSave);
            picker->setOption(QFileDialog::DontConfirmOverwrite);
            picker->setAttribute(Qt::WA_DeleteOnClose);
            connect(picker, &QFileDialog::fileSelected, this, [this](const QString &f) {
                m_file->setText(f.startsWith(m_world->appDir) ? f.mid(m_world->appDir.size()) : f);
            });
            picker->open();
        });
        auto *fileRow = new QHBoxLayout;
        fileRow->addWidget(m_file, 1);
        fileRow->addWidget(browse);
        m_worldName = new QCheckBox("Write the world name and date at the top");
        m_output = new QCheckBox("Output");
        m_input = new QCheckBox("Commands");
        m_notes = new QCheckBox("Notes");
        auto *kinds = new QHBoxLayout;
        for (QCheckBox *c : {m_output, m_input, m_notes}) kinds->addWidget(c);
        kinds->addStretch();
        for (QLineEdit *&e : m_preamble) e = new QLineEdit;
        auto *save = new QPushButton("Save");
        save->setToolTip("Used from the next connection on; saved into the world file");
        connect(save, &QPushButton::clicked, this, [this] {
            QMap<QString, QString> &o = m_world->options;
            o["auto_log_file_name"] = m_file->text().trimmed();
            o["write_world_name_to_log"] = m_worldName->isChecked() ? "y" : "n";
            o["log_output"] = m_output->isChecked() ? "y" : "n";
            o["log_input"] = m_input->isChecked() ? "y" : "n";
            o["log_notes"] = m_notes->isChecked() ? "y" : "n";
            for (int i = 0; i < 3; ++i) o["log_line_preamble_" + kKinds[i]] = m_preamble[i]->text();
            m_world->saveWorldFile();
        });
        auto *form = new QFormLayout;
        form->addRow("Automatically log to this file", fileRow);
        form->addRow("", m_worldName);
        form->addRow("What to log", kinds);
        form->addRow("Before each output line", m_preamble[0]);
        form->addRow("Before each command", m_preamble[1]);
        form->addRow("Before each note", m_preamble[2]);
        auto *note = new QLabel(
            "As MUSHclient: the automatic log opens each time Murmur connects and is added to, never replaced. "
            "In the file name <b>%N</b> is the world, <b>%P</b> the character, <b>%L</b> the logs folder; date "
            "codes such as <b>%Y-%m-%d</b> give a new file each day. A name without a folder is in the client "
            "folder. Before each line: time codes such as <b>[%H:%M:%S]</b>. "
            "A plugin can still open a log of its own with OpenLog.");
        note->setWordWrap(true);
        auto *layout = new QVBoxLayout(this);
        layout->addLayout(form);
        layout->addWidget(note);
        layout->addStretch();
        auto *row = new QHBoxLayout;
        row->addStretch();
        row->addWidget(save);
        layout->addLayout(row);
        refresh();
    }
    void refresh() override
    {
        const QMap<QString, QString> &o = m_world->options;
        m_file->setText(o.value("auto_log_file_name"));
        m_worldName->setChecked(m_world->optionOn("write_world_name_to_log"));
        m_output->setChecked(m_world->logs("output"));
        m_input->setChecked(m_world->logs("input"));
        m_notes->setChecked(m_world->logs("notes"));
        for (int i = 0; i < 3; ++i) m_preamble[i]->setText(o.value("log_line_preamble_" + kKinds[i]));
    }

private:
    inline static const QString kKinds[3] = {"output", "input", "notes"};
    World *m_world;
    QLineEdit *m_file;
    QCheckBox *m_worldName, *m_output, *m_input, *m_notes;
    QLineEdit *m_preamble[3];
};

// Auto-login (MUSHclient's Configure > Connecting). The game's own password is changed in the game.
class LoginPage : public Page {
public:
    explicit LoginPage(World *world) : m_world(world)
    {
        m_name = new QLineEdit;
        m_password = new QLineEdit;
        m_password->setEchoMode(QLineEdit::Password);
        auto *show = new QCheckBox("Show");
        connect(show, &QCheckBox::toggled, this, [this](bool on) { m_password->setEchoMode(on ? QLineEdit::Normal : QLineEdit::Password); });
        auto *passwordRow = new QHBoxLayout;
        passwordRow->addWidget(m_password, 1);
        passwordRow->addWidget(show);
        m_method = new QComboBox;
        m_method->addItem("None: I type them myself", 0);
        m_method->addItem("\"connect name password\" (MUSH style)", 1);
        m_method->addItem("The name, then the password (Aardwolf)", 2);
        m_text = new QPlainTextEdit;
        m_text->setPlaceholderText("Sent after logging in; %name% and %password% are filled in");
        m_text->setTabChangesFocus(true);
        auto *save = new QPushButton("Save");
        save->setToolTip("Used from the next connection on; saved into the world file");
        connect(save, &QPushButton::clicked, this, [this] {
            m_world->setLogin(m_name->text().trimmed(), m_password->text(), m_method->currentData().toInt(), m_text->toPlainText());
            m_world->saveWorldFile();
        });
        auto *form = new QFormLayout;
        form->addRow("Character", m_name);
        form->addRow("Password", passwordRow);
        form->addRow("Log in", m_method);
        form->addRow("Then send", m_text);
        auto *note = new QLabel(
            "This is what Murmur types for you when it connects. To change your password in the game, type "
            "<b>password &lt;old&gt; &lt;new&gt;</b> there, then put the new one here.<br><br>"
            "The world file keeps the password in base64, as MUSHclient does: scrambled, not encrypted. "
            "Anyone who can read the file can read it.");
        note->setWordWrap(true);
        auto *layout = new QVBoxLayout(this);
        layout->addLayout(form);
        layout->addWidget(note);
        layout->addStretch();
        auto *row = new QHBoxLayout;
        row->addStretch();
        row->addWidget(save);
        layout->addLayout(row);
        refresh();
    }
    void refresh() override
    {
        m_name->setText(m_world->loginName());
        m_password->setText(m_world->loginPassword());
        m_method->setCurrentIndex(qMax(0, m_method->findData(m_world->options.value("connect_method").toInt())));
        m_text->setPlainText(m_world->connectText);
    }

private:
    World *m_world;
    QLineEdit *m_name, *m_password;
    QComboBox *m_method;
    QPlainTextEdit *m_text;
};

} // namespace

ConfigDialog::ConfigDialog(World *world, QWidget *parent) : QDialog(parent)
{
    setWindowTitle("Configuration");
    const bool narrow = parent && parent->width() < 700;   // a phone: the form below the list
    resize(narrow ? parent->width() : 900, narrow ? parent->height() : 640);
    m_tabs = new QTabWidget;
    m_tabs->addTab(new ItemsPage(world, Aliases, narrow), "Aliases");
    m_tabs->addTab(new ItemsPage(world, Triggers, narrow), "Triggers");
    m_tabs->addTab(new ItemsPage(world, Timers, narrow), "Timers");
    m_tabs->addTab(new VariablesPage(world, narrow), "Variables");
    m_tabs->addTab(new KeysPage(world), "Keys");
    m_tabs->addTab(new MacrosPage(world), "Macros");
    m_tabs->addTab(new OutputPage(world), "Output");
    m_tabs->addTab(new AnsiColoursPage(world), "ANSI Colours");
    m_tabs->addTab(new LoggingPage(world), "Logging");
    m_tabs->addTab(new LoginPage(world), "Connecting");
    connect(m_tabs, &QTabWidget::currentChanged, this, [this](int i) { static_cast<Page *>(m_tabs->widget(i))->refresh(); });
    auto *close = new QPushButton("Close");
    close->setAutoDefault(false);
    connect(close, &QPushButton::clicked, this, &QDialog::close);
    auto *bottom = new QHBoxLayout;
    bottom->addWidget(new QLabel("The world's own settings; plugins keep theirs. Saved into the world file."));
    bottom->addStretch();
    bottom->addWidget(close);
    auto *layout = new QVBoxLayout(this);
    layout->addWidget(m_tabs);
    layout->addLayout(bottom);
}

void ConfigDialog::showTab(Tab tab)
{
    m_tabs->setCurrentIndex(tab);
    static_cast<Page *>(m_tabs->widget(tab))->refresh();   // a one-shot may have fired meanwhile
    show();
    raise();
    activateWindow();
}

QString ConfigDialog::runTest(Tab tab, const QString &text)
{
    showTab(tab);
    return static_cast<Page *>(m_tabs->widget(tab))->runTest(text);
}
