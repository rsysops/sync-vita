#!/usr/bin/env python3
"""Runs the **auto** tests of docs/TESTING.md on the Vita, in order, through
src/linux/vitactl.py, and writes what it measured to DEST/report.md.

  testing/run-auto.py [--quick] [--only B1,C4] [--dest DIR] [--no-wait]
                      [--stop-cast] [--list]

  --quick      the quick pass (docs/TESTING.md, "Quick pass")
  --only IDS   these tests only, comma-separated (W2 needs the Vita on Wi-Fi
               and paired with this PC, or it is skipped)
  --dest DIR   where shots, recordings and report.md go
               (default /tmp/sync-vita-tests-DATE-TIME)
  --no-wait    don't wait for VitaSync Cast: the C tests are skipped if it
               isn't reading within 10 s
  --stop-cast  stop a cast that is already running (otherwise the C tests
               are skipped, or the terminal asks)
  --list       list the tests and stop

Safety: nothing on the Vita is deleted or replaced. The F tests write only
under a new ux0:data/VitaSync-test/<run>/; at the end the runner prints the
commands that would remove it, and runs each only after a [y/N] in the
terminal (without a terminal it only prints them). During the C input
tests, the Vita's X devices are floated (detached from the desktop), so the
test clicks and keys don't land on the PC's desktop; they are put back at
the end, even after Ctrl+C. Under Wayland that isn't possible: C5, C6, C7
and C28 are skipped.

The run stops when the Vita leaves USB or its heartbeat stops; a failed test
doesn't stop it. Needs the plugin's udev rule, ffmpeg, xinput, pactl.
"""
import atexit
import datetime
import glob
import json
import os
import re
import signal
import subprocess
import sys
import tempfile
import time

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.dirname(HERE)
VITACTL_PY = os.path.join(ROOT, "src", "linux", "vitactl.py")
sys.path.insert(0, os.path.dirname(VITACTL_PY))
sys.path.insert(0, HERE)
import vitactl          # noqa: E402  (parsers and state files only)
import av_offset        # noqa: E402
import hid_events       # noqa: E402
import js_events        # noqa: E402

PASS, FAIL, SKIP, LOOK = "pass", "FAIL", "skipped", "look"
TESTS = []


def test(tid, title, quick=False, app=False, full=False, floats=False):
    """Registers a test. app: needs VitaSync Cast reading a cast; full: only
    in a whole run (long), never with --quick. floats: sends the PC clicks or
    keys, so it needs Floated."""
    def deco(fn):
        TESTS.append({"id": tid, "title": title, "fn": fn, "quick": quick, "app": app,
                      "full": full, "floats": floats})
        return fn
    return deco


class Stop(Exception):
    """The Vita is gone: end the run."""


# ---- running vitactl ----

def vc(*args, timeout=90):
    """vitactl.py ARGS; (return code, stdout + stderr)."""
    r = subprocess.run([sys.executable, VITACTL_PY, *map(str, args)], capture_output=True,
                       text=True, timeout=timeout, stdin=subprocess.DEVNULL)
    return r.returncode, (r.stdout + r.stderr).strip()


def vc_ok(*args, timeout=90):
    rc, out = vc(*args, timeout=timeout)
    if rc:
        raise RuntimeError(f"vitactl {' '.join(map(str, args))}: {out.splitlines()[-1:] or rc}")
    return out


def vc_bg(*args):
    """vitactl.py ARGS in the background (an input lasting a while)."""
    return subprocess.Popen([sys.executable, VITACTL_PY, *map(str, args)],
                            stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL,
                            stdin=subprocess.DEVNULL)


def vita_present():
    for d in glob.glob("/sys/bus/usb/devices/*"):
        try:
            with open(d + "/idVendor") as v, open(d + "/idProduct") as p:
                if v.read().strip() == "054c" and p.read().strip() == "1337":
                    return True
        except OSError:
            pass
    return False


def status():
    return vc("status", timeout=30)[1]


def build_of(text):
    m = re.search(r"plugin: build (\d+)", text)
    return int(m.group(1)) if m else None


def check_alive():
    if not vita_present():
        raise Stop("the Vita is gone from USB (no 054c:1337)")
    if build_of(status()) is None:
        raise Stop("no heartbeat from the plugin")


def cast_state():
    try:
        with open(vitactl.state_file("cast.json")) as f:
            st = json.load(f)
        return st if time.time() - st["time"] < 3 else None
    except (OSError, ValueError, KeyError):
        return None


def watch_running(audio=None):
    rc, out = vc("watch", "status")
    if not out.startswith("running") or "no recent frame" in out:     # not "not running"
        return False
    return audio is None or (("with sound" in out) == audio)


def ensure_watch(ctx, audio=False):
    if watch_running(audio):
        return
    vc("watch", "stop")
    vc_ok(*(["watch", "start", "--audio"] if audio else ["watch", "start"]), timeout=60)
    ctx["started_watch"] = True
    end = time.time() + 20      # the first frames
    while time.time() < end and not watch_running(audio):
        time.sleep(0.5)
    time.sleep(0.5)


def shot(ctx, name):
    path = os.path.join(ctx["dest"], f"{len(ctx['shots']) + 1:02d}-{name}.png")
    vc_ok("shot", path)
    ctx["shots"].append(path)
    return path


def png_size(path):
    with open(path, "rb") as f:
        head = f.read(24)
    return int.from_bytes(head[16:20], "big"), int.from_bytes(head[20:24], "big")


def mean_rgb(path):
    raw = subprocess.run(["ffmpeg", "-v", "error", "-i", path, "-vf", "scale=1:1",
                          "-f", "rawvideo", "-pix_fmt", "rgb24", "-"], capture_output=True).stdout
    return tuple(raw[:3]) if len(raw) >= 3 else None


