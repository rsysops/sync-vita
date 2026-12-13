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
- **Long captures.** 3 minutes showed no drift problem; check 30 minutes or
  more (the ring skips or rebuffers, counted in `status`).

## Video

- **The overlay's cost on core 0.** With the next frame prepared while the
  current one is sent (`frame_ahead` in `main.c`, 2026-12-12), the capture
  runs at 58 frames/s with the keyboard or the volume bar up, and 60
  without; but the plugin then takes 663 and 378 ms of core 0 a second, as
  before. A game that barely keeps 60 feels it while an overlay shows:
  System Shock 58.7 with the volume bar, 60 without a capture or without an
  overlay. What's left per frame with the keyboard
  (`./build-vita.sh TIMING=1`): blending 6.4 ms, mostly memory, and reading
  the shell's rows 4.3 (49 MB/s, through `ksceKernelCopyFromUserProc`).
  Lead: reading them by DMA from their physical address
  (`SceDisplayFrameBufInfo.paddr`, `ksceKernelDmaOp*` as in `speaker.c`),
  without the CPU. Reading more rows per frame would also remove the thin
  stripes while a pressed key's bubble fades. Tried, no gain: the second
  frame buffer in cached memory.

## Input

- **Taps don't reach the system message box.** A game's `sceMsgDialog`
  (System Shock's "data files are missing" box, user message, one OK button)
  ignores `touch` on its OK, while a tap by hand closes it (checked
  2026-12-06, build 132). The same game's system keyboard (`sceImeDialog`)
  takes `touch` fine, keys and Enter. So the message box reads the touch
  panel by a path the hooks in `main.c` don't patch. Lead: find which
  export the dialog uses (SceShell or SceCommonDialog), for example by
  logging which hook fires during a tap on each dialog. Buttons work: × takes
  two presses there, but so it does by hand (the first press only shows
  the focus).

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

## The plugin leaves USB a few seconds after it came up

After henlo, `054c:1337` appears, leaves 1 to 2 s later, the Vita restarts
(stock device back 8 s after that), and henlo has to be run again. Whether
it crashes or these are restarts by hand isn't known yet. A build that tells
is in use since 2026-12-12 (below).

**The PC's side** (`testing/usb_starts.py`, from the kernel log): 13 of the
265 starts from 2026-11-21 to 12-12 ended that way, 12 of them 1.36 to 1.99 s
after the PC found the device. Other short sessions are spread evenly between
3 and 30 s. Nothing shows in the PC's log before the drop. It is as old as
the plugin: before sound, file transfer and cast.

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
  80 ms since 2026-12-12, 160 for a file (measured on the speaker, tests
  C27 and C10). A headset adds its own delay; a per-output
  setting, or a hint in `status`, could help.
- **What's left of the picture's lag**, about 110 ms since 2026-12-12 (230
  before; test C27 has the split). The largest parts:
  - Held by the decoder, 35 ms: it doesn't stay under 2 pictures. No help on
    2026-12-13: a tiny picture that changes nothing after each real one (a P
    picture of about 30 bytes that skips every block and that nothing refers
    to), meant to push the real one out sooner. The decoder takes them
    without an error (about 58 a second, 6.3 ms each), but then keeps 4 or 5
    pictures inside: each real one is still held 36 ms, and waits 14 ms
    before the decoder instead of 2. In all 74 ms on the Vita, not 60 (10
    stretches of 10 s with, 9 without, same cast). Perhaps it holds for a
    time rather than a count; not proven.
  - Waiting for the display, 17 ms: the pictures come unevenly, so some
    have to wait. The grab is even (99 % within 14 to 20 ms of the one
    before); what leaves ffmpeg isn't (48 to 74 %). No help on 2026-12-12:
    other thread counts and scalers; then, with a 60 fps video playing, a
    960x544 desktop (`xrandr --scale-from`: 3 ms less, but less even) and
    the "performance" power mode (1 ms less). This PC's processor (15 W)
    runs at about 1.8 GHz in both modes once the video and the cast have
    used up its short boost. `--encoder vaapi` helps a little. From the grab
    to ready to send: 20 ms instead of 26, 5 % over 28 instead of 60. On the
    Vita, two casts each: 64 ms at `--qp 24`, 66 at 16 (x264's quality on
    that video), 67 with x264. The pictures wait less (2 ms, not 6) but the
    decoder holds them longer (43 to 47 ms, not 41), and 2.5 to 3.3 vblanks
    a second have nothing new, not 1.8; cutting them into slices as x264
    does changes nothing. Scaling on the graphics chip is a dead end here:
    the iHD driver (Ubuntu's free build) has no video processing, and with
    i965 fetching the small picture back takes about 50 ms (20 pictures/s).
    Not tried: timing the grab on the Vita's vblank. With `watch` running,
    the Vita skips more: a recording has 52 different pictures/s, not 55.
  - The PC's part, 47 ms: the desktop's compositor and the wait for the
    next grab (15), the copy of the screen (4 to 9), scaling and encoding.
    2 filter threads instead of 4 gain 10 ms more and halve the PC's load,
    but the Vita skips more pictures (19 to 54 in 25 s, against 0 to 9).
  - Not measured: a button or a touch on the Vita to the PC.
  - Not a way out: MJPEG (each picture whole, so nothing held), tried on
    2026-12-12 with the system decoder (`sceJpegDecodeMJpegYCbCr`, 960x544,
    4:2:0). Decoding takes 44 ms for a 31 kB picture, 61 for 75 kB and 116
    for 225 kB, where 60 pictures/s leaves 17; converting the colours adds
    1.6. Only mode 0 was timed, at the app's usual CPU speed, without the
    split decoder. To try again: the JPEG and the output must both be in
    video memory (`USER_CDRAM_RW`; main memory, even `PHYCONT`, gives
    0x80650053), and the mode is the 5th argument, after the output and its
    size, not the 3rd as `psp2/jpeg.h` says.
- **Learning a gamepad target** in `map learn`: it only learns keys and
  mouse buttons (no gamepad on the PC to press); gamepad targets go through
  the file or `map edit`.
- **Wayland:** screen capture is X11 only (`x11grab`); the keyboard's
  layout comes from `setxkbmap` (X11), else `--kbd-layout`.
- **The Vita's keyboard** (target KEYBOARD) hides the PC's picture while
  it shows (the dialog covers the screen; the picture behind is frozen).
  It draws at about 24 frames/s with `watch` running (C16, 2026-12-08),
  not checked without. Layout tables only for fr and us
  (`KEYMAP_LAYOUTS` in `vitactl.py`); Ç and characters the layout has no
  key for are skipped; the PC's Caps Lock turns lower case into upper
  case. A `vitactl.py touch` on the ✕ at the dialog's top left doesn't
  close it, though a finger does: tests can't cancel it (the collapse
  button and ○ take a `touch` or a `press`, but both type the text).
- **VAAPI** on this PC's Intel driver only does constant QP, and its own
  access unit delimiters are broken (`h264_metadata` inserts them instead).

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

Since 2.0.0-dev, `GYRO = PAD` makes a virtual DualShock 4 on the PC
(`VirtualDS4` in `vitactl.py`, through `/dev/uhid`; README, test C24). Left
out:

- **The touchpad:** its report always says "no finger". The rear touchpad
  could fill it (two fingers), but its corners are L2, R2, L3 and R3 today,
  and the plugin would have to send the positions.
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
