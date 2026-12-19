#!/usr/bin/env python3
"""The cast over Wi-Fi's pairing and sessions, on the PC, without a Vita.

net_sec_test.py [--quick]

Compiles the app's side (src/VitaCast/src/netsec.c) with gcc into a library in
a temporary folder and runs vitactl.py's side (NetPair, NetHello, NetSession,
PairStore) against it, datagram by datagram. netsec.c uses libsodium: its
headers come from the vitasdk Docker image (the same the app builds with), or
from the folder in SODIUM_INCLUDE, and the library is this PC's libsodium.

Checks: X25519 against RFC 7748 and against libsodium; a whole pairing, and
every way one must fail (wrong code, refused, tampered answers, a man in the
middle, not on the idle screen, busy, timeout, cancelled); sessions (keys
equal on both sides, MACs checked both ways, bad MAC, flipped bytes,
reflected datagrams, an old session's, replays); paired.bin and paired.json.

--quick skips the 1000 rounds of RFC 7748's iterated X25519 (a few seconds).
Exit status 0 when every case passes.
"""
import argparse
import ctypes
import glob
import os
import stat
import struct
import subprocess
import sys
import tempfile
import traceback

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.join(HERE, "..")
sys.path.insert(0, os.path.join(ROOT, "src", "linux"))
import vitactl as v  # noqa: E402

VITASDK_IMAGE = "vitasdk/vitasdk:2026.08"
# Without the -dev package there's no libsodium.so to link with -lsodium.
LIBSODIUM = next(iter(sorted(glob.glob("/lib/x86_64-linux-gnu/libsodium.so.*") +
                             glob.glob("/usr/lib64/libsodium.so.*"))), "-lsodium")

HELPERS_C = r"""
#include <string.h>
#include <sodium.h>
#include "netsec.h"
#define SZ(name, type) size_t name(void) { return sizeof(type); }
SZ(ns_size, struct netsec)
SZ(sz_net_probe, struct net_probe)
SZ(sz_net_announce, struct net_announce)
SZ(sz_net_pair_start, struct net_pair_start)
SZ(sz_net_pair_commit, struct net_pair_commit)
SZ(sz_net_pair_fail, struct net_pair_fail)
SZ(sz_net_hello, struct net_hello)
SZ(sz_net_hello_ok, struct net_hello_ok)
SZ(sz_netsec_paired, struct netsec_paired)
void ns_stats(const struct netsec *s, struct netsec_stats *o) { *o = s->st; }
int ns_pair_state(const struct netsec *s) { return s->pair.state; }
int ns_pair_reason(const struct netsec *s) { return s->pair.reason; }
uint32_t ns_cur_id(const struct netsec *s) { return s->cur.id; }
uint32_t ns_next_id(const struct netsec *s) { return s->next.id; }
void ns_cur_ks(const struct netsec *s, uint8_t *o) { memcpy(o, s->cur.ks, 32); }
void ns_paired(const struct netsec *s, void *o) { memcpy(o, &s->paired, sizeof(s->paired)); }
int t_x25519(uint8_t *q, const uint8_t *n, const uint8_t *p)
{ return crypto_scalarmult_curve25519(q, n, p); }
void t_x25519_base(uint8_t *q, const uint8_t *n) { crypto_scalarmult_curve25519_base(q, n); }
"""

EV_SHOW_CODE, EV_ASK, EV_PAIRED, EV_PAIR_FAILED = 0x01, 0x02, 0x04, 0x08
EV_SESSION, EV_BYE, EV_SAVE = 0x10, 0x20, 0x40
PAIR_NONE, PAIR_COMMITTED, PAIR_REVEALED, PAIR_ASKING, PAIR_DONE, PAIR_FAILED = range(6)
E_CODE, E_REFUSED, E_TIMEOUT, E_NOT_IDLE, E_BUSY, E_CANCELLED = 1, 2, 3, 4, 5, 6
PAIRED_S = struct.Struct("<II8s")       # magic, next_order, vita_id
PC_S = struct.Struct("<8s32s32sI")      # pc_id, name, key, order
SEC = 1_000_000
RNDFN = ctypes.CFUNCTYPE(None, ctypes.c_void_p, ctypes.c_size_t)


class Stats(ctypes.Structure):
    _fields_ = [(n, ctypes.c_uint32) for n in (
        "bad", "bad_mac", "replayed", "reflected", "wrong_session", "not_paired", "probes",
        "hellos", "sessions", "pairings", "pairings_failed")]


