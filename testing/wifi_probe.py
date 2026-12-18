#!/usr/bin/env python3
"""How the Vita's Wi-Fi carries a cast, before casting over it.

wifi_probe.py VITA_IP rtt    [--seconds S] [--every MS] [--uplink US]
wifi_probe.py VITA_IP stream [--seconds S] [--bitrate 8M] [--fps 60] [--key BYTES]
                             [--pace MBIT] [--uplink US]

Needs VitaSync Cast built with `./build-cast.sh NETPROBE=1`, open on the Vita
(its screen shows its address). Nothing is cast: the app answers this script
(src/VitaCast/src/netprobe.c).

rtt     a small packet every --every ms (20): the round trip, and how much later
        than the quickest each packet reached the Vita (the one-way delay above
        its floor). With Wi-Fi power saving, both should show steps of ~100 ms.
stream  pictures as a cast sends them: --bitrate a second at --fps, cut in
        datagrams of 1400 bytes, and once a second a keyframe of --key bytes
        (60000). The Vita answers each picture's last datagram; a small echo
        every 100 ms gives the floor. Shows when each picture had fully arrived,
        above the floor, and the datagrams lost. --pace MBIT spreads each
        picture's datagrams at that rate instead of sending them at once.

--uplink US: the Vita also sends a small packet every US microseconds (as its
controls would), to see whether that keeps its Wi-Fi awake; their spacing on
arrival is shown.

The Vita's clock and the PC's are not set to each other: one-way delays are
given above the smallest one seen, which is what the lag adds to that floor.
"""
import argparse
import socket
import statistics
import struct
import threading
import time

PORT = 1337     # the first the app could bind: ports from 40000 up are refused (EACCES)
MAGIC = 0x504E5356
ECHO, DATA, UPLINK, RESET, CLOCK, PRIO = 1, 2, 3, 4, 5, 6
ECHO_REPLY, DATA_REPLY, TICK = 0x81, 0x82, 0x83
F_REPLY = 0x01
HDR = struct.Struct("<IBBHIIQ")             # magic, type, flags, reserved, seq, arg, pc_us
REPLY = struct.Struct("<IBBHIIQQIIQ")       # header, vita_us, received, frame_pieces, bytes
DGRAM = 1400


def now_us():
    return time.monotonic_ns() // 1000


def parse_rate(text):
    mult = {"k": 1e3, "K": 1e3, "m": 1e6, "M": 1e6}
    return int(float(text[:-1]) * mult[text[-1]]) if text[-1] in mult else int(text)


def pct(values, p):
    if not values:
        return float("nan")
    s = sorted(values)
    return s[min(len(s) - 1, int(round(p / 100 * (len(s) - 1))))]


def summary(name, values, unit="ms"):
    if not values:
        print(f"  {name}: none")
        return
    print(f"  {name}: min {min(values):.1f}, median {pct(values, 50):.1f}, "
          f"90% {pct(values, 90):.1f}, 99% {pct(values, 99):.1f}, "
          f"max {max(values):.1f} {unit} ({len(values)})")


class Probe:
    def __init__(self, ip, port):
        self.addr = (ip, port)
        self.sock = socket.socket(socket.AF_INET, socket.SOCK_DGRAM)
        self.sock.setsockopt(socket.SOL_SOCKET, socket.SO_SNDBUF, 1 << 20)
        self.sock.setsockopt(socket.SOL_SOCKET, socket.SO_RCVBUF, 1 << 20)
        self.sock.bind(("", 0))
        self.sock.settimeout(0.2)
        self.seq = 0
        self.lock = threading.Lock()
        self.echoes = []        # (pc_tx, pc_rx, vita_rx, seq)
        self.frames = []        # (frame, vita_rx of its last datagram, pieces, pc_rx)
        self.ticks = []         # (pc_rx, vita_tx)
        self.last_received = 0
        self.stopping = False
        self.thread = threading.Thread(target=self._rx, daemon=True)
        self.thread.start()

    def send(self, ptype, arg=0, flags=0, size=HDR.size, pc_us=None):
        pc_us = now_us() if pc_us is None else pc_us
        data = HDR.pack(MAGIC, ptype, flags, 0, self.seq, arg, pc_us)
        if size > len(data):
            data += bytes(size - len(data))
        self.sock.sendto(data, self.addr)
        self.seq = (self.seq + 1) & 0xFFFFFFFF
        return pc_us

    def _rx(self):
        while not self.stopping:
            try:
                data, _ = self.sock.recvfrom(2048)
            except socket.timeout:
                continue
            at = now_us()
            if len(data) < REPLY.size:
                continue
            (magic, ptype, _, _, seq, arg, pc_us, vita_us, received, pieces,
             _) = REPLY.unpack_from(data)
            if magic != MAGIC:
                continue
            with self.lock:
                self.last_received = received
                if ptype == ECHO_REPLY:
                    self.echoes.append((pc_us, at, vita_us, seq))
                elif ptype == DATA_REPLY:
                    self.frames.append((arg, vita_us, pieces, at))
                elif ptype == TICK:
                    self.ticks.append((at, vita_us))

    def request(self, ptype, arg=0, tries=10):
        """A packet that must be answered (UPLINK, RESET, a last ECHO)."""
        for _ in range(tries):
            with self.lock:
                n = len(self.echoes)
            self.send(ptype, arg)
            t = time.monotonic() + 0.3
            while time.monotonic() < t:
                with self.lock:
                    if len(self.echoes) > n:
                        return True
                time.sleep(0.005)
        raise SystemExit(f"no answer from {self.addr[0]}:{self.addr[1]}: is the NETPROBE "
                         "build of VitaSync Cast open on the Vita?")

    def stop(self):
        self.stopping = True
        self.thread.join()


