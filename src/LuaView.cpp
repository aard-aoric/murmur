// World functions the Aardwolf package's own plugins need: the command line, output selection
// and styles, scrolling, key shortcuts (Accelerator), status bar, fonts, colours, global
// preferences, plugin unloading, ImportXML. The window side is the View interface (MainWindow).
#include "LuaApi.h"
#include "WinCompat.h"
#include "LuaUtil.h"
#include "Plugin.h"
#include "World.h"

#include <QFileInfo>
#include <QFontDatabase>
#include <sqlite3.h>

using namespace LuaUtil;

namespace {

View *view(lua_State *L) { return world(L)->view; }

// ------------------------------------------------------------- command line

int L_GetCommand(lua_State *L) { pushStr(L, view(L) ? view(L)->commandText() : QString()); return 1; }
int L_SetCommandSelection(lua_State *L)
{
    if (view(L)) view(L)->selectCommand(int(optLong(L, 1, 1)), int(optLong(L, 2, -1)));
    return pushCode(L, ec("eOK"));
}
int L_GetCommandCursorPosition(lua_State *L) { lua_pushnumber(L, view(L) ? view(L)->commandCursor() : 1); return 1; }
int L_SetCommandWindowHeight(lua_State *L)
{
    if (view(L)) view(L)->setCommandHeight(int(optLong(L, 1)));
    return pushCode(L, ec("eOK"));
}
// Fiendish's fork: the height the command window wants (no auto-resize here: the native one)
int L_GetCommandWindowDesiredHeight(lua_State *L) { lua_pushnumber(L, optLong(L, 1)); return 1; }
int L_okOnly(lua_State *L) { return pushCode(L, ec("eOK")); }   // accepted, nothing to do here

int L_DoCommand(lua_State *L)
{
    return pushCode(L, ec(view(L) && view(L)->doCommand(toStr(L, 1)) ? "eOK" : "eNoSuchCommand"));
}

// Accelerator(key, send): send is run as a command; AcceleratorTo(key, send, send_to)
int accelerator(lua_State *L, int sendTo)
{
    if (!view(L)) return pushCode(L, ec("eOK"));
    Plugin *p = self(L);
    view(L)->setAccelerator(toStr(L, 1), optStr(L, 2), sendTo, p->isWorldScript ? QString() : p->id);
    return pushCode(L, ec("eOK"));
}
int L_Accelerator(lua_State *L) { return accelerator(L, 10); }
int L_AcceleratorTo(lua_State *L) { return accelerator(L, int(optLong(L, 3, 10))); }
// RestoreAccelerator(key): gives a key back to the client (MUSHclient: its built-in binding). Murmur's built-in keys
// are handled by its widgets, so this drops the plugins' accelerator (r2382's splitscreen, PageUp / PageDown);
// a key the world file's keypad sets gets its keypad command back.
int L_RestoreAccelerator(lua_State *L)
{
    if (view(L)) view(L)->setAccelerator(toStr(L, 1), QString(), 10, QString());
    return pushCode(L, ec("eOK"));
}
int L_AcceleratorList(lua_State *L)
{
    const QStringList list = view(L) ? view(L)->accelerators() : QStringList();
    if (list.isEmpty()) { lua_pushnil(L); return 1; }
    lua_newtable(L);
    for (int i = 0; i < list.size(); ++i) { pushStr(L, list[i]); lua_rawseti(L, -2, i + 1); }
    return 1;
}

int L_SetStatus(lua_State *L) { if (view(L)) view(L)->setStatus(concatArgs(L)); return 0; }

// ------------------------------------------------------------- output view

View::Selection selection(lua_State *L) { return view(L) ? view(L)->outputSelection() : View::Selection(); }
int L_GetSelectionStartLine(lua_State *L) { lua_pushnumber(L, selection(L).startLine); return 1; }
int L_GetSelectionEndLine(lua_State *L) { lua_pushnumber(L, selection(L).endLine); return 1; }
int L_GetSelectionStartColumn(lua_State *L) { lua_pushnumber(L, selection(L).startColumn); return 1; }
int L_GetSelectionEndColumn(lua_State *L) { lua_pushnumber(L, selection(L).endColumn); return 1; }
int L_SetSelection(lua_State *L)   // SetSelection(StartLine, EndLine, StartColumn, EndColumn)
{
    if (view(L)) view(L)->setOutputSelection({int(optLong(L, 1)), int(optLong(L, 3)), int(optLong(L, 2)), int(optLong(L, 4))});
    return 0;
}
int L_SetScroll(lua_State *L)
{
    if (view(L)) view(L)->setScroll(int(optLong(L, 1, -2)), optBool(L, 2, true));
    return pushCode(L, ec("eOK"));
}
int L_Pause(lua_State *L) { if (view(L)) view(L)->setPaused(optBool(L, 1, true)); return 0; }
int L_SetBackgroundImage(lua_State *L)
{
    if (!view(L)) return pushCode(L, ec("eOK"));
    return pushCode(L, ec(view(L)->setBackgroundImage(optStr(L, 1), int(optLong(L, 2)))));
}

// One style run as MUSHclient's fork gives it (GetStyleInfo(line) / (line, n)).
void pushStyleTable(lua_State *L, const World::StyleRun &s, int column)
{
    lua_newtable(L);
    pushStr(L, s.text); lua_setfield(L, -2, "text");
    lua_pushnumber(L, s.text.toUtf8().size()); lua_setfield(L, -2, "length");
    lua_pushnumber(L, column); lua_setfield(L, -2, "column");
    lua_pushnumber(L, s.action.isEmpty() ? 0 : 2); lua_setfield(L, -2, "actiontype");
    pushStr(L, s.action); lua_setfield(L, -2, "action");
    pushStr(L, s.hint); lua_setfield(L, -2, "hint");
    lua_pushstring(L, ""); lua_setfield(L, -2, "variable");
    lua_pushboolean(L, false); lua_setfield(L, -2, "bold");
    lua_pushboolean(L, s.underline); lua_setfield(L, -2, "ul");
    lua_pushboolean(L, false); lua_setfield(L, -2, "blink");
    lua_pushboolean(L, false); lua_setfield(L, -2, "inverse");
    lua_pushboolean(L, false); lua_setfield(L, -2, "changed");
    lua_pushboolean(L, false); lua_setfield(L, -2, "starttag");
    lua_pushnumber(L, toBgr(s.fg)); lua_setfield(L, -2, "textcolour");
    lua_pushnumber(L, s.bg.isValid() ? toBgr(s.bg) : 0); lua_setfield(L, -2, "backcolour");
}

// GetStyleInfo(line, style, type): one value; (line) all styles; (line, style) one style table
int L_GetStyleInfo(lua_State *L)
{
    World *w = world(L);
    World::Line line;
    if (!w->lineAt(optLong(L, 1), &line)) return 0;
    const int which = int(optLong(L, 2)), type = int(optLong(L, 3));
    if (which < 0 || which > line.styles.size()) return 0;
    int column = 1;
    if (which == 0) {
        lua_newtable(L);
        for (int i = 0; i < line.styles.size(); ++i) {
            pushStyleTable(L, line.styles[i], column);
            lua_rawseti(L, -2, i + 1);
            column += int(line.styles[i].text.size());
        }
        return 1;
    }
    for (int i = 0; i < which - 1; ++i) column += int(line.styles[i].text.size());
    const World::StyleRun &s = line.styles[which - 1];
    switch (type) {
    case 0: pushStyleTable(L, s, column); break;
    case 1: pushStr(L, s.text); break;
    case 2: lua_pushnumber(L, s.text.toUtf8().size()); break;
    case 3: lua_pushnumber(L, column); break;
    case 4: lua_pushnumber(L, s.action.isEmpty() ? 0 : 2); break;
    case 5: pushStr(L, s.action); break;
    case 6: pushStr(L, s.hint); break;
    case 7: lua_pushstring(L, ""); break;
    case 8: case 10: case 11: case 12: case 13: lua_pushboolean(L, false); break;
    case 9: lua_pushboolean(L, s.underline); break;
    case 14: lua_pushnumber(L, toBgr(s.fg)); break;
    case 15: lua_pushnumber(L, s.bg.isValid() ? toBgr(s.bg) : 0); break;
    default: lua_pushnil(L);
    }
    return 1;
}

int L_GetEchoInput(lua_State *L) { lua_pushboolean(L, world(L)->echoInput); return 1; }
int L_SetEchoInput(lua_State *L) { world(L)->echoInput = optBool(L, 1); return 0; }

// ------------------------------------------------------------- fonts and colours

int L_AddFont(lua_State *L)
{
    const QString file = onDisk(toStr(L, 1).replace('\\', '/'));
    if (!QFileInfo::exists(file)) return pushCode(L, ec("eFileNotFound"));
    return pushCode(L, ec(QFontDatabase::addApplicationFont(file) >= 0 ? "eOK" : "eCouldNotOpenFile"));
}

int L_GetCustomColourText(lua_State *L)
{
    const int n = int(optLong(L, 1));
    lua_pushnumber(L, n >= 1 && n <= 16 ? toBgr(world(L)->customText[n - 1]) : -1);
    return 1;
}
int L_GetCustomColourBackground(lua_State *L)
{
    const int n = int(optLong(L, 1));
    lua_pushnumber(L, n >= 1 && n <= 16 ? toBgr(world(L)->customBack[n - 1]) : -1);
    return 1;
}
int L_GetNoteColourFore(lua_State *L) { lua_pushnumber(L, toBgr(world(L)->noteColour())); return 1; }
int L_SetNoteColourFore(lua_State *L) { world(L)->setNoteColour(fromBgr(optLong(L, 1))); return 0; }

int L_Debug(lua_State *L) { lua_pushstring(L, ""); return 1; }   // MUSHclient's debug dumps: nothing here

// ------------------------------------------------------------- global preferences (GetInfo 82)

// Murmur's copy of MUSHclient's preferences database: prefs(name, value)
QString prefsPath(lua_State *L) { return world(L)->appDir + "mushclient_prefs.sqlite"; }

int L_GetGlobalOption(lua_State *L)
{
    sqlite3 *db = nullptr;
    if (sqlite3_open_v2(prefsPath(L).toUtf8().constData(), &db, SQLITE_OPEN_READONLY, nullptr) != SQLITE_OK) {
        sqlite3_close(db);
        lua_pushnil(L);
        return 1;
    }
    sqlite3_stmt *st = nullptr;
    lua_pushnil(L);
    if (sqlite3_prepare_v2(db, "SELECT value FROM prefs WHERE name = ?", -1, &st, nullptr) == SQLITE_OK) {
        const QByteArray name = toBytes(L, 1);
        sqlite3_bind_text(st, 1, name.constData(), int(name.size()), SQLITE_TRANSIENT);
        if (sqlite3_step(st) == SQLITE_ROW) {
            lua_pop(L, 1);
            const QByteArray v(reinterpret_cast<const char *>(sqlite3_column_text(st, 0)));
            bool numeric = false;
            const double d = v.toDouble(&numeric);
            if (numeric) lua_pushnumber(L, d); else pushBytes(L, v);
        }
    }
    sqlite3_finalize(st);
    sqlite3_close(db);
    return 1;
}

int L_GetGlobalOptionList(lua_State *L)
{
    lua_newtable(L);
    sqlite3 *db = nullptr;
    if (sqlite3_open_v2(prefsPath(L).toUtf8().constData(), &db, SQLITE_OPEN_READONLY, nullptr) == SQLITE_OK) {
        sqlite3_stmt *st = nullptr;
        int i = 0;
        if (sqlite3_prepare_v2(db, "SELECT name FROM prefs ORDER BY name", -1, &st, nullptr) == SQLITE_OK)
            while (sqlite3_step(st) == SQLITE_ROW) {
                lua_pushstring(L, reinterpret_cast<const char *>(sqlite3_column_text(st, 0)));
                lua_rawseti(L, -2, ++i);
            }
        sqlite3_finalize(st);
    }
    sqlite3_close(db);
    return 1;
}

// World options from the world file: numbers / y-n are "options", the rest "alpha options".
int optionList(lua_State *L, bool alpha)
{
    lua_newtable(L);
    int i = 0;
    const QMap<QString, QString> &o = world(L)->options;
    for (auto it = o.cbegin(); it != o.cend(); ++it) {
        bool numeric = false;
        it.value().toDouble(&numeric);
        const bool isOption = numeric || it.value() == "y" || it.value() == "n";
        if (isOption == alpha) continue;
        pushStr(L, it.key());
        lua_rawseti(L, -2, ++i);
    }
    return 1;
}
int L_GetAlphaOptionList(lua_State *L) { return optionList(L, true); }
int L_GetOptionList(lua_State *L) { return optionList(L, false); }

// ------------------------------------------------------------- plugins

int L_UnloadPlugin(lua_State *L)
{
    Plugin *p = world(L)->plugin(toStr(L, 1));
    if (!p || p->isWorldScript) return pushCode(L, ec("eNoSuchPlugin"));
    world(L)->unloadPlugin(p->id);
    return pushCode(L, ec("eOK"));
}

// ImportXML(xml): triggers/aliases/timers/variables into this plugin; returns how many
int L_ImportXML(lua_State *L)
{
    lua_pushnumber(L, self(L)->importXml(toBytes(L, 1)));
    return 1;
}

const luaL_Reg kViewLib[] = {
    {"GetCommand", L_GetCommand}, {"SetCommandSelection", L_SetCommandSelection},
    {"GetCommandCursorPosition", L_GetCommandCursorPosition}, {"SetCommandWindowHeight", L_SetCommandWindowHeight},
    {"GetCommandWindowDesiredHeight", L_GetCommandWindowDesiredHeight},
    {"SetCommandWindowAutoResizeSuppressed", L_okOnly}, {"SetCommandWindowWidth", L_okOnly},
    {"DoCommand", L_DoCommand}, {"Accelerator", L_Accelerator}, {"AcceleratorTo", L_AcceleratorTo}, {"RestoreAccelerator", L_RestoreAccelerator},
    {"AcceleratorList", L_AcceleratorList}, {"SetStatus", L_SetStatus},
    {"GetSelectionStartLine", L_GetSelectionStartLine}, {"GetSelectionEndLine", L_GetSelectionEndLine},
    {"GetSelectionStartColumn", L_GetSelectionStartColumn}, {"GetSelectionEndColumn", L_GetSelectionEndColumn},
    {"SetSelection", L_SetSelection}, {"SetScroll", L_SetScroll}, {"Pause", L_Pause},
    {"SetBackgroundImage", L_SetBackgroundImage}, {"GetStyleInfo", L_GetStyleInfo},
    {"GetEchoInput", L_GetEchoInput}, {"SetEchoInput", L_SetEchoInput},
    {"AddFont", L_AddFont}, {"GetCustomColourText", L_GetCustomColourText},
    {"GetCustomColourBackground", L_GetCustomColourBackground},
    {"GetNoteColourFore", L_GetNoteColourFore}, {"SetNoteColourFore", L_SetNoteColourFore},
    {"Debug", L_Debug}, {"GetGlobalOption", L_GetGlobalOption}, {"GetGlobalOptionList", L_GetGlobalOptionList},
    {"GetAlphaOptionList", L_GetAlphaOptionList}, {"GetOptionList", L_GetOptionList},
    {"UnloadPlugin", L_UnloadPlugin}, {"ImportXML", L_ImportXML},
    {nullptr, nullptr}};

const luaL_Reg kViewUtils[] = {{"reload_global_prefs", L_okOnly}, {nullptr, nullptr}};

} // namespace

QStringList LuaApi::fakedFunctions()
{
    QStringList names;
    for (const luaL_Reg *r = kViewLib; r->name; ++r)
        if (r->func == L_okOnly) names << r->name;
    return names;
}

void LuaApi::installView(lua_State *L)
{
    luaL_register(L, "world", kViewLib);
    luaL_register(L, "utils", kViewUtils);
    lua_pop(L, 2);
}
