# TODO

Only open items. What was fixed (video stop, frame rate, USB transfer freeze
and slow mount, file transfer, reboot after video, casting) is described in
the commit messages of plugin builds 110 to 153.

## Sound

Sound works since plugin build 101 (`src/audio.c`); `record` corrects the
sound/picture offset (17 ms, `AUDIO_DELAY_S` in `vitactl.py`). Still to do:

- **Sound capture with a Bluetooth headset.** Since build 200 (2.0.0) the
  capture refuses the route while a headset holds it (both mixers in
  readback) and starts again once it goes, so the PC gets silence then.
  Capturing alongside the headset would mean sharing its readback
  (vitastream leaves that out too).

## Video

- **The blend of see-through overlays, on core 0.** Since 2026-12-13 the rows
  are read by DMA and the opaque bands drawn by the conversion chip: the
  keyboard takes 119 ms of core 0 a second (657 before), the volume bar still
  302 (378 before), nearly all of it blending
  ([docs/NOTES.md](docs/NOTES.md#the-systems-overlay)). Its
  3.9 ms a frame are mostly reads and writes of the frame's uncached memory.
  Leads:
  - Copying the frame's rows under the overlay to cached memory and back by
    DMA (`rowdma.c` does one way), and blending there.
  - The chip for rectangles narrower than the screen: it puts the chroma on
    the wrong rows (the destination's `leftover_stride`, perhaps halved for
    the chroma). And at 896x504 and 864x488, where it would have to scale.
- **960x544 falls just short of 60 frames/s:** 58.8 on the laptop, 57.2 on a
  second PC, on a USB hub or not (30 s recordings with sound, same plugin build).
  Each frame seems to take slightly longer to send than 60 a second allows. The
  second PC's USB controller or its kernel makes it slower, not its ffmpeg
  ([docs/HARDWARE.md](docs/HARDWARE.md), H1 and H3).

## VitaShell's USB transfer: a rare ~30 s hang

Twice on 2026-11-25 (build 111), after input sent into VitaShell during a
capture then `watch stop`, pressing SELECT left VitaShell stuck for ~30 s;
the PC saw no change (so before our driver stopped), then VitaShell came
back without USB transfer. PS frees it earlier, with its state intact. Once
it hung while closing instead: the remount was skipped, and files the PC had
copied didn't show until a reboot (writing to `ux0:` from the Vita in that
state risks the card). Not seen again in 11 runs since (builds 111-114),
including a replay of the boot that froze. Leads: something before
`StopCurrentInternal` in VitaShell's sequence (`sceAppMgrDestroyOtherApp`,
the module load), or a race with something on the PC side then.

**What VitaShell does** (`usb.c` and `modules/usbdevice/main.c` in
TheOfficialFloW/VitaShell; VitaDeploy runs a stock VitaShell 2.02).
Opening: `sceAppMgrDestroyOtherApp`, load `usbdevice.skprx` (its
`module_start` calls `ksceUdcdStopCurrentInternal(2)`, which the plugin
hooks to step aside, `usb_yield`), `sceMtpIfStopDriver(1)` (returns
`0x8054360C`, accepted), `sceUsbstorVStorStart`. Closing:
`sceUsbstorVStorStop`, `sceMtpIfStartDriver(1)`, unload the module, then
remount `ux0:`; `stopUsb()` returns early on any error and skips the
remount. VitaShell locks PS only once USB transfer is up.

