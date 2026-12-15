#include "PluginsDialog.h"
#include "Plugin.h"
#include "World.h"

#include <QFileDialog>
#include <QFileInfo>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QMessageBox>
#include <QPlainTextEdit>
#include <QPushButton>
#include <QTableWidget>
#include <QTimer>
#include <QVBoxLayout>

namespace {
enum Column { On, Name, Version, File, Purpose };
}

PluginsDialog::PluginsDialog(World *world, QWidget *parent) : QDialog(parent), m_world(world)
{
    setWindowTitle("Plugins");
    resize(760, 460);
    m_table = new QTableWidget(0, 5, this);
    m_table->setHorizontalHeaderLabels({"On", "Name", "Version", "File", "Purpose"});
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
    button("Add...", "Load a plugin file; it is loaded again next time", &PluginsDialog::add);
    button("Remove", "Unload the selected plugin; it is not loaded next time", &PluginsDialog::remove);
    button("Reload", "Load the selected plugin's file again (after editing it)", &PluginsDialog::reload);
    button("Info", "The selected plugin's description", &PluginsDialog::showInfo);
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
    connect(world, &World::pluginsChanged, this, &PluginsDialog::refresh);
    refresh();
}

void PluginsDialog::refresh()
{
    const QString keep = selectedId();
    m_filling = true;
    m_table->setRowCount(0);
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
        m_table->setItem(row, Purpose, new QTableWidgetItem(p->purpose));
        if (p->id == keep) m_table->selectRow(row);
    }
    m_table->resizeColumnsToContents();
    m_filling = false;
}

QString PluginsDialog::selectedId() const
{
    const QList<QTableWidgetItem *> items = m_table->selectedItems();
    if (items.isEmpty()) return QString();
    const QTableWidgetItem *on = m_table->item(items.first()->row(), On);
    return on ? on->data(Qt::UserRole).toString() : QString();
}

void PluginsDialog::add()
{
    const QString path = QFileDialog::getOpenFileName(this, "Add plugin", m_world->pluginsDir, "Plugins (*.xml)");
    if (path.isEmpty() || !m_world->loadPlugin(path)) return;   // a failed load shows its error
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

void PluginsDialog::showInfo()
{
    const Plugin *p = m_world->plugin(selectedId());
    if (!p) return;
    auto *info = new QDialog(this);
    info->setAttribute(Qt::WA_DeleteOnClose);
    info->setWindowTitle(p->name);
    info->resize(640, 420);
    auto *text = new QPlainTextEdit(info);
    text->setReadOnly(true);
    text->setPlainText(QString("%1 %2 by %3\nid %4\nfile %5\n\n%6\n\n%7")
        .arg(p->name, p->versionText, p->author, p->id, p->file,
             p->purpose, p->description));
    (new QVBoxLayout(info))->addWidget(text);
    info->show();
}
