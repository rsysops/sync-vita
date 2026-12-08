#!/usr/bin/env python3
"""The Vita gamepad's events, as Linux numbers them (/dev/input/js*, named
"SONY PSVita"): which buttons were pressed and how far each axis went.

As a program: js_events.py SECONDS prints each press and release, then a
summary. As a module: Capture(path) in a `with` block, then .presses and
.axes (index: [min, max]).
"""
import glob
import os
import select
import struct
import sys
import threading
import time

EVENT = struct.Struct("<IhBB")    # time ms, value, type, number
# Linux button numbers (BTN_GAMEPAD + n) and what the default map puts there.
BUTTONS = ["SOUTH", "EAST", "C", "NORTH", "WEST", "Z", "TL", "TR", "TL2", "TR2",
           "SELECT", "START", "MODE", "THUMBL", "THUMBR"]
AXES = ["X", "Y", "RX", "RY", "HAT0X", "HAT0Y"]


def find():
    """The js device named exactly "SONY PSVita", or None."""
    for path in sorted(glob.glob("/sys/class/input/js*/device/name")):
        with open(path) as f:
            if f.read().strip() == "SONY PSVita":
                return "/dev/input/" + path.split("/")[4]
    return None


class Capture:
    """Reads a js device in a thread from __enter__ to __exit__."""

    def __init__(self, path=None):
        self.path = path or find()
        if not self.path:
            raise OSError("no SONY PSVita gamepad (/dev/input/js*)")
        self.presses, self.releases, self.axes, self.events = [], [], {}, []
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
                data = os.read(self.fd, EVENT.size * 64)
            except BlockingIOError:
                continue
            for off in range(0, len(data) - EVENT.size + 1, EVENT.size):
                _, value, typ, num = EVENT.unpack_from(data, off)
                if typ & 0x80:          # the initial state
                    continue
                t = time.monotonic() - self.t0
                self.events.append((t, typ, num, value))
                if typ == 1:
                    (self.presses if value else self.releases).append(num)
                elif typ == 2:
                    lo, hi = self.axes.get(num, (0, 0))
                    self.axes[num] = (min(lo, value), max(hi, value))


def name(num):
    return BUTTONS[num] if num < len(BUTTONS) else f"b{num}"


def main():
    secs = float(sys.argv[1]) if len(sys.argv) > 1 else 10
    with Capture() as c:
        print(f"{c.path}: watching for {secs:g} s", flush=True)
        time.sleep(secs)
    for t, typ, num, value in c.events:
        if typ == 1:
            print(f"{t:7.3f} {'press  ' if value else 'release'} {num} {name(num)}")
    print("buttons pressed:", " ".join(f"{n} {name(n)}" for n in sorted(set(c.presses))) or "none")
    print("axes:", ", ".join(f"{AXES[n] if n < len(AXES) else n} {lo}..{hi}"
                             for n, (lo, hi) in sorted(c.axes.items())) or "none")


if __name__ == "__main__":
    main()
