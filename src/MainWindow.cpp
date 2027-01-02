#include "MainWindow.h"
#include <QMessageBox>
#include <cstdio>
#include "ConfigDialog.h"
#include "Notepad.h"
#include "Updates.h"
#include "PluginsDialog.h"
#include "OutputArea.h"
#include "Plugin.h"
#include <QApplication>
#include <QFileInfo>
#include <QStandardPaths>
#include <QAudioDevice>
#include <QSoundEffect>
#include <QMediaDevices>
#include <QActionGroup>
#include <QCloseEvent>
#include <QScreen>
#include <QSettings>
#include <QClipboard>
#include <QFontDatabase>
#include <QShortcut>
#include <QStatusBar>
#include "World.h"

#include <QContextMenuEvent>
#include <QDesktopServices>
#include <QDialogButtonBox>
#include <QFormLayout>
#include <QLabel>
#include <QSpinBox>
#include <QMenu>
#include <QFontDialog>
#include <QInputDialog>
#include <QMimeData>
#include <QTextDocumentFragment>
#include <QKeyEvent>
#include <QMenuBar>
#include <QScrollBar>
#include <QScroller>
#include <QScrollEvent>
#include <QScrollerProperties>
#include <QPlainTextEdit>
#include <QJsonArray>
#include <QJsonObject>
#include <QProxyStyle>
#include <QTextBlock>
#include <QToolTip>
#include <QUrl>
#include <QVBoxLayout>
#include <QElapsedTimer>
#include <QTimer>
#include <functional>

// The player moving the output by hand: a mouse button (a finger, over VNC) held anywhere in Murmur, or in the last half
// second a wheel turn, a key press or a touch_scroll step (QScroller sends the text a release as soon as a finger
// scrolls, so the button alone does not show it). Seen by every widget's events (an application filter), before they
// are handled: a release counts as let go already. (0.18.5) letGo runs when the last button comes up (0.18.6).
class UserMoves : public QObject {
public:
    using QObject::QObject;
    std::function<void()> letGo;
    bool scrolled = false;   // the output moved while the buttons were down (set by MainWindow; a tap leaves it false)
    bool held() const { return m_buttons != Qt::NoButton; }
    bool active() const { return held() || (m_last.isValid() && m_last.elapsed() < 500); }
    bool eventFilter(QObject *, QEvent *e) override
    {
        switch (e->type()) {
        case QEvent::MouseButtonPress: case QEvent::MouseButtonRelease: case QEvent::MouseMove:
            if (e->type() == QEvent::MouseButtonPress && m_buttons == Qt::NoButton) scrolled = false;
            m_buttons = static_cast<QMouseEvent *>(e)->buttons();
            if (e->type() == QEvent::MouseButtonRelease && m_buttons == Qt::NoButton && letGo) letGo();
            break;
        case QEvent::Wheel: case QEvent::KeyPress: case QEvent::Scroll: m_last.restart(); break;
        default: break;
        }
        return false;
    }
private:
    Qt::MouseButtons m_buttons = Qt::NoButton;
    QElapsedTimer m_last;
};

void CommandLine::remember(const QString &command)
{
    if (!command.isEmpty() && (m_history.isEmpty() || m_history.last() != command))
        m_history.append(command);
    m_pos = int(m_history.size());
}

void CommandLine::keyPressEvent(QKeyEvent *e)
{
    // Linux (Qt's xcb keyboard): its shortcut lookup never matches a keypad key (Qt::KeypadModifier), so a numpad key
    // with a keypad command typed its digit (27 Dec, Arch). A key with an accelerator that got here was not fired: fire it.
    if (QShortcut *s = acceleratorFor(e)) { emit s->activated(); return; }
    if (echoMode() == Normal && (e->key() == Qt::Key_Up || e->key() == Qt::Key_Down) && !m_history.isEmpty()) {
        m_pos = qBound(0, m_pos + (e->key() == Qt::Key_Up ? -1 : 1), int(m_history.size()));
        setText(m_pos < m_history.size() ? m_history[m_pos] : QString());
        return;
    }
    QLineEdit::keyPressEvent(e);
}

// A line edit claims every key that types (keypad digits too) before shortcuts see it, so an
// Accelerator on Numpad8 never fired. A key some accelerator uses is left to the accelerator.
bool CommandLine::event(QEvent *e)
{
    if (e->type() == QEvent::ShortcutOverride && acceleratorFor(static_cast<QKeyEvent *>(e))) return true;
    // Ctrl+C (Cmd+C) with nothing selected here: Edit > Copy, which copies the output's selection (the input bar
    // keeps the focus, so a player who selected game text and pressed Ctrl+C copied nothing, 28 Dec)
    if (e->type() == QEvent::ShortcutOverride && static_cast<QKeyEvent *>(e)->matches(QKeySequence::Copy) && !hasSelectedText())
        return true;
    return QLineEdit::event(e);
}

QShortcut *CommandLine::acceleratorFor(QKeyEvent *e) const
{
    const QKeySequence seq(e->keyCombination());
    for (QShortcut *s : window()->findChildren<QShortcut *>())
        if (s->isEnabled() && s->key() == seq) return s;
    return nullptr;
}

// The font: the one picked in View > Font (window.ini [display]), else murmur.ini [display], else the world file's, else Menlo (macOS) or the
// system's fixed-width font (Consolas and Dina, the usual MUSHclient fonts, are Windows fonts). Sizes are in MUSHclient's units, Windows points
// (96 dpi), drawn at the same pixel size as there; macOS points would make them a quarter smaller.
static QFont clientFont(const World *w, const QString &which)   // which: "output" or "input"
{
    const QSettings picked(w->appDir + "window.ini", QSettings::IniFormat), ini(w->appDir + "murmur.ini", QSettings::IniFormat);
    QString name = picked.value("display/" + which + "_font").toString();
    if (name.isEmpty()) name = ini.value("display/" + which + "_font").toString();
    if (name.isEmpty()) name = w->options.value(which + "_font_name");
    QString size = picked.value("display/" + which + "_font_size").toString();
    if (size.isEmpty()) size = ini.value("display/" + which + "_font_size").toString();
    if (size.isEmpty()) size = w->options.value(which + "_font_height", "12");
    if (!QFontDatabase::hasFamily(name))
        name = QFontDatabase::hasFamily("Menlo") ? QString("Menlo")
                                                 : QFontDatabase::systemFont(QFontDatabase::FixedFont).family();
    QFont font(name);
    const int points = qBound(6, size.toInt(), 40);
    font.setPixelSize(qRound(points * 96.0 / 72.0));
    font.setStyleHint(QFont::Monospace);
    // plugins that ask for the font (GetAlphaOption("output_font_name"), splitscreen) get this one
    const_cast<World *>(w)->options[which + "_font_name"] = font.family();
    const_cast<World *>(w)->options[which + "_font_height"] = QString::number(points);
    return font;
}