def sodium_headers(tmp):
    """libsodium's headers, as vitasdk has them; or those of the folder in
    SODIUM_INCLUDE, on a PC without Docker."""
    if os.environ.get("SODIUM_INCLUDE"):
        return os.environ["SODIUM_INCLUDE"]
    inc = os.path.join(tmp, "sodium-include")
    os.makedirs(inc)
    tar = subprocess.run(["docker", "run", "--rm", VITASDK_IMAGE, "sh", "-c",
                          "tar -C $VITASDK/arm-vita-eabi/include -c sodium.h sodium"],
                         check=True, capture_output=True).stdout
    subprocess.run(["tar", "-x", "-C", inc], input=tar, check=True)
    return inc


def build(tmp):
    src = os.path.join(ROOT, "src", "VitaCast", "src")
    inc = os.path.join(ROOT, "src", "VitaSync", "include")
    helpers = os.path.join(tmp, "helpers.c")
    with open(helpers, "w") as f:
        f.write(HELPERS_C)
    lib = os.path.join(tmp, "libnetsec.so")
    subprocess.run(["gcc", "-std=gnu11", "-Wall", "-Wextra", "-Werror", "-O2", "-shared",
                    "-fPIC", "-I", sodium_headers(tmp), "-I", src, "-I", inc,
                    os.path.join(src, "netsec.c"), helpers, LIBSODIUM, "-o", lib], check=True)
    c = ctypes.CDLL(lib)
    u64, u32, vp, sz = ctypes.c_uint64, ctypes.c_uint32, ctypes.c_void_p, ctypes.c_size_t
    pint, psz, pu64 = ctypes.POINTER(ctypes.c_int), ctypes.POINTER(sz), ctypes.POINTER(u64)
    for name, res, args in (
            ("netsec_init", ctypes.c_int, [vp, RNDFN, ctypes.c_char_p, ctypes.c_char_p, sz]),
            ("netsec_set_idle", None, [vp, ctypes.c_int]),
            ("netsec_set_busy", None, [vp, ctypes.c_int]),
            ("netsec_receive", ctypes.c_int, [vp, ctypes.c_char_p, sz, u64, u64, vp, psz, pint]),
            ("netsec_user", ctypes.c_int, [vp, ctypes.c_int, u64, vp, psz, pu64]),
            ("netsec_tick", ctypes.c_int, [vp, u64, vp, psz, pu64]),
            ("netsec_seal", sz, [vp, ctypes.c_uint8, ctypes.c_uint8, u32, ctypes.c_char_p, sz,
                                 vp]),
            ("netsec_code", u32, [vp]),
            ("netsec_pair_name", ctypes.c_char_p, [vp]),
            ("netsec_forget", ctypes.c_int, [vp, ctypes.c_char_p]),
            ("ns_stats", None, [vp, ctypes.POINTER(Stats)]),
            ("ns_pair_state", ctypes.c_int, [vp]),
            ("ns_pair_reason", ctypes.c_int, [vp]),
            ("ns_cur_id", u32, [vp]),
            ("ns_next_id", u32, [vp]),
            ("ns_cur_ks", None, [vp, vp]),
            ("ns_paired", None, [vp, vp]),
            ("t_x25519", ctypes.c_int, [vp, ctypes.c_char_p, ctypes.c_char_p]),
            ("t_x25519_base", None, [vp, ctypes.c_char_p])):
        fn = getattr(c, name)
        fn.restype, fn.argtypes = res, args
    for name in ("ns_size", "sz_net_probe", "sz_net_announce", "sz_net_pair_start",
                 "sz_net_pair_commit", "sz_net_pair_fail", "sz_net_hello", "sz_net_hello_ok",
                 "sz_netsec_paired"):
        getattr(c, name).restype = sz
    return c


def c_x25519(c, k, u=None):
    out = ctypes.create_string_buffer(32)
    if u is None:
        c.t_x25519_base(out, k)
    elif c.t_x25519(out, k, u) != 0:
        return None
    return out.raw


