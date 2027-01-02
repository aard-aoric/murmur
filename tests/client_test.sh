#!/bin/sh
# Offline client test: the real aard_GMCP_handler.xml plus tests/plugins/test_probe.xml
# against tests/fake_mud.py. Two sessions in the same folder, so saved state is tested too.
cd "$(dirname "$0")/.."
# the Aardwolf package from Murmur's own copy (quick-start/import.sh), not from MUSHclient
MC="$PWD/run/client"
[ -f "$MC/worlds/plugins/aard_GMCP_handler.xml" ] || { echo "run quick-start/import.sh first"; exit 1; }
APP="${MURMUR_APP:-$PWD/build/Murmur.app/Contents/MacOS/Murmur}"   # macOS; MURMUR_APP: another build
[ -x "$APP" ] || APP="$PWD/build/Murmur"             # Linux
T=$(mktemp -d)
trap 'rm -rf "$T"' EXIT
ln -s "$MC/lua" "$T/lua"
ln -s "$MC/AardwolfPackageChanges.txt" "$T/AardwolfPackageChanges.txt"
ln -s "$MC/socket" "$T/socket"
ln -s "$MC/sounds" "$T/sounds"
WORLD_ID=0123456789abcdef01234567
# TextWindowX is not part of the Aardwolf package: its checks run only when it is installed
[ -f "$MC/worlds/plugins/TextWindowX.xml" ] && TWX=1 || TWX=

# a "MUSHclient" state file to import from (read only)
mkdir -p "$T/import"
cat > "$T/import/$WORLD_ID-aaaaaaaaaaaaaaaaaaaaaaaa-state.xml" <<XML
<?xml version="1.0" encoding="iso-8859-1"?>
<muclient><variables><variable name="imported">yes</variable></variables></muclient>
XML

# Windows ignores the case of file names and plugins rely on it; Linux does not (onDisk)
mkdir -p "$T/CaseTest"
echo 'return "CASEMOD"' > "$T/CaseTest/MixedCase.lua"

session() {   # $1 = session number
  python3 -I tests/fake_mud.py > "$T/mud$1.out" &
  MUD=$!
  while [ ! -s "$T/mud$1.out" ]; do sleep 0.1; done
  PORT=$(head -1 "$T/mud$1.out")
  WPORT=$PORT
  # WORLD_EXTRA: more <world> attributes for this session; MCL_EXTRA: more sections of the world file
  # SAVED_PORT=1: the world file names a dead port, window.ini (Connection Settings) the real one
  if [ -n "$SAVED_PORT" ]; then WPORT=1; printf '[world]\nhost=127.0.0.1\nport=%s\n' "$PORT" > "$T/window.ini"
  # without it, a port saved by an earlier session is a dead one (it won over the world file: no connection)
  elif [ -f "$T/window.ini" ]; then grep -vE '^(host|port)=' "$T/window.ini" > "$T/window.tmp"; mv "$T/window.tmp" "$T/window.ini"; fi
  # password "s3cret;x" (with a ';') stored base64 like MUSHclient does
  cat > "$T/test.mcl" <<XML
<?xml version="1.0" encoding="iso-8859-1"?>
<muclient><world id="$WORLD_ID" name="Test" site="127.0.0.1" port="$WPORT" player="tester"
  password="czNjcmV0O3g=" password_base64="y" connect_method="2" $WORLD_EXTRA/>
<keypad><key name="8"><send>north</send></key><key name="1"></key><key name="Ctrl++"><send>down</send></key></keypad>
<macros><macro name="F2" type="send_now"><send>wal fromF2</send></macro><macro name="F3+Shift" type="replace"><send>look </send></macro>
<macro name="F5+Ctrl" type="insert"><send>INS</send></macro><macro name="look" type="replace"><send>look </send></macro></macros>
<include name="NoSuchWorldPlugin.xml" plugin="y" />
<aliases><alias name="wal" match="wal *" enabled="y" send_to="2"><send>WORLDALIAS %1</send></alias></aliases>
<triggers><trigger match="Welcome to the fake MUD*" enabled="y" send_to="2" custom_colour="3"><send>WORLDTRIGGER</send></trigger>
<trigger match="CONFIG TRIGGER *" enabled="y" send_to="2"><send>CONFIG TRIGGER FIRED %1</send></trigger></triggers>
<timers><timer name="wt" enabled="y" second="2" send_to="2"><send>WORLDTIMER</send></timer></timers>
<variables><variable name="wv">from the world file</variable></variables>$MCL_EXTRA</muclient>
XML
  cp "$T/test.mcl" "$T/test$1-written.mcl"   # as written here, before Murmur saves into it
  cat > "$T/murmur.ini" <<INI
[world]
file=$T/test.mcl
[paths]
plugins=$MC/worlds/plugins
import_state=$T/import
[plugins]
load=${PLUGINS:-aard_GMCP_handler.xml, ${TWX:+TextWindowX.xml, }$PWD/tests/plugins/Test_Probe.XML}
skip=Automatic_Backup.xml, plugin_list.xml, plugin_summary.xml, aard_package_update_checker.xml
[sound]
cue_file=cues.txt
${INI_EXTRA:-}
INI
  if [ -n "$STOP_SIGNAL" ]; then   # stopped by SIGTERM (docker stop) after 4 s instead of quitting by itself
    (cd "$T" && QT_QPA_PLATFORM=offscreen MURMUR_STDOUT=1 MURMUR_MUTE=1 MURMUR_MENU_LOG=1 "$APP" --size 1100x750 --quit-after 30 "$@" > "$T/client$1.out" 2>&1) &
    sleep 4
    pkill -TERM -f "$APP --size 1100x750 --quit-after 30"
    wait $!
  else
    (cd "$T" && QT_QPA_PLATFORM=offscreen MURMUR_STDOUT=1 MURMUR_MUTE=1 MURMUR_MENU_LOG=1 "$APP" --size "${SIZE:-1100x750}" --quit-after 5 "$@" > "$T/client$1.out" 2>&1)
  fi
  wait $MUD
  tail -1 "$T/mud$1.out" > "$T/mud$1.json"
  cp "$T/cues.txt" "$T/cues$1.txt" 2>/dev/null   # each start empties cues.txt (it writes the input bar's place)
  # macOS sh (bash, POSIX mode) keeps "VAR=x session N" set after the call: STOP_SIGNAL=1 killed every later session at 4 s
  unset STOP_SIGNAL SAVED_PORT WORLD_EXTRA MCL_EXTRA INI_EXTRA MURMUR_CONFIRM SIZE PLUGINS
}

if [ -n "$TWX" ]; then
  set -- --drag 548,333,300,200 \
    --exec '\\\require "ppi"; local tw = ppi.Load("7ec8ab3ef1c712084b430e1e"); tw.Show("t", { title = "T", lines = { "hi" } }); print("TWX", tw.Exists("t"), WindowInfo("twx_t", 5)); DoAfterSpecial(2.5, [[print("DRAGGED", WindowInfo("twx_t", 10), WindowInfo("twx_t", 11))]], 12)'
else
  set --