MainWindow::MainWindow(World *world) : m_world(world)
{
    const QFont font = clientFont(world, "output");
    world->view = this;

    auto *area = new OutputArea(world);   // the text plus the miniwindows
    m_area = area;
    m_output = area->text();
    m_output->setReadOnly(true);
    applyOutputLines();
    m_output->setFont(font);
    m_output->setFocusPolicy(Qt::NoFocus);
    m_output->viewport()->installEventFilter(this);
    m_output->viewport()->setMouseTracking(true);

    m_input = new CommandLine;
    m_input->installEventFilter(this); installEventFilter(this);   // inputRectCue (the cue file is known only later)
    m_input->setFont(clientFont(world, "input"));
    // colours from the world file, as MUSHclient (its defaults: black text on white)
    const QColor inputBack(world->options.value("input_background_colour", "white"));
    const QColor inputText(world->options.value("input_text_colour", "black"));
    m_input->setStyleSheet(QString("QLineEdit { background: %1; color: %2; border: 1px solid #303030; padding: 3px; }")
                               .arg((inputBack.isValid() ? inputBack : QColor(Qt::white)).name(),
                                    (inputText.isValid() ? inputText : QColor(Qt::black)).name()));

    auto *central = new QWidget;
    auto *layout = new QVBoxLayout(central);
    layout->setContentsMargins(0, 0, 0, 0);
    layout->setSpacing(0);
    layout->addWidget(area, 1);
    // murmur.ini [display] input_position=top: the command line above the output, for a touch
    // screen whose keyboard covers the bottom; miniwindows are inside the output area, so they do not move
    const bool inputOnTop = QSettings(world->appDir + "murmur.ini", QSettings::IniFormat).value("display/input_position").toString() == "top";
    layout->insertWidget(inputOnTop ? 0 : 1, m_input);
    setCentralWidget(central);
    // Plugin windows keep the positions they had in MUSHclient's (large) window, so Murmur starts
    // as large as the screen; afterwards it reopens at the size and place it was left (window.ini; murmur.ini is never rewritten).
    const QByteArray geometry = QSettings(world->appDir + "window.ini", QSettings::IniFormat).value("window/geometry").toByteArray();
    if (geometry.isEmpty() || !restoreGeometry(geometry)) {
        if (QScreen *screen = QGuiApplication::primaryScreen()) setGeometry(screen->availableGeometry());
        else resize(1100, 750);
    }
    // "Murmur 0.6.0 - Aardwolf"; a plugin's SetTitle replaces the part after the dash
    const auto setTitle = [this](const QString &text) { setWindowTitle(QString("Murmur %1 - %2").arg(MURMUR_VERSION, text)); };
    setTitle(world->worldName.isEmpty() ? world->host : world->worldName);

    QMenu *menu = menuBar()->addMenu("Connection");
    menu->addAction("Connect", QKeySequence("Ctrl+K"), world, &World::connectToMud);
    menu->addAction("Disconnect", QKeySequence("Ctrl+Shift+K"), world, &World::disconnectFromMud);
    menu->addSeparator();
    menu->addAction("Connection Settings...", this, &MainWindow::editConnection);
    makeActions();
    menuBar()->addMenu("Edit")->addActions({m_copy, m_copyHtml, m_selectAll, m_find, m_findNext});
    QMenu *input = menuBar()->addMenu("Input");   // as MUSHclient's Input menu
    input->addAction("Repeat Last Command", QKeySequence("Ctrl+R"), this, [this] { doCommand("RepeatLastCommand"); });
    // MUSHclient's Configure > Commands checkbox: Enter leaves the command in the input bar, selected
    QAction *autoRepeat = input->addAction("Auto-repeat Command");
    autoRepeat->setCheckable(true);
    connect(input, &QMenu::aboutToShow, autoRepeat, [autoRepeat, world] { autoRepeat->setChecked(world->autoRepeat()); });
    connect(autoRepeat, &QAction::toggled, this, [world](bool on) {
        if (on == world->autoRepeat()) return;   // aboutToShow setting the tick
        world->options["auto_repeat"] = on ? "y" : "n";
        world->saveWorldFile();
    });
    QMenu *view = menuBar()->addMenu("View");   // MUSHclient's Display menu
    view->addActions({m_font, m_bigger, m_smaller});
    view->addSeparator();
    view->addAction(m_pointer);
    soundOutputMenu(view->addMenu("Sound Output"));
    view->addSeparator();
    view->addAction(m_clearOutput);
    menuBar()->addMenu("Plugins")->addActions({m_pluginsAct, m_saveStateAct});
    QMenu *configure = menuBar()->addMenu("Configure");   // as MUSHclient's Configure menu
    configure->addAction("Aliases...", this, [this] { doCommand("ConfigureAliases"); });
    configure->addAction("Triggers...", this, [this] { doCommand("ConfigureTriggers"); });
    configure->addAction("Timers...", this, [this] { doCommand("ConfigureTimers"); });
    configure->addAction("Variables...", this, [this] { doCommand("ConfigureVariables"); });
    configure->addAction("Keys...", this, [this] { doCommand("ConfigureKeypad"); });
    configure->addAction("Macros...", this, [this] { doCommand("ConfigureMacros"); });
    configure->addAction("Output...", this, [this] { doCommand("ConfigureOutput"); });
    configure->addAction("ANSI Colours...", this, [this] { configDialog()->showTab(ConfigDialog::AnsiColours); });
    configure->addAction("Logging...", this, [this] { doCommand("ConfigureLogging"); });
    configure->addAction("Connecting...", this, [this] { doCommand("ConfigureNameAndPassword"); });
    // macOS moves it into the Murmur menu (next to the Apple menu); elsewhere it stays under Help
    QMenu *help = menuBar()->addMenu("Help");
    QAction *updates = help->addAction("Check for Updates...", this, [this] { Updates::check(this); });
    updates->setMenuRole(QAction::ApplicationSpecificRole);
    help->addAction("About Murmur", this, &MainWindow::showAbout)->setMenuRole(QAction::AboutRole);   // macOS: the Murmur menu

    // Positions of the current MUD line follow edits made before them
    // (old lines dropped at the top when the window is full).
    connect(m_output->document(), &QTextDocument::contentsChange, this, [this](int from, int removed, int added) {
        for (QList<LineRange> &pieces : m_lines)
            for (LineRange &r : pieces)
                for (int *pos : {&r.start, &r.end})
                    if (*pos >= 0 && from < *pos) *pos = qMax(from, *pos + added - removed);
    });
    // As MUSHclient's auto pause: scrolled up = paused (new text does not move the view),
    // back at the bottom = running again. Plugins hear about every move (splitscreen).
    // 0.18.5 (user, phone): following new text, only the player's own move pauses. A move nobody made by hand that lands
    // within a screen of the end goes back to the end: with lines coming in fast, the output's scroll bar (aard_layout)
    // let go at the bottom set a position a line short (its own whole lines) and the splitscreen opened. A jump further
    // back (a script scrolling to a line) is a move on purpose and pauses as before.
    auto *userMoves = new UserMoves(this);
    qApp->installEventFilter(userMoves);
    userMoves->letGo = [this, userMoves] {
        // a finger scrolling the output (touch_scroll): QScroller sends a release as soon as the finger scrolls, and
        // after the real one the text may glide on; it calls clipToEnd itself once it stops (phoneSettings)
        const QScroller *finger = QScroller::hasScroller(m_output->viewport()) ? QScroller::scroller(m_output->viewport()) : nullptr;
        if (finger && finger->state() != QScroller::Inactive) return;
        if (!userMoves->scrolled) return;   // a tap (a keypad button while reading back) never moves the output
        // a scroll bar: its last kClipPx of travel are the end, however many lines that is (a finger is not
        // pixel-exact). After the release is handled: a scroll bar sets its spot then
        QTimer::singleShot(0, this, [this] {
            const QScrollBar *bar = m_output->verticalScrollBar();
            clipToEnd(qMax(2, int(qint64(bar->maximum()) * kClipPx / qMax(1, m_output->viewport()->height()))));
        });
    };
    connect(m_output->verticalScrollBar(), &QScrollBar::valueChanged, this, [this, userMoves](int value) {
        const int rows = m_output->viewport()->height() / qMax(1, m_output->fontMetrics().lineSpacing());
        if (!m_paused && !userMoves->active() && m_output->verticalScrollBar()->maximum() - value <= rows && !atEnd()) {
            m_output->verticalScrollBar()->setValue(m_output->verticalScrollBar()->maximum());   // runs this again, at the end
            return;
        }
        if (userMoves->held()) userMoves->scrolled = true;
        m_paused = !atEnd();
        if (!m_paused) m_endGap = m_output->verticalScrollBar()->maximum() - value;
        m_world->callAll("OnPluginDrawOutputWindow", {value + 1, value * outputFontHeight(), QByteArray()});
    });
    connect(m_output, &QPlainTextEdit::selectionChanged, this, [this] { m_world->callAll("OnPluginSelectionChanged", {}); });
    connect(world, &World::outputRun, this, &MainWindow::appendRun);
    connect(world, &World::outputNewline, this, &MainWindow::newline);
    connect(world, &World::outputRule, this, &MainWindow::rule);
    connect(world, &World::mudLineBegin, this, [this](long line) { m_lines[line].append(LineRange{endPosition(), -1}); });
    connect(world, &World::mudLineEnd, this, [this](long line) {
        if (m_lines.contains(line) && !m_lines[line].isEmpty()) m_lines[line].last().end = endPosition();
    });
    connect(world, &World::mudLineDone, this, &MainWindow::mudLineDone);
    connect(world, &World::commandText, m_input, &QLineEdit::setText);
    connect(world, &World::titleRequested, this, setTitle);
    connect(world, &World::serverEcho, this, [this](bool on) {
        m_input->setEchoMode(on ? QLineEdit::Password : QLineEdit::Normal);
    });
    connect(m_input, &QLineEdit::returnPressed, this, [this] {
        const QString typed = m_input->text();
        if (m_input->echoMode() != QLineEdit::Normal) {   // password: exactly as typed, not kept
            m_input->clear();
            m_world->send(typed.toUtf8(), false);
            return;
        }
        sendTyped(typed, true);
    });
    // As Fiendish's fork: plugins hear when the input bar's text or caret/selection changes (never
    // from inside the same callback: a plugin that changes the command there would recurse)
    static bool inText = false, inSelection = false;
    const auto notify = [this](const char *callback, bool &busy) {
        if (busy) return;
        busy = true;
        m_world->callAll(callback, {});
        busy = false;
    };
    connect(m_input, &QLineEdit::textChanged, this, [notify] { notify("OnPluginCommandChanged", inText); });
    connect(m_input, &QLineEdit::cursorPositionChanged, this, [notify] { notify("OnPluginCommandSelectionChanged", inSelection); });
    connect(m_input, &QLineEdit::selectionChanged, this, [notify] { notify("OnPluginCommandSelectionChanged", inSelection); });
    phoneSettings();
    m_input->setFocus();
    applyWorldKeys();
}

