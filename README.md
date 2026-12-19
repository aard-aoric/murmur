# Murmur

A native client for macOS and Linux that runs the Aardwolf MUSHclient package and other
MUSHclient plugins without Windows or Wine. It re-implements MUSHclient's Lua API in Qt 6 and C++;
MUSHclient's own source (github.com/nickgammon/mushclient) and Fiendish's fork that the Aardwolf
package ships (github.com/fiendish/mushclient) are the behaviour reference.

This repository holds only Murmur itself. The plugins come from the Aardwolf MUSHclient package,
which you download separately and import.

Murmur was written mostly with Claude (Anthropic's AI), as a way to give back to the Aardwolf
community. It is provided as is, under the MIT licence. Issues and reports are welcome, but no
support or fixes are promised.

**Contents:** [Where it runs](#where-it-runs) · [Install](#install) · [Using Murmur](#using-murmur) ·
[Plugins](#plugins) · [Not supported yet](#not-supported-yet) · [Development](#development)

## Where it runs

| System | Status |
|---|---|
| macOS, Apple Silicon | tested, played on daily |
| Ubuntu 24.04, arm64 and x86_64 | offline tests pass; played live on arm64 in Docker (virtual screen, no sound) |
| macOS on Intel, Fedora, Arch | **untested**: the scripts are written but never run. If you try one, please open an issue saying whether it worked |

With a VNC viewer such as noVNC, a Linux setup can be played from a phone's browser; this
repository does not include it. **Warning:** a VNC session controls your logged-in character, so
keep its port on your own network with a password, never open to the internet.

## Install

```
 1 tools             2 get Murmur          3 build               4 import              5 play
 terminal, git  ──►  + the package   ──►   quick-start/     ──►  quick-start/    ──►   ./run.sh
 (macOS: brew)       (_no_install.zip)     <system>.sh           import.sh
```

### 1. Tools

Murmur is built on your own computer from this source, so it needs a few tools first. Skip
anything you already have.

**macOS** (Apple Silicon; Intel untested)

1. **Open Terminal**: press Cmd+Space, type `Terminal`, press Return. Every command below goes there.
2. **Install Homebrew**, the package manager that installs Qt, CMake and Ninja for Murmur:

   ```sh
   /bin/bash -c "$(curl -fsSL https://raw.githubusercontent.com/Homebrew/install/HEAD/install.sh)"
   ```

   - It asks for your Mac password (nothing shows while you type) and installs Apple's
     **Xcode Command Line Tools** (compilers and `git`) too if they are missing. That download
     can take a while. You do not need the full Xcode app.
   - At the end it prints **Next steps**: run the commands it lists there, so Terminal can find `brew`.
3. **Check**: `brew --version` and `git --version` both print a version.

**Linux**

1. **Open a terminal** from your desktop's app menu.
2. **Install git** (the build scripts install everything else). Your account needs `sudo` rights:
   the build scripts install packages with it.

   | System | Command |
   |---|---|
   | Debian, Ubuntu | `sudo apt install git` |
   | Fedora | `sudo dnf install git` |
   | Arch, Manjaro, EndeavourOS | `sudo pacman -S git` |

### 2. Get Murmur and the Aardwolf package

```sh
git clone https://github.com/aard-aoric/murmur.git
cd murmur
```

Run every later command from this `murmur` folder.

Then download the **Aardwolf MUSHclient package** from
[github.com/fiendish/aardwolfclientpackage/releases/latest](https://github.com/fiendish/aardwolfclientpackage/releases/latest):
the file ending in **`_no_install.zip`** (for example `Aardwolf_MUSHclient_r2382_no_install.zip`),
not the `.exe`. Leave it zipped. Murmur was tested with r2382.

### 3. Build

Run the script for your system. It installs Qt 6, CMake, Ninja and the rest, then builds Murmur.

| System | Script |
|---|---|
| macOS | `quick-start/macos.sh` |
| Debian, Ubuntu | `quick-start/debian-ubuntu.sh` |
| Fedora (untested) | `quick-start/fedora.sh` |
| Arch, Manjaro, EndeavourOS (untested) | `quick-start/arch.sh` |
| anything else | install Qt 6 (Widgets, Network, Multimedia), CMake, Ninja, SQLite 3, zlib, rsync, unzip, then `quick-start/build.sh` |

### 4. Import the package

```sh
quick-start/import.sh ~/Downloads/Aardwolf_MUSHclient_r2382_no_install.zip
```

**Moving from MUSHclient?** Give it your MUSHclient folder instead of the zip: it also copies the
mapper database, preferences, every plugin's saved settings and your auto-login. It only reads
from that folder.

| Command | Does |
|---|---|
| `quick-start/import.sh <zip or folder>` | first import: copies what is not there yet |
| `quick-start/import.sh <zip or folder> --code` | refresh plugins, `lua/`, `socket/`, `sounds/`; Murmur's data stays |
| `quick-start/import.sh <zip or folder> --force` | refresh everything, data too (replaces Murmur's data) |

### 5. Play

`./run.sh`. With a fresh package, type your character name and password when the game asks (the
package's world file has no login saved).

**Updating Murmur:** **Check for Updates...** (in the **Murmur** menu on macOS, **Help** on Linux)
lists what is new on GitHub and offers to get it (`git pull --ff-only`: it never overwrites your
own changes); then quit and start Murmur again, which rebuilds what changed. From a terminal:
`git pull`, then `./run.sh`.

**Moved the `murmur` folder?** CMake will not build in the old `build` folder: delete `build`, run
`quick-start/build.sh`, and `quick-start/shortcut.sh` again if you use the Desktop shortcut.

**Desktop shortcut** (optional): `quick-start/shortcut.sh` puts a **Murmur** icon on your Desktop
that starts `./run.sh` without a terminal. Run it again if you move the `murmur` folder.

| System | Makes |
|---|---|
| macOS | `~/Desktop/Murmur.app`: says so instead of starting a second copy; `run/last-launch.log` has the output if it does not start. The first time, click **Open** if macOS asks. For an icon: copy an image, select the app, **File > Get Info**, click the small icon at the top, paste |
| Linux (untested) | a menu entry and a Desktop icon (`murmur.desktop`); on GNOME, right click the Desktop icon once, **Allow Launching** |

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
| Host and port | **Connection > Connection Settings...** (Aardwolf: `aardmud.org`, port 23, 4000 or 4010), for example when port 23 is blocked where you are | `[world]` `host=`, `port=` |
| Input bar above the output (touch screens: a screen keyboard covers the bottom) | | `[display]` `input_position=top` |
| Wider scroll bar, easier to grab with a finger | | `[display]` `scrollbar_width=28` |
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

**Configure > Keys...**: the numpad keys' commands, with and without Ctrl, a **Keypad on** box, and
the keys plugins use (a plugin's key wins over the keypad).

**Configure > Macros...**: a command for each F-key MUSHclient offers (F2 to F12, with Shift or
Ctrl), and what the key does with it: send it now, replace the command line, or insert it at the
cursor. The world file's other macros (look, say, ...: MUSHclient's Game menu items) are kept as
they are but not used.

**Configure > Connecting...**: the auto-login: character name, password, how to log in, and text
to send after logging in. This is what Murmur types for you; your password in the game is changed
in the game (`password <old> <new>`), then here. The world file keeps the password in base64, as
MUSHclient does: scrambled, not encrypted.

From a plugin or the command line: `DoCommand("ConfigureAliases")`, `"ConfigureTriggers"`,
`"ConfigureTimers"`, `"ConfigureKeypad"`, `"ConfigureMacros"`, `"ConfigureNameAndPassword"`,
`"TestTrigger"`; `DoCommand("MacroF2")`, `"MacroShiftF2"`, `"MacroCtrlF2"` press a macro's key.

### Notepads

Plugins can open notepads (`AppendToNotepad`, `ReplaceNotepad`, ...): text windows of their own,
for example the Aardwolf package's VI plugins. Closing one that changed offers to save it, unless
its plugin turned that off; quitting Murmur does not ask.

### Right-click menu

Right click on the text: Copy, Copy as HTML (coloured text, or its HTML source in a plain editor),
the plugins' menu items (aliases with `menu="y"`, which MUSHclient shows on Ctrl+click, e.g. the
Aardwolf package's Copy With Colour), Select All, Find... / Find Next (searches up from the
bottom, Cmd/Ctrl F and G), the font items and Plugins....

### Keys

- **Keypad:** the numpad keys set in the world file's keypad (MUSHclient's keypad settings: 8 north,
  2 south, 5 look, ...) run their commands as if typed. Change them, or turn them off, in
  **Configure > Keys...**.
- **Macros:** the F-keys set in **Configure > Macros...**. On a Mac laptop, hold Fn for the F-keys,
  unless they are set as standard function keys in the keyboard settings.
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

## Not supported yet

- Only Lua plugins run (no VBScript, no Windows DLLs).
- The world file's named macros (look, say, quit, ...) are kept but not used: Murmur has no Game
  menu for them.
- Accepted but ignored, with a one-time warning: `WindowFilter`, `WindowCreateImage`,
  `WindowTransformImage`, `WindowMergeImageAlpha`, `WindowGetImageAlpha`.
- r2382's synthetic input bar (a multi-line command box): the layout plugin says so at start and
  you keep the normal input line.

## Development

`tests/client_test.sh` runs an offline test against a fake MUD (two sessions; needs the import,
step 4). What changed in each release: [CHANGELOG.md](CHANGELOG.md).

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
| `src/ConfigDialog.*` | the Configuration window (aliases, triggers, timers and their tests, keys, connecting) |
| `src/PluginCheck.*` | the plugin test (`--check`) |
| `src/Telnet.*` | socket + IAC/SB parsing |
| `src/Ansi.*` | colour codes to styled runs |
| `src/LuaApi.*` | the MUSHclient functions (`Note`, `CallPlugin`, ...) |
| `src/LuaView.cpp` | command line, output selection, scrolling, `Accelerator`, status bar, fonts |
| `src/LuaWindows.cpp` | `Window*`, options, sounds, logging, line info |
| `src/LuaAsync.cpp` | `llthreads2` for the package's `async.lua` (background HTTP) |
| `src/LuaRex.cpp` | the `rex` (PCRE) library |
| `src/LuaUtil.*` | helpers shared by the Lua API files |
| `src/WinCompat.*` | Windows functions plugins call through LuaJIT's `ffi.C` |
| `src/MiniWindow.*` | one miniwindow (drawing), port of MUSHclient's CMiniWindow |
| `src/miniwin_flags.inc` | the `miniwin` table, generated from MUSHclient's source |
| `src/error_codes.inc` | generated from MUSHclient's `help.db` |
| `src/templates/` | the Plugins window's **New...** template |
| `third_party/` | LuaJIT 2.1, LPeg, lsqlite3, LuaSocket - see `third_party/README.md` |