fi
session 1 --click 110,110 "$@" --rclick 900,500 \
  --config 'Aliases:wal hi' --config 'Aliases:zzz nothing' --config 'Triggers:CONFIG TRIGGER TEST' --config 'Variables:CfgV=hello there' \
  --plugins \
  --exec '\\\Simulate("CRTEST\r\n")' \
  --exec '\\\Note("SCREENDRAW CHECK")' \
  --exec 'probe multi' \
  --exec 'probe opt' \
  --exec '\\\Simulate("Tester echo> {end running}\n")' \
  --exec '\\\PlaySound(0, "1beep.wav", false, 0, 0) PlaySound(0, "2beeps.wav", false, 0, 0) print("SOUNDS", GetSoundStatus(1), GetSoundStatus(2)) StopSound(2)' \
  --exec '\\\Simulate([[QUOTE he said "hi" \{ x]] .. "\n")' \
  --exec '\\\CallPlugin("aaaaaaaaaaaaaaaaaaaaaaaa", "probe_cmd")' \
  --exec '\\\print("LOGNOTESDEFAULT", GetOption("log_notes")) SetOption("log_notes", 1) SetAlphaOption("log_line_preamble_notes", "[%H:%M:%S] ") OpenLog(GetInfo(66) .. "logs\\lgtest.txt", false) Note("LOGGED NOTE") CloseLog() local f = io.open(GetInfo(66) .. "logs/lgtest.txt") local t = f:read("*a") f:close() print("LOGTIME", t:match("^%[%d%d:%d%d:%d%d%] LOGGED NOTE") ~= nil)' \
  --exec '\\\local k = table.concat(AcceleratorList(), ",") Accelerator("Numpad8", "x") RestoreAccelerator("Numpad8") print("KEYPAD", k, table.concat(AcceleratorList(), ","):find("numpad8 = north") ~= nil) print("NAMEDMACRO", table.concat(AcceleratorList(), ","):find("ctrl+l = look ", 1, true) ~= nil)' \
  --exec '\\\AppendToNotepad("np", "a\r\n", "b") local t = GetNotepadText("NP") ReplaceNotepad("np", "x") local f = GetInfo(66) .. "logs/np.txt" local saved = SaveNotepad("np", f) local h = io.open(f) local s = h:read("*a") h:close() os.remove(f) print("NOTEPAD", t == "a\r\nb", GetNotepadLength("np") == 1, #t == 4, table.concat(GetNotepadList(), ","), GetNotepadText("np"), saved, s, NotepadColour("np", "whitesmoke", "#102030"), NotepadColour("np", "nosuchcolour", "red"), NotepadReadOnly("np"), NotepadSaveMethod("np", 2), CloseNotepad("np"), GetNotepadList(), GetNotepadText("np") == "", ActivateNotepad("np"))' \
  --exec 'npal one' --exec 'npal two' \
  --exec '\\\print("NPSEND", (GetNotepadText("Alias: npal"):gsub("\r\n", "|"))) CloseNotepad("Alias: npal")' \
  --exec '\\\SetTrace() print("TRACEON", GetTrace())' --exec 'probe target' --exec 'Probe_Menu_Item:aaaaaaaaaaaaaaaaaaaaaaaa' \
  --exec '\\\Simulate("Welcome back to the fake MUD\n")' \
  --exec '\\\TraceOut("by hand") SetTrace(0) print("TRACEOFF", GetTrace())' --exec 'probe target' \
  --exec '\\\AppendToNotepad("left open", "changed: quitting must not stop to ask about saving it")' \
  --exec 'wal hi' \
  --exec '\\\DoCommand("MacroF2") DoCommand("MacroShiftF3") local r = GetCommand() SetCommand("xy") DoCommand("MacroCtrlF5") print("MACROS", "[" .. r .. "]", GetCommand(), DoCommand("MacroF4"), GetAliasInfo("wal", 1), GetAliasInfo("wal", 2), GetAliasInfo("nope", 1)) SetCommand("")' \
  --exec '\\\SetCommand("go north") SetCommandSelection(1, 2) local was = PasteCommand("walk") print("PASTE", was, GetCommand()) SetCommand("")' \
  --exec '\\\print("CMDLINES", table.concat(GetCommandLineStarts(), ","), GetCommandCursorLine() <= 1)' \
  --exec '\\\SetOption("enable_aliases", 0)' --exec 'wal off' --exec '\\\SetOption("enable_aliases", 1)' \
  --exec '\\\print("WORLDVAR", GetVariable("wv")) AddAlias("cla", "cla", "cla sent", 1, "") AddAlias("tmpal", "tmpal", "x", 1 + 16384, "") SetVariable("wv2", "a<b \195\169 \240\159\152\128")' \
  --exec 'cla' \
  --exec '\\\SetAlphaOption("player", "renamed") SetOption("keypad_enable", 1) print("LOGINNAME", GetInfo(3))' \
  --exec '\\\print("CONFIGCMD", DoCommand("ConfigureTimers"), DoCommand("ConfigureVariables"), DoCommand("TestTrigger"), DoCommand("NoSuchCommand"))' \
  --exec '\\\local a, b = rex.new("abc"), rex.new("abc", rex.flags().CASELESS) local c = rex.new("abc") a = nil collectgarbage() collectgarbage() print("REXSHARED", c:match("xABC") == nil, b:match("xABC") == 2, c:match("abc") == 1, pcall(rex.new, "(") == false)' \
  --exec '\\\print("LIBS", bit.test(6, 2), bit.clear(7, 2), utils.tohex(utils.md5("abc")))' \
  --exec '\\\print("BASE64", Base64Encode("swordfish"), Base64Decode("c3dvcmRmaXNo"), Base64Encode(string.rep("a", 60), true):find("\r\n", 1, true))' \
  --exec '\\\package.path = "./casetest/?.lua;" .. package.path print("CASE", require("mixedcase"), io.open("CASETEST/MIXEDCASE.LUA") ~= nil, PlaySound(0, "1BEEP.WAV", false, 0, 0))' \
  --exec 'gmcpdebug 1' \
  --exec '\\\require "gmcphelper"; print("ROOM=" .. tostring(gmcp("room.info.name")))' \
  --exec '\\\print("CALL", CallPlugin("aaaaaaaaaaaaaaaaaaaaaaaa", "echo_back", "hi", 21))' \
  --exec '\\\print("NOPLUGIN", CallPlugin("nope", "x"))' \
  --exec 'sendgmcp request char' \
  --exec 'look;say a;;b' \
  --exec 'blockme' \
  --exec 'rewriteme' \
  --exec '\\\clock0 = os.clock() DoAfterSpecial(1, [[print("OSCLOCK", os.clock() - clock0 > 0.9)]], 12)' \
  --exec 'swallowme' \
  --exec 'Probe_Menu_Item:aaaaaaaaaaaaaaaaaaaaaaaa' \
  --exec '\\\Simulate("\27[1;31mREDWORD\27[0m plain\n") local n = GetLinesInBufferCount() SetSelection(n, n, 1, 14) CallPlugin("04d9e64f835452b045b427a7", "CopyScript", "") print("COLCOPY", GetClipboard())' \
  --exec '\\\local db = sqlite3.open(":memory:"); db:exec("create table t(a); insert into t values (42)"); for r in db:nrows("select a from t") do print("SQLITE", r.a) end; db:close()' \
  --exec '\\\local db = sqlite3.open_memory() db:create_function("dbl", 1, function(ctx, x) ctx:result_number(x * 2) end) db:exec("create table t(a)") local st = db:prepare("insert into t values (?)") for i = 1, 3 do st:bind_values(i) st:step() st:reset() end st:finalize() local sum = 0 for a in db:urows("select dbl(a) from t") do sum = sum + a end db = nil collectgarbage() collectgarbage() local db2 = sqlite3.open_memory() print("SQLITE2", sum, db2:close() == sqlite3.OK)' \
  --exec '\\\local n = GetInfo(224) Simulate(string.rep("wrap ", 100) .. "\n") print("ROWS", GetInfo(224) - n)' \
  --exec '\\\local l, r = GetLinesInBufferCount(), GetInfo(224) Simulate("cutgag") Note("a note") Simulate(" rest\n") print("CUTGAG", GetLinesInBufferCount() - l, GetInfo(224) - r)'
cp "$T/test.mcl" "$T/saved1.mcl"   # session 2 writes a new one
session 2
cmp -s "$T/test.mcl" "$T/test2-written.mcl" && touch "$T/unchanged2"   # session 2 changes no world item
# a full buffer (5000 lines, MUSHclient's default) scrolled back: new lines must not slide the text up (splitscreen, live 13 Dec)
MURMUR_CONFIRM=yes WORLD_EXTRA='auto_log_file_name="logs/%N auto %Y.txt" log_input="y" ' session 3 \
  --exec '\\\DoCommand("ClearOutput") io.stdout:write("CLEARED ", GetLinesInBufferCount(), "\n") io.stdout:flush()' --exec '\\\for i = 1, 5100 do Simulate("fill " .. i .. "\n") end DoAfterSpecial(1, [[SetScroll(2500 * GetInfo(212), true) top0 = GetInfo(296) / GetInfo(212) for i = 1, 50 do Simulate("more " .. i .. "\n") end print("FULLSCROLL", top0 - GetInfo(296) / GetInfo(212))]], 12)' \
  --exec '\\\DoAfterSpecial(2.5, [[local d = GetOption("max_output_lines") print("MAXLINES", d, GetLinesInBufferCount(), SetOption("max_output_lines", 199) == error_code.eOptionOutOfRange, SetOption("max_output_lines", 250), GetOption("max_output_lines"), GetLinesInBufferCount())]], 12)'
