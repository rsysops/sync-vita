#!/usr/bin/env python3
"""What the Vita's decoder does after a lost picture, with x264's keyframes or
with its intra-refresh: no large keyframe after the first, but a band of fresh
picture that sweeps across the screen, a little in each picture.

refresh_probe.py [--mode keyframes|refresh|wave] [--cycle N] [--lose N]
                 [--times N] [--skip-first] [--seconds S] [--wifi]
                 [--no-watch] [--keep DIR] [--against REC] [--read REC]

  --mode        keyframes: one a second and one when asked, as a cast over USB
                refresh: intra-refresh, as a cast over Wi-Fi: each picture is
                marked as a keyframe, so after a loss the app decodes the next
                one whatever is missing
                wave: the same, but only the pictures that start a cycle are
                marked: the app waits for the next one
  --cycle       pictures the band takes to cross the screen (default 15)
  --lose        pictures lost in a row, about every 2.2 s (default 0: none)
  --times       how many such losses (default 10)
  --skip-first  the opening keyframe is never sent
  --seconds     how long, without losses (default 20)
  --no-watch    the Vita's screen isn't recorded: counters only
  --keep        where the recording goes (default: deleted)
  --against     a recording kept from a run without losses: each picture is
                compared with the same one there. Without it, with the level
                just before the loss, which some parts of the clip change
  --read        no cast: reads a kept recording again (with the same --lose)

VitaSync Cast, built with `./build-cast.sh LOG=1` (its log is read), has to be
open on the Vita, the cable in, and no cast running.
Over Wi-Fi, keyframes and refresh are vitactl.py's own; over USB, where a cast
has no refresh, the script marks the pictures itself, as it does for wave. It
casts a moving picture it knows, records the Vita's screen meanwhile
(`watch`), finds which picture each recorded one is, and how far from it.
After each loss: how long the picture stood still, how low it fell (dB), and
how long until it was clean again.
"""
import contextlib
import ctypes
import io
import json
import math
import os
import re
import shutil
import signal
import statistics
import subprocess
import sys
import tempfile
import threading
import time

ROOT = os.path.join(os.path.dirname(os.path.abspath(__file__)), "..")
VITACTL = os.path.join(ROOT, "src", "linux", "vitactl.py")
sys.path.insert(0, os.path.dirname(VITACTL))
import vitactl  # noqa: E402

FPS = 60
CLIP_S = 60                     # cast in a loop, never to its end
W, H = 240, 136                 # the pictures are compared at this size, in grey
EVERY = 133                     # pictures between two losses: anywhere in a cycle
FIRST = 240                     # the first loss
CLEAN_DB = 1.5                  # clean again: this close to the picture without a loss
APP_LOG = "ux0:data/VitaSyncCast/log.txt"
CLIP = os.path.join(tempfile.gettempdir(), f"vitasync-refresh-clip-{os.getuid()}.mkv")

# The best match of a picture among others, whatever the brightness and the
# contrast the capture gives it: the mean square left by the best line.
MATCH_C = r"""
double residual(const unsigned char *a, const unsigned char *b, int n)
{
	double sa = 0, sb = 0, saa = 0, sbb = 0, sab = 0, va, vb, vab;
	int i;
	for (i = 0; i < n; i++) {
		double x = a[i], y = b[i];
		sa += x; sb += y; saa += x * x; sbb += y * y; sab += x * y;
	}
	va = saa - sa * sa / n; vb = sbb - sb * sb / n; vab = sab - sa * sb / n;
	if (vb <= 0) return va / n;
	return (va - vab * vab / vb) / n;
}
int best(const unsigned char *pic, const unsigned char *refs, int lo, int hi, int n, double *out)
{
	int i, at = lo;
	*out = 1e18;
	for (i = lo; i < hi; i++) {
		double r = residual(pic, refs + (long)i * n, n);
		if (r < *out) { *out = r; at = i; }
	}
	return at;
}
"""