class Vita:
    """netsec.c as the app would drive it, with the time in microseconds."""

    def __init__(self, c, file=None, idle=True):
        self.c = c
        self.s = ctypes.create_string_buffer(c.ns_size())
        self.rnd = RNDFN(lambda p, n: ctypes.memmove(p, os.urandom(n), n))
        ver = v.CAST_VERSION.pack(321, 0, b"2.1.0-dev", b"2.1.0-dev+test")
        self.init_events = c.netsec_init(self.s, self.rnd, ver, file, len(file) if file else 0)
        c.netsec_set_idle(self.s, idle)
        self.now = SEC
        self.out = ctypes.create_string_buffer(v.NET_DGRAM_MAX)

    def recv(self, data, frm=1):
        """(taken, answer or None, events)"""
        n, ev = ctypes.c_size_t(), ctypes.c_int()
        taken = self.c.netsec_receive(self.s, data, len(data), frm, self.now, self.out,
                                      ctypes.byref(n), ctypes.byref(ev))
        return taken, (self.out.raw[:n.value] or None), ev.value

    def user(self, yes):
        n, to = ctypes.c_size_t(), ctypes.c_uint64()
        ev = self.c.netsec_user(self.s, yes, self.now, self.out, ctypes.byref(n), ctypes.byref(to))
        return self.out.raw[:n.value] or None, ev, to.value

    def tick(self):
        n, to = ctypes.c_size_t(), ctypes.c_uint64()
        ev = self.c.netsec_tick(self.s, self.now, self.out, ctypes.byref(n), ctypes.byref(to))
        return self.out.raw[:n.value] or None, ev, to.value

    def idle(self, idle):
        self.c.netsec_set_idle(self.s, idle)

    def seal(self, dtype, pkt, payload, flags=0):
        n = self.c.netsec_seal(self.s, dtype, flags, pkt, payload, len(payload), self.out)
        return self.out.raw[:n] if n else None

    def stats(self):
        st = Stats()
        self.c.ns_stats(self.s, ctypes.byref(st))
        return {k: getattr(st, k) for k, _ in Stats._fields_}

    def state(self):
        return self.c.ns_pair_state(self.s)

    def reason(self):
        return self.c.ns_pair_reason(self.s)

    def code(self):
        return "%06d" % self.c.netsec_code(self.s)

    def cur_id(self):
        return self.c.ns_cur_id(self.s)

    def cur_ks(self):
        out = ctypes.create_string_buffer(32)
        self.c.ns_cur_ks(self.s, out)
        return out.raw

    def paired_bytes(self):
        out = ctypes.create_string_buffer(self.c.sz_netsec_paired())
        self.c.ns_paired(self.s, out)
        return out.raw

    def paired(self):
        """(vita_id, {pc_id: (name, key, order)})"""
        raw = self.paired_bytes()
        _, _, vita_id = PAIRED_S.unpack_from(raw)
        pcs = {}
        for i in range(4):
            pc_id, name, key, order = PC_S.unpack_from(raw, PAIRED_S.size + i * PC_S.size)
            if order:
                pcs[pc_id] = (v.net_text(name), key, order)
        return vita_id, pcs


def dtype_of(data):
    return v.net_parse(data)[0] if data else None


def pair(vita, pc_id=None, name=b"test-pc", frm=1, yes=True):
    """A whole pairing. Returns (NetPair, Vita's events seen)."""
    p = v.NetPair(pc_id or os.urandom(8), name)
    seen = 0
    _, ans, ev = vita.recv(p.start(), frm)
    seen |= ev
    nxt = p.take(ans)
    _, ans, ev = vita.recv(nxt, frm)
    seen |= ev
    assert p.take(ans) is None
    conf = p.confirm(vita.code())
    assert conf is not None, "the code the Vita shows doesn't match"
    _, ans, ev = vita.recv(conf, frm)
    seen |= ev
    assert ans is None
    ans, ev, to = vita.user(yes)
    seen |= ev
    assert to == frm
    p.take(ans)
    return p, seen


def hello(vita, pc_id, key, frm=1):
    """A session opened and switched to (a PC_STATE passed)."""
    h = v.NetHello(pc_id, key)
    _, ans, _ = vita.recv(h.datagram(), frm)
    sess = h.take(ans)
    assert sess is not None
    taken, _, ev = vita.recv(sess.seal(v.NET_PC_STATE, 0, 0, v.NET_PC_STATE_S.pack(0, 0, 0, 0)),
                             frm)
    assert taken == 1 and ev & EV_SESSION, (taken, ev)
    return h, sess


def expect_fail(fn, text):
    try:
        fn()
    except v.NetPairError as e:
        assert text in str(e), str(e)
        return
    raise AssertionError(f"no NetPairError ({text})")


# ---- cases ----

