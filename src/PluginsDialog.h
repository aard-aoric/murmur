// Plugins window (MUSHclient's File > Plugins): turn plugins on and off, add, remove, reload, read
// their description. Lasting choices go to plugins.ini (World::savePluginChoices).
#pragma once
#include <QDialog>

class QTableWidget;
class World;

class PluginsDialog : public QDialog {
    Q_OBJECT
public:
    PluginsDialog(World *world, QWidget *parent);

private:
    void refresh();           // the table from the loaded plugins
    QString selectedId() const;
    void add();
    void remove();
    void reload();
    void showInfo();

    World *m_world;
    QTableWidget *m_table;
    bool m_filling = false;   // refresh() is setting the checkboxes: not a click
};
