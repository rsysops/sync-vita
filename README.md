# VitaSync

Use a PS Vita with a Linux PC, over its USB cable. Cast the PC's screen and
sound to the Vita, over the cable or over Wi-Fi, with the Vita as the PC's
gamepad and touchscreen. Or see,
hear and control the Vita from the PC, and copy files to and from it, all from
the command line. VitaSync is a kernel plugin for the Vita, a
small Linux tool, `vitactl.py`, and an app for casting, VitaSync Cast.

<p align="center">
  <img src="docs/demo.webp" width="960" alt="The Vita's screen on a Linux PC, driven with vitactl.py: LiveArea, then a file sent over VitaShell's FTP">
</p>

<p align="center"><em>
  Fully automated: Claude drove the Vita with <code>vitactl.py</code>,
  from the LiveArea tour to the file sent over VitaShell's FTP, and recorded
  it with <code>vitactl.py record</code>. No hands on the Vita.
</em></p>

## Thanks

VitaSync stands on the work of:

- **xerpi**, [vita-udcd-uvc](https://github.com/xerpi/vita-udcd-uvc): the USB
  video plugin VitaSync grew from. It makes the Vita a USB camera through the
  system's USB device driver and converts the screen with the Vita's own
  hardware.
- **jeff**, [VitaSync](https://github.com/jeff20001-new/VitaSync): started
  VitaSync from that plugin, added control of the Vita over USB, and wrote a
  Windows app, which lives in his repository.
- **devnoname120**, [vitastream](https://github.com/devnoname120/vitastream):
  the technique and hardware values that keep the Vita's speaker playing while
  its sound goes to the PC.

## What it does

VitaSync does two things between a PS Vita and a **Linux** PC (only Linux,
for both). Casting works over the Vita's USB cable or over Wi-Fi; everything
else needs the cable.

### 1. Cast the Linux PC to the Vita

The Vita becomes a handheld screen for the PC: it streams the PC's picture and
sound, and sends its controls back, so you can play PC games on it or use the
desktop from the couch. It goes over the USB cable, or [over Wi-Fi](#wi-fi)
with nothing plugged in.

- **Picture:** the PC's screen, an area of it, or a video file, at 60 frames
  per second.
- **Sound:** the PC gets a "PSVita" sound output that plays on the Vita's
  speaker, headphones or Bluetooth headset.
- **Controls:** the Vita's buttons, sticks and touch screen reach the PC as a
  gamepad, a touchscreen, a mouse and a keyboard. Each control can be
  remapped.

It needs the VitaSync Cast app on the Vita. Casting the screen works in an X11
session, and under Wayland on KDE (see [Casting](#casting)).

### 2. Control the Vita from a Linux PC

Everything needed to use the Vita without touching it, from the Linux PC:

- **See:** the Vita shows up as an ordinary USB camera called "PSVita",
  about 60 frames per second at every size: screenshots, recordings,
  or live in ffplay, VLC or OBS.
- **Hear:** the Vita is also a USB sound card carrying everything it plays.
  The person holding the Vita still hears it.
- **Press:** buttons, both sticks, front and rear touch (one or two fingers),
  PS and volume.
- **Files:** list, copy, rename and delete files on the Vita, without
  VitaShell, even while a game runs.

Each of these is one `vitactl.py` command (see
[Controlling the Vita](#controlling-the-vita)), so the Vita can be driven by
hand, by a script (`vitactl.py run`, or any shell script), or by an LLM agent
such as Claude, as in the video above. The `vita-testing` skill
(see [For developers](#for-developers)) uses this to test homebrew on the Vita.

**VitaShell still works:** opening its USB transfer takes USB away from the
plugin, and the plugin takes it back by itself a few seconds after you close
it.

## Requirements

- A PS Vita that loads taiHEN plugins (HENkaku, henlo and the like).
- A Linux PC with Python 3 and `ffmpeg`. To cast the screen: `pactl`
  (PulseAudio or PipeWire), and either an X11 session with `xinput`, or a Wayland
  desktop that lets programs read its screen ([Wayland](#wayland)).
- Docker, only to build it yourself ([BUILD.md](BUILD.md)).
- The Vita's USB cable. To cast only, Wi-Fi is enough: the Vita and the PC on the
  same network.

## Quick start

Download every file of the
[latest release](https://github.com/rsysops/sync-vita/releases/latest) into
one folder on the PC, open a terminal in that folder, and run once:

```bash
chmod +x vitactl.py
```

To build VitaSync yourself instead, see [BUILD.md](BUILD.md).

### Cast the PC to the Vita

1. **Put the plugin on the Vita.** With VitaShell (USB transfer or FTP), copy
   `VitaSync.skprx` to `ur0:tai/`, open `ur0:tai/config.txt`, find the
   `*KERNEL` line near the top and add the plugin on the line just under it:

   ```
   *KERNEL
   ur0:tai/VitaSync.skprx
   ```

2. **Restart the Vita** (and run henlo, if that's how your plugins load).
   Wait about 40 s, with the USB cable plugged in.

3. **Let the PC talk to the Vita** (once):

   ```bash
   sudo cp 70-vitasync.rules /etc/udev/rules.d/
   sudo udevadm control --reload && sudo udevadm trigger
   ```

4. **Install the VitaSync Cast app:**

   ```bash
   ./vitactl.py push VitaSyncCast.vpk ux0:downloads/
   ```

   then, in VitaShell, open `ux0:downloads/` and install `VitaSyncCast.vpk`.

5. **Cast:** open VitaSync Cast on the Vita, then on the PC:

   ```bash
   ./vitactl.py cast start
   ```

   Stop with `./vitactl.py cast stop`. More in
   [Casting](#casting).

**Without the cable:** open VitaSync Cast with the cable unplugged, and run the same
`cast start`. The first time, the PC asks for the code the Vita shows
([Wi-Fi](#wi-fi)). If you never plug the Vita in, do steps 1 to 4 all the same, but
copy the two files with VitaShell's FTP.

### Control the Vita from the PC

1. Do steps 1 to 3 above (the plugin, a restart, the PC rule). The app is not
   needed.

2. **Check:** `./vitactl.py version` shows the plugin's version, the same
   as `vitactl.py`'s.

3. **Try it:**

   ```bash
   ./vitactl.py press CROSS       # press ×
   ./vitactl.py watch start       # start the video
   ./vitactl.py shot screen.png   # a picture of the Vita's screen
   ./vitactl.py watch stop
   ```

   More in [Controlling the Vita](#controlling-the-vita).

### Updating

Download the new release, then:

```bash
./vitactl.py push --yes VitaSync.skprx ur0:tai/VitaSync.skprx
```

and restart the Vita. For the app, install the new `VitaSyncCast.vpk` as the
first time. If `70-vitasync.rules` changed, install it again too. Always use the plugin, the app and `vitactl.py` of the same
release: `./vitactl.py version` shows the three versions (one release
version for all, from 2.0.0) and warns when they differ.

## Use

All commands are `./src/linux/vitactl.py <command>`; `--help` lists them all.
From the release files, that's `./vitactl.py <command>`.

`./src/linux/vitactl.py status` shows the devices, the video, the versions,
what the plugin reports (its build number, input, sound) and, during a
cast, how it goes. `./src/linux/vitactl.py version` shows only the
versions: `vitactl.py`'s, the plugin's and the app's.

### Casting

Open **VitaSync Cast** on the Vita. While it waits, its screen shows the main
commands and, at the bottom, the plugin's version, whether the PC is
connected, whether `watch` is capturing, and the Vita's Wi-Fi address. Then:

```bash
./src/linux/vitactl.py cast start                # the whole screen
./src/linux/vitactl.py cast start 1280x720+0+0   # an area, WxH+X+Y (X11 only)
./src/linux/vitactl.py cast start movie.mkv      # a video file, with its sound, in a loop
./src/linux/vitactl.py cast start --test         # a test pattern, beeping every second
./src/linux/vitactl.py cast measure              # once: how long the desktop takes to draw
./src/linux/vitactl.py cast stop
```

- **Picture:** H.264 at 960x544, scaled to fit with bars. The default
  encoder, x264, aims at `--bitrate` (default `8M`); `--encoder vaapi` uses
  an Intel GPU at a constant quality, `--qp` (default 24, lower is better).
  `--fps` sets the frame rate (default 60). The Vita shows each picture about
  0.1 s after the PC
  ([where that time goes](docs/PERFORMANCE.md#casting-pc-to-vita)).
  `watch` and an x264 cast together can starve the PC's CPU (the sound crackles, the picture falls
  behind): `cast start` and `watch start` warn; stop `watch` when you don't
  need it, or use `--encoder vaapi`.
- **Sound:** while the screen is cast, the PC's sound comes out of the Vita
  instead, on its speaker, headphones or Bluetooth headset. The PC has one more
  sound output for that, "PSVita", which is the default until `cast stop`; then
  yours comes back. You can pick another output during the cast: it stays.
  With `--no-default-sink`, the PC keeps its sound, and only the programs you
  send to "PSVita" are heard on the Vita. `--also-local` sends the PC's own output
  instead, which keeps playing on the PC: everything you hear on the PC
  also comes out of the Vita, about 0.1 s later (in the same room, put
  headphones on one of them). The PC's volume and mute don't reach the
  Vita, so muting the PC leaves the sound on the Vita alone; a change of
  the PC's output (headphones, a Bluetooth headset) is followed. A file
  brings its own sound. `--no-sound` leaves
  sound out; `--av-offset MS` (default 80; for a file 30, or 160 over Wi-Fi or
  with an ffmpeg older than 7, and up to 50 more for a film) is how long the
  Vita holds the sound back to match the picture. A Bluetooth headset adds its own delay
  (often 100 to 200 ms): with one, a lower value may sound better.
- **Controls:** while a cast plays, the PC has a gamepad and a touchscreen
  ("SONY PSVita" and "SONY PSVita Touchscreen"), and from plugin build 162 a
  mouse the sticks can move ("SONY PSVita Mouse"), a pointer for the long
  press (a second "SONY PSVita", absolute) and a keyboard ("SONY PSVita
  Keyboard"). A tap on the
  Vita clicks the same spot of the picture on the PC, a finger that moves
  drags, and a finger **held still for half a second right-clicks** there
  (Cinnamon and most X11 desktops have no long-press right-click of their
  own). As with any touchscreen, the desktop hides the mouse cursor while you
  use it. Until you change it (next point), SDL games see a standard
  controller:

| Vita | Linux | SDL (Xbox layout) |
|---|---|---|
| × ○ □ △ | `BTN_SOUTH` `BTN_EAST` `BTN_WEST` `BTN_NORTH` | A B X Y |
| L, R | `BTN_TL`, `BTN_TR` | shoulders |
| SELECT, START | `BTN_SELECT`, `BTN_START` | back, start |
| D-pad | hat | D-pad |
| left and right sticks | `ABS_X`/`ABS_Y`, `ABS_RX`/`ABS_RY` | sticks |
| rear touchpad, upper left / upper right | `BTN_TL2` / `BTN_TR2` | triggers (on or off) |
| rear touchpad, lower left / lower right | `BTN_THUMBL` / `BTN_THUMBR` | stick clicks |

- **Changing what the controls do:** each Vita control can be a gamepad
  button, a D-pad direction, a key or key combination, a mouse button (it
  clicks where the pointer is), or nothing at all (for the rear touchpad,
  which is easy to touch by accident). Each stick can stay a stick, move
  the pointer (`MOUSE`) or scroll (`SCROLL`: smoothly, in fractions of a
  notch, up/down and left/right), at `STICK_SPEED`. The map lives in `~/.config/vitasync/cast-map.conf`:
  `[default]`, then profiles that change some of its lines. Three ways to
  edit it:

  ```bash
  ./src/linux/vitactl.py map edit            # a window: a list per control, or "Press…"
  ./src/linux/vitactl.py map learn desktop   # press a Vita control, then a key or click on the PC
  nano ~/.config/vitasync/cast-map.conf      # by hand: CONTROL = TARGET, e.g. START = KEY_ESC
  ```

  The first two start from `src/linux/cast-map.example.conf`, which lists
  every control and target and has a `desktop` profile (right stick moves
  the pointer, left stick scrolls, L and R click, START is Esc, the D-pad is
  the arrow keys, PS is Super, rear touchpad off). Then:

  ```bash
  ./src/linux/vitactl.py cast start --map desktop   # cast with a profile
  ./src/linux/vitactl.py cast map default           # switch while casting
  ./src/linux/vitactl.py cast map --show            # what each control does now
  ```

  Or from the Vita, while casting: hold START + SELECT for 1 s. The app's
  menu lists the profiles; ↑ and ↓ move, × picks one, ○ closes (or tap; a
  long list scrolls with the finger). The picture goes on behind it, and the
  PC gets none of the controls meanwhile. Turn on **Remember last
  profile** there to start the next casts with the profile in use: each later
  change, from the menu or with `cast map PROFILE`, replaces it.
  `cast start --map` still wins, for that cast only. The menu needs the
  plugin, the app and `vitactl.py` of 2.0.0 (cast protocol 9).

  **FPS and latency**, in the same menu, shows a label at the top right of the
  picture; the Vita keeps the choice. **Short** is the frames shown a second on
  the Vita, then the delay in ms: `60|105`. **Detail** splits the delay into the
  PC's part, the transfer and the Vita's: `60|40:5:60`. Run `cast measure` once
  for each screen you cast (10 s, a small square flashes in its corner), so that
  the PC's part counts the time your desktop takes to draw. `>` or `?` means that
  the PC's part isn't known: a file or the test pattern is cast, or ffmpeg is
  older than 6.1. [How it's measured](docs/PERFORMANCE.md#the-label-on-the-vita).

  Key names are Linux's (`KEY_ESC`, `KEY_LEFTALT+KEY_TAB`), so they name
  places on a **US keyboard**: on AZERTY, `KEY_Q` types "a". Esc, Enter, Tab,
  Space, the arrows, F1-F12 and the modifiers are the same everywhere.
  `LONGPRESS_MS` (default 500, 0 for none: the finger then touches at once)
  and `MOVE_THRESHOLD` tune the long press. A bad line is refused with its
  line number when the cast starts.
- **Buttons on the front screen:** each corner of the screen can be a button too:
  `FRONT_UL`, `FRONT_UR`, `FRONT_LL` and `FRONT_LR` (upper or lower, left or right) take
  the same targets as the Vita's buttons. They're off (`none`) until you map them. The
  rest of the screen stays a touchscreen, even while a corner is held. The app outlines
  the corners in use, with what each does, for 3 s when the cast starts and when you
  change profile. A finger holds the corner it landed in until it's lifted, even if it
  slides out. Their size is in % of the screen's width and height, from 10 to 50 (default
  25; at 50 they cover it all). Change it from the Vita, with ← and → on **Corner size**
  in the app's menu (START + SELECT for 1 s): the corners show while you do. Each profile
  keeps its own size for the next casts from that PC, without a change to your map file.
  Or set `FRONT_SIZE` there: the last change wins. The example's `ds4-alt` profile puts L2, R2,
  L3 and R3 there, and turns the rear touchpad off. A map file made earlier doesn't have
  that profile: copy it from `cast-map.example.conf`.
- **Typing text:** a control mapped to `KEYBOARD` (△ in the `desktop`
  profile) opens the Vita's own keyboard. Type, then ↵ (or START), ○ or
  the collapse button at the bottom left: the text is typed on the PC
  where the cursor is, about 30 characters a second; the ✕ at the top left
  closes it without typing. `KEYBOARD_LINES` (□ in `desktop`) opens it
  over several lines: its ↵ ("Saut de ligne" in French) starts a new line,
  which the PC gets as Enter, and ○ or the collapse button types it all
  (app 2.0.0+). It covers the whole screen while it
  shows (the sound goes on), and the controls don't reach the PC, nor does
  the press that closes it. To open the app's menu from it, close it
  first. The text goes as key
  presses, so `cast start` tells the app the PC's layout: the desktop's
  first one (fr or us; others type as us), or
  `--kbd-layout fr|us`. On fr, accents come through as on the PC (é, è, à,
  ç, ù, then ^ or ¨ before a vowel); characters the layout has no key for
  are skipped. Leave Caps Lock off on the PC.
- **Aiming with the gyroscope:** `GYRO = MOUSE` moves the pointer as the
  Vita turns: turn it right and the pointer goes right, tilt the top
  towards you and it goes up (app 2.0.0+). `GYRO_SPEED_X` and
  `GYRO_SPEED_Y` set the speed across and up and down, 1 to 100 pixels per
  degree (default 20: a 10° turn moves it 200 pixels). A control mapped to
  `GYRO_HOLD` turns the gyro on only while it's held, so the Vita can be
  brought back without moving the pointer; one mapped to `GYRO_PAUSE`
  stops it while held. Either can be a button, a corner of the rear
  touchpad or of the front screen, or PS, and the PC sees nothing of it. The example's `gyro` profile aims
  while L is held and clicks with R. To add it to the `desktop` profile:

  ```ini
  [desktop]
  REAR_UL = GYRO_HOLD      # a finger on the back, upper left, to aim
  GYRO = MOUSE
  GYRO_SPEED_X = 10
  GYRO_SPEED_Y = 5
  ```
- **The gyroscope in games that use a controller's:** `GYRO = PAD` (the
  example's `ds4` profile) makes the PC see a wired **DualShock 4** with
  the Vita's buttons, sticks, gyroscope and accelerometer. Steam lists it
  as "PS4 Controller", and games show PlayStation buttons. `GYRO_HOLD` and
  `GYRO_PAUSE` work here too (the gyroscope then reads 0). With
  `TOUCHPAD = FRONT` (the `ds4` profile) the screen becomes its touchpad,
  two fingers; it is then neither the PC's touchscreen nor the long press
  (mapped `FRONT_` corners still work: the example's `ds4-alt` profile has L2, R2, L3
  and R3 there, and turns the rear touchpad off).
  `TOUCHPAD = REAR` uses the rear touchpad instead, and its corners then
  press nothing. The Vita can't click a panel, so the touchpad's click is a
  target, `TOUCHPAD_CLICK`, for a button, a rear corner or PS
  (`SELECT = TOUCHPAD_CLICK`, say). The touchpad needs a plugin of cast
  protocol 10; `cast start` warns if the plugin is older. It needs the
  plugin, the app and the udev rule of 2.0.0: install the rule again
  if yours is older (step 3 of [Cast the PC to the
  Vita](#cast-the-pc-to-the-vita)), then run `sudo modprobe uhid` once or
  restart the PC. `vitactl.py status` says if the DualShock 4 is there, or
  why not. Limits:
  - the usual "SONY PSVita" gamepad stays in the list but sends nothing
    meanwhile; if a game takes it as the first controller, choose the PS4
    one;
  - no rumble or light bar, and L2 and R2 are all or nothing;
  - a game that uses an old SDL of the system (2.30.0, Ubuntu 24.04's)
    gets the buttons but no gyroscope. Steam and the SDL it gives its games
    (SDL 3.4, checked) get both.
- **On the Vita:** hold START + SELECT for 1 s: during a cast it opens the
  app's menu (the controls profile, and **Quit the app**); without one, it
  quits. Of the two, the PC only gets the one pressed first, until the
  other joins it: press START first on the desktop (Esc rather than
  Alt+Tab in the `desktop` profile). Let go sooner, both go to the PC as a
  short press, for the games that use them. While pictures come,
  the PS button goes to the PC only (`MODE` by default, Steam's guide
  button; Super in the `desktop` profile), not to LiveArea: quit the app
  or stop the cast to have it back (plugin build 168+, app 01.02+). The app keeps a log in `ux0:data/VitaSyncCast/log.txt`.
- `status` shows how a cast goes: what the PC sent, the Vita's queue and
  drops, pictures decoded and shown, and the sound buffer.

#### Wi-Fi

`cast start` uses the USB cable when the Vita is on it, and Wi-Fi otherwise.
Picture, sound, controls, profiles and the app's menu are the same over both.

```bash
./src/linux/vitactl.py cast start --wifi               # over Wi-Fi, even with the cable in
./src/linux/vitactl.py cast start --usb                # over the cable, or not at all
./src/linux/vitactl.py cast start --vita 192.168.1.20  # over Wi-Fi, to this address
```

- **Pairing, once:** the first `cast start` shows a 6-digit code on the Vita. Type it
  on the PC, then press × on the Vita (○ refuses). To pair without casting:
  `cast pair`. `cast pair --list` shows the Vitas this PC knows, and
  `cast unpair --all` forgets them. A Vita remembers four PCs; a fifth replaces
  the oldest.
- **If the Vita isn't found:** the PC searches the network, and tries the Vita's last
  address. A firewall on the PC can block the answers to the search. Give the address
  shown at the bottom of the app's screen with `--vita`.
- **Lag:** about 16 ms more than over USB, so a little over 0.1 s in all
  ([measurements](docs/PERFORMANCE.md#over-wi-fi)).
- **Losses:** the PC sends again what the radio loses. When that fails, the picture
  stops for a little under 0.1 s, then shows a few wrong blocks for about 0.2 s. It can
  happen several times a minute, or not at all, with the Vita in the same place. If it
  bothers you, move closer to the router. With `--encoder vaapi`, the picture stops for
  0.1 to 0.3 s instead, without wrong blocks.
- **Sound:** when the Wi-Fi pauses for a moment, the app fills in the sound, so you rarely
  hear a cut. If you still do with the PC's screen, `--av-offset 120` makes them rarer, with the
  sound about 40 ms later.
- **Picture quality** is a little lower than over USB at the same bitrate. `--bitrate 10M`
  makes up for it, if your Wi-Fi follows.
- **The Vita's Wi-Fi power saving** (Settings > Power Save Settings) can stay on:
  it made no difference while data was streaming.
- **Battery:** without the cable, the Vita runs on its battery. How long it lasts
  hasn't been measured.
- **Security:** every packet is signed with a key only the PC and the Vita have, so nobody
  else on the network can cast to your Vita, or type on your PC through it. The picture
  and the sound aren't encrypted by VitaSync: only your Wi-Fi's own encryption
  protects them.
- `watch` and the other commands that drive the Vita still need the cable.

#### Wayland

`cast start` asks your desktop for its screen. The first time, the desktop opens a
window: choose a real screen, then Share. It remembers; `--pick-screen` asks again.

- **Tested on KDE** (Plasma 6.8, 2026-12-13). Cinnamon's Wayland session doesn't
  offer its screen to programs: use X11 there. GNOME should work, but hasn't been
  tried.
- **It needs** `wayland_grab.py` next to `vitactl.py`, and these packages, which
  many desktops already have:
  - Debian, Ubuntu, Mint: `python3-gi gir1.2-gst-plugins-base-1.0 gstreamer1.0-pipewire`
  - Fedora: `python3-gobject gstreamer1-plugins-base pipewire-gstreamer`
- **The whole screen only,** not an area. With several screens, your desktop's
  touchscreen settings decide which one the Vita's taps reach.

### Controlling the Vita

#### Video

```bash
./src/linux/vitactl.py watch start                     # keep the screen in $XDG_RUNTIME_DIR/vitactl/latest.png
./src/linux/vitactl.py watch start --size 864x488      # smaller
./src/linux/vitactl.py shot menu.png                   # the next frame
./src/linux/vitactl.py record 10 clip.mkv --before 5   # the next 10 s and the 5 s before
./src/linux/vitactl.py analyze clip.mkv                # frame rate, freezes, sudden changes, input delays
./src/linux/vitactl.py watch stop
```

| `--size` | frames/s |
|---|---|
| 960x544 (default) | 57 to 59, depending on the PC (up to 1 less while the system's keyboard or volume bar shows) |
| 896x504 | 60 |
| 864x488 | 60 |
| 480x272 | 60 |

Shots are always 960x544; recordings keep the real size.

When the Vita leaves USB (VitaShell's USB transfer, the cable unplugged, a
reboot), `watch` waits for it, for as long as it takes, and restarts the
video about 2 s after it's back; `watch status` says "waiting for the Vita"
meanwhile. That restart is a single attempt: if it fails, `watch` stops and
`watch status` says why.

**Watching live.** Any program that reads a USB camera can show the Vita's
screen in real time (ffplay, VLC, OBS...). Only one program can read the
camera at a time, so stop `watch` first. `status` gives the device
(`video: /dev/videoN`):

```bash
./src/linux/vitactl.py watch stop
ffplay -f v4l2 -input_format nv12 -video_size 960x544 \
       -fflags nobuffer -flags low_delay -framedrop /dev/video2
ffplay -nodisp -f alsa -fflags nobuffer hw:CARD=PSVita,DEV=0   # the sound, in another terminal
```

Any size from the table works. The Vita
keeps playing its own sound too. In VLC: Media > Open Capture Device, video
`/dev/videoN`, audio `hw:CARD=PSVita,DEV=0`, size 960x544, format NV12. If
the colours look wrong in a program, set full range and BT.601. Input
commands work meanwhile; `shot` and `record` need `watch`.

#### Sound

`watch start --audio` keeps the sound with the video, so `record` saves both.
On its own, the Vita is the sound card `PSVita` (48 kHz, stereo, 16-bit):

```bash
arecord -D hw:CARD=PSVita,DEV=0 -f S16_LE -r 48000 -c 2 -d 10 sound.wav
```

While the PC listens, the Vita keeps playing its sound on its speaker or
headphones, and its volume buttons still work (firmwares 3.60 to 3.74; on
others it stays silent until the PC stops listening, and `status` says so).

#### Input

```bash
./src/linux/vitactl.py press CROSS             # also START SELECT UP DOWN LEFT RIGHT L R
                                               # TRIANGLE CIRCLE SQUARE PS VOLUP VOLDOWN
./src/linux/vitactl.py hold L R 2000           # milliseconds
./src/linux/vitactl.py stick L 128 0 1000      # 0-255, 128 = centre
./src/linux/vitactl.py touch 480 272           # screen pixels (960x544)
./src/linux/vitactl.py swipe 480 450 480 100   # one finger moving
./src/linux/vitactl.py pinch 480 272 100 400   # two fingers spreading: zoom in
./src/linux/vitactl.py touch --rear 480 272    # the rear touchpad, behind that pixel
```

Input works with or without the video. `kill` quits the running game the way
you would: PS, then it peels the game's LiveArea page off. Run it from inside
the game.

#### Files

```bash
./src/linux/vitactl.py ls ux0:data
./src/linux/vitactl.py push myfile.txt ux0:data/    # into a folder
./src/linux/vitactl.py pull ur0:data/somefile.log .
./src/linux/vitactl.py push -r myfolder ux0:data/   # a whole folder
./src/linux/vitactl.py mkdir | rm | rmdir | mv | stat ...
```

- The Vita reads and writes every file itself: the memory card is never
  shared with the PC as a disk.
- Only `ux0:`, `ur0:`, `uma0:`, `imc0:`, `xmc0:` and `grw0:` are reachable;
  the system partitions are refused.
- Deleting or replacing a file asks first (`[y/N]`; in scripts, `--yes`).
  `rmdir` only deletes empty folders, and `-r` never replaces anything.
- An interrupted copy never leaves half a file in place of the old one: it
  keeps what it copied as `NAME.vstmp` beside the target, and the next
  `push` or `pull` of that file resumes from there, once the partial copy's
  last 64 KiB match (else it starts over). `--no-resume` starts over; a
  partial copy never resumed stays until you `rm` it.
- Speed: about 10 MB/s to the Vita and 15 MB/s from it. The video keeps
  running meanwhile.
- Dates are shown in the PC's local time (the Vita stores them in UTC).

#### Scripts

`./src/linux/vitactl.py run steps.txt` runs one command per line, plus `wait ms`.
A shell script or an LLM agent can drive the Vita the same way: each action
is one command.

## Troubleshooting

- **`watch start` fails:** follow its advice and try once more, but don't
  retry in a loop. The same goes when `watch status` says `stopped:` after
  the Vita came back to USB. Unplugging and replugging the cable often helps; otherwise
  restart the Vita.
- **The Vita doesn't boot properly, or a plugin misbehaves:** restart it and
  hold **L** while plugins load (at boot, or when leaving henlo's menu) to
  skip them.
- **VitaShell's USB transfer** works normally. Rarely, VitaShell hangs for
  about 30 s when you open or close it; PS gets you out. If it happened while
  closing, restart the Vita before changing anything on `ux0:`.
- **Bluetooth headset:** the Vita's sound isn't captured while one is
  connected (the headset needs the route the capture would take): the PC
  gets silence, `record` and `status` say why, and the capture starts by
  itself once the headset goes. Plugins before 2.0.0 took the route anyway,
  which left the Vita's sound distorted until a restart.
- **The Vita stays awake while the video or sound streams**, on purpose: a
  short press on the power button does nothing then. `watch stop` first to
  put it to sleep.
- **VitaSync Cast shows a yellow screen:** there's no cast in the plugin,
  and no test file to play instead. "The VitaSync plugin isn't loaded": run
  henlo without holding L, and check that `ur0:tai/config.txt` has
  `ur0:tai/VitaSync.skprx` under `*KERNEL` (a plugin older than build 144
  gives this screen too). "Too old": install the plugin and the app from the
  same release (the plugin must be build 162 or newer).
- **VitaSync Cast says "USB used by the system":** the plugin hasn't taken
  USB yet (it does about 40 s after henlo), or VitaShell's USB transfer has
  it.
- **`cast start` over Wi-Fi: "no Vita answered":** open VitaSync Cast and leave it on
  its waiting screen. Check that the bottom of that screen shows a Wi-Fi address, and
  that the PC is on the same network. Then try `--vita` with that address.
- **`cast start` over Wi-Fi: "the Vita is busy":** it's already casting, over USB or
  from another PC. Stop that cast first.
- **`cast start` over Wi-Fi: "isn't paired":** the Vita or the PC has forgotten the
  other. Run `cast pair` in a terminal.
- **The cast picture freezes for up to a second** after the app was in the
  background: it waits for the next keyframe. With ffmpeg 6.1 or newer on the
  PC, the app asks for one and gets it in about 0.2 s; with an older one they
  come once a second (`status` says so), or after about 0.7 s over Wi-Fi.

Open problems are listed in [TODO.md](TODO.md).

## For developers

- [BUILD.md](BUILD.md): build the plugin and the app with Docker, and
  install your builds.
- `./build-vita.sh DEBUG=1` adds a log in `ur0:data/VitaSync_log.txt`;
  `./build-vita.sh PROBE=1` logs every USB call and the last control
  requests to `ur0:data/VitaSync_probe.txt` (added to at each start). All flavours write the same
  `src/VitaSync/VitaSync.skprx`.
- [src/VitaSync/README.md](src/VitaSync/README.md): what the plugin exposes over USB.
  The file transfer protocol is in `src/VitaSync/include/files.h`, the input
  report in `src/VitaSync/include/usb_descriptors.h`, the cast protocol in
  `src/VitaSync/include/cast_proto.h`, and what carries it over Wi-Fi in
  `src/VitaSync/include/net_proto.h`.
- `testing/net_proto_test.py`, `net_sec_test.py` and `net_cast_test.py` test the
  cast over Wi-Fi on the PC alone, with a made-up Vita; `soundbuf_test.py`, the app's
  sound player; `zones_test.py`, the front screen's corners and the app's menu;
  `meter_test.py`, its FPS and latency label.
- `src/VitaCast/`: the VitaSync Cast app (`./build-cast.sh`, same Docker
  image): reader, decoder, sound and controls threads.
- [docs/TESTING.md](docs/TESTING.md): the tests to run on a real Vita
  (start-up, video, sound, input, files, VitaShell alongside, casting), most
  of them run by `testing/run-auto.py`, which writes a report.
- [docs/PERFORMANCE.md](docs/PERFORMANCE.md): the lag of a cast, step by step, and
  the frame rates of a capture, on two PCs.
- [docs/NOTES.md](docs/NOTES.md): the details behind them, what improved them and
  what didn't.
- [docs/HARDWARE.md](docs/HARDWARE.md): the PCs VitaSync was tried on, and the
  plan to compare them (USB port, X11 or Wayland, ffmpeg, encoder).
- `.claude/skills/vita-testing/`: a Claude Code skill that tests homebrew
  builds on the Vita with all this. Copy the folder to `~/.claude/skills/`
  (in a release: unzip `vita-testing-skill.zip` there);
  each project describes itself in `.claude/vita-testing.md`.

## Licence

VitaSync is under the [GNU General Public License, version 3](LICENSE). The plugin also
contains code by xerpi and jeff, published without a licence: it stays theirs until they
agree to this one. Everything that comes from others is in [THIRD-PARTY.md](THIRD-PARTY.md).

## ⚠️ Warning

The plugin runs in the Vita's kernel, so a bug can hang the console: restart
it and hold **L** while plugins load to skip them.
