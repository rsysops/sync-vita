# Comparing PCs

VitaSync was built and measured on one laptop. This page plans the same
measurements on other PCs, to learn which figures come from the Vita and which
from the PC: its USB port, its session type (X11 or Wayland), its ffmpeg, its
processor and its graphics.

The laptop's figures are explained in [NOTES.md](NOTES.md), and the
tests named here (V2, C2...) are in [TESTING.md](TESTING.md).

- [The PCs](#the-pcs)
- [What differs, and what it may change](#what-differs-and-what-it-may-change)
- [Results so far](#results-so-far)
- [Rules for a fair comparison](#rules-for-a-fair-comparison)
- [The plan](#the-plan)
- [What the desktop can't do yet](#what-the-desktop-cant-do-yet)
- [Adding a PC](#adding-a-pc)

## The PCs

Read on 2026-12-13.

| | laptop | desktop |
|---|---|---|
| Model | Acer Aspire A515-52G | MSI B650M Gaming Plus WiFi |
| Processor | Intel Core i5-8265U, 4 cores, 15 W | AMD Ryzen 7 7700, 8 cores |
| Graphics | Intel UHD 620 (the GeForce MX150 is off) | Radeon RX 7800 XT, and the processor's own |
| Memory | 16 GB | 32 GB |
| Screen | 1920x1080 | 3840x2160 |
| System | Linux Mint 22.3, kernel 7.0.0 | Bazzite, kernel 7.3.6 (Fedora 45 base) |
| Session | Cinnamon on X11; a Cinnamon Wayland session is installed too | KDE Plasma on Wayland; no X11 session installed |
| USB controllers | one, Intel | three: the motherboard's chipset and two in the processor, plus a USB 2.0 one there |
| Where the Vita was plugged in | directly, no hub | behind a hub on the motherboard (ASMedia ASM1074), on the chipset's controller; then a 10 Gbit/s port of the processor |
| Python | 3.12.3 | 3.15.2 |
| ffmpeg | 6.1.1 | 9.0.2 |
| Sound server | PipeWire 1.0.5 | PipeWire 1.6.12 |
| H.264 encoders `vitactl.py` can use | x264; VAAPI, constant quality only | x264; VAAPI, which can also hold a bitrate (H5) |

## What differs, and what it may change

| | may change | shouldn't change |
|---|---|---|
| **USB port, hub, controller** | a capture's frame rate at 960x544, file speeds | the cast: it needs about 1.2 MB/s |
| **Session type** | a cast of the screen, where touches land on it, the keyboard's layout | the capture, input to the Vita, files, the cast of a file or of the test pattern |
| **ffmpeg's version** | whether the commands start at all, the load, keyframes on request (6.1 or newer) | the Vita's side |
| **Processor** | a cast's lag and load, `watch` and a cast together | the capture's frame rate, unless the PC is overloaded |
| **Graphics** | `--encoder vaapi`: its lag, its bitrate control, whether the Vita takes its stream | everything else |

These are expectations, to be checked by the plan below.

## Results so far

Same Vita (firmware 3.74, plugin 2.0.0-dev, build 200). The desktop was tested
on 2026-12-13.

| | laptop | desktop, behind the hub | desktop, direct port |
|---|---|---|---|
| Capture, 480x272 | 60 frames/s | 60.1 | 59.9 |
| Capture, 864x488 | 60 | 60.1 | 59.9 |
| Capture, 896x504 | 59.9 | 60.1 | 59.9 |
| **Capture, 960x544, with sound** | **58.8** | **56.9 to 57.7** | **57.2 to 57.3** |
| **The same, without sound** | **59.1 to 59.2** | **57.4** | not tried |
| 960x544 with the volume bar up | 58, before the plugin's change of 2026-12-13 | 56.9 (57.1 without the bar) | not tried |
| Sound skips, volume bar up at 960x544 | 0 in 2 min | 0 in 90 s | not tried |
| `watch start` and `stop` in a row | 20 of 20 | 20 of 20 | not tried |
| `push` | 10.5 MB/s | 8.1 (a 32 MiB file) | 7.6 (the same file) |
| `pull` | 15 MB/s | 14.6 (the same file) | 14.7 (the same file) |
| Input (swipes, taps, volume buttons) | works | works | not tried |
| Cast of a file or the test pattern | works | not tried | works, see [H4](#h4-a-cast-without-the-screen) |
| Cast of the screen | works | not tried | works, see [H6](#h6-the-cast-of-the-screen) |
| Cast over Wi-Fi (no cable: the port doesn't count) | works | works, see [H7](#h7-the-cast-over-wi-fi) | the same |

The hub's ports tried were `1-6.1` and `1-6.3`; the direct one, `5-2`, belongs to
the processor. H1's figures (the direct port, and the laptop at 960x544) are three
recordings of 30 s each; the laptop at 896x504, one. The laptop's Vita was plugged
in directly.

- **960x544 is the only size that loses frames, on both PCs,** and the desktop
  loses more: about 1.6 frames/s fewer than the laptop, with the same plugin
  build.
- **The hub isn't the cause:** a port wired straight to the processor gives the
  same rate.
- **The laptop's old figure, 60, came from recordings of 4 s** (V2). Repeated with
  today's build, such short ones gave 59.0 to 59.7, so they can't show a
  difference this small. Its 35-minute capture had already given 59.2
  ([NOTES.md](NOTES.md#capture-sound)).
- **The frames go missing at regular intervals:** about 1 in 21 on the desktop,
  1 in 50 to 70 on the laptop. That looks like each frame taking a little longer
  to send than the 16.7 ms between two pictures (worked out from the rates
  without sound: about 16.9 ms on the laptop and 17.4 on the desktop), rather
  than like USB stalling now and then. This size is the only one that fills USB
  (47 MB/s), so a small difference in speed shows.
- **ffmpeg isn't the cause either** (H3): 6.1.1 and 9.0.2 give the same rate on the
  desktop.
- **Why the desktop is slower isn't known.** The USB controller (both tried are
  AMD's) and the kernel are left.
- **The file speeds aren't comparable yet:** the files weren't the same.
- **A file's sound came about 130 ms after its picture with ffmpeg 9,** until
  `vitactl.py` took ffmpeg's version into account (H4).
- **ffmpeg 9 no longer has ALSA's `-channels` option,** so `watch start --audio`
  failed on the desktop until `vitactl.py` stopped using it.

## Rules for a fair comparison

- **Change one thing at a time.** Two PCs differ in everything at once. Where
  possible, compare two ports, two sessions or two ffmpeg versions on the
  *same* PC, and only then one PC with the other.
- **Keep the Vita's side the same:** same plugin build, same cable, same screen
  in front (LiveArea, or System Shock's menu for an overlay), charged battery.
  The volume bar is an overlay only over an app: LiveArea draws its own.
- **Measure three times,** 30 s each, and write down the lowest and the highest.
  Under 1 frame/s apart is noise.
- **Note the USB port each time.** `lsusb -t` shows the Vita (the device with
  `Driver=uvcvideo`) under a "Hub" line when there is one in between.
- **Leave the PC alone meanwhile:** no game, no other USB transfer, same power
  mode.

## The plan

The order matters: H1 first, since a slow port would spoil what follows.

| | compares | on | status |
|---|---|---|---|
| [H1](#h1-the-usb-port) | hub or direct port | desktop, then laptop | done (2026-12-13): no difference on the desktop; the laptop is 1.6 frames/s faster |
| [H2](#h2-x11-or-wayland) | X11 or Wayland | laptop | done (2026-12-13): only the cast of the screen doesn't work (the Vita's keyboard is fixed) |
| [H3](#h3-ffmpeg-6-or-9) | ffmpeg 6 or 9 | desktop | capture done (2026-12-13): no difference. For the cast, see H4 |
| [H4](#h4-a-cast-without-the-screen) | the two PCs, casting a file | both | done (2026-12-13): both work, after two fixes for ffmpeg 9 |
| [H5](#h5-x264-or-vaapi) | x264 or VAAPI | both | done (2026-12-13): VAAPI halves the load on both, and works on AMD |
| [H6](#h6-the-cast-of-the-screen) | the two PCs, casting the screen | both | done (2026-12-13): works on the desktop's Wayland, as fast as on the laptop's X11 |
| [H7](#h7-the-cast-over-wi-fi) | the two PCs, casting over Wi-Fi | both | done (2026-12-19): works on the desktop, its firewall on |

### H1. The USB port

The question: does 960x544 reach 60 frames/s on the desktop once the Vita is off
the hub? **No** (2026-12-13): 57.2 to 57.3 on a port of the processor, 56.9 to
57.7 on the hub. The laptop, plugged in directly and with the same plugin build,
gives 58.8: the PC does matter, by about 1.6 frames/s.

Not tried: the chipset's ports without the hub, the laptop through a hub, and F5
with the same file on the laptop.

- **Find the ports.** On the desktop, buses 3, 5 and 7 belong to the processor,
  bus 1 to the chipset. The hub only has 5 Gbit/s ports, so a 10 Gbit/s one
  avoids it. Plug the Vita into a rear port, then see where it is:

  ```bash
  lsusb -t
  ```

- **Do:** for each kind of port (the hub, the chipset without the hub if there is
  one, the processor), all four sizes:

  ```bash
  mkdir -p shots
  for s in 480x272 864x488 896x504 960x544; do
    src/linux/vitactl.py watch start --audio --size $s; sleep 4
    for i in 1 2 3; do
      src/linux/vitactl.py record 30 shots/$s-$i.mkv
      src/linux/vitactl.py analyze shots/$s-$i.mkv | grep -E "stream|sound:"
    done
    src/linux/vitactl.py watch stop; sleep 2
  done
  ```

  Then F5 with a 32 MiB file, on both PCs.
- **What it decided:** H3 is worth running. Until the cause is known, 896x504 is
  the size to use for a full 60 frames/s, above all on the desktop.
- **Record:** for each port, its bus, its controller, hub or not, the rates and
  the longest gap.

### H2. X11 or Wayland

On the laptop, which has both sessions: same hardware, same ffmpeg. Choose the
session on the login screen; `echo $XDG_SESSION_TYPE` says which one runs.

Done on 2026-12-13 in "Cinnamon on Wayland (Experimental)", with the same plugin
and app as the X11 tests of that day:

| | X11 | Wayland |
|---|---|---|
| Capture: V1, V2 (960x544), V3 | pass, 59.2 to 59.7 frames/s | pass, 59.3 |
| The Vita's sound: A1 | pass | pass |
| Input to the Vita: I2, I3 | pass | pass |
| The link: C1 | 38.4 MB/s | 38 |
| Cast of the test pattern or a file: C2, C3, C9, C10, C25 | pass | pass: 57.2 to 58.0 pictures shown a second, sound 10 ms after the picture |
| **Cast of the screen** | works | **black, with only the mouse pointer**, the whole screen or an area. `cast start` now refuses it, and says why; it works on KDE ([H6](#h6-the-cast-of-the-screen)) |
| The Vita's taps on the desktop | work | work, on the window that was tapped; the pointer hides, as with any touchscreen |
| Long press, right stick, left stick | work | work |
| **The Vita's keyboard, typing on the PC** | right | **wrong letters** (a US keyboard's, on a French one); **right since the fix** |
| B2 | pass | fails: no Vita pointer in X11 |

- **The screen:** `x11grab` reads Xwayland, which only has the windows of X11
  programs, each on its own, and none of the desktop. The way round it is the
  desktop's own screen sharing (H6), which Cinnamon 6.6 doesn't offer to programs
  (`xdg-desktop-portal-xapp` 1.1.3 has no ScreenCast).
- **The keyboard:** `setxkbmap` asks Xwayland too, and gets `us` whatever the
  desktop's layout. Under Wayland, `vitactl.py` now reads the desktop's own
  settings (Cinnamon, GNOME, KDE), else `localectl`: it finds `fr` on both PCs, and
  `azerty éà 123` came out right on the laptop.
- **Not tried:** touches while an area `WxH+X+Y` is cast. They should land in the
  wrong place, since `vitactl.py` sets their matrix through `xinput`, which doesn't
  see the Vita under Wayland ("touchscreen and mouse: not found" in the cast's
  log). It only matters once an area can be cast.
- **C5, C6, C7 and C28 can't run under Wayland.** The runner keeps their clicks
  and keys off the desktop with `xinput float`, which needs X11. Under Wayland
  **they would land on the open windows**, so it now skips them. Back on X11,
  the four still pass with that check in place.
- **The laptop's screen stayed black** once in that session: switched off by the
  desktop, probably by its 15-minute power saving, it didn't come back on with
  input. Nothing to do with VitaSync, as far as is known.

To run it again, in a Wayland session:

- **By the runner:** B1, B2, V1, V2, V3, A1, I2 and I3, then C1, C2, C3, C9, C10
  and C25 with VitaSync Cast open. Stop `watch` before C1, which it halves.
- **By hand:** `cast start --test --no-sound --map desktop`, an empty text editor
  open on the PC, then taps, a long press, the sticks, and △ for the keyboard.

### H3. ffmpeg 6 or 9

The question: is ffmpeg 9 why the desktop gives 57 frames/s at 960x544? **No**
(2026-12-13, on the direct port, with sound, two recordings of 30 s a turn):

| | 1st turn | 2nd turn | processor, of one core |
|---|---|---|---|
| ffmpeg 6.1.1 (the laptop's own build) | 57.3 and 57.3 | 57.3 and 57.3 | 21 % |
| ffmpeg 9.0.2 | 57.2 and 57.3 | 57.3 and 57.3 | 22 % |

The frames go missing in the same way with both, 1 in 21. Encoding has no part in
it: ffmpeg 9 only receiving the video gives 57 too. The Vita was on its lock
screen, so the sound was silent.

ffmpeg 6.1 ran in a container, against the desktop's own kernel and USB.
`vitactl.py` runs inside too, and sees the Vita without more setting up:

```bash
distrobox create --yes --name vitasync-ffmpeg6 --image docker.io/library/ubuntu:24.04
distrobox enter vitasync-ffmpeg6 -- sudo apt-get update
distrobox enter vitasync-ffmpeg6 -- sudo apt-get install -y ffmpeg python3 alsa-utils
distrobox enter vitasync-ffmpeg6 -- python3 ~/vitasync-test/src/linux/vitactl.py status
```

- **To go further:** starting the desktop on a Linux Mint live USB stick would tell
  the controller and the kernel apart, as it brings the laptop's system to the
  desktop's hardware. At stake are 1.6 frames/s, at this size only.
- **On the laptop too,** after any change to an ffmpeg command: the same line has
  to work with both versions.
- **Record:** rates, processor time, any warning in
  `$XDG_RUNTIME_DIR/vitactl/ffmpeg.log`.

### H4. A cast without the screen

Casting a file or the test pattern needs no X11, so both PCs can do it today.

**Both PCs on 2026-12-13,** plugin and app 2.0.0-dev; the desktop on its direct
port, with ffmpeg 9.0.2:

| | laptop | desktop |
|---|---|---|
| C1, the link | 38.4 MB/s | 43.7 MB/s |
| C2, the test pattern, with `watch` | pass: 57.2 to 58.0 pictures shown a second, no error | pass: 57.8, no error |
| C3, stop and start | pass | pass |
| C9, the sound | pass | pass |
| **C10, sound after the picture** | pass: -3 and 12 ms | **fail: 127 to 148 ms** (3 runs); **pass since the fix: -2 to 27 ms** (3 runs) |
| **C25, a keyframe after a loss** | pass: 17 to 234 ms | **fail: up to 669 ms** (3 runs); **pass since the fix: 66 to 318 ms** (2 runs) |
| A 1080p60 H.264 file for a minute | 59.2 pictures shown a second, no error, no underrun | 60.0 pictures shown a second, no error, no underrun |
| ffmpeg's processor time meanwhile | 180 % of a core | 69 % of a core |

Both failures were then measured on the cast's ffmpeg command alone, without the
Vita, on each PC:

| | laptop, ffmpeg 6.1.1 | desktop, ffmpeg 9.0.2 |
|---|---|---|
| A file's sound leaves ffmpeg before its picture by | 160 ms | 25 ms |
| A keyframe comes after the request, at most | 140 ms | 522 ms |
| The same with `-stats_period 0.05` | 141 ms | 317 ms |

- **Keyframes: fixed.** ffmpeg 9 reads the requests once per "stats period", half
  a second by default. `cast_ffmpeg_cmd` now sets it to 0.05 s, which changes
  nothing for ffmpeg 6.1.
- **Sound: fixed.** `vitactl.py` held a file's sound back 160 ms, to make up for
  the lead it had with ffmpeg 6. It now takes 30 ms with ffmpeg 7 and newer. C10
  passes: -2, 20 and 27 ms, without an underrun over a minute. (Over Wi-Fi, and for a
  film, it has changed since: [H7](#h7-the-cast-over-wi-fi).)
- **The version, not the PC.** The same command on the laptop, in containers: the
  sound leaves 155 to 160 ms before the picture with 6.1, 39 with 7.1, 38 with 8.0
  and 30 to 33 with 9.1. Versions 7 and 8 weren't tried with the Vita. There, a
  keyframe still takes up to 350 to 500 ms after the request, even with
  `-stats_period`; with 9.1, 150.
- **A Wayland screen got no keyframe on request: fixed** (2026-12-19). With an input named
  `pipe:N`, ffmpeg (6.1.1 and 9.0.3) doesn't read its stdin, so it ignored every request:
  one stayed open for 61.9 s in a cast from the desktop. The picture came back all the same,
  on a new sweep over Wi-Fi, on the next regular keyframe over USB. The same pipe given as
  `/dev/fd/N` is answered within 0.15 s.
- **C2 and C25 now count for 20 s,** not 5. C2 failed now and then on the laptop
  (54.5 pictures a second, 55 wanted), with the earlier `vitactl.py` too: the app's
  counters move by 30 at a time, so 5 s could be 6 off.
- **An empty recording** turned up in C9: `record` started within about a second of
  `watch start` failed 14 times out of 40. ffmpeg gives its first piece no real
  start time, whatever its version. Fixed in `vitactl.py`: 0 out of 40.

To run it again, or on another PC:

- **Do:** VitaSync Cast open on the Vita. C1, C2, C3, C9, C10 and C25, then one
  minute of the same 60 fps H.264 file on each PC, with `vitactl.py status`
  before and after.
- **On the desktop,** run these tests by name:
  `testing/run-auto.py --only C1,C2,C3,C9,C10,C25`. Its report needs the
  repository's `.git` folder to name the commit.
- **Record:** pictures shown a second, pictures skipped, decode errors, sound
  underruns, the A/V offset, the processor time of ffmpeg.

### H5. x264 or VAAPI

Measured on both PCs on 2026-12-13: a minute of the same 1080p60 file each time,
the app in front.

| | laptop (UHD 620): pictures shown a second | ffmpeg, of one core | desktop (RX 7800 XT): pictures shown a second | ffmpeg, of one core |
|---|---|---|---|---|
| x264, 8 Mbit/s | 59.2 | 180 % | 60.0 | 71 % |
| VAAPI, `--qp 24` (the default) | 59.5 | 92 % | 59.7 | 34 % |
| VAAPI, `--qp 20` | 56.3 | 91 % | 56.7 | not noted |
| VAAPI, `--qp 16` | 56.1 | 104 % | 56.1 to 56.4 (3 runs) | 33 % |
| x264, with `watch --audio` running too | not tried | | 59.9 | 66 %, and 20 % for `watch` |

VAAPI's bitrate, laptop then desktop: 3.1 and 3.6 Mbit/s at 24, 7.7 and 6.7 at 20,
14.6 and 12.8 at 16.

- **The AMD chip encodes for the Vita,** which had never been tried: the picture is
  right, with no decode error and no sound underrun.
- **VAAPI halves the processor time** on both PCs. The laptop needs it more: x264
  takes nearly two of its cores for a 1080p file.
- **`--qp 16` and 20 showed about 4 pictures a second fewer** than 24, on both PCs,
  though the Vita decodes 60. **Fixed since, on the laptop:** 59.5 at 16 with another
  film, against 55.9 without the fix
  ([filler](NOTES.md#filler-after-vaapis-pictures)). Not yet measured again on
  the desktop.
- **The sound comes 31 ms before the picture** with VAAPI on the desktop (one run): its picture
  takes longer than x264's. That is within C10's limit.
- **The AMD chip can hold a bitrate:** asked for 8 Mbit/s, CBR and VBR gave 8.0 to 8.6,
  on both graphics chips. Measured with ffmpeg alone, not yet with the Vita.
- **`watch` and a cast together** are no trouble for the desktop's processor.

Not tried: the desktop processor's own graphics (`renderD129`) with the Vita.

- **Choose the chip first.** `vitactl.py` always uses `/dev/dri/renderD128`: on
  the desktop that is the RX 7800 XT, and the processor's own graphics is
  `renderD129`.
- **Do:** H4's file with x264 at 8 Mbit/s, then with `--encoder vaapi` at
  `--qp 16` and 24. Start with one minute and a shot if the
  chip is of a kind not tried yet.
- **Also on the desktop:** does its VAAPI hold a bitrate (`-rc_mode CBR` or
  `VBR`)? The laptop's doesn't without extra firmware. If it does, VAAPI could
  aim at `--bitrate` where the driver allows it ([TODO.md](../TODO.md)).
- **And `watch` with a cast at the same time,** which starves the laptop: does
  the desktop keep up, with x264?
- **Record:** pictures shown a second, decode errors, processor time, the
  stream's bitrate, a shot.

### H6. The cast of the screen

Done on the desktop (2026-12-13), build 200: `vitactl.py` now reads a Wayland
screen through the desktop's own screen sharing (the ScreenCast portal, then
PipeWire), in `src/linux/wayland_grab.py`.

| | laptop, X11 | desktop, Wayland |
|---|---|---|
| The screen | 1920x1080 | 3840x2160, HDR on |
| The PC's part of the lag (`cast_latency.py pc`), x264 | 47 ms | 42 |
| The same, VAAPI | 29 | 41 |
| Pictures shown a second, x264 | 59.4 (C11) | 59.2 (C11, over a video); 60.2 (30 s of a moving pattern) |
| The same, VAAPI at `--qp 24` | not tried | 60.0 |
| Sound after the picture (`--av-offset 80`) | 2 to 26 ms | 17 to 42 |
| A still screen, 2 minutes | not tried | 59.1 a second, nothing dropped; 6 lost pictures repaired in 34 to 132 ms |
| Load, in % of one core | not measured the same way | reading and scaling the screen 42 to 48, KWin 16 to 18; ffmpeg 24 with x264, 3 with VAAPI |

- **The lag is about 105 ms,** by adding the Vita's part measured on the laptop
  (61) and USB (1 to 2, estimated). **The film can't confirm it:** with the TV and
  the Vita side by side, the Vita is only 25 to 45 ms behind (12 pictures). The TV
  has a delay of its own, which hides the rest.
- **Colours:** within 3 levels out of 255 of a chart's, with HDR on.
- **The approval:** KDE asks which screen to share the first time, and remembers.
  Refused, or left for a minute, the cast doesn't start, says why, and has changed
  nothing. Sharing stopped from KDE's tray ends the cast; the next one doesn't ask.
- **KDE can offer a virtual screen** in that window, though only real ones are asked
  for. `cast start` refuses it and doesn't remember it.
- **By hand:** taps in the corners, the long press, the sticks and the Vita's
  keyboard (`azerty éà 123`) all work. KDE puts the touches on the only screen by
  itself.
- **The gyroscope works both ways.** As a DualShock 4 (`GYRO = PAD`): 124 reports a
  second on all three axes, and it moves in Steam; not tried in a game. As a mouse
  (`GYRO = MOUSE`): the right way, and comfortable at 10 across and 5 up and down.
  The pointer moves in the desktop's scaled pixels: with a 4K screen at 250 %
  (1536 wide), the same `GYRO_SPEED_X` should cross the screen in a fifth less of a
  turn than on the laptop's 1920 (worked out, not measured).
- **The Vita unplugged during a cast:** it ends, the sound output is put back, and
  nothing is left running.
- **The laptop under X11 hasn't changed** with the new code: B2, C2, C5, C6, C7, C9,
  C10, C11, C25 and C28 pass.
- **The sound's offset** was measured with a clip played by `ffplay`, whose own
  offset isn't known. So `CAST_AV_OFFSET_MS` stays at 80.

**Both PCs on the same day** (2026-12-14, build 200, the desktop on its direct port,
medians unless said otherwise). The steps are explained in
[PERFORMANCE.md](PERFORMANCE.md#casting-pc-to-vita):

| | laptop, X11 | desktop, Wayland |
|---|---|---|
| Drawn to ready to encode (`cast_latency.py pc --no-encode`), 6 and 3 runs | 29.0 to 35.2 ms | 34.0 to 35.9 |
| Encoding a 60 fps video (`cast_latency.py encode`), x264 | 11 ms | 4 |
| The same, VAAPI | 3 | 6 |
| On the Vita, average over 3 minutes | 58.3 ms | 52.8 |
| Pictures shown a second | 58.5 | 59.8 |
| There and back (`loop_latency.py --screen`), x264, 3 runs | 92.7 to 96.9 ms | 100.9 to 103.8 |
| The same, VAAPI at `--qp 24`, 3 runs | 83.4 to 90.4 | 98.6 to 102.7 |
| The same at 30 pictures a second, x264, 2 runs | 128.5 and 134.4 | 140.0 and 141.4 |
| Capture at 960x544, with sound, 3 runs | 58.8 frames/s | 57.2 to 57.3 |
| Capture at the three smaller sizes, 3 runs each | 59.9 | 59.9 |

- **Which PC is faster isn't clear:** the desktop by the sum of the steps, the laptop by
  the round trip. Both gaps are under 10 ms, about what the sum is accurate to.
- **The clip was played** by VLC on the laptop, and by `ffplay` on the desktop, on its
  processor.
- **The desktop's captures were of the lock screen,** silent; the laptop's of LiveArea.

Not tried: several screens, GNOME, and a screen with other proportions than 16:9,
where taps would be off by the width of the bars.

### H7. The cast over Wi-Fi

2026-12-19, at 6e9d32d, the Vita's cable in the laptop. The desktop is on Wi-Fi too
(5 GHz, MediaTek MT7921), with ffmpeg 9.0.3.

- **Finding the Vita works with firewalld on:** 3 searches out of 3. Bazzite's default
  zone, `FedoraWorkstation`, lets in everything above port 1024. A stricter zone may
  still block the answers.
- **The test pattern, the two PCs in turn,** three casts of a minute each:

  | | laptop | desktop |
  |---|---|---|
  | Pictures shown a second | 55.6, 57.9, 58.2 | 58.6, 59.2, 58.9 |
  | Messages lost | 16, 0, 0 | 4, 0, 0 |

  Half an hour earlier, the desktop alone went from 52.5 to 59.6 pictures a second from
  one cast to the next: the radio, as on the laptop.
- **Its 4K Wayland screen:** 55.0 pictures a second over a minute, 39 messages lost, no
  decode error, while the desktop played a video from the Internet over the same Wi-Fi.
- **Lost pictures:** 8 `cast _drop`, no keyframe asked for, no decode error. The session
  cut five times: the picture is back within 0.9 s. ffmpeg 9 can take over 0.5 s to make
  the keyframe, so one time out of five the cast started on a sweep first.
- **The Vita's buttons** reach the desktop's Wi-Fi gamepad (8 buttons and the D-pad;
  the corners and the sticks weren't tried).
- **The sound breaks up a few times a minute** in a cast of the test pattern or a file:
  9, 3 and 5 underruns a minute, two of the three with nothing lost, against 3, 0 and 0
  on the laptop. With ffmpeg 7 and newer, such a sound was held back only 30 ms (H4), too
  little for the Wi-Fi's uneven arrivals. **Fixed the same day (8e8be20):** 160 ms, the picture
  waiting as well ([NOTES.md](NOTES.md#cast-sound)); 1 cut in five minutes, against 13.
  The screen's is held back 80 ms and still cuts now and then: 12 times in 8 minutes.
- **Sound after the picture,** over Wi-Fi, three casts or more of each
  clip:

  | pictures a second | desktop before | desktop now | laptop now | laptop now, over USB |
  |---|---|---|---|---|
  | 24 | -392 to -380 ms | -4 to 0 | -34 to -15 | -33 to -21 |
  | 30 | -255 to -231 | -15 to 12 | 11 to 26 | 16 to 26 |
  | 60 | 27 | -9 to 10 | 12 to 24 | 8 to 23 |

  The desktop over USB wasn't tried: its Vita cable was in the laptop.
- **A real video without the cable:** a game's 1080p30 cinematic, H.264 and 5.1 sound, from
  the desktop for about a minute. The user heard no cut, and the sound matched the picture.
- **The cursor and the touches, at 1bd0b31** (tests W10, C6): three Wi-Fi casts started and
  stopped, followed with a KWin script: no jump, 1 or 2 px from the nudge that keeps the
  cursor visible. Then the screen's cast without the cable, by the user: picture, sound, tap,
  right-click under the finger all fine, and the cursor stayed put.

## What the desktop can't do yet

| | why |
|---|---|
| Cast an area of its screen | touches are put on an area with `xinput`, which needs X11; so `cast start` refuses it |
| Run C5, C6, C7 and C28 | the runner skips them under Wayland: see [H2](#h2-x11-or-wayland) |
| Pass B2 | it looks for the Vita's pointers in X11 |
| Use VAAPI on its second graphics chip | `renderD128` is written in `vitactl.py` |

## Adding a PC

- Copy the repository there, with its `.git` folder, and install the udev rule
  ([README](../README.md#quick-start)). `status` must show the plugin's line.
- Collect what [The PCs](#the-pcs) lists:

  ```bash
  . /etc/os-release; echo "$PRETTY_NAME, kernel $(uname -r), $XDG_SESSION_TYPE, $XDG_CURRENT_DESKTOP"
  lscpu | grep "Model name"; lspci | grep -iE "vga|3d|usb"
  python3 --version; ffmpeg -version | head -1; pactl info | grep "Server Name"
  vainfo 2>/dev/null | grep -E "Driver|H264.*Enc"; lsusb -t
  ```

  Over SSH, the session type reads `tty`: run it in a terminal on the PC itself.
- Add a column, then run H1, H4 and H5 there.
