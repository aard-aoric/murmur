#pragma once
// A MUSHclient notepad: a text window that plugins write into by title (AppendToNotepad, ...),
// one top-level window each. MUSHclient's notepads are windows inside its main window.
#include <QPlainTextEdit>

class View;

class Notepad : public QPlainTextEdit {
    Q_OBJECT
public:
    Notepad(const QString &title, QWidget *mainWindow);
    // The open notepad with this title (any case), oldest first, as MUSHclient's FindNotepad
    static Notepad *find(const View *view, const QString &title);
    // AppendToNotepad / ReplaceNotepad: writes into the notepad, or makes one (shown, not activated)
    static bool write(View *view, const QString &title, const QString &text, bool replace);

    void write(const QString &text, bool replace);
    QString text() const;   // as a Windows edit control gives it: lines end in \r\n
    int length() const;     // of text(), without building it
    bool save(QString file, bool makeDefault);
    bool askSave();         // offers to save changes (NotepadSaveMethod); false = the user cancelled
    void activate();

    const QString title;
    int saveMethod = 0;     // 0 offer when changed, 1 always offer (the same here), 2 never offer
    QString fileName;       // SaveNotepad's default file

protected:
    void closeEvent(QCloseEvent *e) override;
};
