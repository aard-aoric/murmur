#include "LuaUtil.h"
#include "Plugin.h"

#include <cstring>

namespace LuaUtil {

const ErrorInfo kErrors[] = {
#include "error_codes.inc"
};
const int kErrorCount = int(sizeof kErrors / sizeof kErrors[0]);

int ec(const char *name)
{
    for (const ErrorInfo &e : kErrors)
        if (std::strcmp(e.name, name) == 0) return e.code;
    Q_ASSERT_X(false, "ec", name);
    return -1;
}

static const char *kSelfKey = "murmur.plugin";

void setSelf(lua_State *L, Plugin *p)
{
    lua_pushlightuserdata(L, p);
    lua_setfield(L, LUA_REGISTRYINDEX, kSelfKey);
}

Plugin *self(lua_State *L)
{
    lua_getfield(L, LUA_REGISTRYINDEX, kSelfKey);
    auto *p = static_cast<Plugin *>(lua_touserdata(L, -1));
    lua_pop(L, 1);
    return p;
}

World *world(lua_State *L) { return self(L)->world; }

QByteArray toBytes(lua_State *L, int index)
{
    size_t len = 0;
    const char *s = luaL_checklstring(L, index, &len);
    return QByteArray(s, int(len));
}

QString toStr(lua_State *L, int index) { return QString::fromUtf8(toBytes(L, index)); }
QString optStr(lua_State *L, int index) { return lua_isnoneornil(L, index) ? QString() : toStr(L, index); }

QString concatArgs(lua_State *L, const char *separator, int first)
{
    QString out;
    const int n = lua_gettop(L);
    for (int i = first; i <= n; ++i) {
        lua_getglobal(L, "tostring");
        lua_pushvalue(L, i);
        lua_call(L, 1, 1);
        if (i > first) out += separator;
        out += QString::fromUtf8(lua_tostring(L, -1));
        lua_pop(L, 1);
    }
    return out;
}

void pushBytes(lua_State *L, const QByteArray &b) { lua_pushlstring(L, b.constData(), b.size()); }
void pushStr(lua_State *L, const QString &s) { pushBytes(L, s.toUtf8()); }
int pushCode(lua_State *L, int code) { lua_pushnumber(L, code); return 1; }
long optLong(lua_State *L, int index, long dflt) { return long(luaL_optnumber(L, index, double(dflt))); }

bool optBool(lua_State *L, int index, bool dflt)
{
    if (lua_isnoneornil(L, index)) return dflt;
    if (lua_isboolean(L, index)) return lua_toboolean(L, index);
    return luaL_checknumber(L, index) != 0;
}

QColor parseColour(const QString &name)
{
    if (name.trimmed().isEmpty()) return {};
    return QColor::fromString(name.trimmed());
}

QString colourName(const QColor &c)
{
    for (const QString &name : QColor::colorNames())
        if (QColor::fromString(name) == c) return name;
    return c.name();
}

long toBgr(const QColor &c) { return long(c.red()) | (long(c.green()) << 8) | (long(c.blue()) << 16); }
QColor fromBgr(long bgr) { return QColor(int(bgr & 0xff), int((bgr >> 8) & 0xff), int((bgr >> 16) & 0xff)); }

} // namespace LuaUtil
