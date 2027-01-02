# Changelog

What changed in Murmur, newest first. Versions are `0.x.y`: a new feature raises `x`, a fix
raises `y`. Each version has a git tag (`v0.6.0`); `Murmur --version` prints the one you have.

## 0.28.1 - 2027-01-03

- Trackpad scrolling on a miniwindow: the small steps are added up to mouse-wheel notches, and sideways
  steps and momentum no longer count. Two fingers on the mapper zoomed a continent out, then the rest of
  the swipe zoomed it straight back in.

## 0.28.0 - 2027-01-03

- macOS: **View > Sound Output > afplay** plays each sound with macOS's own player instead of Qt, one
  program per sound: a sound keeps playing while Murmur is held up.
- Sound cues (`[sound]` `cue_file=`) carry the time of each sound played or stopped
  (`"time":"22:10:57.123"`), so a sound that was cut off or doubled can be matched against the log.

## 0.27.1 - 2027-01-01

- The Aardwolf mapper no longer stops with "Invalid settings for pen parameter" in some rooms (the
  Secondary Bridge of Prosper, Agroth): a dashed or dotted line wider than 1 pixel is allowed when it
  has an end or join style, as in MUSHclient. The mapper draws locked and just-walked exits that way.

## 0.27.0 - 2026-12-31

- **Configure > Variables...**: the world's own variables, as MUSHclient's Configure > Variables: a
  list of names and values, and a form to change one, add one (**New**) or delete one. Saved into the
  world file at once. `DoCommand("ConfigureVariables")` opens it too.

## 0.26.1 - 2026-12-30

- Variable names ignore case, as in MUSHclient: a world file's `Bag2` is `@bag2` in an alias and
  `GetVariable("bag2")`. Before, `@bag2` found nothing there and the alias sent an empty value
  (`get heal ` instead of `get heal 123456`). Names are kept in lower case, as MUSHclient keys them
  (`GetVariableList`, saved files).

## 0.26.0 - 2026-12-30

- **Configure > ANSI Colours...**: the 8 normal and 8 bold colours the game's colour codes show as,
  as MUSHclient's ANSI Colours page: pick each one, **Defaults**, **Save**. Murmur now reads them
  from the world file (`<colours><ansi>`); before, it ignored them and always used MUSHclient's
  defaults. Saved there, as are `SetNormalColour` / `SetBoldColour` changes.
- **Input** menu, as MUSHclient's: **Repeat Last Command** (Ctrl+R; Cmd+R on a Mac) and
  **Auto-repeat Command** (the world file's `auto_repeat`, now switched here and saved).
- **Connection > Disconnect** has MUSHclient's key: Shift+Ctrl+K (Shift+Cmd+K on a Mac).

## 0.25.1 - 2026-12-29

- The Aardwolf package's floating input bar (`aard input`) works: typing reaches it. The package
  sets the input bar's height to 0 and shows what is typed in a window of its own; Murmur used to
  hide the input bar then, so it lost the keyboard and typing went nowhere. Now it stays, with no
  height, as in MUSHclient.
- Plugins hear when the input bar changes, as in Fiendish's MUSHclient: `OnPluginCommandChanged`
  (its text) and `OnPluginCommandSelectionChanged` (caret or selection). The floating input bar
  redraws on them at once.

## 0.25.0 - 2026-12-29

- Two functions from Fiendish's MUSHclient: `GetCommandCursorLine` (the input bar's line with the
  caret, 0 when it is not focused) and `GetCommandLineStarts` (where each line of the input bar
  starts). The Aardwolf package r2378 and later needs them for its floating input bar
  (`aard_layout.xml`), which otherwise says "Synthetic input bar unavailable". Murmur's input bar
  is one line, so they return 1 and `{1}`.

## 0.24.0 - 2026-12-29

- Linux: **View > Sound Output > paplay** (the last line, where `paplay` is installed) plays
  Murmur's sounds through `paplay`, the sound player of PulseAudio and PipeWire, instead of Qt.
  For PCs where Murmur stays silent on every output although other programs play sound (a player
  on Arch heard nothing from Murmur, while `paplay` and MUSHclient under Proton played fine).
  Volume and looping work as before; left/right panning does not. In `murmur.ini`:
  `[sound]` `player=paplay`.

