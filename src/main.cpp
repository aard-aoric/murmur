// Murmur: a native macOS and Linux client that runs MUSHclient plugins.
// The working directory is the client directory (GetInfo(66)), like MUSHclient's install folder:
// it holds murmur.ini, the lua/ folder and state/ (saved plugin state).
#include "ConfigDialog.h"
#include "MainWindow.h"
#include "Updates.h"
#include "Plugin.h"
#include "PluginCheck.h"
#include "PluginsDialog.h"
#include <QPlainTextEdit>
#include "World.h"

#include <QApplication>
#include <cstdio>
#include <cstring>
#include <functional>
#include <QContextMenuEvent>
#include <QMenu>
#include <QMenuBar>
#include <QKeyEvent>
#include <QMouseEvent>
#include <QPushButton>
#include <QTableWidget>
#include <QScreen>
#include <QStatusBar>
#include <QDir>
#include <QFileInfo>
#include <QLibraryInfo>
#include <QSettings>
#include <QTemporaryDir>
#include <QTimer>
#include <QWheelEvent>
#include <QPointer>
#include <QSocketNotifier>
#include <csignal>
#include <cstdio>
#include <sys/socket.h>
#include <unistd.h>

static QString withSlash(QString dir) { return dir.isEmpty() || dir.endsWith('/') ? dir : dir + '/'; }

// SIGTERM / SIGINT (docker stop, kill, Ctrl+C in a terminal) quit as the window's close does, so plugin
// state is saved. The handler only writes a byte; the quit runs in the event loop (a signal handler may not).
static int signalPipe[2];
static void onStopSignal(int) { const char c = 1; (void)::write(signalPipe[0], &c, 1); }

static void quitOnStopSignals(QApplication &app)
{
    if (::socketpair(AF_UNIX, SOCK_STREAM, 0, signalPipe) != 0) return;
    auto *notifier = new QSocketNotifier(signalPipe[1], QSocketNotifier::Read, &app);
    QObject::connect(notifier, &QSocketNotifier::activated, &app, [] {
        char c;
        (void)::read(signalPipe[1], &c, 1);
        QApplication::quit();
    });
    struct sigaction sa = {};
    sa.sa_handler = onStopSignal;
    sigemptyset(&sa.sa_mask);
    sa.sa_flags = SA_RESTART;
    sigaction(SIGTERM, &sa, nullptr);
    sigaction(SIGINT, &sa, nullptr);
}

// For a screen with no window manager (the phone: Xvfb + VNC), where nothing moves windows or gives them focus:
// - every window Murmur opens fits on the screen (no title bar to move one; the Plugins window's buttons were
//   below the bottom edge, 20 Dec)
// - when one of Murmur's windows closes and no window has the keyboard, the main window gets it back: without
//   it Qt fires no key shortcuts (macros, keypad, plugins' Accelerator), though typing still works (20 Dec)
// - a dialog opened from another of Murmur's windows (a file picker, a question) hands the keyboard back to that one
class FitOnScreen : public QObject {
public:
    using QObject::QObject;
    bool eventFilter(QObject *obj, QEvent *event) override
    {
        auto *w = qobject_cast<QWidget *>(obj);
        if (event->type() == QEvent::Show && w && w->isWindow() && !qobject_cast<MainWindow *>(w)
            && (w->windowType() == Qt::Window || w->windowType() == Qt::Dialog) && w->screen()) {
            const QRect area = w->screen()->availableGeometry();
            if (!area.contains(w->frameGeometry())) {
                const QSize frame = w->frameGeometry().size() - w->size();   // title bar and borders, if any
                w->resize(qMin(w->width(), area.width() - frame.width()), qMin(w->height(), area.height() - frame.height()));
                const QRect g = w->frameGeometry();
                w->move(qBound(area.left(), g.left(), area.right() - g.width() + 1), qBound(area.top(), g.top(), area.bottom() - g.height() + 1));
            }
        }
        if (event->type() == QEvent::Hide && w && w->isWindow() && !qobject_cast<MainWindow *>(w)
            && (w->windowType() == Qt::Window || w->windowType() == Qt::Dialog)) {
            // A dialog opened from another of Murmur's windows gives the keyboard back to that window: on macOS the
            // main window took it when a file picker closed, so Plugins > Add...'s Cancel left the Plugins window
            // hidden behind it, as if closed too (28 Dec). Opened from the main window: the main window, as above.
            QPointer<QWidget> opener = w->parentWidget() ? w->parentWidget()->window() : nullptr;
            QTimer::singleShot(0, [opener] {
                if (opener && opener->isVisible() && !qobject_cast<MainWindow *>(opener.data())) {
                    opener->raise();
                    opener->activateWindow();
                    return;
                }
                if (QApplication::activeWindow()) return;
                for (QWidget *top : QApplication::topLevelWidgets())
                    if (auto *main = qobject_cast<MainWindow *>(top); main && main->isVisible()) main->activateWindow();
            });
        }
        return false;
    }
};

