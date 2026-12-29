// Configuration window (MUSHclient's Configure > Aliases / Triggers / Timers / Keypad / Macros /
// Output / ANSI Colours / Logging / Connecting): the world's own items, with a test on the Aliases and
// Triggers tabs, its keypad, F-key macros, output buffer, ANSI colours, logging and auto-login.
// Changes are saved into the world file.
#pragma once
#include <QDialog>

class QTabWidget;
class World;

class ConfigDialog : public QDialog {
    Q_OBJECT
public:
    enum Tab { Aliases, Triggers, Timers, Keys, Macros, Output, AnsiColours, Logging, Connecting };
    ConfigDialog(World *world, QWidget *parent);
    void showTab(Tab tab);
    // Tests (--config): types the text into the tab's test box, presses Test, returns what it shows
    QString runTest(Tab tab, const QString &text);

private:
    QTabWidget *m_tabs;
};
