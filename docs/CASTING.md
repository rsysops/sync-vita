# Casting the PC to the Vita

The PC's screen and sound on the Vita, and the Vita's controls back to the PC. To install VitaSync
first, see the [README](../README.md#install).

- [Start and stop](#start-and-stop)
- [Picture](#picture)
- [Sound](#sound)
- [Controls](#controls): [profiles](#profiles), [changing them](#changing-what-a-control-does),
  [touch and long press](#touch-and-long-press),
  [buttons on the front screen](#buttons-on-the-front-screen), [typing text](#typing-text),
  [gyroscope](#gyroscope), [DualShock 4](#dualshock-4)
- [The menu on the Vita](#the-menu-on-the-vita)
- [Wi-Fi](#wi-fi)
- [Wayland](#wayland)

Commands are written for the folder of a release. From the repository, use
`./src/linux/vitactl.py` instead of `./vitactl.py`.

## Start and stop

Open **VitaSync Cast** on the Vita. Its waiting screen shows the main commands and, at the bottom, the
plugin's version, whether the PC is connected, whether `watch` is capturing, and the Vita's Wi-Fi
address. Then, on the PC:

```bash
./vitactl.py cast start                # the whole screen
./vitactl.py cast start 1280x720+0+0   # an area, WxH+X+Y (X11 only)
./vitactl.py cast start movie.mkv      # a video file, with its sound, in a loop
./vitactl.py cast start --test         # a test pattern, beeping every second
./vitactl.py cast stop
```

`./vitactl.py status` shows how a cast goes: what the PC sent, what the Vita received, dropped, decoded
and showed, and its sound buffer.

## Picture

The picture is H.264 at 960x544, scaled to fit, with bars if needed. The Vita shows it about 0.1 s after
the PC ([where that time goes](PERFORMANCE.md#casting-pc-to-vita)).

| Option | What it does | Default |
|---|---|---|
| `--fps N` | frames per second | 60 |
| `--encoder x264` or `vaapi` | `vaapi` encodes on an Intel GPU, and leaves the processor free | `x264` |
| `--bitrate 8M` | the bitrate `x264` aims at | `8M` |
| `--qp N` | the constant quality of `vaapi`; lower is better | 24 |

`watch` and a cast with `x264` at the same time can be too much for the PC's processor: the sound
crackles and the picture falls behind. `cast start` and `watch start` warn about it. Stop `watch` when
you don't need it, or use `--encoder vaapi`.

## Sound

While the PC's screen is cast, its sound comes out of the Vita instead: on its speaker, headphones or
Bluetooth headset. For that, the PC gets one more sound output, "PSVita", which is the default until
`cast stop`; then yours comes back. If you pick another output during the cast, it stays.

| Option | Where the sound goes |
|---|---|
| (none) | on the Vita only |
| `--also-local` | on both, about 0.1 s later on the Vita |
| `--no-default-sink` | on the PC, except the programs you send to "PSVita" |
| `--no-sound` | the cast has no sound |

With `--also-local`:

- In the same room, put headphones on one of the two.
- The PC's volume and mute don't reach the Vita: mute the PC to keep the sound on the Vita alone.
- If you change the PC's output (headphones, a Bluetooth headset), the cast follows.

A video file brings its own sound.

**If the sound and the picture don't match,** change `--av-offset MS`: how long the Vita holds the sound
back.

| What is cast | Default |
|---|---|
| the PC's screen | 80 |
| a file or the test pattern | 30, or 160 over Wi-Fi or with an ffmpeg older than 7 |
| a film | the same as a file, and up to 50 more |

A Bluetooth headset adds its own delay, often 100 to 200 ms: with one, a lower value may sound better.

## Controls

While a cast plays, the PC sees a gamepad ("SONY PSVita"), a touchscreen, a mouse and a keyboard, with
the same name at the start. Until you change it, games see a standard controller:

| Vita | Linux | SDL (Xbox layout) |
|---|---|---|
| × ○ □ △ | `BTN_SOUTH` `BTN_EAST` `BTN_WEST` `BTN_NORTH` | A B X Y |
| L, R | `BTN_TL`, `BTN_TR` | shoulders |
| SELECT, START | `BTN_SELECT`, `BTN_START` | back, start |
| D-pad | hat | D-pad |
| left and right sticks | `ABS_X`/`ABS_Y`, `ABS_RX`/`ABS_RY` | sticks |
| rear touchpad, upper left / upper right | `BTN_TL2` / `BTN_TR2` | triggers (on or off) |
| rear touchpad, lower left / lower right | `BTN_THUMBL` / `BTN_THUMBR` | stick clicks |
| PS | `BTN_MODE` | guide (Steam's button) |

While pictures come, the PS button goes to the PC only, not to LiveArea. To have it back, quit the app or
stop the cast.

### Profiles

A profile says what each control does. They are in `~/.config/vitasync/cast-map.conf`, which `map edit` or
`map learn` creates the first time, from `cast-map.example.conf`:

| Profile | What it's for |
|---|---|
| `default` | the gamepad above |
| `desktop` | using the PC: the right stick moves the pointer, the left one scrolls, L and R click, × is Enter, ○ is Backspace, the D-pad is the arrow keys, △ opens a keyboard (□: over several lines), START is Esc, SELECT is Alt+Tab, PS is Super, and the rear touchpad is off |
| `gyro` | aiming with the gyroscope while L is held; R clicks |
| `ds4` | the Vita as a [DualShock 4](#dualshock-4), its screen as the touchpad |
| `ds4-alt` | the same, with L2, R2, L3 and R3 in the corners of the front screen, and the rear touchpad off |

```bash
./vitactl.py cast start --map desktop   # cast with a profile
./vitactl.py cast map default           # switch while casting
./vitactl.py cast map --show            # what each control does now
```

You can also switch [from the Vita](#the-menu-on-the-vita).

Your file is never updated by a new release. If a profile is missing from it, copy it from
`cast-map.example.conf`.

### Changing what a control does

```bash
./vitactl.py map edit                    # in a window: a list per control, or "Press..."
./vitactl.py map learn desktop           # press a Vita control, then a key or click on the PC
nano ~/.config/vitasync/cast-map.conf    # by hand
```

`map edit` needs GTK 3 for Python (`python3-gi` and `gir1.2-gtk-3.0` on Debian, Ubuntu and Mint). To start
by hand without it:

```bash
mkdir -p ~/.config/vitasync && cp -n cast-map.example.conf ~/.config/vitasync/cast-map.conf
```

In the file, a line is `CONTROL = TARGET`, such as `START = KEY_ESC`. `[default]` comes first; the other
profiles only have the lines they change. `cast-map.example.conf` lists every control and every target:

- **A button** can be a gamepad button, a D-pad direction, a key or a combination
  (`KEY_LEFTALT+KEY_TAB`), a mouse button, which clicks where the pointer is, or `none`: useful for the rear
  touchpad, which is easy to touch by accident.
- **A stick** can stay a stick (`on`), move the pointer (`MOUSE`), scroll smoothly up, down, left and right
  (`SCROLL`), or do nothing (`none`). `STICK_SPEED` sets how fast (1 to 100, default 20).

Key names are Linux's, and name places on a **US keyboard**: on AZERTY, `KEY_Q` types "a". Esc, Enter, Tab,
Space, the arrows, F1 to F12, Ctrl, Alt, Shift and Super are the same everywhere. A line with a mistake
is refused when the cast starts, with its line number.

### Touch and long press

A tap on the Vita clicks the same spot on the PC, and a finger that moves drags. A finger **held still for
half a second right-clicks**, since most X11 desktops don't do it themselves. As with any touchscreen, the
desktop hides the mouse pointer meanwhile.

- `LONGPRESS_MS` is how long to hold (default 500). With 0 there is no long press, and the finger touches at
  once.
- `MOVE_THRESHOLD` is how far a finger may move and still count as held still (default 40; the screen is
  1920 wide in this unit).

### Buttons on the front screen

Each corner of the screen can be a button: `FRONT_UL`, `FRONT_UR`, `FRONT_LL` and `FRONT_LR` (upper or
lower, left or right) take the same targets as the Vita's buttons. They're off (`none`) until you map them;
the `ds4-alt` profile uses them.

- The rest of the screen stays a touchscreen, even while a corner is held.
- A finger holds the corner it landed in until it's lifted, even if it slides out.
- The app outlines the corners in use, with what each one does, for 3 s when the cast starts and when you
  change profile.
- **Their size** goes from 10 to 50 % of the screen's width and height (default 25; at 50 they cover it
  all). Change it on the Vita with ← and →, on **Corner size** in [the menu](#the-menu-on-the-vita): the PC
  remembers it for each profile, without changing your file. Or set `FRONT_SIZE` in the file. The last
  change wins.

### Typing text

A control mapped to `KEYBOARD` (△ in the `desktop` profile) opens the Vita's own keyboard, over the whole
screen. The text is typed on the PC, where the cursor is, once you're done:

| | `KEYBOARD` | `KEYBOARD_LINES` (□ in `desktop`) |
|---|---|---|
| ↵ ("Saut de ligne" in French) | types the text | starts a new line (Enter on the PC) |
| START | types the text | doesn't type it |
| ○, or the collapse button at the bottom left | types the text | types the text |
| ✕ at the top left | closes without typing | closes without typing |

- The sound goes on meanwhile, but the PC gets none of the controls. Close the keyboard before opening the
  app's menu.
- About 30 characters are typed per second. Leave Caps Lock off on the PC.
- **Layout:** the text goes as key presses, so the app must know the PC's layout. It takes the desktop's first
  one, `fr` or `us`; any other types as `us`. `--kbd-layout fr` or `us` forces it.
- On `fr`, accents come through as on the PC: é, è, à, ç, ù, and ^ or ¨ before a vowel. Characters the
  layout has no key for are skipped.

### Gyroscope

With `GYRO = MOUSE`, the pointer moves as the Vita turns: turn it right and the pointer goes right, tilt the
top towards you and it goes up.

| Setting | What it does |
|---|---|
| `GYRO_SPEED_X`, `GYRO_SPEED_Y` | the speed across, and up and down: 1 to 100 pixels per degree (default 20: a 10° turn moves the pointer 200 pixels) |
| a control mapped to `GYRO_HOLD` | the gyroscope works only while it's held, so you can bring the Vita back without moving the pointer |
| a control mapped to `GYRO_PAUSE` | the gyroscope stops while it's held |

`GYRO_HOLD` and `GYRO_PAUSE` can go on a button, a corner of the rear touchpad or of the front screen, or PS.
The PC sees nothing of that control.

The `gyro` profile aims while L is held. To aim in the `desktop` profile instead:

```ini
[desktop]
REAR_UL = GYRO_HOLD      # a finger on the back, upper left, to aim
GYRO = MOUSE
GYRO_SPEED_X = 10
GYRO_SPEED_Y = 5
```

### DualShock 4

For games that aim with a controller's gyroscope. With `GYRO = PAD` (the `ds4` and `ds4-alt` profiles), the PC
sees a wired **DualShock 4** with the Vita's buttons, sticks, gyroscope and accelerometer. Steam lists it as
"PS4 Controller", and games show PlayStation buttons.

`./vitactl.py status` says if the DualShock 4 is there, or why not. If it isn't, install the release's
`70-vitasync.rules` again ([step 3](../README.md#install)), then run `sudo modprobe uhid` or restart the PC.

- **Its touchpad,** two fingers: with `TOUCHPAD = FRONT` it's the Vita's screen, which then stops being the
  PC's touchscreen and has no long press. Corners mapped with `FRONT_` still work. With `TOUCHPAD = REAR`
  it's the rear touchpad, whose corners then press nothing.
- **The touchpad's click:** the Vita can't click its panels, so give `TOUCHPAD_CLICK` to a button, a rear
  corner or PS, for example `SELECT = TOUCHPAD_CLICK`.
- **`GYRO_HOLD` and `GYRO_PAUSE`** work here too: the game then sees a Vita that doesn't move.

Limits:

- The usual "SONY PSVita" gamepad stays in the list but sends nothing. If a game takes it as the first
  controller, choose the PS4 one.
- There is no rumble and no light bar, and L2 and R2 are all or nothing.
- A game that uses the system's SDL gets no gyroscope if that SDL is old (2.30.0, in Ubuntu 24.04). Steam,
  and the SDL it gives its games, are fine.

## The menu on the Vita

During a cast, hold START + SELECT for 1 s. ↑ and ↓ move, × chooses, ○ closes; you can also tap, and scroll a
long list with a finger. The picture goes on behind the menu, and the PC gets none of the controls.

- **The profiles.** With **Remember last profile** on, the next casts start with the profile in use, until you
  change it from the menu or with `cast map`. `cast start --map` still wins, for that cast only.
- **Corner size:** see [Buttons on the front screen](#buttons-on-the-front-screen).
- **FPS and latency:** a label at the top right of the picture. The Vita remembers your choice.
  - **Short:** the frames shown per second, then the delay in ms: `60|105`.
  - **Detail:** the delay split into the PC's part, the transfer and the Vita's part: `60|40:5:60`.
  - Run `./vitactl.py cast measure` once for each screen you cast, so that the PC's part counts the time your
    desktop takes to draw. It takes 10 s, and flashes a small square in a corner.
  - `>` or `?` means the PC's part isn't known: you cast a file or the test pattern, or ffmpeg is older than
    6.1. [How it's measured](PERFORMANCE.md#the-label-on-the-vita).
- **Quit the app.** Without a cast, START + SELECT for 1 s quits directly.

Released sooner than 1 s, START and SELECT both reach the PC as a short press, for games that use them
together. When you hold them, the PC gets a short press of the first one only: on the desktop, press START
first (Esc rather than Alt+Tab).

## Wi-Fi

`cast start` uses the USB cable when it's plugged in, and Wi-Fi otherwise. The picture, sound, controls,
profiles and menu are the same.

```bash
./vitactl.py cast start --wifi               # over Wi-Fi, even with the cable in
./vitactl.py cast start --usb                # over the cable, or not at all
./vitactl.py cast start --vita 192.168.1.20  # over Wi-Fi, to this address
```

**Pairing, once:** the first `cast start` shows a 6-digit code on the Vita. Type it on the PC, then press × on
the Vita (○ refuses). A Vita remembers four PCs; a fifth replaces the oldest.

```bash
./vitactl.py cast pair            # pair without casting
./vitactl.py cast pair --list     # the Vitas this PC knows
./vitactl.py cast unpair --all    # forget them
```

**If the Vita isn't found:** the PC searches the network, and tries the Vita's last address. A firewall on the
PC can block the answers. Give the address shown at the bottom of the app's screen with `--vita`.

What to expect, compared with USB:

- **Delay:** about 16 ms more, so a little over 0.1 s in all
  ([measurements](PERFORMANCE.md#over-wi-fi)).
- **Losses:** the PC sends again what gets lost. When that isn't enough, the picture stops for a little under
  0.1 s, then shows a few wrong blocks for about 0.2 s. It can happen several times a minute, or not at all.
  Being closer to the router helps. With `--encoder vaapi`, the picture stops for 0.1 to 0.3 s instead,
  without wrong blocks.
- **Sound:** the app fills in short gaps, so cuts are rare. If you still hear some with the PC's screen,
  `--av-offset 120` makes them rarer, with the sound about 40 ms later.
- **Quality:** a little lower at the same bitrate. `--bitrate 10M` makes up for it, if your Wi-Fi keeps up.
- **Battery:** without the cable, the Vita runs on its battery. How long it lasts hasn't been measured. The
  Vita's Wi-Fi power saving (Settings > Power Save Settings) can stay on.

**Security:** every packet is signed with a key only the PC and the Vita have, so nobody else on the network can
cast to your Vita, or type on your PC through it. VitaSync doesn't encrypt the picture or the sound: only your
Wi-Fi's own encryption protects them.

Only casting works over Wi-Fi. `watch` and the other commands that drive the Vita need the cable.

## Wayland

The first time, `cast start` makes your desktop ask what to share: choose a real screen, then Share. It
remembers your choice; `--pick-screen` asks again.

- **Tested on KDE** (Plasma 6.8). Cinnamon's Wayland session doesn't offer its screen to programs: use its X11
  session. GNOME should work, but hasn't been tried.
- **The whole screen only,** not an area. With several screens, your desktop's touchscreen settings decide which
  one the Vita's taps reach.
- **You need** `wayland_grab.py` in the same folder as `vitactl.py`, and these packages, which many desktops
  already have:
  - Debian, Ubuntu, Mint: `python3-gi gir1.2-gst-plugins-base-1.0 gstreamer1.0-pipewire`
  - Fedora: `python3-gobject gstreamer1-plugins-base pipewire-gstreamer`