## 0.23.1 - 2026-12-29

- **Ctrl+C** (Cmd+C on macOS) copies the text you selected in the game output again. The input
  bar kept the key for itself while it had nothing selected, so nothing was copied (right-click
  > Copy worked). Text selected in the input bar is still what Ctrl+C copies there.

## 0.23.0 - 2026-12-29

- **View > Sound Output**: pick where Murmur's sounds play (speakers, headphones, a screen's
  HDMI...). A short click plays on the one you pick, so you hear which it is; the choice is kept
  for next time. Until now Murmur always used the system's default output, which on some Linux
  PCs is one nobody hears. If the output you picked is unplugged, sounds play on the default
  until it is back. The output window says which output you picked, and says so if the click
  could not play there.

## 0.22.0 - 2026-12-29

- Plugins window: a new **Commands** button lists the selected plugin's typed commands (its
  aliases), by group. A regex alias reads as you type it: `^greet(?:[ ]+(on|off|help))?$` shows
  as `greet [on|off|help]`, `(\d+)` as `<number>`, `(.+)` as `<text>`. A pattern too complex to read
  is shown as written. Disabled ones are marked `(off)`.

## 0.21.4 - 2026-12-28

- macOS: when the system restarted its sound service (it can do this after a sound problem; to
  try it: `sudo killall coreaudiod`), every sound stayed silent until Murmur was restarted.
  Murmur now notices the restart, and the next sound plays.

## 0.21.3 - 2026-12-28

- Linux: sounds now play through Qt's **GStreamer** backend when it is installed, instead of
  FFmpeg. A player on Arch had Murmur crash at random while connected, even when idle, and the
  crash pointed at Qt's FFmpeg sound backend (it could not be reproduced in a container, so this
  is a precaution). `quick-start/arch.sh` installs it; on an existing Arch install run
  `sudo pacman -S qt6-multimedia-gstreamer`. To keep FFmpeg: `QT_MEDIA_BACKEND=ffmpeg ./run.sh`.
- `quick-start/import.sh` now also copies **SnDdb.db**, the database of Crowley's Search and
  Destroy; it had to be copied by hand. (Reported on Arch.)

## 0.21.2 - 2026-12-28

- Linux: the **keypad** did nothing: a numpad key with a keypad command just typed its digit or
  sign. Qt's shortcut lookup on Linux never matches a keypad key; when a key with a command
  reaches the input line unfired, the input line now runs the command itself. (Reported on
  Arch; reproduced and checked on Ubuntu.)
- **Configure > Macros** had no F1, Shift+F1, Ctrl+F1, F6 or Ctrl+F6, so macros on those keys
  from a MUSHclient world file never ran. MUSHclient has had them since 3.44; in MUSHclient F1 is a
  macro only with "F1 for macros" on, and Murmur has no F1 help, so here they always are.

## 0.21.1 - 2026-12-28

- macOS: **Plugins > Add...** opened no file picker (nor did plugins' `utils.filepicker` or the
  automatic log file's Browse). The app had no bundle identifier, and without one macOS never
  shows its file panel; it is now `io.github.aard-aoric.murmur`.
- macOS: closing a file picker or question opened from another of Murmur's windows (Cancel in
  Plugins > Add...) left that window hidden behind the main window, as if it had closed too. It
  now gets the keyboard back and stays in front. The Add... and log file pickers open as a sheet
  on their own window, so nothing flickers when they close.

## 0.21.0 - 2026-12-27

- **Help > About Murmur** (the Murmur menu on macOS): the version you have, the Qt it was built
  with, and links to the GitHub page, the CHANGELOG and HELP.md.

## 0.20.0 - 2026-12-27

- MUSHclient's `Array*` functions (`ArrayCreate`, `ArraySet`, `ArrayGet`, `ArrayImport`,
  `ArrayExport`, `ArrayList`, ... 20 in all): named key/value lists, each plugin its own, as in
  MUSHclient. `ArrayExport` / `ArrayImport` use MUSHclient's escaping, so exported text moves
  between the two clients.
