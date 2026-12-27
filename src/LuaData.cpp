// MUSHclient's Array* and Database* functions (scripting/methods/methods_arrays.cpp and
// methods_database.cpp in Fiendish's fork, with the Lua wrappers of scripting/lua_methods.cpp).
// Arrays belong to the plugin that made them; databases are shared by the whole world.
#include "LuaApi.h"
#include "LuaUtil.h"
#include "Plugin.h"

#include <map>
#include <memory>
#include <sqlite3.h>

using namespace LuaUtil;

namespace {

// ------------------------------------------------------------- arrays

using Array = QMap<QByteArray, QByteArray>;   // sorted by key, as MUSHclient's std::map

Array *findArray(lua_State *L, const QByteArray &name)
{
    auto &arrays = self(L)->arrays;
    const auto it = arrays.find(name);
    return it == arrays.end() ? nullptr : &it.value();
}

// MUSHclient: a delimiter is one character, not a backslash
bool goodDelimiter(const QByteArray &d) { return d.size() == 1 && d != "\\"; }
QByteArray escaped(QByteArray s, const QByteArray &delim) { return s.replace("\\", "\\\\").replace(delim, "\\" + delim); }

int pushList(lua_State *L, const QList<QByteArray> &items)   // nil when empty, as MUSHclient's empty variant
{
    if (items.isEmpty()) { lua_pushnil(L); return 1; }
    lua_newtable(L);
    for (int i = 0; i < items.size(); ++i) { pushBytes(L, items[i]); lua_rawseti(L, -2, i + 1); }
    return 1;
}

int L_ArrayCreate(lua_State *L)
{
    auto &arrays = self(L)->arrays;
    const QByteArray name = toBytes(L, 1);
    if (arrays.contains(name)) return pushCode(L, ec("eArrayAlreadyExists"));
    arrays.insert(name, Array());
    return pushCode(L, ec("eOK"));
}
int L_ArrayDelete(lua_State *L) { return pushCode(L, ec(self(L)->arrays.remove(toBytes(L, 1)) ? "eOK" : "eArrayDoesNotExist")); }
int L_ArrayClear(lua_State *L)
{
    Array *a = findArray(L, toBytes(L, 1));
    if (!a) return pushCode(L, ec("eArrayDoesNotExist"));
    a->clear();
    return pushCode(L, ec("eOK"));
}
int L_ArrayExists(lua_State *L) { lua_pushboolean(L, findArray(L, toBytes(L, 1)) != nullptr); return 1; }
int L_ArrayCount(lua_State *L) { lua_pushnumber(L, self(L)->arrays.size()); return 1; }
int L_ArraySize(lua_State *L) { const Array *a = findArray(L, toBytes(L, 1)); lua_pushnumber(L, a ? a->size() : 0); return 1; }
int L_ArrayKeyExists(lua_State *L)
{
    const Array *a = findArray(L, toBytes(L, 1));
    lua_pushboolean(L, a && a->contains(toBytes(L, 2)));
    return 1;
}
int L_ArrayGet(lua_State *L)
{
    const Array *a = findArray(L, toBytes(L, 1));
    const QByteArray key = toBytes(L, 2);
    if (a && a->contains(key)) pushBytes(L, a->value(key)); else lua_pushnil(L);
    return 1;
}
int L_ArraySet(lua_State *L)
{
    Array *a = findArray(L, toBytes(L, 1));
    if (!a) return pushCode(L, ec("eArrayDoesNotExist"));
    const QByteArray key = toBytes(L, 2);
    const bool replacing = a->contains(key);
    a->insert(key, toBytes(L, 3));
    return pushCode(L, ec(replacing ? "eSetReplacingExistingValue" : "eOK"));
}
int L_ArrayDeleteKey(lua_State *L)
{
    Array *a = findArray(L, toBytes(L, 1));
    if (!a) return pushCode(L, ec("eArrayDoesNotExist"));
    return pushCode(L, ec(a->remove(toBytes(L, 2)) ? "eOK" : "eKeyDoesNotExist"));
}
int firstOrLastKey(lua_State *L, bool last)
{
    const Array *a = findArray(L, toBytes(L, 1));
    if (!a || a->isEmpty()) lua_pushnil(L);
    else pushBytes(L, last ? a->lastKey() : a->firstKey());
    return 1;
}
int L_ArrayGetFirstKey(lua_State *L) { return firstOrLastKey(L, false); }
int L_ArrayGetLastKey(lua_State *L) { return firstOrLastKey(L, true); }
int L_ArrayListAll(lua_State *L) { return pushList(L, self(L)->arrays.keys()); }
int L_ArrayListKeys(lua_State *L) { const Array *a = findArray(L, toBytes(L, 1)); return pushList(L, a ? a->keys() : QList<QByteArray>()); }
int L_ArrayListValues(lua_State *L) { const Array *a = findArray(L, toBytes(L, 1)); return pushList(L, a ? a->values() : QList<QByteArray>()); }
int L_ArrayList(lua_State *L)   // key -> value table; nothing for no such array (Fiendish's addition)
{
    const Array *a = findArray(L, toBytes(L, 1));
    if (!a) return 0;
    lua_newtable(L);
    for (auto it = a->cbegin(); it != a->cend(); ++it) { pushBytes(L, it.key()); pushBytes(L, it.value()); lua_rawset(L, -3); }
    return 1;
}

// ArrayExport / ArrayExportKeys(name, delimiter ","): key, value, key, value ... with "\" and the
// delimiter escaped; an error code (a number) for no such array or a bad delimiter
int exportArray(lua_State *L, bool withValues)
{
    const Array *a = findArray(L, toBytes(L, 1));
    if (!a) return pushCode(L, ec("eArrayDoesNotExist"));
    if (a->isEmpty()) { lua_pushstring(L, ""); return 1; }
    const QByteArray delim = lua_isnoneornil(L, 2) ? QByteArray(",") : toBytes(L, 2);
    if (!goodDelimiter(delim)) return pushCode(L, ec("eBadDelimiter"));
    QList<QByteArray> parts;
    for (auto it = a->cbegin(); it != a->cend(); ++it) {
        parts << escaped(it.key(), delim);
        if (withValues) parts << escaped(it.value(), delim);
    }
    pushBytes(L, parts.join(delim));
    return 1;
}
int L_ArrayExport(lua_State *L) { return exportArray(L, true); }
int L_ArrayExportKeys(lua_State *L) { return exportArray(L, false); }

// ArrayImport(name, "k,v,k,v", delimiter ",") or ArrayImport(name, {k = v}); keys already there
// are replaced (eImportedWithDuplicates)
int L_ArrayImport(lua_State *L)
{
    Array *a = findArray(L, toBytes(L, 1));
    int duplicates = 0;
    auto put = [&](const QByteArray &k, const QByteArray &v) { if (a->contains(k)) ++duplicates; a->insert(k, v); };
    if (lua_istable(L, 2)) {
        if (!a) return pushCode(L, ec("eArrayDoesNotExist"));
        for (lua_pushnil(L); lua_next(L, 2); lua_pop(L, 1)) {
            if (lua_type(L, -2) != LUA_TSTRING) luaL_error(L, "table must have string keys");
            if (!lua_isstring(L, -1)) luaL_error(L, "table values must be strings or numbers");
            size_t kn, vn;
            const char *k = lua_tolstring(L, -2, &kn);
            lua_pushvalue(L, -1);   // a number value: convert a copy, not the one lua_next reads
            const char *v = lua_tolstring(L, -1, &vn);
            put(QByteArray(k, qsizetype(kn)), QByteArray(v, qsizetype(vn)));
            lua_pop(L, 1);
        }
        return pushCode(L, ec(duplicates ? "eImportedWithDuplicates" : "eOK"));
    }
    QByteArray values = toBytes(L, 2);
    const QByteArray delim = lua_isnoneornil(L, 3) ? QByteArray(",") : toBytes(L, 3);
    if (!goodDelimiter(delim)) return pushCode(L, ec("eBadDelimiter"));
    if (!a) return pushCode(L, ec("eArrayDoesNotExist"));
    // as MUSHclient: an escaped delimiter becomes a character the text does not use, until after the split
    QByteArray stand;
    if (values.contains("\\" + delim)) {
        for (int c = 1; c <= 255 && stand.isEmpty(); ++c)
            if (!values.contains(char(c))) stand = QByteArray(1, char(c));
        if (stand.isEmpty()) return pushCode(L, ec("eCannotImport"));
        values.replace("\\" + delim, stand);
    }
    const QList<QByteArray> parts = values.isEmpty() ? QList<QByteArray>() : values.split(delim[0]);
    if (parts.size() % 2) return pushCode(L, ec("eArrayNotEvenNumberOfValues"));
    auto unescape = [&](QByteArray s) { s.replace("\\\\", "\\"); if (!stand.isEmpty()) s.replace(stand, delim); return s; };
    for (int i = 0; i < parts.size(); i += 2) put(unescape(parts[i]), unescape(parts[i + 1]));
    return pushCode(L, ec(duplicates ? "eImportedWithDuplicates" : "eOK"));
}

// ------------------------------------------------------------- databases

// MUSHclient's own codes, besides SQLite's
enum { kIdNotFound = -1, kNotOpen = -2, kHavePrepared = -3, kNoPrepared = -4, kNoValidRow = -5,
       kAlreadyExists = -6, kColumnOutOfRange = -7 };

struct Database {
    sqlite3 *db = nullptr;
    sqlite3_stmt *stmt = nullptr;
    QByteArray fileName;
    bool validRow = false;
    int columns = 0;
    ~Database() { if (stmt) sqlite3_finalize(stmt); if (db) sqlite3_close(db); }
};
// one connection per name, open until DatabaseClose or quitting (never opened and closed per call:
// that leaked handles under Wine)
std::map<QByteArray, std::unique_ptr<Database>> &databases() { static std::map<QByteArray, std::unique_ptr<Database>> d; return d; }

Database *findDb(lua_State *L)
{
    const auto it = databases().find(toBytes(L, 1));
    return it == databases().end() ? nullptr : it->second.get();
}
// the checks most functions start with: 0 = fine, else MUSHclient's code
int dbState(const Database *d, bool needStatement, bool noStatement = false)
{
    if (!d) return kIdNotFound;
    if (!d->db) return kNotOpen;
    if (needStatement && !d->stmt) return kNoPrepared;
    if (noStatement && d->stmt) return kHavePrepared;
    return 0;
}
bool haveRow(const Database *d, int column) { return !dbState(d, true) && d->validRow && column >= 1 && column <= d->columns; }

// a column as Lua: integer / float as numbers, NULL as nil, the rest as text (textOnly: always text)
void pushColumn(lua_State *L, sqlite3_stmt *s, int i, bool textOnly)
{
    const int type = textOnly ? SQLITE_TEXT : sqlite3_column_type(s, i);
    if (type == SQLITE_INTEGER) { lua_pushnumber(L, double(sqlite3_column_int64(s, i))); return; }
    if (type == SQLITE_FLOAT) { lua_pushnumber(L, sqlite3_column_double(s, i)); return; }
    const unsigned char *text = type == SQLITE_NULL ? nullptr : sqlite3_column_text(s, i);
    if (text) lua_pushlstring(L, reinterpret_cast<const char *>(text), size_t(sqlite3_column_bytes(s, i)));
    else lua_pushnil(L);
}

// DatabaseOpen(name, file, flags = read/write + create): the same name and file again is fine
int L_DatabaseOpen(lua_State *L)
{
    const QByteArray name = toBytes(L, 1), file = toBytes(L, 2);
    const int flags = int(luaL_optnumber(L, 3, SQLITE_OPEN_READWRITE | SQLITE_OPEN_CREATE));
    if (Database *d = findDb(L)) { lua_pushnumber(L, d->fileName == file ? SQLITE_OK : kAlreadyExists); return 1; }
    auto d = std::make_unique<Database>();
    d->fileName = file;
    const int rc = sqlite3_open_v2(file.constData(), &d->db, flags, nullptr);
    if (rc == SQLITE_OK && d->db) databases()[name] = std::move(d);   // on failure d closes what it has
    lua_pushnumber(L, rc);
    return 1;
}
int L_DatabaseClose(lua_State *L)
{
    Database *d = findDb(L);
    if (const int e = dbState(d, false)) { lua_pushnumber(L, e); return 1; }
    if (d->stmt) { sqlite3_finalize(d->stmt); d->stmt = nullptr; }
    const int rc = sqlite3_close(d->db);
    d->db = nullptr;
    databases().erase(toBytes(L, 1));
    lua_pushnumber(L, rc);
    return 1;
}
int L_DatabasePrepare(lua_State *L)
{
    Database *d = findDb(L);
    if (const int e = dbState(d, false, true)) { lua_pushnumber(L, e); return 1; }
    d->validRow = false;
    d->columns = 0;
    const int rc = sqlite3_prepare_v2(d->db, luaL_checkstring(L, 2), -1, &d->stmt, nullptr);
    if (rc == SQLITE_OK && d->stmt) d->columns = sqlite3_column_count(d->stmt);
    lua_pushnumber(L, rc);
    return 1;
}
int L_DatabaseFinalize(lua_State *L)
{
    Database *d = findDb(L);
    if (const int e = dbState(d, true)) { lua_pushnumber(L, e); return 1; }
    const int rc = sqlite3_finalize(d->stmt);
    d->stmt = nullptr;
    d->validRow = false;
    d->columns = 0;
    lua_pushnumber(L, rc);
    return 1;
}
int L_DatabaseReset(lua_State *L)
{
    Database *d = findDb(L);
    const int e = dbState(d, true);
    lua_pushnumber(L, e ? e : sqlite3_reset(d->stmt));
    return 1;
}
int L_DatabaseStep(lua_State *L)
{
    Database *d = findDb(L);
    if (const int e = dbState(d, true)) { lua_pushnumber(L, e); return 1; }
    const int rc = sqlite3_step(d->stmt);
    d->validRow = rc == SQLITE_ROW;
    lua_pushnumber(L, rc);
    return 1;
}
int L_DatabaseColumns(lua_State *L)
{
    Database *d = findDb(L);
    const int e = dbState(d, true);
    lua_pushnumber(L, e ? e : sqlite3_column_count(d->stmt));
    return 1;
}
int L_DatabaseExec(lua_State *L)
{
    Database *d = findDb(L);
    if (const int e = dbState(d, false, true)) { lua_pushnumber(L, e); return 1; }
    d->validRow = false;
    d->columns = 0;
    lua_pushnumber(L, sqlite3_exec(d->db, luaL_checkstring(L, 2), nullptr, nullptr, nullptr));
    return 1;
}
int L_DatabaseError(lua_State *L)
{
    const Database *d = findDb(L);
    if (!d) lua_pushstring(L, "database id not found");
    else if (!d->db) lua_pushstring(L, "database not open");
    else switch (sqlite3_errcode(d->db)) {
        case SQLITE_ROW: lua_pushstring(L, "row ready"); break;
        case SQLITE_DONE: lua_pushstring(L, "finished"); break;
        default: lua_pushstring(L, sqlite3_errmsg(d->db));
    }
    return 1;
}
int L_DatabaseColumnName(lua_State *L)
{
    const Database *d = findDb(L);
    const int column = int(luaL_checknumber(L, 2));
    const char *name = !dbState(d, true) && column >= 1 && column <= d->columns ? sqlite3_column_name(d->stmt, column - 1) : nullptr;
    lua_pushstring(L, name ? name : "");
    return 1;
}
int L_DatabaseColumnNames(lua_State *L)
{
    const Database *d = findDb(L);
    QList<QByteArray> names;
    if (!dbState(d, true))
        for (int i = 0; i < d->columns; ++i) { const char *n = sqlite3_column_name(d->stmt, i); names << QByteArray(n ? n : ""); }
    return pushList(L, names);
}
int columnValue(lua_State *L, bool textOnly)
{
    const Database *d = findDb(L);
    const int column = int(luaL_checknumber(L, 2));
    if (haveRow(d, column)) pushColumn(L, d->stmt, column - 1, textOnly); else lua_pushnil(L);
    return 1;
}
int L_DatabaseColumnText(lua_State *L) { return columnValue(L, true); }
int L_DatabaseColumnValue(lua_State *L) { return columnValue(L, false); }
int L_DatabaseColumnValues(lua_State *L)
{
    const Database *d = findDb(L);
    if (!haveRow(d, 1)) { lua_pushnil(L); return 1; }
    lua_newtable(L);
    for (int i = 0; i < d->columns; ++i) { pushColumn(L, d->stmt, i, false); lua_rawseti(L, -2, i + 1); }
    return 1;
}
int L_DatabaseColumnType(lua_State *L)
{
    const Database *d = findDb(L);
    const int column = int(luaL_checknumber(L, 2));
    int e = dbState(d, true);
    if (!e && !d->validRow) e = kNoValidRow;
    if (!e && (column < 1 || column > d->columns)) e = kColumnOutOfRange;
    lua_pushnumber(L, e ? e : sqlite3_column_type(d->stmt, column - 1));
    return 1;
}
int L_DatabaseChanges(lua_State *L)
{
    Database *d = findDb(L);
    const int e = dbState(d, false);
    lua_pushnumber(L, e ? e : sqlite3_changes(d->db));
    return 1;
}
int L_DatabaseTotalChanges(lua_State *L)
{
    Database *d = findDb(L);
    const int e = dbState(d, false);
    lua_pushnumber(L, e ? e : sqlite3_total_changes(d->db));
    return 1;
}
int L_DatabaseLastInsertRowid(lua_State *L)   // as text, as MUSHclient ("" for no database)
{
    Database *d = findDb(L);
    pushStr(L, dbState(d, false) ? QString() : QString::number(sqlite3_last_insert_rowid(d->db)));
    return 1;
}
int L_DatabaseList(lua_State *L)
{
    QList<QByteArray> names;
    for (const auto &[name, d] : databases()) names << name;
    return pushList(L, names);
}
int L_DatabaseInfo(lua_State *L)   // 1 file name, 2 has a prepared statement, 3 has a row, 4 columns
{
    const Database *d = findDb(L);
    if (!d) { lua_pushnil(L); return 1; }
    switch (int(luaL_checknumber(L, 2))) {
    case 1: pushBytes(L, d->fileName); break;
    case 2: lua_pushboolean(L, d->stmt != nullptr); break;
    case 3: lua_pushboolean(L, d->validRow); break;
    case 4: lua_pushnumber(L, d->columns); break;
    default: lua_pushnil(L);
    }
    return 1;
}
// DatabaseGetField(name, sql): the first column of the first row, the statement finalized after
int L_DatabaseGetField(lua_State *L)
{
    Database *d = findDb(L);
    if (dbState(d, false, true)) { lua_pushnil(L); return 1; }
    sqlite3_stmt *s = nullptr;
    if (sqlite3_prepare_v2(d->db, luaL_checkstring(L, 2), -1, &s, nullptr) != SQLITE_OK || !s) {
        if (s) sqlite3_finalize(s);
        lua_pushnil(L);
        return 1;
    }
    if (sqlite3_step(s) == SQLITE_ROW && sqlite3_column_count(s) >= 1) pushColumn(L, s, 0, false);
    else lua_pushnil(L);
    sqlite3_finalize(s);
    return 1;
}

const luaL_Reg kDataLib[] = {
    {"ArrayCreate", L_ArrayCreate}, {"ArrayDelete", L_ArrayDelete}, {"ArrayClear", L_ArrayClear},
    {"ArrayExists", L_ArrayExists}, {"ArrayCount", L_ArrayCount}, {"ArraySize", L_ArraySize},
    {"ArrayKeyExists", L_ArrayKeyExists}, {"ArrayGet", L_ArrayGet}, {"ArraySet", L_ArraySet},
    {"ArrayDeleteKey", L_ArrayDeleteKey}, {"ArrayGetFirstKey", L_ArrayGetFirstKey}, {"ArrayGetLastKey", L_ArrayGetLastKey},
    {"ArrayListAll", L_ArrayListAll}, {"ArrayListKeys", L_ArrayListKeys}, {"ArrayListValues", L_ArrayListValues},
    {"ArrayList", L_ArrayList}, {"ArrayExport", L_ArrayExport}, {"ArrayExportKeys", L_ArrayExportKeys},
    {"ArrayImport", L_ArrayImport},
    {"DatabaseOpen", L_DatabaseOpen}, {"DatabaseClose", L_DatabaseClose}, {"DatabasePrepare", L_DatabasePrepare},
    {"DatabaseFinalize", L_DatabaseFinalize}, {"DatabaseReset", L_DatabaseReset}, {"DatabaseStep", L_DatabaseStep},
    {"DatabaseColumns", L_DatabaseColumns}, {"DatabaseExec", L_DatabaseExec}, {"DatabaseError", L_DatabaseError},
    {"DatabaseColumnName", L_DatabaseColumnName}, {"DatabaseColumnNames", L_DatabaseColumnNames},
    {"DatabaseColumnText", L_DatabaseColumnText}, {"DatabaseColumnValue", L_DatabaseColumnValue},
    {"DatabaseColumnValues", L_DatabaseColumnValues}, {"DatabaseColumnType", L_DatabaseColumnType},
    {"DatabaseChanges", L_DatabaseChanges}, {"DatabaseTotalChanges", L_DatabaseTotalChanges},
    {"DatabaseLastInsertRowid", L_DatabaseLastInsertRowid}, {"DatabaseList", L_DatabaseList},
    {"DatabaseInfo", L_DatabaseInfo}, {"DatabaseGetField", L_DatabaseGetField},
    {nullptr, nullptr}};

} // namespace

void LuaApi::installData(lua_State *L)
{
    luaL_register(L, "world", kDataLib);
    lua_pop(L, 1);
}