// A scroll bar this many pixels wide (scrollbar_width): the style's own width, only for the bar it is set on.
class WideBarStyle : public QProxyStyle {
public:
    explicit WideBarStyle(int width) : m_width(width) {}
    int pixelMetric(PixelMetric m, const QStyleOption *o = nullptr, const QWidget *w = nullptr) const override
    {
        return m == PM_ScrollBarExtent ? m_width : QProxyStyle::pixelMetric(m, o, w);
    }
private:
    int m_width;
};

// Swallows the tooltip event every widget gets on hover (tooltips=off).
class NoTooltips : public QObject {
public:
    using QObject::QObject;
    bool eventFilter(QObject *, QEvent *e) override { return e->type() == QEvent::ToolTip; }
};

// touch_scroll on the output: QScroller moves the scroll bar by the finger's pixels, but QPlainTextEdit's scroll bar
// counts lines (a 60 px drag scrolled 65 lines). This gives QScroller pixels and turns them back into lines, so the
// text follows the finger. Only the finger's moves are applied, never QScroller's own position: that one is from the
// press, and a full buffer moves the scroll bar under a held finger (newline keeps the text put while old lines go),
// so setting it slid the scrolled-back text on by a line per new line (the splitscreen, 0.17.9).
class LineScroll : public QObject {
public:
    explicit LineScroll(QPlainTextEdit *edit) : QObject(edit), m_edit(edit) {}
    bool eventFilter(QObject *, QEvent *e) override
    {
        const qreal line = qMax(1, m_edit->fontMetrics().lineSpacing());
        QScrollBar *bar = m_edit->verticalScrollBar();
        if (e->type() == QEvent::ScrollPrepare) {
            auto *prepare = static_cast<QScrollPrepareEvent *>(e);
            m_pos = bar->value() * line;
            prepare->setViewportSize(m_edit->viewport()->size());
            prepare->setContentPosRange(QRectF(0, 0, 0, bar->maximum() * line));
            prepare->setContentPos(QPointF(0, m_pos));
            prepare->accept();
            return true;
        }
        if (e->type() == QEvent::Scroll) {
            const int lines = int((static_cast<QScrollEvent *>(e)->contentPos().y() - m_pos) / line);   // whole lines
            m_pos += lines * line;   // the rest waits for the next move
            bar->setValue(bar->value() + lines);
            return true;
        }
        return false;
    }
private:
    QPlainTextEdit *m_edit;
    qreal m_pos = 0;   // QScroller's position (px) that the scroll bar has followed so far
};

// For a phone (Murmur over VNC, a touch screen), murmur.ini [display]:
//   scrollbar_width=N   the output's scroll bar N pixels wide, easier to grab with a finger
//   tooltips=off        no hover text: a tap on a touch screen is a hover too, and the tip covers the small screen
//   mouse_pointer=off   no mouse pointer: a finger needs none, and it sits on the text where the last tap was
//                       (View > Mouse Pointer turns it back on, for a mouse: saved in window.ini, which wins)
//   touch_scroll=on     a one-finger drag scrolls (VNC sends a finger as the left mouse button): the output, and in a
//                       miniwindow whatever the mouse wheel scrolls there; other drags (move, resize, scroll bar) stay
//   (input_position=top is read where the window is laid out)
void MainWindow::phoneSettings()
{
    const QSettings ini(m_world->appDir + "murmur.ini", QSettings::IniFormat);
    m_world->tooltips = ini.value("display/tooltips").toString() != "off";
    if (!m_world->tooltips) qApp->installEventFilter(new NoTooltips(qApp));   // the widgets' own tips (dialogs)
    const QSettings picked(m_world->appDir + "window.ini", QSettings::IniFormat);
    showPointer(picked.value("display/mouse_pointer", ini.value("display/mouse_pointer")).toString() != "off");
    m_world->touchScroll = ini.value("display/touch_scroll").toString() == "on";   // miniwindows: OutputArea
    if (m_world->touchScroll) {
        QScroller::grabGesture(m_output->viewport(), QScroller::LeftMouseButtonGesture);
        // no text selection by finger (0.18.4): on the phone a press and hold on the output (to keep it still) selected
        // text, scrolled back during a fight. Not reproduced with the test's synthetic events. Links still work:
        // eventFilter runs them on release, whatever the text allows. Scripts (SetSelection) and Select All still select.
        m_output->setTextInteractionFlags(Qt::NoTextInteraction);
        m_output->viewport()->installEventFilter(new LineScroll(m_output));
        // reading, not flinging: a short glide after a flick, flicks in a row do not add up, no bounce at the ends
        QScrollerProperties calm = QScroller::scroller(m_output->viewport())->scrollerProperties();
        calm.setScrollMetric(QScrollerProperties::DecelerationFactor, 0.5);
        calm.setScrollMetric(QScrollerProperties::MaximumVelocity, 0.2);
        calm.setScrollMetric(QScrollerProperties::AcceleratingFlickMaximumTime, 0);
        calm.setScrollMetric(QScrollerProperties::VerticalOvershootPolicy, QVariant::fromValue(QScrollerProperties::OvershootAlwaysOff));
        QScroller::scroller(m_output->viewport())->setScrollerProperties(calm);
        connect(QScroller::scroller(m_output->viewport()), &QScroller::stateChanged, this, [this](QScroller::State state) {
            if (state == QScroller::Inactive) clipToEnd(2);   // the finger is up and the text has stopped: 2 lines under it
        });
    }
    const int barWidth = ini.value("display/scrollbar_width").toInt();
    if (barWidth > 0) {
        auto *style = new WideBarStyle(qBound(8, barWidth, 60));
        style->setParent(m_output->verticalScrollBar());   // goes with the bar
        m_output->verticalScrollBar()->setStyle(style);
    }
}

