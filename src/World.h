// The world: connection, text processing, triggers/aliases/timers, plugins, output.
#pragma once
#include "Ansi.h"
#include "Telnet.h"
#include <QDateTime>
#include <QFile>
#include <QMap>
#include <QObject>
#include <QRect>
#include <QSize>
#include <QSet>
#include <QStringDecoder>
#include <QTimer>
#include <deque>
#include <functional>
#include <map>
#include <memory>
#include <vector>

class MiniWindow;
class Notepad;

// What the Lua API needs from the window: the command line, the output view, the status bar
// and keys. MainWindow implements it.
class View {
public:
    virtual ~View() = default;
    virtual QString commandText() const = 0;
    virtual QStringList commandHistory() const = 0;         // the input bar's history, oldest first
    virtual void setCommandText(const QString &text) = 0;
    virtual QString pasteCommand(const QString &text) = 0;   // at the cursor, over the selection; returns what it replaced
    virtual void selectCommand(int first, int last) = 0;   // 1-based columns; last -1 = to the end
    virtual QPair<int, int> commandSelection() const = 0;  // 1-based first/last column (GetInfo 236/237)
    virtual int commandCursor() const = 0;                 // 1-based
    virtual bool commandFocused() const = 0;               // the input bar has the keyboard focus
    virtual void setCommandHeight(int pixels) = 0;         // 0: no height, still focused (MUSHclient)
    virtual int commandHeight() const = 0;
    virtual void setStatus(const QString &text) = 0;
    virtual bool doCommand(const QString &name) = 0;       // menu commands: copy, paste, ActivateInputArea, ...
    virtual void setAccelerator(const QString &key, const QString &send, int sendTo, const QString &pluginId) = 0;
    virtual QStringList accelerators() const = 0;
    struct Selection { int startLine = 0, startColumn = 0, endLine = 0, endColumn = 0; };
    virtual Selection outputSelection() const = 0;          // 1-based; all 0 = none
    virtual void setOutputSelection(const Selection &s) = 0;
    virtual int scrollPosition() const = 0;                 // pixels from the top
    virtual void setScroll(int position, bool barVisible) = 0;   // -1 = bottom, -2 = stay
    virtual bool scrollBarVisible() const = 0;
    virtual void setPaused(bool paused) = 0;
    virtual bool paused() const = 0;
    virtual const char *setBackgroundImage(const QString &file, int mode) = 0;   // error code name
    virtual int outputFontHeight() const = 0;
    virtual int outputRowCount() const = 0;   // display rows (wrapped lines count each row), the scroll position's unit
    virtual QSize inputFontSize() const = 0;
    virtual QList<Notepad *> notepads() const = 0;                        // open notepads, oldest first
    virtual Notepad *newNotepad(const QString &title, bool activate) = 0;  // shown; activate = brought to the front
    virtual void applyWorldKeys() = 0;
    virtual void deleteLastLines(int count) = 0;          // the newest finished lines (the open one stays)
    virtual void deleteOutput() = 0;                       // all of it, no question
    virtual void addToHistory(const QString &command) = 0;  // the input bar's history (SendPush)
    virtual void applyOutputLines() = 0;   // World::outputLines() as the output's limit (after a change)   // World::worldKeys as accelerators (after a change); a plugin's key wins
};

class Plugin;
struct Matcher;
struct Timer;

class World : public QObject {
    Q_OBJECT
public:
    explicit World(QObject *parent = nullptr);
    ~World() override;

    // setup
    QString appDir;            // GetInfo(66): client directory, ends with '/'
    bool tooltips = true;      // murmur.ini [display] tooltips=off: no hover text (a phone has no mouse)
    bool touchScroll = false;  // murmur.ini [display] touch_scroll=on: a one-finger drag scrolls (output and miniwindows)
    QString pluginsDir;        // GetInfo(60)
    QString stateDir;          // where we save plugin state, ends with '/'
    QString importStateDir;    // MUSHclient's state folder, read once per plugin (never written)
    QString worldId;           // from the world file, names the state files
    QString worldName;
    QString worldFile;         // GetInfo(54)
    QString host;
    quint16 port = 0;
    // Auto-login, from the world file's <world> attributes (options): connect_method 0 none,
    // 1 "connect name password", 2 the name then the password
    QString loginName() const { return options.value("player"); }
    QString loginPassword() const;   // kept in base64 when password_base64="y", as MUSHclient does
    void setLogin(const QString &name, const QString &password, int method, const QString &text);
    QString connectText;

