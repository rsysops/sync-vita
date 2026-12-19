#!/usr/bin/env python3
"""The cast over Wi-Fi's loss recovery, on the PC, without a Vita.

net_proto_test.py [--seconds S] [--quick]

Compiles the app's receiver (src/VitaCast/src/netrx.c) with gcc into a library
in a temporary folder, and runs vitactl.py's NetSender against it through a
simulated link that loses, delays, swaps or repeats datagrams; NACKs go back
through the same kind of link. The time is simulated: a run of 30 s takes about
a second. A cast's traffic: a picture every 1/60 s (16.7 KB at 8 Mbit/s, a
60 KB keyframe every second), 20 ms of sound every 20 ms.

Checks, for each case: every message comes out whole and in order, or is
counted lost just before the next one out, with video_lost set exactly when a
VIDEO message was among the lost ones. Then a table of what recovery costs at
the loss rates the Vita's Wi-Fi showed (docs/NOTES.md, "Cast over Wi-Fi").

Exit status 0 when every case passes.
"""
import argparse
import ctypes
import heapq
import os
import random
import statistics
import subprocess
import sys
import tempfile

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.join(HERE, "..")
sys.path.insert(0, os.path.join(ROOT, "src", "linux"))
import vitactl as v  # noqa: E402

SIZES_C = r"""
#include "netrx.h"
#define SZ(name, type) size_t name(void) { return sizeof(type); }
SZ(sz_netrx, struct netrx)
SZ(sz_net_hdr, struct net_hdr)
SZ(sz_net_frag, struct net_frag)
SZ(sz_net_nack, struct net_nack)
SZ(sz_net_pc_state, struct net_pc_state)
SZ(sz_net_report, struct net_report)
SZ(sz_net_input, struct net_input)
int piece_max(void) { return NET_PIECE_MAX; }
int giveup_us(void) { return NET_GIVEUP_US; }
"""


class Gap(ctypes.Structure):
    _fields_ = [("lost", ctypes.c_uint32), ("video_lost", ctypes.c_uint32)]


class Stats(ctypes.Structure):
    _fields_ = [(n, ctypes.c_uint32) for n in (
        "datagrams", "duplicates", "asked", "recovered", "given_up", "messages",
        "messages_lost", "video_gaps", "bad", "no_slot")]


def build(tmp):
    src = os.path.join(ROOT, "src", "VitaCast", "src")
    inc = os.path.join(ROOT, "src", "VitaSync", "include")
    sizes = os.path.join(tmp, "sizes.c")
    with open(sizes, "w") as f:
        f.write(SIZES_C)
    lib = os.path.join(tmp, "libnetrx.so")
    subprocess.run(["gcc", "-std=gnu11", "-Wall", "-Wextra", "-Werror", "-O2", "-shared",
                    "-fPIC", "-I", src, "-I", inc, os.path.join(src, "netrx.c"), sizes,
                    "-o", lib], check=True)
    c = ctypes.CDLL(lib)
    u64, u32, vp = ctypes.c_uint64, ctypes.c_uint32, ctypes.c_void_p
    for name, res, args in (
            ("netrx_mem_size", ctypes.c_size_t, []),
            ("netrx_init", ctypes.c_int, [vp, vp, ctypes.c_size_t]),
            ("netrx_set_rtt", None, [vp, u32]),
            ("netrx_datagram", None, [vp, ctypes.c_char_p, ctypes.c_uint, u64]),
            ("netrx_sent_up_to", None, [vp, u32, u64]),
            ("netrx_nack", ctypes.c_int, [vp, u64, vp]),
            ("netrx_next", ctypes.c_int, [vp, u64, vp, ctypes.c_uint, ctypes.POINTER(Gap)]),
            ("netrx_deadline", u64, [vp]),
            ("netrx_get_stats", None, [vp, ctypes.POINTER(Stats)])):
        fn = getattr(c, name)
        fn.restype, fn.argtypes = res, args
    for name in ("sz_netrx", "sz_net_hdr", "sz_net_frag", "sz_net_nack", "sz_net_pc_state",
                 "sz_net_report", "sz_net_input"):
        getattr(c, name).restype = ctypes.c_size_t
    return c