def case_sizes(c, _):
    want = {"sz_net_probe": v.NET_PROBE_S.size, "sz_net_announce": v.NET_ANNOUNCE_S.size,
            "sz_net_pair_start": v.NET_PAIR_START_S.size,
            "sz_net_pair_commit": v.NET_PAIR_COMMIT_S.size,
            "sz_net_pair_fail": v.NET_PAIR_FAIL_S.size, "sz_net_hello": v.NET_HELLO_S.size,
            "sz_net_hello_ok": v.NET_HELLO_OK_S.size,
            "sz_netsec_paired": PAIRED_S.size + 4 * PC_S.size}
    bad = [f"{k}: C {getattr(c, k)()}, Python {n}" for k, n in want.items()
           if getattr(c, k)() != n]
    assert not bad, "; ".join(bad)


def case_rfc7748(c, opts):
    h = bytes.fromhex
    assert v.x25519(h("a546e36bf0527c9d3b16154b82465edd62144c0ac1fc5a18506a2244ba449ac4"),
                    h("e6db6867583030db3594c1a424b15f7c726624ec26b3353b10a903a6d0ab1c4c")) == \
        h("c3da55379de9c6908e94ea4df28d084f32eccf03491c71f754b4075577a28552")
    a = h("77076d0a7318a57d3c16c17251b26645df4c2f87ebc0992ab177fba51db92c2a")
    b = h("5dab087e624a8a4b79e17f8b83800ee66f3bb1292618b6fd1c2f8b27ff88e0eb")
    pa, pb = v.x25519(a), v.x25519(b)
    assert pa == h("8520f0098930a754748b7ddcb43ef75a0dbf3a0d26381af4eba4a98eaa9b4e6a")
    assert pb == h("de9edb7d7b7dc1b4d35b61c2ece435373f8343c85b78674dadfc7e146f882b4f")
    shared = h("4a5d9d5ba4ce2de1728e3bf480350f25e07e21c947d19e3376f09b3c1e161742")
    assert v.x25519(a, pb) == shared and v.x25519(b, pa) == shared
    k = u = (9).to_bytes(32, "little")
    want = {1: "422c8e7a6227d7bca1350b3e2bb7279f7897b87bb6854b783c60e80311ae3079",
            1000: "684cf59ba83309552800ef566f2f4d3c1c3887c49360e3875f2eb94d99532c51"}
    for i in range(1, 2 if opts.quick else 1001):
        k, u = v.x25519(k, u), k
        if i in want:
            assert k == h(want[i]), f"iteration {i}"


def case_x25519_vs_libsodium(c, _):
    for _ in range(32):
        k, u = os.urandom(32), os.urandom(32)
        assert v.x25519(k) == c_x25519(c, k)
        cu = c_x25519(c, k, u)
        if cu is not None:
            assert v.x25519(k, u) == cu


def case_pairing(c, _):
    vita = Vita(c)
    assert vita.init_events & EV_SAVE       # no paired.bin: a new vita_id
    pc_id = os.urandom(8)
    p = v.NetPair(pc_id, b"my-pc")
    start = p.start()
    _, commit, ev = vita.recv(start)
    assert dtype_of(commit) == v.NET_PAIR_COMMIT and ev == 0
    assert vita.recv(start)[1] == commit    # the same START: the same answer
    nonce = p.take(commit)
    assert dtype_of(nonce) == v.NET_PAIR_NONCE
    _, reveal, ev = vita.recv(nonce)
    assert dtype_of(reveal) == v.NET_PAIR_REVEAL and ev == EV_SHOW_CODE
    assert vita.recv(nonce)[1] == reveal and vita.recv(start)[1] is None   # late START: nothing
    assert p.take(reveal) is None
    assert p.code == vita.code() and len(p.code) == 6
    assert c.netsec_pair_name(vita.s) == b"my-pc"
    conf = p.confirm(" ".join(p.code[:3]) + p.code[3:])   # spaces typed: ignored
    _, ans, ev = vita.recv(conf)
    assert ans is None and ev == EV_ASK and vita.state() == PAIR_ASKING
    assert vita.recv(conf)[1] is None       # waiting for the user: no answer yet
    done, ev, to = vita.user(True)
    assert ev == EV_PAIRED | EV_SAVE and to == 1 and dtype_of(done) == v.NET_PAIR_DONE
    assert not p.done
    p.take(done)
    assert p.done
    assert vita.recv(conf)[1] == done       # DONE lost: CONFIRM again, DONE again
    vita_id, pcs = vita.paired()
    assert p.vita_id == vita_id and pcs[pc_id][1] == p.key and pcs[pc_id][0] == "my-pc"
    st = vita.stats()
    assert st["pairings"] == 1 and st["pairings_failed"] == 0


