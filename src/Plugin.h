// One MUSHclient plugin (or the world script): its XML data plus its own Lua state.
#pragma once
#include <QXmlStreamAttributes>
#include <QMap>
#include <QRegularExpression>
#include <QSet>
#include <QHash>
#include <QString>
#include <QVariant>
#include <QVector>

struct lua_State;
class World;

// A trigger or an alias.
struct Matcher {
    QString name, group, script, send, match, variable;
    QRegularExpression re;
    int sendTo = 0;
    int sequence = 100;
    bool enabled = true;
    bool keepEvaluating = false;
    bool omitFromOutput = false;
    bool oneShot = false;
    bool temporary = false;
    bool regexp = false;
    bool ignoreCase = false;
    bool expandVariables = false;   // @name in match and send: the plugin's variable (MUSHclient)
    bool menu = false;              // an alias listed in the output's right-click menu (MUSHclient: Ctrl+click)
    QXmlStreamAttributes xml;       // as read: the world file keeps the ones Murmur does not use (colours, sounds)
    QRegularExpressionMatch lastMatch;   // its last match (GetTriggerWildcard / GetAliasWildcard)
    bool compile();   // builds re from match / regexp / ignoreCase; false if the pattern is bad
};

struct Timer {
    QString name, group, script, send, variable;
    int sendTo = 0;
    int hour = 0, minute = 0;
    double second = 0;                       // "every" interval, or the time of day if atTime
    int offsetHour = 0, offsetMinute = 0;
    double offsetSecond = 0;
    bool enabled = true;
    bool atTime = false;
    bool oneShot = false;
    bool temporary = false;
    bool activeWhenClosed = false;
    QXmlStreamAttributes xml;                // as read (see Matcher)
    qint64 fireAt = 0;                       // ms since epoch
    void reset(qint64 nowMs);                // works out the next fireAt
};

class Plugin {
public:
    Plugin(World *world, bool isWorldScript);
    ~Plugin();

    bool load(const QString &xmlPath, QString *error);
    bool loadHeader(const QString &xmlPath);   // only <plugin>'s attributes: an inert placeholder
    int importXml(const QByteArray &xml);   // ImportXML: returns how many items it added

    // MUSHclient's XML parser accepts a raw '<' or '&' inside attribute values
    // (match="(?P<name>...)"); strict XML does not. This escapes them first.
    static QByteArray lenientXml(const QByteArray &xml);
    // MUSHclient's ConvertToRegularExpression: a "*" wildcard pattern as an anchored regex
    static QString wildcardToRegex(const QString &match);

    // Runs a chunk of Lua. Errors are shown in the output window.
    bool runCode(const QByteArray &code, const QString &chunkName);

    // Calls a (possibly dotted) global function. Returns false if it does not exist
    // or raised an error; *found tells which.
    bool call(const QString &function, const QVariantList &args = {},
              QVariantList *results = nullptr, bool *found = nullptr);
    bool hasFunction(const QString &function);
    void setGlobal(const char *name, const QVariant &value);
    // What its Lua uses now, in bytes (garbage not yet collected included); 0 without Lua.
    // collect = Lua's full garbage collection first: what is really kept (the Plugins window).
    qint64 luaMemory(bool collect = false);

    // Pushes the named function onto L; false (nothing pushed) if there is none.
    static bool pushFunction(lua_State *L, const QString &dottedName);
    void showLuaError(const QString &what, const QString &message);

    // Saved state (variables only, MUSHclient's <worldid>-<pluginid>-state.xml format).
    QString stateFile() const;
    void loadState();
    bool saveStateNow();

    // Name lookups are case-insensitive, as in MUSHclient.
    int findTrigger(const QString &name) const;
    int findAlias(const QString &name) const;
    int findTimer(const QString &name) const;
    void sortMatchers();

    World *world;
    lua_State *L = nullptr;
    const bool isWorldScript;

    QString id, name, author, purpose, description, file, language;
    double version = 0;
    QString versionText;       // as the file writes it (5.10, not 5.1): the Plugins window
    bool enabled = true;
    bool saveState = false;
    bool inert = false;        // a skipped (Windows-only) plugin: listed, "installed" and enabled, but empty

    QVector<Matcher> triggers, aliases;   // sorted by sequence
    QVector<Timer> timers;
    QMap<QString, QByteArray> variables;   // keyed by varKey(name)
    static QString varKey(const QString &name) { return name.trimmed().toLower(); }   // as MUSHclient: names ignore case
    QMap<QByteArray, QMap<QByteArray, QByteArray>> arrays;   // ArrayCreate etc.: this plugin's, not saved
    QSet<QString> brokenCallbacks;   // OnPlugin... callbacks that raised an error
    // expand_variables: the pattern with @name filled in from the current variables (cached)
    const QRegularExpression &matcherRe(const Matcher &m);
    QString expandVariable(const QString &name, bool forMatch, bool regexp, bool forScript) const;
    QHash<QString, QRegularExpression> expandedPatterns;

private:
    bool parseXml(const QString &path, QString *script, QString *error, int depth);
    bool parseXmlData(const QByteArray &data, const QString &path, QString *script, QString *error, int depth);
    void pushVariant(const QVariant &v);
    QVariant toVariant(int index);
};
