#!/usr/bin/env python3
"""The label's pictures a second and lag, on the PC, without a Vita.

meter_test.py [PICTURE.ppm]

Compiles the app's src/VitaCast/src/meter.c with gcc, feeds it casts made up
here, whose lag is known, and reads the label. With PICTURE, saves it as the
Vita draws it, over a plain background. Exit status 0 when every case passes.
"""
import ctypes
import os
import random
import subprocess
import sys
import tempfile

ROOT = os.path.join(os.path.dirname(os.path.abspath(__file__)), "..")
W, H = 960, 544
OFF, SHORT, DETAIL = range(3)
FRAME = 1_000_000 / 60
U64 = ctypes.c_uint64


def build(folder):
    so = os.path.join(folder, "meter.so")
    src = os.path.join(ROOT, "src", "VitaCast", "src")
    subprocess.run(["gcc", "-std=gnu11", "-O1", "-Wall", "-Wextra", "-Werror", "-shared", "-fPIC",
                    "-I", src, "-I", os.path.join(ROOT, "src", "VitaSync", "include"),
                    *(os.path.join(src, f) for f in ("meter.c", "draw.c", "font_data.c")),
                    "-lm", "-o", so], check=True)
    return ctypes.CDLL(so)


class Cast:
    """A cast whose pictures take transfer(n) then vita us. The app starts
    again with each: the library keeps its state."""
    pts = 0

    def __init__(self, lib, skew=5_000_000_000, drift=0.0, trip=1000, at=1_000_000_000):
        self.lib, self.skew, self.drift, self.trip = lib, skew, drift, trip
        self.t, self.start, self.fresh, self.n = float(at), at, 1, 0

    def run(self, seconds, transfer, vita=60_000, pc=None, every=FRAME):
        """pc: the PC's part in ms, sent each second."""
        for _ in range(round(seconds * 1e6 / every)):
            sent = self.t
            here = sent + transfer(self.n)
            # The PC's clock: another zero, and a little faster or slower.
            pc_clock = sent * (1 + self.drift) + self.skew
            slot = Cast.pts % 8
            self.lib.meter_arrived(slot, U64(round(pc_clock)), U64(round(here)), self.trip,
                                   self.fresh)
            self.fresh = 0
            self.lib.meter_taken(slot, U64(Cast.pts))
            if pc is not None and self.n % 60 == 0:
                self.lib.meter_pc_delay(round(pc * 10))
            self.lib.meter_shown(U64(Cast.pts), U64(round(here + vita - 10_000)),
                                 U64(round(here + vita)), 0)
            Cast.pts += 1
            self.n += 1
            self.t += every
        return self

    def text(self, mode=DETAIL):
        s = ctypes.create_string_buffer(24)
        self.lib.meter_text(mode, s, ctypes.c_size_t(24))
        return s.value.decode()

    def parts(self):
        fps, rest = self.text().split("|")
        return [int(fps)] + [int(p) for p in rest.split(":")]


def same(_):
    return 1000


def case_text(lib):
    c = Cast(lib).run(0.5, same, pc=40)
    assert c.text() == c.text(SHORT) == "", "nothing in the first second"
    c.run(3, same, pc=40)
    assert (c.text(OFF), c.text(SHORT), c.text()) == ("", "60|101", "60|40:1:60"), c.text()


def case_no_pc_part(lib):
    c = Cast(lib).run(3, same)
    assert (c.text(SHORT), c.text()) == ("60|>61", "60|?:1:60"), c.text()
    c.run(2, same, pc=25)
    assert c.text() == "60|25:1:60", "it comes: " + c.text()
    c.run(2, same)
    assert c.text() == "60|25:1:60", "two seconds without: " + c.text()
    c.run(3, same)
    assert c.text() == "60|?:1:60", "too old: " + c.text()


def case_rate(lib):
    c = Cast(lib).run(3, same, every=1_000_000 / 30)
    assert c.text() == "30|?:1:60", c.text()


def case_slower_transfer(lib):
    c = Cast(lib).run(3, same, pc=40)
    c.run(3, lambda n: 21_000, pc=40)
    assert c.parts() == [60, 40, 21, 60], c.text()
    c.run(3, same, pc=55)
    assert c.parts() == [60, 55, 1, 60], c.text()


def case_jitter(lib):
    """Wi-Fi: 4 ms at best, 10 on average."""
    r = random.Random(1)
    c = Cast(lib, trip=4000).run(20, lambda n: 4000 + r.expovariate(1 / 6000), pc=40)
    assert 8 <= c.parts()[2] <= 12, c.text()


def case_clock_drift(lib):
    """Either clock 50 parts in a million fast, an hour long: 180 ms apart."""
    for drift in (50e-6, -50e-6):
        c = Cast(lib, drift=drift).run(3600, same, pc=40)
        assert c.parts()[2] <= 2, f"{drift}: {c.text()}"


def case_another_pc(lib):
    """Its clock is far behind the first one's, or far ahead."""
    Cast(lib, skew=9_000_000_000_000).run(3, same, pc=40)
    c = Cast(lib, skew=1_000).run(3, same)
    assert c.text() == "60|?:1:60", "and the first one's part is gone: " + c.text()
    c = Cast(lib, skew=9_000_000_000_000).run(3, same, pc=12)
    assert c.text() == "60|12:1:60", c.text()


def case_replaced(lib):
    """A picture set over one that was never seen: one shown, not two."""
    c = Cast(lib).run(2.5, same)
    for i in range(240):
        at = round(c.t + i * FRAME / 2)
        lib.meter_shown(U64(Cast.pts - 1), U64(at), U64(at + 10_000), i % 2)
    assert 59 <= int(c.text().split("|")[0]) <= 61, c.text()


def case_drawn(lib):
    grey = 0xFF808080
    fb = (ctypes.c_uint32 * (W * H))(*[grey] * (W * H))
    Cast(lib).run(3, same, pc=140)
    lib.meter_paint(fb, W, OFF)
    assert all(p == grey for p in fb), "off: nothing"
    widths = []
    for mode in (SHORT, DETAIL):
        fb = (ctypes.c_uint32 * (W * H))(*[grey] * (W * H))
        lib.meter_paint(fb, W, mode)
        lit = [(i % W, i // W) for i, p in enumerate(fb) if p != grey]
        xs, ys = [x for x, _ in lit], [y for _, y in lit]
        assert (max(xs), min(ys), max(ys)) == (951, 8, 37), (max(xs), min(ys), max(ys))
        widths.append(max(xs) - min(xs) + 1)
    # Left of it, the menu's panel ends at 720.
    assert 40 < widths[0] < widths[1] < 232, widths
    return bytes(fb)


def main():
    with tempfile.TemporaryDirectory() as folder:
        lib = build(folder)
        failed = 0
        for name, fn in list(globals().items()):
            if not name.startswith("case_"):
                continue
            try:
                raw = fn(lib)
                print(f"ok    {name[5:]}")
            except AssertionError as e:
                failed += 1
                print(f"FAIL  {name[5:]}: {e}")
        if len(sys.argv) > 1 and raw:
            with open(sys.argv[1], "wb") as f:
                f.write(b"P6 %d %d 255\n" % (W, H) +
                        b"".join(raw[i:i + 3] for i in range(0, len(raw), 4)))
    print("all passed" if not failed else f"{failed} failed")
    return bool(failed)


if __name__ == "__main__":
    sys.exit(main())