    bool loadWorldFile(const QString &path, QString *error);   // site, port, login, id
    bool loadPlugin(const QString &path);   // false: not loaded (error shown), or a skipped placeholder already there
    bool connectToMud();       // false if already connected or connecting (MUSHclient: eWorldOpen)
    bool offline = false;      // --offline: never connect, whoever asks (tests)
    void disconnectFromMud() { m_telnet.disconnectFromHost(); }
    bool isConnected() const { return m_telnet.isConnected(); }
    void shutdown();           // saves plugin state, tells plugins we are closing

    // used by the Lua API
    void noteRun(const QString &text, const QColor &fg, const QColor &bg = QColor(),
                 const QString &link = QString(), const QString &hint = QString(), bool url = false);
    void noteEnd();            // ends the note line (Note = Tell + end)
    void warn(const QString &text);
    void say(const QString &text);   // Murmur's own message: "[murmur] text" in cyan, as our plugins' print_action
    void error(const QString &text);
    // Trace (MUSHclient's SetTrace / GetTrace / TraceOut): "TRACE: [Plugin "name": ]message" notes for the
    // aliases and triggers that match and the timers that fire. p: whose item it is (world script: no prefix).
    bool trace = false;
    void traceOut(Plugin *p, const QString &message);
    QStringList *errorLog = nullptr;   // --check: every error() is also kept here
    QStringList *refusedPlugins = nullptr;   // --check: other plugins the tested one tried to load (not loaded)
    // queue: behind the command queue (MUSHclient's SendMsg). With a speed walk delay, queued lines go out
    // one per delay, and any send waits behind lines already queued; with no delay, all go now.
    void send(const QByteArray &text, bool echo, bool queue = false);
    void sendImmediate(const QByteArray &text, bool echo);   // jumps the queue (SendImmediate)
    QStringList queuedCommands() const;                     // GetQueue
    int discardQueue();                                     // DiscardQueue: how many were dropped
    int speedWalkDelay() const { return options.value("speed_walk_delay").toInt(); }   // ms
    void setSpeedWalkDelay(int ms) { options["speed_walk_delay"] = QString::number(qMax(0, ms)); }
    void sendPacket(const QByteArray &bytes) { m_telnet.sendRaw(bytes); }
    void execute(const QString &command);          // aliases, command stack, script prefix
    QString commandEntered(const QString &command); // typed line through OnPluginCommandEntered: "\t" = keep the box, "\r" = drop
    void simulate(const QByteArray &bytes) { onText(QByteArray(bytes).replace("\r", "")); }   // CRs go, as from the network
    void sendTo(Plugin *p, int where, const QString &text, const QString &what, const QString &variable);
    void stopEvaluatingTriggers(bool allPlugins) { m_stopTriggers = allPlugins ? 2 : 1; }
    Plugin *setCurrent(Plugin *p) { Plugin *old = m_current; m_current = p; return old; }
    Plugin *current() const { return m_current; }
    Plugin *plugin(const QString &id) const;         // "" = world script
    const std::vector<std::unique_ptr<Plugin>> &plugins() const { return m_plugins; }
    Plugin *worldScript() const { return m_worldScript.get(); }
    int broadcast(int message, const QString &text);  // OnPluginBroadcast; returns count
    void callAll(const char *function, const QVariantList &args);   // every enabled plugin that has it