def case_wrong_code(c, _):
    vita = Vita(c)
    p = v.NetPair(os.urandom(8), b"pc")
    p.take(vita.recv(p.take(vita.recv(p.start())[1]))[1])
    wrong = "%06d" % ((int(vita.code()) + 1) % 1000000)
    assert p.confirm(wrong) is None and p.confirm("") is None
    _, ans, ev = vita.recv(p.cancel())
    assert ev == EV_PAIR_FAILED and vita.reason() == E_CANCELLED
    expect_fail(lambda: p.take(ans), "cancelled")
    assert vita.paired()[1] == {}


def case_refused(c, _):
    vita = Vita(c)
    expect = None
    try:
        pair(vita, yes=False)
    except v.NetPairError as e:
        expect = str(e)
    assert expect and "refused" in expect, expect
    assert vita.reason() == E_REFUSED and vita.paired()[1] == {}


def case_tampered(c, _):
    for what in ("pkb", "nb"):
        vita = Vita(c)
        p = v.NetPair(os.urandom(8), b"pc")
        commit = vita.recv(p.start())[1]
        if what == "pkb":
            d = bytearray(commit)
            d[v.NET_HDR.size + 8] ^= 1                  # PKb's first byte
            commit = bytes(d)
        reveal = vita.recv(p.take(commit))[1]
        if what == "nb":
            d = bytearray(reveal)
            d[v.NET_HDR.size] ^= 1
            reveal = bytes(d)
        expect_fail(lambda: p.take(reveal), "commitment")


def case_bad_confirm(c, _):
    vita = Vita(c)
    p = v.NetPair(os.urandom(8), b"pc")
    p.take(vita.recv(p.take(vita.recv(p.start())[1]))[1])
    forged = v.net_datagram(v.NET_PAIR_CONFIRM, 0, 0, 0, os.urandom(16))
    _, ans, ev = vita.recv(forged)
    assert ev == EV_PAIR_FAILED and not ev & EV_ASK and vita.reason() == E_CODE
    expect_fail(lambda: p.take(ans), "didn't match")
    assert vita.user(True)[1] == 0 and vita.paired()[1] == {}


def case_man_in_the_middle(c, _):
    """Someone answers the PC as the Vita and the Vita as the PC: each side
    ends with a different code, so the code the Vita shows is refused on the
    PC (a match would take one chance in a million)."""
    vita = Vita(c)
    pc = v.NetPair(os.urandom(8), b"pc")
    mallory_to_vita = v.NetPair(pc.pc_id, b"pc")            # Mallory as the PC
    mallory_sk, mallory_nb = os.urandom(32), os.urandom(16)  # Mallory as the Vita
    mallory_pk = v.x25519(mallory_sk)
    # The Vita commits first; Mallory must commit to the PC before seeing Na.
    commit_v = vita.recv(mallory_to_vita.start())[1]
    mallory_to_vita.take(commit_v)
    fake_commit = v.net_datagram(v.NET_PAIR_COMMIT, 0, 0, 0, v.NET_PAIR_COMMIT_S.pack(
        vita.paired()[0], mallory_pk, v.net_hash(mallory_pk + pc.pka + mallory_nb)))
    na = pc.take(fake_commit)
    reveal_v = vita.recv(v.net_datagram(v.NET_PAIR_NONCE, 0, 0, 0, v.net_parse(na)[4]))[1]
    mallory_to_vita.take(reveal_v)
    pc.take(v.net_datagram(v.NET_PAIR_REVEAL, 0, 0, 0, mallory_nb))
    assert pc.code != vita.code()
    assert pc.confirm(vita.code()) is None


def case_not_idle_busy(c, _):
    vita = Vita(c, idle=False)
    p = v.NetPair(os.urandom(8), b"pc")
    expect_fail(lambda: p.take(vita.recv(p.start())[1]), "home screen")
    vita.idle(True)
    vita.recv(p.start(), frm=1)
    other = v.NetPair(os.urandom(8), b"other")
    expect_fail(lambda: other.take(vita.recv(other.start(), frm=2)[1]), "another PC")
    assert vita.state() == PAIR_COMMITTED   # the first goes on


def case_timeout(c, _):
    vita = Vita(c)
    p = v.NetPair(os.urandom(8), b"pc")
    p.take(vita.recv(p.take(vita.recv(p.start())[1]))[1])
    vita.now += 119 * SEC
    assert vita.tick() == (None, 0, 0)
    vita.now += 2 * SEC
    ans, ev, to = vita.tick()
    assert ev == EV_PAIR_FAILED and to == 1 and vita.reason() == E_TIMEOUT
    expect_fail(lambda: p.take(ans), "in time")
    vita.now += 121 * SEC
    vita.tick()
    assert vita.state() == PAIR_NONE        # forgotten after a while
    # Leaving the idle screen cancels.
    p = v.NetPair(os.urandom(8), b"pc")
    p.take(vita.recv(p.start())[1])
    vita.idle(False)
    ans, ev, _ = vita.tick()
    assert ev == EV_PAIR_FAILED and vita.reason() == E_CANCELLED