int main(int argc, char *argv[])
{
    // --version: before QApplication, so it works without a screen
    for (int i = 1; i < argc; ++i)
        if (std::strcmp(argv[i], "--version") == 0) { std::printf("Murmur %s\n", MURMUR_VERSION); return 0; }
#ifdef Q_OS_LINUX
    // Sounds through Qt's GStreamer backend when it is installed (Arch: qt6-multimedia-gstreamer) and the user chose
    // none: an Arch player's Murmur segfaulted at random while connected, even idle, with Qt's FFmpeg backend
    // (27 Dec); not reproduced in a container. QT_MEDIA_BACKEND=ffmpeg ./run.sh still picks FFmpeg.
    if (qEnvironmentVariableIsEmpty("QT_MEDIA_BACKEND")
        && QFileInfo::exists(QLibraryInfo::path(QLibraryInfo::PluginsPath) + "/multimedia/libgstreamermediaplugin.so"))
        qputenv("QT_MEDIA_BACKEND", "gstreamer");
#endif
    QApplication app(argc, argv);
    app.installEventFilter(new FitOnScreen(&app));
    quitOnStopSignals(app);

    World world;
    world.appDir = QDir::currentPath() + "/";
    QSettings ini(world.appDir + "murmur.ini", QSettings::IniFormat);

    // Paths are inside the client folder unless the ini gives absolute ones.
    auto inClient = [&world](const QString &path) {
        return QDir::isAbsolutePath(path) ? path : world.appDir + path;
    };
    // The world file gives site, port, auto-login, the world id and the plugin list (read only).
    const QString worldFile = inClient(ini.value("world/file", "worlds/Aardwolf.mcl").toString());
    if (QFileInfo::exists(worldFile)) {
        QString err;
        if (!world.loadWorldFile(worldFile, &err)) world.error("World file: " + err);
    } else if (ini.contains("world/file")) {
        world.error("World file not found: " + worldFile);
    }
    world.host = ini.value("world/host", world.host.isEmpty() ? "aardmud.org" : world.host).toString();
    world.port = quint16(ini.value("world/port", world.port ? world.port : 4010).toUInt());
    // Connection > Connection Settings... (window.ini [world]) wins over both, like View > Font
    const QSettings picked(world.appDir + "window.ini", QSettings::IniFormat);
    world.host = picked.value("world/host", world.host).toString();
    world.port = quint16(picked.value("world/port", world.port).toUInt());
    if (world.worldId.isEmpty()) world.worldId = ini.value("world/id", "murmur").toString();
    world.pluginsDir = withSlash(inClient(ini.value("paths/plugins", "worlds/plugins").toString()));
    world.stateDir = world.appDir + "state/";
    const QString importState = ini.value("paths/import_state").toString();   // tests only
    world.importStateDir = importState.isEmpty() ? QString() : withSlash(inClient(importState));

    // --check FILE: test one plugin (PluginCheck.h): offline, hidden, state in a throwaway folder
    const QStringList startArgs = QApplication::arguments();
    const int checkAt = int(startArgs.indexOf("--check"));
    const QString checkFile = checkAt >= 0 && checkAt + 1 < startArgs.size()
        ? QFileInfo(startArgs[checkAt + 1]).absoluteFilePath() : QString();
    QTemporaryDir checkState;
    QStringList checkErrors, checkRefused;
    bool checkFailed = false;
    if (!checkFile.isEmpty()) {
        world.stateDir = withSlash(checkState.path());
        world.errorLog = &checkErrors;
        world.refusedPlugins = &checkRefused;   // its LoadPlugin of others is refused (it runs alone)
    }
    world.offline = startArgs.contains("--offline") || !checkFile.isEmpty();   // before any plugin can Connect()
    MainWindow window(&world);

    // For tests: MURMUR_STDOUT=1 prints the output window's text when the client quits;
    // --quit-after N quits after N seconds; each --exec "command" is typed in 1 s after connecting
    // (or after starting, with --offline).
    const QStringList args = app.arguments();
    // Test timers count from when the event loop starts, after the plugins have loaded. Counted from here, a slow
    // plugin load (a busy machine) ate into them: a --drag came before the --exec that made its window (28 Dec).
    auto afterStart = [](int ms, QObject *context, std::function<void()> f) {
        QTimer::singleShot(0, context, [ms, context, f] { QTimer::singleShot(ms, context, f); });
    };
    const int quitAt = int(args.indexOf("--quit-after"));
    if (quitAt >= 0 && quitAt + 1 < args.size())
        afterStart(int(args[quitAt + 1].toDouble() * 1000), &app, [] { QApplication::quit(); });
    QStringList commands;
    for (int i = 0; i + 1 < args.size(); ++i)
        if (args[i] == "--exec") commands << args[i + 1];
    auto typeCommands = [&world, commands, afterStart] {
        afterStart(1000, &world, [&world, commands] { for (const QString &c : commands) {
            const QString command = world.commandEntered(c);   // as if typed
            if (command != "\t" && command != "\r") world.execute(command);
        } });
    };
    if (world.offline) typeCommands();
    else QObject::connect(&world, &World::connectionChanged, [typeCommands](bool up) { if (up) typeCommands(); });
    // MURMUR_SNAPSHOT=file.png saves a picture of this window (only) when the client quits
    QObject::connect(&app, &QApplication::aboutToQuit, [&world, &window, &checkFile, &checkErrors, &checkFailed] {
        const QString snapshot = qEnvironmentVariable("MURMUR_SNAPSHOT");
        if (!snapshot.isEmpty()) window.grab().save(snapshot);
        world.shutdown();
        if (!checkFile.isEmpty())
            std::fputs(PluginCheck::report(&world, checkFile, checkErrors, &checkFailed).toUtf8().constData(), stdout);
        if (qEnvironmentVariableIsSet("MURMUR_STDOUT"))
            std::fputs((window.outputText() + "\n").toUtf8().constData(), stdout);
    });

    // Tests: --click X,Y = a left click in the output area (--rclick: right click); --drag X1,Y1,X2,Y2[,MS] =
    // press at the first point, move to the second in steps (spread over MS milliseconds, as a finger), release
    // there; X1,Y1,X2,Y2,MS,HOLD = the finger rests HOLD ms before it moves; ...,REST = it rests REST ms at the end before
    // it lets go (default 100), so a check can read the view while it is still down. 1.5 s after start, 0.5 s apart
    // (plus MS, HOLD, REST).
    int clickDelay = 1500;
    for (int i = 0; i + 1 < args.size(); ++i) {
        if (args[i] != "--click" && args[i] != "--rclick" && args[i] != "--drag") continue;
        const Qt::MouseButton button = args[i] == "--rclick" ? Qt::RightButton : Qt::LeftButton;
        const QStringList v = args[i + 1].split(',');
        const QPoint from(v.value(0).toInt(), v.value(1).toInt());
        const QPoint to = v.size() >= 4 ? QPoint(v[2].toInt(), v[3].toInt()) : from;
        const int ms = v.value(4).toInt();
        const int hold = v.value(5).toInt();
        const int rest = v.size() >= 7 ? v[6].toInt() : 100;
        afterStart(clickDelay, &window, [&window, from, to, button, ms, hold, rest] {
            QWidget *area = window.outputArea();
            QWidget *target = area->childAt(from);
            if (!target) target = area;
            auto send = [area, target](QEvent::Type type, QPoint at, Qt::MouseButton button, Qt::MouseButtons buttons) {
                const QPoint local = target->mapFrom(area, at);
                QMouseEvent e(type, local, target->mapToGlobal(local), button, buttons, Qt::NoModifier);
                QApplication::sendEvent(target, &e);
            };
            send(QEvent::MouseButtonPress, from, button, button);
            if (ms > 0) {   // a finger: 20 steps over ms, released after a short rest
                const int steps = 20;
                for (int step = 1; step <= steps; ++step)
                    QTimer::singleShot(hold + ms * step / steps, target, [send, from, to, button, step] {
                        send(QEvent::MouseMove, from + (to - from) * step / steps, Qt::NoButton, button); });
                QTimer::singleShot(hold + ms + rest, target, [send, to, button] { send(QEvent::MouseButtonRelease, to, button, Qt::NoButton); });
                return;
            }
            for (int step = 1; step <= 5 && from != to; ++step)
                send(QEvent::MouseMove, from + (to - from) * step / 5, Qt::NoButton, button);
            send(QEvent::MouseButtonRelease, to, button, Qt::NoButton);
            if (button == Qt::RightButton) {   // the platform follows a real right click with a context menu event
                const QPoint local = target->mapFrom(area, to);
                QContextMenuEvent e(QContextMenuEvent::Mouse, local, target->mapToGlobal(local));
                QApplication::sendEvent(target, &e);
            }
        });
        clickDelay += 500 + ms + hold + (ms > 0 ? rest - 100 : 0);   // the default rest keeps the old timing
    }

    // Tests: --wheel X,Y,SEQ = wheel events at X,Y in the output area, 20 ms apart, after the clicks and drags. SEQ:
    // steps split by '/', each DY[:DX[:PHASE]] (angle units, 120 = a mouse notch; PHASE b, u, m (momentum), e or none),
    // so a trackpad swipe can be played back.
    for (int i = 0; i + 1 < args.size(); ++i) {
        if (args[i] != "--wheel") continue;
        const QStringList v = args[i + 1].split(',');
        const QPoint at(v.value(0).toInt(), v.value(1).toInt());
        const QStringList steps = v.value(2).split('/', Qt::SkipEmptyParts);
        afterStart(clickDelay, &window, [&window, at, steps] {
            QWidget *area = window.outputArea();
            QWidget *target = area->childAt(at);
            if (!target) target = area;
            const QPoint local = target->mapFrom(area, at);
            for (int n = 0; n < steps.size(); ++n)
                QTimer::singleShot(20 * n, target, [target, local, step = steps[n].split(':')] {
                    const QString p = step.value(2);
                    const Qt::ScrollPhase phase = p == "b" ? Qt::ScrollBegin : p == "u" ? Qt::ScrollUpdate
                        : p == "m" ? Qt::ScrollMomentum : p == "e" ? Qt::ScrollEnd : Qt::NoScrollPhase;
                    QWheelEvent e(local, target->mapToGlobal(local), QPoint(), QPoint(step.value(1).toInt(), step.value(0).toInt()),
                                  Qt::NoButton, Qt::NoModifier, phase, false);
                    QApplication::sendEvent(target, &e);
                });
        });
        clickDelay += 500 + 20 * steps.size();
    }

    // Tests: --type TEXT = typed into the input bar and Enter pressed, 0.5 s after start (0.1 s apart), before --exec
    int typeDelay = 500;
    for (int i = 0; i + 1 < args.size(); ++i) {
        if (args[i] != "--type") continue;
        afterStart(typeDelay, &window, [&window, text = args[i + 1]] {
            auto *input = window.findChild<CommandLine *>();
            if (!input) return;
            input->setText(text);
            QKeyEvent press(QEvent::KeyPress, Qt::Key_Return, Qt::NoModifier, "\r");
            QApplication::sendEvent(input, &press);
        });
        typeDelay += 100;
    }

    // Tests: --keys TEXT = typed key by key into whatever has the keyboard focus (as real typing; no Enter),
    // 2.5 s after start: the input bar must keep the focus even with no height (the floating input bar)
    for (int i = 0; i + 1 < args.size(); ++i) {
        if (args[i] != "--keys") continue;
        afterStart(2500, &window, [&window, text = args[i + 1]] {
            window.activateWindow();
            for (const QChar c : text) {
                QWidget *target = QApplication::focusWidget();
                if (!target) return;
                QKeyEvent press(QEvent::KeyPress, 0, Qt::NoModifier, QString(c));
                QApplication::sendEvent(target, &press);
            }
        });
    }

    // --copy-key (tests): 2 s after start, with the input bar empty and focused: does it claim Ctrl+C (Cmd+C) for
    // itself? Qt asks the focused widget first; a ShortcutOverride it accepts keeps the key from Edit > Copy.
    // Prints COPYKEY claimed=0/1.
    if (args.contains("--copy-key"))
        afterStart(2000, &window, [&window] {
            auto *input = window.findChild<CommandLine *>();
            input->setFocus();
            input->deselect();
            QKeyEvent key(QEvent::ShortcutOverride, Qt::Key_C, QKeySequence(QKeySequence::Copy)[0].keyboardModifiers(), "c");
            key.ignore();
            QApplication::sendEvent(input, &key);
            std::printf("COPYKEY claimed=%d\n", key.isAccepted());
            std::fflush(stdout);
        });

    // --menu "View>Mouse Pointer" (tests): that menu item (submenus too: "View>Sound Output>System default"), 1.5 s after start; prints MENU, the item, whether it is
    // now checked, whether the mouse pointer is hidden and the status bar's message
    for (int i = 0; i + 1 < args.size(); ++i) {
        if (args[i] != "--menu") continue;
        const QString path = args[i + 1];
        afterStart(1500, &window, [&window, path] {
            // each step: an item of the menu so far, opened first (a submenu filled as it opens: View>Sound Output);
            // the last step may be the start of the item's text ("View>Sound Output>System default")
            const QStringList steps = path.split('>');
            QList<QAction *> items = window.menuBar()->actions();
            for (int s = 0; s < steps.size(); ++s) {
                QAction *found = nullptr;
                for (QAction *a : items)
                    if (a->text().remove('&') == steps[s] || (s == steps.size() - 1 && a->text().remove('&').startsWith(steps[s])))
                        { found = a; break; }
                if (!found) break;
                if (s < steps.size() - 1) {
                    if (!found->menu()) break;
                    emit found->menu()->aboutToShow();
                    items = found->menu()->actions();
                    continue;
                }
                found->trigger();
                std::printf("MENU %s checked=%d hidden=%d status=%s\n", qPrintable(path), found->isChecked(),
                            QApplication::overrideCursor() != nullptr, qPrintable(window.statusBar()->currentMessage()));
                std::fflush(stdout);
            }
        });
    }

    // --config Tab:text (tests): the Configuration window's test on that tab (Aliases, Triggers; Timers has none),
    // 2 s after start; prints CONFIGTEST and what it shows. With MURMUR_SNAPSHOT=file.png, a picture
    // of the window goes to file-config.png.
    for (int i = 0; i + 1 < args.size(); ++i) {
        if (args[i] != "--config") continue;
        const QString tab = args[i + 1].section(':', 0, 0), text = args[i + 1].section(':', 1);
        afterStart(2000, &window, [&window, tab, text] {
            const QString shown = window.configDialog()->runTest(
                tab == "Triggers" ? ConfigDialog::Triggers : tab == "Timers" ? ConfigDialog::Timers : tab == "Variables" ? ConfigDialog::Variables
                : tab == "Keys" ? ConfigDialog::Keys : tab == "Macros" ? ConfigDialog::Macros : tab == "Output" ? ConfigDialog::Output
                : tab == "AnsiColours" ? ConfigDialog::AnsiColours : tab == "Logging" ? ConfigDialog::Logging : tab == "Connecting" ? ConfigDialog::Connecting : ConfigDialog::Aliases, text);
            std::printf("CONFIGTEST %s\n", qPrintable(QString(shown).replace('\n', '|')));
            const QString snapshot = qEnvironmentVariable("MURMUR_SNAPSHOT");
            if (!snapshot.isEmpty()) window.configDialog()->grab().save(QString(snapshot).replace(".png", "-config.png"));
            std::fflush(stdout);
        });
    }

    // --plugins (tests): the Plugins window 2.5 s after start, Collect garbage pressed; prints PLUGINSTEST with
    // its title, then each row's name and Lua memory; then Commands on TestProbe (PLUGINCMDS). With MURMUR_SNAPSHOT=file.png, a picture goes to file-plugins.png.
    if (args.contains("--plugins"))
        afterStart(2500, &window, [&window] {
            for (QAction *a : window.findChildren<QAction *>())
                if (a->text() == "Plugins...") a->trigger();
            auto *dialog = window.findChild<PluginsDialog *>();
            for (QPushButton *b : dialog->findChildren<QPushButton *>())
                if (b->text() == "Collect garbage") b->click();
            const QTableWidget *table = dialog->findChild<QTableWidget *>();
            QStringList rows;
            for (int r = 0; r < table->rowCount(); ++r)
                rows << table->item(r, 1)->text() + "=" + table->item(r, 3)->text();
            std::printf("PLUGINSTEST %s|%s\n", qPrintable(dialog->windowTitle()), qPrintable(rows.join('|')));
            // Commands on TestProbe: PLUGINCMDS with the window's lines joined by '|'
            for (int r = 0; r < table->rowCount(); ++r)
                if (table->item(r, 1)->text() == "TestProbe") const_cast<QTableWidget *>(table)->selectRow(r);
            for (QPushButton *b : dialog->findChildren<QPushButton *>())
                if (b->text() == "Commands") b->click();
            for (QDialog *d : dialog->findChildren<QDialog *>())
                if (d->windowTitle() == "Commands: TestProbe")
                    std::printf("PLUGINCMDS %s\n", qPrintable(d->findChild<QPlainTextEdit *>()->toPlainText().replace('\n', '|')));
            const QString snapshot = qEnvironmentVariable("MURMUR_SNAPSHOT");
            if (!snapshot.isEmpty()) dialog->grab().save(QString(snapshot).replace(".png", "-plugins.png"));
            std::fflush(stdout);
        });

    // --check-updates (tests): Check for Updates 1 s after start, its answer printed as UPDATES ...
    if (args.contains("--check-updates"))
        afterStart(1000, &window, [&window] {
            Updates::check(&window, [](const QString &text) {
                std::printf("UPDATES %s\n", qPrintable(QString(text).replace('\n', '|')));
                std::fflush(stdout);
            });
        });

    // --size WxH (tests): a fixed window size, whatever the screen or window.ini says
    const int sizeAt = int(args.indexOf("--size"));
    if (sizeAt >= 0 && sizeAt + 1 < args.size()) {
        const QStringList wh = args[sizeAt + 1].split('x');
        window.resize(wh.value(0).toInt(), wh.value(1).toInt());
    }

    if (checkFile.isEmpty()) {
        window.show();
        window.activateWindow();   // a screen with no window manager gives it no keyboard focus (see FitOnScreen)
    }
    world.skipPlugins = ini.value("plugins/skip").toStringList();
    world.soundOutput = picked.value("sound/output", ini.value("sound/output")).toString().toUtf8();
    world.soundPlayer = picked.value("sound/player", ini.value("sound/player")).toString();
    if (const QString cues = ini.value("sound/cue_file").toString(); !cues.isEmpty()) world.soundCueFile = inClient(cues);
    for (QString &s : world.skipPlugins) s = s.trimmed();
    // --check: only the plugin under test (and LoadPlugin refuses others, World::refusedPlugins).
    // Others would run with empty state and could write over their real data files when they close.
    if (!checkFile.isEmpty()) {
        world.loadPlugin(checkFile);
        QTimer::singleShot(2000, &app, &QApplication::quit);   // its timers and deferred work get to run
    } else {
        // load = world: the world file's own plugin list, in its order (as MUSHclient)
        QStringList load = ini.value("plugins/load").toStringList();
        if (load.size() == 1 && load[0].trimmed() == "world") load = world.worldPlugins;
        // and the Plugins window's choices (plugins.ini): minus removed files, plus added ones
        world.loadPluginChoices();
        auto listed = [](const QStringList &list, const QString &name) {
            return list.contains(QString(name).replace('\\', '/'), Qt::CaseInsensitive);
        };
        QStringList names;
        for (const QString &name : load)
            if (!listed(world.pluginsRemoved, name.trimmed())) names << QString(name.trimmed()).replace('\\', '/');
        for (const QString &name : world.pluginsAdded)
            if (!listed(names, name)) names << name;
        for (const QString &name : names)
            world.loadPlugin(QDir(world.pluginsDir).absoluteFilePath(name));
        for (const QString &id : world.pluginsDisabled) world.enablePlugin(id, false);
    }
    if (!world.offline)
        world.connectToMud();
    const int code = app.exec();
    return checkFailed ? 1 : code;
}
