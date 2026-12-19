#!/usr/bin/env python3
"""What the sound does when the Wi-Fi pauses (test W9): pauses forced in a cast
over Wi-Fi, the same each time, so that two builds of the app compare.

sound_gaps.py [N]             N pauses (10) of each length, in a steady tone;
                              the Vita's sound recorded and the silences measured
sound_gaps.py listen FILE [N] the same pauses in some music, N (3) of each, to
                              listen to; no recording

During a pause nothing leaves this PC: what waits goes after it, as when the
radio stops for a moment. The sound is held back 80 ms, like the screen's.
With VitaSync Cast open on the Vita, paired, and no cast running. To measure, the
cable has to be in (the recording): it starts `watch --audio` and stops it.
"""
import array
import contextlib
import io
import os
import signal
import subprocess
import sys
import tempfile
import threading
import time

ROOT = os.path.join(os.path.dirname(os.path.abspath(__file__)), "..")
VITACTL = os.path.join(ROOT, "src", "linux", "vitactl.py")
sys.path.insert(0, os.path.dirname(VITACTL))
import vitactl  # noqa: E402

LENGTHS = (60, 100, 150)        # ms, on top of the radio's own
EVERY_S = 5.0
FIRST_S = 12.0                  # the cast is open and steady by then
RATE = 8000


def vc(*args):
    r = subprocess.run([sys.executable, VITACTL, *args], capture_output=True, text=True)
    if r.returncode:
        raise vitactl.VitaError((r.stdout + r.stderr).strip())


def make_clip(path, seconds, music=None):
    """A dark picture, and a steady 440 Hz tone or the music."""
    sound = (["-i", music] if music else
             ["-f", "lavfi", "-i", f"sine=frequency=440:sample_rate=48000:d={seconds}",
              "-af", "volume=8dB"])
    subprocess.run(["ffmpeg", "-v", "error", "-y",
                    "-f", "lavfi", "-i", f"color=0x202020:s=960x544:r=60:d={seconds}", *sound,
                    "-map", "0:v", "-map", "1:a:0", "-t", str(seconds), "-ac", "2", "-ar", "48000",
                    "-c:v", "libx264", "-preset", "veryfast", "-pix_fmt", "yuv420p",
                    "-c:a", "pcm_s16le", path], check=True)


def cast(source, count, done):
    """Casts source with the pauses in it. done(when): called in a thread once
    the cast is open, with when the first pause comes (time.monotonic)."""
    held = [0.0]
    pump = vitactl.NetSender.pump

    def hold(sender, now):
        return held[0] if now < held[0] else pump(sender, now)

    def work():
        first = time.monotonic() + FIRST_S
        done(first)
        for k in range(count * len(LENGTHS)):
            time.sleep(max(0, first + k * EVERY_S - time.monotonic()))
            held[0] = time.monotonic() + LENGTHS[k // count] / 1000
        time.sleep(EVERY_S)
        os.kill(os.getpid(), signal.SIGTERM)    # cast_run stops on it

    ip, _, vita_id = vitactl.net_choose_vita(vitactl.PairStore())
    with tempfile.NamedTemporaryFile("w", suffix=".conf") as f:
        f.write("[default]\n")      # not the user's map
        f.flush()
        cast_map = vitactl.map_load(f.name)
    vitactl.NetSender.pump = hold
    threading.Thread(target=work, daemon=True).start()
    with contextlib.redirect_stdout(io.StringIO()):
        vitactl.cast_run({
            "source": source, "fps": 60, "bitrate": 8_000_000, "encoder": "x264", "qp": 24,
            "sound": True, "default_sink": False, "also_local": False,
            "av_offset": vitactl.CAST_AV_OFFSET_MS, "kbd_layout": "us", "map": cast_map,
            "link": "wifi", "vita": ip, "vita_id": vita_id.hex()})


def silences(path):
    """[(at, ms)] in the recording: under 5 % of the tone for 3 ms or more."""
    raw = subprocess.run(["ffmpeg", "-v", "error", "-i", path, "-map", "0:a:0", "-ac", "1",
                          "-ar", str(RATE), "-f", "s16le", "-"], capture_output=True,
                         check=True).stdout
    s = array.array("h", raw[:len(raw) // 2 * 2])
    step = RATE // 400                  # 2.5 ms: a whole period of the tone
    peaks = [max(map(abs, s[i:i + step])) for i in range(0, len(s) - step, step)]
    floor = sorted(peaks)[len(peaks) // 2] * 0.05
    out, run = [], 0
    for i, p in enumerate(peaks + [1 << 20]):
        if p <= floor:
            run += 1
        else:
            if run > 1:
                out.append(((i - run) * step / RATE, run * 2.5))
            run = 0
    return out


def main():
    args = sys.argv[1:]
    listen = args[:1] == ["listen"]
    if args[:1] in (["-h"], ["--help"]) or (listen and len(args) < 2):
        print(__doc__.strip())
        return 0 if not listen else 2
    if vitactl.cast_pid():
        print("a cast is running: vitactl.py cast stop first")
        return 1
    if listen:
        count = int(args[2]) if len(args) > 2 else 3

        def tell(first):
            for k in range(count * len(LENGTHS)):
                time.sleep(max(0, first + k * EVERY_S - time.monotonic()))
                print(f"a pause of {LENGTHS[k // count]} ms", file=sys.stderr, flush=True)
        with tempfile.TemporaryDirectory(prefix="sound-gaps-") as tmp:
            clip = os.path.join(tmp, "music.mkv")
            make_clip(clip, int(FIRST_S + count * len(LENGTHS) * EVERY_S) + 30, args[1])
            cast(clip, count, lambda first: threading.Thread(target=tell, args=(first,),
                                                             daemon=True).start())
        return 0

    count = int(args[0]) if args else 10
    seconds = int(FIRST_S + count * len(LENGTHS) * EVERY_S)
    with tempfile.TemporaryDirectory(prefix="sound-gaps-") as tmp:
        clip, rec = os.path.join(tmp, "tone.mkv"), os.path.join(tmp, "rec.mkv")
        make_clip(clip, seconds + 30)
        vc("watch", "start", "--audio")
        state = {}

        def record(first):
            def run():
                time.sleep(max(0, first - 2 - time.monotonic()))
                state["first"] = first - time.monotonic()       # in the recording
                vc("record", str(int(seconds - FIRST_S + 2)), rec)
            state["thread"] = threading.Thread(target=run)
            state["thread"].start()
        try:
            cast(clip, count, record)
            state["thread"].join()
        finally:
            vc("watch", "stop")
        found = silences(rec)
        keep = os.environ.get("SOUND_GAPS_KEEP")
        if keep:
            os.replace(rec, keep)
    others = []
    by = {n: [0.0] * count for n in LENGTHS}
    for at, ms in found:
        k = round((at - state["first"] - 0.2) / EVERY_S)
        if 0 <= k < count * len(LENGTHS) and abs(at - state["first"] - 0.2 - k * EVERY_S) < 0.8:
            by[LENGTHS[k // count]][k % count] += ms
        else:
            others.append(ms)
    for n, ms in by.items():
        print(f"pauses of {n:3} ms: {sum(ms):4.0f} ms of silence in {count}, "
              f"{sum(m > 0 for m in ms)} heard ({', '.join(f'{m:.0f}' for m in ms)})")
    print(f"besides (the radio's own): {len(others)}, {sum(others):.0f} ms")
    return 0


if __name__ == "__main__":
    try:
        sys.exit(main())
    except vitactl.VitaError as e:
        sys.exit(f"sound_gaps: {e}")