def record(ctx, name, seconds, during=None):
    """Records SECONDS of the Vita (watch must run) while DURING (a list of
    vitactl command lists) runs; returns (file, analyze's text)."""
    path = os.path.join(ctx["dest"], name + ".mkv")
    rec = subprocess.Popen([sys.executable, VITACTL_PY, "record", str(seconds), path],
                           stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
    time.sleep(0.3)
    for args in during or []:
        if args[0] == "wait":
            time.sleep(args[1])
        else:
            vc(*args)
    rec.wait(timeout=seconds + 60)
    return path, vc("analyze", path, timeout=300)[1]


def frames_per_s(analysis):
    m = re.search(r"stream: ([\d.]+) frames/s", analysis)
    return float(m.group(1)) if m else 0.0


def pictures_per_s(analysis):
    m = re.search(r"picture: \d+ different pictures, ([\d.]+)/s", analysis)
    return float(m.group(1)) if m else 0.0


# ---- the Vita's X devices, floated during the input tests ----

def x_devices():
    """(id, pointer or keyboard) of the Vita's X devices. None under Wayland,
    where X doesn't have them: xinput can't keep them off the desktop."""
    try:
        out = subprocess.run(["xinput", "list", "--short"], capture_output=True, text=True).stdout
    except OSError:
        return []
    return re.findall(r"SONY PSVita.*?id=(\d+)\s+\[slave +(pointer|keyboard)", out)


class Floated:
    """Detaches the Vita's X pointers and keyboard from the desktop."""

    def __enter__(self):
        self.devs = x_devices()
        if not self.devs:
            raise RuntimeError("the Vita's X devices can't be detached from the desktop")
        for dev, _ in self.devs:
            subprocess.run(["xinput", "float", dev])
        atexit.register(self.restore)
        return self

    def restore(self):
        for dev, kind in self.devs:
            master = subprocess.run(["xinput", "list", "--id-only", f"Virtual core {kind}"],
                                    capture_output=True, text=True).stdout.strip()
            subprocess.run(["xinput", "reattach", dev, master])
        self.devs = []

    def __exit__(self, *exc):
        self.restore()


# ---- B: start-up ----

@test("B1", "The plugin takes USB", quick=True)
def t_b1(ctx):
    st = status()
    build = build_of(st)
    found = [l for l in st.splitlines() if l.startswith(("hidraw:", "video:"))]
    ok = vita_present() and build and all("not found" not in l for l in found)
    return (PASS if ok else FAIL), f"build {build}; " + "; ".join(found)


@test("B2", "The PC's input devices", quick=True)
def t_b2(ctx):
    with open("/proc/bus/input/devices") as f:
        names = re.findall(r'N: Name="(SONY PSVita[^"]*)"', f.read())
    want = {"SONY PSVita Touchscreen", "SONY PSVita Mouse", "SONY PSVita Keyboard"}
    absolute = vitactl.cast_pointer_ids()
    ok = want <= set(names) and names.count("SONY PSVita") == 2 and len(absolute) == 2
    return (PASS if ok else FAIL), (f"{', '.join(names)}; absolute pointers in X: "
                                    f"{', '.join(absolute) or 'none'}")


@test("B4", "The plugin's version", quick=True)
def t_b4(ctx):
    out = vc_ok("version", timeout=30)
    mine = re.search(r"^vitactl +(\S+)", out, re.M)
    plugin = re.search(r"^plugin +(\S+) \(build (\d+)\)", out, re.M)
    build = build_of(status())
    # A test flavour's suffix (+boot, +probe) aside, as vitactl.py itself.
    ok = (mine and plugin and vitactl.same_release(plugin.group(1), mine.group(1))
          and int(plugin.group(2)) == build and "warning:" not in out)
    return (PASS if ok else FAIL), "; ".join(out.splitlines())


# ---- V: video ----

@test("V1", "The Vita's screen on the PC", quick=True)
def t_v1(ctx):
    ensure_watch(ctx)
    out = vc("watch", "status")[1]
    m = re.search(r"last frame ([\d.]+) s ago", out)
    path = shot(ctx, "v1-screen")
    size = png_size(path)
    ok = m and float(m.group(1)) < 1 and size == (960, 544)
    return (LOOK if ok else FAIL), (f"frame {m.group(1) if m else '?'} s old, shot {size[0]}x"
                                    f"{size[1]}: look at {os.path.basename(path)}")


@test("V2", "Video sizes and frame rates")
def t_v2(ctx):
    rates = {}
    for size, least in (("480x272", 55), ("960x544", 55)):
        vc("watch", "stop")
        vc_ok("watch", "start", "--size", size, timeout=60)
        end = time.time() + 20
        while time.time() < end and not watch_running():
            time.sleep(0.5)
        time.sleep(1)
        _, text = record(ctx, f"v2-{size}", 4)
        rates[size] = (frames_per_s(text), least)
    vc("watch", "stop")
    ensure_watch(ctx)
    ok = all(r >= least for r, least in rates.values())
    return (PASS if ok else FAIL), ", ".join(f"{s}: {r:.1f} frames/s (at least {least})"
                                            for s, (r, least) in rates.items())


@test("V3", "Input right after watch stop")
def t_v3(ctx):
    vc("watch", "stop")
    time.sleep(1.5)
    p = vc_bg("hold", "L", "1500")
    time.sleep(0.8)
    st = status()
    p.wait()
    ensure_watch(ctx)
    m = re.search(r"console sees: ([^;]*)", st)
    seen = m.group(1) if m else "?"
    return (PASS if "L" in seen.split() else FAIL), f"console sees: {seen}"


@test("V5", "Control requests back to back", full=True)
def t_v5(ctx):
    vc("watch", "stop")
    time.sleep(1.5)
    notes = []
    for args in (*[("--stats", "--input", "--count", "10000")] * 3,
                 ("--reports", "--count", "30000"), ("--start", "--count", "10")):
        r = subprocess.run([sys.executable, os.path.join(HERE, "probe_stress.py"), *args],
                           capture_output=True, text=True, timeout=300, stdin=subprocess.DEVNULL)
        out = (r.stdout + r.stderr).strip()
        if r.returncode:
            m = re.search(r"^(FAILED|probe_stress:).*", out, re.M)
            return FAIL, f"{' '.join(args)}: {m.group(0) if m else out[-200:]}"
        m = re.search(r"^(\d+ \w+) passed(?:.*slowest ([\d.]+ ms))?", out, re.M)
        notes.append(m.group(1) + (f" (slowest {m.group(2)})" if m.group(2) else ""))
    ensure_watch(ctx)
    return PASS, ", ".join(notes)


# ---- A: the Vita's sound ----

@test("A1", "The Vita's sound in watch, record and analyze")
def t_a1(ctx):
    ensure_watch(ctx, audio=True)
    _, text = record(ctx, "a1-sound", 5, [["wait", 0.8], ["press", "VOLUP"], ["wait", 1.2],
                                          ["press", "VOLDOWN"]])
    sound = next((l for l in text.splitlines() if l.startswith("sound:")), "no sound section")
    ok = "with sound" in vc("watch", "status")[1] and sound.startswith("sound:") \
        and "none decoded" not in sound
    silent = "silent all along" in text
    vc("watch", "stop")
    ensure_watch(ctx)
    return (PASS if ok else FAIL), sound + (" (silent all along: normal if nothing played)"
                                            if silent else "")


# ---- I: input from the PC ----

@test("I1", "Swipes and the volume bar")
def t_i1(ctx):
    ensure_watch(ctx)
    vc_ok("swipe", "480", "450", "480", "100")
    a = shot(ctx, "i1-next-page")
    vc_ok("swipe", "480", "100", "480", "450")
    b = shot(ctx, "i1-back")
    vc_ok("press", "VOLUP")
    c = shot(ctx, "i1-volume")
    vc_ok("press", "VOLDOWN")
    return LOOK, f"look at {', '.join(os.path.basename(x) for x in (a, b, c))}: page, page back, volume bar"


def sticks_seen(text):
    """(left X, left Y, right X, right Y), emulation on, from a `status`."""
    m = re.search(r"sticks L (\d+),(\d+) R (\d+),(\d+) \(stick emulation (\w+)\)", text)
    return (tuple(int(v) for v in m.groups()[:4]), m.group(5) == "on") if m else (None, None)


def near(a, b, within):
    return bool(a and b) and all(abs(x - y) <= within for x, y in zip(a, b))


@test("I2", "Buttons held, sticks left alone", quick=True)
def t_i2(ctx):
    rest, _ = sticks_seen(status())    # may be off centre
    p = vc_bg("hold", "L", "1500")
    time.sleep(0.8)
    during = status()
    p.wait()
    time.sleep(0.3)
    after = status()
    seen = re.search(r"console sees: ([^;]*); sticks L (\d+),(\d+) R (\d+),(\d+)", during)
    held = re.search(r"held by vitactl: ([^;]*); front touch (\w+), rear touch (\w+)", after)
    ok = (seen and "L" in seen.group(1).split()
          and near(sticks_seen(during)[0], rest, 12)
          and held and held.group(1) == "none" and held.groups()[1:] == ("up", "up"))
    return (PASS if ok else FAIL), (f"sticks before: {rest}; during: "
                                    f"{seen.group(0) if seen else '?'}; after: "
                                    f"{held.group(0) if held else '?'}")


@test("I3", "Front and rear touch")
def t_i3(ctx):
    res = []
    for port, args in (("front", ["touch", "480", "272", "1500"]),
                       ("rear", ["touch", "--rear", "480", "272", "1500"])):
        p = vc_bg(*args)
        time.sleep(0.8)
        st = status()
        p.wait()
        down = re.search(rf"{port} touch (\w+)", st)
        reads = re.search(rf"{port} (\d+)", st.split("touch reads patched")[-1])
        res.append((port, down.group(1) if down else "?", int(reads.group(1)) if reads else 0))
    ok = all(d == "down" and n > 0 for _, d, n in res)
    return (PASS if ok else FAIL), "; ".join(f"{p} touch {d}, {n} reads patched" for p, d, n in res)


@test("I5", "Input over EP0 (SET_REPORT)")
def t_i5(ctx):
    def received(text):
        m = re.search(r"(\d+) reports received", text)
        return int(m.group(1)) if m else -1

    def ep0_bg(*args):
        return subprocess.Popen([sys.executable, os.path.join(HERE, "ep0_input.py"), *args],
                                stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL,
                                stdin=subprocess.DEVNULL)

    before = received(status())
    p = ep0_bg("button", "L", "1500")
    time.sleep(0.8)
    during = status()
    p.wait()
    seen = re.search(r"console sees: ([^;]*)", during)
    p = ep0_bg("touch", "480", "272", "1500")
    time.sleep(0.8)
    st = status()
    p.wait()
    time.sleep(0.3)
    after = status()
    down = re.search(r"front touch (\w+)", st)
    reads = re.search(r"front (\d+)", st.split("touch reads patched")[-1])
    held = re.search(r"held by vitactl: ([^;]*); front touch (\w+), rear touch (\w+)", after)
    n_reads = int(reads.group(1)) if reads else 0
    ok = (seen and "L" in seen.group(1).split()
          and down and down.group(1) == "down" and n_reads > 0
          # The plugin's count stops at 65535, which V5 reaches.
          and (received(after) > before or before == 65535)
          and held and held.group(1) == "none" and held.groups()[1:] == ("up", "up"))
    return (PASS if ok else FAIL), (
        f"L: {seen.group(0) if seen else '?'}; front touch {down.group(1) if down else '?'}, "
        f"{n_reads} reads patched; reports {before} -> {received(after)}; after: "
        f"{held.group(0) if held else '?'}")


@test("I6", "status sees the sticks")
def t_i6(ctx):
    rest, _ = sticks_seen(status())
    if not rest:
        return FAIL, "no stick values in status"
    ok, res = True, [f"before {rest}"]
    for stick, x, y in (("L", 255, 0), ("R", 0, 255)):
        p = vc_bg("stick", stick, x, y, "1500")
        time.sleep(0.8)
        seen, on = sticks_seen(status())
        p.wait()
        time.sleep(0.8)    # a heartbeat from after the release
        after, still = sticks_seen(status())
        moved, other = (slice(0, 2), slice(2, 4)) if stick == "L" else (slice(2, 4), slice(0, 2))
        # The firmware adds the injected stick to the real one, seldom at
        # 128 at rest. The other one counted twice would be a failure.
        want = [min(255, max(0, v + r - 128)) for v, r in zip((x, y), rest[moved])]
        ok = (ok and seen and on and near(seen[moved], want, 3)
              and near(seen[other], rest[other], 3)
              and near(after, rest, 3) and not still)
        res.append(f"stick {stick} {x} {y}: {seen}, emulation {'on' if on else 'off'}; after {after}")
    return (PASS if ok else FAIL), "; ".join(res)


# ---- F: files over USB ----

def remote_dir(ctx):
    base = "ux0:data/VitaSync-test"
    if vc("stat", base)[0]:
        vc_ok("mkdir", base)
        ctx["cleanup"].append(["rmdir", base])
    path = f"{base}/{ctx['run_id']}"
    if not ctx.get("remote_made"):
        vc_ok("mkdir", path)
        ctx["remote_made"] = True
        ctx["cleanup"].append(["rmdir", path])
    return path


@test("F1", "Push, stat, pull", quick=True)
def t_f1(ctx):
    d = remote_dir(ctx)
    local = os.path.join(HERE, "usb-test.txt")
    push = vc_ok("push", local, d + "/")
    ctx["cleanup"].append(["rm", d + "/usb-test.txt"])
    st = vc_ok("stat", d + "/usb-test.txt")
    back = os.path.join(ctx["dest"], "f1-usb-test.txt")
    vc_ok("pull", d + "/usb-test.txt", back)
    same = open(local, "rb").read() == open(back, "rb").read()
    ok = "175 bytes" in push and "175 bytes" in st and same
    return (PASS if ok else FAIL), f"{st}; pulled back {'identical' if same else 'DIFFERENT'}"


@test("F2", "mkdir, mv, ls")
def t_f2(ctx):
    d = remote_dir(ctx)
    vc_ok("mkdir", d + "/sub")
    ctx["cleanup"].append(["rmdir", d + "/sub"])
    vc_ok("push", os.path.join(HERE, "usb-test.txt"), d + "/sub/a.txt")
    vc_ok("mv", d + "/sub/a.txt", d + "/sub/b.txt")
    ctx["cleanup"].append(["rm", d + "/sub/b.txt"])
    listing = vc_ok("ls", d + "/sub")
    ok = "b.txt" in listing and "a.txt" not in listing
    return (PASS if ok else FAIL), "ls after mv: " + " ".join(listing.split()[-1:])


@test("F3", "Folders with -r")
def t_f3(ctx):
    d = remote_dir(ctx)
    src = os.path.join(ctx["dest"], "f3-folder")
    os.makedirs(os.path.join(src, "inner"), exist_ok=True)
    files = {"one.txt": b"one\n", "inner/two.bin": os.urandom(70000), "inner/three.txt": b"3\n"}
    for name, data in files.items():
        with open(os.path.join(src, name), "wb") as f:
            f.write(data)
    vc_ok("push", "-r", src, d + "/", timeout=120)
    for name in files:
        ctx["cleanup"].append(["rm", f"{d}/f3-folder/{name}"])
    ctx["cleanup"].append(["rmdir", f"{d}/f3-folder/inner"])
    ctx["cleanup"].append(["rmdir", f"{d}/f3-folder"])
    back = os.path.join(ctx["dest"], "f3-back")
    vc_ok("pull", "-r", f"{d}/f3-folder", back, timeout=120)
    same = all(open(os.path.join(back, n), "rb").read() == data for n, data in files.items()
               if os.path.exists(os.path.join(back, n)))
    present = all(os.path.exists(os.path.join(back, n)) for n in files)
    return (PASS if same and present else FAIL), f"{len(files)} files and a folder there and back, " + \
        ("identical" if same and present else "DIFFERENT or missing")


@test("F4", "What is refused")
def t_f4(ctx):
    d = remote_dir(ctx)
    rc_part, out_part = vc("ls", "vs0:")
    if not vc("stat", d + "/usb-test.txt")[0]:
        target = d + "/usb-test.txt"
    else:
        vc_ok("push", os.path.join(HERE, "usb-test.txt"), d + "/f4.txt")
        ctx["cleanup"].append(["rm", d + "/f4.txt"])
        target = d + "/f4.txt"
    rc_over, out_over = vc("push", os.path.join(HERE, "ftp-test.txt"), target)
    ok = rc_part != 0 and rc_over != 0
    return (PASS if ok else FAIL), (f"ls vs0: {out_part.splitlines()[-1] if out_part else rc_part}; "
                                    f"replacing without --yes: {out_over.splitlines()[-1] if out_over else rc_over}")


@test("F5", "Speed")
def t_f5(ctx):
    d = remote_dir(ctx)
    local = os.path.join(ctx["dest"], "f5-8MiB.bin")
    with open(local, "wb") as f:
        f.write(os.urandom(8 << 20))
    push = vc_ok("push", local, d + "/", timeout=120)
    ctx["cleanup"].append(["rm", d + "/f5-8MiB.bin"])
    back = local + ".back"
    pull = vc_ok("pull", d + "/f5-8MiB.bin", back, timeout=120)
    rate = lambda s: float(re.search(r"\(([\d.]+) MB/s\)", s).group(1))
    same = open(local, "rb").read() == open(back, "rb").read()
    up, down = rate(push), rate(pull)
    os.remove(local)
    os.remove(back)
    ok = same and up >= 5 and down >= 5
    return (PASS if ok else FAIL), f"push {up} MB/s, pull {down} MB/s, {'identical' if same else 'DIFFERENT'}"


def interrupted(*args, after):
    """vitactl.py ARGS in the background, Ctrl+C after `after` seconds."""
    p = vc_bg(*args)
    time.sleep(after)
    p.send_signal(signal.SIGINT)
    p.wait(timeout=30)


@test("F6", "Interrupted copies resume")
def t_f6(ctx):
    d = remote_dir(ctx)
    local = os.path.join(ctx["dest"], "f6-32MiB.bin")
    with open(local, "wb") as f:
        f.write(os.urandom(32 << 20))
    remote, back = d + "/f6-32MiB.bin", local + ".back"
    # About 3 s up and 2 s down: stopped halfway.
    interrupted("push", local, d + "/", after=1.5)
    rc, st = vc("stat", remote + ".vstmp")
    kept_up = re.search(r"(\d+) bytes", st).group(1) if rc == 0 else "none"
    push = vc_ok("push", local, d + "/", timeout=120)
    ctx["cleanup"].append(["rm", remote])
    if vc("stat", remote + ".vstmp")[0] == 0:
        ctx["cleanup"].append(["rm", remote + ".vstmp"])
    interrupted("pull", remote, back, after=1.0)
    kept_down = os.path.getsize(back + ".vstmp") if os.path.exists(back + ".vstmp") else "none"
    pull = vc_ok("pull", remote, back, timeout=120)
    same = os.path.exists(back) and open(local, "rb").read() == open(back, "rb").read()
    left = os.path.exists(back + ".vstmp")
    for f in (local, back):
        if os.path.exists(f):
            os.remove(f)
    resumed = lambda s: (re.search(r"resumed at ([\d.]+ MiB)", s) or [None, "no"])[1]
    up, down = resumed(push), resumed(pull)
    ok = up != "no" and down != "no" and same and not left
    return (PASS if ok else FAIL), (f"push: partial {kept_up} bytes, resumed at {up}; pull: partial "
                                    f"{kept_down} bytes, resumed at {down}; "
                                    f"{'identical' if same else 'DIFFERENT'}")


# ---- C: cast ----

def start_cast(ctx, *args):
    """cast start ARGS (the default map: an empty file), then waits for the
    app to read again."""
    vc("cast", "stop")
    vc_ok("cast", "start", *args, timeout=60)
    ctx["started_cast"] = True
    return wait_app(20)


def wait_app(seconds):
    end = time.time() + seconds
    while time.time() < end:
        st = cast_state()
        if st and st.get("app"):
            return st
        time.sleep(0.5)
    return None


@test("C1", "The link to the Vita", quick=True, app=True)
def t_c1(ctx):
    vc("cast", "stop")
    out = vc_ok("cast", "--bench", "5", timeout=60)
    m = re.search(r"= ([\d.]+) MB/s", out)
    start_cast(ctx, "--test", "--map", ctx["default_map"])
    rate = float(m.group(1)) if m else 0
    return (PASS if rate >= 10 else FAIL), f"{rate} MB/s; " + (out.splitlines()[-1] if out else "")


# The app's counters move by about 30 pictures, twice a second: over 5 s, the
# rate read from them can be 6 off.
SHOWN_S = 20


@test("C2", "The test pattern on the Vita", quick=True, app=True)
def t_c2(ctx):
    ensure_watch(ctx)
    a = cast_state()
    time.sleep(SHOWN_S)
    b = cast_state()
    if not a or not b:
        return FAIL, "no cast counters"
    dt = b["time"] - a["time"]
    sa, sb = a["app_stats"], b["app_stats"]
    shown = (sb["shown"] - sa["shown"]) / dt
    full = b["dropped_full"] - a["dropped_full"]
    under = sb["audio_underruns"] - sa["audio_underruns"]
    _, text = record(ctx, "c2-pattern", 5)
    pics = pictures_per_s(text)
    ok = b["app"] and shown >= 55 and full == 0 and sb["errors"] == 0 and under == 0 and pics >= 40
    return (PASS if ok else FAIL), (f"{shown:.1f} pictures shown/s, {full} dropped (queue full), "
                                    f"{sb['errors']} decode errors, {under} underruns, sound buffer "
                                    f"{sb['audio_level_ms']} ms; recorded: {pics:.1f} different "
                                    "pictures/s")


@test("C3", "Stop and start", app=True)
def t_c3(ctx):
    ensure_watch(ctx)
    vc_ok("cast", "stop")
    time.sleep(3)
    idle = mean_rgb(shot(ctx, "c3-stopped"))
    st = start_cast(ctx, "--test", "--map", ctx["default_map"])
    time.sleep(2)
    back = mean_rgb(shot(ctx, "c3-again"))
    # The app's idle screen: text and spinner on a dark blue gradient.
    is_blue = idle and max(idle) < 90 and idle[2] > idle[1] + 15 and idle[2] > idle[0] + 30
    ok = is_blue and st and back and max(abs(a - b) for a, b in zip(back, idle)) > 20
    return (PASS if ok else FAIL), f"stopped: mean colour {idle} (dark blue expected); started again: " \
        f"app {'reading' if st else 'NOT reading'}, mean colour {back}"


C4_PAD = [("CROSS", 0), ("CIRCLE", 1), ("TRIANGLE", 3), ("SQUARE", 4), ("L", 6), ("R", 7),
          ("SELECT", 10), ("START", 11)]
C4_REAR = [("200 100", 8), ("760 100", 9), ("200 450", 13), ("760 450", 14)]


@test("C4", "The gamepad", quick=True, app=True)
def t_c4(ctx):
    return pad_check()


def pad_check(wifi=False):
    """Every button, rear corner, D-pad and stick of the Vita, pressed by
    vitactl and read on the PC's gamepad (the Wi-Fi cast's with wifi)."""
    with js_events.Capture(wifi=wifi) as js:
        for button, _ in C4_PAD:
            vc_ok("press", button)
            time.sleep(0.15)
        for pos, _ in C4_REAR:
            vc_ok("touch", "--rear", *pos.split(), "200")
            time.sleep(0.15)
        vc_ok("press", "UP")
        vc_ok("stick", "L", "255", "0", "300")
        vc_ok("stick", "R", "0", "255", "300")
    want = [n for _, n in C4_PAD + C4_REAR]
    missing = [n for n in want if n not in js.presses]
    extra = sorted(set(js.presses) - set(want))
    ax = js.axes
    sticks = (ax.get(0, (0, 0))[1] >= 32000 and ax.get(1, (0, 0))[0] <= -32000
              and ax.get(2, (0, 0))[0] <= -32000 and ax.get(3, (0, 0))[1] >= 32000)
    hat = ax.get(5, (0, 0))[0] <= -32000
    ok = not missing and not extra and sticks and hat
    return (PASS if ok else FAIL), (f"buttons {sorted(set(js.presses))} (missing {missing or 'none'}, "
                                    f"extra {extra or 'none'}); sticks to both ends: {sticks}; "
                                    f"D-pad up on the hat: {hat}")


def near(a, b, tol=6):
    return abs(a[0] - b[0]) <= tol and abs(a[1] - b[1]) <= tol


@test("C5", "Tap and drag on the touchscreen", app=True, floats=True)
def t_c5(ctx):
    with Floated(), hid_events.Capture() as cap:
        vc_ok("touch", "480", "272", "100")
        time.sleep(0.8)
        tap = len(cap.reports)
        vc_ok("swipe", "100", "100", "600", "400", "400")
        time.sleep(0.8)
    touches = [hid_events.touch(d) for _, i, d in cap.reports if i == hid_events.TOUCH]
    first = touches[:2]
    tap_ok = (len(first) == 2 and first[0][0] == 1 and first[1][0] == 0
              and near(first[0][1:], (960, 544)) and first[1][1:] == first[0][1:])
    drag = [hid_events.touch(d) for _, i, d in cap.reports[tap:] if i == hid_events.TOUCH]
    down = [t for t in drag if t[0] == 1]
    drag_ok = (len(down) >= 5 and drag and drag[-1][0] == 0 and drag[-1][1:] == down[-1][1:]
               and near(down[0][1:], (200, 200), 40) and near(down[-1][1:], (1200, 800), 40))
    clicks = [d for _, i, d in cap.reports
              if (i == hid_events.POINTER and hid_events.pointer(d)[0])
              or (i == hid_events.MOUSE and hid_events.mouse(d)[0])]
    ok = tap_ok and drag_ok and not clicks
    return (PASS if ok else FAIL), (f"tap: {first}; drag: {len(down)} reports down from "
                                    f"{down[0][1:] if down else '?'} to {down[-1][1:] if down else '?'}, "
                                    f"released at {drag[-1][1:] if drag else '?'}; no mouse click: "
                                    f"{not clicks}")


@test("C6", "Long press: a right-click under the finger", quick=True, app=True, floats=True)
def t_c6(ctx):
    with Floated(), hid_events.Capture() as cap:
        vc_ok("touch", "300", "200", "800")
        time.sleep(0.5)
    ptr = [hid_events.pointer(d) for _, i, d in cap.reports if i == hid_events.POINTER]
    touch_down = [d for _, i, d in cap.reports if i == hid_events.TOUCH and d[1]]
    press = [p for p in ptr if p[0] & 2]
    ok = (press and near(press[0][1:3], (600, 400)) and ptr[-1][0] == 0 and not touch_down)
    return (PASS if ok else FAIL), (f"pointer reports {ptr}; touchscreen down: "
                                    f"{len(touch_down)} (0 expected)")


C7_MAP = """# test C7 (testing/run-auto.py)
[default]
START = KEY_ESC
SELECT = KEY_LEFTCTRL+KEY_A
R = MOUSE_RIGHT
REAR_UL = none
RSTICK = MOUSE
LSTICK = SCROLL
"""


@test("C7", "A map: keys, mouse, nothing, sticks as mouse", app=True, floats=True)
def t_c7(ctx):
    path = os.path.join(ctx["dest"], "c7-map.conf")
    with open(path, "w") as f:
        f.write(C7_MAP)
    vc_ok("cast", "map", path)
    with Floated(), hid_events.Capture() as cap:
        marks = []
        for args in (["press", "START"], ["press", "SELECT"], ["press", "R"],
                     ["touch", "--rear", "200", "100", "200"], ["stick", "R", "255", "128", "500"],
                     ["stick", "L", "128", "0", "500"], ["stick", "L", "255", "128", "500"]):
            marks.append(len(cap.reports))
            vc_ok(*args)
            time.sleep(0.3)
        marks.append(len(cap.reports))
    part = lambda k, rid: [d for _, i, d in cap.reports[marks[k]:marks[k + 1]] if i == rid]
    esc = any(0x29 in hid_events.keyboard(d)[1] for d in part(0, hid_events.KEYBOARD))
    ctrl_a = any(hid_events.keyboard(d) == (1, [4]) for d in part(1, hid_events.KEYBOARD))
    rclick = any(hid_events.mouse(d)[0] & 2 for d in part(2, hid_events.MOUSE))
    rear_off = not any(hid_events.pad(d)[0] & 0x100 for d in part(3, hid_events.PAD))
    dx = sum(hid_events.mouse(d)[1] for d in part(4, hid_events.MOUSE))
    wheels = [hid_events.mouse(d)[3] for d in part(5, hid_events.MOUSE)]
    wheel = sum(wheels)
    # The PC set the resolution multiplier: the wheel comes in 1/120 notch,
    # so half a second at full tilt (STICK_SPEED 20: 15 notches/s) is
    # hundreds of units; in whole notches it would be about 7.
    fine = wheel >= 240 and any(w % 120 for w in wheels)
    pan = sum(hid_events.mouse(d)[4] for d in part(6, hid_events.MOUSE))
    ok = (esc and ctrl_a and rclick and rear_off and dx > 50 and wheel > 0 and fine
          and pan >= 240)
    return (PASS if ok else FAIL), (f"START = Esc: {esc}; SELECT = Ctrl+A: {ctrl_a}; R = right "
                                    f"click: {rclick}; rear corner off: {rear_off}; right stick "
                                    f"moved the mouse {dx} px; left stick up: wheel {wheel:+d} "
                                    f"(1/120 notch: {fine}, {len(wheels)} reports); left stick "
                                    f"right: horizontal wheel {pan:+d}")


@test("C8", "Changing the map live; a bad line refused", app=True)
def t_c8(ctx):
    vc_ok("cast", "map", ctx["default_map"])
    with hid_events.Capture() as cap:
        vc_ok("touch", "--rear", "200", "100", "200")
        time.sleep(0.3)
    back = any(hid_events.pad(d)[0] & 0x100 for _, i, d in cap.reports if i == hid_events.PAD)
    bad = os.path.join(ctx["dest"], "c8-bad.conf")
    with open(bad, "w") as f:
        f.write("[default]\nSTART = KEY_ESCAPE\n")
    rc, out = vc("cast", "map", bad)
    refused = rc != 0 and ":2:" in out
    show = vc("cast", "map", "--show")[1].splitlines()[0]
    ok = back and refused and os.path.basename(ctx["default_map"]) in show
    return (PASS if ok else FAIL), (f"rear corner a gamepad button again: {back}; bad line: "
                                    f"{out.splitlines()[-1] if out else rc}; --show: {show}")


C30_MAP = """# test C30 (testing/run-auto.py)
[default]
FRONT_UL = TL2
FRONT_LR = KEY_F9
"""


@test("C30", "The front screen's corner zones", app=True, floats=True)
def t_c30(ctx):
    path = os.path.join(ctx["dest"], "c30-map.conf")
    with open(path, "w") as f:
        f.write(C30_MAP)
    at = lambda *pts, s=0.3: (vitactl.report(
        fingers={vitactl.FRONT: [vitactl.to_panel(vitactl.FRONT, *p) for p in pts]}), s)
    corner, middle = (60, 60), (480, 272)
    steps = (
        ("corner", lambda: vc_ok("touch", "60", "60", "300")),
        ("slide out", lambda: vc_ok("swipe", "60", "60", "480", "272", "400")),
        ("corner and middle", lambda: vitactl.send([at(corner), at(corner, middle), at(corner)])),
        ("middle", lambda: vc_ok("touch", "480", "272", "100")),
        ("drag into it", lambda: vc_ok("swipe", "480", "272", "60", "60", "400")),
        ("key corner", lambda: vc_ok("touch", "900", "500", "300")),
        ("corner left alone", lambda: vc_ok("touch", "900", "60", "100")),
    )
    # For each step: TL2 presses, F9 presses, where the touchscreen went down.
    want = {"corner": (1, 0, []), "slide out": (1, 0, []),
            "corner and middle": (1, 0, [(960, 544)]), "middle": (0, 0, [(960, 544)]),
            "drag into it": (0, 0, [(960, 544)]), "key corner": (0, 1, []),
            "corner left alone": (0, 0, [(1800, 120)]), "no zones": (0, 0, [(120, 120)])}

    def presses(states):
        return sum(1 for a, b in zip([False] + states, states) if b and not a)

    def what(reports):
        pads = [bool(hid_events.pad(d)[0] & 0x100) for _, i, d in reports if i == hid_events.PAD]
        keys = [0x42 in hid_events.keyboard(d)[1] for _, i, d in reports
                if i == hid_events.KEYBOARD]
        downs, was = [], 0
        for tip, x, y in (hid_events.touch(d) for _, i, d in reports if i == hid_events.TOUCH):
            if tip and not was:
                downs.append((x, y))
            was = tip
        stuck = (pads and pads[-1]) or (keys and keys[-1]) or was
        return presses(pads), presses(keys), downs, bool(stuck)

    got = {}
    vc_ok("cast", "map", path)
    time.sleep(0.5)
    try:
        with Floated(), hid_events.Capture() as cap:
            def step(name, do):
                mark = len(cap.reports)
                do()
                time.sleep(0.5)
                got[name] = what(cap.reports[mark:])
            for name, do in steps:
                step(name, do)
            vc_ok("cast", "map", ctx["default_map"])
            time.sleep(0.5)
            step("no zones", lambda: vc_ok("touch", "60", "60", "100"))
    finally:
        vc("cast", "map", ctx["default_map"])
    bad = [k for k, (tl2, f9, downs) in want.items()
           if got[k][:2] != (tl2, f9) or got[k][3] or len(got[k][2]) != len(downs)
           or not all(near(a, b, 40) for a, b in zip(got[k][2], downs))]
    return (FAIL if bad else PASS), "; ".join(
        f"{k}: TL2 {t}, F9 {f}, touch {d or 'none'}" + (", STUCK" if s else "")
        + (" (WRONG)" if k in bad else "") for k, (t, f, d, s) in got.items())


# The app's menu, as draw.c makes it (M_*), without a note under the rows.
MENU_SHOWN = 6          # profiles on screen at once


def menu_top(profiles, size_row):
    """The panel's top on the Vita's screen."""
    return (544 - (74 + 32 * min(profiles, MENU_SHOWN) + 13 + (3 + size_row) * 32 + 38)) // 2


@test("C28", "The app's menu: the profile from the Vita", app=True, floats=True)
def t_c28(ctx):
    st = cast_state() or start_cast(ctx, "--test", "--map", ctx["default_map"])
    if not st or st["protocol"] < vitactl.CAST_PROTOCOL_MENU:
        return SKIP, "the plugin can't pass the menu's choices on (cast protocol 9 needed)"
    names = vitactl.map_profiles()
    if len(names) < 2:
        return SKIP, f"only one profile in {vitactl.CAST_MAP_FILE}"
    state_file = vitactl.CAST_STATE_FILE
    before = open(state_file).read() if os.path.exists(state_file) else None
    remember = vitactl.cast_remember_read()["remember"]
    # A profile with front corners has one more row, their size.
    size_row = bool(vitactl.map_zone_size(vitactl.map_load(names[1], profile_only=True)))
    the_map = lambda: ((cast_state() or {}).get("map") or {}).get("name")
    open_menu = lambda: (vc_ok("hold", "START", "SELECT", "1300"), time.sleep(0.3))

    def press(button, times=1):
        for _ in range(times):
            vc_ok("press", button, "80")
            time.sleep(0.15)

    def strays(reports):
        """What the PC got, releases apart."""
        pads = [hid_events.pad(d)[:2] for _, i, d in reports if i == hid_events.PAD]
        keys = [hid_events.keyboard(d) for _, i, d in reports if i == hid_events.KEYBOARD]
        return ([hex(b) for b, _ in pads if b] + [f"hat {h}" for _, h in pads if h & 15 != 8]
                + [k for k in keys if k[0] or any(k[1])])

    vc_ok("cast", "map", ctx["default_map"])
    time.sleep(0.5)
    try:
        with Floated(), hid_events.Capture() as cap:
            # A map of its own is no profile: the bar starts on the first.
            open_menu()
            press("DOWN")
            press("CROSS")
            time.sleep(1)
            picked = the_map()
            # Again, on the profile in use: down to "Remember", over and back.
            open_menu()
            press("DOWN", len(names) - 1 + size_row)
            press("CROSS")
            time.sleep(0.6)
            over = vitactl.cast_remember_read()
            press("CROSS")
            time.sleep(0.6)
            back = vitactl.cast_remember_read()["remember"]
            press("CIRCLE")
            time.sleep(0.8)
            kept = the_map()
            # A tap on the first row (no scrolling up to MENU_SHOWN).
            top = menu_top(len(names), size_row)
            vc_ok("cast", "map", names[1])
            open_menu()
            vc_ok("touch", "480", str(top + 74 + 16))
            time.sleep(1)
            tapped = the_map()
            leaked = strays(cap.reports) + (
                ["touch"] if any(hid_events.touch(d)[0] for _, d in cap.of(hid_events.TOUCH))
                else [])
            # Too short for the menu: the PC gets both, then the cross.
            vc_ok("cast", "map", ctx["default_map"])
            time.sleep(0.3)
            mark = len(cap.reports)
            vc_ok("press", "START", "SELECT", "300")
            time.sleep(0.3)
            press("CROSS")
            time.sleep(0.5)
            # Square held through the menu, which circle closes: the cross
            # meanwhile reaches the PC; square, only once pressed again.
            # One report each step, with no gap (two vitactl commands would
            # let square go between them).
            held = len(cap.reports)
            btn = lambda *b: vitactl.report(buttons=vitactl.parse_buttons(list(b)) if b else 0)
            vitactl.send([(btn("SQUARE"), 0.3), (btn("SQUARE", "START", "SELECT"), 1.4),
                          (btn("SQUARE"), 0.4), (btn("SQUARE", "CIRCLE"), 0.15),
                          (btn("SQUARE"), 0.4), (btn("SQUARE", "CROSS"), 0.3),
                          (btn("SQUARE"), 0.4), (btn(), 0.4), (btn("SQUARE"), 0.3),
                          (btn(), 0.4)])
            time.sleep(0.3)
        pads = [hid_events.pad(d)[0] for _, i, d in cap.reports[mark:held] if i == hid_events.PAD]
        short = any(b & 0xC00 == 0xC00 for b in pads) and any(b & 1 for b in pads)
        through = []
        for _, i, d in cap.reports[held:]:
            b = hid_events.pad(d)[0] if i == hid_events.PAD else None
            if b is not None and (through or b) and (not through or through[-1] != b):
                through.append(b)
        # Square, all released as the menu opens, the cross, square again.
        held_ok = through == [0x10, 0, 0x1, 0, 0x10, 0]
    finally:
        vc("press", "CIRCLE")       # closes a menu left open
        vc("cast", "map", ctx["default_map"])
        if before is not None:
            with open(state_file, "w") as f:
                f.write(before)
        elif os.path.exists(state_file):
            os.remove(state_file)
    switch = over["remember"] != remember and back == remember and (
        remember or over["profile"] == names[1])
    first = tapped == names[0] if len(names) <= MENU_SHOWN else True
    ok = (picked == names[1] and kept == picked and first and switch and not leaked and short
          and held_ok)
    return (PASS if ok else FAIL), (f"picked {names[1]}: map {picked}, {kept} after closing with "
                                    f"circle, {tapped} after a tap on {names[0]}; remember {remember} -> {over} -> {back}; reached the "
                                    f"PC meanwhile: {leaked or 'nothing'}; short START + SELECT "
                                    f"and the cross after it reach the PC: {short}; square "
                                    f"held through the menu, the PC got {[hex(b) for b in through]} "
                                    f"(0x10 0x0 0x1 0x0 0x10 0x0 expected)")


@test("C31", "The corners' size from the app's menu", app=True, floats=True)
def t_c31(ctx):
    st = cast_state() or start_cast(ctx, "--test", "--map", ctx["default_map"])
    if not st or st["protocol"] < vitactl.CAST_PROTOCOL_MENU:
        return SKIP, "the plugin can't pass the menu's choices on (cast protocol 9 needed)"
    names = vitactl.map_profiles()
    sections = vitactl.map_file_read(vitactl.CAST_MAP_FILE) if len(names) > 1 else {}
    fits = [n for n in names if sections and (m := vitactl.map_build(sections, n))["front_size"] == 25
            and m["text"]["FRONT_UL"] == "TL2"]
    if not fits:
        return SKIP, f"no profile with FRONT_UL = TL2 and FRONT_SIZE = 25 in {vitactl.CAST_MAP_FILE}"
    name = fits[0]
    state_file = vitactl.CAST_STATE_FILE
    before = open(state_file).read() if os.path.exists(state_file) else None
    size = lambda: ((cast_state() or {}).get("map") or {}).get("front_size")

    def open_menu():
        vc_ok("hold", "START", "SELECT", "1300")
        time.sleep(0.3)

    def press(button, times=1):
        for _ in range(times):
            vc_ok("press", button, "80")
            time.sleep(0.15)

    def corner(cap):
        """Does a touch at 31 % of the width and 29 % of the height press TL2?"""
        mark = len(cap.reports)
        vc_ok("touch", "300", "160", "200")
        time.sleep(0.4)
        return any(hid_events.pad(d)[0] & 0x100 for _, i, d in cap.reports[mark:]
                   if i == hid_events.PAD)

    got = {}
    try:
        vitactl.front_size_write(name, None, None)
        vc_ok("cast", "map", name)
        time.sleep(1)
        with Floated(), hid_events.Capture() as cap:
            got["at 25"] = corner(cap)
            mark = len(cap.reports)
            open_menu()
            press("DOWN", len(names) - names.index(name))
            press("RIGHT", 2)
            time.sleep(1.2)
            # A picture of the row, when the video is on (watch start).
            vc("shot", os.path.join(ctx["dest"], "c31-menu.png"))
            got["sent"] = size()
            press("CIRCLE")
            time.sleep(0.5)
            got["leaked"] = any(hid_events.pad(d)[0] or hid_events.pad(d)[1] & 15 != 8
                                for _, i, d in cap.reports[mark:] if i == hid_events.PAD)
            got["at 35"] = corner(cap)
            got["kept"] = vitactl.map_load(name)["front_size"]
            # A tap on the row's "<".
            row = menu_top(len(names), True) + 74 + 32 * min(len(names), MENU_SHOWN) + 13 + 16
            open_menu()
            vc_ok("touch", "572", str(row), "80")
            time.sleep(1.2)
            got["tapped"] = size()
            press("CIRCLE")
            time.sleep(0.5)
    finally:
        vc("press", "CIRCLE")       # closes a menu left open
        vc("cast", "map", ctx["default_map"])
        if before is not None:
            with open(state_file, "w") as f:
                f.write(before)
        elif os.path.exists(state_file):
            os.remove(state_file)
    want = {"at 25": False, "sent": 35, "leaked": False, "at 35": True, "kept": 35, "tapped": 30}
    return (PASS if got == want else FAIL), f"{name}: " + ", ".join(
        f"{k} {v}" + ("" if v == want[k] else f" (WRONG, {want[k]} expected)")
        for k, v in got.items())


@test("C32", "A long profile list dragged in the app's menu", app=True, floats=True)
def t_c32(ctx):
    the_map = lambda: ((cast_state() or {}).get("map") or {}).get("name")
    names = ["default"] + [f"p{i:02d}" for i in range(1, 20)]
    config = os.environ.get("XDG_CONFIG_HOME")
    got = {}
    with tempfile.TemporaryDirectory() as folder:
        # A map file of its own: the user's stays as it is.
        os.makedirs(os.path.join(folder, "vitasync"))
        with open(os.path.join(folder, "vitasync", "cast-map.conf"), "w") as f:
            f.write("# test C32 (testing/run-auto.py)\n" + "".join(f"[{n}]\n" for n in names))
        os.environ["XDG_CONFIG_HOME"] = folder
        try:
            st = start_cast(ctx, "--test")
            if not st or st["protocol"] < vitactl.CAST_PROTOCOL_MENU:
                return SKIP, "the plugin can't pass the menu's choices on (cast protocol 9 needed)"
            with Floated(), hid_events.Capture() as cap:
                vc_ok("hold", "START", "SELECT", "1300")
                time.sleep(0.3)
                # Five rows up, from the sixth to the first.
                first = menu_top(len(names), False) + 74 + 16
                mark = len(cap.reports)
                vc_ok("swipe", "480", str(first + 5 * 32), "480", str(first), "500")
                time.sleep(1)
                # A picture of the list, when the video is on (watch start).
                vc("shot", os.path.join(ctx["dest"], "c32-menu.png"))
                got["dragged"] = the_map()
                vc_ok("touch", "480", str(first))
                time.sleep(1)
                got["tapped"] = the_map()
                got["leaked"] = any(
                    hid_events.pad(d)[0] if i == hid_events.PAD else
                    hid_events.touch(d)[0] if i == hid_events.TOUCH else False
                    for _, i, d in cap.reports[mark:])
        finally:
            vc("press", "CIRCLE")       # closes a menu left open
            vc("cast", "stop")          # its map file goes
            if config is None:
                del os.environ["XDG_CONFIG_HOME"]
            else:
                os.environ["XDG_CONFIG_HOME"] = config
    want = {"dragged": names[0], "tapped": names[5], "leaked": False}
    return (PASS if got == want else FAIL), ", ".join(
        f"{k} {v}" + ("" if v == want[k] else f" (WRONG, {want[k]} expected)")
        for k, v in got.items())


def label_width(shot):
    """Pixels across of the label at the top right of a shot, 0 without one:
    its frame's upper side (meter.c: 8 from the edges; draw.c's M_EDGE)."""
    raw = subprocess.run(["ffmpeg", "-v", "error", "-i", shot, "-vf", "crop=960:1:0:8", "-f",
                          "rawvideo", "-pix_fmt", "rgb24", "-"], capture_output=True).stdout
    n = 0
    while n < 940 and all(abs(c - want) < 40 for c, want in
                          zip(raw[(950 - n) * 3:(951 - n) * 3], (0x5C, 0x84, 0xB8))):
        n += 1
    return n


@test("C33", "Pictures a second and the lag on the Vita's screen", app=True, floats=True)
def t_c33(ctx):
    """The label's values from the menu, in shots of a cast of the screen."""
    st = start_cast(ctx, "--map", ctx["default_map"])
    if not st:
        return SKIP, "no cast of the screen"
    ensure_watch(ctx)

    def label(name):
        """The top right corner, where the label is, once the menu's shut."""
        path = os.path.join(ctx["dest"], f"c33-{name}.png")
        vc_ok("shot", path)
        return path, label_width(path)

    def menu(*buttons):
        vc_ok("hold", "START", "SELECT", "1300")
        time.sleep(0.3)
        # The menu opens on the first row when the map is no profile; up from
        # there is "Quit", then the label's row.
        for b in ("UP", "UP") + buttons + ("CIRCLE",):
            vc_ok("press", b, "80")
            time.sleep(0.15)
        time.sleep(1.5)

    kept = ctx["dest"] + "/c33-overlay.bin"
    vc("pull", "ux0:data/VitaSyncCast/overlay.bin", kept)
    was = open(kept, "rb").read()[0] if os.path.exists(kept) else 0
    got = {}
    with Floated(), hid_events.Capture() as cap:
        try:
            menu("LEFT", "LEFT")
            mark = len(cap.reports)
            got["off"] = label("off")[1]
            menu("RIGHT")
            got["short"] = label("short")[1]
            menu("RIGHT")
            got["detail"] = label("detail")[1]
            menu("RIGHT")               # the end: it stays
            got["still detail"] = label("still")[1]
            menu("CROSS")               # around, to Off
            got["cross"] = label("cross")[1]
            pc_ms = (cast_state() or {}).get("pc_delay_ms")
            leaked = any(hid_events.pad(d)[0] & ~0xC00 for _, i, d in cap.reports[mark:]
                         if i == hid_events.PAD)
        finally:
            vc("press", "CIRCLE")
            menu(*["LEFT"] * 2 + ["RIGHT"] * was)
    ok = (not got["off"] and not got["cross"] and 30 < got["short"] < got["detail"]
          and abs(got["detail"] - got["still detail"]) < 25 and pc_ms and not leaked)
    return (PASS if ok else FAIL), (
        "label's width in pixels: " + ", ".join(f"{k} {v}" for k, v in got.items())
        + f"; the PC's part {pc_ms} ms; reached the PC meanwhile: {leaked}; left at {was}")


C29_MAP = """# test C29 (testing/run-auto.py)
[default]
GYRO = PAD
TOUCHPAD = %s
SELECT = TOUCHPAD_CLICK
"""


def c29_expect(x, y):
    """A screen pixel's place on the DS4's touchpad (either panel: vitactl
    maps the screen onto the panel's active area, the app that area onto
    the touchpad)."""
    return round(x * 1919 / 959), round(y * 942 / 543)


def c29_wait_ds4(seconds=5):
    end = time.time() + seconds
    while time.time() < end:
        path = hid_events.find_ds4_hidraw()
        if path:
            return path
        time.sleep(0.2)
    return None


def c29_steps(ds4, steps):
    """Runs each vitactl command of STEPS, capturing the DS4 and the Vita's
    own reports: ([DS4 reports per step], [Vita reports per step])."""
    marks = []
    with hid_events.Capture(ds4, hid_events.DS4_IDS) as cap, hid_events.Capture() as vita:
        for args in steps:
            marks.append((len(cap.reports), len(vita.reports)))
            vc_ok(*args)
            time.sleep(0.3)
        marks.append((len(cap.reports), len(vita.reports)))
    part = lambda reports, k, j: [d for _, _, d in reports[marks[k][j]:marks[k + 1][j]]]
    return ([[hid_events.ds4(d) for d in part(cap.reports, k, 0)] for k in range(len(steps))],
            [part(vita.reports, k, 1) for k in range(len(steps))])


def c29_points(reports):
    """The sets of points down in a step's DS4 reports, in order, from the
    first finger on, repeats dropped."""
    seen = []
    for points, _, _ in reports:
        down = [p for p in points if p]
        if (seen or down) and (not seen or seen[-1] != down):
            seen.append(down)
    return seen


@test("C29", "The DualShock 4's touchpad", app=True)
def t_c29(ctx):
    st = cast_state() or start_cast(ctx, "--test", "--map", ctx["default_map"])
    if not st or st["protocol"] < vitactl.CAST_PROTOCOL_TOUCHPAD:
        return SKIP, (f"the plugin has no touchpad report (cast protocol "
                      f"{vitactl.CAST_PROTOCOL_TOUCHPAD} needed)")
    maps = {}
    for panel in ("FRONT", "REAR"):
        maps[panel] = os.path.join(ctx["dest"], f"c29-{panel.lower()}.conf")
        with open(maps[panel], "w") as f:
            f.write(C29_MAP % panel)
    try:
        vc_ok("cast", "map", maps["FRONT"])
        ds4 = c29_wait_ds4()
        if not ds4:
            err = ((cast_state() or {}).get("ds4") or {}).get("error")
            return SKIP, f"no virtual DualShock 4: {err or 'none appeared in 5 s'}"
        time.sleep(0.5)
        ds4_parts, vita_parts = c29_steps(ds4, (
            ["touch", "480", "272", "400"], ["touch2", "240", "136", "720", "408", "400"],
            ["press", "SELECT"]))
        one, two = c29_points(ds4_parts[0]), c29_points(ds4_parts[1])
        click = ds4_parts[2]
        one_ok = (len(one) >= 2 and len(one[0]) == 1 and near(one[0][0][1:], c29_expect(480, 272), 30)
                  and one[-1] == [])
        two_ok = (any(len(s) == 2 for s in two) and two[-1] == [] and all(
            near(p, c29_expect(*e), 30) for p, e in zip(
                sorted(q[1:] for q in next(s for s in two if len(s) == 2)),
                ((240, 136), (720, 408)))))
        new_ids = one_ok and two_ok and min(
            q[0] for q in next(s for s in two if len(s) == 2)) != one[0][0][0]
        click_ok = any(c for _, c, _ in click) and not click[-1][1]
        # The screen is the touchpad: no touchscreen, and SELECT isn't
        # the generic gamepad's SELECT (it presses bit 15 instead).
        no_screen = not any(d[0] == hid_events.TOUCH and d[1] for p in vita_parts for d in p)
        no_select = not any(hid_events.pad(d)[0] & (1 << 10) for d in vita_parts[2]
                            if d[0] == hid_events.PAD)

        vc_ok("cast", "map", maps["REAR"])
        time.sleep(1)
        ds4 = c29_wait_ds4()
        if not ds4:
            return FAIL, "the DualShock 4 went away with the rear map"
        ds4_parts, vita_parts = c29_steps(ds4, (
            ["touch", "--rear", "480", "272", "400"], ["touch", "--rear", "200", "100", "400"]))
        rear = c29_points(ds4_parts[0])
        rear_ok = (len(rear) >= 2 and len(rear[0]) == 1
                   and near(rear[0][0][1:], c29_expect(480, 272), 40) and rear[-1] == [])
        corner = c29_points(ds4_parts[1])
        l2 = (any(b & 0x04 for _, _, b in ds4_parts[1]) or any(
            hid_events.pad(d)[0] & (1 << 8) for d in vita_parts[1] if d[0] == hid_events.PAD))
        corner_ok = not l2 and any(s for s in corner)
    finally:
        vc("cast", "map", ctx["default_map"])
    time.sleep(1.5)
    gone = not hid_events.find_ds4_hidraw()
    ok = (one_ok and two_ok and new_ids and click_ok and no_screen and no_select and rear_ok
          and corner_ok and gone)
    return (PASS if ok else FAIL), (
        f"front, one finger: {one} (expected {c29_expect(480, 272)}); two: {two}; new tracking "
        f"IDs: {new_ids}; SELECT clicked the touchpad: {click_ok}, not the gamepad's SELECT: "
        f"{no_select}; touchscreen quiet: {no_screen}; rear: {rear}; rear corner: no L2 "
        f"{not l2}, a point instead {corner_ok}; DS4 gone with the default map: {gone}")


@test("C9", "The cast's sound", app=True)
def t_c9(ctx):
    ensure_watch(ctx, audio=True)
    _, text = record(ctx, "c9-beeps", 5)
    m = re.search(r"sound: [\d.]+ s, peak ([-\d.]+) dB, average ([-\d.]+) dB, (\d+)% silent", text)
    sound = m.group(0) if m else "no sound section"
    # The pattern's sound is a 1 kHz tone, louder for a moment each second:
    # never silent, so no "sudden sound" (that needs quiet before it).
    ok = m and float(m.group(2)) > -40 and int(m.group(3)) < 10
    return (PASS if ok else FAIL), sound


@test("C10", "The A/V offset, measured", app=True)
def t_c10(ctx):
    said, ok = [], True
    for fps in (60, 24):        # a film's rate too: its decoder starts later
        clip = os.path.join(ctx["dest"], f"c10-flash-beep-{fps}.mkv")
        av_offset.make(clip, fps=fps)
        st = start_cast(ctx, clip, "--map", ctx["default_map"])
        if not st:
            return FAIL, "the app didn't read the clip"
        ensure_watch(ctx, audio=True)
        time.sleep(3)
        path, _ = record(ctx, f"c10-av-{fps}", 8)
        r = av_offset.measure(path)
        med = r["median_ms"]
        ok = ok and med is not None and r["flashes"] >= 4 and abs(med) <= 80
        said.append(f"{fps} pictures/s: {r['flashes']} flashes, {r['beeps']} beeps; sound after "
                    f"picture: {med if med is not None else '?'} ms (median of {r['offsets_ms']})")
    start_cast(ctx, "--test", "--map", ctx["default_map"])
    return (PASS if ok else FAIL), "; ".join(said) + f"; --av-offset {st['av_offset']} ms"


C25_LOSSES = 8
C25_MAX_MS = 400


@test("C25", "A lost picture comes back at once", app=True)
def t_c25(ctx):
    start_cast(ctx, "--test", "--map", ctx["default_map"])
    time.sleep(3)
    a = cast_state()
    if not a or not a["app"]:
        return FAIL, "the app doesn't read the cast"
    if not a["key_requests"]["supported"]:
        return SKIP, "this ffmpeg can't be asked for a keyframe (6.1 or newer needed)"
    for i in range(C25_LOSSES):
        vc_ok("cast", "_drop")
        time.sleep(1.1 + 0.13 * i)      # anywhere between two regular keyframes
    b = cast_state()
    time.sleep(SHOWN_S)
    c = cast_state()
    if not b or not c:
        return FAIL, "no cast counters"
    lost = b["lost_ms"]
    asked = b["key_requests"]["asked"] - a["key_requests"]["asked"]
    quiet = c["key_requests"]["asked"] - b["key_requests"]["asked"]
    shown = (c["app_stats"]["shown"] - b["app_stats"]["shown"]) / (c["time"] - b["time"])
    errors = c["app_stats"]["errors"] - a["app_stats"]["errors"]
    # A loss just before a regular keyframe may need no request.
    ok = (len(lost) == C25_LOSSES and max(lost) <= C25_MAX_MS and asked >= C25_LOSSES - 2
          and quiet == 0 and errors == 0 and shown >= 55)
    return (PASS if ok else FAIL), (f"{len(lost)} of {C25_LOSSES} losses, keyframe after "
                                    f"{', '.join(map(str, lost))} ms; {asked} asked for, then {quiet} "
                                    f"in {SHOWN_S} quiet s; {errors} decode errors, {shown:.1f} shown/s")


@test("C19", "The app's version", quick=True, app=True)
def t_c19(ctx):
    st = cast_state() or start_cast(ctx, "--test", "--map", ctx["default_map"])
    v = (st or {}).get("versions") or {}
    out = vc_ok("version", timeout=30)
    mine = re.search(r"^vitactl +(\S+)", out, re.M)
    ok = (mine and v.get("app") and vitactl.same_release(v["app"], mine.group(1))
          and "warning:" not in out)
    return (PASS if ok else FAIL), "; ".join(out.splitlines())


@test("C11", "The desktop for a minute", app=True, full=True)
def t_c11(ctx):
    before_sink = subprocess.run(["pactl", "get-default-sink"], capture_output=True,
                                 text=True).stdout.strip()
    st = start_cast(ctx, "--map", ctx["default_map"])
    if not st:
        return FAIL, "the app didn't read the desktop cast"
    time.sleep(5)
    a = cast_state()
    time.sleep(60)
    b = cast_state()
    with open(vitactl.state_file("cast.log")) as f:
        pointers = next((l.strip() for l in f if l.startswith("touchscreen and mouse")), "?")
    start_cast(ctx, "--test", "--map", ctx["default_map"])
    after_sink = subprocess.run(["pactl", "get-default-sink"], capture_output=True,
                                text=True).stdout.strip()
    if not a or not b:
        return FAIL, "no cast counters"
    dt = b["time"] - a["time"]
    sa, sb = a["app_stats"], b["app_stats"]
    shown = (sb["shown"] - sa["shown"]) / dt
    full = b["dropped_full"] - a["dropped_full"]
    under = sb["audio_underruns"] - sa["audio_underruns"]
    ok = (b["app"] and shown >= 50 and full == 0 and under == 0 and after_sink == before_sink
          and "not found" not in pointers)
    return (PASS if ok else FAIL), (f"{shown:.1f} shown/s over {dt:.0f} s, {full} dropped (queue "
                                    f"full), {under} underruns; {pointers}; default output "
                                    f"{'kept' if after_sink == before_sink else 'CHANGED'}")


@test("C20", "Sound on both", app=True, full=True)
def t_c20(ctx):
    pactl = lambda *a: subprocess.run(["pactl", *a], capture_output=True, text=True).stdout
    before_sink = pactl("get-default-sink").strip()
    st = start_cast(ctx, "--also-local", "--map", ctx["default_map"])
    if not st:
        return FAIL, "the app didn't read the desktop cast"
    null_sink = vitactl.CAST_SINK in pactl("list", "short", "sinks")
    ensure_watch(ctx, audio=True)
    # A 1 kHz tone on the PC's default output (heard on the PC too), half
    # as loud as the test pattern's.
    tone = subprocess.Popen(["ffmpeg", "-hide_banner", "-loglevel", "error", "-nostdin",
                             "-f", "lavfi", "-i", "sine=frequency=1000:sample_rate=48000",
                             "-af", "volume=0.5", "-t", "10", "-f", "pulse", "default"],
                            stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
    try:
        time.sleep(1.5)     # the sound held back on the Vita, and its buffer
        _, text = record(ctx, "c20-both", 5)
    finally:
        tone.terminate()
        tone.wait(timeout=5)
    start_cast(ctx, "--test", "--map", ctx["default_map"])
    after_sink = pactl("get-default-sink").strip()
    m = re.search(r"sound: [\d.]+ s, peak ([-\d.]+) dB, average ([-\d.]+) dB, (\d+)% silent", text)
    sound = m.group(0) if m else "no sound section"
    ok = (m and float(m.group(2)) > -40 and int(m.group(3)) < 10 and not null_sink
          and after_sink == before_sink)
    return (PASS if ok else FAIL), (f"{sound}; PSVita output {'LOADED' if null_sink else 'not loaded'}"
                                    f"; default output "
                                    f"{'kept' if after_sink == before_sink else 'CHANGED'}")


# ---- W: cast over Wi-Fi ----

@test("W2", "Cast and controls over Wi-Fi", app=True)
def t_w2(ctx):
    vc("cast", "stop")
    try:
        return w2_check(ctx)
    finally:        # the tests after it expect a cast over USB
        start_cast(ctx, "--test", "--map", ctx["default_map"])


def w2_check(ctx):
    for _ in range(5):      # the app leaves the USB cast after a moment
        time.sleep(1)
        try:
            vitactl.net_choose_vita(vitactl.PairStore())
            break
        except vitactl.VitaError as e:
            why = str(e)
    else:
        return SKIP, why
    st = start_cast(ctx, "--test", "--wifi", "--map", ctx["default_map"])
    if not st:
        return FAIL, "no report from the app over Wi-Fi"
    time.sleep(3)
    a = cast_state()
    time.sleep(SHOWN_S)
    b = cast_state()
    if not a or not b:
        return FAIL, "no cast counters"
    sa, sb, na, nb = a["app_stats"], b["app_stats"], a["net"], b["net"]
    shown = (sb["shown"] - sa["shown"]) / (b["time"] - a["time"])
    lost = nb["messages_lost"] - na["messages_lost"]
    if not js_events.find(wifi=True):
        return FAIL, f"no gamepad over Wi-Fi ({nb.get('controls_error') or '?'})"
    # With the cable in, the plugin's own gamepad is there too: it must stay quiet.
    usb = js_events.Capture() if js_events.find() else None
    if usb:
        with usb:
            pad, note = pad_check(wifi=True)
        quiet = not usb.presses
    else:
        (pad, note), quiet = pad_check(wifi=True), True
    ok = b["link"] == "wifi" and shown >= 55 and sb["errors"] == 0 and pad == PASS and quiet
    return (PASS if ok else FAIL), (
        f"link {b['link']}; {shown:.1f} pictures shown/s, {sb['errors']} decode errors; "
        f"{nb['datagrams'] - na['datagrams']} datagrams, {nb['asked'] - na['asked']} asked again, "
        f"{nb['recovered'] - na['recovered']} recovered, {lost} messages lost in {SHOWN_S} s; "
        f"{note}; USB gamepad "
        f"{'quiet' if quiet and usb else 'absent' if not usb else 'NOT quiet: ' + str(sorted(set(usb.presses)))}")


# ---- the run ----

def ask(question):
    if not sys.stdin.isatty():
        return False
    return input(f"{question} [y/N] ").strip().lower() in ("y", "yes")


def git_commit():
    head = subprocess.run(["git", "-C", ROOT, "rev-parse", "--short", "HEAD"], capture_output=True,
                          text=True).stdout.strip()
    # Dirty: the code under test differs from the commit (src/, the build
    # scripts). Docs, TODO and these tests don't count.
    out = subprocess.run(["git", "-C", ROOT, "status", "--porcelain", "--untracked-files=no"],
                         capture_output=True, text=True).stdout.splitlines()
    dirty = [l for l in out if l[3:].split(" -> ")[-1].startswith(("src/", "build-"))]
    return head + ("-dirty" if dirty else "")


def main():
    args = sys.argv[1:]
    if "-h" in args or "--help" in args:
        print(__doc__.strip())
        return 0
    if "--list" in args:
        for t in TESTS:
            print(f"{t['id']:4} {t['title']}" + (" (quick pass)" if t["quick"] else "")
                  + (" (whole run only)" if t["full"] else ""))
        return 0
    opt = lambda name: args[args.index(name) + 1] if name in args else None
    now = datetime.datetime.now()
    dest = opt("--dest") or f"/tmp/sync-vita-tests-{now:%Y%m%d-%H%M}"
    os.makedirs(dest, exist_ok=True)
    if "--only" in args:
        only = [x.strip().upper() for x in opt("--only").split(",")]
        chosen = [t for t in TESTS if t["id"] in only]
    elif "--quick" in args:
        chosen = [t for t in TESTS if t["quick"]]
    else:
        chosen = [t for t in TESTS if not t.get("skip")]
    ctx = {"dest": dest, "run_id": f"{now:%Y%m%d-%H%M%S}", "shots": [], "cleanup": [],
           "default_map": os.path.join(dest, "default.conf")}
    with open(ctx["default_map"], "w") as f:
        f.write("# the built-in map (run-auto.py)\n[default]\n")
    signal.signal(signal.SIGTERM, lambda *a: sys.exit(1))

    commit = git_commit()
    st = status()
    build = build_of(st)
    print(f"sync-vita {commit}, plugin build {build}; results in {dest}")
    was_watching = watch_running()
    results, stopped = [], None
    cast_ok = None      # C tests: None until first needed
    try:
        for t in chosen:
            if t["floats"] and (vitactl.on_wayland() or not x_devices()):
                note = ("its clicks and keys would reach the desktop: they can only be kept "
                        "off it in an X11 session, with xinput")
                results.append((t, SKIP, note))
                print(f"{t['id']:4} {SKIP}: {note}")
                continue
            if t["app"] and cast_ok is None:
                cast_ok = prepare_cast(ctx, args)
            if t["app"] and not cast_ok:
                results.append((t, SKIP, "no VitaSync Cast reading a cast"))
                print(f"{t['id']:4} {SKIP}")
                continue
            check_alive()
            print(f"{t['id']:4} {t['title']} ...", end=" ", flush=True)
            t0 = time.time()
            try:
                res, note = t["fn"](ctx)
            except Stop:
                raise
            except Exception as e:      # noqa: BLE001  (a test's own error fails it)
                res, note = FAIL, f"error: {e}"
            print(f"{res} ({time.time() - t0:.0f} s): {note}", flush=True)
            results.append((t, res, note))
    except Stop as e:
        stopped = str(e)
        print(f"\nSTOPPED: {stopped}")
        try:
            shot(ctx, "stopped")
        except Exception:   # noqa: BLE001
            pass
    except KeyboardInterrupt:
        stopped = "Ctrl+C"
        print("\nstopped (Ctrl+C)")
    finally:
        if ctx.get("started_cast"):
            vc("cast", "stop")
        if ctx.get("started_watch") or not was_watching:
            vc("watch", "stop")
            if was_watching:
                vc("watch", "start")
    write_report(ctx, results, chosen, stopped, commit, build, now)
    cleanup(ctx)
    return 1 if stopped or any(r == FAIL for _, r, _ in results) else 0


def prepare_cast(ctx, args):
    if vitactl.cast_pid():
        if "--stop-cast" in args or ask("A cast is running: stop it for the C tests?"):
            vc("cast", "stop")
        else:
            print("a cast is running: the C tests are skipped (--stop-cast stops it)")
            return False
    vc_ok("cast", "start", "--test", "--map", ctx["default_map"], timeout=60)
    ctx["started_cast"] = True
    if wait_app(5):
        return True
    if "--no-wait" in args:
        return bool(wait_app(10))
    print("Open VitaSync Cast on the Vita (waiting up to 3 minutes) ...", flush=True)
    return bool(wait_app(180))


def write_report(ctx, results, chosen, stopped, commit, build, now):
    lines = [f"# sync-vita auto tests, {now:%Y-%m-%d %H:%M}", "",
             f"Commit {commit}, plugin build {build}. Folder: `{ctx['dest']}`.", ""]
    if stopped:
        lines += [f"**Stopped:** {stopped}.", ""]
    lines += ["| test | result | measured |", "|---|---|---|"]
    for t, res, note in results:
        lines.append(f"| {t['id']} {t['title']} | {res} | {note.replace('|', '/')} |")
    ran = {t["id"] for t, _, _ in results}
    left = [t["id"] for t in chosen if t["id"] not in ran]
    if left:
        lines += ["", f"Not run: {', '.join(left)}."]
    passed = [t["id"] for t, res, _ in results if res == PASS]
    if passed and not commit.endswith("-dirty"):
        lines += ["", "Rows for docs/TESTING.md, Last passes (the `look` tests too, once their "
                  "shots are checked):", "", "```"]
        lines += [f"| {tid} | {now:%Y-%m-%d} | {commit} | {build} |" for tid in passed]
        lines += ["```"]
    elif passed:
        lines += ["", "A -dirty build: no Last passes rows."]
    path = os.path.join(ctx["dest"], "report.md")
    with open(path, "w") as f:
        f.write("\n".join(lines) + "\n")
    print(f"\nreport: {path}")


def cleanup(ctx):
    if not ctx["cleanup"]:
        return
    # Files first, then folders, the deepest first.
    order = sorted(dict.fromkeys(map(tuple, ctx["cleanup"])),
                   key=lambda c: (c[0] != "rm", -c[1].count("/")))
    cmds = [[c[0], "--yes", *c[1:]] for c in order]
    print("\nTo remove the test files from the Vita, one command each:")
    for c in cmds:
        print("  src/linux/vitactl.py " + " ".join(c))
    if not sys.stdin.isatty():
        print("(no terminal: not run)")
        return
    for c in cmds:
        if ask(f"run: vitactl.py {' '.join(c)}?"):
            rc, out = vc(*c)
            print("  " + (out.splitlines()[-1] if out else str(rc)))


if __name__ == "__main__":
    sys.exit(main())
