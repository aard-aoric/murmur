# Murmur help

How to use Murmur once it is installed. Installing: [README.md](README.md). What changed: [CHANGELOG.md](CHANGELOG.md).

**Contents:** [Using Murmur](#using-murmur) · [Plugins](#plugins) · [Source layout](#source-layout)

## Using Murmur

### The client folder

`run/client/` (not in git) is Murmur's client folder (`GetInfo(66)`): the package's plugins
(`worlds/plugins/`, `lua/`, `socket/`, `sounds/`), the world file `worlds/Aardwolf.mcl`, the
mapper database, preferences and plugin state. After the import, Murmur reads nothing from the
package or MUSHclient.

### Settings

Choices made in the menus are kept in `run/client/window.ini` and win over `run/client/murmur.ini`,
which wins over the world file.

| Setting | In the menus | In `murmur.ini` |
|---|---|---|
| Output font | **View > Font...**, **Bigger Text** (Cmd/Ctrl +), **Smaller Text** (Cmd/Ctrl -) | `[display]` `output_font=Andale Mono`, `output_font_size=12` |
| Input font | | `[display]` `input_font=`, `input_font_size=` |
| Host and port | **Connection > Connection Settings...** (Aardwolf: `aardmud.org`, port 23, 4000 or 4010; port 7777 skips the wolf login screen), for example when port 23 is blocked where you are | `[world]` `host=`, `port=` |
| Input bar above the output (touch screens: a screen keyboard covers the bottom) | | `[display]` `input_position=top` |
| Wider scroll bar, easier to grab with a finger | | `[display]` `scrollbar_width=28` |
| No hover text (touch screens: a tap is a hover too, and the tip covers a small screen) | | `[display]` `tooltips=off` |
| No mouse pointer (touch screens: it stays where the last tap was, on the text) | **View > Mouse Pointer** (saved; wins over `murmur.ini`) | `[display]` `mouse_pointer=off` |
| One-finger scrolling (touch screens): a drag scrolls the output, and in a miniwindow whatever the mouse wheel scrolls; taps still click, and a near miss (up to 12 px) hits the nearest button; moving and resizing still drag | | `[display]` `touch_scroll=on` |
| No sound, or sound on the wrong speakers (Linux can pick a screen's HDMI): pick where sounds play; a short click plays there. A picked output that is unplugged: the default plays until it is back | **View > Sound Output** (saved; wins over `murmur.ini`) | `[sound]` `output=<id>` |
| Linux, Murmur silent on every output (Qt plays, nothing is heard) while other programs play: each sound is played by `paplay` (PulseAudio's player, PipeWire too) on the system's default output. Offered where `paplay` is installed | **View > Sound Output > paplay** (last line) | `[sound]` `player=paplay` |
| macOS: each sound is played by `afplay` (macOS's own player), one program per sound, outside Murmur: a sound keeps playing while Murmur is held up. It may start a little later than Qt | **View > Sound Output > afplay** (last line) | `[sound]` `player=afplay` |
| Sound cues for another program (a phone page that plays the sounds in a browser): each `PlaySound` and `StopSound` as a JSON line with the time it happened (`"time":"22:10:57.123"`, to match a sound heard against the log), and the input bar's place on the screen (`{"input":[x,y,w,h]}`, so a phone page can open the keyboard on a tap there); Murmur empties the file when it starts | | `[sound]` `cue_file=sound-cues.txt` |
| Editor for the Plugins window's **Edit** and **New...** | | `[editor]` `command=code` (or `command=open -a BBEdit`) |

Font sizes are in MUSHclient units: 12 looks like MUSHclient's 12. Without an `[editor]` command,
Murmur uses the system's text editor on macOS (TextEdit unless you changed it) and the default app
for `.xml` files elsewhere.

### Aliases, triggers and timers

**Configure > Aliases... / Triggers... / Timers...** opens the Configuration window, like
MUSHclient's Configure menu: the world's own items (plugins keep theirs), a list with an **On**
checkbox, a form for the selected one, **New**, **Delete** and **Save**. Changes are saved into the
world file at once.

Each of the Aliases and Triggers tabs has a **Test** box:

| Tab | Type | Shows |
|---|---|---|
| Aliases | a command, as you would type it | each alias it would fire and what it would send; nothing is sent (MUSHclient's Test command) |
| Triggers | a line, as if the MUD sent it | it goes through every trigger, so you see them fire in the output (MUSHclient's Game > Test Trigger) |

**Configure > Variables...**: the world's own variables (plugins keep theirs), as MUSHclient's
Configure > Variables: a list of names and values, a form for the selected one, **New**, **Delete**
and **Save**. A name is `@name` in an alias or trigger with Expand variables, and
`GetVariable("name")` in a script; names ignore case and are kept in lower case. The list is read
again each time you open the tab, so values scripts changed meanwhile show. Saved into the world
file at once.

**Configure > Keys...**: the numpad keys' commands, with and without Ctrl, a **Keypad on** box, and
the keys plugins use (a plugin's key wins over the keypad).

**Configure > Macros...**: a command for each macro key MUSHclient offers, and what the key does
with it: send it now, replace the command line, or insert it at the cursor. The keys: F2 to F12
(with Shift or Ctrl), and MUSHclient's named macros, which it fires with these keys:

| Key | Macro | MUSHclient's default |
|---|---|---|
| Ctrl+L | look | `look ` in the command line |
| Ctrl+T | take | `take ` in the command line |
| Ctrl+W | whisper | `whisper ` in the command line |
| Shift+Ctrl+N / S / U / W | north / south / up / west | sent at once |
| Shift+Ctrl+Q | quit | `QUIT`, sent at once |

The world file's other named macros (east, down, say, who, ...) have no key in MUSHclient; they are
kept as they are.

**Configure > Output...**: lines in the output buffer, how many lines you can scroll back. As
MUSHclient: the world file's `max_output_lines`, 200 to 500,000, 5,000 when it is not set; a smaller
number drops the oldest lines at once. Plugins read and change it with `GetOption` / `SetOption`.

**Configure > ANSI Colours...**: the 8 normal and 8 bold colours the game's colour codes show as,
as MUSHclient's ANSI Colours page. Click a colour to pick another; **Defaults** puts back MUSHclient's
own; **Save** uses them and saves them into the world file (`<colours><ansi>`), which Murmur reads
when it starts. Text already on the screen keeps its colours. Plugins change them with
`SetNormalColour` / `SetBoldColour`, saved too, as in MUSHclient.

**Configure > Logging...**: as MUSHclient's Logging page. **Automatically log to this file**: empty
is off; filled in, Murmur opens that file each time it connects (before logging in) and adds to it,
headed with the world name and date. In the name `%N` is the world, `%P` the character, `%L` the logs
folder, and date codes such as `%Y-%m-%d` give a new file each day: `%Laardwolf %Y-%m-%d.txt`. Also
which lines go in (output; commands and notes are off unless set, as MUSHclient) and what goes before
each line (`[%H:%M:%S] `). Scripts log by hand with `OpenLog` / `CloseLog`.

**Configure > Connecting...**: the auto-login: character name, password, how to log in, and text
to send after logging in. This is what Murmur types for you; your password in the game is changed
in the game (`password <old> <new>`), then here. The world file keeps the password in base64, as
MUSHclient does: scrambled, not encrypted.

From a plugin or the command line: `DoCommand("ConfigureAliases")`, `"ConfigureTriggers"`,
`"ConfigureTimers"`, `"ConfigureVariables"`, `"ConfigureKeypad"`, `"ConfigureMacros"`, `"ConfigureOutput"`, `"ConfigureLogging"`, `"ConfigureNameAndPassword"`,
`"TestTrigger"`; `DoCommand("MacroF2")`, `"MacroShiftF2"`, `"MacroCtrlF2"` press a macro's key.

### Trace

To see which alias, trigger or timer handles something, from the world or any plugin, as in MUSHclient:
type `\\\SetTrace(true)`, do the thing (type the command), then `\\\SetTrace(false)`. Each one that
matches or fires shows a note:

```
TRACE: Plugin "MyPlugin": Matched alias "^aoe$"
TRACE: Matched trigger LoginLine
TRACE: Plugin "TestProbe": Fired timer probe_tick
```

An item with a label (name) is shown by it; one without, by its pattern in quotes. No `Plugin "..."`
part: it is the world's own. A typed command with no "Matched alias" line went to the MUD as it is.
Plugins' timers fire often, so keep trace on only for a moment. `GetTrace()` says whether it is on;
`TraceOut("text")` adds a line of your own while it is.

### Notepads

Plugins can open notepads (`AppendToNotepad`, `ReplaceNotepad`, ...): text windows of their own,
for example the Aardwolf package's VI plugins. Closing one that changed offers to save it, unless
its plugin turned that off; quitting Murmur does not ask.

### Input menu

**Input > Repeat Last Command** (Cmd+R on a Mac, Ctrl+R elsewhere) sends the last command again, as
MUSHclient. **Input > Auto-repeat Command**: after Enter the command stays in the input bar,
selected, so Enter sends it again and typing replaces it (MUSHclient's checkbox on the Commands page,
`auto_repeat` in the world file; saved there).

### Clear Output Buffer

**View > Clear Output Buffer...** (Shift+Ctrl+C; on a Mac the Control key), as MUSHclient's Display
menu: it asks first ("Are you SURE...", No by default), then empties the output window and the lines
plugins read with `GetLineInfo`. The log, command history, plugins and variables stay. From a plugin:
`DoCommand("ClearOutput")` (it asks too).

### Right-click menu

Right click on the text: Copy, Copy as HTML (coloured text, or its HTML source in a plain editor),
the plugins' menu items (aliases with `menu="y"`, which MUSHclient shows on Ctrl+click, e.g. the
Aardwolf package's Copy With Colour), Select All, Find... / Find Next (searches up from the
bottom, Cmd/Ctrl F and G), the font items and Plugins....

### Keys

- **Connect / Disconnect:** Cmd+K / Shift+Cmd+K on a Mac, Ctrl+K / Shift+Ctrl+K elsewhere
  (Connection menu), as MUSHclient.
- **Keypad:** the numpad keys set in the world file's keypad (MUSHclient's keypad settings: 8 north,
  2 south, 5 look, ...) run their commands as if typed. Change them, or turn them off, in
  **Configure > Keys...**.
- **Macros:** the F-keys and the named macros' keys (Ctrl+L look, ...) set in **Configure > Macros...**.
  Ctrl is the Control key, also on macOS (not Command). On a Mac laptop, hold Fn for the F-keys,
  unless they are set as standard function keys in the keyboard settings.
- **Ctrl with the mouse in plugin windows:** on a Mac, hold Cmd where a plugin says Ctrl+click or
  Ctrl+drag; the Control key does not count there. For example the Aardwolf package's floating
  input bar (`aard input`): Cmd+drag moves it, once `aard layout unlock` allows moving windows.
- **Plugin keys:** plugins bind keys with `Accelerator`. A plugin's key wins over the keypad and
  the macros;
  `RestoreAccelerator` gives it back.

## Plugins

**Plugins > Plugins...** lists every loaded plugin, like MUSHclient's File > Plugins:

| In the window | Does | After a restart |
|---|---|---|
| the **On** checkbox | turns a plugin off or on | stays off or on |
| **New...** | makes a plugin from a template (asks a name and what it does), loads it and opens it in your editor | loaded again |
| **Add...** | loads a plugin file | loaded again |
| **Remove** | unloads the selected plugin | not loaded |
| **Edit** | opens the selected plugin's file in your editor | |
| **Reload** | loads the selected plugin's file again (after editing it) | |
| **Test** | runs the selected plugin's file alone and lists what went wrong | |
| **Info** (or a double click) | shows the plugin's description | |
| **Commands** | lists the plugin's typed commands (its aliases) by group; a regex alias reads as you type it (`^greet(?:[ ]+(on\|off))?$` shows as `greet [on\|off]`) | |
| **Collect garbage** | runs Lua's garbage collector in every plugin, then shows what each really keeps | |

The **Lua memory** column shows what each plugin's Lua uses now, including garbage not yet
collected; the window title shows the total. Click a heading to sort by it.

Murmur keeps these choices in `run/client/plugins.ini` and never changes the world file. At start
it loads the world file's plugins, minus the ones removed, plus the ones added, then turns off the
ones switched off. To go back to the world file's list, delete `plugins.ini`.

**Plugins > Save Plugin State** saves every plugin's state now (their saved variables), like
saving in MUSHclient. Murmur also saves it when it quits, including on `SIGTERM` or `SIGINT`
(`docker stop`, `kill`, Ctrl+C in a terminal); only a client that is killed outright or crashes
loses what plugins changed since their last save.

The world's own aliases, triggers, timers and variables (the world file's, and ones added while
playing with the package's `#alias {...} {...}` and `#trigger {...} {...}` or `AddAlias`) are
saved into the world file at the same moments, as MUSHclient saves them there. Only those four
sections are rewritten, and only when something in them changed; the rest of the file stays as it
is. Temporary ones are not saved.

### Testing a plugin

**Test** starts Murmur again, hidden and offline, with only that plugin and a throwaway state
folder, for 2 seconds. It reports whether the plugin loads, any errors while it starts and closes,
calls to functions defined nowhere (a typo, or a MUSHclient function Murmur lacks), and calls to
functions Murmur accepts but ignores. Plugins it loads itself (`LoadPlugin`, for example the
package's `checkplugin`) are not loaded in a test; the report names them. The plugin really runs:
files it writes itself are real.

The same test from a terminal, in `run/client`:
`../../build/Murmur.app/Contents/MacOS/Murmur --check worlds/plugins/File.xml` (Linux:
`../../build/Murmur`). It exits with 1 when the plugin fails.

### Other ways to load plugins

In text files, while Murmur is closed:

- add or drop an `<include name="File.xml" plugin="y" />` line in the plugin list of
  `run/client/worlds/Aardwolf.mcl`
- add a file name to `skip=` under `[plugins]` in `run/client/murmur.ini`: other plugins still
  see it installed, but nothing in it runs (for Windows-only plugins)

From a plugin or the command line (Lua after the script prefix `\\\`, three backslashes), until
Murmur quits: `LoadPlugin("File.xml")` loads a file; `ReloadPlugin("<id>")`,
`EnablePlugin("<id>", false)` and `UnloadPlugin("<id>")` take the plugin's id (the `id="..."` in
its file), not its name. `Save("")` saves plugin state and the world's own items, not the plugin
list: for a load that lasts, use Add....

## Source layout

| Path | What |
|---|---|
| `src/main.cpp` | start-up, `murmur.ini`, test options (`--exec`, `--check`, ...) |
| `src/MainWindow.*` | the window: menus, input line, accelerators and keypad |
| `src/Notepad.*` | a notepad window (`AppendToNotepad`, ...) |
| `src/OutputArea.*` | text + miniwindows, layout, hotspot mouse handling, menus |
| `src/World.*` | lines, triggers, aliases, commands, telnet options, plugin list, world file |
| `src/Plugin.*` | plugin XML + one Lua state per plugin |
| `src/PluginsDialog.*` | the Plugins window |
| `src/Updates.*` | Check for Updates (git in the clone Murmur was built from) |
| `src/ConfigDialog.*` | the Configuration window (aliases, triggers, timers and their tests, variables, keys, macros, output, ANSI colours, logging, connecting) |
| `src/PluginCheck.*` | the plugin test (`--check`) |
| `src/Telnet.*` | socket + IAC/SB parsing |
| `src/Ansi.*` | colour codes to styled runs; the ANSI palette (MUSHclient's defaults and the one in use) |
| `src/LuaApi.*` | the MUSHclient functions (`Note`, `CallPlugin`, ...) |
| `src/LuaView.cpp` | command line, output selection, scrolling, `Accelerator`, status bar, fonts |
| `src/LuaWindows.cpp` | `Window*`, options, sounds, logging, line info |
| `src/SoundService.*` | macOS: notices when the system restarts its sound service, so sounds play again |
| `src/sounds/test-click.wav` | the click View > Sound Output plays (made for Murmur) |
| `src/LuaAsync.cpp` | `llthreads2` for the package's `async.lua` (background HTTP) |
| `src/LuaRex.cpp` | the `rex` (PCRE) library |
| `src/LuaData.cpp` | `Array*` (each plugin's own) and `Database*` (SQLite, shared by the world) |
| `src/LuaUtil.*` | helpers shared by the Lua API files |
| `src/WinCompat.*` | Windows functions plugins call through LuaJIT's `ffi.C` |
| `src/MiniWindow.*` | one miniwindow (drawing), port of MUSHclient's CMiniWindow |
| `src/miniwin_flags.inc` | the `miniwin` table, generated from MUSHclient's source |
| `src/error_codes.inc` | generated from MUSHclient's `help.db` |
| `src/templates/` | the Plugins window's **New...** template |
| `third_party/` | LuaJIT 2.1, LPeg, lsqlite3, LuaSocket - see `third_party/README.md` |
