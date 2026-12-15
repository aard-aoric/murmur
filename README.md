# Murmur

A native client for macOS and Linux that runs the Aardwolf MUSHclient
package and other MUSHclient plugins without Windows or Wine. It re-implements MUSHclient's Lua
API in Qt 6 and C++; MUSHclient's own source (github.com/nickgammon/mushclient) and Fiendish's
fork that the Aardwolf package ships (github.com/fiendish/mushclient) are the behaviour reference.

This repository holds only Murmur itself. The plugins come from the Aardwolf MUSHclient package,
which you download separately and import.

**Tested on:** macOS on Apple Silicon (played on daily), Ubuntu 24.04 on arm64 and x86_64 (the
offline tests). Murmur also runs on Linux: it was played live on Ubuntu 24.04 arm64 in Docker,
on a virtual screen without sound. **Untested:** macOS on Intel, Fedora, Arch. Their scripts are written but have
never been run; if you try one, please open an issue saying whether it worked.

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
   | Arch, Manjaro | `sudo pacman -S git` |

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
   not the `.exe`. Leave it zipped. Murmur was tested with r2382.

## Quick start

1. **Build Murmur** with the script for your system (installs Qt 6, CMake, Ninja and the rest):

   | System | Script |
   |---|---|
   | macOS | `quick-start/macos.sh` |
   | Debian, Ubuntu | `quick-start/debian-ubuntu.sh` |
   | Fedora (untested) | `quick-start/fedora.sh` |
   | Arch, Manjaro (untested) | `quick-start/arch.sh` |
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

### Plugins

Murmur has no plugins window (MUSHclient's File > Plugins) yet. Murmur only reads the world
file, so a lasting change is a text edit, made while Murmur is closed:

| To | Do this | After a restart |
|---|---|---|
| add a plugin | put its file in `run/client/worlds/plugins/` and add `<include name="File.xml" plugin="y" />` to the plugin list in `run/client/worlds/Aardwolf.mcl` | loaded |
| stop loading a plugin | delete its `<include ... />` line from `Aardwolf.mcl` | gone |
| keep a plugin from running | add its file name to `skip=` under `[plugins]` in `run/client/murmur.ini`: other plugins still see it installed, but nothing in it runs | skipped |

While Murmur runs, type Lua after the script prefix `\\\` (three backslashes) in the command
line. These calls last until Murmur quits. They take the plugin's id (the `id="..."` in its
file), not its name:

| Command line | Does |
|---|---|
| `\\\LoadPlugin("File.xml")` | load a file from `worlds/plugins/` |
| `\\\ReloadPlugin("<id>")` | close a plugin and load its file again (after editing it) |
| `\\\EnablePlugin("<id>", false)` | turn a plugin off (`true` turns it back on) |
| `\\\UnloadPlugin("<id>")` | unload a plugin |

A plugin that asks MUSHclient to save the world file so that a load lasts (`Save("")`) only saves
plugin state in Murmur: add the `<include ... />` line for that.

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