**If it comes back:** `./build-vita.sh PROBE=1` (build 122) logs each step
of `startUsb()`/`stopUsb()` (MtpIf, VStor, AppMgr syscalls), every
`ksceUdcdStart/Stop/Activate/Deactivate`, the yield and each change the
retake check sees, with durations, to `ur0:data/VitaSync_probe.txt`, synced
at once. Read it with `vitactl.py pull` (or VitaShell's FTP). The `*Internal`
udcd exports are never called: hook the public ones.

## Restarts during the cast tests (2026-12-16)

The Vita restarted by itself three times on 2026-12-16 while the Y4
failure was being narrowed down. Twice with the cast queue still allocated
in the app's `vsc_open` (probe build): at 20:01 when VitaSync Cast started (the probe log just
stops, no USB call), and around 20:17, a minute after a `push` of the
app's eboot.bin. That queue belonged to the app's process and the plugin
kept using it after the app was killed (fixed: the cast thread allocates
it, see `src/cast.c`), so freed memory written by USB may explain those two.
The third, at 21:44:28, doesn't fit: it came while VitaDeploy was starting,
on a test build with the fix, before any app had opened the stream (no
queue allocated yet); it came 34 s after the plugin took USB, past what the
boot log covers. A fourth, at 21:43:02, was the start that left USB at once
(next item): a restart asked for, not a crash. None on 2026-12-17, across
about ten starts and kills of the Cast app and two henlos. To watch for: any
restart around the Cast app's start, after a `kill`, or with no cast at all.

## The plugin leaves USB a few seconds after it came up

After henlo, `054c:1337` appears, leaves 1 to 2 s later, the Vita restarts
(stock device back 8 s after that), and henlo has to be run again. Whether
it crashes or these are restarts by hand isn't known yet. A build that tells
is in use since 2026-12-12 (below).

**First case with the boot log** (2026-12-16, 21:43:00, start 26 of
`ur0:data/VitaSync_boot.txt`, the first henlo after a reboot): "going down"
(0x100) 13.1 s after the plugin loaded, before it took USB; the PC found the
plugin about 1.4 s later, lost it 1.6 s after that, and the stock device came
back 8.5 s later. That is the table's first row: a restart, a power-off or a
sleep was asked for (the ids don't tell which; the stock device says restart),
and the plugin took USB anyway. Who asked isn't known: henlo was run again
54 s later, with no word of a restart. The boot log holds 33 starts since
2026-12-12: 28 held, 5 going down, none cut off, so no crash in any of them.

**The PC's side** (`testing/usb_starts.py`, from the kernel log): 13 of the
265 starts from 2026-11-21 to 12-12 ended that way, 12 of them 1.36 to 1.99 s
after the PC found the device; 14 of 336 by 2026-12-17. Other short
sessions are spread evenly between 3 and 30 s. Nothing shows in the PC's log
before the drop. It is as old as the plugin: before sound, file transfer and
cast.

- For a crash: that regularity; and after a known kernel panic (`kill`,
  2026-12-05) USB also stayed up 1.5 to 1.8 s. The panic would come 0 to 0.3 s
  after the PC finds the device: around the first heartbeat.
- Also for a crash: a restart asked for on the Vita says "going down", and
  USB leaves 3.7 s later (measured twice with the log below, 2026-12-12). To
  leave that trace by hand, it has to be asked for 1.7 to 2.3 s before the
  plugin connects, 12 times.
- Against: the user remembers no restart there that wasn't their own (not
  sure for 18:01:47 on 2026-12-12).

**The Vita's side:** `./build-vita.sh BOOT=1` logs each step from the
plugin's load to 10 s after it took USB, in `ur0:data/VitaSync_boot.txt`
(`include/bootlog.h`). It's kept on the Vita day to day, in place of the
release build. After a start that didn't hold, run henlo again, then:

```bash
src/linux/vitactl.py pull ur0:data/VitaSync_boot.txt DEST/
testing/usb_starts.py DEST/VitaSync_boot.txt
```

| how that start ended | what it was | next |
|---|---|---|
| `going down`, before USB was taken | a restart by hand, under way when the plugin took USB | `uvc_start` shouldn't take USB while `going_down` (`usb_retake` already doesn't) |
| `going down`, after | an ordinary restart | nothing to fix |
| cut off | a crash, or a forced power-off | its last events say where |

Seen in normal starts, to compare with: from 0.04 to 0.3 s after the attach,
the PC opens and closes the sound device four times, and the plugin takes the
sound route and gives it back two or three times. A crash would fall right
there, but sound can't explain the three cases of 2026-11-21 (it came on
2026-11-22).

If some 60 starts go by without a case, close this item.

## Debug log

