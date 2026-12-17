# Murmur

A native client for macOS and Linux that runs the Aardwolf MUSHclient
package and other MUSHclient plugins without Windows or Wine. It re-implements MUSHclient's Lua
API in Qt 6 and C++; MUSHclient's own source (github.com/nickgammon/mushclient) and Fiendish's
fork that the Aardwolf package ships (github.com/fiendish/mushclient) are the behaviour reference.

This repository holds only Murmur itself. The plugins come from the Aardwolf MUSHclient package,
which you download separately and import.

**Tested on:** macOS on Apple Silicon (played on daily), Ubuntu 24.04 on arm64 and x86_64 (the
offline tests). Murmur also runs on Linux: it was played live on Ubuntu 24.04 arm64 in Docker,
on a virtual screen without sound. With a VNC viewer such as noVNC, that setup can be played from
a phone's browser; this repository does not include it. **Warning:** a VNC session controls your
logged-in character, so keep its port on your own network with a password, never open to the
internet.

**Untested:** macOS on Intel, Fedora, Arch. Their scripts are written but have never been run;
if you try one, please open an issue saying whether it worked.

**About:** Murmur was written mostly with Claude (Anthropic's AI), as a way to give back to the
Aardwolf community. It is provided as is, under the MIT licence. Issues and reports are welcome,
but no support or fixes are promised.

```
 Before you start          Quick start
 ───────────────           ───────────────────────────────────────────────
 terminal, git,      ──►   1 build  ──►  2 import the package  ──►  3 play
 (macOS: Homebrew)         quick-start/<your system>.sh   import.sh   ./run.sh
```

## Before you start

Murmur is built on your own computer from this source, so it needs a few tools first. Skip
anything you already have.

### macOS (Apple Silicon; Intel untested)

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

### Linux

1. **Open a terminal** from your desktop's app menu.
2. **Install git** (the quick-start scripts install everything else):

   | System | Command |
   |---|---|
   | Debian, Ubuntu | `sudo apt install git` |
   | Fedora | `sudo dnf install git` |
   | Arch, Manjaro, EndeavourOS | `sudo pacman -S git` |

   Your account needs `sudo` rights: the quick-start scripts install packages with it.

### Everyone: get Murmur and the Aardwolf package

1. **Get Murmur:**

   ```sh
   git clone https://github.com/aard-aoric/murmur.git
   cd murmur
   ```

   Run every later command from this `murmur` folder.
2. **Download the Aardwolf MUSHclient package**: from
   [github.com/fiendish/aardwolfclientpackage/releases/latest](https://github.com/fiendish/aardwolfclientpackage/releases/latest),
   get the file ending in **`_no_install.zip`** (for example `Aardwolf_MUSHclient_r2382_no_install.zip`),
   not the `.exe`. Leave it zipped. Murmur was tested with r2382. Its new synthetic input bar
   (a multi-line command box) is not supported yet: the layout plugin says so at start and you
   keep the normal input line.

## Quick start

1. **Build Murmur** with the script for your system (installs Qt 6, CMake, Ninja and the rest):

   | System | Script |
   |---|---|
   | macOS | `quick-start/macos.sh` |
   | Debian, Ubuntu | `quick-start/debian-ubuntu.sh` |
   | Fedora (untested) | `quick-start/fedora.sh` |
   | Arch, Manjaro, EndeavourOS (untested) | `quick-start/arch.sh` |
   | anything else | install Qt 6 (Widgets, Network, Multimedia), CMake, Ninja, SQLite 3, zlib, rsync, unzip, then `quick-start/build.sh` |

2. **Import the package** you downloaded:

   ```sh
   quick-start/import.sh ~/Downloads/Aardwolf_MUSHclient_r2382_no_install.zip
   ```

   Moving from MUSHclient? Give it your MUSHclient folder instead of the zip: it also copies the
   mapper database, preferences, every plugin's saved settings and your auto-login. It only reads
   from that folder.

3. **Play:** `./run.sh`. With a fresh package, type your character name and password when the
   game asks (the package's world file has no login saved).

**Updating Murmur:** `git pull`, then `./run.sh` (it rebuilds what changed).

**Desktop shortcut** (optional): run this from the `murmur` folder, after step 2. It makes a
**Murmur** icon on your Desktop that starts `./run.sh` without a terminal, the same way.

macOS: a small app that refuses to start a second copy (two copies would write the same settings
files); `run/last-launch.log` has the output if it does not start.

```sh
osacompile -o ~/Desktop/Murmur.app -e "
set isRunning to do shell script \"pgrep -f '[M]urmur.app/Contents/MacOS/Murmur' >/dev/null && echo yes || echo no\"
if isRunning is \"yes\" then
	display dialog \"Murmur is already running.\" buttons {\"OK\"} default button \"OK\" with title \"Murmur\"
	return
end if
do shell script \"export PATH=/opt/homebrew/bin:\$PATH; cd '$PWD' && (nohup ./run.sh > run/last-launch.log 2>&1 < /dev/null &)\""
```

The first time, macOS may ask whether to allow it: click **Open** (or right click the icon, **Open**).
To give it an icon, copy any image, select the app, **File > Get Info**, click the small icon at the
top and paste. Moved the `murmur` folder? Run the command again from its new place.

Linux (untested): a menu entry and a Desktop icon.

```sh
mkdir -p ~/.local/share/applications
cat > ~/.local/share/applications/murmur.desktop <<EOF
[Desktop Entry]
Type=Application
Name=Murmur
Comment=Aardwolf MUD client
Exec="$PWD/run.sh"
Terminal=false
Categories=Game;
EOF
cp ~/.local/share/applications/murmur.desktop ~/Desktop/ && chmod +x ~/Desktop/murmur.desktop
```

On GNOME, right click the Desktop icon once and choose **Allow Launching**.

`run/client/` (not in git) is Murmur's client folder (`GetInfo(66)`): the package's plugins
(`worlds/plugins/`, `lua/`, `socket/`, `sounds/`), the world file, the mapper database,
preferences and plugin state. Murmur reads nothing from the package or MUSHclient afterwards.

| Command | Does |
|---|---|
| `quick-start/import.sh <zip or folder>` | first import: copies what is not there yet |
| `quick-start/import.sh <zip or folder> --code` | refresh plugins, `lua/`, `socket/`, `sounds/`; Murmur's data stays |
| `quick-start/import.sh <zip or folder> --force` | refresh everything, data too (replaces Murmur's data) |
| `tests/client_test.sh` | offline test against a fake MUD (two sessions; needs step 2) |

Fonts: `run/client/murmur.ini` `[display]` overrides the world file's fonts, sizes in MUSHclient
units (12 looks like MUSHclient's 12):

```ini
[display]
output_font=Andale Mono
output_font_size=12
; input_font=..., input_font_size=... for the command line
```

**View > Font...**, **Bigger Text** (Cmd/Ctrl +) and **Smaller Text** (Cmd/Ctrl -) change the output font
while you play; the choice is kept in `run/client/window.ini` and wins over `murmur.ini`.

**Connection > Connection Settings...** sets the host and port (Aardwolf: `aardmud.org`, port 23,
4000 or 4010), for example when port 23 is blocked where you are. The choice is kept in
`run/client/window.ini` and wins over the world file and `murmur.ini` (`[world] host=`, `port=`).

Right click on the text: Copy, Copy as HTML (coloured text, or its HTML source in a plain editor),
the plugins' menu items (aliases with `menu="y"`, which MUSHclient shows on Ctrl+click, e.g. the
Aardwolf package's Copy With Colour), Select All, Find... / Find Next (searches up from the
bottom, Cmd/Ctrl F and G), the font items and Plugins....

### Plugins

**Plugins > Plugins...** lists every loaded plugin, like MUSHclient's File > Plugins:

| In the window | Does | After a restart |
|---|---|---|
| the **On** checkbox | turns a plugin off or on | stays off or on |
| **Add...** | loads a plugin file | loaded again |
| **Remove** | unloads the selected plugin | not loaded |
| **Reload** | loads the selected plugin's file again (after editing it) | |
| **Info** (or a double click) | shows the plugin's description | |

Murmur keeps these choices in `run/client/plugins.ini` and never changes the world file. At
start it loads the world file's plugins, minus the ones removed, plus the ones added, then turns
off the ones switched off. To go back to the world file's list, delete `plugins.ini`.

**Plugins > Save Plugin State** saves every plugin's state now (their saved variables), like
saving in MUSHclient. Murmur also saves it when it quits, including on `SIGTERM` or `SIGINT`
(`docker stop`, `kill`, Ctrl+C in a terminal); only a client that is killed outright or crashes
loses what plugins changed since their last save.

Other ways, in text files (while Murmur is closed):

- add or drop an `<include name="File.xml" plugin="y" />` line in the plugin list of
  `run/client/worlds/Aardwolf.mcl`
- add a file name to `skip=` under `[plugins]` in `run/client/murmur.ini`: other plugins still
  see it installed, but nothing in it runs (for Windows-only plugins)

From a plugin or the command line (Lua after the script prefix `\\\`, three backslashes),
until Murmur quits: `LoadPlugin("File.xml")` loads a file; `ReloadPlugin("<id>")`,
`EnablePlugin("<id>", false)` and `UnloadPlugin("<id>")` take the plugin's id (the `id="..."` in
its file), not its name. A plugin that saves the world file so that a load lasts (`Save("")`)
only saves plugin state in Murmur: use Add... for that.

Not implemented yet (a plugin that calls them gets a one-time warning): `WindowFilter`,
`WindowCreateImage`, `WindowImageOp`, `WindowTransformImage`, `WindowMergeImageAlpha`,
`WindowGetImageAlpha`. Only Lua plugins run (no VBScript, no Windows DLLs).

## Layout

| Path | What |
|---|---|
| `src/Telnet.*` | socket + IAC/SB parsing |
| `src/Ansi.*` | colour codes to styled runs |
| `src/World.*` | lines, triggers, aliases, commands, telnet options, plugin list |
| `src/Plugin.*` | plugin XML + one Lua state per plugin |
| `src/LuaApi.*` | the MUSHclient functions (`Note`, `CallPlugin`, ...) |
| `src/LuaWindows.cpp` | `Window*`, options, sounds, logging, line info |
| `src/LuaRex.cpp` | the `rex` (PCRE) library |
| `src/LuaUtil.*` | helpers shared by the Lua API files |
| `src/MiniWindow.*` | one miniwindow (drawing), port of MUSHclient's CMiniWindow |
| `src/OutputArea.*` | text + miniwindows, layout, hotspot mouse handling, menus |
| `src/miniwin_flags.inc` | the `miniwin` table, generated from MUSHclient's source |
| `src/error_codes.inc` | generated from MUSHclient's `help.db` |
| `third_party/` | LuaJIT 2.1, LPeg, lsqlite3, LuaSocket - see `third_party/README.md` |
