# Playing Murmur from a phone (VNC)

How to see and play a Murmur that runs somewhere else (in Docker, on another computer) from a
phone's browser, with noVNC. Setting up the container first: [HELP-DOCKER.md](HELP-DOCKER.md).

**Contents:** [Read this first: safety](#read-this-first-safety) · [Connect](#connect) ·
[Reaching it away from home](#reaching-it-away-from-home) · [Using it with fingers](#using-it-with-fingers) ·
[Murmur settings for a phone](#murmur-settings-for-a-phone) · [Touch tweaks for noVNC](#touch-tweaks-for-novnc) ·
[x11vnc options](#x11vnc-options) · [Problems](#problems)

## Read this first: safety

Whoever opens the VNC page plays your logged-in character, and can run scripts in Murmur (the
script prefix, the Plugins window) inside the container.

| Risk | What to do |
|---|---|
| noVNC is plain `http`: the password and everything typed cross the network unencrypted | Use it only on your own network or over a private network such as Tailscale (below). Never open the port to the internet (no router port forwarding). |
| VNC passwords are short (8 characters at most) | Do not rely on the password alone; limit who can reach the port at all. |
| `-p 6080:6080` opens the port on every network the computer is on (a café, a work network) | Publish it on one address only: `127.0.0.1` (this computer), your home network address, or your Tailscale address (below). |

## Connect

1. Start the container ([HELP-DOCKER.md](HELP-DOCKER.md#4-run-and-stop)) with the port on an
   address the phone can reach, for example your computer's address on your home Wi-Fi:
   `-p 192.168.1.20:6080:6080`.
2. On the phone, open `http://192.168.1.20:6080/vnc.html` (your computer's address), tap
   **Connect**, type the VNC password.
3. For full screen: **Share > Add to Home Screen** (iPhone Safari; other phones: the browser's
   "install" or "add to home screen"), and open it from that icon. The address bar is gone, and the
   whole screen is Murmur's.

Make the container's `SIZE` the shape of the phone's screen, upright or on its side
([HELP-DOCKER.md](HELP-DOCKER.md#good-to-know)). noVNC's side panel (the small tab at the left)
has **Settings > Scaling Mode**: **Local Scaling** fits Murmur's screen to the phone's.

## Reaching it away from home

A private network app such as [Tailscale](https://tailscale.com) gives the computer and the phone
fixed addresses that work from any network, encrypted, and reachable only by your own devices.

```
 phone (mobile data, any Wi-Fi)                         computer with the container
 +-------------+     Tailscale (encrypted, only your devices)     +--------------------+
 |  browser    | -----------------------------------------------> | 100.x.y.z:6080     |
 |  noVNC page |                                                  |  -> noVNC -> Murmur|
 +-------------+                                                  +--------------------+
```

1. Install Tailscale on the computer and the phone, signed in to the same account.
2. Find the computer's Tailscale address (it starts with `100.`): `tailscale ip -4`.
3. Publish the port on that address only: `-p 100.x.y.z:6080:6080`.
4. On the phone (Tailscale on): `http://100.x.y.z:6080/vnc.html`.

The computer must be awake: a sleeping computer drops the game connection and the page.

## Using it with fingers

| You do | Murmur gets |
|---|---|
| Tap | a left click |
| Long press | a right-click (noVNC's default; the tweaks below make it a long left press) |
| Two-finger tap | a right-click |
| Two-finger swipe up or down | the mouse wheel |
| One-finger drag | a mouse drag; with `touch_scroll=on` (below), it scrolls the output instead |
| noVNC side panel > **Show Keyboard** | the phone's keyboard; typing goes to Murmur's input bar |
| noVNC side panel > extra keys | Esc, Tab, Ctrl and Alt, which a phone keyboard lacks |

## Murmur settings for a phone

In the container's client folder, `murmur.ini`, section `[display]`. What each one does:
[HELP.md](HELP.md#settings).

```ini
[display]
input_position=top
scrollbar_width=28
tooltips=off
mouse_pointer=off
touch_scroll=on
output_font_size=10
```

| Setting | Why on a phone |
|---|---|
| `input_position=top` | the keyboard covers the bottom of the screen |
| `scrollbar_width=28` | a scroll bar a finger can hold |
| `tooltips=off` | a tap is also a hover, and the tip covers the small screen |
| `mouse_pointer=off` | the pointer stays where the last tap was, on top of the text |
| `touch_scroll=on` | one finger scrolls the output; a tap that just misses a button still hits it |

## Touch tweaks for noVNC

noVNC's defaults are made for a mouse. These lines in the `Dockerfile` (before `WORKDIR`) change
four numbers in noVNC's files; each checks that it worked, so a newer noVNC makes the build stop
instead of silently skipping it. They fit Ubuntu 24.04's noVNC (1.3).

```dockerfile
# two-finger swipe: one wheel step per 15 px of finger travel (default 50: very slow)
RUN sed -i 's/^const GESTURE_SCRLSENS = 50;/const GESTURE_SCRLSENS = 15;/' /usr/share/novnc/core/rfb.js \
 && grep -q 'GESTURE_SCRLSENS = 15;' /usr/share/novnc/core/rfb.js
# a second tap within 50 px counts as a double tap and lands on the first tap's spot: close buttons
# (a keypad) ran the previous button again. 10 px
RUN sed -i 's/^const DOUBLE_TAP_THRESHOLD = 50;/const DOUBLE_TAP_THRESHOLD = 10;/' /usr/share/novnc/core/rfb.js \
 && grep -q 'DOUBLE_TAP_THRESHOLD = 10;' /usr/share/novnc/core/rfb.js
# a drag starts after 10 px of finger travel (default 50: a slow drag became a long press)
RUN sed -i 's/^const GH_MOVE_THRESHOLD = 50;/const GH_MOVE_THRESHOLD = 10;/' /usr/share/novnc/core/input/gesturehandler.js \
 && grep -q 'GH_MOVE_THRESHOLD = 10;' /usr/share/novnc/core/input/gesturehandler.js
# a long press is a long left press, not a right-click (a two-finger tap stays the right-click)
RUN sed -i 's/_handleMouseButton(pos.x, pos.y, \(true\|false\), 0x4);/_handleMouseButton(pos.x, pos.y, \1, 0x1);/' /usr/share/novnc/core/rfb.js \
 && [ "$(grep -c 'pos.y, \(true\|false\), 0x1);' /usr/share/novnc/core/rfb.js)" = 4 ]
```

After changing them, the phone's browser may keep its old copies of noVNC's files for a long time.
If a tweak seems not to work, clear that site's data in the browser's settings, then open the page
again.

## x11vnc options

The options in [HELP-DOCKER.md](HELP-DOCKER.md#2-the-two-files)'s `inside.sh`:

| Option | Why |
|---|---|
| `-localhost` | VNC itself is reachable only inside the container; the outside reaches it through noVNC |
| `-forever -shared` | the screen stays up when the browser disconnects, and more than one viewer may watch |
| `-skip_lockkeys` | a viewer's Caps Lock could leave the screen stuck in capitals; capitals still arrive as typed |
| `-defer 10 -wait 10` | screen changes reach the phone sooner (default 20 ms each), smoother scrolling and dragging |

## Problems

| Problem | Try |
|---|---|
| The page does not load on the phone | Same network (or Tailscale on)? The port published on the address you typed (`docker ps` shows it)? The computer awake? |
| The game link drops when the computer changes network | **Connection > Connect** in Murmur. |
| The keyboard covers the input bar | `input_position=top` (above). |
| Typing comes out in capitals | Start x11vnc with `-skip_lockkeys`. |
| A dialog has no close button | There is no window frame on the virtual screen: press Esc (noVNC side panel > extra keys). Murmur shrinks dialogs that would not fit the screen. |
| Everything is tiny | noVNC **Settings > Scaling Mode > Local Scaling** shrinks a big screen to fit; a `SIZE` closer to the phone's own shape needs less shrinking. |
| No sound | The container has no speakers; see Sound in [HELP-DOCKER.md](HELP-DOCKER.md#good-to-know). |
