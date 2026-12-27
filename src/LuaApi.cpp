// MUSHclient API functions, matching MUSHclient's behaviour (scripting/lua_methods.cpp is the
// reference). Only what the spike needs; more are added as plugins need them.
#include "LuaApi.h"
#include "LuaUtil.h"
#include "Plugin.h"
#include "World.h"
#include "WinCompat.h"

#include <QColor>
#include <QCoreApplication>
#include <QDateTime>
#include <algorithm>
#include <QDir>
#include <QElapsedTimer>
#include <QFileInfo>
#include <QSet>
#include <QUuid>
#include <cstring>
#include <functional>
#include <vector>

extern "C" {
#include <lauxlib.h>
#include <lua.h>
#include <lualib.h>
int luaopen_lpeg(lua_State *L);
int luaopen_lsqlite3(lua_State *L);
int luaopen_socket_core(lua_State *L);
int luaopen_mime_core(lua_State *L);
int luaopen_bits(lua_State *L);
}

// MUSHclient names unlabelled triggers, aliases and timers "*trigger0000000001" etc. (plugins
// enable them by the names GetTriggerList gives)
QString LuaApi::uniqueName(const char *kind)
{
    static long counter = 0;
    return QString("*%1%2").arg(kind).arg(++counter, 10, 10, QChar('0'));
}

