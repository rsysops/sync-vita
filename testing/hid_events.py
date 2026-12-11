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
then .reports: (time, id, bytes).
"""
import os
import select
import struct
import sys
import threading
import time

sys.path.insert(0, os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", "src", "linux"))
import vitactl  # noqa: E402

PAD, TOUCH, POINTER, KEYBOARD, MOUSE = 3, 4, 5, 6, 7


class Capture:
    def __init__(self, path=None):
        self.path = path or vitactl.find_hidraw()
        if not self.path:
            raise OSError("no PSVita hidraw device")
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
            if data and data[0] in (PAD, TOUCH, POINTER, KEYBOARD, MOUSE):
                self.reports.append((time.monotonic() - self.t0, data[0], data))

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
