# TODO

Only open items. What was fixed (video stop, frame rate, USB transfer freeze
and slow mount, file transfer, reboot after video, casting) is described in
the commit messages of plugin builds 110 to 153.

## Sound

Sound works since plugin build 101 (`src/audio.c`); `record` corrects the
sound/picture offset (17 ms, `AUDIO_DELAY_S` in `vitactl.py`). Still to do:

- **Bluetooth headset breaks with sound capture** (since build 101; seen
  2026-11-23 on build 107). With a Bluetooth headset connected, the capture
  gets pure silence and the headset sounds distorted; after `watch stop` the
  headset sounds "monotonous", and once it's disconnected the speaker is
  distorted too, until a reboot. Likely cause: the Vita feeds Bluetooth by
  reading the mix in readback mode itself (vitastream's notes: HDMI uses
  mode 1, readback 2, local outputs 0), and `capture_stream()` always puts
  path 0 back to mode 0 at stop. Fix: read the mode before taking the route
  (vitastream reads SrcMix1's mode byte in SceAudio's data, 0xBB28; check
  its source first), give back that mode at stop, and don't capture at all
  when the mix is already in readback or HDMI mode (`status` says why).
  Then, optionally, hook SceAVConfig's set-path-mode during capture (as
  vitastream does) so a headset connected mid-capture gets its route at
  stop. Until then: no Bluetooth headset in a boot with sound capture.
- **Long captures.** 3 minutes showed no drift problem; check 30 minutes or
  more (the ring skips or rebuffers, counted in `status`).

## Video

- **The Vita won't sleep during a capture.** With `watch` running, a short
  press on the power button doesn't put the Vita to sleep: the PS button
  stays blue and the capture goes on after unlocking (seen 2026-11-24 on
  build 109). The system refuses before sending any sleep event, so the
  plugin's handler never runs. Not investigated; likely the keep-awake ticks
  in uvc_thread (`ksceKernelPowerTick` every 10 s while streaming) or the
  USB traffic itself. Harmless: `watch stop` first to put the Vita to sleep.
- **Slow capture while the system overlay shows.** From build 126 the
  shell's overlay (keyboard, volume bar, notifications) is blended into the
  capture on the CPU (`overlay_blend` in `main.c`). With the keyboard up the
  stream falls to ~17 frames/s (52 without it); reading the shell's rows
  (`ksceKernelCopyFromUserProc`) and the per-pixel blend both cost. Leads:
  keep a copy of the overlay already converted to luma/chroma/alpha and
  refresh a quarter of its rows per frame, so opaque areas become word
  copies. Also check whether the game's own frame rate drops while an
  overlay shows during a capture (System Shock's counter read 42 with the
  volume bar up, 60 before), against the same with `watch stop`.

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
- `push`/`pull` resuming at an offset (GET already takes one).

## Cast (PC to Vita)

Works since plugin build 153 with the VitaSync Cast app (`src/VitaCast`):
picture, sound, gamepad and touchscreen; build 156 adds a keyboard, the
controls map and the long-press right-click, build 162 the sticks as mouse
and wheel. Still to do:

- **Decoder delay.** The Vita's decoder gives each picture back 5 access
  units after it was given (83 ms at 60 frames/s), although the stream says
  "no reordering, 1 frame buffered" (`pic_order_cnt_type` 2,
  `max_dec_frame_buffering` 1). Undocumented calls to try:
  `sceAvcdecSetLowDelayModeNongameapp`, `sceAvcdecSetDecodeMode`,
  `sceAvcdecDecodeFlush`. `video.c` logs the delay (`first_out`,
  `delay_min`/`delay_max`) when playing the test file.
- **The A/V offset with a Bluetooth headset.** `--av-offset` defaults to
  180 ms since 2026-12-08: measured with a flash-and-beep clip (test C10:
  100 gave the sound about 90 ms early, 180 gave -25 to +23 ms) and in step
  by ear on the speaker. A headset adds its own delay; a per-output
  setting, or a hint in `status`, could help. Changes if the decoder delay
  above goes. Against the PC's own screen, the Vita's sound now comes
  80 ms later than with 100 (noticed by ear on 2026-12-08, C13): in step
  with the Vita's picture, but the whole cast feels further behind.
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
- **The queue fills when the app goes to the background** (PS before a
  picture comes, or with a plugin older than build 168): the plugin counts
  it gone only after 500 ms without `vsc_next`, so about half a second of
  messages is dropped as "queue full", then "no app". Harmless, but it
  makes the counters look worse than they are.
- **Smoother scrolling:** the wheel moves by whole notches. A high-resolution
  wheel (HID Resolution Multiplier, a feature report the plugin would have
  to answer) would scroll smoothly; a horizontal wheel (AC Pan) would use
  the stick's other axis.
- **Learning a gamepad target** in `map learn`: it only learns keys and
  mouse buttons (no gamepad on the PC to press); gamepad targets go through
  the file or `map edit`.
- **Two fingers** on the touchscreen (hid-multitouch: Contact ID, Contact
  Count), for scrolling and pinching.
- **Sound on both** the PC and the Vita: cast the default output's monitor
  instead of a null sink (`--also-local`).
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
  case. A `touch` on the dialog's ✕ didn't close it (○ does).
- **Several lines from the Vita's keyboard.** The dialog is single-line
  (`param.option = 0` in `kbd.c`): its ↵ key is OK and sends the text, so
  a new line takes OK, a control mapped to `KEY_ENTER` (✕ in `desktop`),
  then the keyboard again. `SCE_IME_OPTION_MULTILINE` would make ↵ insert
  a line break, which the keymap already types as Enter (`\n` →
  `KEY_ENTER`). To check on the Vita: what closes the dialog then (START?
  an OK button of its own?), whether the text comes back with `\n` (or
  `\r`, which the keymap lacks), and whether it should be an option (a
  second target, e.g. `KEYBOARD_LINES`) rather than the default.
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
