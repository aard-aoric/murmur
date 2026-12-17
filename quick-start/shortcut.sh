#!/bin/sh
# Makes a Desktop shortcut that starts Murmur (./run.sh, which rebuilds what changed) without a terminal.
#   macOS: ~/Desktop/Murmur.app. It says so instead of starting a second copy (two copies would write the
#          same settings files); run/last-launch.log has the output if Murmur does not start.
#   Linux: a menu entry (~/.local/share/applications/murmur.desktop) and the same file on the Desktop.
# Run it again after moving the murmur folder (the shortcut holds the folder's path).
set -e
cd "$(dirname "$0")/.."
DIR=$PWD

case "$(uname -s)" in
Darwin)
  APP="$HOME/Desktop/Murmur.app"
  T=$(mktemp -d)
  trap 'rm -rf "$T"' EXIT
  esc=$(printf '%s' "$DIR" | sed 's/[\\"]/\\&/g')   # the path inside an AppleScript string
  cat > "$T/shortcut.applescript" <<EOF
-- Starts Murmur through run.sh: it rebuilds if the code changed, then runs in run/client.
set base to "$esc"

-- never start a second copy of the client (both would write the same settings files)
set isRunning to do shell script "pgrep -f '[M]urmur.app/Contents/MacOS/Murmur' >/dev/null && echo yes || echo no"
if isRunning is "yes" then
	display dialog "Murmur is already running." buttons {"OK"} default button "OK" with icon caution with title "Murmur"
	return
end if

do shell script "export PATH=/opt/homebrew/bin:/usr/local/bin:\$PATH; cd " & quoted form of base & " && (nohup ./run.sh > run/last-launch.log 2>&1 < /dev/null &)"
EOF
  osacompile -o "$APP" "$T/shortcut.applescript"
  echo "Made $APP"
  echo "The first time, macOS may ask whether to open it: click Open (or right click the icon, Open)."
  ;;
Linux)
  MENU="$HOME/.local/share/applications"
  mkdir -p "$MENU"
  cat > "$MENU/murmur.desktop" <<EOF
[Desktop Entry]
Type=Application
Name=Murmur
Comment=Aardwolf MUD client
Exec="$DIR/run.sh"
Terminal=false
Categories=Game;
EOF
  echo "Made $MENU/murmur.desktop (the menu entry)"
  DESK=$(xdg-user-dir DESKTOP 2>/dev/null || echo "$HOME/Desktop")
  if [ -d "$DESK" ]; then
    cp "$MENU/murmur.desktop" "$DESK/" && chmod +x "$DESK/murmur.desktop"
    echo "Made $DESK/murmur.desktop (on GNOME: right click it once, Allow Launching)"
  fi
  ;;
*)
  echo "No shortcut for $(uname -s): start Murmur with ./run.sh"
  exit 1
  ;;
esac