void soundCue(World *w, const QJsonObject &cue);   // LuaWindows.cpp
QAudioDevice soundOutput(const World *w);          // LuaWindows.cpp
void setSoundOutput(World *w, const QByteArray &id, const QString &player);
void playTestClick(World *w, QObject *owner, const std::function<void(const QString &)> &failed);

// View > Sound Output: the outputs as they are when the menu opens (headphones come and go), and on Linux paplay,
// for PCs where Qt plays and nothing is heard (on macOS afplay, where Qt stutters with many sounds at once). The pick is saved in window.ini and a short click plays there, so the
// player hears which one it is; the output says so, and says when the click could not play.
void MainWindow::soundOutputMenu(QMenu *menu)
{
    connect(menu, &QMenu::aboutToShow, this, [this, menu] {
        menu->clear();
        auto *group = new QActionGroup(menu);
        const auto add = [&](const QString &text, const QByteArray &id, const QString &player) {
            QAction *a = menu->addAction(text, this, [this, text, id, player] {
                QSettings picked(m_world->appDir + "window.ini", QSettings::IniFormat);
                picked.setValue("sound/output", QString::fromUtf8(id));   // text, not @ByteArray(): a person may edit it
                picked.setValue("sound/player", player);
                picked.sync();
                setSoundOutput(m_world, id, player);
                say("Sound output: " + text + ". A click plays there now.");
                playTestClick(m_world, this, [this, text](const QString &why) {
                    say("Sound output: the click could not play on " + text + (why.isEmpty() ? "." : ": " + why));
                });
            });
            a->setCheckable(true);
            a->setChecked(m_world->soundPlayer == player && (!player.isEmpty() || m_world->soundOutput == id));
            group->addAction(a);
        };
        add("System default (" + QMediaDevices::defaultAudioOutput().description() + ")", QByteArray(), QString());
        for (const QAudioDevice &d : QMediaDevices::audioOutputs()) add(d.description(), d.id(), QString());
        // a picked output that is not plugged in now: sounds go to the default until it is back
        if (m_world->soundPlayer.isEmpty() && !m_world->soundOutput.isEmpty() && soundOutput(m_world).id() != m_world->soundOutput)
            menu->addAction("(the picked output is not there now: using the default)")->setEnabled(false);
#ifdef Q_OS_LINUX
        const bool onLinux = true;
#else
        const bool onLinux = false;
#endif
        // paplay where it is installed (Linux), afplay on macOS (part of it), or the player murmur.ini names (tests:
        // a stand-in that logs)
        const QString player = !m_world->soundPlayer.isEmpty() ? m_world->soundPlayer : onLinux ? QString("paplay") : QString("afplay");
        if (!QStandardPaths::findExecutable(player).isEmpty() || !m_world->soundPlayer.isEmpty()) {
            menu->addSeparator();
            add(QFileInfo(player).fileName() + ": the system's sound (when Murmur is silent)", QByteArray(), player);
        }
    });
}

// The input bar's place on the screen (once, then on every change), in the cue file: the phone page opens the
// phone's keyboard on a tap there (a browser may open it only inside a tap, and the bar is only pixels to it)
void MainWindow::inputRectCue()
{
    if (m_world->soundCueFile.isEmpty() || !m_input->isVisible()) return;
    static QRect last;
    const QRect r(m_input->mapToGlobal(QPoint(0, 0)), m_input->size());
    if (r == last) return;
    last = r;
    soundCue(m_world, {{"input", QJsonArray{r.x(), r.y(), r.width(), r.height()}}});
}

int MainWindow::endPosition() const { return m_output->document()->characterCount() - 1; }

static QKeySequence keyFromName(const QString &name);

void MainWindow::makeActions()
{
    auto act = [this](const QString &text, const QKeySequence &key, auto fn) {
        auto *a = new QAction(text, this);
        if (!key.isEmpty()) a->setShortcut(key);
        connect(a, &QAction::triggered, this, fn);
        return a;
    };
    m_copy = act("Copy", QKeySequence::Copy, [this] { doCommand("copy"); });
    // as MUSHclient's Copy as HTML: the coloured text for rich editors, its HTML source for plain ones (forum posts)
    m_copyHtml = act("Copy as HTML", QKeySequence(), [this] {
        const QTextCursor c = m_output->textCursor();
        if (!c.hasSelection()) return;
        const QString html = QTextDocumentFragment(c).toHtml();
        auto *mime = new QMimeData;
        mime->setHtml(html);
        mime->setText(html);
        QApplication::clipboard()->setMimeData(mime);
    });
    m_selectAll = act("Select All", QKeySequence(), [this] { m_output->selectAll(); });   // no Cmd+A: it belongs to the input line
    m_find = act("Find...", QKeySequence::Find, [this] { find(false); });
    m_findNext = act("Find Next", QKeySequence::FindNext, [this] { find(true); });
    m_clearOutput = act("Clear Output Buffer...", keyFromName("Shift+Ctrl+C"), [this] { clearOutput(); });   // as MUSHclient
    // the phone hides it (murmur.ini mouse_pointer=off); the same screen in a browser on a computer wants it back
    m_pointer = act("Mouse Pointer", QKeySequence(), [this](bool on) {
        QSettings picked(m_world->appDir + "window.ini", QSettings::IniFormat);
        picked.setValue("display/mouse_pointer", on ? "on" : "off");
        picked.sync();
        showPointer(on);
    });
    m_pointer->setCheckable(true);
    m_font = act("Font...", QKeySequence(), [this] {
        const QFont now = m_output->font();
        bool ok = false;
        QFont start(now.family());
        start.setPointSize(m_world->options.value("output_font_height", "12").toInt());   // MUSHclient points, as in the world file
        const QFont f = QFontDialog::getFont(&ok, start, this, "Output font", QFontDialog::MonospacedFonts);
        if (ok) setOutputFont(f.family(), f.pointSize() > 0 ? f.pointSize() : 12);
    });
    auto step = [this](int by) {
        setOutputFont(m_output->font().family(), m_world->options.value("output_font_height", "12").toInt() + by);
    };
    m_bigger = act("Bigger Text", QKeySequence::ZoomIn, [step] { step(1); });
    m_smaller = act("Smaller Text", QKeySequence::ZoomOut, [step] { step(-1); });
    m_pluginsAct = act("Plugins...", QKeySequence(), [this] {
        if (!m_plugins) m_plugins = new PluginsDialog(m_world, this);
        m_plugins->show();
        m_plugins->raise();
    });
    // as MUSHclient's save: every plugin's state now (quitting does it too; a killed client does not)
    m_saveStateAct = act("Save Plugin State", QKeySequence(), [this] {
        m_world->saveAllState();
        say("Plugin state saved.");
    });
}

