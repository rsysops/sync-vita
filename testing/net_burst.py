#!/usr/bin/env python3
"""Losses in pairs, forced, in a cast over Wi-Fi (test W4): how long the
picture stops on the Vita. On the air, losses come in bursts, and one
`cast _drop` at a time never shows what the second one costs.

net_burst.py second|key [N]        (10 pairs by default)

  second   a picture never sent, then another 60 ms after the keyframe
           that follows
  key      a picture never sent, then that keyframe too

Only a cast with keyframes shows it, so this one is encoded with VAAPI: over
Wi-Fi, x264 makes none after the first (its losses: refresh_probe.py).

Casts the test pattern to the paired Vita that answers, with VitaSync Cast
open on it and no cast running. The stops are read from the app's log, over
USB: the cable has to be in, and the app built with `./build-cast.sh LOG=1`.
"""
import contextlib
import io
import os
import re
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

APP_LOG = "ux0:data/VitaSyncCast/log.txt"
EVERY_S = 3.13          # between two pairs: anywhere between two regular keyframes


def drop():
    os.kill(os.getpid(), signal.SIGUSR2)        # what `cast _drop` sends


def pairs(mode, count):
    """Runs the cast; returns how many pairs were lost."""
    armed, done = [], []
    send_au, is_keyframe = vitactl.VitaCastNet.send_au, vitactl.is_keyframe

    def send(link, au, pts_us):
        if not armed or not is_keyframe(au):
            return send_au(link, au, pts_us)
        armed.clear()
        done.append(1)
        if mode == "second":
            threading.Timer(0.06, drop).start()
            return send_au(link, au, pts_us)
        # drop_next_video() spares keyframes: this one passes for another picture.
        vitactl.is_keyframe = lambda au: False
        try:
            link.drop_next_video()
            send_au(link, au, pts_us)
        finally:
            vitactl.is_keyframe = is_keyframe
        return True         # for the cast, it left

    def work():
        time.sleep(5)
        for _ in range(count):
            armed.append(1)
            drop()
            time.sleep(EVERY_S)
        os.kill(os.getpid(), signal.SIGTERM)    # cast_run stops on it

    ip, _, vita_id = vitactl.net_choose_vita(vitactl.PairStore())
    with tempfile.NamedTemporaryFile("w", suffix=".conf") as f:
        f.write("[default]\n")      # not the user's map
        f.flush()
        cast_map = vitactl.map_load(f.name)
    vitactl.VitaCastNet.send_au = send
    threading.Thread(target=work, daemon=True).start()
    with contextlib.redirect_stdout(io.StringIO()):
        vitactl.cast_run({
            "source": "test", "fps": 60, "bitrate": 8_000_000, "encoder": "vaapi", "qp": 24,
            "sound": True, "default_sink": False, "also_local": False,
            "av_offset": vitactl.CAST_AV_OFFSET_MS, "kbd_layout": "us", "map": cast_map,
            "link": "wifi", "vita": ip, "vita_id": vita_id.hex()})
    return len(done)


def stops():
    """The last cast's stops, in ms, from the app's log."""
    with tempfile.TemporaryDirectory() as tmp:
        path = os.path.join(tmp, "log.txt")
        r = subprocess.run([sys.executable, VITACTL, "pull", APP_LOG, path],
                           capture_output=True, text=True)
        if r.returncode:
            raise vitactl.VitaError("the app's log: " + (r.stdout + r.stderr).strip())
        with open(path, errors="replace") as f:
            text = f.read()
    return [int(ms) for ms in
            re.findall(r"picture back after (\d+) ms", text[text.rfind("Wi-Fi: session"):])]


def main():
    args = sys.argv[1:]
    if not args or args[0] not in ("second", "key") or len(args) > 2:
        print(__doc__.strip())
        return 0 if args[:1] in (["-h"], ["--help"]) else 2
    if vitactl.cast_pid():
        print("a cast is running: vitactl.py cast stop first")
        return 1
    n = pairs(args[0], int(args[1]) if len(args) > 1 else 10)
    time.sleep(1)
    ms = stops()
    if not ms:
        print(f"{n} pairs lost, and no stop in the app's log")
        return 1
    print(f"{n} pairs lost; {len(ms)} stops: {', '.join(map(str, ms))} ms; "
          f"median {statistics.median(ms):.0f}, longest {max(ms)}")
    return 0


if __name__ == "__main__":
    try:
        sys.exit(main())
    except vitactl.VitaError as e:
        sys.exit(f"net_burst: {e}")