    // Note colours, as MUSHclient: a custom colour (1-16; 0 = the default colours) or RGB (index -1,
    // after SetNoteColourFore / SetNoteColourBack). An invalid back colour = the window's background.
    QColor noteColour() const { return m_noteColour; }
    QColor noteBack() const { return m_noteBack; }
    void setNoteColour(const QColor &c) { m_noteColour = c; m_noteColourIndex = -1; }
    void setNoteBack(const QColor &c) { m_noteBack = c; m_noteColourIndex = -1; }
    int noteColourIndex() const { return m_noteColourIndex; }
    void setNoteColourIndex(int n);   // 0-16
    int noteStyle = 0;                // NoteStyle / GetNoteStyle (kept, not drawn yet)
    bool mapping = false, removeMapReverses = true;   // Get/SetMapping, Get/SetRemoveMapReverses: kept only (no MUSHclient mapper)
    void noteHr();                    // NoteHr: a horizontal rule on a line of its own
    QString recentLines(int count) const;   // GetRecentLines: the last MUD lines, "\n" between
    void deleteLines(int count);      // DeleteLines: the newest finished lines go (an unfinished one stays)
    void deleteOutput();              // DeleteOutput: the output and the line list emptied, no question
    // ExportXML: one item as XML (0 trigger, 1 alias, 2 timer, 3 macro, 4 variable, 5 keypad); "" if none
    QString exportXml(const Plugin *p, int type, const QString &name) const;
    bool echoInput = true;                     // GetEchoInput / display_my_input
    QColor customText[16], customBack[16];     // custom colours 1-16 from the world file
    QStringList worldPlugins;                  // the world file's plugin includes, in order
    QMap<QString, QString> keypad;             // the world file's <keypad>: MUSHclient key name ("8", "Ctrl+.") -> command
    static const QStringList &keypadKeys();    // the 30 keypad key names, in MUSHclient's order
    static QString keypadAccelerator(QString key);   // "8" -> "Numpad8", "Ctrl+." -> "Ctrl+Decimal"
    // A world option that is on unless set to "n" (world file) or 0 (SetOption)
    bool optionOn(const QString &name) const { const QString v = options.value(name); return v != "n" && v != "0"; }
    bool keypadOn() const { return optionOn("keypad_enable"); }
    bool autoRepeat() const { return options.contains("auto_repeat") && optionOn("auto_repeat"); }   // off unless set
    // Lines the output keeps (max_output_lines), as MUSHclient: 200 to 500000, else its default 5000
    static bool outputLinesValid(long n) { return n >= 200 && n <= 500000; }
    int outputLines() const { const long n = options.value("max_output_lines").toLong(); return outputLinesValid(n) ? int(n) : 5000; }
    void applyOutputLines();   // after a change: the oldest lines over the limit go, here and in the view
    struct Macro { QString name, type, send; };   // <macro name="F2" type="send_now|replace|insert"><send>
    QList<Macro> macros;                       // all of the file's, in order; Murmur uses the F-key ones
    static const QStringList &macroKeys();     // MUSHclient's macro names with a key: "F2", "F2+Shift", "F2+Ctrl", "look", ...
    static QString macroAccelerator(const QString &name);   // "F2+Shift" -> "Shift+F2", "look" -> "Ctrl+L"
    struct WorldKey { QString key, send; int sendTo; };      // sendTo 10 execute, 1 replace the command, -1 insert
    QList<WorldKey> worldKeys() const;         // the accelerators the world sets: keypad (when on) and macros
    QString soundPlayer;                       // View > Sound Output (window.ini, else murmur.ini [sound] player=): paplay plays each sound, not Qt
    QByteArray soundOutput;                    // View > Sound Output (window.ini, else murmur.ini [sound] output=): a device id; empty = the default
    QString soundCueFile;                      // murmur.ini [sound] cue_file: each PlaySound / StopSound as a JSON line (phone relay)
                                               // and {"input": [x, y, w, h]}, the input bar on the screen
    QStringList skipPlugins;                   // file names never loaded (Windows-only ones)
    QString statusText;                        // GetInfo(53)
    View *view = nullptr;
    void pluginListChanged();                  // OnPluginListChanged for all, soon (coalesced)
    void unloadPlugin(const QString &id);      // later, like reloadPlugin
    bool enablePlugin(const QString &id, bool on);   // EnablePlugin; false = no such plugin
    // The Plugins window's choices, in plugins.ini (Murmur writes it; the world file stays
    // read-only): plugin files added to / removed from the world file's list (as the list names
    // them, or relative to pluginsDir), and the ids of plugins turned off.
    QStringList pluginsAdded, pluginsRemoved, pluginsDisabled;
    void loadPluginChoices();
    void savePluginChoices() const;
    QString pluginListName(const QString &path) const;   // a plugin file as plugins.ini names it

