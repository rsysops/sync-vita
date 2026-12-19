#!/usr/bin/env python3
"""How late a cast is, there and back, without a person or a camera.

loop_latency.py [--screen | --middle] [--wifi | --vita IP] [--sync MS] [--count N]
                [--encoder x264|vaapi] [--fps N] [--qp N] [--bitrate 8M]

Needs VitaSync Cast built with `./build-cast.sh TIMING=1`, open on the Vita,
and no cast running. The pictures carry a small marker in their top left
corner, which flips at random moments. When a picture with the other marker
reaches the Vita's screen, the app presses or releases a button (BTN_C, which
no control gives). The time runs from the flip on the PC to that button's
report coming back.

By default the script makes the pictures itself and opens no window: the time
starts when a picture is handed to ffmpeg. With --screen, the PC's screen is
cast as usual, with the marker drawn over its top left corner: the wait for
the next grab, the copy and the desktop's compositor are in it too. That is
the delay of a game played through the cast.

The cast goes over USB. With --wifi it goes over Wi-Fi, to the paired Vita
that answers, or to the one at --vita IP; the cable may stay in. The button's
report is then timed where vitactl hands it to the kernel.

With --middle, the marker is at the left of the pictures' middle row: the Vita
scans it half a refresh after the top, so it shows what changes when a picture
becomes ready within a refresh. The script's own pictures only.

With --sync MS, the script's pictures are handed to ffmpeg MS ms after each of
the Vita's vblanks, as the PC sees them, instead of every 1/60 s: the test app
flips button Z at each vblank. That shows what timing the PC's pictures on the
Vita's refresh can gain; which MS is best has to be tried. USB only.

Left out: the Vita panel's own response, and what a real button adds: the
Vita reads its buttons once per refresh of its screen, so up to 17 ms, 8 on
average. The marker's button skips that.
"""
import contextlib
import ctypes
import io
import json
import os
import random
import signal
import statistics
import subprocess
import sys
import tempfile
import threading
import time

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import hid_events  # noqa: E402
vitactl = hid_events.vitactl

W, H = vitactl.CAST_W, vitactl.CAST_H
MARK = 64               # the marker's side on the Vita, in pixels (timing.c reads its middle)
BUTTON = 1 << 2         # BTN_C
VBLANK_BUTTON = 1 << 5  # BTN_Z, flipped by the test app at each vblank
VBLANK_S = 1001 / 60000     # the Vita's refresh, roughly: VblankClock measures it
FLIP_S = (0.3, 0.6)     # between two flips: longer than any lag
COUNT = 200
LOOP_S = 1              # of moving pictures, shown over and over


