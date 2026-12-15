#!/bin/sh
# Starts Murmur in run/client, its own client folder (GetInfo 66), rebuilding it first if the
# source changed. First time: run your system's quick-start script, then quick-start/import.sh.
set -e
cd "$(dirname "$0")"
C=run/client
[ -d build ] || { echo "Not built yet: run quick-start/macos.sh (or your Linux one) first"; exit 1; }
[ -f "$C/worlds/Aardwolf.mcl" ] || { echo "No Aardwolf package yet: run quick-start/import.sh <package .zip> first"; exit 1; }
[ -f "$C/murmur.ini" ] || cat > "$C/murmur.ini" <<'INI'
[world]
; site, port, auto-login, world id and plugin list (read only)
file=worlds/Aardwolf.mcl

[plugins]
; world = the world file's plugin list, like MUSHclient
load=world
; Windows-only plugins (Windows DLLs or VBScript)
skip=Automatic_Backup.xml, plugin_list.xml, plugin_summary.xml
INI

cmake --build build
APP=build/Murmur.app/Contents/MacOS/Murmur   # macOS
[ -x "$APP" ] || APP=build/Murmur             # Linux
cd "$C" && exec "../../$APP" "$@"
