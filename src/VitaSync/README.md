# VitaSync plugin

The PS Vita side of VitaSync: a taiHEN kernel plugin (`VitaSync.skprx`) that
turns the Vita's USB port into one USB device, `054c:1337`, named "PSVita".
How to install and use it: [the main README](../../README.md).

It grew from **xerpi**'s [vita-udcd-uvc](https://github.com/xerpi/vita-udcd-uvc),
through **jeff**'s [VitaSync](https://github.com/jeff20001-new/VitaSync).

## What the PC sees

| Interface | Class | What it carries |
|---|---|---|
| 0, 1 | Video (UVC) | the Vita's screen, NV12, 960x544 to 480x272, up to 60 frames/s |
| 2 | HID | input from the PC (buttons, sticks, touch, PS, volume) and a status report from the Vita every ~0.5 s |
| 3, 4 | Audio (UAC 1.0) | the Vita's sound, 48 kHz stereo 16-bit |
| 5 | Vendor | file transfer (protocol in `include/files.h`) |

Linux binds its own drivers to the camera, the sound card and the HID
interface; `src/linux/vitactl.py` talks to the file interface directly.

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
- `include/usb_descriptors.h`: every USB descriptor, including the HID
  report.

Build with `./build-vita.sh` from the repository's root (Docker,
vitasdk).

If the Vita misbehaves with the plugin, hold **L** while plugins load (at
boot, or when leaving henlo's menu) to skip them.