// Right click on the text: copy, find, font, and the plugins' menu aliases (MUSHclient shows those on Ctrl+click,
// e.g. the Aardwolf package's "Copy With Colour"; picking one runs "name:pluginid", which the alias matches).
void MainWindow::showOutputMenu(const QPoint &globalPos)
{
    const bool selected = m_output->textCursor().hasSelection();
    m_copy->setEnabled(selected || m_input->hasSelectedText());
    m_copyHtml->setEnabled(selected);
    QMenu menu;
    menu.addActions({m_copy, m_copyHtml});
    QMap<QString, QString> aliases;   // shown text -> command, sorted by text
    for (const auto &p : m_world->plugins()) {
        if (!p->enabled) continue;
        for (const Matcher &m : p->aliases)
            if (m.menu && m.enabled && !m.name.isEmpty()) aliases.insert(QString(m.name).replace('_', ' '), m.name + ":" + p->id);
    }
    for (auto it = aliases.cbegin(); it != aliases.cend(); ++it) {
        const QString command = it.value();
        menu.addAction(it.key(), this, [this, command] { m_world->execute(command); });
    }
    menu.addAction(m_selectAll);
    menu.addSeparator();
    menu.addActions({m_find, m_findNext});
    menu.addSeparator();
    menu.addActions({m_font, m_bigger, m_smaller});
    menu.addSeparator();
    menu.addAction(m_pluginsAct);
    if (qEnvironmentVariableIsSet("MURMUR_MENU_LOG")) {   // tests: print the menu, pick nothing
        QStringList items;
        for (QAction *a : menu.actions()) items << (a->isSeparator() ? "-" : (a->isEnabled() ? "" : "^") + a->text());
        m_world->noteRun("OUTPUTMENU " + items.join('|'), QColor());
        m_world->noteEnd();
        return;
    }
    menu.exec(globalPos);
}

// Find: upwards from the selection (or the bottom), as MUSHclient searches back through what came in; wraps round.
void MainWindow::find(bool again)
{
    if (!again || m_findText.isEmpty()) {
        bool ok = false;
        const QString text = QInputDialog::getText(this, "Find", "Find in the output:", QLineEdit::Normal, m_findText, &ok);
        if (!ok || text.isEmpty()) return;
        m_findText = text;
    }
    QTextDocument *doc = m_output->document();
    QTextCursor from = m_output->textCursor();
    if (!from.hasSelection()) from.movePosition(QTextCursor::End);
    QTextCursor hit = doc->find(m_findText, from.selectionStart(), QTextDocument::FindBackward);
    if (hit.isNull()) hit = doc->find(m_findText, doc->characterCount() - 1, QTextDocument::FindBackward);
    if (hit.isNull()) { m_world->warn("Not found: " + m_findText); return; }
    m_output->setTextCursor(hit);
    m_output->ensureCursorVisible();
}

// Murmur's own message: in the output ([murmur], cyan: the phone screen shows no status bar) and, as before 0.17.1, in
// the status bar for a few seconds
void MainWindow::say(const QString &text)
{
    m_world->say(text);
    statusBar()->showMessage(text, 3000);
}

// Shown or hidden everywhere: an override cursor beats every widget's own (and the hotspots')
void MainWindow::showPointer(bool on)
{
    m_pointer->setChecked(on);
    if (!on && !QApplication::overrideCursor()) QApplication::setOverrideCursor(Qt::BlankCursor);
    else if (on && QApplication::overrideCursor()) QApplication::restoreOverrideCursor();
}

void MainWindow::setOutputFont(const QString &family, int points)
{
    points = qBound(6, points, 40);
    QSettings picked(m_world->appDir + "window.ini", QSettings::IniFormat);
    picked.setValue("display/output_font", family);
    picked.setValue("display/output_font_size", points);
    picked.sync();
    m_output->setFont(clientFont(m_world, "output"));   // also tells plugins (GetAlphaOption("output_font_name"))
    say(QString("Output font: %1 %2").arg(m_output->font().family()).arg(points));
}

// Host and port, saved in window.ini [world] (wins over murmur.ini and the world file); connects at once
// when not connected, else the next Connect uses them.
void MainWindow::editConnection()
{
    QDialog dialog(this);
    dialog.setWindowTitle("Connection Settings");
    auto *host = new QLineEdit(m_world->host);
    auto *port = new QSpinBox;
    port->setRange(1, 65535);
    port->setValue(m_world->port);
    auto *buttons = new QDialogButtonBox(QDialogButtonBox::Save | QDialogButtonBox::Cancel);
    connect(buttons, &QDialogButtonBox::accepted, &dialog, &QDialog::accept);
    connect(buttons, &QDialogButtonBox::rejected, &dialog, &QDialog::reject);
    auto *form = new QFormLayout(&dialog);
    form->addRow("Host:", host);
    form->addRow("Port:", port);
    form->addRow(new QLabel("Aardwolf: aardmud.org, port 23, 4000 or 4010.\nPort 7777 is the same game without the wolf login screen."));
    form->addRow(buttons);
    if (dialog.exec() != QDialog::Accepted || host->text().trimmed().isEmpty()) return;

    m_world->host = host->text().trimmed();
    m_world->port = quint16(port->value());
    QSettings picked(m_world->appDir + "window.ini", QSettings::IniFormat);
    picked.setValue("world/host", m_world->host);
    picked.setValue("world/port", m_world->port);
    picked.sync();
    if (!m_world->connectToMud())
        say(QString("Saved %1:%2. Disconnect and Connect to use it.").arg(m_world->host).arg(m_world->port));
}

// 0.18.6 (user: "snap my drags to the bottom too", the end as a clip): let go within rows of the end, the output goes
// to the end and follows again (0.18.7: rows in finger terms, 2 lines for a finger on the text, the last kClipPx of a
// scroll bar; 0.18.6 had 2 lines for both, a fraction of a pixel of a scroll bar's thumb in a long buffer). Counted from where the end was last seen (m_endGap): with the empty line new text goes
// on, that is one short of the scroll bar's maximum.
void MainWindow::clipToEnd(int rows)
{
    QScrollBar *bar = m_output->verticalScrollBar();
    if (m_paused && bar->maximum() - m_endGap - bar->value() <= rows) bar->setValue(bar->maximum());
}

// The view shows the end: the scroll bar at its maximum, or the last line with text whole on screen. With wrapped
// lines Qt's range counts more lines than there are (they are laid out only once shown), and a scroll bar dragged to
// its maximum is put back short of it, the empty line new text goes on just below the view (0.18.2 checked that
// line: on the phone's 15 px rows it was below, so it stayed paused and the splitscreen came back on the next line).
bool MainWindow::atEnd() const
{
    const QScrollBar *bar = m_output->verticalScrollBar();
    if (bar->value() >= bar->maximum()) return true;
    // more than a screen back is never the end (0.18.5): right after a jump far back, before Qt lays out the lines now
    // shown, the checks below took the bottom of the view for the last line
    if (bar->maximum() - bar->value() > m_output->viewport()->height() / qMax(1, m_output->fontMetrics().lineSpacing()))
        return false;
    QTextBlock last = m_output->document()->lastBlock();
    if (last.length() <= 1 && last.previous().isValid()) last = last.previous();   // the empty line new text goes on
    const int vh = m_output->viewport()->height();
    if (m_output->cursorForPosition(QPoint(0, vh - 1)).block().blockNumber() < last.blockNumber())
        return false;   // not even at the bottom edge (cheap; cursorRect walks every line from the top of the view)
    QTextCursor end(last);
    end.movePosition(QTextCursor::EndOfBlock);
    const QRect r = m_output->cursorRect(end);
    return r.height() > 0 && r.bottom() <= vh;
}

