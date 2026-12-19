#!/usr/bin/env python3
"""The cast's picture-to-sound offset, measured (test C10 in docs/TESTING.md).

make CLIP.mkv [FPS]  a clip to cast: black, with a white flash and a 1 kHz beep
                  at the same time, 100 ms at the start of every second;
                  FPS pictures a second (60; a film has 24)
measure REC.mkv   in a `vitactl.py record` of the Vita (watch --audio) while
                  the clip is cast: when each flash and each beep starts,
                  and the median of beep minus flash. Positive: the sound
                  comes after the picture. `record` already moves the sound
                  17 ms earlier to undo its own capture's lag (AUDIO_DELAY_S).
"""
import json
import statistics
import struct
import subprocess
import sys

W, H = 16, 9    # frames are reduced to this many grey pixels


def make(path, seconds=30, fps=60):
    vf = (f"drawbox=x=0:y=0:w=iw:h=ih:color=white:t=fill:enable='lt(mod(t,1),0.1)'")
    beep = "if(lt(mod(t\\,1)\\,0.1)\\,0.7*sin(2*PI*1000*t)\\,0)"
    subprocess.run(["ffmpeg", "-hide_banner", "-loglevel", "error", "-y",
                    "-f", "lavfi", "-i", f"color=black:s=960x544:r={fps}:d={seconds}",
                    "-f", "lavfi", "-i", f"aevalsrc={beep}:s=48000:c=stereo:d={seconds}",
                    "-vf", vf, "-c:v", "libx264", "-preset", "veryfast", "-g", "60",
                    "-pix_fmt", "yuv420p", "-c:a", "pcm_s16le", path], check=True)


def start_time(path, stream):
    r = subprocess.run(["ffprobe", "-v", "error", "-select_streams", stream, "-show_entries",
                        "stream=start_time", "-of", "json", path],
                       capture_output=True, text=True, check=True)
    st = json.loads(r.stdout)["streams"]
    return float(st[0].get("start_time") or 0) if st else None


def flashes(path):
    """Times (s) where the picture turns bright after being dark."""
    r = subprocess.run(["ffprobe", "-v", "error", "-select_streams", "v:0", "-show_entries",
                        "frame=best_effort_timestamp_time", "-of", "csv=p=0", path],
                       capture_output=True, text=True, check=True)
    times = [float(x.split(",")[0]) for x in r.stdout.split() if x.split(",")[0] not in ("", "N/A")]
    raw = subprocess.run(["ffmpeg", "-v", "error", "-i", path, "-map", "0:v:0",
                          "-fps_mode", "passthrough", "-vf", f"scale={W}:{H},format=gray",
                          "-f", "rawvideo", "-"], capture_output=True, check=True).stdout
    size = W * H
    levels = [sum(raw[i:i + size]) / size for i in range(0, len(raw) - size + 1, size)]
    n = min(len(times), len(levels))
    out, bright = [], True
    for t, lv in zip(times[:n], levels[:n]):
        if not bright and lv > 128:
            out.append(t)
        bright = lv > 64 if bright else lv > 128
    return out


def beeps(path, rate=8000):
    """Times (s) where the sound starts after at least 0.5 s of quiet."""
    raw = subprocess.run(["ffmpeg", "-v", "error", "-i", path, "-map", "0:a:0", "-ac", "1",
                          "-ar", str(rate), "-f", "s16le", "-"], capture_output=True,
                         check=True).stdout
    samples = struct.unpack(f"<{len(raw) // 2}h", raw[:len(raw) // 2 * 2])
    t0 = start_time(path, "a:0") or 0
    step = rate // 1000                 # 1 ms windows
    out, quiet = [], 0
    for i in range(0, len(samples) - step, step):
        loud = max(abs(s) for s in samples[i:i + step]) > 3000
        if loud and quiet >= 500:
            out.append(t0 + i / rate)
        quiet = 0 if loud else quiet + 1
    return out


def measure(path):
    """{flashes, beeps, offsets_ms, median_ms} (median None: no pairs)."""
    f, b = flashes(path), beeps(path)
    offsets = []
    for t in f:
        near = [x - t for x in b if -0.4 <= x - t <= 0.6]
        if near:
            offsets.append(min(near, key=abs) * 1000)
    return {"flashes": len(f), "beeps": len(b), "offsets_ms": [round(o) for o in offsets],
            "median_ms": round(statistics.median(offsets)) if offsets else None}


def main():
    if len(sys.argv) not in (3, 4) or sys.argv[1] not in ("make", "measure"):
        print(__doc__.strip())
        return 2
    if sys.argv[1] == "make":
        make(sys.argv[2], fps=int(sys.argv[3]) if len(sys.argv) > 3 else 60)
        print(f"wrote {sys.argv[2]}")
    else:
        r = measure(sys.argv[2])
        print(f"{r['flashes']} flashes, {r['beeps']} beeps, offsets {r['offsets_ms']} ms")
        if r["median_ms"] is None:
            print("no flash with a beep near it")
            return 1
        print(f"sound after picture: {r['median_ms']:+d} ms (median)")
    return 0


if __name__ == "__main__":
    sys.exit(main())
