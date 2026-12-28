// Output window + command line.
#pragma once
#include "Ansi.h"
#include "World.h"
#include <QMap>
#include <QLineEdit>
#include <QMainWindow>
#include <QPlainTextEdit>
#include <QStringList>

class QShortcut;

class CommandLine : public QLineEdit {
    Q_OBJECT
public:
    using QLineEdit::QLineEdit;
    void remember(const QString &command);
    const QStringList &history() const { return m_history; }   // oldest first
protected:
    void keyPressEvent(QKeyEvent *e) override;   // up/down = history
    bool event(QEvent *e) override;               // keys with an accelerator are not typed
private:
    QShortcut *acceleratorFor(QKeyEvent *e) const;
    QStringList m_history;
    int m_pos = 0;
};

class OutputArea;
class PluginsDialog;
class ConfigDialog;

class MainWindow : public QMainWindow, public View {
    Q_OBJECT
public:
    explicit MainWindow(World *world);

    // View (what the Lua API reaches in the window)
    QString commandText() const override { return m_input->text(); }
    QStringList commandHistory() const override { return m_input->history(); }
    void setCommandText(const QString &text) override { m_input->setText(text); }
    QString pasteCommand(const QString &text) override { const QString was = m_input->selectedText(); m_input->insert(text); return was; }
    void selectCommand(int first, int last) override;
    QPair<int, int> commandSelection() const override;
    int commandCursor() const override { return m_input->cursorPosition() + 1; }
    bool commandFocused() const override { return m_input->hasFocus(); }
    void setCommandHeight(int pixels) override;
    int commandHeight() const override { return m_input->isVisible() ? m_input->height() : 0; }
    void setStatus(const QString &text) override;
    bool doCommand(const QString &name) override;
    void setAccelerator(const QString &key, const QString &send, int sendTo, const QString &pluginId) override;
    QStringList accelerators() const override;
    QList<Notepad *> notepads() const override;
    Notepad *newNotepad(const QString &title, bool activate) override;
    void applyWorldKeys() override;
    void applyOutputLines() override;
    void deleteLastLines(int count) override;
    void deleteOutput() override;
    void addToHistory(const QString &command) override { m_input->remember(command); }
    Selection outputSelection() const override;
    void setOutputSelection(const Selection &s) override;
    int scrollPosition() const override;
    void setScroll(int position, bool barVisible) override;
    bool scrollBarVisible() const override;
    void setPaused(bool paused) override { m_paused = paused; }
    bool paused() const override { return m_paused; }
    const char *setBackgroundImage(const QString &file, int mode) override;
    int outputFontHeight() const override;
    int outputRowCount() const override;
    QSize inputFontSize() const override;
    QString outputText() const { return m_output->toPlainText(); }
    QWidget *outputArea() const;

protected:
    bool eventFilter(QObject *watched, QEvent *event) override;   // link clicks + hover
    void closeEvent(QCloseEvent *e) override;                     // remembers the window's size and place

private:
    void appendRun(const QString &text, const Style &style);
    void newline();
    void rule();          // NoteHr: the last (empty) line drawn as a horizontal rule
    void showAbout();   // Help > About Murmur
    void clearOutput();   // asks first (Display > Clear Output Buffer)
    void sendTyped(const QString &typed, bool fromInput);
    bool atEnd() const;
    void mudLineDone(long line, bool omit);
    int endPosition() const;
    void makeActions();                          // Edit / View menu actions, shared with the output's right-click menu
    void showOutputMenu(const QPoint &globalPos);
    void find(bool again);
    void setOutputFont(const QString &family, int points);   // applies it and remembers it (window.ini)
    void showPointer(bool on);                   // View > Mouse Pointer (murmur.ini/window.ini mouse_pointer)
    void say(const QString &text);               // Murmur's own message: the output and the status bar
    void editConnection();                       // Connection Settings: host and port, kept in window.ini
    void phoneSettings();
    void soundOutputMenu(QMenu *menu);   // View > Sound Output                        // murmur.ini [display] scrollbar_width
    void inputRectCue();                         // [sound] cue_file: where the input bar is (the phone opens its keyboard on a tap there)

    World *m_world;
    OutputArea *m_area;
    PluginsDialog *m_plugins = nullptr;   // the Plugins window, made on first use
    ConfigDialog *m_config = nullptr;     // the Configuration window, made on first use
public:
    ConfigDialog *configDialog();         // made on first use (the Configure menu, DoCommand, tests)
private:
    bool m_paused = false;
    int m_endGap = 0;   // the scroll bar's maximum less its value when the end was last seen (0.18.6)
    void clipToEnd(int rows);   // let go within rows of the end: back to the end (0.18.6)
    static constexpr int kClipPx = 32;   // a scroll bar's last pixels that count as its end: about a fingertip (0.18.7)
    QAction *m_copy, *m_copyHtml, *m_selectAll, *m_find, *m_findNext, *m_font, *m_clearOutput, *m_bigger, *m_smaller, *m_pluginsAct, *m_saveStateAct, *m_pointer;
    QString m_findText;
    struct Accel { QShortcut *shortcut; QString send; int sendTo; QString pluginId; };
    bool macroGoesAhead(const QString &id, const QString &send, int sendTo);   // quit and replace-typing questions
    QMap<QString, Accel> m_accels;
    QStringList m_worldKeys;   // ids of the accelerators applyWorldKeys set   // by MUSHclient key name
    QPlainTextEdit *m_output;
    CommandLine *m_input;
    struct LineRange { int start = -1, end = -1; };   // document positions of a piece of a MUD line
    // lines whose triggers have not finished (normally one); a note printed while a line was
    // arriving splits it in pieces, and an omitted line takes only its own pieces off the screen
    QMap<long, QList<LineRange>> m_lines;
};
