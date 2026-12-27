#!/bin/sh
# Copies what Murmur needs from the Aardwolf MUSHclient package (or an existing MUSHclient
# install) into run/client: lua/, socket/, sounds/, worlds/plugins/ and the world file, plus the
# data an existing install has (mapper database, preferences, S&D database and lists, saved plugin state).
# It only reads from the package; afterwards Murmur reads nothing from it. Close MUSHclient first.
#
#   quick-start/import.sh <package.zip | MUSHclient folder>           first import: copies what is not there yet
#   quick-start/import.sh <package.zip | MUSHclient folder> --code    refresh the code (plugins, lua/, socket/,
#                                                                     sounds/); Murmur's data stays
#   quick-start/import.sh <package.zip | MUSHclient folder> --force   refresh everything, data too
set -e
cd "$(dirname "$0")/.."
SRC="$1"
MODE="$2"
C=run/client
[ -n "$SRC" ] && [ -e "$SRC" ] || { echo "usage: quick-start/import.sh <package.zip | MUSHclient folder> [--code | --force]"; exit 1; }

# a zip: unzip to a temporary folder, then find the folder that holds MUSHclient.exe
if [ -f "$SRC" ]; then
  TMP=$(mktemp -d)
  trap 'rm -rf "$TMP"' EXIT
  unzip -q "$SRC" -d "$TMP"
  SRC=$(find "$TMP" -maxdepth 3 -iname MUSHclient.exe | head -1)
  [ -n "$SRC" ] || { echo "No MUSHclient.exe in that zip: is it the Aardwolf MUSHclient package?"; exit 1; }
  SRC=$(dirname "$SRC")
fi
MC="$SRC"
[ -d "$MC/worlds/plugins" ] && [ -d "$MC/lua" ] || { echo "No worlds/plugins and lua/ in $MC"; exit 1; }
mkdir -p "$C/state" "$C/worlds/plugins"

fresh() { [ ! -e "$1" ] || [ "$MODE" = --force ]; }
data() {   # data <from> <to>: once, or again with --force; skipped when <from> is missing
  if [ ! -e "$1" ]; then echo "none   $1"
  elif fresh "$2"; then rm -rf "$2"; cp -R "$1" "$2"; echo "copied $2"; else echo "kept   $2"; fi
}
code() {   # code <from dir> <to dir> [rsync options]: once, or again with --code / --force
  if [ ! -d "$1" ]; then echo "none   $1"; return; fi
  if [ ! -f "$2/.imported" ] || [ "$MODE" = --code ] || [ "$MODE" = --force ]; then
    from="$1"; to="$2"; shift 2
    mkdir -p "$to"; rsync -a "$@" "$from/" "$to/"; date > "$to/.imported"; echo "copied $to (code)"
  else echo "kept   $2"; fi
}

# --- code
code "$MC/lua" "$C/lua"
code "$MC/socket" "$C/socket"
code "$MC/sounds" "$C/sounds"
code "$MC/worlds/plugins" "$C/worlds/plugins" --exclude state/
[ "$MODE" = --code ] && rm -f "$C/AardwolfPackageChanges.txt"
data "$MC/AardwolfPackageChanges.txt" "$C/AardwolfPackageChanges.txt"

# --- the world file (site, port, login, plugin list, options); Murmur only reads it
data "$MC/worlds/Aardwolf.mcl" "$C/worlds/Aardwolf.mcl"

# --- data: sqlite's online backup gives consistent copies even if a client has them open
for db in Aardwolf.db mushclient_prefs.sqlite SnDdb.db; do   # SnDdb.db: Search and Destroy's database (Crowley's)
  # never let sqlite3 open a missing file: it would create an empty one in the package
  if [ ! -f "$MC/$db" ]; then echo "none   $MC/$db"
  elif fresh "$C/$db"; then rm -f "$C/$db"; sqlite3 "$MC/$db" ".backup '$C/$db'"; echo "copied $C/$db"
  else echo "kept   $C/$db"; fi
done
for f in "$MC"/SnDdb_*.json; do data "$f" "$C/$(basename "$f")"; done

# --- every plugin's saved settings (Murmur's own ones are kept unless --force)
for f in "$MC"/worlds/plugins/state/*-state.xml "$MC"/worlds/plugins/state/*/; do
  [ -e "$f" ] || continue
  f="${f%/}"                         # plugin data folders too (DINV's inventory: dinv-<id>)
  t="$C/state/$(basename "$f")"
  if fresh "$t"; then
    rm -rf "$t"; cp -R "$f" "$t"
    # Windows wrote these in text mode (\r\n) but DINV hashed them with \n: undo it, or
    # DINV calls every file corrupted and resets it
    if [ -d "$t" ]; then find "$t" -type f -name "*.state" -exec perl -pi -e 's/\r\n/\n/g' {} +; fi
  fi
done
echo "copied $C/state (missing ones)"