def check_sizes(c):
    """vitactl.py's mirror against the C structs."""
    want = {"sz_net_hdr": v.NET_HDR.size, "sz_net_frag": v.NET_FRAG_HDR.size,
            "sz_net_nack": v.NET_NACK_HDR.size + v.NET_NACK_RANGES * v.NET_NACK_RANGE.size,
            "sz_net_pc_state": v.NET_PC_STATE_S.size, "sz_net_report": v.NET_REPORT_S.size,
            "sz_net_input": v.NET_INPUT_S.size}
    bad = [f"{k}: C {getattr(c, k)()}, Python {n}" for k, n in want.items()
           if getattr(c, k)() != n]
    if c.piece_max() != v.NET_PIECE_MAX:
        bad.append(f"NET_PIECE_MAX: C {c.piece_max()}, Python {v.NET_PIECE_MAX}")
    return bad


class Link:
    """One direction: base delay, jitter that keeps the order, and a loss
    rule, drop(data, nth) -> bool. extra(data) adds delay (it may then be
    overtaken); dup is the chance of a datagram arriving twice."""

    def __init__(self, sim, deliver, one_way, rng, drop=None, extra=None, dup=0.0):
        self.sim, self.deliver, self.one_way, self.rng = sim, deliver, one_way, rng
        self.drop, self.extra, self.dup = drop, extra, dup
        self.last = 0.0
        self.n = 0
        self.lost = 0

    def send(self, data):
        self.n += 1
        if self.drop and self.drop(data, self.n):
            self.lost += 1
            return
        at = max(self.last, self.sim.now + self.one_way + self.rng.expovariate(1 / 0.0005))
        self.last = at
        if self.extra:
            at += self.extra(data)
        self.sim.at(at, self.deliver, data)
        if self.dup and self.rng.random() < self.dup:
            self.sim.at(at + 0.0002, self.deliver, data)


class Sim:
    def __init__(self):
        self.now = 0.0
        self.events = []
        self.n = 0

    def at(self, t, fn, *args):
        self.n += 1
        heapq.heappush(self.events, (t, self.n, fn, args))

    def run(self, until):
        while self.events and self.events[0][0] <= until:
            self.now, _, fn, args = heapq.heappop(self.events)
            fn(*args)


def frag_info(data):
    """(msg_seq, frag, frags, pkt, resent) of a FRAG datagram, else None."""
    p = v.net_parse(data)
    if not p or p[0] != v.NET_FRAG:
        return None
    seq, _, frag, frags = v.NET_FRAG_HDR.unpack_from(p[4])
    return seq, frag, frags, p[3], bool(p[1] & v.NET_F_RESENT)


