#!/usr/bin/env python3
"""The front screen's corner zones and the app's menu, on the PC, without a
Vita.

zones_test.py [PICTURE.ppm]

Compiles the app's src/VitaCast/src/zones.c and draw.c with gcc into a
library in a temporary folder, gives them vitactl.py's own maps, and checks
which finger presses what, and what is drawn. With PICTURE, saves the zones
as the Vita draws them, over a plain background.

Exit status 0 when every case passes.
"""
import ctypes
import os
import subprocess
import sys
import tempfile

ROOT = os.path.join(os.path.dirname(os.path.abspath(__file__)), "..")
sys.path.insert(0, os.path.join(ROOT, "src", "linux"))
import vitactl  # noqa: E402

W, H = 960, 544
UL, UR, LL, LR = 1, 2, 4, 8
SCREEN = -1


class Point(ctypes.Structure):
    _fields_ = [("id", ctypes.c_uint8), ("x", ctypes.c_int16), ("y", ctypes.c_int16)]


def build(folder):
    so = os.path.join(folder, "zones.so")
    src = os.path.join(ROOT, "src", "VitaCast", "src")
    subprocess.run(["gcc", "-std=gnu11", "-O1", "-Wall", "-Wextra", "-Werror", "-shared", "-fPIC",
                    "-I", src, "-I", os.path.join(ROOT, "src", "VitaSync", "include"),
                    *(os.path.join(src, f) for f in ("zones.c", "draw.c", "font_data.c")),
                    "-lm", "-o", so], check=True)
    return ctypes.CDLL(so)


def the_map(**lines):
    sections = {"default": {k: (v, 0) for k, v in lines.items()}}
    raw = vitactl.map_pack(vitactl.map_build(sections, "default"))
    return ctypes.create_string_buffer(raw, 136)


CORNERS = dict(FRONT_UL="TL2", FRONT_UR="TR2", FRONT_LL="THUMBL", FRONT_LR="THUMBR")


class Panel:
    """The fingers, tracked from one call to the next."""

    def __init__(self, lib):
        self.lib, self.state = lib, ctypes.create_string_buffer(64)

    def points(self, fingers):
        return (Point * max(len(fingers), 1))(*(Point(*f) for f in fingers)), len(fingers)

    def down(self, m, *fingers):
        """(zones held, ids of the fingers left to the screen)"""
        screen = ctypes.c_uint()
        on = self.lib.zones_track(self.state, m, *self.points(fingers), ctypes.byref(screen))
        return on, [f[0] for i, f in enumerate(fingers) if screen.value >> i & 1]

    def set_aside(self, m, *fingers):
        return self.lib.zones_set_aside(self.state, m, *self.points(fingers))


def case_where(lib):
    m = the_map(**CORNERS)
    at = {(0, 0): 0, (479, 271): 0, (480, 0): SCREEN, (0, 272): SCREEN, (1439, 0): SCREEN,
          (1440, 0): 1, (1919, 271): 1, (0, 815): SCREEN, (0, 816): 2, (479, 1087): 2,
          (1440, 816): 3, (1919, 1087): 3, (960, 544): SCREEN, (960, 10): SCREEN,
          (10, 544): SCREEN}
    got = {p: lib.zone_at(m, *p) for p in at}
    assert got == at, {p: (got[p], at[p]) for p in at if got[p] != at[p]}


def case_sizes(lib):
    m = the_map(FRONT_SIZE="50", **CORNERS)
    assert [lib.zone_at(m, *p) for p in ((959, 543), (960, 543), (959, 544), (960, 544))] == \
        [0, 1, 2, 3], "at 50 the four cover the screen"
    m = the_map(FRONT_SIZE="10", **CORNERS)
    assert lib.zone_at(m, 191, 107) == 0 and lib.zone_at(m, 192, 107) == SCREEN
    raw = bytearray(the_map(**CORNERS).raw)
    for size, want in ((0, 25), (1, 10), (200, 50)):
        for i in range(4):
            raw[8 + 4 * (vitactl.MAP_SOURCES.index("FRONT_UL") + i) + 3] = size
        assert lib.zones_size(bytes(raw)) == want, size


def case_none_is_the_screen(lib):
    for m in (the_map(), the_map(FRONT_UL="TL2")):
        p = Panel(lib)
        assert p.down(m, (1, 1900, 20)) == (0, [1]), "a corner without a target is the screen"
    assert Panel(lib).down(the_map(), (1, 20, 20)) == (0, [1])


