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

- **Capture still slower while the system overlay shows.** Since the
  overlay cache (2026-12-10; `overlay_blend` in `main.c`): 39 frames/s
  with the keyboard up (17 before), 41 with the volume bar (28), 51 in a
  game without overlay (49). What a frame costs with the keyboard
  (`./build-vita.sh TIMING=1`): USB send 17 ms, IFTU 2.3, blending from
  the cache 5.8 (mostly writing the uncached frame); reading and converting
  the shell's rows (10.7, at 49 MB/s) runs during the send. The volume
  bar is translucent everywhere: 4.5 ms of blend math. Leads: a cached
  frame buffer, written back before the send; reading the shell's rows
  faster (mapping them once: `ksceKernelProcUserMap` refused, VA2PA fault;
  or through the IFTU, which reads CDRAM itself). Also check whether
  the game's own frame rate drops while an overlay shows during a capture
  (System Shock's counter read 42 with the volume bar up, 60 before),
  against the same with `watch stop`.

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

## The plugin sometimes doesn't take USB after henlo

Twice on 2026-12-11 (2.0.0-dev, smooth wheel builds; 2 boots out of 6):
the stock "PS Vita" device left USB about 40 s after henlo, as usual when
the plugin takes it, but `054c:1337` never appeared, and the PC saw no
device at all, even after replugging the cable. The Vita stayed usable; a
reboot + henlo fixed it. The same build booted fine at other times. The
user noticed the screen going off around then (sleep?). Not
investigated: if it comes back, look at whether the Vita slept between
the takeover and the activation (`ksceUdcdActivate`), or try a `PROBE=1`
build.

## The Vita froze at `watch start` during a cast

Once on 2026-12-11 (plugin build 200, Cast app 2.0.0-dev with the
multi-line keyboard being tried): a cast had been running for about 15
minutes (x264 8 Mbit/s, 60 frames/s). During it, the app had been closed,
its `eboot.bin` replaced and the app started again, twice, and the Vita's
keyboard opened and closed several times; the app's log also had one
`decode = 0x8062000D`. Then `watch start`: the UVC probe timed out
(`uvcvideo: Failed to query (GET_CUR) UVC probe control : -110`) and the
Vita froze. It stayed on USB as `054c:1337`, but control requests timed out
(`status`: "control request failed: [Errno 110]"), no heartbeat came, and
the cast stopped. Not investigated. To check: whether `watch start` during a
cast is enough on its own (the C tests run both, but start the video
first), or whether it takes the app restarts or the keyboard (its GXM
display queue) beforehand; then a `PROBE=1` build. The same probe timeout
came before a freeze in File transfer below (2026-12-06).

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
  then the Vita left USB); the second time nothing was sent, and 15 s later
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
  180 ms since 2026-12-08: measured with a flash-and-beep clip (test C10:
  100 gave the sound about 90 ms early, 180 gave -25 to +23 ms) and in step
  by ear on the speaker. A headset adds its own delay; a per-output
  setting, or a hint in `status`, could help. Against the PC's own screen,
  the Vita's sound now comes 80 ms later than with 100 (noticed by ear on
  2026-12-08, C13): in step with the Vita's picture, but the whole cast
  feels further behind. The Vita's decoder accounts for only 2 to 3
  frames (33-50 ms) of the picture's lag in a cast (the app's log, "live
  decoder", 2026-12-10): the rest is capture, encoding, USB and display.
- **The PC's mouse pointer is hidden after the plugin connects.** After a
  reboot + henlo (test B3, 2026-12-08, build 162), the pointer was
  invisible though nothing was sent (no X event from the Vita's devices,
  only DeviceChanged on ids 16 and 17 as they appeared); it still worked
  (hover highlights) and came back only when the cursor was reset (opening
  Cinnamon's menu). Floating the touchscreen didn't bring it back;
  reattaching it afterwards didn't hide it again. So it's the devices
  appearing (the absolute "SONY PSVita" or the touchscreen), not their
  use, unlike what the README says. Check which device triggers it, and
  whether Cinnamon (muffin) hides the cursor on a touch device added.
- **After a drop, the picture waits for the next keyframe** (one per second,
  `-g` = the frame rate): up to 1 s frozen. A keyframe request back to the
  PC (e.g. in the app's counters, read every 0.5 s) would need an encoder
  that can be asked for one; or try intra refresh.
- **Learning a gamepad target** in `map learn`: it only learns keys and
  mouse buttons (no gamepad on the PC to press); gamepad targets go through
  the file or `map edit`.
- **`status`'s sticks** stay at 128,128 during `vitactl.py stick`, even with
  an app reading them, though the app gets them (C4). The heartbeat's
  stick bytes (13-16) come from another read than the app's?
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