// Text goes at the very end; the view follows it unless the user scrolled up.
void MainWindow::appendRun(const QString &text, const Style &style)
{
    QTextCharFormat format;
    format.setForeground(style.fg);
    if (style.bg.isValid()) format.setBackground(style.bg);
    format.setFontUnderline(style.underline);
    if (!style.link.isEmpty()) {
        format.setAnchor(true);
        format.setAnchorHref((style.url ? "url:" : "cmd:") + style.link);
        format.setToolTip(style.hint.isEmpty() ? style.link : style.hint);
    }
    QTextCursor cursor(m_output->document());
    cursor.movePosition(QTextCursor::End);
    cursor.insertText(text, format);
    if (!m_paused) m_output->verticalScrollBar()->setValue(m_output->verticalScrollBar()->maximum());   // running: at the end
}

// A full buffer (maximumBlockCount) drops its oldest line on each new one. As MUSHclient, the text shown
// stays put when scrolled back: the splitscreen's upper part kept sliding up once the buffer was full.
void MainWindow::newline()
{
    QTextDocument *doc = m_output->document();
    QScrollBar *bar = m_output->verticalScrollBar();
    const bool follow = !m_paused && (bar->value() >= bar->maximum() - 40 || atEnd());
    const QTextBlock top = m_output->cursorForPosition(QPoint(0, 0)).block();   // the top line shown
    const int topLine = top.firstLineNumber();

    QTextCursor cursor(doc);
    cursor.movePosition(QTextCursor::End);
    cursor.insertBlock(QTextBlockFormat(), QTextCharFormat());   // links/colours don't carry over

    if (follow) bar->setValue(bar->maximum());
    else if (top.isValid()) bar->setValue(bar->value() - (topLine - top.firstLineNumber()));   // lines dropped above it
}

// A command as typed: Enter in the input bar (fromInput), or DoCommand("RepeatLastCommand"), which as MUSHclient
// sends the newest history entry again and leaves the input bar as it is.
void MainWindow::sendTyped(const QString &typed, bool fromInput)
{
    const QString command = m_world->commandEntered(typed);
    if (command == "\t") return;                     // a plugin kept it (keyboard lockout)
    if (fromInput) m_input->clear();
    if (command == "\r") return;
    m_input->remember(typed);
    // auto_repeat (world file), as MUSHclient: the command stays, selected, so Enter sends it
    // again and typing replaces it. Set before running it, so a script's SetCommand still wins.
    if (fromInput && m_world->autoRepeat()) {
        m_input->setText(command);
        m_input->selectAll();
    }
    if (m_world->options.value("unpause_on_send", "1") != "0") {   // typing goes back to the bottom
        m_paused = false;
        m_output->verticalScrollBar()->setValue(m_output->verticalScrollBar()->maximum());
    }
    if (!m_world->isConnected() && !command.startsWith("\\\\\\")) m_world->warn("Not connected (Connection > Connect, or Cmd+K)");
    m_world->execute(command);
}

// As MUSHclient's Display > Clear Output Buffer: asks first (No by default), then empties the output
// and the line list plugins read (GetLineInfo). The log, command history, plugins and variables stay.
// Tests: MURMUR_CONFIRM=yes answers Yes and prints the question.
void MainWindow::clearOutput()
{
    const QString question = QString("Are you SURE you want to clear all %1 lines in the output window?").arg(outputRowCount());
    if (qEnvironmentVariable("MURMUR_CONFIRM") == "yes") {
        std::printf("CONFIRM %s\n", qPrintable(question));
        std::fflush(stdout);
    } else if (QMessageBox::question(this, "Murmur", question, QMessageBox::Yes | QMessageBox::No, QMessageBox::No) != QMessageBox::Yes)
        return;
    m_world->deleteOutput();
}

void MainWindow::deleteOutput()
{
    QTextCursor all(m_output->document());
    all.select(QTextCursor::Document);
    all.removeSelectedText();
    m_lines.clear();
}

// The `count` lines before the last (open) one go; a MUD line still waiting for its triggers keeps
// its place (positions after the cut move back, pieces inside it are gone).
void MainWindow::deleteLastLines(int count)
{
    QTextDocument *doc = m_output->document();
    const QTextBlock last = doc->lastBlock();
    const QTextBlock first = doc->findBlockByNumber(qMax(0, last.blockNumber() - count));
    const int from = first.position(), to = last.position();
    if (to <= from) return;
    QTextCursor cut(doc);
    cut.setPosition(from);
    cut.setPosition(to, QTextCursor::KeepAnchor);
    cut.removeSelectedText();
    const int removed = to - from;
    for (QList<LineRange> &pieces : m_lines)
        for (LineRange &r : pieces) {
            auto move = [&](int &pos) { if (pos >= to) pos -= removed; else if (pos >= from) pos = -1; };
            move(r.start);
            move(r.end);
        }
}

// As MUSHclient's NoteHr; Qt draws the rule under the block (QTextFormat::BlockTrailingHorizontalRulerWidth).
void MainWindow::rule()
{
    QTextCursor cursor(m_output->document());
    cursor.movePosition(QTextCursor::End);
    QTextBlockFormat format = cursor.blockFormat();
    format.setProperty(QTextFormat::BlockTrailingHorizontalRulerWidth, QTextLength(QTextLength::PercentageLength, 100));
    cursor.setBlockFormat(format);
    m_area->hasRules = true;
}

void MainWindow::mudLineDone(long line, bool omit)
{
    const QList<LineRange> pieces = m_lines.take(line);
    if (!omit) return;
    for (int i = pieces.size() - 1; i >= 0; --i) {   // last first: earlier positions stay valid
        const LineRange &r = pieces[i];
        if (r.start < 0 || r.end < r.start) continue;
        QTextCursor cursor(m_output->document());
        cursor.setPosition(r.start);
        cursor.setPosition(r.end, QTextCursor::KeepAnchor);
        cursor.removeSelectedText();
    }
}

// Hyperlink: click runs the command (as if typed) or opens the web address.
bool MainWindow::eventFilter(QObject *watched, QEvent *event)
{
    if ((watched == m_input || watched == this)
        && (event->type() == QEvent::Move || event->type() == QEvent::Resize || event->type() == QEvent::Show))
        QTimer::singleShot(0, this, [this] { inputRectCue(); });   // after the layout settles
    if (watched == m_output->viewport()) {
        if (event->type() == QEvent::ContextMenu) {
            showOutputMenu(static_cast<QContextMenuEvent *>(event)->globalPos());
            return true;
        }
        if (event->type() == QEvent::MouseButtonRelease) {
            const auto *me = static_cast<QMouseEvent *>(event);
            const QString href = m_output->anchorAt(me->position().toPoint());
            if (href.startsWith("url:")) QDesktopServices::openUrl(QUrl(href.mid(4)));
            else if (href.startsWith("cmd:")) m_world->execute(href.mid(4));
            if (!href.isEmpty()) { m_input->setFocus(); return true; }
        } else if (event->type() == QEvent::MouseMove) {
            const auto *me = static_cast<QMouseEvent *>(event);
            const QPoint pos = me->position().toPoint();
            const bool onLink = !m_output->anchorAt(pos).isEmpty();
            m_output->viewport()->setCursor(onLink ? Qt::PointingHandCursor : Qt::IBeamCursor);
            if (onLink && m_world->tooltips) QToolTip::showText(me->globalPosition().toPoint(), m_output->cursorForPosition(pos).charFormat().toolTip());
            else QToolTip::hideText();
        }
    }
    return QMainWindow::eventFilter(watched, event);
}

