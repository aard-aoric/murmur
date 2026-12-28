// Plugins window (MUSHclient's File > Plugins): turn plugins on and off, add, remove, reload, read
// their description and commands; make a new one, edit and test one. Lasting choices go to plugins.ini (World::savePluginChoices).
#pragma once
#include <QDialog>

class QPlainTextEdit;
class QTableWidget;
class World;

class PluginsDialog : public QDialog {
    Q_OBJECT
public:
    PluginsDialog(World *world, QWidget *parent);

private:
    void refresh(bool collect = false);   // the table from the loaded plugins; collect = garbage first
    void collectGarbage();
    void showEvent(QShowEvent *event) override;
    QString selectedId() const;
    void add();
    void addFile(const QString &path);   // loads it and keeps it in the list for next time
    void remove();
    void reload();
    void showInfo();
    void showCommands();   // the selected plugin's aliases as typed
    void create();            // New...
    void edit();
    void test();
    void openInEditor(const QString &file);
    QPlainTextEdit *showText(const QString &title, const QString &content);   // a read-only text window

    World *m_world;
    QTableWidget *m_table;
    bool m_filling = false;   // refresh() is setting the checkboxes: not a click
};
