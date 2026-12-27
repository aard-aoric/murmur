// The MUSHclient script API ("world" library) for one Lua state.
#pragma once

#include <QString>
#include <QStringList>

struct lua_State;
class Plugin;

namespace LuaApi {
void install(lua_State *L, Plugin *self);
void installWindows(lua_State *L);   // LuaWindows.cpp: Window*, GetOption, TextRectangle, ...
void installRex(lua_State *L);       // LuaRex.cpp: the rex (PCRE) library
void installView(lua_State *L);      // LuaView.cpp: command line, output view, keys, prefs, ...
void installAsync(lua_State *L);
void installData(lua_State *L);      // LuaData.cpp: Array* and Database*     // LuaAsync.cpp: llthreads2 for the package's async.lua (HTTP)
QStringList fakedFunctions();         // LuaView.cpp: accepted (eOK) but doing nothing in Murmur
QString uniqueName(const char *kind);   // "*trigger0000000001": the name of an unlabelled item
}