def case_announce(c, _):
    vita = Vita(c)
    p, _ = pair(vita)
    a = v.net_parse_announce(vita.recv(v.net_probe(p.pc_id))[1])
    assert a["paired"] and a["pairing_open"] and not a["busy"]
    assert a["vita_id"] == p.vita_id and a["app"] == "2.1.0-dev+test"
    assert not v.net_parse_announce(vita.recv(v.net_probe(os.urandom(8)))[1])["paired"]
    vita.idle(False)
    assert not v.net_parse_announce(vita.recv(v.net_probe(p.pc_id))[1])["pairing_open"]


def case_hello_not_paired(c, _):
    vita = Vita(c)
    h = v.NetHello(os.urandom(8), os.urandom(32))
    ans = vita.recv(h.datagram())[1]
    expect_fail(lambda: h.take(ans), "isn't paired")
    assert vita.stats()["not_paired"] == 1 and vita.cur_id() == 0


def case_hello_bad_mac(c, _):
    vita = Vita(c)
    p, _ = pair(vita)
    h = v.NetHello(p.pc_id, os.urandom(32))     # the wrong key
    assert vita.recv(h.datagram())[1] is None
    assert vita.stats()["bad_mac"] == 1 and c.ns_next_id(vita.s) == 0


def case_session(c, _):
    vita = Vita(c)
    p, _ = pair(vita)
    h = v.NetHello(p.pc_id, p.key)
    ans = vita.recv(h.datagram())[1]
    assert vita.recv(h.datagram())[1] == ans    # the same HELLO: the same answer
    sess = h.take(ans)
    assert sess.vita_id == p.vita_id
    assert sess.version == {"plugin": "2.1.0-dev", "build": 321, "app": "2.1.0-dev+test"}
    assert vita.cur_id() == 0                   # not until a datagram passes
    out = []
    frag = v.NetSender(out.append, session=sess.session, pace_bps=0, mac=sess.mac)
    frag.queue_msg(v.MSG_AUDIO, b"x" * 3000)
    frag.pump(0)
    taken, _, ev = vita.recv(out[0])
    assert taken == 1 and ev == EV_SESSION and vita.cur_id() == sess.session
    assert vita.cur_ks() == sess.ks             # the same key on both sides
    for d in out[1:]:
        assert vita.recv(d)[0] == 1
    # The Vita's datagrams, checked on the PC.
    rep = vita.seal(v.NET_REPORT, 0, bytes(v.NET_REPORT_S.size))
    assert sess.open(rep)[0] == v.NET_REPORT
    assert sess.open(rep) is None and sess.replayed == 1        # the same again
    inp = vita.seal(v.NET_INPUT, 5, bytes(v.NET_INPUT_S.size))
    assert sess.open(inp)[2] == 5
    assert sess.open(vita.seal(v.NET_INPUT, 4, bytes(v.NET_INPUT_S.size))) is None
    assert sess.open(vita.seal(v.NET_INPUT, 6, bytes(v.NET_INPUT_S.size)))[2] == 6
    assert sess.replayed == 2
    assert vita.seal(v.NET_FRAG, 0, b"") is None    # a PC -> Vita type: not sealed


def case_tampering(c, _):
    vita = Vita(c)
    p, _ = pair(vita)
    _, sess = hello(vita, p.pc_id, p.key)
    st0 = vita.stats()
    good = sess.seal(v.NET_PC_STATE, 0, 1, v.NET_PC_STATE_S.pack(0, 7, 0, 0))
    for i in (0, 4, 5, 9, 13, 20, len(good) - 1):
        d = bytearray(good)
        d[i] ^= 0x10
        assert vita.recv(bytes(d))[0] == 0, f"byte {i} flipped, taken"
    st = vita.stats()
    refused = sum(st[k] - st0[k] for k in ("bad", "bad_mac", "reflected", "wrong_session"))
    assert refused == 7, st
    assert vita.recv(good)[0] == 1
    assert vita.recv(good)[0] == 0 and vita.stats()["replayed"] == 1
    # Reflected: the Vita's own datagram sent back to it, and the PC's to the PC.
    rep = vita.seal(v.NET_REPORT, 0, bytes(v.NET_REPORT_S.size))
    assert vita.recv(rep)[0] == 0 and vita.stats()["reflected"] == st["reflected"] + 1
    assert sess.open(good) is None and sess.reflected == 1
    d = bytearray(rep)
    d[-1] ^= 1
    assert sess.open(bytes(d)) is None and sess.bad_mac == 1


