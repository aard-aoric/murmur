// Check for Updates (the Murmur menu on macOS, Help elsewhere): Murmur is a git clone of its
// GitHub repository, so updates are that repository's new commits. Runs only when asked.
#pragma once
#include <QString>
#include <functional>

class QWidget;

namespace Updates {
// Fetches, lists what is new and offers to pull it (git pull --ff-only: never merges or
// overwrites local changes). With report (tests: --check-updates), the result goes there
// instead: no windows, nothing pulled.
void check(QWidget *parent, const std::function<void(const QString &)> &report = {});
}
