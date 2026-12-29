# Murmur

A native client for macOS and Linux that runs the Aardwolf MUSHclient package and other
MUSHclient plugins without Windows or Wine. It re-implements MUSHclient's Lua API in Qt 6 and C++;
Its behaviour reference is Fiendish's MUSHclient (github.com/fiendish/mushclient), the one the Aardwolf
package ships; Nick Gammon's original (github.com/nickgammon/mushclient) only where the fork has no
changes.

This repository holds only Murmur itself. The plugins come from the Aardwolf MUSHclient package,
which you download separately and import.

Murmur was written mostly with Claude (Anthropic's AI), as a way to give back to the Aardwolf
community. It is provided as is, under the MIT licence. Issues and reports are welcome, but no
support or fixes are promised.

**Contents:** [Where it runs](#where-it-runs) · [Install](#install) · [Using Murmur](#using-murmur) ·
[Not supported yet](#not-supported-yet) · [Development](#development)

## Where it runs

| System | Status |
|---|---|
| macOS, Apple Silicon | tested, played on daily |
| Ubuntu 24.04, arm64 and x86_64 | offline tests pass; played live on arm64 in Docker (virtual screen, no sound) |
| Arch | tested by a player: runs and plays; the keypad and F1/F6 macros were fixed in 0.21.2. Sound: Murmur crashed when a sound played, and with GStreamer (0.21.3) stayed silent on every output; **View > Sound Output > paplay** (0.24.0) plays the sounds. A day of play with paplay since then: stable, no crashes so far (player report, 29 Dec) |
| macOS on Intel, Fedora | **untested**: the scripts are written but never run. If you try one, please open an issue saying whether it worked |

With a VNC viewer such as noVNC, a Linux setup can be played from a phone's browser: how to set it
up is in [HELP-DOCKER.md](HELP-DOCKER.md) and [HELP-VNC.md](HELP-VNC.md). **Warning:** a VNC session controls your logged-in character, so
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
| Arch, Manjaro, EndeavourOS | `quick-start/arch.sh` |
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
**About Murmur** (same menu) shows the version you have, with links to this page, the
[CHANGELOG](CHANGELOG.md) and [HELP.md](HELP.md).

**Moved the `murmur` folder?** CMake will not build in the old `build` folder: delete `build`, run
`quick-start/build.sh`, and `quick-start/shortcut.sh` again if you use the Desktop shortcut.

**Desktop shortcut** (optional): `quick-start/shortcut.sh` puts a **Murmur** icon on your Desktop
that starts `./run.sh` without a terminal. Run it again if you move the `murmur` folder.

| System | Makes |
|---|---|
| macOS | `~/Desktop/Murmur.app`: says so instead of starting a second copy; `run/last-launch.log` has the output if it does not start. The first time, click **Open** if macOS asks. For an icon: copy an image, select the app, **File > Get Info**, click the small icon at the top, paste |
| Linux (untested) | a menu entry and a Desktop icon (`murmur.desktop`); on GNOME, right click the Desktop icon once, **Allow Launching** |

## Using Murmur

Menus, settings, aliases and triggers, keys, plugins and testing a plugin: see [HELP.md](HELP.md).

## Not supported yet

- Only Lua plugins run (no VBScript, no Windows DLLs).
- The world file's named macros without a key in MUSHclient (east, down, say, who, ...) are kept but
  not used.
- Accepted but ignored, with a one-time warning: `WindowFilter`, `WindowCreateImage`,
  `WindowTransformImage`, `WindowMergeImageAlpha`, `WindowGetImageAlpha`.
- Changing the ANSI colours (Configure > ANSI Colours, `SetNormalColour`) colours new text only;
  MUSHclient recolours the text already on the screen too.
- Logging: no HTML or raw logs, no file preamble/postamble or line postambles, no File > Log Session
  menu (scripts log with `OpenLog`; Configure > Logging has the rest).
- r2382's floating input bar (`aard input`) works, but with one line: Murmur's input bar does not
  wrap a long command onto more lines as MUSHclient's does.
- MUSHclient script functions not there yet (a plugin that calls one gets a Lua error):
  - chat between clients (`Chat*`, `GetChatList`, ...);
  - MUSHclient's own auto-mapper and speed walk helpers (`AddToMapper`, `EnableMapping`,
    `GetMappingString`, `EvaluateSpeedwalk`, `ReverseSpeedwalk`, ...);
  - UDP (`UdpSend`, `UdpListen`, ...), spell check (`SpellCheck*`), the info bar (`Info*`,
    `ShowInfoBar`);
  - several worlds and window placement (`GetWorld`, `Open`, `Activate`, `MoveMainWindow`,
    `SetMainTitle`, `Transparency`, ...);
  - smaller ones: `GetConnectDuration`, `GetReceivedBytes`, `GetSentBytes`, `GetHostName`,
    `WorldAddress`, `WorldPort`, `GetCurrentValue`, `GetDefaultValue`, `PushCommand`,
    `SelectCommand`, `DeleteCommandHistory`, `SetInputFont`, `SetOutputFont`, `PlaySoundMemory`,
    `NoteColourRGB`, `NoteColourName`, `MapColour`, `FixupHTML`, `Metaphone`, `EditDistance`,
    `GenerateName`, ...;
  - in `utils`: `utf8sub`, `utf8encode`, `utf8decode`, `xmlread`, `info`, `functionlist`, ...;
    and the `bc` (big number) library.

  The full list of MUSHclient's functions is in Fiendish's
  [`scripting/lua_methods.cpp`](https://github.com/fiendish/mushclient/blob/master/scripting/lua_methods.cpp).

## Development

`tests/client_test.sh` runs an offline test against a fake MUD (several sessions; needs the import,
step 4). Where things are in `src/`: [HELP.md](HELP.md#source-layout). What changed in each version:
[CHANGELOG.md](CHANGELOG.md). The version number is set in `CMakeLists.txt` only; `Murmur --version` prints it.
