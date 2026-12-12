#!/usr/bin/env python3
"""Repeats the UVC probe that starts a video capture: it used to freeze the
Vita ("Failed to query (GET_CUR) UVC probe control : -110"; test V5 in
docs/TESTING.md).

VIDIOC_TRY_FMT makes uvcvideo send the probe (SET_CUR, then GET_CUR, both on
EP0) without starting the video.

    probe_stress.py [--count N] [--gap-ms MS] [--stats] [--input] [--reports]
    probe_stress.py --start [--count N]

--count N    probes (default 2000), or start/stops with --start (default 100)
--gap-ms MS  wait between two probes (default 0)
--stats      a thread asks for the cast's counters on EP0 meanwhile
--input      a thread sends neutral input reports (EP3) meanwhile
--reports    neutral input reports over EP0 (SET_REPORT, as testing/
             ep0_input.py sends them) instead of the probes
--start      real `watch start` / `watch stop` cycles instead of probes

It stops at the first failure and never retries: the Vita may be frozen by
then. It then says which endpoints still answer. Exit code: 0 all passed,
1 a failure, 2 not run.
"""
import argparse
import ctypes
import errno
import fcntl
import os
import struct
import subprocess
import sys
import threading
import time

sys.path.insert(0, os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", "src", "linux"))
import vitactl  # noqa: E402

VIDIOC_TRY_FMT = 0xC0D05640     # _IOWR('V', 64, struct v4l2_format), 208 bytes on 64-bit
V4L2_BUF_TYPE_VIDEO_CAPTURE = 1
NV12 = int.from_bytes(b"NV12", "little")
SIZES = ((480, 272), (960, 544))
CAST_STATS = (0xC1, vitactl.CAST_REQ_STATS)
INPUT_GAP_S = 0.005
HIDIOCSFEATURE = (3 << 30) | (len(vitactl.NEUTRAL) << 16) | (ord("H") << 8) | 0x06


def try_fmt(fd, width, height):
    """One probe; returns its duration in seconds."""
    arg = bytearray(208)
    struct.pack_into("<I4xIII", arg, 0, V4L2_BUF_TYPE_VIDEO_CAPTURE, width, height, NV12)
    t = time.monotonic()
    fcntl.ioctl(fd, VIDIOC_TRY_FMT, arg, True)
    took = time.monotonic() - t
    got = struct.unpack_from("<II", arg, 8)
    if got != (width, height):
        raise OSError(errno.EPROTO, f"asked {width}x{height}, got {got[0]}x{got[1]}")
    return took


def control_in(fd, rtype, request, index, length, timeout_ms=1000):
    """A control request through usbdevfs; vendor and device requests need
    no claimed interface, so this works during a cast too."""
    data = ctypes.create_string_buffer(length)
    arg = bytearray(struct.pack("BBHHHIxxxxQ", rtype, request, 0, index, length, timeout_ms,
                                ctypes.addressof(data)))
    n = fcntl.ioctl(fd, vitactl.USBDEVFS_CONTROL, arg, True)
    return data.raw[:n]


def set_report(fd):
    """A neutral input report over EP0; returns its duration in seconds."""
    t = time.monotonic()
    fcntl.ioctl(fd, HIDIOCSFEATURE, vitactl.NEUTRAL)
    return time.monotonic() - t


class Load(threading.Thread):
    """Calls fn until stopped; keeps the count and the first error."""

    def __init__(self, name, fn, gap=0):
        super().__init__(daemon=True)
        self.label, self.fn, self.gap = name, fn, gap
        self.n, self.error, self.done = 0, None, threading.Event()

    def run(self):
        while not self.done.is_set():
            try:
                self.fn()
            except OSError as e:
                self.error = f"{time.strftime('%H:%M:%S')} {e}"
                return
            self.n += 1
            if self.gap:
                time.sleep(self.gap)


def usb_fd():
    _, path = vitactl.find_usb_device()
    if not path:
        raise vitactl.VitaError("Vita not found (no 054c:1337)")
    return os.open(path, os.O_RDWR)


def what_answers():
    """After a failure: one try each, nothing more."""
    if not vitactl.find_usb_device()[1]:
        print("  the Vita left USB")
        return
    fd = usb_fd()
    for what, args in (("GET_STATUS (SceUdcd, EP0)", (0x80, 0, 0, 2)),
                       ("cast counters (plugin, EP0)", (*CAST_STATS, vitactl.CAST_IF, 64))):
        try:
            print(f"  {what}: answers, {len(control_in(fd, *args))} bytes")
        except OSError as e:
            print(f"  {what}: {e}")
    os.close(fd)
    hid = vitactl.find_hidraw()
    alive = hid and vitactl.read_heartbeat(hid, 2)
    print(f"  heartbeat (uvc_thread, EP2): {'comes' if alive else 'none in 2 s'}")


def run_probes(args):
    video = vitactl.find_video()
    if not video:
        raise vitactl.VitaError("no PSVita video device; is the plugin running?")
    if vitactl.watch_running():
        raise vitactl.VitaError("`vitactl.py watch stop` first")
    loads, fds = [], []
    if args.stats:
        fds.append(usb_fd())
        loads.append(Load("stats", lambda f=fds[-1]: control_in(f, *CAST_STATS,
                                                                vitactl.CAST_IF, 64)))
    if args.input:
        fds.append(vitactl.open_hidraw(vitactl.need_hidraw(), os.O_WRONLY))
        loads.append(Load("input", lambda f=fds[-1]: os.write(f, vitactl.NEUTRAL), INPUT_GAP_S))
    what = "report" if args.reports else "probe"
    fd = os.open(vitactl.need_hidraw() if args.reports else video, os.O_RDWR)
    total = slowest = 0.0
    error = None
    n = 0
    t0 = time.monotonic()
    for load in loads:
        load.start()
    try:
        for n in range(1, args.count + 1):
            took = set_report(fd) if args.reports else try_fmt(fd, *SIZES[n % len(SIZES)])
            total += took
            slowest = max(slowest, took)
            failed = [f"{x.label}: {x.error}" for x in loads if x.error]
            if failed:
                error = "; ".join(failed)
                break
            if n % 5000 == 0:
                print(f"  {n} {what}s, {time.monotonic() - t0:.0f} s", flush=True)
            if args.gap_ms:
                time.sleep(args.gap_ms / 1000)
    except OSError as e:
        error = f"{what}: {e}"
    for load in loads:
        load.done.set()
    for load in loads:
        load.join(6)
    if not error:
        error = "; ".join(f"{x.label}: {x.error}" for x in loads if x.error) or None
    ok = n - (1 if error else 0)
    print(f"{ok} {what}s passed in {time.monotonic() - t0:.1f} s; "
          f"average {1000 * total / max(ok, 1):.2f} ms, slowest {1000 * slowest:.1f} ms" +
          "".join(f"; {x.label}: {x.n}" for x in loads))
    if error:
        print(f"FAILED at {what} {n}, {time.strftime('%H:%M:%S')}: {error}")
        what_answers()
    else:
        os.close(fd)
        for f in fds:
            os.close(f)
    return error


def run_starts(args):
    tool = [sys.executable, os.path.abspath(vitactl.__file__), "watch"]
    if vitactl.watch_running():
        raise vitactl.VitaError("`vitactl.py watch stop` first")
    for n in range(1, args.count + 1):
        out = subprocess.run(tool + ["start", "--size", vitactl.VIDEO_SIZES[-(n % 2)]],
                             capture_output=True, text=True, timeout=60)
        if out.returncode:
            print(f"FAILED at start {n}, {time.strftime('%H:%M:%S')}: {out.stderr.strip()}")
            what_answers()
            return True
        time.sleep(1)
        subprocess.run(tool + ["stop"], capture_output=True, timeout=30)
        time.sleep(0.5)
        if n % 10 == 0:
            print(f"  {n} starts", flush=True)
    print(f"{args.count} starts passed")
    return None


def main():
    p = argparse.ArgumentParser(description=__doc__,
                                formatter_class=argparse.RawDescriptionHelpFormatter)
    p.add_argument("--count", type=int)
    p.add_argument("--gap-ms", type=float, default=0)
    for opt in ("--stats", "--input", "--reports", "--start"):
        p.add_argument(opt, action="store_true")
    args = p.parse_args()
    args.count = args.count or (100 if args.start else 2000)
    sys.stdout.reconfigure(line_buffering=True)
    print(f"{time.strftime('%H:%M:%S')} start")
    return 1 if (run_starts if args.start else run_probes)(args) else 0


if __name__ == "__main__":
    try:
        sys.exit(main())
    except vitactl.VitaError as e:
        print(f"probe_stress: {e}", file=sys.stderr)
        sys.exit(2)