// ---------------------------------------------------------------- View

QWidget *MainWindow::outputArea() const { return m_area; }

void MainWindow::selectCommand(int first, int last)
{
    const int len = int(m_input->text().size());
    const int from = qBound(0, first - 1, len);
    const int to = last < 0 ? len : qBound(from, last, len);
    m_input->setSelection(from, to - from);
}

QPair<int, int> MainWindow::commandSelection() const
{
    if (!m_input->hasSelectedText()) return {m_input->cursorPosition() + 1, m_input->cursorPosition()};
    const int start = m_input->selectionStart();
    return {start + 1, start + int(m_input->selectedText().size())};
}

void MainWindow::setCommandHeight(int pixels)
{
    // 0: no height but still there and focused, as in MUSHclient, so typing still reaches it (the
    // Aardwolf package's floating input bar shows what is typed in a miniwindow of its own).
    // Plugins size it for MUSHclient's Windows edit box (font height + 4); ours has more
    // padding and border, so never go below what it needs to show the whole line (descenders)
    m_input->setFixedHeight(pixels > 0 ? qMax(pixels, m_input->minimumSizeHint().height()) : 0);
}

void MainWindow::setStatus(const QString &text)
{
    m_world->statusText = text;
    statusBar()->showMessage(text);
}

// MUSHclient menu command names (the ones plugins use)
ConfigDialog *MainWindow::configDialog()
{
    if (!m_config) m_config = new ConfigDialog(m_world, this);
    return m_config;
}

bool MainWindow::doCommand(const QString &name)
{
    const QString n = name.toLower();
    if (n == "copy") {
        const QString sel = m_output->textCursor().selectedText().replace(QChar(0x2029), '\n');
        QApplication::clipboard()->setText(sel.isEmpty() ? m_input->selectedText() : sel);
    } else if (n == "paste") m_input->paste();
    else if (n == "selectall") m_output->selectAll();
    else if (n == "activateinputarea") m_input->setFocus();
    else if (n == "configurealiases") configDialog()->showTab(ConfigDialog::Aliases);
    else if (n == "configuretriggers" || n == "testtrigger") configDialog()->showTab(ConfigDialog::Triggers);
    else if (n == "configuretimers") configDialog()->showTab(ConfigDialog::Timers);
    else if (n == "configurevariables") configDialog()->showTab(ConfigDialog::Variables);
    else if (n == "configurekeypad") configDialog()->showTab(ConfigDialog::Keys);
    else if (n == "configuremacros") configDialog()->showTab(ConfigDialog::Macros);
    else if (n.startsWith("macro")) {   // MacroF2, MacroShiftF2, MacroCtrlF2: as pressing the key
        QString key = n.mid(5);
        for (const char *mod : {"shift", "ctrl"})
            if (key.startsWith(mod)) key = QString(mod) + "+" + key.mid(int(strlen(mod)));
        if (!m_accels.contains(key)) return false;
        emit m_accels[key].shortcut->activated();
    }
    else if (n == "clearoutput") clearOutput();
    else if (n == "repeatlastcommand")   // as MUSHclient: once idle (not inside the calling script); none = nothing
        QTimer::singleShot(0, this, [this] {
            if (!m_input->history().isEmpty()) sendTyped(m_input->history().last(), false); });
    else if (n == "configureoutput") configDialog()->showTab(ConfigDialog::Output);
    else if (n == "configurelogging") configDialog()->showTab(ConfigDialog::Logging);
    else if (n == "configurenameandpassword") configDialog()->showTab(ConfigDialog::Connecting);
    else return false;
    return true;
}

// MUSHclient key names ("Ctrl+D", "alt + 1", "Numpad8", "PageUp") as Qt shortcuts. Ctrl means
// the Control key (not Command), so Windows key habits and macOS menu shortcuts do not clash.
// Qt calls the macOS Control key Meta (its Control there is Command); elsewhere Meta is the Super/Windows key.
static QKeySequence keyFromName(const QString &name)
{
    QStringList parts = name.toLower().remove(' ').split('+', Qt::SkipEmptyParts);
    if (parts.isEmpty()) return {};
    const QString key = parts.takeLast();
    int mods = 0;
    for (const QString &m : parts) {
#ifdef Q_OS_MACOS
        if (m == "ctrl" || m == "control") mods |= Qt::MetaModifier;      // the Control key on macOS
#else
        if (m == "ctrl" || m == "control") mods |= Qt::ControlModifier;   // Linux: Meta was Super, so Ctrl+D needed Super+D
#endif
        else if (m == "alt") mods |= Qt::AltModifier;
        else if (m == "shift") mods |= Qt::ShiftModifier;
    }
    static const QMap<QString, int> names{
        {"pageup", Qt::Key_PageUp}, {"pagedown", Qt::Key_PageDown}, {"prior", Qt::Key_PageUp}, {"next", Qt::Key_PageDown},
        {"home", Qt::Key_Home}, {"end", Qt::Key_End}, {"insert", Qt::Key_Insert}, {"delete", Qt::Key_Delete},
        {"up", Qt::Key_Up}, {"down", Qt::Key_Down}, {"left", Qt::Key_Left}, {"right", Qt::Key_Right},
        {"esc", Qt::Key_Escape}, {"escape", Qt::Key_Escape}, {"tab", Qt::Key_Tab}, {"space", Qt::Key_Space},
        {"enter", Qt::Key_Return}, {"return", Qt::Key_Return}, {"backspace", Qt::Key_Backspace}};
    static const QMap<QString, int> keypad{
        {"add", Qt::Key_Plus}, {"subtract", Qt::Key_Minus}, {"multiply", Qt::Key_Asterisk},
        {"divide", Qt::Key_Slash}, {"decimal", Qt::Key_Period}};
    if (key.startsWith("numpad") && key.size() == 7 && key[6].isDigit())
        return QKeySequence(mods | Qt::KeypadModifier | (Qt::Key_0 + key[6].digitValue()));
    if (keypad.contains(key)) return QKeySequence(mods | Qt::KeypadModifier | keypad[key]);
    if (names.contains(key)) return QKeySequence(mods | names[key]);
    if (key.size() >= 2 && key[0] == 'f' && key.mid(1).toInt() >= 1) return QKeySequence(mods | (Qt::Key_F1 + key.mid(1).toInt() - 1));
    if (key.size() == 1) return QKeySequence(mods | QKeySequence(key.toUpper())[0].key());
    return {};
}