namespace {

using namespace LuaUtil;

// ------------------------------------------------------------- output

int L_GetTrace(lua_State *L) { lua_pushboolean(L, world(L)->trace); return 1; }
// as MUSHclient's Lua SetTrace (optboolean, default on: SetTrace(0) is off), no note of its own
int L_SetTrace(lua_State *L) { world(L)->trace = optBool(L, 1, true); return 0; }
int L_TraceOut(lua_State *L) { auto *w = world(L); w->traceOut(w->current(), concatArgs(L)); return 0; }
int L_Note(lua_State *L) { auto *w = world(L); w->noteRun(concatArgs(L), w->noteColour(), w->noteBack()); w->noteEnd(); return 0; }
int L_Tell(lua_State *L) { auto *w = world(L); w->noteRun(concatArgs(L), w->noteColour(), w->noteBack()); return 0; }
int L_print(lua_State *L) { auto *w = world(L); w->noteRun(concatArgs(L, " "), w->noteColour(), w->noteBack()); w->noteEnd(); return 0; }

int colourTell(lua_State *L)
{
    const int n = lua_gettop(L);
    for (int i = 1; i + 2 <= n; i += 3)
        world(L)->noteRun(toStr(L, i + 2), parseColour(optStr(L, i)), parseColour(optStr(L, i + 1)));
    return 0;
}
int L_ColourTell(lua_State *L) { return colourTell(L); }
int L_ColourNote(lua_State *L) { colourTell(L); world(L)->noteEnd(); return 0; }

// Hyperlink(action, text, hint, fg, bg, url): a clickable ColourTell. The action runs as a
// typed command (Execute), or opens in the browser if url is true.
int L_Hyperlink(lua_State *L)
{
    const QString action = toStr(L, 1);
    QString text = optStr(L, 2);
    if (text.isEmpty()) text = action;
    world(L)->noteRun(text, parseColour(optStr(L, 4)), parseColour(optStr(L, 5)), action, optStr(L, 3), LuaUtil::optBool(L, 6));
    return 0;
}

// ------------------------------------------------------------- sending

int L_Send(lua_State *L) { auto *w = world(L); if (!w->isConnected()) return pushCode(L, ec("eWorldClosed")); w->send(concatArgs(L).toUtf8(), true); return pushCode(L, ec("eOK")); }
int L_SendNoEcho(lua_State *L) { auto *w = world(L); if (!w->isConnected()) return pushCode(L, ec("eWorldClosed")); w->send(concatArgs(L).toUtf8(), false); return pushCode(L, ec("eOK")); }
int L_SendPkt(lua_State *L) { auto *w = world(L); if (!w->isConnected()) return pushCode(L, ec("eWorldClosed")); w->sendPacket(toBytes(L, 1)); return pushCode(L, ec("eOK")); }
int L_Execute(lua_State *L) { world(L)->execute(toStr(L, 1)); return pushCode(L, ec("eOK")); }
int L_Simulate(lua_State *L) { world(L)->simulate(toBytes(L, 1)); return 0; }
int L_IsConnected(lua_State *L) { lua_pushboolean(L, world(L)->isConnected()); return 1; }
int L_Connect(lua_State *L) { return pushCode(L, ec(world(L)->connectToMud() ? "eOK" : "eWorldOpen")); }
int L_Disconnect(lua_State *L) { world(L)->disconnectFromMud(); return pushCode(L, ec("eOK")); }

// ------------------------------------------------------------- variables

int L_GetVariable(lua_State *L)
{
    const auto &vars = self(L)->variables;
    const auto it = vars.find(toStr(L, 1));
    if (it == vars.end()) lua_pushnil(L); else pushBytes(L, it.value());
    return 1;
}

int L_SetVariable(lua_State *L)
{
    // only the 2nd argument, as MUSHclient: SetVariable("x", serialize.save(...)) passes a 2nd
    // return value too, which must not end up in the saved text
    lua_settop(L, 2);
    self(L)->variables[toStr(L, 1)] = concatArgs(L, "", 2).toUtf8();
    return pushCode(L, ec("eOK"));
}

int L_DeleteVariable(lua_State *L)
{
    return pushCode(L, self(L)->variables.remove(toStr(L, 1)) ? ec("eOK") : ec("eVariableNotFound"));
}

int variableList(lua_State *L, const Plugin *p)
{
    lua_newtable(L);
    const auto &vars = p->variables;
    for (auto it = vars.cbegin(); it != vars.cend(); ++it) {
        pushStr(L, it.key());
        pushBytes(L, it.value());
        lua_settable(L, -3);
    }
    return 1;
}

int L_GetVariableList(lua_State *L) { return variableList(L, self(L)); }
// "" = the world's own; an unknown plugin gives nothing, as MUSHclient
int L_GetPluginVariableList(lua_State *L)
{
    Plugin *p = world(L)->plugin(toStr(L, 1));
    return p ? variableList(L, p) : 0;
}

int L_GetPluginVariable(lua_State *L)
{
    Plugin *p = world(L)->plugin(toStr(L, 1));
    if (!p) { lua_pushnil(L); return 1; }
    const auto it = p->variables.find(toStr(L, 2));
    if (it == p->variables.end()) lua_pushnil(L); else pushBytes(L, it.value());
    return 1;
}

int L_SaveState(lua_State *L) { return pushCode(L, self(L)->saveStateNow() ? ec("eOK") : ec("ePluginCouldNotSaveState")); }

// ------------------------------------------------------------- plugins

int L_GetPluginID(lua_State *L) { Plugin *p = self(L); pushStr(L, p->isWorldScript ? QString() : p->id); return 1; }
int L_GetPluginName(lua_State *L) { Plugin *p = self(L); pushStr(L, p->isWorldScript ? QString() : p->name); return 1; }

int L_GetPluginInfo(lua_State *L)
{
    Plugin *p = world(L)->plugin(toStr(L, 1));
    if (!p || p->isWorldScript) { lua_pushnil(L); return 1; }
    switch (int(luaL_checknumber(L, 2))) {
    case 1: pushStr(L, p->name); break;
    case 2: pushStr(L, p->author); break;
    case 3: pushStr(L, p->description); break;
    case 5: pushStr(L, p->language); break;
    case 6: pushStr(L, p->file); break;
    case 7: pushStr(L, p->id); break;
    case 8: pushStr(L, p->purpose); break;
    case 9: lua_pushnumber(L, p->triggers.size()); break;
    case 10: lua_pushnumber(L, p->aliases.size()); break;
    case 12: lua_pushnumber(L, p->variables.size()); break;
    case 15: lua_pushboolean(L, p->saveState); break;
    case 16: lua_pushboolean(L, true); break;
    case 17: lua_pushboolean(L, p->enabled); break;
    case 19: lua_pushnumber(L, p->version); break;
    case 20: pushStr(L, QFileInfo(p->file).absolutePath() + "/"); break;
    default: lua_pushnil(L);
    }
    return 1;
}

int L_GetPluginList(lua_State *L)
{
    lua_newtable(L);
    int i = 0;
    for (const auto &p : world(L)->plugins()) {
        pushStr(L, p->id);
        lua_rawseti(L, -2, ++i);
    }
    return 1;
}

int L_IsPluginInstalled(lua_State *L)
{
    Plugin *p = world(L)->plugin(toStr(L, 1));
    lua_pushboolean(L, p && !p->isWorldScript);
    return 1;
}

int L_EnablePlugin(lua_State *L)
{
    return pushCode(L, ec(world(L)->enablePlugin(toStr(L, 1), LuaUtil::optBool(L, 2)) ? "eOK" : "eNoSuchPlugin"));
}

int L_PluginSupports(lua_State *L)
{
    Plugin *p = world(L)->plugin(toStr(L, 1));
    if (!p || p->isWorldScript) return pushCode(L, ec("eNoSuchPlugin"));
    return pushCode(L, p->hasFunction(toStr(L, 2)) ? ec("eOK") : ec("eNoSuchRoutine"));
}

int L_BroadcastPlugin(lua_State *L)
{
    lua_pushnumber(L, world(L)->broadcast(int(luaL_checknumber(L, 1)), optStr(L, 2)));
    return 1;
}

// Lua-to-Lua CallPlugin: copies nil/boolean/number/string arguments and results between
// the two states, as MUSHclient 4.55+ does.
bool copyValue(lua_State *from, int i, lua_State *to)
{
    switch (lua_type(from, i)) {
    case LUA_TNIL: lua_pushnil(to); return true;
    case LUA_TBOOLEAN: lua_pushboolean(to, lua_toboolean(from, i)); return true;
    case LUA_TNUMBER: lua_pushnumber(to, lua_tonumber(from, i)); return true;
    case LUA_TSTRING: { size_t n; const char *s = lua_tolstring(from, i, &n); lua_pushlstring(to, s, n); return true; }
    default: return false;
    }
}

int L_CallPlugin(lua_State *L)
{
    const QString id = toStr(L, 1);
    const QString routine = toStr(L, 2);
    lua_remove(L, 1);
    lua_remove(L, 1);
    const int n = lua_gettop(L);
    auto fail = [L](int code, const QString &why) { lua_pushnumber(L, code); pushStr(L, why); return 2; };

    if (routine.isEmpty()) return fail(ec("eNoSuchRoutine"), "No function name supplied");
    World *w = world(L);
    Plugin *p = w->plugin(id);
    if (!p || p->isWorldScript) return fail(ec("eNoSuchPlugin"), QString("Plugin ID (%1) is not installed").arg(id));
    if (!p->enabled) return fail(ec("ePluginDisabled"), QString("Plugin '%1' (%2) disabled").arg(p->name, id));

    lua_State *pL = p->L;
    const int base = lua_gettop(pL);
    if (!Plugin::pushFunction(pL, routine))
        return fail(ec("eNoSuchRoutine"), QString("No function '%1' in plugin '%2' (%3)").arg(routine, p->name, id));
    if (pL == L) {
        lua_insert(L, 1);   // calling ourselves: function goes below the arguments
    } else {
        lua_checkstack(pL, n + 2);
        for (int i = 1; i <= n; ++i)
            if (!copyValue(L, i, pL)) {
                lua_settop(pL, base);
                return fail(ec("eBadParameter"), QString("Cannot pass argument #%1 (%2 type) to CallPlugin").arg(i + 2).arg(luaL_typename(L, i)));
            }
    }
    Plugin *saved = w->setCurrent(p);
    const int rc = lua_pcall(pL, n, LUA_MULTRET, 0);
    w->setCurrent(saved);
    if (rc != 0) {
        const QString luaError = QString::fromUtf8(lua_tostring(pL, -1));
        p->showLuaError("Run-time error in " + routine + " (CallPlugin)", luaError);
        lua_settop(pL, pL == L ? 0 : base);
        lua_pushnumber(L, ec("eErrorCallingPluginRoutine"));
        pushStr(L, QString("Runtime error in function '%1', plugin '%2' (%3)").arg(routine, p->name, id));
        pushStr(L, luaError);
        return 3;
    }
    if (pL == L) {   // results are already on our stack
        lua_pushnumber(L, ec("eOK"));
        lua_insert(L, 1);
        return lua_gettop(L);
    }
    const int results = lua_gettop(pL) - base;
    lua_settop(L, 0);
    lua_checkstack(L, results + 1);
    lua_pushnumber(L, ec("eOK"));
    for (int i = base + 1; i <= base + results; ++i)
        if (!copyValue(pL, i, L)) lua_pushnil(L);   // tables etc. cannot cross states
    lua_settop(pL, base);
    return results + 1;
}

// ------------------------------------------------------------- triggers / aliases / timers
// Flag values are MUSHclient's (trigger_flag, alias_flag, timer_flag tables below).

enum TriggerFlag { tEnabled = 1, tOmitFromOutput = 4, tKeepEvaluating = 8, tIgnoreCase = 16,
                   tRegexp = 32, tReplace = 1024, tTemporary = 16384, tOneShot = 32768 };
enum AliasFlag { aEnabled = 1, aKeepEvaluating = 8, aIgnoreCase = 32, aRegexp = 128,
                 aReplace = 1024, aTemporary = 16384, aOneShot = 32768 };
enum TimerFlag { mEnabled = 1, mAtTime = 2, mOneShot = 4, mSpeedWalk = 8, mNote = 16,
                 mActiveWhenClosed = 32, mReplace = 1024, mTemporary = 16384 };

// Option values arrive as "y"/"n", "1"/"0", booleans or numbers.
bool optBool(lua_State *L, int i)
{
    if (lua_isboolean(L, i)) return lua_toboolean(L, i);
    const QString v = optStr(L, i).trimmed().toLower();
    return !(v.isEmpty() || v == "0" || v == "n" || v == "no" || v == "false" || v == "f");
}

int addMatcher(lua_State *L, bool trigger, const QString &name, const QString &match, const QString &send,
               int flags, const QString &script, int sendTo, int sequence)
{
    Plugin *p = self(L);
    auto &list = trigger ? p->triggers : p->aliases;
    if (match.isEmpty()) return pushCode(L, ec(trigger ? "eTriggerCannotBeEmpty" : "eAliasCannotBeEmpty"));
    const int existing = trigger ? p->findTrigger(name) : p->findAlias(name);
    if (!name.isEmpty() && existing >= 0) {
        if (!(flags & (trigger ? tReplace : aReplace)))
            return pushCode(L, ec(trigger ? "eTriggerAlreadyExists" : "eAliasAlreadyExists"));
        list.removeAt(existing);
    }
    Matcher m;
    m.name = name.isEmpty() ? LuaApi::uniqueName(trigger ? "trigger" : "alias") : name;
    m.match = match;
    m.send = send;
    m.script = script;
    m.sendTo = sendTo;
    m.sequence = sequence;
    m.enabled = flags & (trigger ? tEnabled : aEnabled);
    m.keepEvaluating = flags & (trigger ? tKeepEvaluating : aKeepEvaluating);
    m.ignoreCase = flags & (trigger ? tIgnoreCase : aIgnoreCase);
    m.regexp = flags & (trigger ? tRegexp : aRegexp);
    m.temporary = flags & (trigger ? tTemporary : aTemporary);
    m.oneShot = flags & (trigger ? tOneShot : aOneShot);
    m.omitFromOutput = trigger && (flags & tOmitFromOutput);
    m.expandVariables = flags & 512;   // ExpandVariables, the same bit for triggers and aliases
    if (!m.compile()) return pushCode(L, ec("eBadRegularExpression"));
    list.append(m);
    p->sortMatchers();
    return pushCode(L, ec("eOK"));
}

// AddTrigger(name, match, send, flags, colour, wildcard, sound, script)
int L_AddTrigger(lua_State *L)
{
    return addMatcher(L, true, optStr(L, 1), toStr(L, 2), optStr(L, 3), int(luaL_optnumber(L, 4, 0)),
                      optStr(L, 8), 0, 100);
}
// AddTriggerEx(name, match, send, flags, colour, wildcard, sound, script, send_to, sequence)
int L_AddTriggerEx(lua_State *L)
{
    return addMatcher(L, true, optStr(L, 1), toStr(L, 2), optStr(L, 3), int(luaL_optnumber(L, 4, 0)),
                      optStr(L, 8), int(luaL_optnumber(L, 9, 0)), int(luaL_optnumber(L, 10, 100)));
}
// AddAlias(name, match, send, flags, script)
int L_AddAlias(lua_State *L)
{
    return addMatcher(L, false, optStr(L, 1), toStr(L, 2), optStr(L, 3), int(luaL_optnumber(L, 4, 0)),
                      optStr(L, 5), 0, 100);
}

QVector<Matcher> &matchers(lua_State *L, bool trigger) { return trigger ? self(L)->triggers : self(L)->aliases; }
int findMatcher(lua_State *L, bool trigger, const QString &name)
{
    return trigger ? self(L)->findTrigger(name) : self(L)->findAlias(name);
}
int notFound(lua_State *L, bool trigger) { return pushCode(L, ec(trigger ? "eTriggerNotFound" : "eAliasNotFound")); }

int enableMatcher(lua_State *L, bool trigger)
{
    const int i = findMatcher(L, trigger, toStr(L, 1));
    if (i < 0) return notFound(L, trigger);
    matchers(L, trigger)[i].enabled = LuaUtil::optBool(L, 2, true);
    return pushCode(L, ec("eOK"));
}
int deleteMatcher(lua_State *L, bool trigger)
{
    const int i = findMatcher(L, trigger, toStr(L, 1));
    if (i < 0) return notFound(L, trigger);
    matchers(L, trigger).removeAt(i);
    return pushCode(L, ec("eOK"));
}
int isMatcher(lua_State *L, bool trigger)
{
    return findMatcher(L, trigger, toStr(L, 1)) < 0 ? notFound(L, trigger) : pushCode(L, ec("eOK"));
}

// Group helpers return how many items were changed, as MUSHclient does.
template <typename T>
int forGroup(QVector<T> &list, const QString &group, bool remove, bool enable)
{
    int n = 0;
    for (int i = list.size() - 1; i >= 0; --i) {
        if (list[i].group.compare(group, Qt::CaseInsensitive) != 0) continue;
        if (remove) list.removeAt(i); else list[i].enabled = enable;
        ++n;
    }
    return n;
}
template <typename T>
int deleteTemporary(QVector<T> &list)
{
    const auto n = list.size();
    list.erase(std::remove_if(list.begin(), list.end(), [](const T &x) { return x.temporary; }), list.end());
    return int(n - list.size());
}

int L_EnableTrigger(lua_State *L) { return enableMatcher(L, true); }
int L_EnableAlias(lua_State *L) { return enableMatcher(L, false); }
int L_DeleteTrigger(lua_State *L) { return deleteMatcher(L, true); }
int L_DeleteAlias(lua_State *L) { return deleteMatcher(L, false); }
int L_IsTrigger(lua_State *L) { return isMatcher(L, true); }
int L_IsAlias(lua_State *L) { return isMatcher(L, false); }
bool enableArg(lua_State *L) { return LuaUtil::optBool(L, 2, true); }
int L_EnableTriggerGroup(lua_State *L) { lua_pushnumber(L, forGroup(self(L)->triggers, toStr(L, 1), false, enableArg(L))); return 1; }
int L_EnableAliasGroup(lua_State *L) { lua_pushnumber(L, forGroup(self(L)->aliases, toStr(L, 1), false, enableArg(L))); return 1; }
int L_EnableTimerGroup(lua_State *L) { lua_pushnumber(L, forGroup(self(L)->timers, toStr(L, 1), false, enableArg(L))); return 1; }
int L_DeleteTriggerGroup(lua_State *L) { lua_pushnumber(L, forGroup(self(L)->triggers, toStr(L, 1), true, false)); return 1; }
int L_DeleteAliasGroup(lua_State *L) { lua_pushnumber(L, forGroup(self(L)->aliases, toStr(L, 1), true, false)); return 1; }
int L_DeleteTimerGroup(lua_State *L) { lua_pushnumber(L, forGroup(self(L)->timers, toStr(L, 1), true, false)); return 1; }
int L_EnableGroup(lua_State *L)
{
    Plugin *p = self(L);
    const QString g = toStr(L, 1);
    const bool on = enableArg(L);
    lua_pushnumber(L, forGroup(p->triggers, g, false, on) + forGroup(p->aliases, g, false, on) + forGroup(p->timers, g, false, on));
    return 1;
}
int L_DeleteGroup(lua_State *L)
{
    Plugin *p = self(L);
    const QString g = toStr(L, 1);
    lua_pushnumber(L, forGroup(p->triggers, g, true, false) + forGroup(p->aliases, g, true, false) + forGroup(p->timers, g, true, false));
    return 1;
}
int L_DeleteTemporaryTriggers(lua_State *L) { lua_pushnumber(L, deleteTemporary(self(L)->triggers)); return 1; }
int L_DeleteTemporaryAliases(lua_State *L) { lua_pushnumber(L, deleteTemporary(self(L)->aliases)); return 1; }
int L_DeleteTemporaryTimers(lua_State *L) { lua_pushnumber(L, deleteTemporary(self(L)->timers)); return 1; }
int L_StopEvaluatingTriggers(lua_State *L) { world(L)->stopEvaluatingTriggers(LuaUtil::optBool(L, 1)); return 0; }

template <typename T>
int listNames(lua_State *L, const QVector<T> &list)
{
    if (list.isEmpty()) { lua_pushnil(L); return 1; }
    lua_newtable(L);
    for (int i = 0; i < list.size(); ++i) { pushStr(L, list[i].name); lua_rawseti(L, -2, i + 1); }
    return 1;
}
int L_GetTriggerList(lua_State *L) { return listNames(L, self(L)->triggers); }
int L_GetAliasList(lua_State *L) { return listNames(L, self(L)->aliases); }
int L_GetTimerList(lua_State *L) { return listNames(L, self(L)->timers); }

// Trigger / alias options by name (Get/SetTriggerOption, Get/SetAliasOption, GetPlugin...Option).
// arg: where the item's name is; the option name and value follow it.
int matcherOption(lua_State *L, Plugin *p, bool trigger, bool set, int arg = 1)
{
    if (!p) { lua_pushnil(L); return 1; }
    const int i = trigger ? p->findTrigger(toStr(L, arg)) : p->findAlias(toStr(L, arg));
    if (i < 0) return notFound(L, trigger);
    Matcher &m = (trigger ? p->triggers : p->aliases)[i];
    const QString opt = toStr(L, arg + 1).toLower();
    struct BoolOpt { const char *name; bool *field; };
    const BoolOpt bools[] = {{"enabled", &m.enabled}, {"keep_evaluating", &m.keepEvaluating},
                             {"omit_from_output", &m.omitFromOutput}, {"one_shot", &m.oneShot},
                             {"regexp", &m.regexp}, {"ignore_case", &m.ignoreCase}, {"temporary", &m.temporary},
                             {"expand_variables", &m.expandVariables}};
    for (const BoolOpt &b : bools)
        if (opt == b.name) {
            if (!set) { lua_pushnumber(L, *b.field ? 1 : 0); return 1; }   // MUSHclient: 1/0, not true/false
            *b.field = optBool(L, arg + 2);
            if (opt == "regexp" || opt == "ignore_case") m.compile();
            return pushCode(L, ec("eOK"));
        }
    struct StrOpt { const char *name; QString *field; };
    const StrOpt strs[] = {{"match", &m.match}, {"send", &m.send}, {"script", &m.script},
                           {"group", &m.group}, {"variable", &m.variable}, {"name", &m.name}};
    for (const StrOpt &o : strs)
        if (opt == o.name) {
            if (!set) { pushStr(L, *o.field); return 1; }
            *o.field = optStr(L, arg + 2);
            if (opt == "match" && !m.compile()) return pushCode(L, ec("eBadRegularExpression"));
            return pushCode(L, ec("eOK"));
        }
    if (opt == "send_to" || opt == "sequence") {
        int &field = opt == "send_to" ? m.sendTo : m.sequence;
        if (!set) { lua_pushnumber(L, field); return 1; }
        field = optStr(L, arg + 2).toInt();
        if (opt == "sequence") p->sortMatchers();
        return pushCode(L, ec("eOK"));
    }
    if (opt == "omit_from_log") {   // accepted, no per-line log control yet
        if (!set) { lua_pushnumber(L, 0); return 1; }
        return pushCode(L, ec("eOK"));
    }
    if (!set) { lua_pushnil(L); return 1; }
    return pushCode(L, ec("eUnknownOption"));
}
int L_GetTriggerOption(lua_State *L) { return matcherOption(L, self(L), true, false); }
int L_SetTriggerOption(lua_State *L) { return matcherOption(L, self(L), true, true); }
int L_GetAliasOption(lua_State *L) { return matcherOption(L, self(L), false, false); }
int L_SetAliasOption(lua_State *L) { return matcherOption(L, self(L), false, true); }
Plugin *pluginArg(lua_State *L) { Plugin *p = world(L)->plugin(toStr(L, 1)); return p && !p->isWorldScript ? p : nullptr; }
int L_GetPluginTriggerOption(lua_State *L) { return matcherOption(L, pluginArg(L), true, false, 2); }
int L_GetPluginAliasOption(lua_State *L) { return matcherOption(L, pluginArg(L), false, false, 2); }

// GetTriggerInfo(name, type) / GetPluginTriggerInfo(plugin, name, type): the selectors plugins use.
int triggerInfo(lua_State *L, Plugin *p, const QString &name, int type)
{
    const int i = p ? p->findTrigger(name) : -1;
    if (i < 0) { lua_pushnil(L); return 1; }
    const Matcher &m = p->triggers[i];
    switch (type) {
    case 1: pushStr(L, m.match); break;
    case 2: pushStr(L, m.send); break;
    case 4: pushStr(L, m.script); break;
    case 5: lua_pushboolean(L, false); break;
    case 6: lua_pushboolean(L, m.omitFromOutput); break;
    case 7: lua_pushboolean(L, m.keepEvaluating); break;
    case 8: lua_pushboolean(L, m.enabled); break;
    case 9: lua_pushboolean(L, m.regexp); break;
    case 10: lua_pushboolean(L, m.ignoreCase); break;
    case 15: lua_pushnumber(L, m.sendTo); break;
    case 16: lua_pushnumber(L, m.sequence); break;
    case 23: lua_pushboolean(L, m.temporary); break;
    case 26: pushStr(L, m.group); break;
    case 27: pushStr(L, m.variable); break;
    default: lua_pushnil(L);
    }
    return 1;
}
int L_GetTriggerInfo(lua_State *L) { return triggerInfo(L, self(L), toStr(L, 1), int(luaL_checknumber(L, 2))); }
int L_GetPluginTriggerInfo(lua_State *L) { return triggerInfo(L, pluginArg(L), toStr(L, 2), int(luaL_checknumber(L, 3))); }

// --- timers

int addTimer(lua_State *L, QString name, int hour, int minute, double second, const QString &send,
             int flags, const QString &script, int sendTo)
{
    Plugin *p = self(L);
    if (hour < 0 || hour > 23 || minute < 0 || minute > 59 || second < 0 || second >= 60)
        return pushCode(L, ec("eTimeInvalid"));
    if (!(flags & mAtTime) && hour == 0 && minute == 0 && second == 0) return pushCode(L, ec("eTimeInvalid"));
    const int existing = name.isEmpty() ? -1 : p->findTimer(name);
    if (existing >= 0) {
        if (!(flags & mReplace)) return pushCode(L, ec("eTimerAlreadyExists"));
        p->timers.removeAt(existing);
    }
    Timer t;
    t.name = name.isEmpty() ? LuaApi::uniqueName("timer") : name;
    t.hour = hour; t.minute = minute; t.second = second;
    t.send = send;
    t.script = script;
    t.sendTo = sendTo;
    if (flags & mNote) t.sendTo = 2;
    if (flags & mSpeedWalk) t.sendTo = 11;
    t.enabled = flags & mEnabled;
    t.atTime = flags & mAtTime;
    t.oneShot = flags & mOneShot;
    t.activeWhenClosed = flags & mActiveWhenClosed;
    t.temporary = flags & mTemporary;
    t.reset(QDateTime::currentMSecsSinceEpoch());
    p->timers.append(t);
    return pushCode(L, ec("eOK"));
}

// AddTimer(name, hour, minute, second, send, flags, script)
int L_AddTimer(lua_State *L)
{
    return addTimer(L, optStr(L, 1), int(luaL_checknumber(L, 2)), int(luaL_checknumber(L, 3)),
                    luaL_checknumber(L, 4), optStr(L, 5), int(luaL_optnumber(L, 6, 0)), optStr(L, 7), 0);
}

// DoAfterSpecial(seconds, text, send_to): a temporary one-shot timer that also runs
// while disconnected, as in MUSHclient.
int doAfter(lua_State *L, double seconds, const QString &text, int sendTo)
{
    if (seconds < 0.1 || seconds >= 86400) return pushCode(L, ec("eTimeInvalid"));
    if (sendTo < 0 || sendTo > 14) return pushCode(L, ec("eOptionOutOfRange"));
    const int h = int(seconds / 3600);
    const int m = int((seconds - h * 3600) / 60);
    return addTimer(L, QString(), h, m, seconds - h * 3600 - m * 60, text,
                    mEnabled | mOneShot | mTemporary | mActiveWhenClosed, QString(), sendTo);
}
int L_DoAfterSpecial(lua_State *L) { return doAfter(L, luaL_checknumber(L, 1), toStr(L, 2), int(luaL_checknumber(L, 3))); }
int L_DoAfter(lua_State *L) { return doAfter(L, luaL_checknumber(L, 1), toStr(L, 2), 0); }
int L_DoAfterNote(lua_State *L) { return doAfter(L, luaL_checknumber(L, 1), toStr(L, 2), 2); }
int L_DoAfterSpeedWalk(lua_State *L) { return doAfter(L, luaL_checknumber(L, 1), toStr(L, 2), 11); }

int timerIndex(lua_State *L) { return self(L)->findTimer(toStr(L, 1)); }
int timerNotFound(lua_State *L) { return pushCode(L, ec("eTimerNotFound")); }

int L_EnableTimer(lua_State *L)
{
    const int i = timerIndex(L);
    if (i < 0) return timerNotFound(L);
    Timer &t = self(L)->timers[i];
    const bool on = enableArg(L);
    if (on && !t.enabled) t.reset(QDateTime::currentMSecsSinceEpoch());   // counts from now
    t.enabled = on;
    return pushCode(L, ec("eOK"));
}
int L_DeleteTimer(lua_State *L)
{
    const int i = timerIndex(L);
    if (i < 0) return timerNotFound(L);
    self(L)->timers.removeAt(i);
    return pushCode(L, ec("eOK"));
}
int L_IsTimer(lua_State *L) { return timerIndex(L) < 0 ? timerNotFound(L) : pushCode(L, ec("eOK")); }
int L_ResetTimer(lua_State *L)
{
    const int i = timerIndex(L);
    if (i < 0) return timerNotFound(L);
    self(L)->timers[i].reset(QDateTime::currentMSecsSinceEpoch());
    return pushCode(L, ec("eOK"));
}
int L_ResetTimers(lua_State *L)
{
    const qint64 now = QDateTime::currentMSecsSinceEpoch();
    for (Timer &t : self(L)->timers) t.reset(now);
    return 0;
}

int timerInfo(lua_State *L, Plugin *p, const QString &name, int type)
{
    const int i = p ? p->findTimer(name) : -1;
    if (i < 0) { lua_pushnil(L); return 1; }
    const Timer &t = p->timers[i];
    switch (type) {
    case 1: lua_pushnumber(L, t.hour); break;
    case 2: lua_pushnumber(L, t.minute); break;
    case 3: lua_pushnumber(L, t.second); break;
    case 4: pushStr(L, t.send); break;
    case 5: pushStr(L, t.script); break;
    case 6: lua_pushboolean(L, t.enabled); break;
    case 7: lua_pushboolean(L, t.oneShot); break;
    case 8: lua_pushboolean(L, t.atTime); break;
    case 13: lua_pushnumber(L, qMax<qint64>(0, t.fireAt - QDateTime::currentMSecsSinceEpoch()) / 1000.0); break;
    case 14: lua_pushboolean(L, t.temporary); break;
    case 19: pushStr(L, t.group); break;
    case 20: lua_pushnumber(L, t.sendTo); break;
    case 26: lua_pushboolean(L, !t.script.isEmpty()); break;
    default: lua_pushnil(L);
    }
    return 1;
}

int L_GetTimerInfo(lua_State *L) { return timerInfo(L, self(L), toStr(L, 1), int(luaL_checknumber(L, 2))); }
int L_GetPluginTimerInfo(lua_State *L) { return timerInfo(L, pluginArg(L), toStr(L, 2), int(luaL_checknumber(L, 3))); }

int timerOption(lua_State *L, Plugin *p, bool set, int arg = 1)
{
    if (!p) { lua_pushnil(L); return 1; }
    const int i = p->findTimer(toStr(L, arg));
    if (i < 0) return timerNotFound(L);
    Timer &t = p->timers[i];
    const QString opt = toStr(L, arg + 1).toLower();
    struct BoolOpt { const char *name; bool *field; };
    const BoolOpt bools[] = {{"enabled", &t.enabled}, {"at_time", &t.atTime}, {"one_shot", &t.oneShot},
                             {"active_closed", &t.activeWhenClosed}, {"temporary", &t.temporary}};
    for (const BoolOpt &b : bools)
        if (opt == b.name) {
            if (!set) { lua_pushnumber(L, *b.field ? 1 : 0); return 1; }   // MUSHclient: 1/0, not true/false
            *b.field = optBool(L, arg + 2);
            t.reset(QDateTime::currentMSecsSinceEpoch());
            return pushCode(L, ec("eOK"));
        }
    struct StrOpt { const char *name; QString *field; };
    const StrOpt strs[] = {{"send", &t.send}, {"script", &t.script}, {"group", &t.group}, {"variable", &t.variable}};
    for (const StrOpt &o : strs)
        if (opt == o.name) {
            if (!set) { pushStr(L, *o.field); return 1; }
            *o.field = optStr(L, arg + 2);
            return pushCode(L, ec("eOK"));
        }
    if (opt == "hour" || opt == "minute" || opt == "second" || opt == "send_to" ||
        opt == "offset_hour" || opt == "offset_minute" || opt == "offset_second") {
        if (!set) {
            const double v = opt == "hour" ? t.hour : opt == "minute" ? t.minute : opt == "second" ? t.second
                           : opt == "send_to" ? t.sendTo : opt == "offset_hour" ? t.offsetHour
                           : opt == "offset_minute" ? t.offsetMinute : t.offsetSecond;
            lua_pushnumber(L, v);
            return 1;
        }
        const double v = optStr(L, arg + 2).toDouble();
        if (opt == "hour") t.hour = int(v); else if (opt == "minute") t.minute = int(v);
        else if (opt == "second") t.second = v; else if (opt == "send_to") t.sendTo = int(v);
        else if (opt == "offset_hour") t.offsetHour = int(v); else if (opt == "offset_minute") t.offsetMinute = int(v);
        else t.offsetSecond = v;
        t.reset(QDateTime::currentMSecsSinceEpoch());
        return pushCode(L, ec("eOK"));
    }
    if (!set) { lua_pushnil(L); return 1; }
    return pushCode(L, ec("eUnknownOption"));
}
int L_GetTimerOption(lua_State *L) { return timerOption(L, self(L), false); }
int L_SetTimerOption(lua_State *L) { return timerOption(L, self(L), true); }
int L_GetPluginTimerOption(lua_State *L) { return timerOption(L, pluginArg(L), false, 2); }

// --- GetTrigger / GetAlias / GetTimer: the result code, then the item's fields (MUSHclient's order)

int L_GetTrigger(lua_State *L)
{
    const Plugin *p = self(L);
    const int i = p->findTrigger(toStr(L, 1));
    if (i < 0) return notFound(L, true);
    const Matcher &m = p->triggers[i];
    const int flags = (m.enabled ? tEnabled : 0) | (m.omitFromOutput ? tOmitFromOutput : 0)
                    | (m.keepEvaluating ? tKeepEvaluating : 0) | (m.ignoreCase ? tIgnoreCase : 0)
                    | (m.regexp ? tRegexp : 0) | (m.oneShot ? tOneShot : 0);
    pushCode(L, ec("eOK"));
    pushStr(L, m.match);
    pushStr(L, m.send);
    lua_pushnumber(L, flags);
    lua_pushnumber(L, m.xml.value("custom_colour").toInt() - 1);   // -1: no colour change
    lua_pushnumber(L, m.xml.value("clipboard_arg").toInt());
    pushStr(L, m.xml.value("sound").toString());
    pushStr(L, m.script);
    return 8;
}

int L_GetAlias(lua_State *L)
{
    const Plugin *p = self(L);
    const int i = p->findAlias(toStr(L, 1));
    if (i < 0) return notFound(L, false);
    const Matcher &m = p->aliases[i];
    enum { aExpand = 512, aSpeedWalk = 2048, aQueue = 4096, aMenu = 8192 };
    const int flags = (m.enabled ? aEnabled : 0) | (m.ignoreCase ? aIgnoreCase : 0) | (m.regexp ? aRegexp : 0)
                    | (m.expandVariables ? aExpand : 0) | (m.sendTo == 11 ? aSpeedWalk : 0) | (m.sendTo == 8 ? aQueue : 0)
                    | (m.menu ? aMenu : 0) | (m.temporary ? aTemporary : 0) | (m.oneShot ? aOneShot : 0);
    pushCode(L, ec("eOK"));
    pushStr(L, m.match);
    pushStr(L, m.send);
    lua_pushstring(L, "");   // parameter: always empty in MUSHclient
    lua_pushnumber(L, flags);
    pushStr(L, m.script);
    return 6;
}

int L_GetTimer(lua_State *L)
{
    const Plugin *p = self(L);
    const int i = p->findTimer(toStr(L, 1));
    if (i < 0) return timerNotFound(L);
    const Timer &t = p->timers[i];
    const int flags = (t.enabled ? mEnabled : 0) | (t.oneShot ? mOneShot : 0) | (t.sendTo == 11 ? mSpeedWalk : 0)
                    | (t.sendTo == 2 ? mNote : 0) | (t.activeWhenClosed ? mActiveWhenClosed : 0);
    pushCode(L, ec("eOK"));
    lua_pushnumber(L, t.hour);
    lua_pushnumber(L, t.minute);
    lua_pushnumber(L, t.second);
    pushStr(L, t.send);
    lua_pushnumber(L, flags);
    pushStr(L, t.script);
    return 7;
}

// GetTriggerWildcard(name, wildcard) / GetAliasWildcard: from the item's last match, by number or
// by name; "" if it has not matched or has no such wildcard, nil if there is no such item.
int matcherWildcard(lua_State *L, bool trigger)
{
    const Plugin *p = self(L);
    const int i = trigger ? p->findTrigger(toStr(L, 1)) : p->findAlias(toStr(L, 1));
    const QString which = toStr(L, 2);
    if (i < 0 || which.isEmpty()) { lua_pushnil(L); return 1; }
    const QRegularExpressionMatch &m = (trigger ? p->triggers : p->aliases)[i].lastMatch;
    bool isNumber = false;
    const int n = which.toInt(&isNumber);
    pushStr(L, isNumber ? m.captured(n) : m.captured(which));
    return 1;
}
int L_GetTriggerWildcard(lua_State *L) { return matcherWildcard(L, true); }
int L_GetAliasWildcard(lua_State *L) { return matcherWildcard(L, false); }

// ------------------------------------------------------------- the command queue, sending variants

int sendWith(lua_State *L, const std::function<void(World *)> &how)
{
    World *w = world(L);
    if (!w->isConnected()) return pushCode(L, ec("eWorldClosed"));
    how(w);
    return pushCode(L, ec("eOK"));
}
int L_SendImmediate(lua_State *L)
{
    const QByteArray text = concatArgs(L).toUtf8();
    return sendWith(L, [&](World *w) { w->sendImmediate(text, w->echoInput); });
}
int L_SendPush(lua_State *L)
{
    const QString text = toStr(L, 1);
    return sendWith(L, [&](World *w) { w->send(text.toUtf8(), true); if (w->view) w->view->addToHistory(text); });
}
// SendSpecial(text, echo, queue, log, history); log: Murmur logs the echoed line (log_input), as Send does
int L_SendSpecial(lua_State *L)
{
    const QString text = toStr(L, 1);
    const bool echo = LuaUtil::optBool(L, 2), queue = LuaUtil::optBool(L, 3), history = LuaUtil::optBool(L, 5);
    return sendWith(L, [&](World *w) { w->send(text.toUtf8(), echo, queue); if (history && w->view) w->view->addToHistory(text); });
}
int L_Queue(lua_State *L)
{
    const QByteArray text = toBytes(L, 1);
    const bool echo = LuaUtil::optBool(L, 2, true);
    return sendWith(L, [&](World *w) { w->send(text, echo, true); });
}
int L_DiscardQueue(lua_State *L) { lua_pushnumber(L, world(L)->discardQueue()); return 1; }
int L_GetQueue(lua_State *L)
{
    const QStringList queued = world(L)->queuedCommands();
    if (queued.isEmpty()) { lua_pushnil(L); return 1; }   // MUSHclient: no array when empty
    lua_newtable(L);
    for (int i = 0; i < queued.size(); ++i) { pushStr(L, queued[i]); lua_rawseti(L, -2, i + 1); }
    return 1;
}
int L_GetSpeedWalkDelay(lua_State *L) { lua_pushnumber(L, world(L)->speedWalkDelay()); return 1; }
int L_SetSpeedWalkDelay(lua_State *L) { world(L)->setSpeedWalkDelay(int(luaL_checknumber(L, 1))); return 0; }

// ------------------------------------------------------------- output

int L_GetRecentLines(lua_State *L) { pushStr(L, world(L)->recentLines(int(luaL_checknumber(L, 1)))); return 1; }
int L_DeleteLines(lua_State *L) { world(L)->deleteLines(int(luaL_checknumber(L, 1))); return 0; }
int L_DeleteOutput(lua_State *L) { world(L)->deleteOutput(); return 0; }
int L_NoteHr(lua_State *L) { world(L)->noteHr(); return 0; }
int L_GetNoteStyle(lua_State *L) { lua_pushnumber(L, world(L)->noteStyle); return 1; }

// Note colours (see World::setNoteColourIndex)
int L_GetNoteColour(lua_State *L) { lua_pushnumber(L, world(L)->noteColourIndex()); return 1; }
int L_SetNoteColour(lua_State *L) { world(L)->setNoteColourIndex(int(luaL_checknumber(L, 1))); return 0; }
int L_GetNoteColourBack(lua_State *L)
{
    const QColor bg = world(L)->noteBack();
    lua_pushnumber(L, toBgr(bg.isValid() ? bg : AnsiParser::paletteColour(0)));
    return 1;
}
int L_SetNoteColourBack(lua_State *L) { world(L)->setNoteBack(fromBgr(long(luaL_checknumber(L, 1)) & 0xFFFFFF)); return 0; }

// SetNormalColour / SetBoldColour(1-8, colour): the ANSI palette (new text)
int setPalette(lua_State *L, int offset)
{
    const int n = int(luaL_checknumber(L, 1));
    if (n >= 1 && n <= 8) AnsiParser::setPaletteColour(n - 1 + offset, fromBgr(long(luaL_checknumber(L, 2)) & 0xFFFFFF));
    return 0;
}
int L_SetNormalColour(lua_State *L) { return setPalette(L, 0); }
int L_SetBoldColour(lua_State *L) { return setPalette(L, 8); }
int setCustom(lua_State *L, QColor *colours)
{
    const int n = int(luaL_checknumber(L, 1));
    if (n >= 1 && n <= 16) colours[n - 1] = fromBgr(long(luaL_checknumber(L, 2)) & 0xFFFFFF);
    return 0;
}
int L_SetCustomColourText(lua_State *L) { return setCustom(L, world(L)->customText); }
int L_SetCustomColourBackground(lua_State *L) { return setCustom(L, world(L)->customBack); }

// Logging switches: the world options log_input / log_notes / log_output (Configure > Logging)
int getLog(lua_State *L, const char *kind) { lua_pushboolean(L, world(L)->logs(kind)); return 1; }
int setLog(lua_State *L, const char *kind) { world(L)->options[QString("log_") + kind] = LuaUtil::optBool(L, 1, true) ? "y" : "n"; return 0; }
int L_GetLogInput(lua_State *L) { return getLog(L, "input"); }
int L_SetLogInput(lua_State *L) { return setLog(L, "input"); }
int L_GetLogNotes(lua_State *L) { return getLog(L, "notes"); }
int L_SetLogNotes(lua_State *L) { return setLog(L, "notes"); }
int L_GetLogOutput(lua_State *L) { return getLog(L, "output"); }
int L_SetLogOutput(lua_State *L) { return setLog(L, "output"); }

// MUSHclient's mapper switches: kept and given back; Murmur has no mapper of its own (the GMCP mapper plugin is separate)
int L_GetMapping(lua_State *L) { lua_pushboolean(L, world(L)->mapping); return 1; }
int L_SetMapping(lua_State *L) { world(L)->mapping = LuaUtil::optBool(L, 1, true); return 0; }
int L_GetRemoveMapReverses(lua_State *L) { lua_pushboolean(L, world(L)->removeMapReverses); return 1; }
int L_SetRemoveMapReverses(lua_State *L) { world(L)->removeMapReverses = luaL_checknumber(L, 1) != 0; return 0; }

// ------------------------------------------------------------- utilities

// StripANSI: as MUSHclient's StripAnsi, ESC [ ... m sequences (and ESC + one character) go
int L_StripANSI(lua_State *L)
{
    const QByteArray in = toBytes(L, 1);
    QByteArray out;
    for (int i = 0; i < in.size();) {
        if (in[i] != '\x1b') { out += in[i++]; continue; }
        if (++i < in.size() && in[i] == '[') {
            while (++i < in.size() && in[i] != 'm') {}
            ++i;
        } else {
            ++i;
        }
    }
    pushBytes(L, out);
    return 1;
}

// Hash: MUSHclient's shs.c, which is SHA-0 (SHA-1 without the rotate in the message expansion), 40 hex digits
QString sha0Hex(QByteArray m)
{
    quint32 h[5] = {0x67452301, 0xEFCDAB89, 0x98BADCFE, 0x10325476, 0xC3D2E1F0};
    const quint64 bits = quint64(m.size()) * 8;
    m.append(char(0x80));
    while (m.size() % 64 != 56) m.append(char(0));
    for (int i = 7; i >= 0; --i) m.append(char((bits >> (i * 8)) & 0xff));
    auto rotl = [](quint32 x, int n) { return (x << n) | (x >> (32 - n)); };
    for (int off = 0; off < m.size(); off += 64) {
        quint32 w[80];
        for (int i = 0; i < 16; ++i)
            w[i] = quint32(uchar(m[off + 4 * i])) << 24 | quint32(uchar(m[off + 4 * i + 1])) << 16
                 | quint32(uchar(m[off + 4 * i + 2])) << 8 | quint32(uchar(m[off + 4 * i + 3]));
        for (int i = 16; i < 80; ++i) w[i] = w[i - 3] ^ w[i - 8] ^ w[i - 14] ^ w[i - 16];
        quint32 a = h[0], b = h[1], c = h[2], d = h[3], e = h[4];
        for (int i = 0; i < 80; ++i) {
            const quint32 f = i < 20 ? ((b & c) | (~b & d)) + 0x5A827999
                            : i < 40 ? (b ^ c ^ d) + 0x6ED9EBA1
                            : i < 60 ? ((b & c) | (b & d) | (c & d)) + 0x8F1BBCDC
                            : (b ^ c ^ d) + 0xCA62C1D6;
            const quint32 t = rotl(a, 5) + f + e + w[i];
            e = d; d = c; c = rotl(b, 30); b = a; a = t;
        }
        h[0] += a; h[1] += b; h[2] += c; h[3] += d; h[4] += e;
    }
    QString out;
    for (quint32 x : h) out += QString("%1").arg(x, 8, 16, QChar('0'));
    return out;
}
int L_Hash(lua_State *L) { pushStr(L, sha0Hex(toBytes(L, 1))); return 1; }

// MtSrand / MtRand: MUSHclient's Mersenne Twister (mt19937ar.c), one for the whole client as there
class MersenneTwister {
public:
    void seed(quint32 s)
    {
        m_mt[0] = s;
        for (m_i = 1; m_i < kN; ++m_i) m_mt[m_i] = 1812433253U * (m_mt[m_i - 1] ^ (m_mt[m_i - 1] >> 30)) + quint32(m_i);
    }
    void seed(const std::vector<quint32> &key)   // init_by_array
    {
        seed(19650218U);
        int i = 1, j = 0;
        for (int k = qMax(kN, int(key.size())); k; --k) {
            m_mt[i] = (m_mt[i] ^ ((m_mt[i - 1] ^ (m_mt[i - 1] >> 30)) * 1664525U)) + key[size_t(j)] + quint32(j);
            if (++i >= kN) { m_mt[0] = m_mt[kN - 1]; i = 1; }
            if (++j >= int(key.size())) j = 0;
        }
        for (int k = kN - 1; k; --k) {
            m_mt[i] = (m_mt[i] ^ ((m_mt[i - 1] ^ (m_mt[i - 1] >> 30)) * 1566083941U)) - quint32(i);
            if (++i >= kN) { m_mt[0] = m_mt[kN - 1]; i = 1; }
        }
        m_mt[0] = 0x80000000U;
    }
    quint32 next()
    {
        static const quint32 mag01[2] = {0, 0x9908b0dfU};
        if (m_i >= kN) {
            if (m_i == kN + 1) seed(quint32(QDateTime::currentMSecsSinceEpoch()));   // never seeded
            int k = 0;
            for (; k < kN - kM; ++k) {
                const quint32 y = (m_mt[k] & 0x80000000U) | (m_mt[k + 1] & 0x7fffffffU);
                m_mt[k] = m_mt[k + kM] ^ (y >> 1) ^ mag01[y & 1];
            }
            for (; k < kN - 1; ++k) {
                const quint32 y = (m_mt[k] & 0x80000000U) | (m_mt[k + 1] & 0x7fffffffU);
                m_mt[k] = m_mt[k + (kM - kN)] ^ (y >> 1) ^ mag01[y & 1];
            }
            const quint32 y = (m_mt[kN - 1] & 0x80000000U) | (m_mt[0] & 0x7fffffffU);
            m_mt[kN - 1] = m_mt[kM - 1] ^ (y >> 1) ^ mag01[y & 1];
            m_i = 0;
        }
        quint32 y = m_mt[m_i++];
        y ^= y >> 11;
        y ^= (y << 7) & 0x9d2c5680U;
        y ^= (y << 15) & 0xefc60000U;
        y ^= y >> 18;
        return y;
    }
    double real()   // [0, 1) with 53 bits, as MUSHclient's genrand
    {
        const quint64 a = next() >> 5, b = next() >> 6;
        return double(a | (b << 27)) / 9007199254740992.0;
    }
private:
    static constexpr int kN = 624, kM = 397;
    quint32 m_mt[kN] = {};
    int m_i = kN + 1;
};
MersenneTwister &twister() { static MersenneTwister mt; return mt; }

int L_MtSrand(lua_State *L)
{
    if (lua_istable(L, 1)) {
        std::vector<quint32> key;
        for (int i = 1;; ++i) {
            lua_rawgeti(L, 1, i);
            if (lua_isnil(L, -1)) { lua_pop(L, 1); break; }
            key.push_back(quint32(luaL_checknumber(L, -1)));
            lua_pop(L, 1);
        }
        if (key.empty()) luaL_error(L, "MtSrand: the table of seeds is empty");
        twister().seed(key);
    } else {
        twister().seed(quint32(luaL_checknumber(L, 1)));
    }
    return 0;
}
int L_MtRand(lua_State *L) { lua_pushnumber(L, twister().real()); return 1; }

int L_ErrorDesc(lua_State *L)
{
    const int code = int(luaL_checknumber(L, 1));
    for (int i = 0; i < kErrorCount; ++i)
        if (kErrors[i].code == code) { lua_pushstring(L, kErrors[i].description); return 1; }
    pushStr(L, QString::number(code));   // not one of ours: the number as text, as MUSHclient
    return 1;
}

int L_ExportXML(lua_State *L) { pushStr(L, world(L)->exportXml(self(L), int(luaL_checknumber(L, 1)), toStr(L, 2))); return 1; }

// AdjustColour(colour, method): 1 invert, 2 lighter, 3 darker, 4 less colour, 5 more colour (HSL steps as MUSHclient)
int L_AdjustColour(lua_State *L)
{
    const long colour = long(luaL_checknumber(L, 1)) & 0xFFFFFF;
    const QColor c = fromBgr(colour);
    float h, s, l;
    c.getHslF(&h, &s, &l);
    h = qMax(0.0f, h);   // -1 for a grey
    QColor out;
    switch (int(luaL_checknumber(L, 2))) {
    case 1: out = QColor(255 - c.red(), 255 - c.green(), 255 - c.blue()); break;
    case 2: out = QColor::fromHslF(h, s, qMin(1.0f, l + 0.02f)); break;
    case 3: out = QColor::fromHslF(h, s, qMax(0.0f, l - 0.02f)); break;
    case 4: out = QColor::fromHslF(h, qMax(0.0f, s - 0.05f), l); break;
    case 5: out = QColor::fromHslF(h, qMin(1.0f, s + 0.05f), l); break;
    default: lua_pushnumber(L, colour); return 1;
    }
    lua_pushnumber(L, toBgr(out));
    return 1;
}

// ------------------------------------------------------------- info / misc

const char *kVersion = "5.07";

int L_Version(lua_State *L) { lua_pushstring(L, kVersion); return 1; }

int L_GetInfo(lua_State *L)
{
    World *w = world(L);
    const int what = int(luaL_checknumber(L, 1));
    switch (what) {
    case 2: pushStr(L, w->worldName); break;
    case 3: pushStr(L, w->loginName()); break;
    case 36: lua_pushstring(L, "\\\\\\"); break;
    case 50: lua_pushstring(L, ""); break;
    case 51: pushStr(L, w->log ? w->log->fileName() : QString()); break;
    case 53: pushStr(L, w->statusText); break;
    case 56: pushStr(L, QCoreApplication::applicationFilePath()); break;
    case 57: pushStr(L, w->appDir + "worlds/"); break;
    case 58: pushStr(L, w->appDir + "logs/"); break;
    case 82: pushStr(L, w->appDir + "mushclient_prefs.sqlite"); break;
    case 85: pushStr(L, w->stateDir); break;
    case 113: lua_pushboolean(L, true); break;
    case 114: lua_pushboolean(L, w->view && w->view->paused()); break;
    case 120: lua_pushboolean(L, !w->view || w->view->scrollBarVisible()); break;
    case 212: lua_pushnumber(L, w->view ? w->view->outputFontHeight() : 16); break;
    case 214: lua_pushnumber(L, w->view ? w->view->inputFontSize().height() : 16); break;
    case 215: lua_pushnumber(L, w->view ? w->view->inputFontSize().width() : 8); break;
    // as MUSHclient (its buffer holds display rows): the same unit as the scroll position (296);
    // aard_layout's scroll bar and the splitscreen plugin compare the two
    case 224: lua_pushnumber(L, w->view ? double(w->view->outputRowCount()) : double(w->lines.size())); break;
    case 235: lua_pushnumber(L, 1); break;
    case 236: lua_pushnumber(L, w->view ? w->view->commandSelection().first : 0); break;
    case 237: lua_pushnumber(L, w->view ? w->view->commandSelection().second : 0); break;
    case 239: lua_pushnumber(L, 0); break;
    case 263: lua_pushnumber(L, w->outputSize.height()); break;
    case 278: lua_pushnumber(L, w->textRect.outsideColour); break;
    case 279: lua_pushnumber(L, w->textRect.outsideStyle); break;
    case 282: lua_pushnumber(L, w->textRect.borderColour); break;
    case 296: lua_pushnumber(L, w->view ? w->view->scrollPosition() : 0); break;
    case 304: lua_pushnumber(L, double(QDateTime::currentSecsSinceEpoch())); break;
    case 54: pushStr(L, w->worldFile); break;
    case 60: pushStr(L, w->pluginsDir); break;
    case 119: lua_pushboolean(L, true); break;
    case 272: lua_pushnumber(L, w->textRect.left); break;
    case 273: lua_pushnumber(L, w->textRect.top); break;
    case 274: lua_pushnumber(L, w->textRect.right); break;
    case 275: lua_pushnumber(L, w->textRect.bottom); break;
    case 276: lua_pushnumber(L, w->textRect.borderOffset); break;
    case 277: lua_pushnumber(L, w->textRect.borderWidth); break;
    case 280: lua_pushnumber(L, w->outputSize.height()); break;
    case 281: lua_pushnumber(L, w->outputSize.width()); break;
    case 290: lua_pushnumber(L, w->actualTextRect.left()); break;
    case 291: lua_pushnumber(L, w->actualTextRect.top()); break;
    case 292: lua_pushnumber(L, w->actualTextRect.left() + w->actualTextRect.width()); break;
    case 293: lua_pushnumber(L, w->actualTextRect.top() + w->actualTextRect.height()); break;
    case 64: pushStr(L, QDir::currentPath() + "/"); break;
    case 66: case 68: pushStr(L, w->appDir); break;
    case 67: pushStr(L, w->appDir + "worlds/"); break;
    case 72: lua_pushstring(L, kVersion); break;
    case 74: pushStr(L, w->appDir + "sounds/"); break;
    case 106: lua_pushboolean(L, !w->isConnected()); break;
    default:
        static QSet<int> told;
        if (!told.contains(what)) { told.insert(what); w->warn(QString("GetInfo(%1) not implemented yet").arg(what)); }
        lua_pushnil(L);
    }
    return 1;
}

int L_CreateGUID(lua_State *L) { pushStr(L, QUuid::createUuid().toString(QUuid::WithoutBraces).toUpper()); return 1; }
int L_GetUniqueID(lua_State *L) { pushStr(L, QUuid::createUuid().toString(QUuid::Id128).left(24)); return 1; }

int L_ColourNameToRGB(lua_State *L)
{
    const QColor c = parseColour(toStr(L, 1));
    lua_pushnumber(L, c.isValid() ? toBgr(c) : -1);
    return 1;
}

int L_RGBColourToName(lua_State *L)
{
    const long bgr = long(luaL_checknumber(L, 1));
    const QColor c(int(bgr & 0xff), int((bgr >> 8) & 0xff), int((bgr >> 16) & 0xff));
    for (const QString &name : QColor::colorNames())
        if (QColor::fromString(name) == c) { pushStr(L, name); return 1; }
    pushStr(L, c.name());
    return 1;
}

// utils.readdir("dir/*.lua"): table of name -> {size=, directory=}, or nil if nothing there.
int L_utils_readdir(lua_State *L)
{
    QString pattern = toStr(L, 1);
    pattern.replace('\\', '/');
    const QFileInfo fi(pattern);
    QDir dir = fi.dir();
    if (!dir.exists()) { lua_pushnil(L); pushStr(L, "not found"); return 2; }
    const QFileInfoList entries = dir.entryInfoList({fi.fileName()}, QDir::AllEntries | QDir::Hidden | QDir::System);
    if (entries.isEmpty()) { lua_pushnil(L); pushStr(L, "not found"); return 2; }
    lua_newtable(L);
    for (const QFileInfo &e : entries) {
        pushStr(L, e.fileName());
        lua_newtable(L);
        lua_pushnumber(L, double(e.size()));
        lua_setfield(L, -2, "size");
        lua_pushboolean(L, e.isDir());
        lua_setfield(L, -2, "directory");
        lua_settable(L, -3);
    }
    return 1;
}

int L_utils_utf8convert(lua_State *L) { lua_pushvalue(L, 1); return 1; }   // text is UTF-8 already

// utils.split(s, sep, count): MUSHclient's l_split (single-character separator).
int L_utils_split(lua_State *L)
{
    const char *s = luaL_checkstring(L, 1);
    const char *sep = luaL_checkstring(L, 2);
    const int count = int(luaL_optnumber(L, 3, 0));
    if (std::strlen(sep) != 1) luaL_error(L, "Separator must be a single character");
    if (count < 0) luaL_error(L, "Count must be positive or zero");
    lua_newtable(L);
    int i = 1;
    const char *e;
    while ((e = std::strchr(s, *sep)) != nullptr && (count == 0 || i <= count)) {
        lua_pushlstring(L, s, e - s);
        lua_rawseti(L, -2, i++);
        s = e + 1;
    }
    lua_pushstring(L, s);
    lua_rawseti(L, -2, i);
    return 1;
}

const luaL_Reg kWorldLib[] = {
    {"Note", L_Note}, {"Tell", L_Tell}, {"ColourNote", L_ColourNote}, {"ColourTell", L_ColourTell},
    {"Send", L_Send}, {"SendNoEcho", L_SendNoEcho}, {"SendPkt", L_SendPkt}, {"Execute", L_Execute},
    {"Simulate", L_Simulate}, {"IsConnected", L_IsConnected}, {"Connect", L_Connect}, {"Disconnect", L_Disconnect},
    {"GetVariable", L_GetVariable}, {"SetVariable", L_SetVariable}, {"DeleteVariable", L_DeleteVariable},
    {"GetVariableList", L_GetVariableList}, {"GetPluginVariable", L_GetPluginVariable}, {"SaveState", L_SaveState},
    {"GetPluginID", L_GetPluginID}, {"GetPluginName", L_GetPluginName}, {"GetPluginInfo", L_GetPluginInfo},
    {"GetPluginList", L_GetPluginList}, {"IsPluginInstalled", L_IsPluginInstalled}, {"EnablePlugin", L_EnablePlugin},
    {"PluginSupports", L_PluginSupports}, {"BroadcastPlugin", L_BroadcastPlugin}, {"CallPlugin", L_CallPlugin},
    {"Hyperlink", L_Hyperlink},
    {"AddTrigger", L_AddTrigger}, {"AddTriggerEx", L_AddTriggerEx}, {"AddAlias", L_AddAlias},
    {"EnableTrigger", L_EnableTrigger}, {"EnableAlias", L_EnableAlias},
    {"DeleteTrigger", L_DeleteTrigger}, {"DeleteAlias", L_DeleteAlias},
    {"IsTrigger", L_IsTrigger}, {"IsAlias", L_IsAlias},
    {"EnableTriggerGroup", L_EnableTriggerGroup}, {"EnableAliasGroup", L_EnableAliasGroup},
    {"EnableTimerGroup", L_EnableTimerGroup}, {"EnableGroup", L_EnableGroup},
    {"DeleteTriggerGroup", L_DeleteTriggerGroup}, {"DeleteAliasGroup", L_DeleteAliasGroup},
    {"DeleteTimerGroup", L_DeleteTimerGroup}, {"DeleteGroup", L_DeleteGroup},
    {"DeleteTemporaryTriggers", L_DeleteTemporaryTriggers}, {"DeleteTemporaryAliases", L_DeleteTemporaryAliases},
    {"DeleteTemporaryTimers", L_DeleteTemporaryTimers}, {"StopEvaluatingTriggers", L_StopEvaluatingTriggers},
    {"GetTriggerList", L_GetTriggerList}, {"GetAliasList", L_GetAliasList}, {"GetTimerList", L_GetTimerList},
    {"GetTriggerOption", L_GetTriggerOption}, {"SetTriggerOption", L_SetTriggerOption},
    {"GetAliasOption", L_GetAliasOption}, {"SetAliasOption", L_SetAliasOption},
    {"GetTriggerInfo", L_GetTriggerInfo}, {"GetPluginTriggerInfo", L_GetPluginTriggerInfo},
    {"AddTimer", L_AddTimer}, {"DoAfter", L_DoAfter}, {"DoAfterNote", L_DoAfterNote},
    {"DoAfterSpecial", L_DoAfterSpecial}, {"DoAfterSpeedWalk", L_DoAfterSpeedWalk},
    {"EnableTimer", L_EnableTimer}, {"DeleteTimer", L_DeleteTimer}, {"IsTimer", L_IsTimer},
    {"ResetTimer", L_ResetTimer}, {"ResetTimers", L_ResetTimers}, {"GetTimerInfo", L_GetTimerInfo},
    {"GetTimerOption", L_GetTimerOption}, {"SetTimerOption", L_SetTimerOption},
    {"GetTrace", L_GetTrace}, {"SetTrace", L_SetTrace}, {"TraceOut", L_TraceOut},
    {"Version", L_Version}, {"GetInfo", L_GetInfo}, {"CreateGUID", L_CreateGUID}, {"GetUniqueID", L_GetUniqueID},
    {"ColourNameToRGB", L_ColourNameToRGB}, {"RGBColourToName", L_RGBColourToName},
    {"GetPluginVariableList", L_GetPluginVariableList}, {"GetPluginTriggerOption", L_GetPluginTriggerOption},
    {"GetPluginAliasOption", L_GetPluginAliasOption}, {"GetPluginTimerOption", L_GetPluginTimerOption},
    {"GetPluginTimerInfo", L_GetPluginTimerInfo},
    {"GetTrigger", L_GetTrigger}, {"GetAlias", L_GetAlias}, {"GetTimer", L_GetTimer},
    {"GetTriggerWildcard", L_GetTriggerWildcard}, {"GetAliasWildcard", L_GetAliasWildcard},
    {"SendImmediate", L_SendImmediate}, {"SendPush", L_SendPush}, {"SendSpecial", L_SendSpecial},
    {"Queue", L_Queue}, {"DiscardQueue", L_DiscardQueue}, {"GetQueue", L_GetQueue},
    {"GetSpeedWalkDelay", L_GetSpeedWalkDelay}, {"SetSpeedWalkDelay", L_SetSpeedWalkDelay},
    {"GetRecentLines", L_GetRecentLines}, {"DeleteLines", L_DeleteLines}, {"DeleteOutput", L_DeleteOutput},
    {"NoteHr", L_NoteHr}, {"GetNoteStyle", L_GetNoteStyle},
    {"GetNoteColour", L_GetNoteColour}, {"SetNoteColour", L_SetNoteColour},
    {"GetNoteColourBack", L_GetNoteColourBack}, {"SetNoteColourBack", L_SetNoteColourBack},
    {"SetNormalColour", L_SetNormalColour}, {"SetBoldColour", L_SetBoldColour},
    {"SetCustomColourText", L_SetCustomColourText}, {"SetCustomColourBackground", L_SetCustomColourBackground},
    {"GetLogInput", L_GetLogInput}, {"SetLogInput", L_SetLogInput}, {"GetLogNotes", L_GetLogNotes},
    {"SetLogNotes", L_SetLogNotes}, {"GetLogOutput", L_GetLogOutput}, {"SetLogOutput", L_SetLogOutput},
    {"GetMapping", L_GetMapping}, {"SetMapping", L_SetMapping},
    {"GetRemoveMapReverses", L_GetRemoveMapReverses}, {"SetRemoveMapReverses", L_SetRemoveMapReverses},
    {"StripANSI", L_StripANSI}, {"Hash", L_Hash}, {"MtSrand", L_MtSrand}, {"MtRand", L_MtRand},
    {"ErrorDesc", L_ErrorDesc}, {"ExportXML", L_ExportXML}, {"AdjustColour", L_AdjustColour},
    {nullptr, nullptr}};

const luaL_Reg kUtilsLib[] = {
    {"readdir", L_utils_readdir}, {"utf8convert", L_utils_utf8convert}, {"split", L_utils_split},
    {nullptr, nullptr}};

struct Flag { const char *name; int value; };
const Flag kTriggerFlags[] = {{"Enabled", 1}, {"OmitFromLog", 2}, {"OmitFromOutput", 4}, {"KeepEvaluating", 8},
    {"IgnoreCase", 16}, {"RegularExpression", 32}, {"ExpandVariables", 512}, {"Replace", 1024},
    {"LowercaseWildcard", 2048}, {"Temporary", 16384}, {"OneShot", 32768}, {nullptr, 0}};
const Flag kAliasFlags[] = {{"Enabled", 1}, {"KeepEvaluating", 8}, {"IgnoreAliasCase", 32}, {"OmitFromLogFile", 64},
    {"RegularExpression", 128}, {"ExpandVariables", 512}, {"Replace", 1024}, {"AliasSpeedWalk", 2048},
    {"AliasQueue", 4096}, {"AliasMenu", 8192}, {"Temporary", 16384}, {"OneShot", 32768}, {nullptr, 0}};
const Flag kTimerFlags[] = {{"Enabled", 1}, {"AtTime", 2}, {"OneShot", 4}, {"TimerSpeedWalk", 8}, {"TimerNote", 16},
    {"ActiveWhenClosed", 32}, {"Replace", 1024}, {"Temporary", 16384}, {nullptr, 0}};
const Flag kMiniwin[] = {
#include "miniwin_flags.inc"
    {nullptr, 0}};
const Flag kSendTo[] = {{"world", 0}, {"command", 1}, {"output", 2}, {"status", 3}, {"notepad", 4},
    {"notepadappend", 5}, {"logfile", 6}, {"notepadreplace", 7}, {"commandqueue", 8}, {"variable", 9},
    {"execute", 10}, {"speedwalk", 11}, {"script", 12}, {"immediate", 13}, {"scriptafteromit", 14}, {nullptr, 0}};

void setFlagsTable(lua_State *L, const char *name, const Flag *flags)
{
    lua_newtable(L);
    for (const Flag *f = flags; f->name; ++f) {
        lua_pushnumber(L, f->value);
        lua_setfield(L, -2, f->name);
    }
    lua_setglobal(L, name);
}

} // namespace

