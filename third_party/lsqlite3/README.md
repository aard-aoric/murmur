`lsqlite3.c` is MUSHclient's copy of lsqlite3 0.7-devel (Tiago Dionizio, Doug Currie; MIT
licence, see the file header), from github.com/fiendish/mushclient `lsqlite/lsqlite3.c` (commit 77a207b, 2026-12-08; the fork the
Aardwolf package ships; until Murmur 0.8.1 it was the older copy from github.com/nickgammon/mushclient).
Only changes: line endings (CRLF to LF) and the three `#include` lines (marked `Murmur:`), so it builds against our Lua 5.1
and macOS's sqlite instead of MUSHclient's Windows source tree.
