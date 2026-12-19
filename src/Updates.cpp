#include "Updates.h"

#include <QDir>
#include <QMessageBox>
#include <QProcess>
#include <QWidget>

namespace {

// The clone Murmur was built from (CMake); MURMUR_SOURCE_DIR in the environment wins (tests)
QString sourceDir() { return qEnvironmentVariable("MURMUR_SOURCE_DIR", QStringLiteral(MURMUR_SOURCE_DIR)); }

// git with these arguments in the clone, without blocking the game; done gets whether it worked
// and its output (stderr too: git's own explanation when it fails)
void git(QWidget *parent, const QStringList &args, const std::function<void(bool, const QString &)> &done)
{
    auto *p = new QProcess(parent);
    p->setWorkingDirectory(sourceDir());
    p->setProcessChannelMode(QProcess::MergedChannels);
    QObject::connect(p, &QProcess::finished, p, [p, done](int code, QProcess::ExitStatus status) {
        done(status == QProcess::NormalExit && code == 0, QString::fromUtf8(p->readAll()).trimmed());
        p->deleteLater();
    });
    QObject::connect(p, &QProcess::errorOccurred, p, [p, done](QProcess::ProcessError e) {
        if (e != QProcess::FailedToStart) return;
        done(false, "git could not be started: is it installed?");
        p->deleteLater();
    });
    p->start("git", args);
}

} // namespace

void Updates::check(QWidget *parent, const std::function<void(const QString &)> &report)
{
    auto tell = [parent, report](bool problem, const QString &text) {
        if (report) report(text);
        else if (problem) QMessageBox::warning(parent, "Check for Updates", text);
        else QMessageBox::information(parent, "Check for Updates", text);
    };
    if (!QDir(sourceDir() + "/.git").exists()) {
        tell(true, "The Murmur folder it was built from is not there any more:\n" + sourceDir() +
                   "\n\nMoved it? In its new place, delete its build folder and run quick-start/build.sh.");
        return;
    }
    git(parent, {"fetch", "--quiet"}, [=](bool ok, const QString &out) {
        if (!ok) { tell(true, "Could not ask GitHub for updates:\n\n" + out); return; }
        git(parent, {"log", "--oneline", "--no-decorate", "HEAD..@{u}"}, [=](bool ok, const QString &out) {
            if (!ok) { tell(true, "Could not list the updates:\n\n" + out); return; }
            const QStringList news = out.split('\n', Qt::SkipEmptyParts);
            if (news.isEmpty()) { tell(false, "Murmur " MURMUR_VERSION " is up to date."); return; }
            QString list = news.mid(0, 15).join('\n');
            if (news.size() > 15) list += QString("\n... and %1 more").arg(news.size() - 15);
            const QString text = QString("You have Murmur " MURMUR_VERSION ". %1 update%2 on GitHub:\n\n%3").arg(news.size()).arg(news.size() == 1 ? "" : "s", list);
            if (report) { report(text); return; }
            if (QMessageBox::question(parent, "Check for Updates", text + "\n\nUpdate now?") != QMessageBox::Yes) return;
            git(parent, {"pull", "--ff-only", "--quiet"}, [=](bool ok, const QString &out) {
                if (!ok) tell(true, "The update did not go through (nothing was changed):\n\n" + out);
                else tell(false, "Updated. Quit Murmur and start it again: it rebuilds itself as it starts "
                                 "(run.sh, or the Desktop shortcut).");
            });
        });
    });
}
