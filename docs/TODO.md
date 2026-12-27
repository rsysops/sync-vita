# TODO

Only open items. What was fixed (video stop, frame rate, USB transfer freeze
and slow mount, file transfer, reboot after video, casting) is described in
the commit messages of plugin builds 110 to 153.

## Video

- **960x544 falls just short of 60 frames/s:** 58.8 on the laptop, 57.2 on a
  second PC, on a USB hub or not (30 s recordings with sound, same plugin build).
  Each frame seems to take slightly longer to send than 60 a second allows. The
  second PC's USB controller or its kernel makes it slower, not its ffmpeg
  ([HARDWARE.md](HARDWARE.md), H1 and H3).

## For the release: the user guides on the GitHub wiki

- **Move the user guides** ([CASTING.md](CASTING.md), [CONTROL.md](CONTROL.md) and
  [TROUBLESHOOTING.md](TROUBLESHOOTING.md)) to the repository's GitHub wiki, one page each,
  and link to it from the README and the release notes. The developers' docs stay in
  `docs/`.
- **To decide then:** whether the guides also stay in `docs/`. The wiki is a separate git
  repository, so it doesn't follow the release tags: someone on an older release would
  read the newest guide.

## Version 1.0: to do on the Bazzite desktop

The version went from 2.0.0-dev to 1.0 (build 100) while the desktop couldn't be
reached: built and tested on the laptop only. On the desktop:

- **The release files:** copy those of 1.0 to `~/vitasync-1.0`, install its
  `70-vitasync.rules` again if it changed, and remove `~/vitasync-2.0.0` once 1.0
  works.
- **The test copy,** `~/vitasync-test`: update it.
- **Check:** `vitactl.py version` (1.0 three times, no warning), `status`, then a
  short cast over USB and another over Wi-Fi.

Until then, its `vitactl.py` 2.0.0 should still work with a Vita on 1.0 (the protocols
are the same), but it warns that the versions differ, and its `status` leaves lines
out: it takes build 100 for an old one.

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

Since 1.0, `GYRO = PAD` makes a virtual DualShock 4 on the PC
(`VirtualDS4` in `vitactl.py`, through `/dev/uhid`; [CASTING.md](CASTING.md#dualshock-4),
test C24). Left out:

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