`./build-vita.sh DEBUG=1`: the log goes quiet ~25-60 s after the PC
connects (logger thread blocked? `log_buf` full?), so it can't catch a hang,
and a debug build can't be used to study a shutdown (it hangs too). The
probe flavour writes its lines directly instead.

## File transfer

- **File transfer stops answering, then the Vita freezes** (twice on
  2026-12-06, build 132, System Shock's profile build running). Both times
  after a `record` of 80-90 s (the second time with a `pull` of a ~10 MB
  file every few seconds during it): then `pull`, `stat` and `ls` gave "no answer from the
  plugin" or "USB: timed out" while video and input still worked. The
  first time `watch stop`/`watch start` followed (the UVC probe failed,
  then the Vita left USB: maybe the `watch start` freeze fixed on
  2026-12-12, test V5); the second time nothing was sent, and 15 s later
  the video and the heartbeat had stopped too. A reboot fixed both. Lead:
  the file thread blocked in a bulk transfer while the video stream runs.
  **Not reproduced** on 2026-12-06 with build 135 (= 132 + the file
  thread's state in the heartbeat), in three 10-minute runs of back-to-back
  90 s `record`s: 131 pulls of a 14 MB file every 3 s; 211 pulls each cut
  off 0.3-1.5 s in and followed by a full pull; 120 pulls with System
  Shock's profile build in game. No failure; the thread always reported
  0 timeouts and 0 cancels not returned. If it comes back, run
  `vitactl.py status` before rebooting: its "file thread" line (build 135+)
  says where the thread stopped (in a SceUdcd call, in the filesystem, or
  waiting) and counts timeouts and cancels. Weak spot in the code, not seen
  to fire: `cancel_in()`/`cancel_out()` in `files.c` reuse the request
  after 100 ms even if SceUdcd hasn't returned it (counted as "cancels not
  returned").

## Cast (PC to Vita)

Works since plugin build 153 with the VitaSync Cast app (`src/VitaCast`):
picture, sound, gamepad and touchscreen; build 156 adds a keyboard, the
controls map and the long-press right-click, build 162 the sticks as mouse
and wheel. Still to do:

- **The A/V offset with a Bluetooth headset.** `--av-offset` defaults to
  80 ms since 2026-12-12, 30 to 210 for a file (measured on the speaker, tests
  C27 and C10). A headset adds its own delay; a per-output
  setting, or a hint in `status`, could help.
- **What's left of the picture's lag**, about 110 ms since 2026-12-12.
  [docs/NOTES.md](docs/NOTES.md#cast-the-pictures-lag) has the
  split and what was tried. Leads left:
  - The decoder holds each picture 35 ms. Perhaps for a time rather than a
    number of pictures; not proven.
  - The display's wait (13 to 17 ms) stays. Showing a picture at once is refused,
    and timing the PC's pictures on the Vita's refresh would gain about 5 ms, on X11
    only. Both were dropped on 2026-12-15:
    [docs/NOTES.md](docs/NOTES.md#shortening-the-displays-wait-dropped).
  - Not measured: a button or a touch on the Vita to the PC.
- **Bypassing the PC's compositor, in a real game.** Measured on the laptop only, on
  a black test window without the Vita (2026-12-14): 30 ms to capture and scale,
  not 37. To test:
  - **On the laptop (Cinnamon, X11):** a game full screen, then borderless, cast to
    the Vita: the lag, the pictures shown a second, any tearing. With the setting
    off, then on:
    `gsettings set org.cinnamon.muffin unredirect-fullscreen-windows true`.
    Off, only a window that asks for the bypass (`_NET_WM_BYPASS_COMPOSITOR`) gets
    it; on, one that redraws constantly does too. Either way it has to cover the
    whole screen, panel included; borderless is then the same as full screen.
  - **On the desktop (KDE, Wayland):** whether a full-screen game comes sooner than
    a windowed one. Not looked into: the cast gets its picture from KWin there, so
    there may be nothing to bypass.
- **Learning a gamepad target** in `map learn`: it only learns keys and
  mouse buttons (no gamepad on the PC to press); gamepad targets go through
  the file or `map edit`.
- **Wayland:** casting the whole screen works on KDE
  ([docs/HARDWARE.md](docs/HARDWARE.md#h6-the-cast-of-the-screen)). Left to do:
  - An area of the screen, or a single window: touches are put on an area with
    `xinput` (X11). KWin may do it through its D-Bus settings for a touchscreen.
  - Cinnamon: its portal has no ScreenCast. Try again when Mint adds it.
  - GNOME and several screens: not tried.
- **The Vita's keyboard** (target KEYBOARD) hides the PC's picture while
  it shows (the dialog covers the screen; the picture behind is frozen).
  It draws at about 24 frames/s with `watch` running (C16, 2026-12-08),
  59.6 without (C16, 2026-12-17: 4,923 frames in 82.6 s). Layout tables
  only for fr and us (`KEYMAP_LAYOUTS` in `vitactl.py`); Ç and characters the layout has no
  key for are skipped; the PC's Caps Lock turns lower case into upper
  case. A `vitactl.py touch` on the ✕ at the dialog's top left doesn't
  close it, though a finger does: tests can't cancel it (the collapse
  button and ○ take a `touch` or a `press`, but both type the text).
- **VAAPI** on this PC's Intel driver only does constant QP, and its own
  access unit delimiters are broken (`h264_metadata` inserts them instead).
- **VAAPI on AMD** works (2026-12-13, RX 7800 XT) and can hold a bitrate: it could
  aim at `--bitrate` there. `vitactl.py` always uses the first chip
  (`renderD128`).
- **VAAPI's filler isn't measured on the desktop's AMD chip.** On the laptop it cut
  the lag and brought `--qp 16` back to 60 pictures a second
  ([docs/NOTES.md](docs/NOTES.md#filler-after-vaapis-pictures)).

## Cast over Wi-Fi

Works since 2026-12-19, on the laptop and on the Bazzite desktop
([README](README.md#wi-fi), tests W1 to W8, [H7](docs/HARDWARE.md#h7-the-cast-over-wi-fi)).
Still to do:

- **A film from a PC with ffmpeg 7 or newer, over USB:** its sound should match the picture
  since 2026-12-19, as it does over Wi-Fi; not measured.
- **Losses in bursts over Wi-Fi:** seen twice on 2026-12-19, on the laptop. During W7, 42
  pictures lost within about 4 s, some 5 s after the Vita woke up; later, 34 in a 14 s cast,
  without a sleep. Three casts of a minute right after lost 6, 0 and 1. It is not the
  wake-up alone, then; the cause isn't known. In between, the ping to the router itself went
  from 1 to 115 ms. To try: `status` read every second, with a ping to the router and one to
  the Vita next to it.
- **A PC on Ethernet:** both PCs are on Wi-Fi too, so each packet crosses the air
  twice. One crossing should lose less and arrive sooner; not measured.
- **Battery life** of the Vita during a cast without the cable: not measured.

## Ideas (very low priority)

Not things to fix: ways the project could grow, kept with what was found.

### The cast's gamepad as a known controller

Today (checked 2026-12-08) the PC sees a generic gamepad: "SONY PSVita",
`054c:1337`, bound to `hid-generic` (neither `xpad` nor `hid-playstation`
claims it), 15 buttons `BTN_SOUTH`..`BTN_THUMBR`, two sticks, a hat, no
analog triggers. SDL names it in Xbox terms (A/B/X/Y) since it uses the
standard codes, so SDL and Steam games, and Proton games (which turn any
SDL controller into an Xbox one), already take it. A known identity would
mainly help games that only accept `xpad` devices, and give PlayStation
prompts for a DS4. A map profile can't do this: it only picks which button
of the same device a control presses.

- **Xbox 360 (the practical one).** `xpad` takes any device of about 40
  vendors, whatever the product ID, that has an Xbox 360 interface
  (vendor class `FF/5D/01`: `modinfo xpad`). Sony's `054c` isn't among
  them; `1209` (pid.codes, free for open-source projects) is. So: a
  pid.codes product ID for VitaSync, one more interface `FF/5D/01` with an
  interrupt endpoint each way, and the 360's 20-byte input report
  (buttons, sticks, two analog triggers; rumble comes back on the OUT
  endpoint). `xpad` claims only that interface: video, files, cast and
  the other HID devices keep their drivers, and nothing pretends to be
  Microsoft. Check first that the Vita's USB controller has two
  endpoints left (7 interfaces now). Windows would also take it, through
  the Microsoft OS descriptors third-party 360 pads use. Also check first
  that a plugin can set the vendor at all: `idVendor` is 0 in
  `usb_descriptors.h` and the Vita fills in `054c`, while
  `ksceUdcdActivate` only takes a product ID. This is the only reason to
  leave `0x1337` (vita-udcd-uvc's `UVC_USB_PID`): another product ID
  under Sony's `054c` would change nothing but the number (dropped from
  Small things on 2026-12-09).
- **Xbox One.** `xpad` handles it too (`FF/47/D0`), but its protocol (GIP)
  needs a start-up handshake, for nothing more than the 360 on a PC.
- **DualShock 4.** `hid-playstation` takes only Sony's own IDs
  (`054c:05c4`, `054c:09cc`), so the whole device would have to be one.
  It would then claim the plugin's single HID interface, which also
  carries vitactl's input, the cast's touchscreen, mouse and keyboard:
  those would need another arrangement (or a switch of identity). It
  also reads feature reports at probe (calibration 0x02, MAC, firmware)
  and refuses the device without them, and the report has analog
  triggers, a touchpad and motion data (the Vita has motion sensors and
  two touch panels to fill them). In return: PlayStation prompts, and
  touchpad and gyro in the games that use them.

### The virtual DualShock 4: what it doesn't do

Since 2.0.0, `GYRO = PAD` makes a virtual DualShock 4 on the PC
(`VirtualDS4` in `vitactl.py`, through `/dev/uhid`; README, test C24). Left
out:

- **The generic gamepad stays listed.** "SONY PSVita" is grabbed and sends
  nothing, but a game that takes the first controller may take that one:
  see "One controller, made by the PC" below.
- **No gyroscope with SDL 2.30.0** (Ubuntu 24.04's; checked 2026-12-12).
  Its hidapi drops a USB hidraw device without a USB parent, and its evdev
  path doesn't offer the "Motion Sensors" device, even readable by the
  user. A virtual Bluetooth DualShock 4 (reports of 78 bytes with a CRC)
  might get through.
- **125 samples a second:** `sceMotionGetState` has a new one every 8 ms; a
  real DualShock 4 on USB sends 250. `sceMotionGetSensorState` gives raw
  samples and may have more.

### One controller, made by the PC

With `GYRO = PAD` the PC lists two controllers: the DualShock 4 and the
silent "SONY PSVita". The second can't go away while the Vita stays
connected: it's a collection of the plugin's HID descriptor, read once at
connection. Unbinding `hid-generic` would take the mouse, the keyboard and
the touchscreen with it, and connecting again with another descriptor would
cut the cast.

The way to do it: the plugin sends the gamepad's state as a vendor report,
as it does for the motion (report 9), and `vitactl.py cast` makes the
controller through `/dev/uhid`, generic or DualShock 4. Games would see one
controller during a cast, and none when the Vita is only plugged in. An
Xbox 360 identity (above) might then be made on the PC too, without
touching the USB descriptors (not looked into).

The cost: a new cast protocol, `/dev/uhid` (the udev rule) needed even for
the plain gamepad, no gamepad with an older `vitactl.py`, and changes to
`map learn` and to tests B2 and C4, which look for "SONY PSVita".

Worth it if a game takes the wrong controller. Until then, SDL can be told
to skip it: `SDL_GAMECONTROLLER_IGNORE_DEVICES=0x054c/0x1337` (checked
2026-12-12 with SDL 3.4.18 and 2.30.0: no longer listed). In Steam that
would be a game's launch option, followed by `%command%` (not tried).

### Zones on the front screen

Asked for on 2026-12-19, for after 2.0.0. Only the rear touchpad has zones
(`REAR_UL` to `REAR_LR`, `rear_corners` in the app's `input.c`); the front
screen is one touchscreen, or the DualShock 4's touchpad. `FRONT_UL`,
`FRONT_UR`, `FRONT_LL` and `FRONT_LR` could take the same targets (L2, R2, a
key...), off by default, the rest of the screen staying a touchscreen.

- To settle: how large a zone is, whether the app draws it over the picture,
  and what a finger does when it slides in or out of one (probably: it stays
  what it was when it landed).
- A finger in a zone must reach neither the PC's touchscreen nor the long
  press, and a second finger must work as the touchscreen meanwhile: today
  only one is followed (`front_touch`).
- To change: new sources at the end of `enum cast_src` (`cast_proto.h`; the
  map has room for 32, 23 are used), the app, `vitactl.py`, `vitamap.py` and
  the example map. Not the plugin: it passes the map on as it is.

### Two fingers in a cast

Today the front panel reaches the PC as a single-touch touchscreen ("SONY
PSVita Touchscreen", report 4: tip, X, Y). It shares the plugin's one HID
interface with the gamepad, both mice and the keyboard, all bound to
`hid-generic`. Two fingers could scroll and pinch. Two ways, looked at on
2026-12-11; neither was tried:

- **Gestures in the app.** The app already reads the panel
  (`sceTouchPeek`). Two fingers moving together turn the relative mouse's
  wheel and pan (1/120 notch, protocol 7). Spreading or closing them sends
  Ctrl + wheel, after moving the absolute mouse to their midpoint. Nothing
  changes in the plugin or the descriptor, and it works in any app that
  zooms with Ctrl + wheel. Ctrl has to reach the PC before the wheel and
  leave after it, because the plugin sends one report per call, in turn
  (`input_send_changes` in `cast.c`).
- **A real multitouch touchscreen** (Contact ID, Contact Count, a Contact
  Count Maximum feature report). From the kernel's source, not checked on
  this PC: a Contact ID puts the device in hid-core's multitouch group, so
  `hid-multitouch` takes the whole interface. In its default class it
  ignores every collection that isn't touch (`export_all_inputs` off), so
  the gamepad, mice and keyboard would be lost. Ways around: the Windows 8
  certification blob (a feature report that selects `MT_CLS_WIN_8`, which
  exports everything), or a touchscreen on its own interface (another
  interrupt endpoint; EP1-7 are taken, so check that the Vita has one
  left). Device names may change. Pinching then only works in apps that
  handle touch gestures.

### An option to hide the cursor

Asked for on 2026-12-12, for later. What it should cover is open: only the
cast's picture (`-draw_mouse 0` in `cast_ffmpeg_cmd`, always 1 today), the
PC's own screen too while a cast runs (an X client that keeps
`XFixesHideCursor`), or leaving the pointer hidden after the plugin connects
(a setting kept on the Vita: no PC software runs then).

### VAAPI with a bitrate (HuC firmware)

`--encoder vaapi` takes the encoding off the CPU, which is what starves it
when `watch` runs alongside an x264 cast (`cast start` warns). But on this
PC it only does constant QP: `vainfo` (checked 2026-12-09) lists H.264
encoding only as `VAEntrypointEncSliceLP`, the UHD 620's low-power mode,
which needs Intel's HuC firmware for bitrate control (CBR/VBR). The
firmware is installed (`kbl_huc_*` in `/lib/firmware/i915/`); whether it
loads wasn't checked (needs root):
`sudo cat /sys/kernel/debug/dri/0/gt/uc/huc_info`. If it doesn't, the
kernel option `i915.enable_guc=2` (then a reboot) usually loads it. With
HuC: give `h264_vaapi` the bitrate in `cast_ffmpeg_cmd` (`-b:v`, `-maxrate`
and `-bufsize` instead of `-qp`, keeping `--qp` as an option), check that
the Vita's decoder takes the stream, compare the picture with x264 at 8M,
and see whether its own access unit delimiters still need `h264_metadata`.
Then VAAPI could become the default when the GPU supports it. The MX150 in
this PC is no way out: its chip (GP108) has no NVENC, so `h264_nvenc`
can't use it, and it is off anyway (`prime-select intel`).
