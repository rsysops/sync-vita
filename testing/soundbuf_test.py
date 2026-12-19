#!/usr/bin/env python3
"""What the app plays of the PC's sound, on the PC, without a Vita.

soundbuf_test.py

Compiles src/VitaCast/src/soundbuf.c with gcc into a library in a temporary
folder. Pushes sound as the app's reader would, 20 ms at a time, with pauses and
losses, pulls it as the audio thread does, 5.3 ms at a time, and checks what
comes out: the same samples as the player it replaced while nothing runs
dry, then no silence in short gaps, no clicks, and the reserve back.

Exit status 0 when every case passes.
"""
import array
import ctypes
import math
import os
import random
import subprocess
import sys
import tempfile

ROOT = os.path.join(os.path.dirname(os.path.abspath(__file__)), "..")
RATE, GRAIN, MSG = 48000, 256, 960
MS = RATE // 1000

# The player before soundbuf.c (audio.c up to 2.0.0-dev of 2026-12-19), without the
# Vita's calls.
OLD_C = r"""
#include <string.h>
#include "soundbuf.h"
#define GRAIN 256
#define RING 48000
static int16_t ring[RING * 2];
static uint32_t head, tail;
static unsigned int target;
static int playing;
static int32_t avg64;
size_t sz_soundbuf(void) { return sizeof(struct soundbuf); }
size_t at_stats(void) { return offsetof(struct soundbuf, st); }
void set_target(struct soundbuf *sb, unsigned int t) { sb->target = t; }
void old_init(unsigned int t) { head = tail = 0; playing = 0; avg64 = 0; target = t; }
void old_push(const int16_t *in, unsigned int n)
{
	for (unsigned int i = 0; i < n; i++, tail++)
		memcpy(&ring[(tail % RING) * 2], &in[i * 2], 4);
}
void old_pull(int16_t *out)
{
	unsigned int lv = tail - head, t = target, avg, take = GRAIN, i, c;

	if (!playing && lv >= t && lv >= GRAIN) { playing = 1; avg64 = (int32_t)lv * 64; }
	if (playing && lv < GRAIN) playing = 0;
	if (!playing) { memset(out, 0, GRAIN * 4); return; }
	if (lv > t + 7200) { head += lv - t; lv = t; avg64 = (int32_t)lv * 64; }
	avg64 += (int32_t)lv - avg64 / 64;
	avg = (unsigned int)(avg64 / 64);
	if (avg > t + 720 && lv >= GRAIN + 1) take = GRAIN + 1;
	else if (avg + 720 < t) take = GRAIN - 1;
	for (i = 0; i < GRAIN; i++) {
		uint32_t pos = (uint32_t)(((uint64_t)i * (take - 1) << 16) / (GRAIN - 1));
		uint32_t a, b;
		int64_t frac;

		if (take == GRAIN) pos = i << 16;
		a = (head + (pos >> 16)) % RING;
		b = (a + 1) % RING;
		frac = pos & 0xFFFF;
		for (c = 0; c < 2; c++) {
			int32_t sa = ring[a * 2 + c], sb = ring[b * 2 + c];
			out[i * 2 + c] = (int16_t)(sa + (int32_t)(((sb - sa) * frac) >> 16));
		}
	}
	head += take;
}
"""


class Stats(ctypes.Structure):
    _fields_ = [(n, ctypes.c_uint32) for n in (
        "underruns", "bridged", "silent", "trimmed", "padded", "overflows")]


def build(tmp):
    src = os.path.join(ROOT, "src", "VitaCast", "src")
    old = os.path.join(tmp, "old.c")
    with open(old, "w") as f:
        f.write("#include <stddef.h>\n" + OLD_C)
    lib = os.path.join(tmp, "libsoundbuf.so")
    subprocess.run(["gcc", "-std=gnu11", "-Wall", "-Wextra", "-Werror", "-O2", "-shared", "-fPIC",
                    "-I", src, os.path.join(src, "soundbuf.c"), old, "-o", lib], check=True)
    c = ctypes.CDLL(lib)
    c.sz_soundbuf.restype = c.at_stats.restype = ctypes.c_size_t
    c.soundbuf_level.restype = ctypes.c_uint
    return c


