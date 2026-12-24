# Murmur in Docker

How to run Murmur in a Docker container with a virtual screen, so it keeps playing on a computer
you are not sitting at, and you look at it from somewhere else. To see and play it from a phone's
browser: [HELP-VNC.md](HELP-VNC.md). Installing Murmur normally: [README.md](README.md).

This repository does not ship a ready-made container; this page has everything needed to build one.

**Contents:** [How it fits together](#how-it-fits-together) · [1. A client folder](#1-a-client-folder) ·
[2. The two files](#2-the-two-files) · [3. Build](#3-build) · [4. Run and stop](#4-run-and-stop) ·
[Good to know](#good-to-know)

## How it fits together

```
 any computer with Docker (a Mac, a Linux box, a home server)
 +------------------------------------------------------------------+
 |  container (Ubuntu 24.04)                                        |
 |                                                                  |
 |   Murmur  ---draws on--->  Xvfb :1  <---reads---  x11vnc :5900   |
 |     |                    (virtual screen)       (container only) |
 |     |                                                 |          |
 |     | game connection                     noVNC / websockify     |
 |     v                                          port 6080 --------+---> a browser
 |   aardmud.org                                                    |     (HELP-VNC.md)
 |                                                                  |
 |   /client  <--- your client folder, mounted from the computer    |
 +------------------------------------------------------------------+
```

- **Xvfb** is a screen that exists only in memory. Murmur draws on it as on a real one.
- **x11vnc** shares that screen over VNC, inside the container only.
- **noVNC** (with websockify) turns VNC into a web page on port 6080, so any browser is the viewer.
- **Your client folder** stays on the computer, mounted into the container: settings, plugin state
  and the mapper database survive rebuilding the container.

## 1. A client folder

Murmur needs a client folder with the Aardwolf package in it. Make one the normal way
([README.md](README.md), the import step), then give the container its own copy, so the desktop
client and the container never write to the same files:

```
cp -R run/client ~/murmur-docker-client
```

Never run two Murmurs on the same client folder at once, and never let two of them log in to the
same character.

## 2. The two files

Make an empty folder, for example `~/murmur-docker`, and put these two files in it.

**`Dockerfile`**

```dockerfile
FROM ubuntu:24.04
ENV DEBIAN_FRONTEND=noninteractive
RUN apt-get update && apt-get install -y build-essential cmake ninja-build qt6-base-dev qt6-multimedia-dev \
    libsqlite3-dev zlib1g-dev sqlite3 rsync unzip perl python3 \
    xvfb x11vnc fonts-dejavu-core && rm -rf /var/lib/apt/lists/*
RUN apt-get update && apt-get install -y --no-install-recommends novnc websockify && rm -rf /var/lib/apt/lists/*
WORKDIR /murmur
ADD src.tar /murmur/
RUN quick-start/build.sh
COPY inside.sh /inside.sh
EXPOSE 6080
CMD ["sh", "/inside.sh"]
```

To make noVNC better for fingers, add the touch tweaks from [HELP-VNC.md](HELP-VNC.md#touch-tweaks-for-novnc)
before the `WORKDIR` line.

**`inside.sh`**: it starts the screen, VNC, noVNC and Murmur. It restarts Murmur if Murmur quits,
and passes `docker stop` on to Murmur, so Murmur saves before the container stops.

```sh
#!/bin/sh
SIZE=${SIZE:-400x860}
Xvfb :1 -screen 0 ${SIZE}x24 >/dev/null 2>&1 &
sleep 1
x11vnc -display :1 -localhost -forever -shared -quiet -skip_lockkeys -defer 10 -wait 10 \
       -passwd "$(cat /client/vnc-password)" >/dev/null 2>&1 &
websockify --web /usr/share/novnc 6080 localhost:5900 >/dev/null 2>&1 &
cd /client
stopping=
trap 'stopping=1; [ -n "$murmur" ] && kill -TERM "$murmur" 2>/dev/null' TERM INT
while [ -z "$stopping" ]; do
  DISPLAY=:1 /murmur/build/Murmur --size "$SIZE" &
  murmur=$!
  wait "$murmur"; wait "$murmur" 2>/dev/null
  [ -z "$stopping" ] && sleep 2
done
```

What the x11vnc options do: [HELP-VNC.md](HELP-VNC.md#x11vnc-options).

Put a VNC password in the client folder (VNC uses only the first 8 characters). This makes a
random one and shows it, so you can type it on the phone:

```
LC_ALL=C tr -dc 'A-Za-z0-9' </dev/urandom | head -c 8 > ~/murmur-docker-client/vnc-password
cat ~/murmur-docker-client/vnc-password; echo
```

## 3. Build

The image is built from Murmur's source. From your clone of the Murmur repository:

```
git archive -o ~/murmur-docker/src.tar HEAD
docker build -t murmur-docker ~/murmur-docker
rm ~/murmur-docker/src.tar
```

The first build installs Qt and compiles Murmur; on a slow mirror that can take half an hour. Later
builds after a Murmur update only redo the last steps. Build again after every `git pull`.

## 4. Run and stop

```
docker run -d --name murmur -e SIZE=400x860 -p 127.0.0.1:6080:6080 \
       -v ~/murmur-docker-client:/client murmur-docker
```

Then open `http://localhost:6080/vnc.html` on that computer, and type the VNC password. Reaching it
from a phone, and why the port above is open to this computer only: [HELP-VNC.md](HELP-VNC.md).

Stop it so that Murmur saves first (up to 30 seconds, then it is forced), and remove the container:

```
docker stop -t 30 murmur && docker rm murmur
```

## Good to know

| Topic | What to know |
|---|---|
| Screen size | `SIZE` is the virtual screen in pixels. Make it the shape of the device you look from: `400x860` fits a phone upright, `830x410` a phone on its side (iPhone sizes; others may differ). Murmur fills the whole screen. |
| Layout | Each size wants its own window layout. Use one client folder per size (for example a copy for upright and one for sideways), and arrange the miniwindows once in each. |
| Settings for touch screens | `murmur.ini` in the client folder: [HELP-VNC.md](HELP-VNC.md#murmur-settings-for-a-phone). |
| Editing state files by hand | Only while the container is stopped: Murmur writes them when it quits and would overwrite your edits. |
| Murmur quits by itself | `inside.sh` starts it again after 2 seconds; the container keeps running. |
| Sound | The container has no speakers. Murmur can write each sound to a cue file for another program to play (`[sound]` `cue_file=` in [HELP.md](HELP.md#settings)); a page that plays them on the phone is not included. |
| Fonts | Only the fonts installed in the image exist inside it. Add a font package to the `Dockerfile` (for example `fonts-liberation`), or copy `.ttf` files into the client folder and install them in `inside.sh` before Murmur starts. |
| Builds that redo everything | `ubuntu:24.04` changes when Ubuntu updates it, and then every step is rebuilt. To avoid that, pin it: `docker buildx imagetools inspect ubuntu:24.04` prints a `Digest:`; write `FROM ubuntu:24.04@sha256:<that digest>`. |