cp "$T/test.mcl" "$T/saved3.mcl"
cat "$T"/logs/Test\ auto\ 20*.txt > "$T/autolog3.txt" 2>/dev/null
# the Plugins window's choices (plugins.ini): a world-list plugin removed, a file added, one turned off
cat > "$T/added.xml" <<XML
<?xml version="1.0" encoding="iso-8859-1"?>
<muclient><plugin name="Added" id="bbbbbbbbbbbbbbbbbbbbbbbb" language="Lua" /></muclient>
XML
printf '[plugins]\nremoved=aard_GMCP_handler.xml\nadded=%s/added.xml\ndisabled=aaaaaaaaaaaaaaaaaaaaaaaa\n' "$T" > "$T/plugins.ini"
session 4 --exec '\\\print("PLUGINLIST", IsPluginInstalled("3e7dedbe37e44942dd46d264"), IsPluginInstalled("bbbbbbbbbbbbbbbbbbbbbbbb"), GetPluginInfo("aaaaaaaaaaaaaaaaaaaaaaaa", 17))'
rm -f "$T/plugins.ini"
SAVED_PORT=1 session 5
rm -f "$T/window.ini"
# SIGTERM (docker stop) quits like closing the window: the state of session 6 is there in session 7
STOP_SIGNAL=1 session 6
session 7
# touch_scroll=on (phone): a tap on a miniwindow spot that takes the wheel still clicks, also when the finger slid
# 15 px (it was lost at 8 px); a one-finger drag there scrolls it (wheel calls, finger down = back to older lines)
# and never presses it; a tap 8 px beside a small button inside a bigger spot still hits it, 30 px away it does not;
# a same-size copy over a button (S&D's pressed look) does not take the tap from it
INI_EXTRA="[display]
touch_scroll=on" session 8 --click 110,110 --drag 110,104,110,119 --drag 110,104,110,124 --drag 110,126,110,106 \
  --click 228,115 --click 250,125 --click 310,110
