#include "Notepad.h"
#include "World.h"

#include <QCloseEvent>
#include <QFile>
#include <QFileDialog>
#include <QFontDatabase>
#include <QMessageBox>

Notepad::Notepad(const QString &title, QWidget *mainWindow) : QPlainTextEdit(mainWindow), title(title)
{
    setWindowFlag(Qt::Window);   // its own window, closed with the main one
    setAttribute(Qt::WA_DeleteOnClose);
    setWindowTitle(title);
    setFont(QFontDatabase::systemFont(QFontDatabase::FixedFont));
    resize(640, 360);
}

Notepad *Notepad::find(const View *view, const QString &title)
{
    if (!view) return nullptr;
    for (Notepad *n : view->notepads())
        if (n->title.compare(title, Qt::CaseInsensitive) == 0) return n;
    return nullptr;
}

bool Notepad::write(View *view, const QString &title, const QString &text, bool replace)
{
    if (!view) return false;
    Notepad *n = find(view, title);
    if (!n) n = view->newNotepad(title, false);
    n->write(text, replace);
    return true;
}

void Notepad::write(const QString &text, bool replace)
{
    QTextCursor c(document());
    if (replace) c.select(QTextCursor::Document);
    else c.movePosition(QTextCursor::End);
    c.insertText(QString(text).replace("\r\n", "\n"));
    if (!replace) moveCursor(QTextCursor::End);   // follows the new text, as MUSHclient's
}

QString Notepad::text() const { return toPlainText().replace('\n', "\r\n"); }

// characterCount counts each line break once, plus one at the end; text() has two per break
int Notepad::length() const { return document()->characterCount() - 1 + document()->blockCount() - 1; }

// An empty file name: the notepad's own file, else ask. makeDefault: the file becomes its own file.
bool Notepad::save(QString file, bool makeDefault)
{
    if (file.isEmpty()) file = fileName;
    if (file.isEmpty()) {
        file = QFileDialog::getSaveFileName(this, "Save " + title, title + ".txt");
        if (file.isEmpty()) return false;
        makeDefault = true;
    }
    QFile f(file);
    if (!f.open(QIODevice::WriteOnly | QIODevice::Truncate)) return false;
    f.write(toPlainText().toUtf8());
    if (makeDefault) fileName = file;
    document()->setModified(false);
    return true;
}

// As MUSHclient: nothing to ask for an empty or unchanged notepad, or with save method 2.
// Text that plugins write counts as a change.
bool Notepad::askSave()
{
    if (saveMethod == 2 || document()->isEmpty() || !document()->isModified()) return true;
    const auto answer = QMessageBox::question(this, "Murmur", QString("Save changes to the notepad \"%1\"?").arg(title),
                                              QMessageBox::Save | QMessageBox::Discard | QMessageBox::Cancel);
    if (answer == QMessageBox::Save) return save(QString(), false);
    return answer == QMessageBox::Discard;
}

void Notepad::activate()
{
    show();
    raise();
    activateWindow();
}

// Only when the user closes it: a quit (SIGTERM, --check, the test timer) must never wait on a question
void Notepad::closeEvent(QCloseEvent *e)
{
    if (!e->spontaneous() || askSave()) e->accept();
    else e->ignore();
}
