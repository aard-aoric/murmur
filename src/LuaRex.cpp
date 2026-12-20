// The "rex" library: MUSHclient's lrexlib (PCRE) on Qt's PCRE2. Same calls and results:
//   re = rex.new(pattern, flags)        flags from rex.flags(): CASELESS, MULTILINE, ...
//   s, e, captures = re:match(text, init, eflags)   captures[i] or false, plus named ones
//   s, e, offsets  = re:exec(text, init, eflags)    offsets = {s1, e1, s2, e2, ...}
//   n = re:gmatch(text, function(whole, captures) ... end, max, eflags)
// Text is treated as bytes (Latin-1: one character per byte) so offsets are byte offsets,
// as with MUSHclient's PCRE.
#include "LuaApi.h"
#include "LuaUtil.h"

#include <QHash>
#include <QRegularExpression>

using namespace LuaUtil;

namespace {

const char *kRexHandle = "murmur.rex";

// PCRE option bits (rex.flags) and what they map to
enum { CASELESS = 0x1, MULTILINE = 0x2, DOTALL = 0x4, EXTENDED = 0x8, ANCHORED = 0x10, UNGREEDY = 0x200 };
struct RexFlag { const char *name; int value; };
const RexFlag kRexFlags[] = {
    {"CASELESS", 0x1}, {"MULTILINE", 0x2}, {"DOTALL", 0x4}, {"EXTENDED", 0x8}, {"ANCHORED", 0x10},
    {"DOLLAR_ENDONLY", 0x20}, {"EXTRA", 0x40}, {"NOTBOL", 0x80}, {"NOTEOL", 0x100}, {"UNGREEDY", 0x200},
    {"NOTEMPTY", 0x400}, {"UTF8", 0x800}, {"NO_AUTO_CAPTURE", 0x1000}, {"AUTO_CALLOUT", 0x4000},
    {"PARTIAL", 0x8000}, {"FIRSTLINE", 0x40000}, {"DUPNAMES", 0x80000}, {"NEWLINE_CR", 0x100000},
    {"NEWLINE_LF", 0x200000}, {"NEWLINE_CRLF", 0x300000}, {"NEWLINE_ANY", 0x400000},
    {"NEWLINE_ANYCRLF", 0x500000}, {nullptr, 0}};

struct Rex { QRegularExpression *re; };

QRegularExpression &checkRex(lua_State *L)
{
    auto *ud = static_cast<Rex *>(luaL_checkudata(L, 1, kRexHandle));
    return *ud->re;
}

// One compiled regex per pattern, shared: QRegularExpression copies share the compiled (JIT) code.
// The package's findURLs (text_rect.lua, aard_lua_extras.lua) calls rex.new for every line, and Lua's
// collector does not see the code each one holds: 2,000+ 128 KB blocks after an hour of play.
static QRegularExpression sharedRegex(const QString &pattern, QRegularExpression::PatternOptions opts)
{
    static QHash<QPair<QString, int>, QRegularExpression> cache;
    const QPair<QString, int> key(pattern, int(opts));
    const auto it = cache.constFind(key);
    if (it != cache.constEnd()) return it.value();
    if (cache.size() >= 1000) cache.clear();   // patterns built from data: keep it small
    QRegularExpression re(pattern, opts);
    if (re.isValid()) cache.insert(key, re);
    return re;
}

int rex_new(lua_State *L)
{
    const int flags = int(optLong(L, 2));
    QRegularExpression::PatternOptions opts;
    if (flags & CASELESS) opts |= QRegularExpression::CaseInsensitiveOption;
    if (flags & MULTILINE) opts |= QRegularExpression::MultilineOption;
    if (flags & DOTALL) opts |= QRegularExpression::DotMatchesEverythingOption;
    if (flags & EXTENDED) opts |= QRegularExpression::ExtendedPatternSyntaxOption;
    if (flags & UNGREEDY) opts |= QRegularExpression::InvertedGreedinessOption;
    QString pattern = QString::fromLatin1(toBytes(L, 1));
    if (flags & ANCHORED) pattern = "\\A(?:" + pattern + ")";
    auto *re = new QRegularExpression(sharedRegex(pattern, opts));
    if (!re->isValid()) {
        const QString err = QString("%1 (pattern offset: %2)").arg(re->errorString()).arg(re->patternErrorOffset() + 1);
        delete re;
        return luaL_error(L, "%s", err.toUtf8().constData());
    }
    auto *ud = static_cast<Rex *>(lua_newuserdata(L, sizeof(Rex)));
    ud->re = re;
    luaL_getmetatable(L, kRexHandle);
    lua_setmetatable(L, -2);
    return 1;
}

int rex_gc(lua_State *L)
{
    auto *ud = static_cast<Rex *>(luaL_checkudata(L, 1, kRexHandle));
    delete ud->re;
    ud->re = nullptr;
    return 0;
}

int startOffset(lua_State *L, int index, int len)   // lrexlib's get_startoffset
{
    int start = int(luaL_optnumber(L, index, 1));
    if (start > 0) --start;
    else if (start < 0) start = qMax(0, start + len);
    return start;
}

void pushSubstrings(lua_State *L, const QRegularExpression &re, const QRegularExpressionMatch &m)
{
    lua_newtable(L);
    for (int i = 1; i <= re.captureCount(); ++i) {
        if (m.capturedStart(i) >= 0) pushBytes(L, m.captured(i).toLatin1());
        else lua_pushboolean(L, 0);
        lua_rawseti(L, -2, i);
    }
    const QStringList names = re.namedCaptureGroups();
    for (int i = 1; i < names.size(); ++i) {
        if (names[i].isEmpty()) continue;
        pushStr(L, names[i]);
        if (m.capturedStart(i) >= 0) pushBytes(L, m.captured(i).toLatin1());
        else lua_pushboolean(L, 0);
        lua_settable(L, -3);
    }
}

void pushOffsets(lua_State *L, const QRegularExpression &re, const QRegularExpressionMatch &m)
{
    lua_newtable(L);
    int j = 1;
    for (int i = 1; i <= re.captureCount(); ++i) {
        if (m.capturedStart(i) >= 0) {
            lua_pushnumber(L, m.capturedStart(i) + 1); lua_rawseti(L, -2, j++);
            lua_pushnumber(L, m.capturedEnd(i)); lua_rawseti(L, -2, j++);
        } else {
            lua_pushboolean(L, 0); lua_rawseti(L, -2, j++);
            lua_pushboolean(L, 0); lua_rawseti(L, -2, j++);
        }
    }
}

int matchGeneric(lua_State *L, bool offsets)
{
    const QRegularExpression &re = checkRex(L);
    const QString text = QString::fromLatin1(toBytes(L, 2));
    const QRegularExpressionMatch m = re.match(text, startOffset(L, 3, int(text.size())));
    if (!m.hasMatch()) return 0;
    lua_pushnumber(L, m.capturedStart(0) + 1);
    lua_pushnumber(L, m.capturedEnd(0));
    if (offsets) pushOffsets(L, re, m); else pushSubstrings(L, re, m);
    return 3;
}
int rex_match(lua_State *L) { return matchGeneric(L, false); }
int rex_exec(lua_State *L) { return matchGeneric(L, true); }

int rex_gmatch(lua_State *L)
{
    const QRegularExpression &re = checkRex(L);
    const QString text = QString::fromLatin1(toBytes(L, 2));
    luaL_checktype(L, 3, LUA_TFUNCTION);
    const int max = int(optLong(L, 4));
    int count = 0;
    qsizetype offset = 0;
    while (max <= 0 || count < max) {
        const QRegularExpressionMatch m = re.match(text, offset);
        if (!m.hasMatch()) break;
        ++count;
        lua_pushvalue(L, 3);
        pushBytes(L, m.captured(0).toLatin1());
        pushSubstrings(L, re, m);
        lua_call(L, 2, 1);
        const bool stop = lua_toboolean(L, -1);
        lua_pop(L, 1);
        if (stop) break;
        // an empty match would repeat forever: step past it
        offset = m.capturedEnd(0) > m.capturedStart(0) ? m.capturedEnd(0) : m.capturedEnd(0) + 1;
        if (offset > text.size()) break;
    }
    lua_pushnumber(L, count);
    return 1;
}

int rex_tostring(lua_State *L) { lua_pushfstring(L, "rex_pcre (%p)", lua_touserdata(L, 1)); return 1; }

int rex_flags(lua_State *L)
{
    lua_newtable(L);
    for (const RexFlag *f = kRexFlags; f->name; ++f) {
        lua_pushnumber(L, f->value);
        lua_setfield(L, -2, f->name);
    }
    return 1;
}

int rex_version(lua_State *L) { lua_pushstring(L, "PCRE2 (Qt)"); return 1; }

const luaL_Reg kRexMeta[] = {{"exec", rex_exec}, {"match", rex_match}, {"gmatch", rex_gmatch},
                             {"__gc", rex_gc}, {"__tostring", rex_tostring}, {nullptr, nullptr}};
const luaL_Reg kRexLib[] = {{"new", rex_new}, {"flags", rex_flags}, {"version", rex_version}, {nullptr, nullptr}};

} // namespace

void LuaApi::installRex(lua_State *L)
{
    luaL_newmetatable(L, kRexHandle);
    lua_pushvalue(L, -1);
    lua_setfield(L, -2, "__index");
    luaL_register(L, nullptr, kRexMeta);
    lua_pop(L, 1);
    luaL_register(L, "rex", kRexLib);
    lua_pop(L, 1);
}
