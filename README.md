# VitaSync

See and hear your PS Vita on a Linux PC, control it, and copy files to and
from it, all over its USB cable and from the command line. VitaSync is a
kernel plugin for the Vita plus a small Linux tool, `vitactl.py`.

<p align="center">
  <img src="docs/demo.webp" width="960" alt="The Vita's screen on a Linux PC, driven with vitactl.py: LiveArea, then a file sent over VitaShell's FTP">
</p>

<p align="center"><em>
  Fully automated: Claude (Anthropic's AI, in Claude Code) drove the Vita with
  <code>vitactl.py</code>, from the LiveArea tour to the file sent over
  VitaShell's FTP, and recorded it with <code>vitactl.py record</code>. No
  hands on the Vita.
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

- **Video:** the Vita shows up as an ordinary USB camera called "PSVita",
  53 to 60 frames per second depending on the size.
- **Sound:** the Vita is also a USB sound card carrying everything it plays.
  The person holding the Vita still hears it.
- **Input:** buttons, both sticks, front and rear touch (one or two fingers),
  PS and volume, sent from the PC.
- **Files:** list, copy, rename and delete files on the Vita over the same
  cable, without VitaShell, even while a game runs.
- **VitaShell still works:** opening its USB transfer takes USB away from the
  plugin, and the plugin takes it back by itself a few seconds after you close
  it.

## Requirements

- A PS Vita that loads taiHEN plugins (HENkaku, henlo and the like).
- A Linux PC with Python 3 and `ffmpeg`.
- Docker, to build the plugin.
- The Vita's USB cable.

## Install

1. **Build the plugin** (Docker image `vitasdk/vitasdk:2026.08`):

   ```bash
   ./build-vita.sh          # writes src/VitaSync/VitaSync.skprx
   ```

2. **Copy it to the Vita.** With VitaShell (USB transfer or FTP), put
   `VitaSync.skprx` in `ur0:tai/`, and add it to `ur0:tai/config.txt`:

   ```
   *KERNEL
   ur0:tai/VitaSync.skprx
   ```

3. **Restart the Vita** completely (and run henlo, if that's how your plugins
   load). The plugin takes over USB about 40 s later: `lsusb` shows
   `054c:1337`.

4. **Once, on the PC**, let your user reach the Vita over USB (input, files)
   and keep its USB awake:

   ```bash
   sudo cp src/linux/70-vitasync.rules /etc/udev/rules.d/
   sudo udevadm control --reload && sudo udevadm trigger
   ```

To update the plugin later, no VitaShell needed: copy the new build over the
old one with `./src/linux/vitactl.py push --yes src/VitaSync/VitaSync.skprx
ur0:tai/VitaSync.skprx`, then restart the Vita.

## Use

All commands are `./src/linux/vitactl.py <command>`; `--help` lists them all.

### Video

```bash
./src/linux/vitactl.py watch start                  # keep the screen in $XDG_RUNTIME_DIR/vitactl/latest.png
./src/linux/vitactl.py watch start --size 864x488   # smaller, 60 frames/s
./src/linux/vitactl.py shot menu.png                # the next frame
./src/linux/vitactl.py record 10 clip.mkv --before 5   # the next 10 s and the 5 s before
./src/linux/vitactl.py analyze clip.mkv             # frame rate, freezes, sudden changes, input delays
./src/linux/vitactl.py watch stop
```

| `--size` | frames/s |
|---|---|
| 960x544 (default) | 53 |
| 896x504 | 60 |
| 864x488 | 60 |
| 480x272 | 60 |

Shots are always 960x544; recordings keep the real size.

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

Any size from the table works (`864x488` for a full 60 frames/s). The Vita
keeps playing its own sound too. In VLC: Media > Open Capture Device, video
`/dev/videoN`, audio `hw:CARD=PSVita,DEV=0`, size 960x544, format NV12. If
the colours look wrong in a program, set full range and BT.601. Input
commands work meanwhile; `shot` and `record` need `watch`.

### Sound

`watch start --audio` keeps the sound with the video, so `record` saves both.
On its own, the Vita is the sound card `PSVita` (48 kHz, stereo, 16-bit):

```bash
arecord -D hw:CARD=PSVita,DEV=0 -f S16_LE -r 48000 -c 2 -d 10 sound.wav
```

While the PC listens, the Vita keeps playing its sound on its speaker or
headphones, and its volume buttons still work (firmwares 3.60 to 3.74; on
others it stays silent until the PC stops listening, and `status` says so).

### Input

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

### Files

```bash
./src/linux/vitactl.py ls ux0:data
./src/linux/vitactl.py push myfile.txt ux0:data/         # into a folder
./src/linux/vitactl.py pull ur0:data/somefile.log .
./src/linux/vitactl.py push -r myfolder ux0:data/        # a whole folder
./src/linux/vitactl.py mkdir | rm | rmdir | mv | stat ...
```

- The Vita reads and writes every file itself: the memory card is never
  shared with the PC as a disk.
- Only `ux0:`, `ur0:`, `uma0:`, `imc0:`, `xmc0:` and `grw0:` are reachable;
  the system partitions are refused.
- Deleting or replacing a file asks first (`[y/N]`; in scripts, `--yes`).
  `rmdir` only deletes empty folders, and `-r` never replaces anything.
- An interrupted copy never leaves half a file in place of the old one.
- Speed: about 10 MB/s to the Vita and 15 MB/s from it. The video keeps
  running meanwhile.
- Dates are shown as the Vita reports them, in UTC.

### Scripts and status

`./src/linux/vitactl.py run steps.txt` runs one command per line, plus `wait ms`.
`./src/linux/vitactl.py status` shows the devices, the video, and what the plugin
reports (its build number, input, sound).

## Troubleshooting

- **`watch start` fails:** follow its advice and try once more, but don't
  retry in a loop. Unplugging and replugging the cable often helps; otherwise
  restart the Vita.
- **The Vita doesn't boot properly, or a plugin misbehaves:** restart it and
  hold **L** while plugins load (at boot, or when leaving henlo's menu) to
  skip them.
- **VitaShell's USB transfer** works normally. Rarely, VitaShell hangs for
  about 30 s when you open or close it; PS gets you out. If it happened while
  closing, restart the Vita before changing anything on `ux0:`.
- **Bluetooth headset:** don't capture the sound while one is connected; it
  can leave the Vita's sound distorted until a restart.
- **The Vita won't go to sleep** while the video runs: `watch stop` first.

Open problems are listed in [TODO.md](TODO.md).

## For developers

- `./build-vita.sh DEBUG=1` adds a log in `ur0:data/VitaSync_log.txt`;
  `./build-vita.sh PROBE=1` logs every USB call to
  `ur0:data/VitaSync_probe.txt`. All flavours write the same
  `src/VitaSync/VitaSync.skprx`.
- [src/VitaSync/README.md](src/VitaSync/README.md): what the plugin exposes over USB.
  The file transfer protocol is in `src/VitaSync/include/files.h`, the input
  report in `src/VitaSync/include/usb_descriptors.h`.
- [TESTING.md](TESTING.md): an end-to-end test of video, sound, input, the
  file transfer over USB and VitaShell's FTP.
- `.claude/skills/vita-testing/`: a Claude Code skill that tests homebrew
  builds on the Vita with all this. Copy the folder to `~/.claude/skills/`;
  each project describes itself in `.claude/vita-testing.md`.

## ⚠️ Warning

VitaSync is a prototype, not an official release. The plugin runs in the
Vita's kernel, so a bug can hang the console: restart it and hold **L**
while plugins load to skip them.