def run_case(c, seconds=5.0, rtt=0.006, loss=0.0, back_loss=None, drop=None, back_drop=None,
             extra=None, dup=0.0, pace=v.NET_PACE_BPS, seed=1):
    """One simulated cast. Returns the result dict (see the checks in main)."""
    rng = random.Random(seed)
    sim = Sim()
    rx = ctypes.create_string_buffer(c.sz_netrx())
    mem = ctypes.create_string_buffer(c.netrx_mem_size())
    assert c.netrx_init(rx, mem, len(mem)) == 0
    c.netrx_set_rtt(rx, int(rtt * 1e6))
    out = ctypes.create_string_buffer(v.CAST_MSG_MAX)
    nack_buf = ctypes.create_string_buffer(v.NET_NACK_HDR.size +
                                           v.NET_NACK_RANGES * v.NET_NACK_RANGE.size)
    gap = Gap()
    sent = {}               # seq -> (type, message bytes, its last datagram first sent at)
    got = []                # (seq, at, gap.lost, gap.video_lost)
    bad = []
    state = {"pump_at": None, "wake_at": None, "nack_pkt": 0, "nacks": 0, "next_seq": 0}

    def us():
        return int(sim.now * 1e6)

    # ---- the Vita ----
    def vita_wake():
        state["wake_at"] = None
        vita_service()

    def vita_service():
        while True:
            n = c.netrx_next(rx, us(), out, len(out), ctypes.byref(gap))
            if n == 0:
                break
            if n < 0:
                bad.append("netrx_next: a message didn't fit")
                continue
            msg = out.raw[:n]
            seq = v.CAST_HDR.unpack_from(msg)[4]
            got.append((seq, sim.now, gap.lost, gap.video_lost))
            if seq not in sent or sent[seq][1] != msg:
                bad.append(f"message {seq}: not what was sent")
        k = c.netrx_nack(rx, us(), nack_buf)
        if k:
            payload = nack_buf.raw[:v.NET_NACK_HDR.size + k * v.NET_NACK_RANGE.size]
            back.send(v.net_datagram(v.NET_NACK, 0, 0, state["nack_pkt"], payload))
            state["nack_pkt"] += 1
            state["nacks"] += 1
        d = c.netrx_deadline(rx)
        if d != 2 ** 64 - 1:
            t = max(d / 1e6, sim.now + 0.0005)
            if state["wake_at"] is None or t < state["wake_at"]:
                state["wake_at"] = t
                sim.at(t, vita_wake)

    def vita_receive(data):
        p = v.net_parse(data)
        if p[0] == v.NET_FRAG:
            body = data[:-v.NET_MAC_SIZE]
            c.netrx_datagram(rx, body, len(body), us())
        elif p[0] == v.NET_PC_STATE:
            c.netrx_sent_up_to(rx, v.NET_PC_STATE_S.unpack_from(p[4])[1], us())
        vita_service()

    # ---- the PC ----
    def pc_send(data):
        info = frag_info(data)
        if info and not info[4]:
            seq, frag, frags = info[:3]
            if frag == frags - 1:
                t, msg, _ = sent[seq]
                sent[seq] = (t, msg, sim.now)
        fwd.send(data)

    sender = v.NetSender(pc_send, pace_bps=pace)

    def pump():
        state["pump_at"] = None
        nxt = sender.pump(sim.now)
        if nxt is not None:
            state["pump_at"] = nxt
            sim.at(nxt, pump)

    def kick():
        if state["pump_at"] is None:
            pump()

    def pc_receive(data):
        p = v.net_parse(data)
        if p and p[0] == v.NET_NACK:
            sender.nack(v.net_parse_nack(p[4]))
            kick()

    def queue(mtype, payload, flags=0):
        seq = sender.seq
        sender.queue_msg(mtype, payload, flags, pts_us=us())
        msg = v.CAST_HDR.pack(v.CAST_MSG_MAGIC, mtype, flags, 0, seq, len(payload), us()) + \
            payload
        sent[seq] = (mtype, msg, None)
        kick()

    def picture(n):
        if sim.now >= seconds:
            return
        size = 60000 if n % 60 == 0 else 16666
        queue(v.MSG_VIDEO, rng.randbytes(size), v.F_KEYFRAME if n % 60 == 0 else 0)
        sim.at(sim.now + 1 / 60, picture, n + 1)

    def sound():
        if sim.now >= seconds:
            return
        queue(v.MSG_AUDIO, rng.randbytes(v.CAST_AUDIO_BYTES))
        sim.at(sim.now + 0.02, sound)

    def pc_state():
        sender.pc_state()
        if sim.now < seconds + 0.5:
            sim.at(sim.now + 0.1, pc_state)

    back_rng = random.Random(seed + 1)
    rand_drop = (lambda d, n: rng.random() < loss) if loss else None
    fwd = Link(sim, vita_receive, rtt / 2, rng, drop or rand_drop, extra, dup)
    bl = loss if back_loss is None else back_loss
    back = Link(sim, pc_receive, rtt / 2, back_rng,
                back_drop or ((lambda d, n: back_rng.random() < bl) if bl else None))

    queue(v.MSG_CONFIG, v.CAST_CONFIG.pack(960, 544, 60, 2, 48000, 80, 0))
    sim.at(0.0, picture, 0)
    sim.at(0.003, sound)
    sim.at(0.05, pc_state)
    sim.run(seconds + 1.0)

    st = Stats()
    c.netrx_get_stats(rx, ctypes.byref(st))
    return {"sent": sent, "got": got, "bad": bad, "stats": st, "sender": sender,
            "fwd_lost": fwd.lost, "fwd_n": fwd.n, "nacks": state["nacks"], "rtt": rtt}