class Player:
    """The new player, or the old one, over the same calls."""

    def __init__(self, c, target_ms=80, old=False):
        self.c, self.old = c, old
        self.out = ctypes.create_string_buffer(GRAIN * 4)
        if old:
            c.old_init(target_ms * MS)
        else:
            self.sb = ctypes.create_string_buffer(c.sz_soundbuf())
            c.soundbuf_init(self.sb, target_ms * MS)
            self.st = Stats.from_buffer(self.sb, c.at_stats())

    def push(self, pcm):
        if self.old:
            self.c.old_push(pcm, len(pcm) // 4)
        else:
            self.c.soundbuf_push(self.sb, pcm, len(pcm) // 4)

    def pull(self):
        if self.old:
            self.c.old_pull(self.out)
        else:
            self.c.soundbuf_pull(self.sb, self.out)
        return self.out.raw

    def flush(self):
        self.c.soundbuf_flush(self.sb)

    def level_ms(self):
        return self.c.soundbuf_level(self.sb) / MS


def tone(n, hz=440, amp=9000):
    a = array.array("h")
    for i in range(n):
        s = int(amp * math.sin(2 * math.pi * hz * i / RATE))
        a.extend((s, s))
    return a.tobytes()


def music(n, seed=1):
    """Chords of plucked notes, over a little noise; different on each side."""
    rng = random.Random(seed)
    notes = [(k * RATE // 4, 110 * 2 ** (rng.choice((0, 3, 5, 7, 10, 12, 15, 19)) / 12),
              rng.random()) for k in range(n * 4 // RATE + 1) for _ in range(3)]
    left, right = [0.0] * n, [0.0] * n
    for at, hz, pan in notes:
        for i in range(at, min(n, at + RATE // 2)):
            t = (i - at) / RATE
            s = 5000 * math.exp(-5 * t) * min(1, t * 200) * (
                math.sin(2 * math.pi * hz * t) + .4 * math.sin(4 * math.pi * hz * t))
            left[i] += s * pan
            right[i] += s * (1 - pan)
    a = array.array("h")
    for x, y in zip(left, right):
        e = rng.gauss(0, 60)
        a.extend((max(-32768, min(32767, int(x + e))), max(-32768, min(32767, int(y + e)))))
    return a.tobytes()


def arrivals(pcm, pauses=(), lost=(), drift=1.0):
    """[(time in frames, bytes)] of the messages. pauses: (from, ms), during
    which nothing comes, then all of it. lost: message numbers."""
    out = []
    for k in range(len(pcm) // (MSG * 4)):
        t = (k + 1) * MSG * drift
        for at, ms in pauses:
            if at * MS <= t < (at + ms) * MS:
                t = (at + ms) * MS
        if k not in lost:
            out.append((t, pcm[k * MSG * 4:(k + 1) * MSG * 4]))
    return out


def play(p, msgs, until=None, at=None):
    """Plays it all; at: {grain number: function}. The samples out."""
    out, t, i, g = bytearray(), 0, 0, 0
    until = until or msgs[-1][0]
    while t < until:
        while i < len(msgs) and msgs[i][0] <= t:
            p.push(msgs[i][1])
            i += 1
        if at and g in at:
            at[g]()
        out += p.pull()
        t += GRAIN
        g += 1
    return array.array("h", bytes(out))


def silence_ms(out, after_ms=200, quiet=40, at_least_ms=2):
    """ms of silence after the start, in stretches of at_least_ms."""
    total = run = 0
    for i in range(after_ms * MS * 2, len(out), 2):
        if abs(out[i]) <= quiet and abs(out[i + 1]) <= quiet:
            run += 1
        else:
            total += run if run >= at_least_ms * MS else 0
            run = 0
    return (total + (run if run >= at_least_ms * MS else 0)) / MS


def biggest_step(out, after_ms=200):
    """The biggest jump between two samples, either side."""
    i = after_ms * MS * 2
    return max(abs(a - b) for a, b in zip(out[i:], out[i + 2:]))


def main():
    with tempfile.TemporaryDirectory(prefix="soundbuf-") as tmp:
        c = build(tmp)
        failures = 0

        def case(name, ok, note=""):
            nonlocal failures
            failures += not ok
            print(f"{'ok  ' if ok else 'FAIL'}  {name}{': ' if note else ''}{note}")

        tune, beep = music(12 * RATE), tone(6 * RATE)

        for name, drift in (("", 1.0), (", the PC's clock 0.05 % fast", .9995),
                            (", 0.05 % slow", 1.0005)):
            msgs = arrivals(tune * 5, drift=drift)
            new = Player(c)
            a, b = play(new, msgs), play(Player(c, old=True), msgs)
            case(f"a minute without a gap: the old player's samples{name}",
                 a == b and not new.st.underruns,
                 f"{new.st.trimmed} trimmed, {new.st.padded} padded")

        clean = {n: biggest_step(play(Player(c), arrivals(s)))
                 for n, s in (("tone", beep), ("music", tune))}
        for name, s in (("tone", beep), ("music", tune)):
            for gap in (20, 40, 60):
                # 80 ms are held back: they run out gap ms before the rest comes
                # (up to 20 more: a message's length). What a pause leaves over
                # the 80 ms spares the next one, so not all of them run dry.
                pauses = [(k * 1000 + 10 + 7 * k, 80 + gap) for k in range(1, len(s) // 4 // RATE)]
                new = Player(c)
                out = play(new, arrivals(s, pauses))
                was = silence_ms(play(Player(c, old=True), arrivals(s, pauses)))
                quiet, step = silence_ms(out), biggest_step(out)
                case(f"{name}, {gap} ms short, {len(pauses)} times",
                     new.st.underruns and step <= 1.5 * clean[name]
                     and quiet <= {20: 0, 40: was / 5, 60: was / 3}[gap],
                     f"dry {new.st.underruns} times, {quiet:.0f} ms of silence ({was:.0f} before), biggest step {step} "
                     f"({clean[name]} without a gap)")

        new = Player(c)
        out = play(new, arrivals(beep, [(2000, 380)]))
        quiet = silence_ms(out)
        case("300 ms short: silent once the repeat has faded", 225 <= quiet <= 285,
             f"{quiet:.0f} ms")
        case("then back without a click", biggest_step(out) <= 1.5 * clean["tone"],
             f"biggest step {biggest_step(out)}")

        new = Player(c)
        levels = []
        play(new, arrivals(tune, lost=(100, 101, 102)),
             at={g: lambda: levels.append(new.level_ms()) for g in range(375, 2250)})
        low = min(levels[:200])
        back = next((i for i, _ in enumerate(levels) if i > 60
                     and sum(levels[i:i + 40]) / 40 >= 80 - 26), None)
        case("60 ms lost for good: the reserve is back within 6 s",
             back is not None and back * GRAIN / RATE <= 6,
             f"down to {low:.0f} ms, back after {back * GRAIN / RATE if back else -1:.1f} s, "
             f"{new.st.underruns} times dry")

        new = Player(c)
        half = arrivals(beep[:3 * RATE * 4])
        out = play(new, half, until=5 * RATE, at={int(3 * RATE / GRAIN): new.flush})
        case("a stop: silence, nothing repeated",
             not any(out[int(3.01 * RATE) * 2:]) and not new.st.bridged)

        new = Player(c)
        out = play(new, arrivals(tune[:MSG * 4 * 4]) + [(RATE, b"")], until=RATE)
        case("dry right after the start: no crash", new.st.underruns == 1)

        new = Player(c, target_ms=20)
        out = play(new, arrivals(tune))
        case("the shortest --av-offset, 20 ms", new.st.underruns <= 3,
             f"{new.st.underruns} times dry")

        print("\nall passed" if not failures else f"\n{failures} failed")
        return 1 if failures else 0


if __name__ == "__main__":
    sys.exit(main())