void LuaApi::install(lua_State *L, Plugin *p)
{
    setSelf(L, p);

    // world library, and _G falls back to it so "Note 'hi'" works like "world.Note 'hi'"
    lua_pushvalue(L, LUA_GLOBALSINDEX);
    lua_newtable(L);
    luaL_register(L, "world", kWorldLib);
    lua_setfield(L, -2, "__index");
    lua_setmetatable(L, -2);
    lua_pop(L, 1);

    lua_pushcfunction(L, L_print);
    lua_setglobal(L, "print");
    luaL_register(L, "utils", kUtilsLib);
    lua_pop(L, 1);
    installWindows(L);
    installRex(L);
    installView(L);
    installAsync(L);
    installData(L);

    // error_code.eOK = 0 ...; error_desc[0] = "No error" ...
    lua_newtable(L);
    lua_newtable(L);
    for (int i = 0; i < kErrorCount; ++i) {
        const ErrorInfo &e = kErrors[i];
        lua_pushnumber(L, e.code);
        lua_setfield(L, -3, e.name);
        lua_pushstring(L, e.description);
        lua_rawseti(L, -2, e.code);
    }
    lua_setglobal(L, "error_desc");
    lua_setglobal(L, "error_code");
    setFlagsTable(L, "trigger_flag", kTriggerFlags);
    setFlagsTable(L, "alias_flag", kAliasFlags);
    setFlagsTable(L, "timer_flag", kTimerFlags);
    setFlagsTable(L, "sendto", kSendTo);
    setFlagsTable(L, "miniwin", kMiniwin);

    // custom_colour.Custom1 = 0 ... (NoChange = -1, CustomOther = 16)
    lua_newtable(L);
    lua_pushnumber(L, -1); lua_setfield(L, -2, "NoChange");
    for (int i = 1; i <= 16; ++i) { lua_pushnumber(L, i - 1); lua_setfield(L, -2, QString("Custom%1").arg(i).toUtf8().constData()); }
    lua_pushnumber(L, 16); lua_setfield(L, -2, "CustomOther");
    lua_setglobal(L, "custom_colour");
    // colour_names.red = BGR ...; extended_colours[0..255] = the xterm palette (same as ANSI's)
    lua_newtable(L);
    for (const QString &name : QColor::colorNames()) {
        lua_pushnumber(L, toBgr(QColor::fromString(name)));
        lua_setfield(L, -2, name.toUtf8().constData());
    }
    lua_setglobal(L, "colour_names");
    lua_newtable(L);
    for (int i = 0; i < 256; ++i) { lua_pushnumber(L, toBgr(AnsiParser::paletteColour(i))); lua_rawseti(L, -2, i); }
    lua_setglobal(L, "extended_colours");

    // os.clock as on Windows (MSVC clock()): wall seconds since the client started. macOS clock()
    // is CPU time, so Aardwolf_Clock's hands (and S&D/PlanesWalker timings) crawled
    lua_getglobal(L, "os");
    lua_pushcfunction(L, [](lua_State *L) -> int {
        static QElapsedTimer started = [] { QElapsedTimer t; t.start(); return t; }();
        lua_pushnumber(L, started.nsecsElapsed() / 1e9);
        return 1;
    });
    lua_setfield(L, -2, "clock");
    lua_settop(L, 0);

    // MUSHclient's bit library goes over LuaJIT's (adds test, clear, mod, ...), as there
    luaopen_bits(L);
    lua_settop(L, 0);

    // sqlite3 is a global table, as in MUSHclient
    luaopen_lsqlite3(L);
    lua_settop(L, 0);

    // lpeg is built in (as in MUSHclient); package.path finds the client's lua/ folder
    lua_getglobal(L, "package");
    lua_getfield(L, -1, "preload");
    lua_pushcfunction(L, luaopen_lpeg);
    lua_setfield(L, -2, "lpeg");
    lua_pushcfunction(L, luaopen_socket_core);   // the package's socket.lua / mime.lua load these
    lua_setfield(L, -2, "socket.core");
    lua_pushcfunction(L, luaopen_mime_core);
    lua_setfield(L, -2, "mime.core");
    lua_pop(L, 1);
    lua_getfield(L, -1, "path");
    lua_pushfstring(L, "./lua/?.lua;./lua/?/init.lua;%s", lua_tostring(L, -1));
    lua_setfield(L, -3, "path");
    lua_pop(L, 2);

    // Plugins written on Windows build paths with backslashes and ignore the case of file
    // names; Wine accepted both, macOS only the case, Linux neither. The file functions take
    // either (onDisk, WinCompat.h), and require falls back to a case-blind search.
    lua_pushcfunction(L, [](lua_State *L) -> int { pushStr(L, onDisk(toStr(L, 1))); return 1; });
    lua_setglobal(L, "murmur_ondisk");
    luaL_dostring(L, R"lua(
        local ondisk = murmur_ondisk
        murmur_ondisk = nil
        local function fix(p)   -- also Wine's Z: drive, which is the Mac's /
            if type(p) ~= "string" then return p end
            return ondisk((p:gsub("\\", "/"):gsub("^[Zz]:/", "/")))
        end
        local open, lines, remove, rename, dofile0, loadfile0 = io.open, io.lines, os.remove, os.rename, dofile, loadfile
        io.open = function(p, ...) return open(fix(p), ...) end
        io.lines = function(p, ...) if p == nil then return lines() end return lines(fix(p), ...) end
        os.remove = function(p) return remove(fix(p)) end
        os.rename = function(a, b) return rename(fix(a), fix(b)) end
        dofile = function(p) return dofile0(fix(p)) end
        loadfile = function(p) return loadfile0(fix(p)) end
        -- last in line: the usual searchers found nothing with the exact case
        table.insert(package.loaders, function(mod)
            local name = mod:gsub("%.", "/")
            for template in package.path:gmatch("[^;]+") do
                local p = fix((template:gsub("%?", name)))
                local f = open(p)
                if f then f:close() return assert(loadfile0(p)) end
            end
            return "\n\tno file matching '" .. mod .. "' in any case"
        end)
        -- Windows 'mkdir "a\b\"' makes the whole path: the same here
        local execute = os.execute
        os.execute = function(cmd)
            local dir = type(cmd) == "string" and cmd:match('^%s*mkdir%s+"(.-)"%s*$')
            if dir then return execute('mkdir -p "' .. fix(dir):gsub("/+$", "") .. '"') end
            return execute(cmd)
        end
    )lua");

    // MUSHclient's built-in check() helper
    luaL_dostring(L, "function check(result) if result ~= error_code.eOK then "
                     "error(error_desc[result] or string.format('Unknown error code: %i', result), 2) end end");
}