def floor_offset(echoes):
    """The smallest vita_rx - pc_tx: the one-way floor (and the clocks' offset)."""
    return min(v - t for t, _, v, _ in echoes)


def report_ticks(ticks):
    if len(ticks) < 2:
        return
    gaps = [(b[0] - a[0]) / 1000 for a, b in zip(ticks, ticks[1:])]
    late = [(pc - v) for pc, v in ticks]
    base = min(late)
    print(f"Vita -> PC packets ({len(ticks)}):")
    summary("spacing on arrival", gaps)
    summary("one-way above the floor", [(x - base) / 1000 for x in late])


def run_rtt(p, seconds, every_ms):
    p.echoes.clear()
    end = time.monotonic() + seconds
    sent = 0
    while time.monotonic() < end:
        p.send(ECHO)
        sent += 1
        time.sleep(every_ms / 1000)
    time.sleep(0.5)
    with p.lock:
        echoes = list(p.echoes)
    print(f"echo every {every_ms} ms for {seconds} s: {len(echoes)} of {sent} answered")
    if not echoes:
        return
    base = floor_offset(echoes)
    summary("round trip", [(rx - tx) / 1000 for tx, rx, _, _ in echoes])
    summary("PC -> Vita above the floor", [(v - tx - base) / 1000 for tx, _, v, _ in echoes])


def run_stream(p, seconds, bitrate, fps, key, pace_mbit):
    p.request(RESET)
    with p.lock:
        p.echoes.clear()
        p.frames.clear()
    frame_bytes = max(DGRAM, bitrate // 8 // fps)
    period = 1 / fps
    sent_frames, sent_dgrams, first_tx = {}, 0, {}
    t0 = time.monotonic()
    next_echo = t0
    n = 0
    while True:
        due = t0 + n * period
        now = time.monotonic()
        if due - t0 >= seconds:
            break
        if due > now:
            time.sleep(due - now)
        size = key if n % fps == 0 else frame_bytes
        count = -(-size // DGRAM)
        first_tx[n] = now_us()
        start = time.perf_counter()
        for i in range(count):
            if pace_mbit:
                at = start + i * DGRAM * 8 / (pace_mbit * 1e6)
                while time.perf_counter() < at:
                    pass
            last = i == count - 1
            p.send(DATA, arg=n, flags=F_REPLY if last else 0, size=DGRAM)
        sent_frames[n] = count
        sent_dgrams += count
        if time.monotonic() >= next_echo:
            p.send(ECHO)
            next_echo += 0.1
        n += 1
    time.sleep(0.5)
    p.request(ECHO)
    with p.lock:
        echoes, frames, received = list(p.echoes), list(p.frames), p.last_received
    lost = sent_dgrams - received
    print(f"stream: {n} pictures ({frame_bytes} bytes, keyframe {key} every {fps}), "
          f"{bitrate / 1e6:g} Mbit/s, " +
          (f"paced at {pace_mbit:g} Mbit/s" if pace_mbit else "datagrams sent at once"))
    print(f"  datagrams: {sent_dgrams} sent, {received} received, {lost} lost "
          f"({100 * lost / max(1, sent_dgrams):.2f} %)")
    whole = [f for f in frames if f[2] == sent_frames.get(f[0])]
    print(f"  pictures whole: {len(whole)} of {n}; last datagram never answered: "
          f"{n - len(frames)}")
    # How many datagrams the broken pictures lost (those whose last one came):
    # one at a time can be mended by one parity datagram, several cannot.
    short = {}
    for f, _, pieces, _ in frames:
        missing = sent_frames.get(f, pieces) - pieces
        if missing > 0:
            short[missing] = short.get(missing, 0) + 1
    if short:
        print("  broken pictures by datagrams missing: " +
              ", ".join(f"{k}: {short[k]}" for k in sorted(short)))
    base = floor_offset(echoes)
    keys = [(v - first_tx[f] - base) / 1000 for f, v, _, _ in whole if f % fps == 0]
    others = [(v - first_tx[f] - base) / 1000 for f, v, _, _ in whole if f % fps]
    summary("picture fully on the Vita, above the floor", others)
    summary("keyframe fully on the Vita, above the floor", keys)
    summary("round trip of the echoes during the stream",
            [(rx - tx) / 1000 for tx, rx, _, _ in echoes])


def main():
    ap = argparse.ArgumentParser(description=__doc__.split("\n")[0])
    ap.add_argument("ip")
    ap.add_argument("test", choices=("rtt", "stream"))
    ap.add_argument("--port", type=int, default=PORT, help="as the app's screen shows")
    ap.add_argument("--seconds", type=float, default=20)
    ap.add_argument("--every", type=float, default=20, help="rtt: ms between echoes")
    ap.add_argument("--uplink", type=int, default=0, help="Vita -> PC packet every US")
    ap.add_argument("--bitrate", default="8M")
    ap.add_argument("--fps", type=int, default=60)
    ap.add_argument("--key", type=int, default=60000)
    ap.add_argument("--pace", type=float, default=0, help="stream: Mbit/s, 0: at once")
    a = ap.parse_args()
    p = Probe(a.ip, a.port)
    try:
        p.request(UPLINK, a.uplink)
        with p.lock:
            p.ticks.clear()
        if a.test == "rtt":
            run_rtt(p, a.seconds, a.every)
        else:
            run_stream(p, a.seconds, parse_rate(a.bitrate), a.fps, a.key, a.pace)
        with p.lock:
            ticks = list(p.ticks)
        report_ticks(ticks)
    finally:
        try:
            p.request(UPLINK, 0, tries=3)
        except SystemExit:
            pass
        p.stop()


if __name__ == "__main__":
    main()