- MUSHclient's `Database*` functions (`DatabaseOpen`, `DatabaseExec`, `DatabasePrepare`,
  `DatabaseStep`, `DatabaseColumnValue`, `DatabaseGetField`, ... 21 in all): SQLite by name, with
  MUSHclient's return codes. The `sqlite3` Lua library works as before. Whole numbers come back in
  full (MUSHclient cuts them to 32 bits).
- [README, Not supported yet](README.md#not-supported-yet): the MUSHclient script functions Murmur does not have yet, by group
  (chat, the old auto-mapper, UDP, spell check, the info bar, several worlds, and smaller ones).

## 0.19.0 - 2026-12-27

- More of MUSHclient's script functions, checked against Fiendish's MUSHclient fork:
  - Triggers, aliases and timers: `GetTriggerWildcard`, `GetAliasWildcard`, `GetTrigger`, `GetAlias`,
    `GetTimer`, `GetPluginTriggerOption`, `GetPluginAliasOption`, `GetPluginTimerOption`,
    `GetPluginTimerInfo`, `GetPluginVariableList`.
  - Sending: a command queue (`Queue`, `DiscardQueue`, `GetQueue`, `Get/SetSpeedWalkDelay`, send-to
    "command queue"), `SendImmediate`, `SendPush`, `SendSpecial`. With a speed walk delay, queued
    commands go out one per delay and other sends wait behind them, as in MUSHclient.
  - Output: `GetRecentLines`, `DeleteLines`, `DeleteOutput`, `NoteHr` (a horizontal rule),
    `GetNoteStyle`.
  - Colours: `AdjustColour`, `Get/SetNoteColour`, `Get/SetNoteColourBack`, `SetNormalColour`,
    `SetBoldColour`, `SetCustomColourText`, `SetCustomColourBackground`.
  - Logging switches: `Get/SetLogInput`, `Get/SetLogNotes`, `Get/SetLogOutput`.
  - Utilities: `Hash` (MUSHclient's SHA-0), `MtRand`, `MtSrand`, `StripANSI`, `ErrorDesc`,
    `ExportXML`.
  - `Get/SetMapping` and `Get/SetRemoveMapReverses` keep their setting only: Murmur has no
    MUSHclient auto-mapper.
- `DeleteLines` keeps an unfinished line (a prompt) where it is; MUSHclient counts it as one of the
  lines. `NoteStyle` is kept for `GetNoteStyle` but notes are not drawn bold or underlined yet.

## 0.18.7 - 2026-12-27

- Fix for 0.18.6: the end's clip zone is sized for a finger. Letting go of the scroll bar anywhere
  in its last 32 pixels now goes to the end; 0.18.6 allowed only 2 lines, a fraction of a pixel of
  the thumb in a long buffer. A finger drag on the text still snaps within 2 lines. A tap that did
  not scroll (a button while you read back) never snaps.

## 0.18.6 - 2026-12-27

- The end of the output works like a clip: let go of a drag (a finger, the scroll bar) within two
  lines of the end and the output goes to the end and follows new text again. Further back it
  stays where you left it.

## 0.18.5 - 2026-12-27

- Fix: while the output follows new text, only your own move (a finger or mouse button held, a
  wheel turn, a key) can stop it. A scroll nobody made by hand that lands within a screen of the
  end goes back to the end. With lines coming in fast, the output's scroll bar let go at the bottom
  set a position a line short and the splitscreen opened. A script that scrolls further back
  still pauses as before.

## 0.18.4 - 2026-12-27

- Fix (`touch_scroll=on`): a finger pressed and held on the output (to keep it still) could
  select text. A finger no longer selects text in the output at all: a drag only scrolls and a
  tap on a link still runs it. Scripts (`SetSelection`) and Edit > Select All still select.

## 0.18.3 - 2026-12-27

- Fix for 0.18.2: on the phone the scroll bar dragged to the bottom still counted as scrolled back,
  so the next line did not scroll into view and the splitscreen came back. The empty line new text
  goes on sat just below the view; now the end is where the last line with text is fully visible.

## 0.18.2 - 2026-12-27

- Fix: the output's scroll bar dragged all the way down now counts as the end, so the
  splitscreen closes and new text is followed again. With long, wrapped lines Qt stops the
  scroll bar a little short of its maximum (at the real last line), and Murmur still thought you
  were scrolled back.

## 0.18.1 - 2026-12-26

- Fix (`touch_scroll=on`): the splitscreen can be resized with a finger. Its bar both drags and
  scrolls, and a finger only ever scrolled it. Now **hold the finger still for half a second,
  then move** to drag; a quick swipe still scrolls and a tap still clicks. The same goes for
  every spot that does both: text selection in text windows, panning the mapper.

## 0.18.0 - 2026-12-26

- **`GetCommandList(count)`**: the input bar's command history for scripts, newest first, as in
  MUSHclient (`0` = all of it, `nil` when there is none).
- **`DoCommand("RepeatLastCommand")`**: sends the last command again, as if typed, and leaves
  whatever is in the input bar alone.

## 0.17.9 - 2026-12-26

- Fix (`touch_scroll=on`): holding a finger on scrolled-back output (the splitscreen's upper part)
  no longer makes it slide on while new lines arrive. It only happened once the output buffer
  was full, after a long session.

## 0.17.8 - 2026-12-26

- **Port 7777 listed.** Connection Settings and [HELP.md](HELP.md) now name Aardwolf's port 7777:
  the same game, without the wolf login screen (working again since the 25 Dec 2026 reboot).

## 0.17.7 - 2026-12-24

- **Playing from a phone, written down.** [HELP-DOCKER.md](HELP-DOCKER.md): Murmur in a Docker
  container on a virtual screen (Dockerfile, start script, build, run, stop so it saves).
  [HELP-VNC.md](HELP-VNC.md): seeing and playing it from a phone's browser with noVNC, keeping the
  port safe, Tailscale for away from home, phone settings and touch tweaks. Documentation only.

## 0.17.6 - 2026-12-23

- Fix for 0.17.4 (`touch_scroll=on`): a tap on a button that a plugin covers with a same-size copy
  (Search and Destroy draws its pressed look that way) went to the copy, and S&D raised "attempt to
  index local 'b' (a nil value)" in `mousedown_b1` / `mouseup_b1`. A same-size spot no longer counts
  as one inside the button.

## 0.17.5 - 2026-12-23

- `touch_scroll=on`: a one-finger drag on the output moves the text with the finger. It scrolled one
  line per pixel the finger moved (a 60 px drag went 65 lines back), which made it easy to overshoot
  the line you wanted. A flick now glides only a little, flicks in a row no longer add up their
  speed, and the text no longer bounces at the ends.

## 0.17.4 - 2026-12-23

- `touch_scroll=on`: a tap that just misses a miniwindow button (in the gap between keypad buttons,
  beside a room on a map) goes to the nearest button within 12 px, as phone browsers do with links.
  Inside a text window only its own links count, so a tap on the text never reaches the title bar.

## 0.17.3 - 2026-12-23

- `touch_scroll=on`: a tap on a miniwindow button that also scrolls (a text window, the keypad, a
  map) no longer gets lost when the finger slides a little. It took a slide of 8 px as a scroll;
  now a slide shorter than 20 px is still a tap.

## 0.17.2 - 2026-12-23

- Murmur's own messages show in the status bar again too, as before 0.17.1, as well as in the
  output.

## 0.17.1 - 2026-12-23

- Murmur's own messages ("Plugin state saved.", "Output font: ...", "Saved host:port ...") now go
  to the output as a cyan `[murmur]` line instead of the status bar, which the phone screen does
  not show.

## 0.17.0 - 2026-12-23

- **View > Mouse Pointer** shows or hides the mouse pointer, and Murmur remembers it (`window.ini`,
  which wins over `mouse_pointer=off` in `murmur.ini`). The phone setup hides it; opening the same
  screen in a browser on a computer, turn it back on to move around with the mouse.

## 0.16.0 - 2026-12-22

- **One-finger scrolling.** `touch_scroll=on` in `murmur.ini` `[display]` makes a one-finger drag
  scroll, for a touch screen, where two fingers were needed. On the output it scrolls with
  momentum instead of selecting text. In a miniwindow it scrolls whatever the mouse wheel scrolls
  there (a text window, a chat window); a drag that starts on a button scrolls without pressing it,
  and a tap still clicks. Other drags (moving, resizing, scroll bars) work as before.
- **The input bar's place in the cue file.** With `cue_file` set in `[sound]`, Murmur also writes
  `{"input":[x,y,w,h]}`, where the input bar is on the screen, at the start and when it moves. A
  phone page can then open the phone's keyboard on a tap there: a browser may open it only inside a
  tap, and the bar is only pixels to it.

## 0.15.0 - 2026-12-21

- **The mouse pointer can be hidden.** `mouse_pointer=off` in `murmur.ini` `[display]` hides it
  everywhere in Murmur. On a touch screen it stays where the last tap was, on top of the text.

## 0.14.0 - 2026-12-21

- **Hover text can be turned off.** `tooltips=off` in `murmur.ini` `[display]` stops every hover
  text: miniwindow hotspot tips, link tips in the output and the dialogs' tips. On a touch screen a
  tap is also a hover, and the tip covers part of a small screen.

## 0.13.0 - 2026-12-21

- **Lua memory in the Plugins window.** A **Lua memory** column shows what each plugin's Lua uses,
  and the window title shows the total. Click a heading to sort, for example to put the biggest
  first. **Collect garbage** runs Lua's garbage collector in every plugin first, so the numbers
  show what each plugin really keeps. Plugins are not changed.

## 0.12.1 - 2026-12-21

- **Much less memory.** `rex.new` with a pattern it has seen before shares the one compiled regex.
  The Aardwolf package's link finder (`findURLs` in `text_rect.lua` and `aard_lua_extras.lua`)
  makes a new regex for every line, and each one kept its own compiled machine code until Lua's
  collector got to it: about 300 MB after an hour of play. 20,000 of them now take under 5 MB
  instead of about 90 MB.

## 0.12.0 - 2026-12-21

- **View > Clear Output Buffer...** (Shift+Ctrl+C; on a Mac the Control key), as MUSHclient's
  Display > Clear Output Buffer: asks "Are you SURE you want to clear all N lines in the output
  window?" (No by default), then empties the output and the lines plugins read with `GetLineInfo`.
  The log, command history, plugins and variables stay. `DoCommand("ClearOutput")` does the same.

## 0.11.0 - 2026-12-21

- **Automatic log on connect**, as MUSHclient: **Configure > Logging...** (or
  `DoCommand("ConfigureLogging")`), "Automatically log to this file". Empty is off; filled in, the
  file opens each time Murmur connects and is added to, headed with the world name and date. `%N`
  world, `%P` character, `%L` logs folder and date codes (`%Y-%m-%d`) in the name. The same tab
  chooses which lines go in and what goes before each line. Saved into the world file as
  `auto_log_file_name`, `log_output`, `log_input`, `log_notes`, `log_line_preamble_*`,
  `write_world_name_to_log`.
- **Commands and notes are no longer logged unless the world file says so** (`log_input`,
  `log_notes`), as MUSHclient. They were logged when it said nothing. `GetOption` gives MUSHclient's
  defaults for these options.

## 0.10.0 - 2026-12-21

- **The output buffer size is a setting**, as MUSHclient's "lines in output buffer": the world file's
  `max_output_lines`, from 200 to 500,000, and 5,000 when it is not set (it was always 20,000).
  **Configure > Output...** changes it and saves it into the world file; `GetOption` /
  `SetOption("max_output_lines", n)` too, and `DoCommand("ConfigureOutput")`. A smaller number
  drops the oldest lines at once.

## 0.9.1 - 2026-12-20

- **An optional capture group that did not match is `""` in a script's `wildcards`**, as in
  MUSHclient. It was missing (`nil`), so BidX's plain `bx` stopped with "attempt to concatenate a
  nil value".

## 0.9.0 - 2026-12-20

- **Trace**, as MUSHclient: `SetTrace(true)` shows a `TRACE:` note for each alias and trigger that
  matches and each timer that fires, with the plugin it belongs to (`TRACE: Plugin "X": Matched alias
  "..."`); `SetTrace(false)` stops it. `GetTrace()` and `TraceOut("text")` too. Finds which plugin
  catches a command. See HELP.md, Trace.

## 0.8.1 - 2026-12-20

Checked against Fiendish's MUSHclient, the one the Aardwolf package ships:
- **lsqlite3** is now the fork's copy (newer than the one from Nick Gammon's repository it had).
- **Shift+Ctrl+Q** (the quit macro) asks "Quit from Aardwolf?" first, as MUSHclient does.
- **A macro that replaces the command line asks first** when you typed something yourself ("Replace
  your typing of ... with ...?", Cancel by default), as MUSHclient's world option
  `confirm_before_replacing_typing` does (on unless set to `n`).
- **Key shortcuts work on a screen with no window manager** (Xvfb + VNC, the phone): the main window
  gets the keyboard when Murmur starts and again when one of its windows closes. Before, macros, the
  numpad and plugins' `Accelerator` keys did nothing there, though typing worked.
- The README names Fiendish's fork as Murmur's reference.

## 0.8.0 - 2026-12-20

- **Named macros on MUSHclient's keys**: Ctrl+L look, Ctrl+T take, Ctrl+W whisper, Shift+Ctrl+N / S /
  U / W north / south / up / west, Shift+Ctrl+Q quit, with the command and type from the world file;
  also in **Configure > Macros...**. Ctrl is the Control key on macOS too. The README wrongly said
  these were Game menu items: MUSHclient fires them with keys.

## 0.7.1 - 2026-12-20

- **Windows fit on the screen**: the Plugins window, the Configuration window and the others are made
  smaller and moved when they would stick out. On a small screen without a window manager (a phone
  over VNC) the Plugins window's buttons were below the bottom edge, so it could not be closed.

## 0.7.0 - 2026-12-20

- **Sound cues**: with `[sound]` `cue_file=sound-cues.txt` in `murmur.ini`, every sound a plugin plays
  or stops is also written to that file as one JSON line (`{"play":"sounds/hit.wav","buffer":1,
  "loop":false,"volume":0,"pan":0}`, `{"stop":0}`), for a program that plays them elsewhere, such
  as a phone's browser when Murmur runs on a remote screen. Off unless set.

## 0.6.1 - 2026-12-19

- The title bar shows the version: `Murmur 0.6.1 - Aardwolf`.

## 0.6.0 - 2026-12-19

- **The input bar shows the whole line**: the bottoms of g, j, p, q and y were cut off, because the
  Aardwolf layout plugin sizes the bar for MUSHclient's Windows input box. The bar never gets
  smaller than its text now.
- **Version numbers**: `Murmur --version`, Check for Updates says which version you have, and
  macOS shows it in Get Info.
- **HELP.md**: using Murmur, settings, keys and plugins moved there from the README, which now
  covers installing.

## 0.5.0 - 2026-12-19

- **Configure > Macros...**: F-key macros (F2 to F12, with Shift or Ctrl) from the world file:
  send now, replace the command line or insert at the cursor; saved into the world file.
  `DoCommand("MacroF2")` and the like.
- `GetAliasInfo`, `PasteCommand`; the world options `enable_aliases`, `enable_triggers` and
  `enable_timers` (set to 0, all aliases, triggers or timers stop).
- **Configure > Keys...**: the numpad keys' commands, with and without Ctrl, Keypad on/off, and the
  keys plugins use. **Configure > Connecting...**: the auto-login (character, password, login
  method, text after logging in). Both saved into the world file. `SetAlphaOption("player", ...)`
  and the other login options now take effect and are saved too.
- **Check for Updates...** (the Murmur menu on macOS, Help on Linux): asks GitHub what is new,
  lists it and offers to get it with `git pull --ff-only` (never overwrites your own changes);
  Murmur rebuilds itself when it starts again. Only when you click it.
- **Configure > Aliases... / Triggers... / Timers...**: the Configuration window for the world's own
  items: list, On checkbox, form, New, Delete, Save (into the world file at once). A **Test** box
  on the Aliases tab shows what a command would fire and send without sending it; on the Triggers
  tab it runs a line through the triggers as if the MUD sent it. `DoCommand("ConfigureAliases")`,
  `"ConfigureTriggers"`, `"ConfigureTimers"`, `"TestTrigger"` open it.
- **The world's own aliases, triggers, timers and variables are saved** into the world file, as
  MUSHclient saves them: on quit, `Save("")` and Plugins > Save Plugin State. Only their four
  sections are rewritten, only when something changed; the rest of the file stays byte for byte.
  Attributes Murmur does not use (a trigger's colour, sound, ...) are kept. Temporary ones are not saved.
- **The world's own aliases, triggers, timers and variables**: the ones in the world file work
  (MUSHclient's are checked before the plugins' ones, and so are Murmur's), and so do ones added
  while playing: the package's `#alias {...} {...}` and `#trigger {...} {...}`, or `AddAlias`
  from the command line, which never fired before.
- `Base64Encode` and `Base64Decode` (the package's `#alias` uses them), and the line-break
  argument of `utils.base64encode`.
- **Notepads**: `SendToNotepad`, `AppendToNotepad`, `ReplaceNotepad`, `GetNotepadText`,
  `GetNotepadLength`, `GetNotepadList`, `ActivateNotepad`, `CloseNotepad`, `SaveNotepad`,
  `NotepadSaveMethod`, `NotepadReadOnly`, `NotepadColour`, `NotepadFont`, `MoveNotepadWindow`,
  `GetNotepadWindowPosition`, and triggers, aliases and timers that send to a notepad. Each notepad
  is a window of its own. The Aardwolf package's VI plugins (Review Buffers, Commands To Notepad)
  now pass the plugin test.
- **Keypad** from the world file: the numpad keys set in MUSHclient's keypad settings (8 north,
  2 south, 5 look, ...) work, as typed commands. `keypad_enable="n"` in the world file turns them off.
  A plugin's `Accelerator` on the same key wins; `RestoreAccelerator` gives the key back to the keypad.
- Plugin accelerators on numpad keys (`Numpad8`, `Add`, ...) fire. Before, the input bar took those
  keys and typed them.

## 0.4.0 - 2026-12-18

- **Plugins window: New..., Edit, Test.** New... makes a plugin from a template, loads it and opens it
  in your editor; Edit opens the selected plugin's file; Test runs it alone (hidden, offline, throwaway
  state, other plugins it loads refused) and lists errors, calls to functions defined nowhere and calls
  Murmur only fakes. Editor:
  `murmur.ini` `[editor] command=`. The test from a terminal: `Murmur --check FILE`.
- **`input_position=top`** (`murmur.ini` `[display]`): the input bar above the output instead of below it,
  for a touch screen whose keyboard covers the bottom.
- **`scrollbar_width=N`** (`murmur.ini` `[display]`): the output's scroll bar N pixels wide, easier to grab
  with a finger.

## 0.3.0 - 2026-12-17

- **`quick-start/shortcut.sh`**: makes a Desktop shortcut that starts `./run.sh` without a terminal.
  macOS: `~/Desktop/Murmur.app`, which says so instead of starting a second copy. Linux (untested): a
  menu entry and a Desktop icon. Run it again after moving the `murmur` folder.

## 0.2.0 - 2026-12-16

- **SIGTERM / SIGINT** (`docker stop`, `kill`, Ctrl+C in a terminal) now quit Murmur the normal way, so
  plugin state is saved. Before, those signals ended it at once and unsaved changes were lost.
- **Plugins > Save Plugin State**: saves every plugin's state now, as MUSHclient's save does.
  Quitting saves it too; a client that is killed (a stopped container, a crash) does not.
- **Connection > Connection Settings...**: set the host and port in the client, for when the world
  file's port is blocked (reported on the forum: port 23 on EndeavourOS). Kept in `window.ini`;
  wins over the world file and `murmur.ini`.
- Plugin Ctrl+ keys work on Linux and Windows.
- Aardwolf package r2382 support: `GetWorldID`, `RestoreAccelerator`, `WindowImageOp`.

## 0.1.0 - 2026-12-15

- Right-click menu on the output, plus Edit and View menus.
- Plugins window: turn plugins on and off, add, remove, reload, and read their info. Choices are
  kept in `plugins.ini`.
- First public release: a native macOS and Linux client for the Aardwolf MUSHclient package.