def case_old_session(c, _):
    vita = Vita(c)
    p, _ = pair(vita)
    h1, s1 = hello(vita, p.pc_id, p.key)
    old = s1.seal(v.NET_PC_STATE, 0, 5, v.NET_PC_STATE_S.pack(0, 0, 0, 0))
    # The PC starts again: a new HELLO. The old session holds until the new
    # one's first datagram.
    h2 = v.NetHello(p.pc_id, p.key)
    s2 = h2.take(vita.recv(h2.datagram())[1])
    assert vita.cur_id() == s1.session and vita.recv(old)[0] == 1
    # A replay of the first HELLO meanwhile: answered, but cuts nothing.
    vita.recv(h1.datagram())
    assert vita.cur_id() == s1.session
    taken, _, ev = vita.recv(s2.seal(v.NET_PC_STATE, 0, 0, v.NET_PC_STATE_S.pack(0, 0, 0, 0)))
    assert taken == 1 and ev == EV_SESSION and vita.cur_id() == s2.session
    old2 = s1.seal(v.NET_PC_STATE, 0, 6, v.NET_PC_STATE_S.pack(0, 0, 0, 0))
    w = vita.stats()["wrong_session"]
    assert vita.recv(old2)[0] == 0 and vita.stats()["wrong_session"] == w + 1
    # Its BYE ends it.
    taken, _, ev = vita.recv(s2.seal(v.NET_BYE, 0, 0, b""))
    assert taken == 0 and ev == EV_BYE and vita.cur_id() == 0


def case_busy(c, _):
    vita = Vita(c)
    a, _ = pair(vita, frm=1)
    vita.now += SEC
    b, _ = pair(vita, frm=2)
    hello(vita, a.pc_id, a.key, frm=1)
    hb = v.NetHello(b.pc_id, b.key)
    expect_fail(lambda: hb.take(vita.recv(hb.datagram(), frm=2)[1]), "another PC")
    assert v.net_parse_announce(vita.recv(v.net_probe(b.pc_id), frm=2)[1])["busy"]
    vita.now += 3 * SEC                         # A silent for 3 s: B may take over
    hello(vita, b.pc_id, b.key, frm=2)


def case_busy_usb(c, _):
    """A USB cast holds the stream: HELLO answered BUSY, ANNOUNCE says so;
    the session in use isn't cut; free again after."""
    vita = Vita(c)
    p, _ = pair(vita)
    _, sess = hello(vita, p.pc_id, p.key)
    c.netsec_set_busy(vita.s, 1)
    h = v.NetHello(p.pc_id, p.key)
    expect_fail(lambda: h.take(vita.recv(h.datagram())[1]), "another PC")
    assert v.net_parse_announce(vita.recv(v.net_probe(p.pc_id))[1])["busy"]
    assert vita.recv(sess.seal(v.NET_PC_STATE, 0, 1, v.NET_PC_STATE_S.pack(0, 0, 0, 0)))[0] == 1
    c.netsec_set_busy(vita.s, 0)
    assert not v.net_parse_announce(vita.recv(v.net_probe(p.pc_id))[1])["busy"]
    hello(vita, p.pc_id, p.key)


def case_paired_file(c, _):
    vita = Vita(c)
    pcs = []
    for i in range(5):
        vita.now += SEC
        p, ev = pair(vita, name=f"pc{i}".encode(), frm=10 + i)
        assert ev & EV_SAVE
        pcs.append(p)
    vita_id, stored = vita.paired()
    assert pcs[0].pc_id not in stored, "the oldest stays"
    assert {p.pc_id for p in pcs[1:]} == set(stored)
    raw = vita.paired_bytes()
    again = Vita(c, raw)
    assert again.init_events == 0 and again.paired() == (vita_id, stored)
    # The fifth PC's session works after a reload; the first isn't paired.
    hello(again, pcs[4].pc_id, pcs[4].key)
    h = v.NetHello(pcs[0].pc_id, pcs[0].key)
    expect_fail(lambda: h.take(again.recv(h.datagram())[1]), "isn't paired")
    # Pairing again replaces that PC's key, not another's.
    p, _ = pair(again, pc_id=pcs[2].pc_id, name=b"pc2-again")
    _, stored2 = again.paired()
    assert len(stored2) == 4 and stored2[p.pc_id][1] == p.key and stored2[p.pc_id][0] == "pc2-again"
    assert again.cur_id() != 0      # pcs[4]'s session, untouched
    # Forget one.
    assert c.netsec_forget(again.s, pcs[4].pc_id) == EV_SAVE and again.cur_id() == 0
    assert len(again.paired()[1]) == 3
    # A damaged file: a new vita_id, nothing paired.
    bad = Vita(c, raw[:-1])
    assert bad.init_events == EV_SAVE and bad.paired()[1] == {} and bad.paired()[0] != vita_id


