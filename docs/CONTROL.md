# Controlling the Vita from the PC

See, hear and drive the Vita from a Linux PC, and copy files, over its USB cable. To install VitaSync first,
see the [README](../README.md#install). You don't need the VitaSync Cast app for this.

- [Status](#status)
- [Video](#video)
- [Watching live](#watching-live)
- [Sound](#sound)
- [Input](#input)
- [Files](#files)
- [Scripts](#scripts)

Commands are written for the folder of a release. From the repository, use
`./src/linux/vitactl.py` instead of `./vitactl.py`.

## Status

```bash
./vitactl.py status     # the devices, the video, the versions, and what the plugin reports
./vitactl.py version    # only the versions: vitactl.py's, the plugin's and the app's
```

VitaShell still works: opening its USB transfer takes USB away from the plugin, which takes it back by itself
a few seconds after you close it.

## Video

`watch` receives the Vita's screen in the background; `shot`, `record` and `analyze` use what it receives.

```bash
./vitactl.py watch start                     # start receiving the screen
./vitactl.py watch start --size 864x488      # smaller
./vitactl.py watch status
./vitactl.py shot menu.png                   # save the next frame
./vitactl.py record 10 clip.mkv --before 5   # save the next 10 s, and the 5 s before (15 at most)
./vitactl.py analyze clip.mkv                # frame rate, freezes, sudden changes, input delays
./vitactl.py watch stop
```

The latest picture is always in `$XDG_RUNTIME_DIR/vitactl/latest.png`.

| `--size` | Frames per second |
|---|---|
| 960x544 (default) | 57 to 59, depending on the PC (up to 1 less while the Vita's keyboard or volume bar shows) |
| 896x504 | 60 |
| 864x488 | 60 |
| 480x272 | 60 |

Screenshots are always 960x544; recordings keep the real size.

**If the Vita leaves USB** (VitaShell's USB transfer, the cable, a restart), `watch` waits for it, for as long as
it takes, and starts again about 2 s after it's back. `watch status` says "waiting for the Vita" meanwhile. It
tries only once: if that fails, `watch` stops, and `watch status` says why.

**The Vita stays awake** while the video or the sound streams: a short press on the power button does nothing.
To put it to sleep, run `watch stop` first.

## Watching live

Any program that reads a USB camera can show the Vita's screen: ffplay, VLC, OBS... Only one program can read it
at a time, so stop `watch` first. `./vitactl.py status` gives the device (`video: /dev/videoN`).

```bash
./vitactl.py watch stop
ffplay -f v4l2 -input_format nv12 -video_size 960x544 \
       -fflags nobuffer -flags low_delay -framedrop /dev/video2
ffplay -nodisp -f alsa -fflags nobuffer hw:CARD=PSVita,DEV=0   # the sound, in another terminal
```

- **In VLC:** Media > Open Capture Device, video `/dev/videoN`, audio `hw:CARD=PSVita,DEV=0`, size 960x544,
  format NV12.
- Any size from the table above works.
- If the colours look wrong, set full range and BT.601 in the program.
- Input commands work meanwhile; `shot` and `record` don't, since they need `watch`.

## Sound

`watch start --audio` receives the sound with the video, so `record` saves both.

Without `watch`, the Vita is a sound card called `PSVita` (48 kHz, stereo, 16-bit):

```bash
arecord -D hw:CARD=PSVita,DEV=0 -f S16_LE -r 48000 -c 2 -d 10 sound.wav
```

While the PC listens, the Vita keeps playing its sound on its speaker or headphones, and its volume buttons still
work. That's on firmwares 3.60 to 3.74; on others the Vita stays silent until the PC stops listening, and
`status` says so.

With a Bluetooth headset connected to the Vita, the PC gets silence
([why](TROUBLESHOOTING.md#no-sound-with-a-bluetooth-headset)).

## Input

```bash
./vitactl.py press CROSS             # tap a button
./vitactl.py hold L R 2000           # hold buttons, for this many milliseconds
./vitactl.py stick L 128 0 1000      # move a stick: 0 to 255, 128 is the centre
./vitactl.py touch 480 272           # touch the screen, in pixels (960x544)
./vitactl.py swipe 480 450 480 100   # one finger moving
./vitactl.py pinch 480 272 100 400   # two fingers spreading: zoom in
./vitactl.py touch --rear 480 272    # the rear touchpad, behind that pixel
./vitactl.py kill                    # quit the running game
```

- **Buttons:** `CROSS CIRCLE TRIANGLE SQUARE UP DOWN LEFT RIGHT L R START SELECT PS VOLUP VOLDOWN`.
- Input works with or without the video. Don't stop `watch` in the middle of an input command: that releases
  everything.
- `kill` quits a game as you would by hand: PS, then it peels off the game's LiveArea page. Run it while the game is
  on screen.

## Files

```bash
./vitactl.py ls ux0:data
./vitactl.py push myfile.txt ux0:data/      # to the Vita, into a folder
./vitactl.py pull ur0:data/somefile.log .   # to the PC
./vitactl.py push -r myfolder ux0:data/     # a whole folder
```

Also `mkdir`, `rm` (one file), `rmdir` (an empty folder), `mv` (rename or move) and `stat`.

- **Safe for the memory card:** the Vita reads and writes every file itself; the card is never shared with the PC as
  a disk.
- **Before deleting or replacing** a file, it asks (`[y/N]`); in scripts, add `--yes`. `-r` never replaces a file.
- **Only** `ux0:`, `ur0:`, `uma0:`, `imc0:`, `xmc0:` and `grw0:` can be reached. The system partitions are refused.
- **An interrupted copy** never leaves half a file in place of the old one. What was copied stays next to it as
  `NAME.vstmp`, and the next `push` or `pull` of that file goes on from there, or starts over if the two don't match.
  `--no-resume` always starts over. If you give up on a copy, delete its `.vstmp` with `rm`.
- **Speed:** about 10 MB/s to the Vita and 15 MB/s from it, even while the video runs.
- Dates are in the PC's local time.

## Scripts

Each action is one command, so a shell script or an AI agent can drive the Vita. `run` also plays a list of
commands from a file, one per line, with `wait` in milliseconds:

```bash
./vitactl.py run steps.txt
```

```
press PS
wait 1000
touch 480 272
```

To test homebrew this way with Claude Code, see the `vita-testing` skill in [BUILD.md](../BUILD.md#for-developers).
