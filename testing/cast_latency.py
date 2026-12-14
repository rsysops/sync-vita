#!/usr/bin/env python3
"""How late a cast's picture is (test C27 in docs/TESTING.md).

pc [--encoder vaapi] [--no-encode] [--no-sound] [--count N]
                  the PC's part, without the Vita: a window goes from black
                  to noise at known times while the cast's own ffmpeg
                  command grabs the screen; from each of these moments to
                  the access unit that shows it, complete and ready to send.
                  With --no-encode, to the picture ffmpeg would encode. The
                  window's noise takes x264 about twice as long as a video:
                  for the encoding, see below.
encode FILE [--encoder vaapi]
                  the encoding alone, without the screen or the Vita: 15 s of
                  a 60 pictures/s video handed to the cast's ffmpeg at known
                  times, encoded or not; the difference is the encoding.
counter DIR       writes DIR/counter.html: a millisecond counter to cast.
                  Photograph the PC's screen and the Vita together; the
                  difference between the two is the whole delay.

The Vita's part, from the message's arrival to the screen: the app built
with `./build-cast.sh TIMING=1`, in ux0:data/VitaSyncCast/log.txt.

`pc` leaves out sending the access unit over USB (1 to 2 ms), and counts
from the drawing, so it includes the PC's compositor.
"""
import ctypes
import os
import random
import select
import statistics
import subprocess
import sys
import threading
import time