# View > Mouse Pointer: murmur.ini hides it (phone), the menu shows it again and saves that in window.ini, which
# then wins over murmur.ini at the next start (the menu there starts checked, so it hides it again)
INI_EXTRA="[display]
mouse_pointer=off" session 9 --menu "View>Mouse Pointer" --menu "Plugins>Save Plugin State" --menu "View>Sound Output>System default"
grep -s mouse_pointer "$T/window.ini" > "$T/pointer9.txt"
grep -s "^output=" "$T/window.ini" > "$T/output9.txt"
# a picked sound output that is not plugged in now: the menu says the default plays meanwhile
sed -i.bak 's/^output=.*/output=no-such-device/' "$T/window.ini" && rm -f "$T/window.ini.bak"
INI_EXTRA="[display]
mouse_pointer=off" session 10 --menu "View>Mouse Pointer" --menu "View>Sound Output>(the picked output is not there"
grep -s mouse_pointer "$T/window.ini" > "$T/pointer10.txt"
# touch_scroll on the output: a 120 px finger drag scrolls a few lines, not 120 (the scroll bar counts lines, the finger pixels;
# 120, not 60: let go within 2 lines of the end, the output goes back to the end, 0.18.6)
# (--offline: commands run 1 s after start; connected, 1 s after connecting, too late for the timed checks)
INI_EXTRA="[display]
touch_scroll=on" session 11 --offline --exec '\\\for i = 1, 300 do Note("line " .. i) end' \
  --exec '\\\DoAfterSpecial(0.3, "before = GetInfo(296)", 12); DoAfterSpecial(3, [[Note("SCROLLED " .. (before - GetInfo(296)) / GetInfo(212))]], 12)' \
  --drag 500,240,500,360,600
# touch_scroll with a full buffer: lines arriving while the finger is down drop old lines and the view keeps its text;
# the scroller set its old position back, so the scrolled-back text slid on by one line per new line (splitscreen)
WORLD_EXTRA='max_output_lines="200"' INI_EXTRA="[display]
touch_scroll=on" session 12 --offline --exec '\\\for i = 1, 300 do Note("line " .. i) end' \
  --exec '\\\DoAfterSpecial(0.3, "before = GetInfo(296)", 12); DoAfterSpecial(1.5, [[for i = 1, 50 do Note("more " .. i) end]], 12); DoAfterSpecial(3, [[Note("HELD " .. (before - GetInfo(296)) / GetInfo(212))]], 12)' \
  --drag 500,250,500,370,2000,0,900
# (28 Dec) the finger moves 1.5-3.5 s and rests until 4.4 s; HELD reads at 4 s, 0.5 s after its last move and 0.4 s
# before it lets go. It read 0.1 s before the last move: on a busy machine the moves came late and the check failed.
# GetCommandList: the input bar's history, newest first; DoCommand("RepeatLastCommand") sends the newest again (the
# world alias "wal" shows it) and leaves the input bar alone
session 13 --offline --copy-key --type "wal one" --type "wal two" \
  --exec '\\\local t = GetCommandList(0); Note("CMDLIST " .. table.concat(t, "|") .. " " .. #GetCommandList(1)); SetCommand("keep"); Note("REPEAT " .. DoCommand("RepeatLastCommand")); DoAfterSpecial(0.5, [[Note("INPUT " .. GetCommand())]], 12)'
# touch_scroll on a spot that drags and takes the wheel (the splitscreen's bar): held 0.7 s, the finger drags it;
# a swipe scrolls it and never presses it
INI_EXTRA="[display]
touch_scroll=on" session 14 --offline --drag 430,110,430,150,600,700 --drag 430,110,430,150,600
# a trackpad swipe on a miniwindow that takes the wheel: 6 steps of -40 (2 notches back), sideways steps (y 0),
# momentum after the fingers lift and a small step the other way; then a mouse notch (+120). It gets 2 back, 1 forward
# (3 Jan: every step was a call, sideways ones forward: the mapper's continent zoomed out, then straight back in)
session 24 --offline --wheel "430,130,-40:0:b/-40:0:u/0:30:u/-40:0:u/-40:0:u/0:30:u/-40:0:u/-40:0:u/0:0:e/-40:0:m/-40:0:m/20:0:m/15:0:b/0:0:e/120"
# following new text, a scroll nobody made by hand does not pause: a plugin's scroll bar let go at the bottom set a
# position a line short while lines came in fast, and the splitscreen opened (0.18.5, phone). New lines still follow.
session 16 --offline --exec '\\\for i = 1, 300 do Note("line " .. i) end' \
  --exec '\\\DoAfterSpecial(1, [[SetScroll(GetInfo(296) - 2 * GetInfo(212), true) for i = 1, 30 do Note("fast " .. i) end]], 12); DoAfterSpecial(2, [[Note("LOCKED " .. tostring(GetInfo(114)) .. " " .. tostring(GetInfo(296) >= (GetInfo(224) - 1) * GetInfo(212) - (GetInfo(293) - GetInfo(291))))]], 12)'
# the end as a clip (0.18.6, user): let go of a drag that moved the output near the end, it goes to the end and follows
# again. Near = the last kClipPx (32 px) of a scroll bar (0.18.7: 0.18.6 had 2 lines, a fraction of a pixel of the thumb):
# 6 lines in 300 snaps, 100 does not. A tap that moved nothing (a keypad button while reading back) never snaps. The
# script's scroll while the button is down stands in for a scroll bar's drag. stdout, not Note: a note is one more line
session 17 --offline --exec '\\\for i = 1, 300 do Note("line " .. i) end function say(w) io.stdout:write(w, " ", tostring(GetInfo(114)), "\n") io.stdout:flush() end function back(n) SetScroll(-1, true) Pause(true) SetScroll(GetInfo(296) - n * GetInfo(212), true) end' \
  --exec '\\\DoAfterSpecial(0.8, "back(6)", 12); DoAfterSpecial(1.45, [[say("SNAPNEAR")]], 12); DoAfterSpecial(1.9, "back(100)", 12); DoAfterSpecial(2.45, [[say("SNAPFAR")]], 12); DoAfterSpecial(2.5, "back(2)", 12); DoAfterSpecial(3.2, [[say("SNAPTAP")]], 12)' \
  --drag 300,200,301,200,600 --drag 300,200,301,200,600 --click 300,200
# the scroll bar dragged to the end with wrapped lines is at the end (not paused): Qt's range counts more lines than
# there are and puts the scroll bar back where the last line is at the bottom, short of the maximum (the splitscreen
# stayed open). A small window, as a phone, and without aard_GMCP_handler: with either the old code got there anyway
PLUGINS="$PWD/tests/plugins/Test_Probe.XML" SIZE=600x400 session 15 --offline --exec '\\\for i = 1, 600 do Note(string.rep("word ", 40) .. i) end; SetScroll(0, true); DoAfterSpecial(2.5, [[Note("ENDPAUSED " .. tostring(GetInfo(114)))]], 12)' \
  --drag 590,35,590,900,600
# (results to stdout with say(): DeleteOutput at the end empties the output, which is printed at quit)
# MUSHclient functions added in 0.19.0: wildcards and item getters, the plugin-option getters, the command queue and the
# send variants, line deletion, NoteHr, the note colour and logging properties, Hash (SHA-0), MtRand, StripANSI, ...
session 18 \
  --exec '\\\function say(...) local t = {} for i = 1, select("#", ...) do t[i] = tostring((select(i, ...))) end io.stdout:write(table.concat(t, " "), "\n") io.stdout:flush() end' \
  --exec '\\\AddTriggerEx("wt1", "^WILD (\\w+) (?<two>\\w+)$", "", 33, -1, 0, "", "", 0, 100) Simulate("WILD alpha beta\n") AddAlias("wa1", "wa *", "", 1, "") Execute("wa xyz") say("WILDCARD", GetTriggerWildcard("wt1", "1"), GetTriggerWildcard("wt1", "two"), "[" .. GetTriggerWildcard("wt1", "9") .. "]", GetTriggerWildcard("nope", "1"), GetAliasWildcard("wa1", "1"))' \
  --exec '\\\local r, m, s, f, c, w, snd, sc = GetTrigger("wt1") local ar, am, as, ap, af = GetAlias("wa1") AddTimer("tm1", 0, 1, 30, "x", 5, "") local tr, th, tm, ts, tx, tf = GetTimer("tm1") say("GETITEMS", r, f, c, w, m == "^WILD (\\w+) (?<two>\\w+)$", ar, am, af, tr, th, tm, ts, tx, tf, GetTrigger("nope") == error_code.eTriggerNotFound, GetTimer("nope") == error_code.eTimerNotFound)' \
  --exec '\\\local P = "aaaaaaaaaaaaaaaaaaaaaaaa" say("PLUGINOPT", GetPluginTriggerOption(P, "cutgag", "omit_from_output"), GetPluginAliasOption(P, "npal", "send_to"), GetPluginTimerOption(P, "tick", "second"), GetPluginTimerInfo(P, "tick", 3), GetPluginVariableList(P).count ~= nil, GetPluginVariableList("") .wv, GetPluginTriggerOption("nope", "x", "y"), select("#", GetPluginVariableList("nope")))' \
  --exec '\\\SetSpeedWalkDelay(300) Queue("d1") Queue("d2") say("DISCARD", DiscardQueue(), GetQueue())' \
  --exec '\\\Queue("q1") Queue("q2", false) Send("s3") say("QUEUE", GetSpeedWalkDelay(), table.concat(GetQueue(), ",")) SendImmediate("imm1") DoAfterSpecial(1.5, [[say("QUEUEDONE", GetQueue()) SetSpeedWalkDelay(0) Queue("q0") SendPush("pushed") SendSpecial("special", false, false, false, true) say("PUSH", table.concat(GetCommandList(2), ","))]], 12)' \
  --exec '\\\Simulate("recent one\nrecent two\n") say("RECENT", (GetRecentLines(2):gsub("\n", "|")))' \
  --exec '\\\Note("keep me") Note("del one") Note("del two") local n, r = GetLinesInBufferCount(), GetInfo(224) DeleteLines(2) local found = false for i = 1, GetLinesInBufferCount() do if GetLineInfo(i, 1) == "del one" then found = true end end say("DELLINES", n - GetLinesInBufferCount(), r - GetInfo(224), found)' \
  --exec '\\\Tell("before rule") NoteHr() Note("after rule") local at for i = 1, GetLinesInBufferCount() do if GetLineInfo(i, 1) == "before rule" then at = i end end say("NOTEHR", at and GetLineInfo(at + 1, 1) == "", at and GetLineInfo(at + 1, 4), at and GetLineInfo(at + 2, 1))' \
  --exec '\\\say("HASH", Hash("This Mud is running on the Dawn Codebase")) MtSrand(4357) local a = MtRand() MtSrand(4357) local b = MtRand() MtSrand({1, 2, 3}) local c = MtRand() say("MT", a == b, a >= 0 and a < 1, c ~= a, c >= 0 and c < 1)' \
  --exec '\\\say("STRIP", StripANSI("\27[1;31mred\27[0m plain"), "ERRDESC", ErrorDesc(0), ErrorDesc(12345), ErrorDesc(30005) == error_desc[30005])' \
  --exec '\\\say("ADJUST", AdjustColour(0, 1), AdjustColour(255, 9), AdjustColour(0x808080, 2) > 0x808080, AdjustColour(0x808080, 3) < 0x808080, AdjustColour(0x0000FF, 4) ~= 0x0000FF)' \
  --exec '\\\local x = ExportXML(0, "wt1") DeleteTrigger("wt1") local n = ImportXML(x) say("EXPORT", x:find("<triggers>", 1, true) ~= nil, n, IsTrigger("wt1"), ExportXML(4, "WV"):find("from the world file", 1, true) ~= nil, ExportXML(0, "nope") == "", ExportXML(9, "x") == "")' \
  --exec '\\\SetNoteColour(3) local a, b, c = GetNoteColour(), GetNoteColourFore() == GetCustomColourText(3), GetNoteColourBack() SetNoteColourBack(255) NoteStyle(3) say("NOTECOLOUR", a, b, c, GetNoteColour(), GetNoteColourBack(), GetNoteStyle())' \
  --exec '\\\SetNormalColour(2, 0x112233) SetBoldColour(2, 0x445566) SetCustomColourText(1, 123) SetCustomColourBackground(1, 456) say("PALETTE", GetNormalColour(2), GetBoldColour(2), GetCustomColourText(1), GetCustomColourBackground(1))' \
  --exec '\\\local a = GetLogInput() SetLogInput(false) local b = GetLogInput() SetLogInput() local m0, r0 = GetMapping(), GetRemoveMapReverses() SetMapping() SetRemoveMapReverses(0) say("PROPS", a, b, GetLogInput(), GetLogNotes(), GetLogOutput(), m0, r0, GetMapping(), GetRemoveMapReverses())' \
  --exec '\\\DeleteOutput() say("DELOUT", GetLinesInBufferCount()) Note("AFTER DELOUT")'
# Array* and Database* (0.20.0), as MUSHclient (Fiendish's methods_arrays.cpp / methods_database.cpp)
session 19 --offline \
  --exec '\\\function say(...) local t = {} for i = 1, select("#", ...) do t[i] = tostring((select(i, ...))) end io.stdout:write(table.concat(t, " "), "\n") io.stdout:flush() end' \
  --exec '\\\local e = error_code say("ARR1", ArrayCreate("a"), ArrayCreate("a") == e.eArrayAlreadyExists, ArrayImport("a", "nick,blah,helen,aaaa", ","), ArraySet("a", "c", "c-value"), ArraySet("a", "c", "x") == e.eSetReplacingExistingValue, ArrayGet("a", "c"), ArrayGet("a", "nope"), ArrayGet("nope", "c"))' \
  --exec '\\\local k, v = "k,has \\ in", " with,fish,and\\,chips " ArraySet("a", k, v) local x = ArrayExport("a", ",") ArrayCreate("b") say("ARR2", ArrayImport("b", x, ","), ArrayGet("b", k) == v, ArrayExport("b", ",") == x, ArrayGetFirstKey("a"), ArrayGetLastKey("a"), ArrayCount(), ArraySize("a"), ArrayKeyExists("a", "helen"), ArrayKeyExists("a", "jack"))' \
  --exec '\\\local e = error_code say("ARR3", ArrayDeleteKey("a", "nick"), ArrayDeleteKey("a", "nick") == e.eKeyDoesNotExist, table.concat(ArrayListKeys("a"), "|"), ArrayList("a").helen, #ArrayListValues("a"), ArrayImport("a", "x,y,z") == e.eArrayNotEvenNumberOfValues, ArrayExport("a", "\\") == e.eBadDelimiter, ArrayExport("zz") == e.eArrayDoesNotExist, ArrayImport("a", {t1 = "v1", t2 = 5}), ArrayGet("a", "t2"), ArrayImport("a", {t1 = "again"}) == e.eImportedWithDuplicates)' \
  --exec '\\\say("ARR4", ArrayClear("a"), ArraySize("a"), ArrayExport("a") == "", ArrayListKeys("a"), ArrayDelete("a"), ArrayExists("a"), table.concat(ArrayListAll(), ","), select("#", ArrayList("a")))' \
  --exec '\\\say("DB1", DatabaseOpen("db", ":memory:"), DatabaseOpen("db", ":memory:"), DatabaseOpen("db", "other.db"), DatabaseExec("db", "create table t (id integer primary key, name text, score real, n); insert into t (name, score) values (\"a\", 1.5), (\"b\", 2)"), DatabaseChanges("db"), DatabaseTotalChanges("db"), DatabaseLastInsertRowid("db"), DatabaseExec("db", "not sql"), DatabaseError("db"):find("syntax error") ~= nil)' \
  --exec '\\\say("DB2", DatabasePrepare("db", "select id, name, score, n from t order by id"), DatabasePrepare("db", "select 1"), DatabaseColumns("db"), table.concat(DatabaseColumnNames("db"), ","), DatabaseColumnName("db", 2), DatabaseColumnValue("db", 1), DatabaseColumnType("db", 1), DatabaseStep("db"), DatabaseColumnValue("db", 1), DatabaseColumnValue("db", 2), DatabaseColumnValue("db", 3), DatabaseColumnValue("db", 4), DatabaseColumnText("db", 3), DatabaseColumnType("db", 3), DatabaseColumnType("db", 4), DatabaseColumnType("db", 9), DatabaseColumnValues("db")[2], DatabaseError("db"))' \
  --exec '\\\say("DB3", DatabaseStep("db"), DatabaseStep("db"), DatabaseError("db"), DatabaseInfo("db", 1), DatabaseInfo("db", 2), DatabaseInfo("db", 3), DatabaseInfo("db", 4), DatabaseReset("db"), DatabaseFinalize("db"), DatabaseFinalize("db"), DatabaseGetField("db", "select count(*) from t"), DatabaseGetField("db", "select name from t where id = 2"), table.concat(DatabaseList(), ","), DatabaseClose("db"), DatabaseClose("db"), DatabaseError("db"), DatabaseList())'
# [sound] player= (View > Sound Output's paplay choice, Linux PCs where Qt plays silently): each sound is a run of that
# program with paplay's arguments. A stand-in records them and plays for 2 s; StopSound ends it (after 1 s: starting
# a program can take more than 0.3 s on macOS).
printf '#!/bin/sh\necho "$@" >> "%s/played.txt"\nsleep 2\n' "$T" > "$T/fakeplay.sh"; chmod +x "$T/fakeplay.sh"
# (session 9's Sound Output pick is in window.ini, which wins over murmur.ini: gone first)
sed -i.bak '/^output=/d; /^player=/d' "$T/window.ini" && rm -f "$T/window.ini.bak"
INI_EXTRA="player=$T/fakeplay.sh" session 20 --offline --menu "View>Sound Output>fakeplay.sh" \
  --exec '\\\PlaySound(0, "1beep.wav", false, -20, 0) DoAfterSpecial(1, [[local s = GetSoundStatus(1) StopSound(1) print("PLAYER", s, GetSoundStatus(1))]], 12)'
# afplay (macOS's own player) takes -v on a plain scale: -20 dB = 0.100 (a stand-in named afplay records it)
cp "$T/fakeplay.sh" "$T/afplay"
sed -i.bak '/^output=/d; /^player=/d' "$T/window.ini" && rm -f "$T/window.ini.bak"
INI_EXTRA="player=$T/afplay" session 23 --offline --exec '\\\PlaySound(0, "1beep.wav", false, -20, 0)'
# the package's floating input bar sets the input bar's height to 0: it must keep the focus and get the keys
# (as a player who saw the package's one-time Welcome box: it would hold the keys)
mkdir -p "$T/state" && printf '<muclient><variables><variable name="showGreeting3">0</variable></variables></muclient>\n' > "$T/state/$WORLD_ID-9f796334ab9ed476ef44f1dc-state.xml"
session 21 --offline --keys zq --exec '\\\SetCommandWindowHeight(0) DoAfterSpecial(2.2, [[Note("FLOATKEYS " .. GetCommandCursorLine() .. " " .. GetCommand() .. " " .. tostring(tonumber(GetPluginVariable("aaaaaaaaaaaaaaaaaaaaaaaa", "cmd_changed")) > 0) .. " " .. tostring(tonumber(GetPluginVariable("aaaaaaaaaaaaaaaaaaaaaaaa", "sel_changed")) > 0))]], 12)'
# the world file's ANSI colours (<colours><ansi>; not <printing><ansi>), then SetNormalColour saved back into it;
# variable names ignore case (a world file's Bag2 is @bag2, as MUSHclient)
MCL_EXTRA='<colours><ansi><normal><colour seq="2" rgb="#102030" /></normal><bold><colour seq="2" rgb="lime" /></bold></ansi><custom><colour seq="1" text="red" back="blue" /></custom></colours><printing><ansi><normal><colour seq="3" rgb="white" /></normal></ansi></printing><variables><variable name="Bag2">123456</variable></variables><aliases><alias match="qhtest" enabled="y" expand_variables="y" send_to="2"><send>QH @bag2</send></alias></aliases>' \
  session 22 --offline --exec '\\\Note("ANSI " .. GetNormalColour(2) .. " " .. GetBoldColour(2) .. " " .. GetNormalColour(3) .. " " .. GetCustomColourText(1)) SetNormalColour(4, 0xFF0000)' \
  --exec qhtest --exec '\\\SetVariable("MiXed", "m") Note("VARCASE " .. GetVariable("BAG2") .. " " .. GetVariable("mixed") .. " " .. tostring(GetVariableList().mixed) .. " " .. tostring(GetVariableList().MiXed))'
cp "$T/test.mcl" "$T/saved22.mcl"
# the plugin test (--check; the Plugins window's Test button): New...'s template, and a broken plugin
sed -e 's/@NAME@/HelloX/g' -e 's/@COMMAND@/hx/g' -e 's/@ID@/dddddddddddddddddddddddd/' \
    -e 's/@PURPOSE@/Says hello/g' -e 's/@DATE@/2026-12-18 12:00:00/' src/templates/plugin.xml > "$T/HelloX.xml"
(cd "$T" && MURMUR_STDOUT=1 QT_QPA_PLATFORM=offscreen "$APP" --check HelloX.xml --exec "hx help" > check1.out 2>/dev/null; echo "EXIT $?" >> check1.out)
(cd "$T" && QT_QPA_PLATFORM=offscreen "$APP" --check "$OLDPWD/tests/plugins/test_broken.xml" > check2.out 2>/dev/null; echo "EXIT $?" >> check2.out)
# Check for Updates against a local clone one commit behind (no network; --check-updates never pulls)
git clone -q "$PWD" "$T/clone" && git -C "$T/clone" reset -q --hard HEAD~1
(cd "$T" && MURMUR_SOURCE_DIR="$T/clone" QT_QPA_PLATFORM=offscreen MURMUR_MUTE=1 "$APP" --offline --quit-after 4 --check-updates > updates.out 2>&1)

echo "----- session 1 window"; grep -v "^x\{100\}" "$T/client1.out"
echo "----- session 1, fake MUD received"; cat "$T/mud1.json"
echo "----- checks"
fail=0
V=$(sed -n 's/^project(Murmur VERSION \([0-9.]*\).*/\1/p' CMakeLists.txt)
check() { if eval "$2"; then echo "PASS  $1"; else echo "FAIL  $1"; fail=1; fi; }
has() { grep -qF -- "$1" "$T/client1.out"; }
mud() { grep -qF -- "$1" "$T/mud1.json"; }
# phase 0
check "--version prints the CMakeLists.txt version" '[ -n "$V" ] && [ "$("$APP" --version)" = "Murmur $V" ]'
check "ANSI stripped, text shown"          'has "Welcome to the fake MUD"'
check "wildcard trigger + send_to script"  'has "PROBE trigger [to the]"'
check "client said DO GMCP"                'mud "[253, 201]"'
check "Core.Hello from the real handler"   'mud "Core.Hello"'
check "Core.Supports.Set sent"             'mud "Core.Supports.Set"'
check "GMCP stored, gmcp() via CallPlugin" 'has "ROOM=Test Room"'
check "SetTrace() on, GetTrace"            'has "TRACEON true" && has "TRACEOFF false"'
check "trace: unlabelled alias by pattern"  'has "TRACE: Plugin \"TestProbe\": Matched alias \"probe target\""'
check "trace: labelled alias by name"       'has "TRACE: Plugin \"TestProbe\": Matched alias Probe_Menu_Item"'
check "trace: unlabelled trigger by pattern" 'has "TRACE: Plugin \"TestProbe\": Matched trigger \"Welcome * fake MUD\""'
check "TraceOut from the command line"      'has "TRACE: by hand"'
check "SetTrace(0) stops it"                '[ "$(grep -c "Matched alias \"probe target\"" "$T/client1.out")" = 1 ]'
check "BroadcastPlugin reached probe"      'has "PROBE broadcast 1 room.info from GMCP_handler"'
check "alias + SetVariable + ColourNote"   'has "GMCPDebug: simple"'
check "gmcpdebug shows next GMCP"          'has "Received GMCP: char.vitals"'
check "CallPlugin multiple returns"        'has "CALL 0 hi! 42 nil true"'
check "CallPlugin unknown plugin"          'has "NOPLUGIN 30034"'
check "sendgmcp alias -> GMCP packet"      'mud "\"request char\""'
check "command stack + ;; literal"         'mud "\"look\", \"say a;b\""'
# phase 1
check "MCCP: client said DO 86"            'mud "[253, 86]"'
check "MCCP: 40 kB compressed line whole"  'awk "length(\$0) == 40000 && /^x+\$/" "$T/client1.out" | grep -q .'
check "auto-login: name, then password"    'mud "\"lines\": [\"tester\", \"s3cret;x\""'
check "auto-login: password not shown"     '! has "s3cret"'
check "omit_from_output removed the line"  '! has "SECRET LINE"'
check "omitting trigger still ran"         'has "PROBE omitted the secret"'
check "<timer> fired"                      'has "PROBE tick"'
check "DoAfterSpecial fired"               'has "PROBE doafter"'
check "AddTimer takes 0.01 s"              'has "PROBE short timer"'
check "AddTriggerEx one-shot: first only"  'has "PROBE dyn one" && ! has "PROBE dyn two"'
check "EnableTriggerGroup"                 'has "PROBE group enabled 1" && has "PROBE group trigger"'
check "unlabelled triggers get names"      'has "PROBE unlabelled triggers 8 enabled by name 8"'
check "utils.split"                        'has "PROBE split a|b|c"'
check "Hyperlink text shown"               'has "[click me]"'
check "state imported from MUSHclient"     'has "PROBE count=1 imported=yes"'
check "SetVariable ignores extra arguments" '! grep -q "table: 0x" "$T"/client/state/*aaaaaaaaaaaaaaaaaaaaaaaa* 2>/dev/null && ! grep -q "table: 0x" "$T"/state/*aaaaaaaaaaaaaaaaaaaaaaaa*'
check "state saved, back next session"     'grep -qF "PROBE count=2 imported=yes" "$T/client2.out"'
check "SIGTERM saves state like a quit"   'c6=$(grep -o "PROBE count=[0-9]*" "$T/client6.out" | cut -d= -f2); c7=$(grep -o "PROBE count=[0-9]*" "$T/client7.out" | cut -d= -f2); [ -n "$c6" ] && [ "$c7" = $((c6 + 1)) ]'
check "Connection Settings port beats the world file" 'grep -qF "Connected to 127.0.0.1" "$T/client5.out" && ! grep -qF "Connection failed" "$T/client5.out"'
check "sqlite3 (lsqlite3) works"          'has "SQLITE 42"'
check "sqlite3: prepare/bind, a Lua SQL function, urows, garbage-collected database" 'has "SQLITE2 12 true"'
check "miniwindow: text drawn"             'has "PROBE text width ok true"'
check "miniwindow: pixel colour"           'has "PROBE pixel blue true"'
check "WindowImageOp fills with an image (r2382 mapper)" 'has "PROBE imageop red true"'
check "wide dashed pen with an end flag, not without (r2382 mapper exits)" 'has "PROBE wide dash 0 30066"'
check "GetWorldID (r2382 mapper)"          'has "PROBE worldid $WORLD_ID"'
check "RestoreAccelerator drops the key (r2382 splitscreen)" 'has "PROBE restore 0 true"'
check "notepads: write, replace, \\r\\n text, length, list, save, colour, close" 'has "NOTEPAD true true true np x 1 x 1 0 1 true 1 nil true false"'
check "alias send to notepad (append) adds a line each" 'has "NPSEND said one|said two|"'
check "a changed notepad does not stop the quit (no save question)" 'grep -q "^NPSEND" "$T/client1.out"'
check "world file alias fires"               'has "WORLDALIAS hi"'
check "F-key macros: send now, replace, insert; MacroF4 unset; GetAliasInfo" 'has "WORLDALIAS fromF2" && has "MACROS [look ] xyINS 30054 wal * WORLDALIAS %1 nil"'
check "PasteCommand replaces the selection, returns it" 'has "PASTE go walk north"'
check "GetCommandLineStarts {1}, GetCommandCursorLine 0 or 1 (one-line input bar)" 'has "CMDLINES 1 true"'
check "enable_aliases 0: aliases do not fire, the command goes to the game" 'mud "\"wal off\"" && ! has "WORLDALIAS off"'
check "named macro look on MUSHclient's key Ctrl+L" 'has "NAMEDMACRO true"'
check "macros kept as they were (named one with its trailing space)" 'grep -qF "<send>look </send></macro></macros>" "$T/saved1.mcl"'
check "world file trigger fires"             'has "WORLDTRIGGER"'
check "world file timer fires"               'has "WORLDTIMER"'
check "world file variable"                  'has "WORLDVAR from the world file"'
check "world file plugin include is not read as an XML include" '! grep -q "NoSuchWorldPlugin" "$T/client1.out"'
check "Base64Encode / Base64Decode (the package's #alias uses it)" 'has "BASE64 c3dvcmRmaXNo swordfish 77"'
check "world items saved: the new alias, the variable escaped, as ASCII" 'grep -qF "name=\"cla\"" "$T/saved1.mcl" && grep -qF "a&lt;b &#233; &#128512;" "$T/saved1.mcl"'
check "world items saved: temporary and made-up names left out" '! grep -qF "tmpal" "$T/saved1.mcl" && ! grep -qF "*trigger" "$T/saved1.mcl"'
check "world items saved: attributes Murmur does not use kept, other sections kept" 'grep -qF "custom_colour=\"3\"" "$T/saved1.mcl" && grep -qF "<keypad><key name=\"8\">" "$T/saved1.mcl" && grep -qF "NoSuchWorldPlugin" "$T/saved1.mcl"'
check "world file not written when nothing changed" '[ -f "$T/unchanged2" ]'
check "Configuration: alias test shows the alias and its send, sends nothing" 'has "CONFIGTEST World alias wal -> Output:|WORLDALIAS hi" && ! mud "\"wal hi\""'
check "Configuration: alias test with no match says so" 'has "CONFIGTEST No alias matches"'
check "Plugins window: Lua memory per plugin and in all" 'grep -qE "^PLUGINSTEST Plugins - Lua memory [0-9.]+ (KB|MB) in all\|.*TestProbe=[0-9.]+ (KB|MB)" "$T/client1.out"'
check "Plugins window: Commands lists the aliases as typed, regex ones made readable, menu items left out" 'grep -qF "PLUGINCMDS TestProbe: 5 command(s)||[no group]|  npal *|  probe multi|  probe opt [<number>]   (regex)|  probe target||[probe_modes]|  probe mode [on|off|help|?]   (regex)|" "$T/client1.out"'
check "Configuration: trigger test runs the line through the triggers" 'has "CONFIG TRIGGER FIRED TEST"'
check "DoCommand opens the Configuration window" 'has "CONFIGCMD 0 0 0 30054"'
check "Configure > Variables: lists the world's variables, a new one saved (name in lower case) into the world file" 'has "CONFIGTEST cfgv = hello there|wv = from the world file" && grep -qF "<variable name=\"cfgv\">hello there</variable>" "$T/saved1.mcl"'
check "Check for Updates names the version, lists the new commit and pulls nothing" 'grep -qF "UPDATES You have Murmur $V. 1 update on GitHub:||$(git log -1 --format="%h %s" --abbrev=7)" "$T/updates.out" && [ "$(git -C "$T/clone" rev-parse HEAD)" = "$(git rev-parse HEAD~1)" ]'
check "login name change: GetInfo(3), saved into <world>, password untouched" 'has "LOGINNAME renamed" && grep -qF "player=\"renamed\"" "$T/saved1.mcl" && grep -qF "password=\"czNjcmV0O3g=\"" "$T/saved1.mcl"'
check "a <world> attribute it did not have is added (keypad_enable)" 'grep -qF "keypad_enable=\"y\"" "$T/saved1.mcl" && grep -c "<world" "$T/saved1.mcl" | grep -qx 1'
check "AddAlias from the command line fires" 'mud "\"cla sent\"" && ! mud "\"cla\""'
check "world file keypad keys are accelerators, Restore gives them back" 'grep "^KEYPAD" "$T/client1.out" | grep -F "numpad8 = north" | grep -F "ctrl+add = down" | grep -vF "numpad1" | grep -qF " true"'
check "miniwindow: click -> down, up"      'has "PROBE hotspot down hs" && has "PROBE hotspot up hs left=true"'
check "cue file: the input bar's place on the screen (the phone opens its keyboard on a tap there)" \
  'grep -qE "^\{\"input\":\[[0-9]+,[0-9]+,[1-9][0-9]*,[1-9][0-9]*\]\}$" "$T/cues1.txt"'
check "touch_scroll on the output: a slow 120 px drag scrolls a few lines (was 120: one per pixel)" \
  'n=$(grep -a "^SCROLLED " "$T/client11.out" | cut -d" " -f2); [ -n "$n" ] && [ "${n%.*}" -ge 3 ] && [ "${n%.*}" -le 15 ]'
check "GetCommandList: history newest first; RepeatLastCommand sends the last again, input bar kept" \
  'grep -qxF "CMDLIST wal two|wal one 1" "$T/client13.out" && grep -qxF "REPEAT 0" "$T/client13.out" && [ "$(grep -c "^WORLDALIAS two" "$T/client13.out")" = 2 ] && grep -qxF "INPUT keep" "$T/client13.out"'
check "touch_scroll: a held finger drags a spot that also scrolls (splitscreen bar), a swipe scrolls it" \
  '[ "$(grep -c "^PROBE hotspot down dw" "$T/client14.out")" = 1 ] && grep -q "^PROBE drag dw" "$T/client14.out" && grep -q "^PROBE hotspot up dw" "$T/client14.out" && grep -q "^PROBE wheel" "$T/client14.out"'
check "trackpad on a miniwindow: small steps add up to notches (120), sideways steps and momentum do not count" \
  '[ "$(grep -c "^PROBE wheel back=true" "$T/client24.out")" = 2 ] && [ "$(grep -c "^PROBE wheel back=false" "$T/client24.out")" = 1 ]'
check "following new text, a scroll not made by hand does not pause (the splitscreen stays shut), new lines follow" 'grep -qxF "LOCKED false true" "$T/client16.out"'
check "the end as a clip: a drag let go in the scroll bar's last 32 px goes to the end; further back stays; a tap never snaps" 'grep -qxF "SNAPNEAR false" "$T/client17.out" && grep -qxF "SNAPFAR true" "$T/client17.out" && grep -qxF "SNAPTAP true" "$T/client17.out"'
s18() { grep -qxF -- "$1" "$T/client18.out"; }
check "GetTriggerWildcard / GetAliasWildcard: by number and name, '' when missing, nil for no item" 's18 "WILDCARD alpha beta [] nil xyz"'
check "GetTrigger / GetAlias / GetTimer: code and fields" 's18 "GETITEMS 0 33 -1 0 true 0 wa * 1 0 0 1 30 x 5 true true"'
check "GetPlugin{Trigger,Alias,Timer}Option, GetPluginTimerInfo, GetPluginVariableList" 's18 "PLUGINOPT 1 5 1 1 true from the world file nil 0"'
check "DiscardQueue empties the queue (nothing sent)" 's18 "DISCARD 2 nil" && ! grep -q "\"d[12]\"" "$T/mud18.json"'
check "Queue + speed walk delay: queued, Send waits behind it, SendImmediate jumps it" 's18 "QUEUE 300 q1,q2,s3" && s18 "QUEUEDONE nil" && python3 -I -c "import json,sys; l=json.load(open(sys.argv[1]))[\"lines\"]; i=[l.index(x) for x in [\"imm1\",\"q1\",\"q2\",\"s3\",\"q0\",\"pushed\",\"special\"]]; sys.exit(i!=sorted(i))" "$T/mud18.json"'
check "SendPush / SendSpecial(history) go into the command history" 's18 "PUSH special,pushed"'
check "GetRecentLines: the last MUD lines" 's18 "RECENT recent one|recent two"'
check "DeleteLines: the newest lines go, from the list and the screen" 's18 "DELLINES 2 2 false"'
check "NoteHr: a line of its own between the notes" 's18 "NOTEHR true true after rule"'
check "Hash is MUSHclient's SHA-0 (its help example)" 's18 "HASH c6a948fc8e81baa172a15aa534409b7654861a33"'
check "MtSrand / MtRand: same seed, same number; table seeds" 's18 "MT true true true true"'
check "StripANSI, ErrorDesc" 's18 "STRIP red plain ERRDESC No error 12345 true"'
check "AdjustColour: invert, unknown method, lighter, darker, less colour" 's18 "ADJUST 16777215 255 true true true"'
check "ExportXML round trip through ImportXML; variable; nothing for unknown" 's18 "EXPORT true 1 0 true true true"'
check "SetNoteColour (custom), SetNoteColourBack (RGB), NoteStyle / GetNoteStyle" 's18 "NOTECOLOUR 3 true 0 -1 255 3"'
check "SetNormalColour / SetBoldColour / SetCustomColour{Text,Background}" 's18 "PALETTE 1122867 4478310 123 456"'
check "Get/SetLog{Input,Notes,Output}, Get/SetMapping, Get/SetRemoveMapReverses" 's18 "PROPS false false true false true false true true false"'
check "DeleteOutput: no question, output and line list empty" 's18 "DELOUT 0" && s18 "AFTER DELOUT" && ! grep -qxF "keep me" "$T/client18.out"'
s19() { grep -qxF -- "$1" "$T/client19.out"; }
check "ArrayCreate / ArrayImport / ArraySet / ArrayGet, codes as MUSHclient" 's19 "ARR1 0 true 0 0 true x nil nil"'
check "ArrayExport escapes the delimiter and backslash; ArrayImport takes it back; first/last key; counts" 's19 "ARR2 0 true true c nick 2 4 true false"'
check "ArrayDeleteKey, ArrayListKeys/Values, ArrayList, bad imports and delimiters, table import" 's19 "ARR3 0 true c|helen|k,has \\ in aaaa 3 true true true 0 5 true"'
check "ArrayClear / ArrayDelete / ArrayExists / ArrayListAll" 's19 "ARR4 0 0 true nil 0 false b 0"'
check "DatabaseOpen (same name twice, other file), DatabaseExec, changes, last rowid, errors" 's19 "DB1 0 0 -6 0 2 2 2 1 true"'
check "DatabasePrepare / Step / column names, values, text and types" 's19 "DB2 0 -3 4 id,name,score,n name nil -5 100 1 a 1.5 nil 1.5 2 5 -7 a row ready"'
check "Database step to the end, DatabaseInfo, Reset/Finalize, GetField, List, Close" 's19 "DB3 100 101 finished :memory: true false 4 0 0 -4 2 b db 0 -1 database id not found nil"'
check "scroll bar dragged to the end with wrapped lines: at the end, not paused" 'grep -qxF "ENDPAUSED false" "$T/client15.out"'
check "touch_scroll: new lines while the finger is down (full buffer) do not move the scrolled-back text" \
  'n=$(grep -a "^HELD " "$T/client12.out" | cut -d" " -f2); [ -n "$n" ] && [ "${n%.*}" -ge 50 ] && [ "${n%.*}" -le 70 ]'
check "touch_scroll: a tap on a wheel spot still clicks (also after a 15 px slide), a drag scrolls without a press, a near miss hits, a same-size copy does not take the tap" \
  '[ "$(grep -c "PROBE hotspot down hs" "$T/client8.out")" = 2 ] && grep -qF "PROBE hotspot up hs left=true" "$T/client8.out" && grep -qF "PROBE wheel back=false" "$T/client8.out" && grep -qF "PROBE wheel back=true" "$T/client8.out" && [ "$(grep -c "PROBE hotspot down btn" "$T/client8.out")" = 1 ] && grep -qF "PROBE hotspot up btn" "$T/client8.out" && grep -qF "PROBE hotspot down sd" "$T/client8.out" && ! grep -qF "PROBE hotspot down sd2" "$T/client8.out"'
if [ -n "$TWX" ]; then
  check "TextWindowX window via PPI"         'has "TWX true true"'
  check "TextWindowX title-bar drag moves it" 'grep -qE "DRAGGED 2[6-9][0-9] 1[89][0-9]" "$T/client1.out"'
else
  echo "SKIP  TextWindowX checks (TextWindowX.xml not installed)"
fi
check "rex.new: same pattern shared, flags kept apart, a collected copy leaves the others working" 'has "REXSHARED true true true true"'
check "MUSHclient bit + utils extras"      'has "LIBS true 5 900150983CD24FB0D6963F7D28E17F72"'
check "trigger script gets the style runs" 'has "PROBE styles 2 green true"'
check "send_to 14 gets TriggerStyleRuns"   'has "PROBE TSR 2 two"'
check "skipped plugins stay quiet"         '! has "Please download and install" && ! has "is skipped" && ! has "Please make sure it can be enabled"'
check "Simulate drops \\r (chat echo blanks)" 'has "PROBE CR dropped"'
check "log lines get the time (lg)"        'has "LOGTIME true"'
check "log_notes off unless the world file says, as MUSHclient" 'grep -qx "LOGNOTESDEFAULT.0" "$T/client1.out"'
check "auto_log_file_name: opened on connect (%N, %Y), world name header, login typed, output" 'grep -qx "Test - .*[AP]M" "$T/autolog3.txt" && grep -qx -- "-*-" "$T/autolog3.txt" && grep -qx "tester" "$T/autolog3.txt" && grep -qx "fill 5100" "$T/autolog3.txt"'
check "agrees to Aardwolf option 102 (DO 102)" 'mud "[253, 102]"'
check "terminal type: WILL TTYPE"           'mud "[251, 24]"'
check "terminal type answers as MUSHclient" 'mud "\"ttype\": [\"MUSHclient" && mud "\"ANSI\", \"MTTS 269\"]"'
check "102 messages reach OnPluginTelnetOption" 'has "PROBE 102 2 bytes: 100,3"'
check "OnPluginScreendraw: line once, with styles" 'has "PROBE screendraw 1 SCREENDRAW CHECK 1"'
check "DINV cmd: mkdir, xcopy, rename, rmdir"   'has "PROBE cmd true true true true data true true"'
check "unmatched optional group is \"\" in wildcards (BidX bx)" 'has "PROBE opt []"'
check "multi-line alias send: each line a command" 'has "PROBE multi-line execute reached the alias"'
check "OnPluginSend can refuse a line"            '! mud "blockme"'
check "OnPluginSent hears each sent line"         'has "PROBE sent look"'
check "sends from inside OnPluginSent are dropped" '! mud "fromsent"'
check "OnPluginCommandEntered rewrites a typed line" 'mud "\"rewritten\"" && ! mud "rewriteme"'
check "os.clock is wall time (as on Windows)"   'has "OSCLOCK true"'
check "GetInfo(224) counts display rows (aard_layout scroll bar)" 'grep -q "^ROWS [2-9]" "$T/client1.out"'
check "a note inside an omitted line stays on screen" 'has "CUTGAG 1 1"'
check "right click on the text: Murmur's menu with the plugins' menu aliases" 'grep -qE "^OUTPUTMENU \\^?Copy\\|\\^?Copy as HTML\\|.*Probe Menu Item\\|Select All\\|-\\|Find\\.\\.\\.\\|Find Next\\|-\\|Font\\.\\.\\.\\|Bigger Text\\|Smaller Text\\|-\\|Plugins\\.\\.\\.$" "$T/client1.out"'
check "a menu alias runs as name:pluginid"  'has "PROBE menu alias ran"'
check "Copy With Colour (Aardwolf package) copies colour codes" 'has "COLCOPY @x196REDWORD@w"'
check "OnPluginCommandEntered \\r drops it"          '! mud "swallowme"'
check "utils.hash is SHA-0 (as MUSHclient; DINV)" 'has "PROBE hash 0164b8a914cd2a5e74c4f7ff082c4d97f1edf880 f96cea198ad1dd5617ac084a3d92c6107708c0ef"'
check "Get...Option on/off values are 1/0 (as MUSHclient)" 'has "PROBE option 1 "'
check "script wildcards escaped (\\ and \")" 'has "PROBE quote [he said \"hi\" \\{ x]"'
check "two sounds at once get two buffers"    'has "SOUNDS 1 1"'
check "sound cues: play (relative to the client folder) and stop with the time, one JSON line each" 'grep -qxE "\{\"buffer\":1,\"loop\":false,\"pan\":0,\"play\":\"sounds/1beep.wav\",\"time\":\"[0-9]{2}:[0-9]{2}:[0-9]{2}\.[0-9]{3}\",\"volume\":0\}" "$T/cues1.txt" && grep -qxE "\{\"stop\":2,\"time\":\"[0-9:.]{12}\"\}" "$T/cues1.txt"'
check "expand_variables: @name in match and send" 'has "PROBE expanded [Tester echo> ]" && ! has "Tester echo> {end running}"'
check "max_output_lines: default 5000, 200 to 500000, smaller drops the oldest at once, saved" 'grep -qxF "MAXLINES 5000 5000 true 0 250 250" "$T/client3.out" && grep -qF "max_output_lines=\"250\"" "$T/saved3.mcl"'
check "Clear Output Buffer: asks, then empties the output and the line list" 'grep -q "^CONFIRM Are you SURE you want to clear all [0-9]* lines in the output window?" "$T/client3.out" && grep -qx "CLEARED 0" "$T/client3.out" && ! grep -q "Welcome to the fake MUD" "$T/client3.out"'
check "full buffer scrolled back: text stays put" 'grep -qF "FULLSCROLL 50" "$T/client3.out"'
check "plugins.ini: removed, added, turned off" 'grep -qF "PLUGINLIST false true false" "$T/client4.out"'
check "file names in any case: plugin, require, io.open, sound" 'has "CASE CASEMOD true 0"'
check "plugin test: the New... template passes" 'grep -qF "Result: PASS" "$T/check1.out" && grep -qF "EXIT 0" "$T/check1.out"'
check "plugin test: the template's help alias answers" 'grep -qF "hx help    this text" "$T/check1.out"'
check "plugin test: a run-time error fails it" 'grep -qF "attempt to index local" "$T/check2.out" && grep -qF "EXIT 1" "$T/check2.out"'
check "plugin test: a call defined nowhere is named, a local one is not" 'grep -q "defined nowhere.*: Notee$" "$T/check2.out"'
check "plugin test: another plugin it loads is refused and named" 'grep -q "not loaded in a test.*: aard_GMCP_handler.xml$" "$T/check2.out"'
check "plugin test: a faked function is named" 'grep -q "accepts but ignores.*SetCommandWindowWidth" "$T/check2.out"'
check "View > Mouse Pointer: shows it when murmur.ini hides it, saved; window.ini wins next time" 'grep -qxF "MENU View>Mouse Pointer checked=1 hidden=0 status=" "$T/client9.out" && grep -qx "mouse_pointer=on" "$T/pointer9.txt" && grep -qxF "MENU View>Mouse Pointer checked=0 hidden=1 status=" "$T/client10.out" && grep -qx "mouse_pointer=off" "$T/pointer10.txt"'
check "ANSI colours: read from the world file's <colours><ansi> (not <printing>), saved back with SetNormalColour's change" 'grep -qxF "ANSI 3153936 65280 32768 255" "$T/client22.out" && grep -qF "<colour seq=\"2\" rgb=\"#102030\" />" "$T/saved22.mcl" && grep -qF "<colour seq=\"4\" rgb=\"blue\" />" "$T/saved22.mcl" && grep -qF "<colour seq=\"2\" rgb=\"lime\" />" "$T/saved22.mcl" && grep -qF "text=\"red\"" "$T/saved22.mcl" && grep -qF "<printing><ansi><normal><colour seq=\"3\" rgb=\"white\" />" "$T/saved22.mcl"'
check "variable names ignore case: the world file's Bag2 is @bag2 and GetVariable(\"BAG2\"); listed in lower case" 'grep -qxF "QH 123456" "$T/client22.out" && grep -qxF "VARCASE 123456 m m nil" "$T/client22.out"'
check "SetCommandWindowHeight(0) (floating input bar): the input bar keeps the focus, keys still reach it; OnPluginCommandChanged/SelectionChanged fire" 'grep -qE "^FLOATKEYS 1 \S*zq true true$" "$T/client21.out"'
check "Ctrl+C (Cmd+C) with the input bar focused and empty: the input bar leaves it to Edit > Copy (copies the output)" 'grep -qxF "COPYKEY claimed=0" "$T/client13.out"'
check "[sound] player=paplay: PlaySound runs it with paplay's volume (-20 dB = 30419 of 65536) and the file; StopSound ends it" 'grep -qF "PLAYER 1 0" "$T/client20.out" && grep -qE "^--volume=30419 .*/sounds/1beep.wav$" "$T/played.txt"'
check "[sound] player=afplay: PlaySound runs it with -v on afplay's plain scale (-20 dB = 0.100) and the file" 'grep -qE "^-v 0\.100 .*/sounds/1beep.wav$" "$T/played.txt"'
check "View > Sound Output: the paplay choice is offered, says so, its click plays through the player at full volume" 'grep -qE "^MENU View>Sound Output>fakeplay.sh checked=1 .*status=Sound output: fakeplay.sh: the system.s sound \\(when Murmur is silent\\)\\. A click plays there now\\.$" "$T/client20.out" && grep -qE "^--volume=65536 .*murmur-test-click.wav$" "$T/played.txt"'
check "View > Sound Output: the pick plays a click, says so in the output and status bar, saved in window.ini" 'grep -qE "^MENU View>Sound Output>System default checked=1 .*status=Sound output: System default \\(.*\\)\\. A click plays there now\\.$" "$T/client9.out" && grep -qE "^\\[murmur\\] Sound output: System default \\(.*\\)\\. A click plays there now\\.$" "$T/client9.out" && grep -qx "output=" "$T/output9.txt"'
check "View > Sound Output: a saved output that is not there now is named in the menu" 'grep -qF "MENU View>Sound Output>(the picked output is not there" "$T/client10.out"'
check "Plugins > Save Plugin State: says so in the output (the phone shows no status bar) and in the status bar" 'grep -qxF "[murmur] Plugin state saved." "$T/client9.out" && grep -qxF "MENU Plugins>Save Plugin State checked=0 hidden=0 status=Plugin state saved." "$T/client9.out"'
check "no Lua errors"                      '! grep -qi "error" "$T/client1.out" "$T/client2.out"'
exit $fail
