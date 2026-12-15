`lsqlite3.c` is MUSHclient's copy of lsqlite3 0.7-devel (Tiago Dionizio, Doug Currie; MIT
licence, see the file header), from github.com/nickgammon/mushclient `lsqlite/lsqlite3.c`.
Only change: the three `#include` lines (marked `Murmur:`), so it builds against our Lua 5.1
and macOS's sqlite instead of MUSHclient's Windows source tree.