class VblankClock:
    """The Vita's vblanks on this PC's clock, from button Z's flips. Each flip
    reaches the PC late by 0 to 4 ms (the app reads its buttons every 4 ms)
    plus USB: the period comes from a fit over every flip, the phase from the
    earliest ones of the last 2 s."""

    def __init__(self):
        self.capture = hid_events.Capture().__enter__()
        self.seen, self.was, self.edges, self.ks = 0, None, [], []
        self.period, self.origin, self.fitted_at, self.origins = VBLANK_S, None, 0, []

    def update(self):
        reports = self.capture.reports
        end = len(reports)
        for at, rid, data in reports[self.seen:end]:
            if rid != hid_events.PAD:
                continue
            on = bool(hid_events.pad(data)[0] & VBLANK_BUTTON)
            if self.was is not None and on != self.was:
                t = self.capture.t0 + at
                if self.edges:
                    self.ks.append(self.ks[-1] + max(1, round((t - self.edges[-1]) / self.period)))
                else:
                    self.ks.append(0)
                self.edges.append(t)
            self.was = on
        self.seen = end
        now = time.monotonic()
        if now - self.fitted_at > 0.5 and self.edges and self.edges[-1] - self.edges[0] > 2:
            self.fitted_at = now
            self.fit()

    def fit(self):
        ks, ts = self.ks, self.edges
        n = len(ks)
        mk, mt = sum(ks) / n, sum(ts) / n
        sxx = sum((k - mk) ** 2 for k in ks)
        self.period = sum((k - mk) * (t - mt) for k, t in zip(ks, ts)) / sxx
        recent = [(k, t) for k, t in zip(ks, ts) if t > ts[-1] - 2]
        self.origin = min(t - k * self.period for k, t in recent)
        self.origins.append(self.origin)

    def ready(self):
        return self.origin is not None

    def next_after(self, t):
        """The first vblank after t, as the PC sees them."""
        k = int((t - self.origin) // self.period) + 1
        return self.origin + k * self.period

    def about(self):
        if not self.ready():
            return "the Vita's vblanks: never locked (is the app the test build?)"
        drift = (max(self.origins) - min(self.origins)) * 1000 if len(self.origins) > 2 else 0
        return (f"the Vita's vblanks: every {self.period * 1000:.3f} ms, "
                f"{len(self.edges)} seen, phase moved {drift:.1f} ms")

    def close(self):
        self.capture.__exit__(None, None, None)


class Pictures:
    """Moving pictures with the marker, in place of vitactl's WaylandGrab: raw
    I420 on .video, and on .times when each one was handed over."""

    def __init__(self, fps, top=0, clock=None, offset=0.0):
        self.fps, self.top, self.state, self.flips = fps, top, False, []
        self.clock, self.offset = clock, offset
        self.asked = None
        size = W * H * 3 // 2
        raw = subprocess.run(
            ["ffmpeg", "-nostdin", "-v", "error", "-f", "lavfi", "-i", f"testsrc2=s={W}x{H}:r={fps}",
             "-frames:v", str(fps * LOOP_S), "-pix_fmt", "yuv420p", "-f", "rawvideo", "pipe:1"],
            capture_output=True, check=True).stdout
        self.frames = []
        for i in range(0, len(raw) - size + 1, size):
            self.frames.append([self.marked(raw[i:i + size], on, top) for on in (False, True)])
        self.video, self.out = os.pipe()
        vitactl.widen_pipe(self.video)
        self.times, self.times_out = os.pipe()
        os.set_blocking(self.times_out, False)
        self.ended = False
        threading.Thread(target=self.run, daemon=True).start()

    @staticmethod
    def marked(picture, on, top=0):
        p = bytearray(picture)
        half = MARK // 2
        row = bytes([235 if on else 16]) * half + bytes([16 if on else 235]) * half
        for y in range(top, top + MARK):
            p[y * W:y * W + MARK] = row
        for plane in (W * H, W * H * 5 // 4):
            for y in range(top // 2, top // 2 + half):
                p[plane + y * W // 2:plane + y * W // 2 + half] = b"\x80" * half
        return bytes(p)

    def run(self):
        due, n, vblank = time.monotonic(), 0, None
        try:
            while not self.ended:
                if self.clock:
                    self.clock.update()
                if self.clock and self.clock.ready():
                    # Each picture MS after a vblank: the next one after the
                    # last used, or after now if that one is long gone.
                    now = time.monotonic()
                    if vblank is None or vblank + self.offset < now - 0.02:
                        vblank = self.clock.next_after(now - self.offset)
                    else:
                        vblank = self.clock.next_after(vblank + self.clock.period / 2)
                    due = vblank + self.offset
                time.sleep(max(0, due - time.monotonic()))
                flip = self.asked is not None and self.asked != self.state
                if flip:
                    self.state = self.asked
                now = time.monotonic()
                try:
                    os.write(self.times_out, vitactl.GRAB_TIME.pack(n, time.time()))
                except BlockingIOError:
                    pass
                view = memoryview(self.frames[n % len(self.frames)][self.state])
                while view:
                    view = view[os.write(self.out, view):]
                if flip:
                    self.flips.append((now, self.state))
                n += 1
                due = max(due + 1 / self.fps, now)
        except OSError:
            pass

    def flip(self):
        """With the next picture."""
        self.asked = not self.state

    # What cast_run asks of a WaylandGrab.
    def wait_ready(self, stop=()):
        return "made here"

    def why_ended(self):
        return "ended"

    def stop(self):
        self.ended = True


class Screen:
    """The marker over the top left corner of the PC's screen (X11, or
    Xwayland)."""

    def __init__(self):
        x = self.x = ctypes.CDLL("libX11.so.6")
        ptr, ulong, num = ctypes.c_void_p, ctypes.c_ulong, ctypes.c_int
        x.XOpenDisplay.restype, x.XOpenDisplay.argtypes = ptr, [ctypes.c_char_p]
        x.XDefaultRootWindow.restype, x.XDefaultRootWindow.argtypes = ulong, [ptr]
        x.XDisplayWidth.argtypes = x.XDisplayHeight.argtypes = [ptr, num]
        x.XCreateSimpleWindow.restype = ulong
        x.XCreateSimpleWindow.argtypes = [ptr, ulong, num, num, num, num, num, ulong, ulong]
        x.XChangeWindowAttributes.argtypes = [ptr, ulong, ulong, ptr]
        x.XSetWindowBackground.argtypes = [ptr, ulong, ulong]
        for f in (x.XClearWindow, x.XMapRaised, x.XMapWindow):
            f.argtypes = [ptr, ulong]
        x.XSync.argtypes, x.XCloseDisplay.argtypes = [ptr, num], [ptr]
        self.d = d = x.XOpenDisplay(None)
        if not d:
            raise vitactl.VitaError("--screen: no X11 display")
        sw, sh = x.XDisplayWidth(d, 0), x.XDisplayHeight(d, 0)
        # The marker's size once scaled, plus the bars' share on top.
        scale = min(W / sw, H / sh)
        if (W - sw * scale) / 2 > 8:
            raise vitactl.VitaError("--screen: the screen must be 16:9 or wider")
        side = round(MARK / scale)
        height = round((MARK - (H - sh * scale) / 2) / scale)
        if height < side * 0.6:
            raise vitactl.VitaError("--screen: the screen is too wide for the marker")
        top = x.XCreateSimpleWindow(d, x.XDefaultRootWindow(d), 0, 0, side, height, 0, 0, 0)
        attributes = (ctypes.c_ulong * 14)()        # XSetWindowAttributes
        ctypes.cast(ctypes.addressof(attributes) + self.redirect_offset(),
                    ctypes.POINTER(num))[0] = 1     # no frame, no focus taken
        x.XChangeWindowAttributes(d, top, 1 << 9, ctypes.byref(attributes))
        self.halves = [x.XCreateSimpleWindow(d, top, side // 2 * i, 0, side - side // 2, height,
                                             0, 0, 0) for i in (0, 1)]
        for w in self.halves:
            x.XMapWindow(d, w)
        x.XMapRaised(d, top)
        self.state, self.flips = True, []
        self.flip()
        self.flips.clear()

    @staticmethod
    def redirect_offset():
        class Attributes(ctypes.Structure):
            _fields_ = [("pixmaps", ctypes.c_ulong * 4), ("gravity", ctypes.c_int * 3),
                        ("planes", ctypes.c_ulong * 2), ("save_under", ctypes.c_int),
                        ("masks", ctypes.c_long * 2), ("override_redirect", ctypes.c_int)]
        return Attributes.override_redirect.offset

    def flip(self):
        self.state = not self.state
        now = time.monotonic()
        for w, white in zip(self.halves, (self.state, not self.state)):
            self.x.XSetWindowBackground(self.d, w, 0xFFFFFF if white else 0)
            self.x.XClearWindow(self.d, w)
        self.x.XSync(self.d, 0)
        self.flips.append((now, self.state))

    def stop(self):
        self.x.XCloseDisplay(self.d)


def delays(flips, capture):
    """(the delays in ms, how many flips got no answer)"""
    edges, was = [], False
    for at, data in capture.of(hid_events.PAD):
        on = bool(hid_events.pad(data)[0] & BUTTON)
        if on != was:
            edges.append((capture.t0 + at, on))
        was = on
    out, lost = [], 0
    for at, state in flips:
        found = next((t - at for t, on in edges if at < t < at + FLIP_S[0] and on == state), None)
        if found is None:
            lost += 1
        else:
            out.append(found * 1000)
    return out, lost


def cast_json():
    with open(vitactl.state_file("cast.json")) as f:
        return json.load(f)


def app_version():
    try:
        state = cast_json()
        return str((state.get("versions") or {}).get("app")) if state.get("app") else None
    except (OSError, ValueError):
        return None


def measure(opts, screen, count, middle=False, sync=None):
    """Runs a cast here and measures it. {delays, lost, error}, and over
    Wi-Fi net: the link's counters at the end."""
    result = {}
    source = None

    def work():
        marker = None
        try:
            time.sleep(4)
            app = app_version()
            if app is None:
                raise vitactl.VitaError("VitaSync Cast isn't open on the Vita")
            if "timing" not in app:
                raise vitactl.VitaError(f"the app on the Vita ({app}) isn't the test build: "
                                        "./build-cast.sh TIMING=1")
            marker = Screen() if screen else source
            time.sleep(1)
            before = cast_json().get("net")
            with hid_events.Tap() if opts["link"] == "wifi" else hid_events.Capture() as capture:
                for _ in range(count):
                    marker.flip()
                    time.sleep(random.uniform(*FLIP_S))
            result["delays"], result["lost"] = delays(list(marker.flips), capture)
            if before:
                time.sleep(0.6)     # cast.json: twice a second
                after = cast_json()["net"]
                result["net"] = {k: after[k] - before[k]
                                 for k in ("datagrams", "asked", "recovered", "messages_lost")}
        except (vitactl.VitaError, OSError, ValueError) as e:
            result["error"] = str(e)
        finally:
            if screen and marker:
                marker.stop()
            os.kill(os.getpid(), signal.SIGTERM)    # cast_run stops on it

    if not screen:
        clock = VblankClock() if sync is not None else None
        source = Pictures(opts["fps"], H // 2 - MARK // 2 if middle else 0, clock,
                          (sync or 0) / 1000)
        vitactl.on_wayland = lambda: True
        vitactl.WaylandGrab = lambda fps: source
    try:
        os.remove(vitactl.state_file("cast.json"))
    except FileNotFoundError:
        pass
    worker = threading.Thread(target=work)
    log = io.StringIO()
    worker.start()
    try:
        with contextlib.redirect_stdout(log):
            vitactl.cast_run(opts)
    except vitactl.VitaError as e:
        result["error"] = str(e)
        signal.signal(signal.SIGTERM, signal.SIG_IGN)
    worker.join()
    if source and source.clock:
        result["clock"] = source.clock.about()
        source.clock.close()
    if not result.get("delays") and "error" not in result:
        result["error"] = "no flip came back; the cast's log:\n" + log.getvalue()
    return result


def main():
    args = sys.argv[1:]
    opts = {"source": None, "fps": 60, "bitrate": 8_000_000, "encoder": "x264", "qp": 24,
            "sound": False, "default_sink": False, "also_local": False,
            "av_offset": vitactl.CAST_AV_OFFSET_MS, "kbd_layout": "us", "link": "usb"}
    screen, middle, sync, count, vita = False, False, None, COUNT, None
    it = iter(args)
    try:
        for a in it:
            if a == "--screen":
                screen = True
            elif a == "--middle":
                middle = True
            elif a in ("--wifi", "--vita"):
                opts["link"] = "wifi"
                vita = next(it) if a == "--vita" else vita
            elif a == "--sync":
                sync = float(next(it))
            elif a == "--count":
                count = int(next(it))
            elif a in ("--fps", "--qp"):
                opts[a[2:]] = int(next(it))
            elif a == "--bitrate":
                opts["bitrate"] = vitactl.parse_rate(next(it))
            elif a == "--encoder":
                opts["encoder"] = next(it)
                if opts["encoder"] not in ("x264", "vaapi"):
                    raise ValueError
            else:
                print(__doc__.strip())
                return 0 if a in ("-h", "--help") else 2
    except (StopIteration, ValueError):
        print(__doc__.strip())
        return 2
    if screen and (middle or sync is not None):
        print("--middle and --sync go with the script's own pictures, not --screen")
        return 2
    if sync is not None and opts["link"] == "wifi":
        print("--sync is for USB: it reads the Vita's vblanks before the cast starts")
        return 2
    if vitactl.cast_pid():
        print("a cast is running: vitactl.py cast stop first")
        return 1
    if opts["link"] == "wifi":
        opts["vita"], _, vita_id = vitactl.net_choose_vita(vitactl.PairStore(), vita)
        opts["vita_id"] = vita_id.hex()
    with tempfile.NamedTemporaryFile("w", suffix=".conf") as f:
        f.write("[default]\n")      # not the user's map
        f.flush()
        opts["map"] = vitactl.map_load(f.name)
    r = measure(opts, screen, count, middle, sync)
    if "error" in r:
        print(r["error"])
        return 1
    d = sorted(r["delays"])
    how = f"QP {opts['qp']}" if opts["encoder"] == "vaapi" else f"{opts['bitrate'] / 1e6:g} Mbit/s"
    where = 'the screen' if screen else 'pictures made here' + (', middle row' if middle else '')
    if sync is not None:
        where += f", {sync:g} ms after the Vita's vblanks"
    link = "Wi-Fi" if opts["link"] == "wifi" else "USB"
    print(f"{link}, {where}, {opts['encoder']} {how}, "
          f"{opts['fps']} fps: {statistics.median(d):.1f} ms there and back "
          f"(5% under {d[len(d) // 20]:.1f}, 5% over {d[-1 - len(d) // 20]:.1f}; "
          f"{len(d)} flips, {r['lost']} unanswered)")
    if r.get("net"):
        n = r["net"]
        print(f"meanwhile: {n['datagrams']} datagrams taken, {n['asked']} asked again, "
              f"{n['recovered']} recovered, {n['messages_lost']} messages lost")
    if r.get("clock"):
        print(r["clock"])
    return 0


if __name__ == "__main__":
    try:
        sys.exit(main())
    except vitactl.VitaError as e:
        sys.exit(f"loop_latency: {e}")