def matcher(tmp):
    src, lib = os.path.join(tmp, "match.c"), os.path.join(tmp, "match.so")
    with open(src, "w") as f:
        f.write(MATCH_C)
    subprocess.run(["cc", "-O3", "-march=native", "-ffast-math", "-shared", "-fPIC", "-o", lib, src],
                   check=True)
    m = ctypes.CDLL(lib)
    m.best.argtypes = [ctypes.c_char_p, ctypes.c_char_p, ctypes.c_int, ctypes.c_int, ctypes.c_int,
                       ctypes.POINTER(ctypes.c_double)]
    return m


def make_clip():
    """A detailed picture that slides and zooms: no two alike, and each part
    of a picture comes from the one before."""
    if os.path.exists(CLIP):
        return
    part = CLIP + ".part.mkv"
    subprocess.run(["ffmpeg", "-v", "error", "-y", "-f", "lavfi", "-i",
                    f"mandelbrot=s=960x544:r={FPS},scroll=h={4 / 960}:v={1 / 544}",
                    "-t", str(CLIP_S), "-pix_fmt", "yuv420p", "-c:v", "libx264",
                    "-preset", "veryfast", "-crf", "10", "-g", "60", part], check=True)
    os.replace(part, CLIP)


def grey(path):
    return subprocess.run(["ffmpeg", "-v", "error", "-i", path, "-fps_mode", "passthrough",
                           "-vf", f"scale={W}:{H}:flags=area", "-pix_fmt", "gray", "-f", "rawvideo",
                           "pipe:1"], capture_output=True, check=True).stdout


def vc(*args):
    return subprocess.run([sys.executable, VITACTL, *args], capture_output=True, text=True,
                          stdin=subprocess.DEVNULL)


def losses(o):
    """The first picture of each."""
    return [FIRST + i * EVERY for i in range(o["times"])] if o["lose"] else []


def cast(o, recording):
    """Runs the cast, losing what o asks for. {lost: [first picture], stats}"""
    n, current = [0], [False]
    lost = losses(o)
    gone = {f + i for f in lost for i in range(o["lose"])} | ({0} if o["skip"] else set())
    seconds = (lost[-1] + 150) / FPS if lost else o["seconds"]
    result = {"lost": lost, "seconds": seconds}
    real_key = vitactl.is_keyframe
    # vitactl.py marks the pictures itself, or this script does.
    marks = o["mode"] == "wave" or (o["mode"] == "refresh" and o["link"] == "usb")
    link_class = vitactl.VitaCastNet if o["link"] == "wifi" else vitactl.VitaCast
    real_send = link_class.send_au

    def send(link, au, pts_us):
        i = n[0]
        n[0] += 1
        if i == 0:
            result["t0"] = time.time()
        if marks:
            link.refresh = False
        current[0] = (real_key(au) if not marks else
                      True if o["mode"] == "refresh" else
                      real_key(au) or b"\x00\x00\x01\x06" in au)
        if i in gone:
            if o["link"] == "wifi":
                current[0] = False
                link.drop_next_video()
                real_send(link, au, pts_us)
            else:
                link.seq = (link.seq + 1) & 0xFFFFFFFF
            return False
        return real_send(link, au, pts_us)

    def work():
        try:
            time.sleep(1.5)
            rec = subprocess.Popen([sys.executable, VITACTL, "record", f"{seconds - 1:.0f}", recording],
                                   stdout=subprocess.DEVNULL) if recording else None
            time.sleep(1.5)
            with open(vitactl.state_file("cast.json")) as f:
                a = json.load(f)
            time.sleep(seconds - 3)
            with open(vitactl.state_file("cast.json")) as f:
                b = json.load(f)
            result["stats"] = (a, b)
            if rec:
                rec.wait(timeout=60 + 3 * seconds)
        except (OSError, ValueError) as e:
            result["error"] = str(e)
        finally:
            os.kill(os.getpid(), signal.SIGTERM)    # cast_run stops on it

    with tempfile.NamedTemporaryFile("w", suffix=".conf") as f:
        f.write("[default]\n")      # not the user's map
        f.flush()
        cast_map = vitactl.map_load(f.name)
    opts = {"source": CLIP, "fps": FPS, "bitrate": 8_000_000, "encoder": "x264", "qp": 24,
            "sound": False, "default_sink": False, "also_local": False,
            "av_offset": vitactl.CAST_AV_OFFSET_MS, "kbd_layout": "us", "map": cast_map,
            "link": o["link"], "refresh": 0 if o["mode"] == "keyframes" else o["cycle"]}
    if o["link"] == "wifi":
        opts["vita"], _, vita_id = vitactl.net_choose_vita(vitactl.PairStore())
        opts["vita_id"] = vita_id.hex()
    link_class.send_au = send
    vitactl.is_keyframe = lambda au: current[0]
    if marks:
        vitactl.KeyframeAsker.poll = lambda *args: None
    worker = threading.Thread(target=work)
    worker.start()
    with contextlib.redirect_stdout(io.StringIO()):
        vitactl.cast_run(opts)
    worker.join()
    return result


