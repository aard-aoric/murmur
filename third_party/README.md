| Folder | What | From |
|---|---|---|
| `LuaJIT-2.1/` | LuaJIT 2.1.1795877850 (unmodified) - the Aardwolf MUSHclient package runs LuaJIT 2.1 too | github.com/LuaJIT/LuaJIT branch v2.1, commit b82d612f |
| `lpeg-1.0.2/` | LPeg 1.0.2 (unmodified) | inf.puc-rio.br/~roberto/lpeg, sha256 48d66576…a15ffe |
| `lsqlite3/` | lsqlite3 0.7-devel, MUSHclient's copy (3 include lines changed) | github.com/fiendish/mushclient `lsqlite/lsqlite3.c` |
| `luasocket-3.1.0/` | LuaSocket 3.1.0 (unmodified; only the C cores are built) | github.com/lunarmodules/luasocket tag v3.1.0, archive sha256 bf033aeb…cca6e |
| `mushclient/bits.c` | MUSHclient's `bit` library (include lines and `__int64` changed); licence in `mushclient/LICENCE.txt` | github.com/fiendish/mushclient `scripting/bits.c` |

Licences: LuaJIT `LuaJIT-2.1/COPYRIGHT`, LuaSocket `luasocket-3.1.0/LICENSE`, MUSHclient
`mushclient/LICENCE.txt` (MIT terms; also covers `src/miniwin_flags.inc` and `src/error_codes.inc`,
generated from MUSHclient), lsqlite3 in the header of `lsqlite3/lsqlite3.c` (MIT), LPeg in
`lpeg-1.0.2/lpeg.html` (MIT).