    // miniwindows: shared by all plugins, by name (as in MUSHclient)
    std::map<QString, std::unique_ptr<MiniWindow>> miniWindows;
    MiniWindow *window(const QString &name) const;
    std::vector<std::pair<QString, MiniWindow *>> windowsInZOrder() const;   // bottom first
    void windowsChanged() { emit miniWindowsChanged(); }
    // a hotspot callback, run in the plugin that added the hotspot: function(flags, hotspot_id)
    void callHotspot(const QString &pluginId, const QString &function, long flags, const QString &hotspotId);
    std::function<QString(MiniWindow *, int x, int y, const QString &items)> showMenu;   // set by the view

    // text rectangle (TextRectangle / GetInfo 272-277) and the output area (GetInfo 280, 281)
    struct TextRect { int left = 0, top = 0, right = 0, bottom = 0, borderOffset = 0, borderWidth = 0;
                      long borderColour = 0, outsideColour = 0; int outsideStyle = 0; };
    TextRect textRect;
    QSize outputSize{800, 600};
    QRect actualTextRect;            // GetInfo 290-293
    void textRectChanged() { emit miniWindowsChanged(); }

    // world options from the world file (GetOption / GetAlphaOption), as text
    QMap<QString, QString> options;

    // finished output lines, newest last (GetLineInfo, GetLinesInBufferCount)
    struct StyleRun { QString text; QColor fg, bg; bool underline = false; QString action, hint; bool url = false; };
    struct Line { QString text; bool note = false, input = false; QDateTime time; QList<StyleRun> styles; };
    std::deque<Line> lines;
    QString partialLine() const { return m_lineOpen ? (m_lineIsNote ? m_noteLine : m_mudLine) : QString(); }
    // line n (1 = oldest kept), counting the unfinished one at the end as MUSHclient does;
    // false if there is no such line. *finished = it has its newline.
    bool lineAt(long n, Line *out, bool *finished = nullptr) const;
    long linesReceived = 0;
    // log file (OpenLog / WriteLog / CloseLog): output, notes and input lines while open
    std::unique_ptr<QFile> log;
    // Logging, as MUSHclient: log_output is on, log_input / log_notes off unless the world file says
    bool logs(const QString &kind) const
    {
        const QString v = options.value("log_" + kind, kind == "output" ? "y" : "n");
        return v != "n" && v != "0";
    }
    const char *openLog(QString name, bool append);   // OpenLog; returns the error code name
    void reloadPlugin(const QString &id);   // ReloadPlugin: close, then load the file again
    void saveAllState();                    // Save("") and quitting; the world's own items into the world file
    void saveWorldFile();                   // the world's own items and login settings, if they changed
    // MUSHclient's send-to choices, by number, in its order
    static const QList<QPair<int, QString>> &sendToChoices();
    // The Configuration window's alias test (MUSHclient's Test command): the aliases the command
    // would fire and what each would send, in order; nothing is run or sent
    QStringList testAlias(const QString &command);

signals:
    void outputRun(const QString &text, const Style &style);
    void outputNewline();
    void outputRule();   // NoteHr: the (empty) line being written is a horizontal rule
    // Each MUD line has a number, so a line a trigger Simulate()s while another line's triggers
    // run (text substitution does this for every line) does not mix up which text to remove.
    void mudLineBegin(long line);   // the next run starts MUD line `line` (or its next piece, after a note)
    void mudLineEnd(long line);     // it has its newline (triggers come next), or a note cut it here
    void mudLineDone(long line, bool omit);   // triggers done; omit = remove its text
    void serverEcho(bool on);  // true = server echoes (password prompt)
    void connectionChanged(bool connected);
    void commandText(const QString &text);   // send_to 1: put text in the command line
    void miniWindowsChanged();
    void pluginsChanged();   // plugins came, went or were reloaded (with OnPluginListChanged)
    void titleRequested(const QString &title);   // SetTitle               // something to redraw (or lay out) in the output area

private:
    void onText(const QByteArray &bytes);
    void onNegotiation(unsigned char verb, unsigned char option);
    void onSubnegotiation(unsigned char option, const QByteArray &data);
    void appendMud(const QString &text, const Style &style);
    void addLine(const QString &text, bool note, bool input);
    void finishNoteLine();
    void screendraw(int type, const QString &text);
    void writeLog(const QString &text, const QString &kind);   // kind: output / notes / input
    void autoLog();   // auto_log_file_name, on connect
    void emitRun(const QString &text, const Style &style, bool note);   // shows it and keeps its style
    void endMudLine();
    void ensureLineStart();
    bool runMatchers(bool aliases, const QString &text, bool *omit = nullptr, const QVariantList &styles = {});
    void fire(Plugin *p, const Matcher &m, const QRegularExpressionMatch &match, const QString &text, bool alias,
              const QVariantList &styles);
    void executeOne(const QString &command);
    bool askPlugins(int option, const char *what);
    void checkTimers();
    void checkTimers(Plugin *p, qint64 now);
    void autoLogin();