def case_pair_store(c, _):
    with tempfile.TemporaryDirectory() as tmp:
        path = os.path.join(tmp, "sub", "paired.json")
        st = v.PairStore(path)
        pc_id = st.pc_id
        assert len(pc_id) == 8 and v.PairStore(path).pc_id == pc_id
        vita = Vita(c)
        p, _ = pair(vita, pc_id=pc_id)
        st.add(p.vita_id, p.key, "192.168.1.50")
        assert stat.S_IMODE(os.stat(path).st_mode) == 0o600
        again = v.PairStore(path)
        key, e = again.get(p.vita_id)
        assert key == p.key and e["address"] == "192.168.1.50"
        hello(vita, again.pc_id, key)
        again.remember_address(p.vita_id, "192.168.1.51")
        assert v.PairStore(path).get(p.vita_id)[1]["address"] == "192.168.1.51"
        assert again.forget(p.vita_id) and v.PairStore(path).get(p.vita_id) is None
        assert not os.path.exists(path + ".tmp")


def case_garbage(c, _):
    """Short, long, or random datagrams: dropped and counted, never a crash."""
    vita = Vita(c)
    p, _ = pair(vita)
    hello(vita, p.pc_id, p.key)
    for n in (0, 1, 15, 31, 32, 100, 1400, 1401, 2000):
        vita.recv(os.urandom(n))
    for t in list(range(0x00, 0x20)) + list(range(0x80, 0xA0)):
        for n in (0, 4, 16, 28, 76, 200):
            vita.recv(v.net_datagram(t, 0, 0, 0, os.urandom(n)))
    st = vita.stats()
    assert st["bad"] > 0 and vita.cur_id() != 0


CASES = [
    ("sizes: C and Python agree", case_sizes),
    ("X25519: RFC 7748 vectors", case_rfc7748),
    ("X25519: Python = libsodium", case_x25519_vs_libsodium),
    ("pairing: whole, answers repeated", case_pairing),
    ("pairing: wrong code typed, cancelled", case_wrong_code),
    ("pairing: circle on the Vita", case_refused),
    ("pairing: PKb or Nb tampered", case_tampered),
    ("pairing: forged CONFIRM", case_bad_confirm),
    ("pairing: man in the middle", case_man_in_the_middle),
    ("pairing: not idle, busy", case_not_idle_busy),
    ("pairing: timeout, idle screen left", case_timeout),
    ("PROBE / ANNOUNCE", case_announce),
    ("HELLO: PC not paired", case_hello_not_paired),
    ("HELLO: bad MAC", case_hello_bad_mac),
    ("session: keys, MACs both ways, replays", case_session),
    ("session: flipped bytes, reflected", case_tampering),
    ("session: old session, replayed HELLO, BYE", case_old_session),
    ("session: busy with another PC", case_busy),
    ("session: busy with a USB cast", case_busy_usb),
    ("paired.bin: five PCs, reload, forget", case_paired_file),
    ("paired.json", case_pair_store),
    ("garbage datagrams", case_garbage),
]


def main():
    ap = argparse.ArgumentParser(description=__doc__.split("\n")[0])
    ap.add_argument("--quick", action="store_true", help="skip RFC 7748's 1000 rounds")
    opts = ap.parse_args()
    with tempfile.TemporaryDirectory() as tmp:
        c = build(tmp)
        failed = 0
        for name, fn in CASES:
            try:
                fn(c, opts)
                print(f"ok    {name}")
            except AssertionError as e:
                failed += 1
                line = traceback.extract_tb(e.__traceback__)[-1].lineno
                print(f"FAIL  {name} (line {line}): {e}")
        print(f"\n{len(CASES) - failed} of {len(CASES)} passed")
        return 1 if failed else 0


if __name__ == "__main__":
    sys.exit(main())