sys.path.insert(0, os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", "src", "linux"))
import vitactl  # noqa: E402

WIN_W, WIN_H = 800, 450     # on a screen 1920 wide; as much of any other
NOISE_S = 0.15          # how long the noise stays
BLACK_S = (0.45, 0.75)  # then black, for a random time: under 2 flashes a second
FOUND_S = 0.4           # later than this, the access unit isn't the flash's
FPS, BITRATE = 60, 8_000_000

COUNTER = """<!DOCTYPE html>
<html><head><meta charset="utf-8"><title>Cast latency</title><style>
html, body { margin: 0; height: 100%; background: #000; color: #fff; overflow: hidden; }
body { display: flex; align-items: center; justify-content: center; }
#n { font: bold 24vw/1 monospace; font-variant-numeric: tabular-nums; }
</style></head><body><div id="n"></div><script>
// Seconds and milliseconds, 0.000 to 99.999, at each refresh of the screen.
const n = document.getElementById("n");
function tick(t) {
  const ms = Math.floor(t) % 100000;
  n.textContent = String(Math.floor(ms / 1000)).padStart(2, "0") + "." +
                  String(ms % 1000).padStart(3, "0");
  requestAnimationFrame(tick);
}
requestAnimationFrame(tick);
</script></body></html>
"""


class Flasher:
    """A black window in the middle of the screen, filled with noise on
    flash() and black again on clear(). One thread only."""

    def __init__(self):
        x = self.x = ctypes.CDLL("libX11.so.6")
        ptr, ulong, uint, num = ctypes.c_void_p, ctypes.c_ulong, ctypes.c_uint, ctypes.c_int
        for name, res, args in (
                ("XOpenDisplay", ptr, [ctypes.c_char_p]),
                ("XDefaultScreen", num, [ptr]),
                ("XDisplayWidth", num, [ptr, num]),
                ("XDisplayHeight", num, [ptr, num]),
                ("XDefaultDepth", num, [ptr, num]),
                ("XDefaultVisual", ptr, [ptr, num]),
                ("XDefaultRootWindow", ulong, [ptr]),
                ("XCreateSimpleWindow", ulong,
                 [ptr, ulong, num, num, uint, uint, uint, ulong, ulong]),
                ("XChangeWindowAttributes", num, [ptr, ulong, ulong, ptr]),
                ("XCreateGC", ptr, [ptr, ulong, ulong, ptr]),
                ("XCreatePixmap", ulong, [ptr, ulong, uint, uint, uint]),
                ("XCreateImage", ptr,
                 [ptr, ptr, uint, num, num, ptr, uint, uint, num, num]),
                ("XPutImage", num,
                 [ptr, ulong, ptr, ptr, num, num, num, num, uint, uint]),
                ("XCopyArea", num,
                 [ptr, ulong, ulong, ptr, num, num, uint, uint, num, num]),
                ("XMapRaised", num, [ptr, ulong]),
                ("XClearWindow", num, [ptr, ulong]),
                ("XSync", num, [ptr, num]),
                ("XCloseDisplay", num, [ptr])):
            f = getattr(x, name)
            f.restype, f.argtypes = res, args
        self.d = d = x.XOpenDisplay(None)
        if not d:
            raise SystemExit("no X11 display")
        s = x.XDefaultScreen(d)
        depth = x.XDefaultDepth(d, s)
        share = x.XDisplayWidth(d, s) / 1920
        w, h = self.w, self.h = round(WIN_W * share), round(WIN_H * share)
        self.win = x.XCreateSimpleWindow(
            d, x.XDefaultRootWindow(d), (x.XDisplayWidth(d, s) - w) // 2,
            (x.XDisplayHeight(d, s) - h) // 2, w, h, 0, 0, 0)

        class Attributes(ctypes.Structure):     # XSetWindowAttributes
            _fields_ = [("background_pixmap", ulong), ("background_pixel", ulong),
                        ("border_pixmap", ulong), ("border_pixel", ulong),
                        ("bit_gravity", num), ("win_gravity", num), ("backing_store", num),
                        ("backing_planes", ulong), ("backing_pixel", ulong),
                        ("save_under", num), ("event_mask", ctypes.c_long),
                        ("do_not_propagate_mask", ctypes.c_long),
                        ("override_redirect", num), ("colormap", ulong), ("cursor", ulong)]
        # No frame, no focus taken: the window manager leaves it alone.
        a = Attributes(override_redirect=1)
        x.XChangeWindowAttributes(d, self.win, 1 << 9, ctypes.byref(a))
        self.gc = x.XCreateGC(d, self.win, 0, None)
        self.pixels = ctypes.create_string_buffer(random.Random(1).randbytes(w * h * 4))
        img = x.XCreateImage(d, x.XDefaultVisual(d, s), depth, 2, 0, self.pixels,
                             w, h, 32, 0)       # 2: ZPixmap
        self.noise = x.XCreatePixmap(d, self.win, w, h, depth)
        x.XPutImage(d, self.noise, self.gc, img, 0, 0, 0, 0, w, h)
        x.XMapRaised(d, self.win)
        x.XSync(d, 0)

    def flash(self):
        t = time.monotonic()
        self.x.XCopyArea(self.d, self.noise, self.win, self.gc, 0, 0, self.w, self.h, 0, 0)
        self.x.XSync(self.d, 0)
        return t

    def clear(self):
        self.x.XClearWindow(self.d, self.win)
        self.x.XSync(self.d, 0)

    def close(self):
        self.x.XCloseDisplay(self.d)


def read_units(vfd, afd, stop, units):
    """(time complete, bytes, keyframe) of each access unit, cut as cast_run
    does; the sound is read and dropped."""
    buf, aud = bytearray(), vitactl.AUD
    read_at = 0.0
    vitactl.widen_pipe(vfd)
    fds = [vfd] + ([afd] if afd is not None else [])

    def add(au):
        units.append((time.monotonic(), len(au), vitactl.is_keyframe(au)))

    while not stop.is_set():
        ready, _, _ = select.select(fds, [], [], vitactl.AU_QUIET_S if buf else 0.25)
        if afd in ready and not os.read(afd, 1 << 16):
            fds.remove(afd)
        if vfd in ready:
            chunk = os.read(vfd, 1 << 20)
            if not chunk:
                return
            buf += chunk
            read_at = time.monotonic()
            starts, i = [], buf.find(aud)
            while i >= 0:
                starts.append(i)
                i = buf.find(aud, i + len(aud))
            for a, b in zip(starts, starts[1:]):
                add(bytes(buf[a:b]))
            if starts:
                del buf[:starts[-1]]
        elif not ready and buf and vitactl.au_complete(len(buf), time.monotonic() - read_at):
            add(bytes(buf))
            buf.clear()


def read_pictures(vfd, afd, stop, units):
    """read_units for --no-encode: (time complete, the flash is in it, False)
    of each raw picture."""
    size = vitactl.CAST_W * vitactl.CAST_H * 3 // 2
    middle = vitactl.CAST_H // 2 * vitactl.CAST_W + vitactl.CAST_W // 2
    buf = bytearray()
    vitactl.widen_pipe(vfd)
    fds = [vfd] + ([afd] if afd is not None else [])
    while not stop.is_set():
        ready, _, _ = select.select(fds, [], [], 0.25)
        if afd in ready and not os.read(afd, 1 << 16):
            fds.remove(afd)
        if vfd in ready:
            chunk = os.read(vfd, size - len(buf))
            if not chunk:
                return
            buf += chunk
            if len(buf) == size:
                # The noise is grey on average, the window black otherwise.
                luma = statistics.mean(buf[middle - 100:middle + 100])
                units.append((time.monotonic(), luma > 60, False))
                buf.clear()


def raw_output(cmd):
    """The cast's command, stopped before the encoder."""
    # One thread: with one per core, the default, ffmpeg's rawvideo keeps 2 or
    # 3 pictures back (50 ms, measured 2026-12-14).
    return cmd[:cmd.index("-c:v")] + ["-c:v", "rawvideo", "-threads", "1",
                                      "-fps_mode", "passthrough", "-flush_packets", "1",
                                      "-f", "rawvideo", "pipe:1"]


def match_pictures(flashes, units):
    """match for read_pictures."""
    out = []
    for t in flashes:
        found = next((at for at, lit, _ in units if lit and t <= at <= t + FOUND_S), None)
        if found is not None:
            out.append(found - t)
    return out


def match(flashes, units):
    """The delay (s) of each flash found. A flash is the first access unit
    much larger than those just before it; one that falls on a keyframe
    (large anyway) is left out."""
    out = []
    for t in flashes:
        before = [n for at, n, key in units if t - 0.25 <= at < t and not key]
        if not before:
            continue
        limit = max(3000, 4 * statistics.median(before))
        for at, n, key in units:
            if at < t:
                continue
            if at > t + FOUND_S or (key and n > limit):
                break
            if n > limit:
                out.append(at - t)
                break
    return out


def measure_pc(encoder="x264", sound=True, count=60, encode=True):
    """{delays_ms, flashes, units_per_s, units}: the sound is the PC's own
    output (--also-local), so no output is made or switched."""
    grab = None
    if vitactl.on_wayland():
        grab = vitactl.WaylandGrab(FPS)
        grab.wait_ready()
    cmd = vitactl.cast_ffmpeg_cmd(None, FPS, BITRATE, encoder,
                                  key_requests=vitactl.ffmpeg_takes_key_requests(),
                                  screen_fd=grab.video if grab else None)
    if not encode:
        cmd = raw_output(cmd)
    flasher = Flasher()
    stop, units, flashes = threading.Event(), [], []
    proc = subprocess.Popen(cmd, stdin=subprocess.PIPE, stdout=subprocess.PIPE,
                            stderr=subprocess.DEVNULL,
                            pass_fds=(grab.video,) if grab else ())
    sound_proc = subprocess.Popen(vitactl.cast_sound_cmd(True), stdin=subprocess.DEVNULL,
                                  stdout=subprocess.PIPE,
                                  stderr=subprocess.DEVNULL) if sound else None
    reader = threading.Thread(target=read_units if encode else read_pictures, args=(
        proc.stdout.fileno(), sound_proc.stdout.fileno() if sound else None, stop, units))
    reader.start()
    try:
        time.sleep(2)
        t0, n0 = time.monotonic(), len(units)
        for _ in range(count):
            flashes.append(flasher.flash())
            time.sleep(NOISE_S)
            flasher.clear()
            time.sleep(random.uniform(*BLACK_S))
        rate = (len(units) - n0) / (time.monotonic() - t0)
    finally:
        stop.set()
        reader.join()
        for p in (proc, sound_proc):
            if p:
                p.kill()
                p.wait()
        if grab:
            grab.stop()
        flasher.close()
    found = (match if encode else match_pictures)(flashes, units)
    return {"delays_ms": [d * 1000 for d in found], "flashes": count,
            "units_per_s": rate, "units": units}


def measure_encode(pictures, encoder="x264", encode=True, count=900):
    """ms from each picture handed to the cast's ffmpeg to its coming out; the
    first two seconds are left out."""
    from_us, to_ffmpeg = os.pipe()
    vitactl.widen_pipe(from_us)
    cmd = vitactl.cast_ffmpeg_cmd(None, FPS, BITRATE, encoder,
                                  key_requests=vitactl.ffmpeg_takes_key_requests(),
                                  screen_fd=from_us)
    proc = subprocess.Popen(cmd if encode else raw_output(cmd), stdin=subprocess.PIPE,
                            stdout=subprocess.PIPE, stderr=subprocess.DEVNULL,
                            pass_fds=(from_us,))
    os.close(from_us)
    stop, units, sent = threading.Event(), [], []
    reader = threading.Thread(target=read_units if encode else read_pictures,
                              args=(proc.stdout.fileno(), None, stop, units))
    reader.start()
    try:
        due = time.monotonic()
        for n in range(count):
            time.sleep(max(0, due - time.monotonic()))
            sent.append(time.monotonic())
            view = memoryview(pictures[n % len(pictures)])
            while view:
                view = view[os.write(to_ffmpeg, view):]
            due += 1 / FPS
        time.sleep(0.5)
    finally:
        stop.set()
        reader.join()
        os.close(to_ffmpeg)
        proc.kill()
        proc.wait()
    if len(units) != len(sent):
        raise vitactl.VitaError(f"{len(sent)} pictures in, {len(units)} out: can't pair them")
    return [(out[0] - at) * 1000 for at, out in zip(sent, units)][2 * FPS:]


def encode(path, encoder):
    size = vitactl.CAST_W * vitactl.CAST_H * 3 // 2
    raw = subprocess.run(["ffmpeg", "-nostdin", "-v", "error", "-i", path, "-frames:v", "300",
                          "-vf", f"scale={vitactl.CAST_W}:{vitactl.CAST_H}",
                          "-pix_fmt", "yuv420p", "-f", "rawvideo", "pipe:1"],
                         stdout=subprocess.PIPE, check=True).stdout
    pictures = [raw[i:i + size] for i in range(0, len(raw) - size + 1, size)]
    without = measure_encode(pictures, encode=False)
    full = measure_encode(pictures, encoder)
    print(f"handed to ffmpeg to encoded: {spread(full)}")
    print(f"the same, not encoded: {spread(without)}")
    print(f"encoding: {statistics.median(full) - statistics.median(without):.1f} ms")


def spread(values):
    v = sorted(values)
    return (f"median {statistics.median(v):.1f} ms, 5% under {v[len(v) // 20]:.1f}, "
            f"5% over {v[-1 - len(v) // 20]:.1f}")


def main():
    args = sys.argv[1:]
    if len(args) == 2 and args[0] == "counter":
        path = os.path.join(args[1], "counter.html")
        with open(path, "w") as f:
            f.write(COUNTER)
        print(f"wrote {path}")
        return 0
    if len(args) >= 2 and args[0] == "encode":
        encode(args[1], args[args.index("--encoder") + 1] if "--encoder" in args else "x264")
        return 0
    if not args or args[0] != "pc":
        print(__doc__.strip())
        return 2
    encoder = args[args.index("--encoder") + 1] if "--encoder" in args else "x264"
    count = int(args[args.index("--count") + 1]) if "--count" in args else 60
    encoded = "--no-encode" not in args
    if not encoded and encoder != "x264":
        print("--no-encode goes without --encoder: VAAPI's pictures go to its chip first")
        return 2
    r = measure_pc(encoder, "--no-sound" not in args, count, encoded)
    d = r["delays_ms"]
    print(f"{len(d)} of {r['flashes']} flashes found, {r['units_per_s']:.1f} pictures/s")
    if len(d) < r["flashes"] / 2:
        print("too few to conclude: is something else moving on the screen?")
        return 1
    print(f"drawn to {'ready to send' if encoded else 'ready to encode'}: {spread(d)}")
    return 0


if __name__ == "__main__":
    sys.exit(main())
