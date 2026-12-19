#!/usr/bin/env python3
"""The Vita's HID input reports during a cast, raw from /dev/hidraw*: what
the plugin really sent, before Linux or X turn it into events.

X is no ground truth here: with the Vita's devices floated (detached from
the desktop, so test clicks and keys land nowhere), it loses touch ends and
some button releases (seen 2026-12-07), although the reports are right.

Report IDs (src/VitaSync/include/cast_proto.h): 3 gamepad, 4 touchscreen,
5 absolute pointer, 6 keyboard, 7 relative mouse (protocol 7: 16-bit
wheel and horizontal wheel, in 1/120 notch once the PC set the resolution
multiplier, feature report 8).

As a program: hid_events.py SECONDS prints every report but the
gamepad's (add --pad for those). As a module: Capture() in a `with` block,
then .reports: (time, id, bytes). Capture(find_ds4_hidraw(), DS4_IDS)
reads the virtual DualShock 4 instead (GYRO = PAD): what games get.

Both read the Vita on its USB cable. The devices of a cast over Wi-Fi are
made by vitactl.py, and their hidraw node is root's alone: a script that
runs such a cast itself takes the reports where vitactl hands them to the
kernel, with Tap() in place of Capture(). For the Wi-Fi gamepad's buttons
from another process: js_events.py --wifi.
"""
import glob
import os
import select
import struct
import sys
import threading
import time

sys.path.insert(0, os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", "src", "linux"))
import vitactl  # noqa: E402

PAD, TOUCH, POINTER, KEYBOARD, MOUSE = 3, 4, 5, 6, 7
VITA_IDS = (PAD, TOUCH, POINTER, KEYBOARD, MOUSE)
DS4_IDS = (1,)


def find_ds4_hidraw():
    """The virtual DualShock 4's /dev/hidraw*, or None."""
    want = "HID_NAME=" + vitactl.DS4_NAME.decode()
    for dev in sorted(glob.glob("/sys/class/hidraw/hidraw*")):
        try:
            with open(dev + "/device/uevent") as f:
                if want in f.read().splitlines():
                    return "/dev/" + os.path.basename(dev)
        except OSError:
            pass
    return None


class Capture:
    def __init__(self, path=None, ids=VITA_IDS):
        self.path = path or vitactl.find_hidraw()
        if not self.path:
            raise OSError("no PSVita hidraw device")
        self.ids = ids
        self.reports = []
        self._stop = threading.Event()

    def __enter__(self):
        self.fd = os.open(self.path, os.O_RDONLY | os.O_NONBLOCK)
        self.t0 = time.monotonic()
        self.thread = threading.Thread(target=self._run, daemon=True)
        self.thread.start()
        return self

    def __exit__(self, *exc):
        time.sleep(0.1)
        self._stop.set()
        self.thread.join()
        os.close(self.fd)

    def _run(self):
        while not self._stop.is_set():
            if not select.select([self.fd], [], [], 0.05)[0]:
                continue
            try:
                data = os.read(self.fd, 64)
            except BlockingIOError:
                continue
            if data and data[0] in self.ids:
                self.reports.append((time.monotonic() - self.t0, data[0], data))

    def of(self, rid):
        return [(t, d) for t, i, d in self.reports if i == rid]


class Tap:
    """Capture's twin for a cast over Wi-Fi run by this process
    (vitactl.cast_run): the reports CastHid writes to /dev/uhid."""

    def __init__(self, ids=VITA_IDS):
        self.ids = ids
        self.reports = []

    def __enter__(self):
        self.t0 = time.monotonic()
        self.inner = inner = vitactl.CastHid._input

        def tapped(hid, reports):
            reports = list(reports)
            inner(hid, reports)
            at = time.monotonic() - self.t0
            self.reports.extend((at, r[0], bytes(r)) for r in reports if r[0] in self.ids)

        vitactl.CastHid._input = tapped
        return self

    def __exit__(self, *exc):
        time.sleep(0.1)
        vitactl.CastHid._input = self.inner

    def of(self, rid):
        return [(t, d) for t, i, d in self.reports if i == rid]


def pad(d):
    """(buttons, hat, lx, ly, rx, ry)"""
    return struct.unpack_from("<HBBBBB", d, 1)


def touch(d):
    """(tip, x, y), front panel units."""
    return struct.unpack_from("<BHH", d, 1)


def pointer(d):
    """(buttons, x, y, wheel)"""
    return struct.unpack_from("<BHHb", d, 1)


def keyboard(d):
    """(mods, [keys])"""
    return d[1], [k for k in d[3:9] if k]


def mouse(d):
    """(buttons, dx, dy, wheel, pan); a 5-byte report (protocol 5 and 6)
    has no pan, and its wheel is in whole notches."""
    if len(d) < 8:
        return struct.unpack_from("<Bbbb", d, 1) + (0,)
    return struct.unpack_from("<Bbbhh", d, 1)


def ds4(d):
    """A DS4 report 1: (points, click, buttons2); points: [(tracking ID,
    x, y) or None] x 2, buttons2: byte 6 (L1 R1 L2 R2 SHARE OPTIONS L3 R3)."""
    points = []
    for i in range(2):
        c, xl, m, yh = d[35 + 4 * i:39 + 4 * i]
        points.append(None if c & 0x80 else (c, xl | ((m & 0x0F) << 8), (m >> 4) | (yh << 4)))
    return points, bool(d[7] & 0x02), d[6]


DECODE = {PAD: ("pad", pad), TOUCH: ("touch", touch), POINTER: ("pointer", pointer),
          KEYBOARD: ("keyboard", keyboard), MOUSE: ("mouse", mouse)}


def main():
    secs = float(sys.argv[1]) if len(sys.argv) > 1 else 10
    with Capture() as c:
        print(f"{c.path}: watching for {secs:g} s", flush=True)
        time.sleep(secs)
    for t, rid, d in c.reports:
        if rid == PAD and "--pad" not in sys.argv:
            continue
        label, fn = DECODE[rid]
        print(f"{t:7.3f} {label:8} {fn(d)}")


if __name__ == "__main__":
    main()