def verify(r, expect_lost=None, video_lost_seqs=(), audio_lost_seqs=()):
    """The checks; returns a list of failures."""
    errs = list(r["bad"])
    sent, got = r["sent"], r["got"]
    prev = -1
    for seq, _, lost, vlost in got:
        if seq <= prev:
            errs.append(f"message {seq} after {prev}: out of order")
        skipped = list(range(prev + 1, seq))
        if lost != len(skipped):
            errs.append(f"message {seq}: {lost} said lost before it, {len(skipped)} skipped")
        want_v = any(sent[s][0] == v.MSG_VIDEO for s in skipped)
        if bool(vlost) != want_v:
            errs.append(f"message {seq}: video_lost {vlost}, skipped {skipped}")
        prev = seq
    missing_tail = [s for s in sent if s > prev]
    if missing_tail:
        errs.append(f"messages never handed on nor counted lost: {missing_tail[:5]}...")
    lost = sum(g[2] for g in got)
    if expect_lost is not None and lost != expect_lost:
        errs.append(f"{lost} messages lost, {expect_lost} expected")
    out_seqs = {g[0] for g in got}
    for s in video_lost_seqs:
        if s in out_seqs:
            errs.append(f"video message {s} came out, though every copy of a piece was lost")
    for s in audio_lost_seqs:
        if s in out_seqs:
            errs.append(f"sound message {s} came out, though every copy of a piece was lost")
    return errs


def delays(r):
    """ms from a message's last datagram first leaving the PC, plus one way,
    to its coming out of netrx."""
    one_way = r["rtt"] / 2
    return [(at - r["sent"][seq][2] - one_way) * 1000 for seq, at, _, _ in got_of(r)]


def got_of(r):
    return [g for g in r["got"] if r["sent"][g[0]][2] is not None]


def pct(xs, p):
    s = sorted(xs)
    return s[min(len(s) - 1, int(round(p / 100 * (len(s) - 1))))] if s else float("nan")


def first_of(r_sent_types, mtype, after):
    return next(s for s, t in sorted(r_sent_types.items()) if s > after and t == mtype)


