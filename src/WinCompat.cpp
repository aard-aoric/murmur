// Windows functions some Aardwolf package plugins call through LuaJIT's ffi.C (the GMCP mapper's
// database backup). ffi.C finds functions by name in the running program, so Murmur provides
// them, with Windows' behaviour: backslash paths and Windows error numbers from GetLastError.
#include "WinCompat.h"
#include <QByteArray>
#include <QDir>
#include <QDirIterator>
#include <QFile>
#include <QFileInfo>
#include <QStringList>
#include <cerrno>
#include <sys/stat.h>

#define WIN_EXPORT extern "C" __attribute__((visibility("default"), used))

namespace {
thread_local unsigned long lastError = 0;
enum { ERROR_FILE_NOT_FOUND = 2, ERROR_PATH_NOT_FOUND = 3, ERROR_ACCESS_DENIED = 5,
       ERROR_FILE_EXISTS = 80, ERROR_ALREADY_EXISTS = 183 };

QByteArray macPath(const char *windowsPath) { return ::macPath(QString::fromUtf8(windowsPath ? windowsPath : "")).toUtf8(); }

// cmd's words: "quoted strings" or plain words
QStringList cmdWords(const QString &line)
{
    QStringList words;
    QString word;
    bool quoted = false, any = false;
    for (const QChar c : line) {
        if (c == '"') { quoted = !quoted; any = true; }
        else if (c.isSpace() && !quoted) { if (any) words << word; word.clear(); any = false; }
        else { word += c; any = true; }
    }
    if (any) words << word;
    return words;
}

bool copyTree(const QString &from, const QString &to)
{
    if (!QDir().mkpath(to)) return false;
    QDirIterator it(from, QDir::AllEntries | QDir::Hidden | QDir::NoDotAndDotDot, QDirIterator::Subdirectories);
    while (it.hasNext()) {
        const QString src = it.next();
        const QString dst = to + "/" + QDir(from).relativeFilePath(src);
        if (it.fileInfo().isDir()) { if (!QDir().mkpath(dst)) return false; }
        else { QFile::remove(dst); if (!QFile::copy(src, dst)) return false; }
    }
    return true;
}
} // namespace

QString macPath(const QString &windowsPath)
{
    QString p = windowsPath;
    p.replace('\\', '/');
    if (p.size() >= 3 && p[0].toUpper() == 'Z' && p[1] == ':' && p[2] == '/') p.remove(0, 2);   // Wine's Z: = /
    while (p.size() > 1 && p.endsWith('/')) p.chop(1);
    return p;
}

QString onDisk(const QString &path)
{
    if (path.isEmpty() || QFileInfo::exists(path)) return path;
    const QString clean = QDir::cleanPath(path);
    const QFileInfo fi(clean);
    const QString parent = fi.path(), name = fi.fileName();
    if (parent == clean || name.isEmpty()) return path;   // the root, or nothing left to match
    const QString dir = QFileInfo::exists(parent) ? parent : onDisk(parent);
    if (!QFileInfo(dir).isDir()) return path;
    const QStringList entries = QDir(dir).entryList(QDir::AllEntries | QDir::Hidden | QDir::System | QDir::NoDotAndDotDot);
    for (const QString &e : entries)
        if (e.compare(name, Qt::CaseInsensitive) == 0) return dir + "/" + e;
    return dir + "/" + name;
}

bool runCmd(const QString &commandLine, QString *error)
{
    QStringList w = cmdWords(commandLine);
    if (w.size() >= 2 && w[w.size() - 2] == ">" && w.last().toLower() == "nul") w.resize(w.size() - 2);
    else if (!w.isEmpty() && w.last().toLower() == ">nul") w.removeLast();
    if (w.size() >= 4 && w[0].toLower() == "if" && w[1].toLower() == "not" && w[2].toLower() == "exist") {
        if (QFileInfo::exists(macPath(w[3]))) return true;
        w = w.mid(4);
    }
    const QString verb = w.value(0).toLower();
    QStringList args;   // paths, without switches
    for (const QString &a : w.mid(1)) if (!a.startsWith('/') || a.size() > 2) args << macPath(a);
    bool ok = false;
    if ((verb == "mkdir" || verb == "md") && args.size() == 1) ok = QDir().mkpath(args[0]);
    else if ((verb == "rmdir" || verb == "rd") && args.size() == 1) ok = QDir(args[0]).removeRecursively();
    else if ((verb == "rename" || verb == "ren") && args.size() == 2) {
        // Windows takes a bare new name in the same folder; a full path is accepted too
        const QString to = args[1].contains('/') ? args[1] : QFileInfo(args[0]).dir().filePath(args[1]);
        ok = QDir().rename(args[0], to);
    } else if (verb == "xcopy" && args.size() == 2) ok = copyTree(args[0], args[1]);
    else if (verb == "copy" && args.size() == 2) { QFile::remove(args[1]); ok = QFile::copy(args[0], args[1]); }
    else { if (error) *error = "cmd command not supported in Murmur: " + commandLine; return false; }
    if (!ok && error) *error = "cmd command failed: " + commandLine;
    return ok;
}

WIN_EXPORT unsigned long GetLastError(void) { return lastError; }

WIN_EXPORT bool CreateDirectoryA(const char *path, void * /*securityAttributes*/)
{
    if (::mkdir(macPath(path).constData(), 0755) == 0) { lastError = 0; return true; }
    lastError = errno == EEXIST ? ERROR_ALREADY_EXISTS : errno == ENOENT ? ERROR_PATH_NOT_FOUND : ERROR_ACCESS_DENIED;
    return false;
}

WIN_EXPORT bool CopyFileA(const char *from, const char *to, bool failIfExists)
{
    const QString src = QString::fromUtf8(macPath(from)), dst = QString::fromUtf8(macPath(to));
    if (!QFile::exists(src)) { lastError = ERROR_FILE_NOT_FOUND; return false; }
    if (QFile::exists(dst)) {
        if (failIfExists) { lastError = ERROR_FILE_EXISTS; return false; }
        QFile::remove(dst);
    }
    if (!QFile::copy(src, dst)) { lastError = ERROR_ACCESS_DENIED; return false; }
    lastError = 0;
    return true;
}
