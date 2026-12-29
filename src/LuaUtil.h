// Helpers shared by the Lua API files (LuaApi.cpp, LuaWindows.cpp).
#pragma once
#include <QByteArray>
#include <QColor>
#include <QString>

extern "C" {
#include <lauxlib.h>
#include <lua.h>
}

class Plugin;
class World;

namespace LuaUtil {

struct ErrorInfo { const char *name; int code; const char *description; };
extern const ErrorInfo kErrors[];
extern const int kErrorCount;
int ec(const char *name);                 // MUSHclient error code by name, ec("eOK") == 0

Plugin *self(lua_State *L);                // the plugin this Lua state belongs to
World *world(lua_State *L);
void setSelf(lua_State *L, Plugin *p);

QByteArray toBytes(lua_State *L, int index);
QString toStr(lua_State *L, int index);
QString optStr(lua_State *L, int index);  // nil/none -> empty
QString concatArgs(lua_State *L, const char *separator = "", int first = 1);   // tostring each
void pushBytes(lua_State *L, const QByteArray &b);
void pushStr(lua_State *L, const QString &s);
int pushCode(lua_State *L, int code);     // pushes an error code, returns 1
long optLong(lua_State *L, int index, long dflt = 0);
// MUSHclient's optboolean: nil -> dflt, a boolean as it is, a number is true when not 0
// (Hyperlink(..., 0) means false, not Lua's "0 is true")
bool optBool(lua_State *L, int index, bool dflt = false);

// MUSHclient colours: names (CSS/SVG or #RRGGBB) in Note functions, BGR integers elsewhere.
QColor parseColour(const QString &name);
QString colourName(const QColor &c);   // "maroon", else "#rrggbb" (RGBColourToName)
long toBgr(const QColor &c);
QColor fromBgr(long bgr);

} // namespace LuaUtil