def case_finger_keeps_its_role(lib):
    m, p = the_map(**CORNERS), Panel(lib)
    assert p.down(m, (5, 100, 100)) == (UL, [])
    assert p.down(m, (5, 900, 500)) == (UL, []), "slid out: still pressed, no touch"
    assert p.down(m, (5, 1900, 20)) == (UL, []), "slid into another: still the first"
    assert p.down(m) == (0, [])
    assert p.down(m, (6, 900, 500)) == (0, [6])
    assert p.down(m, (6, 100, 100)) == (0, [6]), "a drag into a corner stays a drag"
    assert p.down(m, (7, 100, 100)) == (UL, []), "a new finger, though never seen up"


def case_several(lib):
    m, p = the_map(**CORNERS), Panel(lib)
    assert p.down(m, (1, 50, 50)) == (UL, [])
    assert p.down(m, (1, 50, 50), (2, 960, 544)) == (UL, [2]), "a zone and the touchscreen"
    assert p.down(m, (2, 970, 544), (1, 50, 50)) == (UL, [2]), "the order doesn't matter"
    assert p.down(m, (2, 970, 544)) == (0, [2])
    assert p.down(m, (2, 970, 544), (3, 1900, 20), (4, 20, 1080), (5, 1900, 1080)) == \
        (UR | LL | LR, [2])
    assert p.down(m, (3, 1900, 20), (6, 1800, 30)) == (UR, []), "two in one zone"
    assert p.down(m, (6, 1800, 30)) == (UR, []), "one left: still held"


def case_profile_change(lib):
    with_, without, p = the_map(**CORNERS), the_map(), Panel(lib)
    assert p.down(with_, (1, 50, 50)) == (UL, [])
    assert p.down(without, (1, 50, 50))[1] == [], "a held corner doesn't become a click"
    p = Panel(lib)
    assert p.down(without, (1, 50, 50)) == (0, [1])
    assert p.down(with_, (1, 50, 50)) == (0, [1]), "nor a touch a button"


def case_set_aside(lib):
    m = the_map(FRONT_UL="TL2", FRONT_UR="GYRO_HOLD", FRONT_LL="GYRO_PAUSE")
    p = Panel(lib)
    fingers = (1, 50, 50), (2, 1900, 20), (3, 960, 544), (4, 20, 1080)
    assert p.set_aside(m, *fingers) == 2, "the two that hold or pause the gyro aren't"
    assert p.down(m, *fingers) == (UR | LL, [])
    assert p.down(m, *fingers, (5, 900, 500)) == (UR | LL, [5]), "a new finger works at once"
    assert p.down(m, (5, 900, 500)) == (0, [5])
    assert p.down(m, (6, 50, 50)) == (UL, [])


def label(lib, target):
    out = ctypes.create_string_buffer(32)
    lib.zone_label(bytes((*vitactl.map_target("FRONT_UL", target), 25)), out)
    return out.value.decode()


def case_labels(lib):
    want = {"TL2": "L2", "TR2": "R2", "THUMBL": "L3", "SOUTH": "Cross", "MODE": "PS",
            "HAT_UP": "Up", "MOUSE_LEFT": "Left click", "MOUSE_RIGHT": "Right click",
            "MOUSE_MIDDLE": "Middle click", "KEYBOARD": "Keyboard", "GYRO_HOLD": "Gyro",
            "KEY_A": "A", "KEY_Z": "Z", "KEY_1": "1", "KEY_9": "9", "KEY_0": "0",
            "KEY_F1": "F1", "KEY_F12": "F12", "KEY_ESC": "Esc", "KEY_KPSLASH": "Num /",
            "KEY_KPENTER": "Num Enter", "KEY_KP1": "Num 1", "KEY_KP0": "Num 0",
            "KEY_KPDOT": "Num .", "KEY_LEFTCTRL+KEY_C": "Ctrl+C", "KEY_RIGHTALT": "Alt",
            "KEY_LEFTCTRL+KEY_LEFTSHIFT": "Ctrl+Shift", "none": ""}
    got = {t: label(lib, t) for t in want}
    assert got == want, {t: got[t] for t in want if got[t] != want[t]}
    unnamed = [k for k in vitactl.KEYS if label(lib, k) in ("Key", "")]
    assert not unnamed, f"no label for {unnamed}"


def paint(lib, m, gen, now, keep=0):
    """A grey picture after zones_paint."""
    fb = (ctypes.c_uint32 * (W * H)).from_buffer_copy(b"\x80\x80\x80\xff" * (W * H))
    lib.zones_paint(fb, W, m, gen, ctypes.c_uint64(now), keep)
    return bytes(fb)