def main():
    ap = argparse.ArgumentParser(description=__doc__.split("\n")[0])
    ap.add_argument("--seconds", type=float, default=30, help="the loss-rate table's runs")
    ap.add_argument("--quick", action="store_true", help="the cases only, no table")
    a = ap.parse_args()

    with tempfile.TemporaryDirectory(prefix="netrx-") as tmp:
        c = build(tmp)
        failures = 0

        def case(name, errs, r=None, note=""):
            nonlocal failures
            extra = ""
            if r:
                st = r["stats"]
                extra = (f"  [{r['fwd_lost']} of {r['fwd_n']} lost on the way, "
                         f"{st.asked} asked again, {st.recovered} recovered, "
                         f"{st.messages_lost} messages lost]")
            print(f"{'ok  ' if not errs else 'FAIL'} {name}{extra}{note}")
            for e in errs[:8]:
                print(f"       {e}")
            failures += bool(errs)

        case("sizes: vitactl.py's NET_* match net_proto.h", check_sizes(c))

        r = run_case(c)
        case("no loss", verify(r, expect_lost=0) +
             ([f"{r['nacks']} NACKs sent"] if r["nacks"] else []), r)

        r = run_case(c, loss=0.05, seed=2)
        case("5 % lost both ways", verify(r, expect_lost=0), r)

        r = run_case(c, drop=lambda d, n: 1000 <= n % 1500 < 1010, seed=3)
        case("10 in a row lost, every 1500", verify(r, expect_lost=0), r)

        first_nacks = {"left": 3}

        def drop_nack(d, n):
            if first_nacks["left"]:
                first_nacks["left"] -= 1
                return True
            return False
        r = run_case(c, loss=0.02, back_drop=drop_nack, seed=4)
        case("the first NACKs lost too", verify(r, expect_lost=0), r)

        # Every copy of one piece lost: a picture's, then a sound message's.
        probe = run_case(c, seconds=2, seed=5)
        types = {s: t for s, (t, _, _) in probe["sent"].items()}
        vseq = first_of(types, v.MSG_VIDEO, 30)
        aseq = first_of(types, v.MSG_AUDIO, 60)

        def kill(seqs):
            def drop(d, n):
                info = frag_info(d)
                return bool(info) and info[0] in seqs and info[1] == 0
            return drop
        r = run_case(c, seconds=2, drop=kill({vseq}), seed=5)
        lag = max((at - r["sent"][s][2]) * 1000 for s, at, _, _ in got_of(r) if s == vseq + 1)
        case(f"every copy lost: picture {vseq}", verify(r, expect_lost=1,
                                                       video_lost_seqs=[vseq]), r,
             f"  (the next out {lag:.0f} ms after it left)")
        r = run_case(c, seconds=2, drop=kill({aseq}), seed=5)
        case(f"every copy lost: sound {aseq} (no keyframe wait)",
             verify(r, expect_lost=1, audio_lost_seqs=[aseq]), r)

        last = {"pkt": None}

        def drop_tail(d, n):
            info = frag_info(d)
            # The last piece of the last message, first copy only.
            if info and not info[4] and info[1] == info[2] - 1:
                last["pkt"] = info[3]
            return False
        r = run_case(c, seconds=1, drop=drop_tail, seed=6)
        tail = last["pkt"]
        r = run_case(c, seconds=1, seed=6,
                     drop=lambda d, n: bool(frag_info(d)) and frag_info(d)[3] == tail
                     and not frag_info(d)[4])
        case("the last datagram of the last message lost",
             verify(r, expect_lost=0) + ([] if r["stats"].recovered >= 1 else
                                         ["not recovered (PC_STATE's frag_next)"]), r)

        r = run_case(c, seed=7, extra=lambda d: 0.0015 if (frag_info(d) or (0,) * 4)[3] % 97 == 0
                     else 0.0)
        case("datagrams overtaken", verify(r, expect_lost=0), r)

        r = run_case(c, seed=8, dup=0.05)
        case("5 % arrive twice", verify(r, expect_lost=0) +
             ([] if r["stats"].duplicates else ["no duplicate counted"]), r)

        # Asked for, then pushed out of the history before the pace let it go (a
        # long pause of the Wi-Fi): skipped, where it used to stop the cast.
        out = []
        snd = v.NetSender(out.append, pace_bps=v.NET_PACE_BPS)
        snd.queue_msg(v.MSG_AUDIO, bytes(v.CAST_AUDIO_BYTES))
        while snd.queue:
            snd.pump(len(out) * 0.01)
        snd.nack([(0, 2)])
        for _ in range(v.NET_HISTORY):
            snd.queue_msg(v.MSG_AUDIO, b"x")
        snd.queue_msg(v.MSG_VIDEO, bytes(v.NET_PIECE_MAX))
        first, t = len(out), 10.0
        try:
            while (snd.queue or snd.again) and t < 20:
                t = snd.pump(t) or t
            pkts = [frag_info(d)[3] for d in out[first:]]
            errs = [] if pkts == list(range(5, snd.pkt)) else [f"sent {pkts[:8]}..."]
        except KeyError as e:
            errs = [f"KeyError {e}"]
        case("asked for, but no longer kept: skipped", errs)

        if not a.quick:
            print(f"\nRecovery at the Vita's loss rates ({a.seconds:g} s each, both ways, "
                  "paced at 20 Mbit/s): ms from a message's last datagram leaving (plus "
                  "one way) to its coming out")
            print(f"{'lost':>6} {'rtt':>5} | {'asked':>6} {'msgs lost':>9} {'video gaps':>10} | "
                  f"{'median':>6} {'99 %':>6} {'max':>6} | {'pictures delayed':>16}")
            for rtt in (0.004, 0.010):
                for loss in (0.0025, 0.01, 0.03, 0.06):
                    r = run_case(c, seconds=a.seconds, rtt=rtt, loss=loss, seed=11)
                    errs = verify(r)
                    st = r["stats"]
                    ds = delays(r)
                    late = sum(1 for (seq, *_), d in zip(got_of(r), ds)
                               if d > 2 and r["sent"][seq][0] == v.MSG_VIDEO)
                    pics = sum(1 for t, _, _ in r["sent"].values() if t == v.MSG_VIDEO)
                    print(f"{loss * 100:5.2f}% {rtt * 1000:3.0f}ms | {st.asked:6d} "
                          f"{st.messages_lost:9d} {st.video_gaps:10d} | "
                          f"{statistics.median(ds):6.1f} {pct(ds, 99):6.1f} {max(ds):6.1f} | "
                          f"{late:6d} of {pics} >2 ms" + ("  FAIL" if errs else ""))
                    for e in errs[:3]:
                        print(f"       {e}")
                    failures += bool(errs)
        print("\nall passed" if not failures else f"\n{failures} failed")
        return 1 if failures else 0


if __name__ == "__main__":
    sys.exit(main())