def app_log():
    """The app's log since the last cast began."""
    with tempfile.TemporaryDirectory() as tmp:
        path = os.path.join(tmp, "log.txt")
        r = vc("pull", APP_LOG, path)
        if r.returncode:
            raise vitactl.VitaError("the app's log: " + (r.stdout + r.stderr).strip())
        with open(path, errors="replace") as f:
            text = f.read()
    return text[text.rfind("config: "):]


def read_recording(path, tmp):
    """[(time, source picture, dB)] of each recorded picture."""
    m = matcher(tmp)
    size = W * H
    refs, pics, times = grey(CLIP), grey(path), vitactl.frame_times(path)
    total, out, at = len(refs) // size, [], None
    left = ctypes.c_double()
    for i in range(min(len(times), len(pics) // size)):
        pic = pics[i * size:(i + 1) * size]
        lo, hi = (0, total) if at is None else (max(0, at - 3), min(total, at + 40))
        found = m.best(pic, refs, lo, hi, size, ctypes.byref(left))
        if at is None and left.value > 400:
            continue                    # not the clip yet
        at = max(at or 0, found)
        out.append((times[i], found, 10 * math.log10(65025 / max(left.value, 0.05))))
    return out


def after_losses(seen, lost, clean=None):
    """For each loss: (longest time on one picture, lowest level under the
    undamaged one in dB, how long until clean again), times in ms. clean:
    {source picture: dB} without a loss."""
    out = []
    for first in lost:
        before = [q for _, i, q in seen if first - 40 <= i < first - 3]
        # The decoder holds 2 pictures or more: the screen stops on one shown
        # 3 or 4 before the lost one.
        near = [s for s in seen if first - 10 <= s[1] < first + EVERY - 10]
        if len(before) < 10 or len(near) < 10:
            continue
        before = statistics.median(before)

        def down(i, q):
            return (clean.get(i, clean.get(i + 1, before)) if clean else before) - q

        still, since, shown = 0.0, near[0][0], near[0][1]
        for t, i, _ in near:
            if i > shown:
                still, since, shown = max(still, t - since), t, i
        worst = max((down(i, q) for _, i, q in near if i >= first), default=0)
        # Clean once ten pictures in a row are: the last bad one of the first run.
        end = start = None
        good = 0
        for t, i, q in near:
            if i >= first and down(i, q) > CLEAN_DB:
                start = t if start is None else start
                end, good = t, 0
            elif start is not None:
                good += 1
                if good >= 10:
                    break
        out.append((still * 1000, worst,
                    (end - start) * 1000 + 1000 / FPS if start is not None else 0.0))
    return out


def report_cast(o, r):
    a, b = r["stats"]
    dt = b["time"] - a["time"]
    sa, sb = a["app_stats"], b["app_stats"]
    log = app_log()
    errors = re.findall(r"decode = (0x[0-9A-F]+)", log)
    print(f"{o['link']}, {o['mode']}" + (f", cycle {o['cycle']}" if o["mode"] != "keyframes" else "") +
          (f", {o['lose']} lost in a row x {len(r['lost'])}" if o["lose"] else "") +
          (", no opening keyframe" if o["skip"] else "") + ":")
    print(f"  app: {(sb['shown'] - sa['shown']) / dt:.1f} shown/s, {(sb['decoded'] - sa['decoded']) / dt:.1f} "
          f"decoded/s, {sb['dropped'] - sa['dropped']} skipped, {len(errors)} decode errors"
          + (f" ({', '.join(sorted(set(errors)))})" if errors else ""))
    if o["link"] == "wifi":
        na, nb = a["net"], b["net"]
        print("  Wi-Fi: " + ", ".join(f"{nb[k] - na[k]} {k.replace('_', ' ')}" for k in
                                      ("datagrams", "asked", "recovered", "messages_lost", "video_gaps")))
    back = [int(x) for x in re.findall(r"picture back after (\d+) ms", log)]
    print(f"  app log: {len(re.findall('gap: seq', log))} gaps; waited {back or 'never'} ms; " +
          "; ".join(re.findall(r"picture delay .*", log)[-1:]))


def report_pictures(seen, lost, clean):
    if not seen:
        print("  recording: the clip was never seen")
        return
    q = [s[2] for s in seen]
    moves = sum(y[1] > x[1] for x, y in zip(seen, seen[1:]))
    print(f"  recording: {len(seen)} pictures, {moves / (seen[-1][0] - seen[0][0]):.1f} new ones/s, "
          f"median {statistics.median(q):.1f} dB, 5 % under {sorted(q)[len(q) // 20]:.1f}")
    rows = after_losses(seen, lost, clean)
    if rows:
        print("  after each loss: still for (ms)  " + " ".join(f"{x[0]:4.0f}" for x in rows))
        print("                   lowest, dB down  " + " ".join(f"{x[1]:4.1f}" for x in rows))
        print("                   clean after (ms) " + " ".join(f"{x[2]:4.0f}" for x in rows))


def main():
    o = {"mode": "refresh", "cycle": 15, "lose": 0, "times": 10, "skip": False, "seconds": 20.0,
         "link": "usb", "watch": True, "keep": None, "against": None, "read": None}
    it = iter(sys.argv[1:])
    try:
        for a in it:
            if a == "--mode":
                o["mode"] = next(it)
                if o["mode"] not in ("keyframes", "refresh", "wave"):
                    raise ValueError
            elif a in ("--cycle", "--lose", "--times"):
                o[a[2:]] = int(next(it))
            elif a == "--seconds":
                o["seconds"] = float(next(it))
            elif a in ("--keep", "--against", "--read"):
                o[a[2:]] = next(it)
            elif a == "--skip-first":
                o["skip"] = True
            elif a == "--no-watch":
                o["watch"] = False
            elif a == "--wifi":
                o["link"] = "wifi"
            else:
                raise ValueError
    except (StopIteration, ValueError):
        print(__doc__.strip())
        return 2
    if not o["read"] and vitactl.cast_pid():
        print("a cast is running: vitactl.py cast stop first")
        return 1
    seconds = (FIRST + o["times"] * EVERY + 150) / FPS if o["lose"] else o["seconds"]
    if o["watch"] and seconds > CLIP_S - 5:
        print(f"too long for the {CLIP_S} s clip: --no-watch, or fewer")
        return 2
    make_clip()
    if o["read"]:
        with tempfile.TemporaryDirectory() as tmp:
            clean = {i: q for _, i, q in read_recording(o["against"], tmp)} if o["against"] else None
            report_pictures(read_recording(o["read"], tmp), losses(o), clean)
        return 0
    if o["watch"] and not vc("watch", "status").stdout.startswith("running"):
        if vc("watch", "start").returncode:
            raise vitactl.VitaError("watch didn't start")
        time.sleep(3)
    tmp = tempfile.mkdtemp()
    try:
        if o["keep"]:
            os.makedirs(o["keep"], exist_ok=True)
        path = os.path.join(o["keep"] or tmp, f"{o['mode']}-{o['cycle']}-lose{o['lose']}"
                            f"{'-nofirst' if o['skip'] else ''}.mkv") if o["watch"] else None
        r = cast(o, path)
        if "stats" not in r:
            raise vitactl.VitaError("no cast counters: " + r.get("error", "is the app open?"))
        time.sleep(2)           # the app's log
        report_cast(o, r)
        if path:
            clean = {i: q for _, i, q in read_recording(o["against"], tmp)} if o["against"] else None
            report_pictures(read_recording(path, tmp), r["lost"], clean)
    finally:
        shutil.rmtree(tmp, ignore_errors=True)
    return 0


if __name__ == "__main__":
    try:
        sys.exit(main())
    except vitactl.VitaError as e:
        sys.exit(f"refresh_probe: {e}")