def changed(raw):
    """Where it isn't grey any more: {(column, row)}, the screen cut in 4 x 4."""
    grey = b"\x80\x80\x80\xff"
    out = set()
    for y in range(H):
        row = raw[y * W * 4:(y + 1) * W * 4]
        if row == grey * W:
            continue
        for x in range(0, W, 2):
            if row[x * 4:x * 4 + 4] != grey:
                out.add((x * 4 // W, y * 4 // H))
    return out


def case_drawing(lib):
    corner = {"FRONT_UL": (0, 0), "FRONT_UR": (3, 0), "FRONT_LL": (0, 3), "FRONT_LR": (3, 3)}
    every = the_map(**CORNERS)
    assert changed(paint(lib, every, 1, 1_000_000)) == set(corner.values()), "in the corners only"
    assert changed(paint(lib, every, 1, 3_999_999)), "still there before 3 s"
    assert not changed(paint(lib, every, 1, 4_000_001)), "gone after 3 s"
    assert not changed(paint(lib, every, 1, 900_000_000)), "and stays away"
    assert changed(paint(lib, every, 1, 900_000_001, 1)), "back while the menu changes the size"
    assert not changed(paint(lib, every, 1, 900_000_002)), "and gone again"
    assert not changed(paint(lib, the_map(), 99, 900_000_003, 1)), "nothing to keep"
    for gen, (key, where) in enumerate(corner.items(), 2):
        one = the_map(**{key: "KEY_LEFTCTRL+KEY_LEFTSHIFT+KEY_SCROLLLOCK"})
        assert changed(paint(lib, one, gen, gen * 10_000_000)) == {where}, key
    assert not changed(paint(lib, the_map(), 9, 1_000_000)), "a map without zones"


class View(ctypes.Structure):
    """struct menu_view"""
    _fields_ = [("count", ctypes.c_int), ("name", ctypes.c_char * 32 * 32),
                ("current", ctypes.c_int), ("remember", ctypes.c_int),
                ("zone_size", ctypes.c_int), ("meter", ctypes.c_int),
                ("sel", ctypes.c_int), ("first", ctypes.c_int),
                ("waiting", ctypes.c_int), ("note", ctypes.c_char * 124),
                ("note_bad", ctypes.c_int)]


MENU_W, MENU_H_MAX, MENU_X = 480, 520, 240
PROFILE, SIZE, REMEMBER, METER, QUIT = range(5)


def view(names, size, sel=0, note=b""):
    v = View(count=len(names), current=0, zone_size=size, sel=sel, note=note)
    for i, name in enumerate(names):
        v.name[i].value = name
    return v


def draw(lib, v):
    """(the panel's pixels, its height)"""
    panel = (ctypes.c_uint32 * (MENU_W * (MENU_H_MAX + 40)))()
    h = lib.draw_menu(panel, ctypes.byref(v))
    assert not any(panel[MENU_W * h:]), "drawn below its height"
    return bytes(panel)[:MENU_W * h * 4], h


def case_menu_rows(lib):
    kinds = lambda v: [lib.menu_row_kind(ctypes.byref(v), i)
                       for i in range(lib.menu_rows(ctypes.byref(v)))]
    assert kinds(view([b"a", b"b"], 25)) == [PROFILE, PROFILE, SIZE, REMEMBER, METER, QUIT]
    assert kinds(view([b"a", b"b"], 0)) == [PROFILE, PROFILE, REMEMBER, METER, QUIT]
    assert kinds(view([], 0)) == [METER, QUIT]
    tallest = view([b"profile%d" % i for i in range(20)], 25, 20, b"word " * 24)
    assert draw(lib, tallest)[1] <= MENU_H_MAX, "the panel's memory"


def case_menu_touch(lib):
    """Each arrow drawn is where a tap on it is taken."""
    v = view([b"a", b"b"], 25, 2)
    raw, h = draw(lib, v)
    top = (H - h) // 2
    rows = [lib.menu_row_at(ctypes.byref(v), 300, top + 74 + 32 * 2 + 13 + 16 + 32 * i)
            for i in range(4)]
    assert rows == [2, 3, 4, 5], rows
    other = draw(lib, view([b"a", b"b"], 0, 2))[0]
    base = (74 + 32 * 2 + 13) * MENU_W * 4
    # The ink of "<", of the size and of ">", by columns, on the row's bar.
    row = raw[base + 2 * MENU_W * 4:base + 30 * MENU_W * 4]
    bar = row[(MENU_W - 30) * 4 + 8:(MENU_W - 30) * 4 + 12]
    ink = [x for x in range(260, MENU_W - 14)
           if any(row[(y * MENU_W + x) * 4:(y * MENU_W + x) * 4 + 4] != bar for y in range(28))]
    parts = [[ink[0]]]
    for a, b in zip(ink, ink[1:]):
        if b - a > 20:
            parts.append([])
        parts[-1].append(b)
    assert len(parts) == 3, [(p[0], p[-1]) for p in parts]
    hits = [lib.menu_arrow_at(MENU_X + (p[0] + p[-1]) // 2) for p in parts]
    assert hits == [-1, 0, 1], (hits, [(p[0], p[-1]) for p in parts])
    assert raw != other
    # The label's row: each value is drawn, and no profile is no reason not to.
    looks = set()
    for mode in range(3):
        v = view([b"a", b"b"], 25, 4)
        v.meter = mode
        looks.add(draw(lib, v)[0])
    assert len(looks) == 3
    v = view([], 0)
    top = (H - draw(lib, v)[1]) // 2
    rows = [lib.menu_row_at(ctypes.byref(v), 300, top + 74 + 16 + 32 * i) for i in range(2)]
    assert rows == [0, 1], rows


def case_menu_drag(lib):
    names = [b"profile%d" % i for i in range(20)]

    def dragged(sel, first, dy, names=names):
        v = view(names, 0, sel)
        moved = lib.menu_drag(ctypes.byref(v), first, dy)
        return moved, v.first, v.sel

    assert dragged(0, 0, -15) == (0, 0, 0), "under half a row: still a tap"
    assert dragged(0, 0, -16) == (1, 1, 1), "half a row, the bar kept on screen"
    assert dragged(0, 0, -6 * 32) == (1, 6, 6)
    assert dragged(12, 6, 3 * 32) == (1, 3, 8), "down: the bar on the last one shown"
    assert dragged(8, 6, 32) == (1, 5, 8), "the bar stays if it can"
    assert dragged(0, 0, -900) == (1, 14, 14), "not past the end"
    assert dragged(19, 14, 900) == (1, 0, 5), "nor the start"
    assert dragged(21, 0, -64) == (1, 2, 21), "the bar below the list doesn't move"
    assert dragged(0, 0, -100, names[:6]) == (0, 0, 0), "they all fit"
    assert dragged(3, 14, 0, names[:7]) == (0, 1, 3), "a list that got shorter"

    # Every row where it is drawn, and the bar in the middle with the D-pad.
    v = view(names, 0, 0)
    top = (H - draw(lib, v)[1]) // 2
    shown = lambda: [lib.menu_row_at(ctypes.byref(v), 480, top + 74 + 16 + 32 * i)
                     for i in range(6)]
    assert shown() == list(range(6)), shown()
    before = draw(lib, v)[0]
    lib.menu_drag(ctypes.byref(v), 0, -6 * 32)
    assert shown() == list(range(6, 12)), shown()
    assert draw(lib, v)[0] != before
    for sel, first in ((0, 0), (3, 0), (4, 1), (10, 7), (16, 13), (17, 14), (19, 14), (21, 14)):
        v.sel = sel
        lib.menu_show_bar(ctypes.byref(v))
        assert v.first == first, (sel, v.first)


def main():
    with tempfile.TemporaryDirectory() as folder:
        lib = build(folder)
        failed = 0
        for name, fn in list(globals().items()):
            if not name.startswith("case_"):
                continue
            try:
                fn(lib)
                print(f"ok    {name[5:]}")
            except AssertionError as e:
                failed += 1
                print(f"FAIL  {name[5:]}: {e}")
        if len(sys.argv) > 1:
            raw = paint(lib, the_map(FRONT_UL="TL2", FRONT_UR="TR2", FRONT_LL="MOUSE_LEFT",
                                     FRONT_LR="KEY_LEFTCTRL+KEY_LEFTSHIFT+KEY_ESC"),
                        99, 1_000_000)
            with open(sys.argv[1], "wb") as f:
                f.write(b"P6 %d %d 255\n" % (W, H) +
                        b"".join(raw[i:i + 3] for i in range(0, len(raw), 4)))
    print("all passed" if not failed else f"{failed} failed")
    return bool(failed)


if __name__ == "__main__":
    sys.exit(main())
