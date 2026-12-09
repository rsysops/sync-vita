# VitaSync plugin

The PS Vita side of VitaSync: a taiHEN kernel plugin (`VitaSync.skprx`) that
turns the Vita's USB port into one USB device, `054c:1337`, named "PSVita".
How to install and use it: [the main README](../../README.md). To build it:
[BUILD.md](../../BUILD.md).

It grew from **xerpi**'s [vita-udcd-uvc](https://github.com/xerpi/vita-udcd-uvc),
through **jeff**'s [VitaSync](https://github.com/jeff20001-new/VitaSync).

## What the PC sees

| Interface | Class | What it carries |
|---|---|---|
| 0, 1 | Video (UVC) | the Vita's screen, NV12, 960x544 to 480x272, up to 60 frames/s |
| 2 | HID | input from the PC (buttons, sticks, touch, PS, volume) and a status report from the Vita every ~0.5 s (report IDs 2 and 1, vendor); during a cast, the Vita's controls as a gamepad (ID 3), a touchscreen (ID 4), an absolute pointer for the long press (ID 5, build 156+), a keyboard (ID 6, build 156+) and a relative mouse for the sticks (ID 7, build 159+) |
| 3, 4 | Audio (UAC 1.0) | the Vita's sound, 48 kHz stereo 16-bit |
| 5 | Vendor | file transfer (protocol in `include/files.h`) |
| 6 | Vendor | cast: the PC's picture and sound for the VitaSync Cast app, one bulk OUT endpoint (protocol in `include/cast_proto.h`) |

Linux binds its own drivers to the camera, the sound card and the HID
interface (hid-generic makes one input device per application collection:
gamepad, touchscreen, pointer, mouse, keyboard. Two collections with the same
application usage become one device: build 159 gave both mice "Mouse", so
from build 162 the absolute one is a "Pointer"); `src/linux/vitactl.py` talks to the file and cast
interfaces directly.

## Casting

Each USB transfer on interface 6 is one message: picture (H.264 access
units, split over 64 KiB messages), sound (20 ms of 48 kHz stereo PCM),
settings or stop. The plugin queues them, 16 at most, for the VitaSync Cast
app (`src/VitaCast`), which takes them through system calls the plugin
exports (library `VitaSyncCast`, `include/cast.h`): `vsc_open`, `vsc_next`,
`vsc_report` (the app's counters, which the PC reads with a vendor control
request) and `vsc_close`, plus `vsc_input`: the app's gamepad, touchscreen,
pointer, keyboard and mouse reports, which the plugin sends on the HID
interface when they change (one report per call, taking the changed ones in
turn) and releases when the app stops sending. The mouse's movement adds up
between reports, so none is lost when it waits.
What each Vita control becomes is the app's business: the PC sends it a map
(`CAST_MSG_INPUT_MAP`), which the plugin passes on like any other message. When no app reads, or the
queue is full, messages are dropped: the PC is never held up.

The queue's 1 MiB is taken when the app first opens the stream, never at
boot: build 141, which took 4.25 MiB at boot, stopped taiHEN from starting.

## How the video works

As in xerpi's original: the plugin uses the system's USB device driver
(`SceUdcd`) to present the USB Video Class descriptors, converts the current
frame with the Vita's hardware colour converter (IFTU), and the USB
controller sends the result straight from memory by DMA, so the CPU does
almost nothing.

## Source

- `src/main.c`: USB device, video, input, stepping aside for VitaShell's USB
  transfer and taking USB back afterwards.
- `src/audio.c`, `src/speaker.c`: sound capture, and playing it on the Vita's
  own speaker meanwhile.
- `src/files.c`: file transfer.
- `src/cast.c`: the cast queue, its system calls, and the HID reports of
  the Vita's controls.
- `include/usb_descriptors.h`: every USB descriptor, including the HID
  report.

Build with `./build-vita.sh` from the repository's root (Docker,
vitasdk).

If the Vita misbehaves with the plugin, hold **L** while plugins load (at
boot, or when leaving henlo's menu) to skip them.
