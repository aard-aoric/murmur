// Windows behaviour some plugins expect (see WinCompat.cpp).
#pragma once
#include <QString>

// A Windows or Wine path (backslashes, Z:\) as a local path.
QString macPath(const QString &windowsPath);

// The path as it is on disk. Windows ignores the case of file names and plugins rely on it
// (require "pairsByKeys" finds pairsbykeys.lua); Linux does not. When the exact path is missing,
// each name in it is matched ignoring case. A missing last name keeps its spelling (a file about
// to be written); a path whose folders cannot be found comes back unchanged. macOS ignores case
// already, so there the exact path exists and comes straight back.
QString onDisk(const QString &path);

// Runs the Windows "cmd /C" command lines plugins use (DINV): if not exist, mkdir, rename,
// xcopy /E /I, rmdir /s /q, copy; "> nul" is ignored. *error says why it failed or what is missing.
bool runCmd(const QString &commandLine, QString *error);
