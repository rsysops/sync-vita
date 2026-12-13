# Comparing PCs

VitaSync was built and measured on one laptop. This page plans the same
measurements on other PCs, to learn which figures come from the Vita and which
from the PC: its USB port, its session type (X11 or Wayland), its ffmpeg, its
processor and its graphics.

The laptop's figures are explained in [PERFORMANCE.md](PERFORMANCE.md), and the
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
| H.264 encoders `vitactl.py` can use | x264; VAAPI, constant quality only | x264; VAAPI (listed by `vainfo`, not tried) |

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
| Cast | works | not tried | not tried |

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
  ([PERFORMANCE.md](PERFORMANCE.md#capture-sound)).
- **The frames go missing at regular intervals:** about 1 in 21 on the desktop,
  1 in 50 to 70 on the laptop. That looks like each frame taking a little longer
  to send than the 16.7 ms between two pictures (worked out from the rates
  without sound: about 16.9 ms on the laptop and 17.4 on the desktop), rather
  than like USB stalling now and then. This size is the only one that fills USB
  (47 MB/s), so a small difference in speed shows.
- **Why the desktop is slower isn't known.** The controller (both tried are
  AMD's), the kernel and ffmpeg still differ (H3).
- **The file speeds aren't comparable yet:** the files weren't the same.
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
| [H2](#h2-x11-or-wayland) | X11 or Wayland | laptop | to do |
| [H3](#h3-ffmpeg-6-or-9) | ffmpeg 6 or 9 | desktop | to do, next |
| [H4](#h4-a-cast-without-the-screen) | the two PCs, casting a file | both | to do |
| [H5](#h5-x264-or-vaapi) | x264 or VAAPI | both | to do |
| [H6](#h6-the-cast-of-the-screen) | the two PCs, casting the screen | both | blocked: no Wayland grab |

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

- **Do, in each session:**
  - the capture: V1, V2, A1;
  - input to the Vita: I2, I3;
  - the cast of the test pattern: C2, C3, C9;
  - the cast of the screen (`cast start`): a shot of what the Vita shows;
  - by hand: the Vita's touchscreen and mouse on the PC's desktop, and its
    keyboard (C16).
- **Don't run C5, C6, C7 and C28 under Wayland.** The runner keeps their clicks
  and keys off the desktop with `xinput float`, which needs X11. Under Wayland it
  finds nothing to detach and goes on, so **they would land on the open
  windows**.
- **Expected under Wayland:**
  - the capture and the test pattern don't change;
  - the cast of the screen is black or incomplete: `x11grab` sees X11 windows at
    best;
  - with an area `WxH+X+Y`, touches land in the wrong place, since `vitactl.py`
    sets their matrix through `xinput`;
  - B2 fails: it counts the pointers that X11 knows.
- **Record:** what works, what doesn't, and the message `vitactl.py` gives.

### H3. ffmpeg 6 or 9

On the desktop, on one port. An ffmpeg 6.1 in a container
(`distrobox create --image ubuntu:24.04`) runs against the same kernel and USB.
`vitactl.py` runs inside too, and must see `/dev/video*`, the sound card and
`/dev/hidraw*`.

- **Do:** H1's loop at 960x544 only, then the test pattern (C2), with each
  version. Compare the processor time of `watch`'s ffmpeg over 60 s too.
- **What to look for:** 57.2 frames/s with sound today, against the laptop's 58.8.
  If ffmpeg 6.1 changes nothing, the controller and the kernel are left: starting
  the desktop on a Linux Mint live USB stick would tell them apart, as it brings
  the laptop's system to the desktop's hardware.
- **On the laptop too,** after any change to an ffmpeg command: the same line has
  to work with both versions.
- **Record:** rates, processor time, any warning in
  `$XDG_RUNTIME_DIR/vitactl/ffmpeg.log`.

### H4. A cast without the screen

Casting a file or the test pattern needs no X11, so both PCs can do it today.

- **Do:** VitaSync Cast open on the Vita. C1, C2, C3, C9, C10 and C25, then one
  minute of the same 60 fps H.264 file on each PC, with `vitactl.py status`
  before and after.
- **On the desktop,** run these tests by name:
  `testing/run-auto.py --only C1,C2,C3,C9,C10,C25`. Its report needs the
  repository's `.git` folder to name the commit.
- **Record:** pictures shown a second, pictures skipped, decode errors, sound
  underruns, the A/V offset, the processor time of ffmpeg.

### H5. x264 or VAAPI

- **Choose the chip first.** `vitactl.py` always uses `/dev/dri/renderD128`: on
  the desktop that is the RX 7800 XT, and the processor's own graphics is
  `renderD129`.
- **Do:** H4's file with x264 at 8 Mbit/s, then with `--encoder vaapi` at
  `--qp 16` and 24. On the desktop, start with one minute and a shot: no AMD chip
  has ever been tried with the Vita's decoder.
- **Also on the desktop:** does its VAAPI hold a bitrate (`-rc_mode CBR` or
  `VBR`)? The laptop's doesn't without extra firmware. If it does, VAAPI could
  aim at `--bitrate` where the driver allows it ([TODO.md](../TODO.md)).
- **And `watch` with a cast at the same time,** which starves the laptop: does
  the desktop keep up, with x264?
- **Record:** pictures shown a second, decode errors, processor time, the
  stream's bitrate, a shot.

### H6. The cast of the screen

The whole lag, the sound's offset and C11, as in C27. It waits for
`vitactl.py` to grab a Wayland screen. Until then the desktop's lag can't be
measured: `testing/cast_latency.py pc` draws and grabs with X11 too.

Two differences to expect then: the desktop's screen has four times the
laptop's pixels to copy and scale down, and its compositor isn't Cinnamon's.

## What the desktop can't do yet

| | why |
|---|---|
| Cast its screen | the grab is X11 only (`x11grab`), and no X11 session is installed |
| Put touches on an area of the screen | done with `xinput`, which isn't installed and needs X11 |
| Run C5, C6, C7 and C28 | they stop with an error, without `xinput`. Don't install it to get past that: see [H2](#h2-x11-or-wayland) |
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