    Telnet m_telnet;
    AnsiParser m_ansi;
    QStringDecoder m_decoder{QStringDecoder::Utf8};
    QTimer m_timerTick;
    QTimer m_pluginTick;        // OnPluginTick, 25 times a second (as MUSHclient)
    std::vector<std::unique_ptr<Plugin>> m_plugins;
    std::unique_ptr<Plugin> m_worldScript;
    QMap<QString, QString> m_savedWorldItems;   // the world file's sections as last read or written
    QMap<QString, QString> m_savedSettings;     // its <world> attributes that Murmur writes, and connect_text
    QMap<QString, QString> worldSettings() const;
    QMap<QString, QString> worldItems() const;  // <aliases>, <triggers>, <timers>, <variables> as XML
    Plugin *m_current = nullptr;
    Plugin *m_loading = nullptr;   // the plugin whose script is running for the first time
    QString m_mudLine;          // plain text of the MUD line being received
    QString m_noteLine;         // plain text of the note line being built
    QList<StyleRun> m_mudStyles, m_noteStyles;   // style runs of those two lines
    QColor m_noteColour{0, 255, 255};
    QColor m_noteBack;
    int m_noteColourIndex = -1;
    void sendNow(const QByteArray &line, bool echo);   // one line, out now (OnPluginSend, echo, OnPluginSent)
    struct Queued { QByteArray line; bool echo; };
    std::deque<Queued> m_queue;   // the command queue, drained one line per speed walk delay
    QTimer m_queueTimer;
    bool m_listChangePending = false;
    bool m_inScreendraw = false;
    bool m_inSend = false, m_inSent = false;   // inside OnPluginSend / OnPluginSent
    bool m_mudLineStarted = false;
    bool m_mudLineCut = false;   // a note interrupted the arriving MUD line; its text goes on in a new piece
    long m_mudLineNumber = 0;   // number of the MUD line being received
    bool m_lineOpen = false;    // something already on the current output line
    bool m_lineIsNote = false;  // the open line holds a note (Tell) rather than MUD text
    bool m_serverEcho = false;
    int m_stopTriggers = 0;
    bool m_inTrace = false;     // a trace note's own processing is not traced     // StopEvaluatingTriggers: 1 = this plugin, 2 = all
    int m_ttypeStep = 0;        // terminal type answers: name, ANSI, MTTS (as MUSHclient)
    QSet<int> m_agreedDo;       // options we said DO to
    QSet<int> m_agreedWill;     // options we said WILL to
};