void MainWindow::setAccelerator(const QString &key, const QString &send, int sendTo, const QString &pluginId)
{
    const QString id = key.toLower().remove(' ');
    if (m_accels.contains(id)) delete m_accels.take(id).shortcut;
    if (send.isEmpty()) {   // empty = remove it; a key the world sets (keypad, macro) gets its command back
        for (const World::WorldKey &k : m_world->worldKeys())
            if (k.key.toLower() == id) setAccelerator(k.key, k.send, k.sendTo, QString());
        return;
    }
    const QKeySequence seq = keyFromName(key);
    if (seq.isEmpty()) { m_world->warn("Accelerator: unknown key '" + key + "'"); return; }
    auto *sc = new QShortcut(seq, this);
    sc->setContext(Qt::ApplicationShortcut);
    m_accels[id] = Accel{sc, send, sendTo, pluginId};
    connect(sc, &QShortcut::activated, this, [this, id] {
        const Accel a = m_accels.value(id);
        Plugin *p = m_world->plugin(a.pluginId);
        if (!p) return;
        if (a.pluginId.isEmpty() && !macroGoesAhead(id, a.send, a.sendTo)) return;
        if (a.sendTo == 10) m_world->execute(a.send);
        else if (a.sendTo == -1) pasteCommand(a.send);   // an "insert" macro
        else m_world->sendTo(p, a.sendTo, a.send, "Accelerator: " + id, QString());
    });
}

// As MUSHclient's SendMacro (Fiendish's fork, sendvw.cpp): the quit macro asks first ("Quit from Aardwolf?");
// a macro that replaces the command line asks before it wipes out what you typed yourself
// (CheckTyping; world option confirm_before_replacing_typing, on unless set to n)
bool MainWindow::macroGoesAhead(const QString &id, const QString &send, int sendTo)
{
    QString name;
    for (const World::Macro &m : std::as_const(m_world->macros))
        if (World::macroKeys().contains(m.name) && World::macroAccelerator(m.name).toLower().remove(' ') == id) name = m.name;
    if (name.isEmpty()) return true;   // a keypad key
    if (name == "quit")
        return QMessageBox::question(this, "Murmur", QString("Quit from %1?").arg(m_world->worldName)) == QMessageBox::Yes;
    const QString typed = m_input->text();
    if (sendTo != 1 || !m_input->isModified() || typed.isEmpty() || !m_world->optionOn("confirm_before_replacing_typing"))
        return true;
    auto cut = [](const QString &t) { return t.size() > 200 ? t.left(200) + " ..." : t; };
    return QMessageBox::question(this, "Murmur", QString("Replace your typing of\n\n\"%1\"\n\nwith\n\n\"%2\"?").arg(cut(typed), cut(send)),
                                 QMessageBox::Ok | QMessageBox::Cancel, QMessageBox::Cancel) == QMessageBox::Ok;
}

QList<Notepad *> MainWindow::notepads() const { return findChildren<Notepad *>(QString(), Qt::FindDirectChildrenOnly); }

Notepad *MainWindow::newNotepad(const QString &title, bool activate)
{
    auto *n = new Notepad(title, this);
    if (activate) n->activate();
    else {   // AppendToNotepad, ReplaceNotepad: shown, the main window keeps the focus
        n->setAttribute(Qt::WA_ShowWithoutActivating);
        n->show();
    }
    return n;
}

// The keypad's and the macros' keys as accelerators; keys a plugin took stay the plugin's
// a smaller limit drops the oldest lines at once, as MUSHclient
void MainWindow::applyOutputLines() { m_output->setMaximumBlockCount(m_world->outputLines()); }

void MainWindow::applyWorldKeys()
{
    for (const QString &id : std::as_const(m_worldKeys))   // the last set: gone unless set again below
        if (m_accels.contains(id) && m_accels[id].pluginId.isEmpty()) delete m_accels.take(id).shortcut;
    m_worldKeys.clear();
    for (const World::WorldKey &k : m_world->worldKeys()) {
        const QString id = k.key.toLower();
        if (m_accels.contains(id) && !m_accels[id].pluginId.isEmpty()) continue;
        setAccelerator(k.key, k.send, k.sendTo, QString());
        m_worldKeys << id;
    }
}

QStringList MainWindow::accelerators() const
{
    QStringList out;
    for (auto it = m_accels.cbegin(); it != m_accels.cend(); ++it) out << it.key() + " = " + it.value().send;
    return out;
}

// Output lines are the text view's blocks: line n = block n - 1.
View::Selection MainWindow::outputSelection() const
{
    const QTextCursor c = m_output->textCursor();
    if (!c.hasSelection()) return {};
    QTextCursor a(m_output->document()), b(m_output->document());
    a.setPosition(c.selectionStart());
    b.setPosition(c.selectionEnd());
    return {a.blockNumber() + 1, a.positionInBlock() + 1, b.blockNumber() + 1, b.positionInBlock()};
}

void MainWindow::setOutputSelection(const Selection &s)
{
    QTextDocument *doc = m_output->document();
    const QTextBlock from = doc->findBlockByNumber(s.startLine - 1), to = doc->findBlockByNumber(s.endLine - 1);
    if (!from.isValid() || !to.isValid()) return;
    QTextCursor c(doc);
    c.setPosition(from.position() + qBound(0, s.startColumn - 1, from.length() - 1));
    c.setPosition(to.position() + qBound(0, s.endColumn, to.length() - 1), QTextCursor::KeepAnchor);
    m_output->setTextCursor(c);
}

int MainWindow::scrollPosition() const { return m_output->verticalScrollBar()->value() * outputFontHeight(); }

void MainWindow::setScroll(int position, bool barVisible)
{
    m_output->setVerticalScrollBarPolicy(barVisible ? Qt::ScrollBarAsNeeded : Qt::ScrollBarAlwaysOff);
    QScrollBar *bar = m_output->verticalScrollBar();
    if (position == -1) bar->setValue(bar->maximum());
    else if (position >= 0) bar->setValue(position / qMax(1, outputFontHeight()));
}

bool MainWindow::scrollBarVisible() const { return m_output->verticalScrollBarPolicy() != Qt::ScrollBarAlwaysOff; }

const char *MainWindow::setBackgroundImage(const QString &file, int mode) { return m_area->setBackgroundImage(file, mode); }

int MainWindow::outputFontHeight() const { return QFontMetrics(m_output->font()).height(); }

int MainWindow::outputRowCount() const { return m_output->document()->lineCount(); }

QSize MainWindow::inputFontSize() const
{
    const QFontMetrics fm(m_input->font());
    return QSize(fm.averageCharWidth(), fm.height());
}

void MainWindow::closeEvent(QCloseEvent *e)
{
    if (e->spontaneous())   // closed by the user: changed notepads offer to save first, as MUSHclient
        for (Notepad *n : notepads())
            if (!n->askSave()) { e->ignore(); return; }
    QSettings(m_world->appDir + "window.ini", QSettings::IniFormat).setValue("window/geometry", saveGeometry());
    QMainWindow::closeEvent(e);
}

// Help > About Murmur: the version, what it was built with, and where to read more
void MainWindow::showAbout()
{
    const QString repo = "https://github.com/aard-aoric/murmur";
    QDialog box(this);
    box.setWindowTitle("About Murmur");
    auto *text = new QLabel(QString("<p><b style='font-size:large'>Murmur %1</b><br>A MUSHclient-compatible client for macOS and Linux.</p>"
                                    "<p>Built with Qt %2.</p>"
                                    "<p><a href='%3'>%3</a><br><a href='%3/blob/main/CHANGELOG.md'>What's new (CHANGELOG)</a><br>"
                                    "<a href='%3/blob/main/HELP.md'>Help (HELP.md)</a></p>")
                                .arg(MURMUR_VERSION, qVersion(), repo));
    text->setOpenExternalLinks(true);
    auto *ok = new QDialogButtonBox(QDialogButtonBox::Ok);
    connect(ok, &QDialogButtonBox::accepted, &box, &QDialog::accept);
    auto *layout = new QVBoxLayout(&box);
    layout->addWidget(text);
    layout->addWidget(ok);
    box.exec();
}
