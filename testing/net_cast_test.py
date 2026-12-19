#!/usr/bin/env python3
"""vitactl.py's side of the cast over Wi-Fi, on the PC, without a Vita.

net_cast_test.py [NAME...]     (the cases whose name contains one of NAME)

Plays a fake Vita on localhost, on the app's own receiver and sessions
(src/VitaCast/src/netrx.c and netsec.c, built as net_proto_test.py and
net_sec_test.py do), and runs against it what `cast start` uses: the search,
the pairing, and the link (VitaCastNet). Also the Vita's controls as HID
reports (CastHidState): the plugin's rules, ported from cast.c; the report
descriptor against the plugin's; and, where /dev/uhid may be opened, the real
device (CastHid) and what the kernel makes of it.

Exit status 0 when every case passes.
"""
import argparse
import contextlib
import ctypes
import io
import os
import random
import select
import socket
import struct
import subprocess
import sys
import tempfile
import threading
import time
import traceback

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.join(HERE, "..")
sys.path.insert(0, HERE)
sys.path.insert(0, os.path.join(ROOT, "src", "linux"))
import hid_events  # noqa: E402
import js_events  # noqa: E402
import net_proto_test as proto  # noqa: E402
import net_sec_test as sec  # noqa: E402
import vitactl as v  # noqa: E402

LOCAL = "127.0.0.1"
USB_STATS = {"protocol", "online", "app", "transfers", "bytes", "errors", "last_error", "queued",
             "bad", "dropped_full", "dropped_no_app", "app_stats", "choice"}
AU_KEY = v.AUD + b"\x10\x00\x00\x01\x65"
AU_P = v.AUD + b"\x30\x00\x00\x01\x41"
AU_SWEEP = v.AUD + b"\x30\x00\x00\x01\x67\x00\x00\x01\x68\x00\x00\x01\x06\x00\x00\x01\x41"


def wait_for(cond, seconds=3.0):
    end = time.monotonic() + seconds
    while time.monotonic() < end:
        if cond():
            return True
        time.sleep(0.005)
    return bool(cond())


class FakeVita(threading.Thread):
    """The app's network side: netsec.c and netrx.c behind a UDP socket."""

    def __init__(self, libs, loss=0.0, seed=1):
        super().__init__(daemon=True)
        self.sec, self.rxlib = libs
        self.vita = sec.Vita(self.sec)
        self.rx = ctypes.create_string_buffer(self.rxlib.sz_netrx())
        self.mem = ctypes.create_string_buffer(self.rxlib.netrx_mem_size())
        self.buf = ctypes.create_string_buffer(v.CAST_MSG_MAX)
        self.sock = socket.socket(socket.AF_INET, socket.SOCK_DGRAM)
        self.sock.setsockopt(socket.SOL_SOCKET, socket.SO_RCVBUF, 1 << 20)
        self.sock.bind((LOCAL, 0))
        self.port = self.sock.getsockname()[1]
        self.lock = threading.RLock()
        self.loss, self.rng = loss, random.Random(seed)
        self.lose_first = set()     # message types whose first message never arrives
        self.blocked = set()        # FRAG numbers that never arrive
        self.answer = True          # to "Pair with ...?"
        self.code = None
        self.deaf = False           # no answer to anything, as with the app closed
        self.peer = None
        self.msgs, self.gaps = [], []       # (session, type, seq, payload); (lost, video_lost)
        self.marks = []             # (session, F_KEYFRAME), one for each VIDEO message
        self.last = {}
        self.choice = (0, 0)
        self.sessions = self.byes = 0
        self.wheel_fine = None
        self.pkt = {}
        self.stopping = False
        self.start()

    def now(self):
        return time.monotonic_ns() // 1000

    def run(self):
        next_report = 0
        while not self.stopping:
            r, _, _ = select.select([self.sock], [], [], 0.002)
            with self.lock:
                if r:
                    data, addr = self.sock.recvfrom(2048)
                    if not self.deaf:
                        self.take(data, addr)
                if self.peer and not self.deaf:
                    self.receive()
                    if time.monotonic() >= next_report:
                        next_report = time.monotonic() + 0.05
                        self.report()

    def lost(self, data):
        if data[4] != v.NET_FRAG:
            return False
        _, _, _, pkt, payload = v.net_parse(data)
        _, _, frag, _ = v.NET_FRAG_HDR.unpack_from(payload)
        mtype = payload[v.NET_FRAG_HDR.size + 4]
        if frag == 0 and mtype in self.lose_first:
            self.lose_first.remove(mtype)
            self.blocked.add(pkt)
        return pkt in self.blocked or self.rng.random() < self.loss

    def take(self, data, addr):
        if self.lost(data):
            return
        self.vita.now = self.now()
        taken, out, ev = self.vita.recv(data, addr[1])
        if ev & sec.EV_SHOW_CODE:   # before the answer: the PC types it at once
            self.code = "%06d" % self.sec.netsec_code(self.vita.s)
        if out:
            self.sock.sendto(out, addr)
        if ev & sec.EV_ASK:
            out, _, _ = self.vita.user(self.answer)
            if out:
                self.sock.sendto(out, addr)
        if ev & sec.EV_SESSION:
            self.rxlib.netrx_init(self.rx, self.mem, len(self.mem))
            self.sessions += 1
            self.peer, self.pkt, self.last = addr, {}, {}
            self.blocked.clear()
        if ev & sec.EV_BYE:
            self.byes += 1
            self.peer = None
        if not taken or not self.peer:
            return
        if data[4] == v.NET_FRAG:
            self.rxlib.netrx_datagram(self.rx, data, len(data) - v.NET_MAC_SIZE, self.now())
        elif data[4] == v.NET_PC_STATE:
            _, up_to, flags, _ = v.NET_PC_STATE_S.unpack_from(data, v.NET_HDR.size)
            self.wheel_fine = bool(flags & v.NET_PC_WHEEL_FINE)
            self.rxlib.netrx_sent_up_to(self.rx, up_to, self.now())

    def receive(self):
        nack = ctypes.create_string_buffer(self.rxlib.sz_net_nack())
        n = self.rxlib.netrx_nack(self.rx, self.now(), nack)
        if n:
            self.send(v.NET_NACK, nack.raw[:v.NET_NACK_HDR.size + n * v.NET_NACK_RANGE.size])
        gap = proto.Gap()
        while True:
            n = self.rxlib.netrx_next(self.rx, self.now(), self.buf, v.CAST_MSG_MAX,
                                      ctypes.byref(gap))
            if n <= 0:
                break
            msg = self.buf.raw[:n]
            _, mtype, flags, _, seq, _, _ = v.CAST_HDR.unpack_from(msg)
            if mtype == v.MSG_VIDEO:
                self.marks.append((self.sessions, bool(flags & v.F_KEYFRAME)))
            self.msgs.append((self.sessions, mtype, seq, msg[v.CAST_HDR.size:]))
            self.last[mtype] = seq
            if gap.lost:
                self.gaps.append((gap.lost, gap.video_lost))

    def send(self, dtype, payload):
        pkt = self.pkt.get(dtype, 0)
        self.pkt[dtype] = pkt + 1
        out = ctypes.create_string_buffer(v.NET_DGRAM_MAX)
        n = self.sec.netsec_seal(self.vita.s, dtype, 0, pkt, payload, len(payload), out)
        if n and self.peer:
            self.sock.sendto(out.raw[:n], self.peer)

    def report(self):
        st = proto.Stats()
        self.rxlib.netrx_get_stats(self.rx, ctypes.byref(st))
        shown = sum(m[1] == v.MSG_VIDEO for m in self.msgs)
        app = [0] * len(v.APP_STATS)
        app[v.APP_STATS.index("shown")] = shown
        last = [self.last.get(t, v.NET_SEQ_NONE) for t in (
            v.MSG_CONFIG, v.MSG_INPUT_MAP, v.MSG_KEYMAP, v.MSG_PROFILES)]
        self.send(v.NET_REPORT, v.NET_REPORT_S.pack(
            self.now(), v.NET_APP_STATS.pack(*app), *self.choice, *last,
            *(getattr(st, k) for k in v.NET_COUNTERS)))

    def input(self, seq, vin, totals=(0, 0, 0, 0)):
        with self.lock:
            self.send(v.NET_INPUT, v.NET_INPUT_S.pack(seq, 0, vin, *totals, bytes(17), bytes(12)))

    def bye(self):
        with self.lock:
            self.send(v.NET_BYE_VITA, b"")

    def of(self, mtype, session=None):
        with self.lock:
            return [m for m in self.msgs if m[1] == mtype and session in (None, m[0])]

    def close(self):
        self.stopping = True
        self.join()
        self.sock.close()


class Case:
    """What a case needs: the libraries, a folder, things closed at the end."""

    def __init__(self, libs, tmp):
        self.libs, self.tmp = libs, tmp
        self.open, self.stores = [], 0

    def store(self):
        self.stores += 1
        return v.PairStore(tempfile.mktemp(prefix="paired-", suffix=".json", dir=self.tmp))

    def vita(self, **kw):
        f = FakeVita(self.libs, **kw)
        self.open.append(f)
        return f

    def paired(self, **kw):
        """A fake Vita and a store that know each other."""
        f, store = self.vita(**kw), self.store()
        quiet(v.net_pair_interactive, store, LOCAL, lambda: f.code + "\n", f.port)
        return f, store

    def link(self, f, store, **kw):
        vid = bytes.fromhex(next(iter(store.vitas())))
        c = v.VitaCastNet(LOCAL, vid, store.get(vid)[0], store.pc_id, hid=False, port=f.port, **kw)
        self.open.insert(0, c)      # closed before the Vita
        return c

    def close(self):
        for x in self.open:
            quiet(x.close)


def quiet(fn, *args, **kw):
    with contextlib.redirect_stdout(io.StringIO()):
        return fn(*args, **kw)


def raises(fn, *args, **kw):
    """The VitaError's text."""
    try:
        quiet(fn, *args, **kw)
    except v.VitaError as e:
        return str(e)
    raise AssertionError("no error raised")


# ---- the controls ----

def vin(buttons=0, hat=8, sticks=(128,) * 4, touch=(0, 0, 0), mouse=(0, 0, 0), mods=0,
        keys=b"", rel_buttons=0):
    """struct vsc_input, as the app fills it."""
    return v.VSC_INPUT_S.pack(
        struct.pack("<BHBBBBB", 3, buttons, hat, *sticks), struct.pack("<BBHH", 4, *touch),
        struct.pack("<BBHHb", 5, *mouse, 0), bytes([6, mods, 0]) + keys.ljust(6, b"\0"),
        bytes([7, rel_buttons, 0, 0, 0]), 0, 0)


def inp(data=None, totals=(0, 0, 0, 0), motion=None, touchpad=None):
    return {"seq": 0, "flags": (v.NET_IN_MOTION if motion else 0) |
            (v.NET_IN_TOUCHPAD if touchpad else 0), "vsc_input": data or vin(),
            "rel_x": totals[0], "rel_y": totals[1], "wheel": totals[2], "pan": totals[3],
            "motion": motion or bytes(17), "touchpad": touchpad or bytes(12)}


def moves(reports):
    return [v.HID_RELMOUSE_S.unpack(r)[2:] for r in reports if r[0] == v.HID_RELMOUSE_ID]


def case_descriptor(t):
    """the PC's HID descriptor is the plugin's"""
    src = os.path.join(t.tmp, "desc.c")
    with open(os.path.join(ROOT, "src/VitaSync/include/usb_descriptors.h")) as f:
        head = f.read()
    start = head.index("static unsigned char hid_report_descriptor[]")
    with open(src, "w") as f:
        f.write('#include <stdio.h>\n#include "cast_proto.h"\n')
        f.writelines(ln + "\n" for ln in head.splitlines() if ln.startswith("#define HID_REPORT_ID"))
        f.write(head[start:head.index("};", start) + 2])
        f.write("\nint main(void) { fwrite(hid_report_descriptor, 1, "
                "sizeof(hid_report_descriptor), stdout); return 0; }\n")
    subprocess.run(["gcc", "-I", os.path.join(ROOT, "src/VitaSync/include"), src, "-o",
                    src[:-2]], check=True)
    assert subprocess.run([src[:-2]], capture_output=True).stdout == v.CAST_HID_DESCRIPTOR


def case_hid_changes(t):
    """HID: a report only when it changes"""
    s = v.CastHidState()
    assert [r[0] for r in s.feed(inp())] == [3, 10], "first: centred gamepad, touchpad"
    assert s.feed(inp()) == []
    out = s.feed(inp(vin(buttons=1)))
    assert out == [struct.pack("<BHBBBBB", 3, 1, 8, 128, 128, 128, 128)], out
    out = s.feed(inp(vin(buttons=1, touch=(1, 100, 200), mods=2, keys=b"\x04")))
    assert [r[0] for r in out] == [6, 4], out
    m = bytes([9]) + bytes(range(16))
    assert s.feed(inp(s_same := vin(buttons=1, touch=(1, 100, 200), mods=2, keys=b"\x04"),
                      motion=m)) == [m]
    assert s.feed(inp(s_same)) == [], "motion goes once"
    tp = struct.pack("<BBBHHBHH", 10, 1, 7, 5, 6, 9, 9, 9)      # junk in the unused finger
    assert s.feed(inp(s_same, touchpad=tp)) == [tp[:7] + bytes(5)]
    assert s.feed(inp(s_same)) == [bytes([10]) + bytes(11)], "fingers lifted"


def case_hid_mouse(t):
    """HID: relative movement and wheel, none lost"""
    s = v.CastHidState()
    s.feed(inp())
    out = moves(s.feed(inp(totals=(300, -130, 0, 0))))
    assert [m[0] for m in out] == [127, 127, 46] and sum(m[1] for m in out) == -130, out
    # An INPUT lost between these two: the totals still give all of it.
    assert moves(s.feed(inp(totals=(310, -130, 0, 0)))) == [(10, 0, 0, 0)]
    # Whole notches until the PC sets the multiplier; the rest waits.
    assert moves(s.feed(inp(totals=(310, -130, 100, -100)))) == []
    assert moves(s.feed(inp(totals=(310, -130, 250, -250)))) == [(0, 0, 2, -2)]
    s.wheel_fine = True
    assert moves(s.feed(inp(totals=(310, -130, 250, -250)))) == [(0, 0, 10, -10)]
    # A click alone.
    out = s.feed(inp(vin(rel_buttons=1), totals=(310, -130, 250, -250)))
    assert out == [v.HID_RELMOUSE_S.pack(7, 1, 0, 0, 0, 0)], out


def case_hid_pointer(t):
    """HID: the absolute pointer only moves while pressed (the long press)"""
    s = v.CastHidState()

    def at(b, x, y):
        return [r for r in s.feed(inp(vin(mouse=(b, x, y)))) if r[0] == 5]

    def rep(b, x, y):
        return [struct.pack("<BBHHb", 5, b, x, y, 0)]

    assert at(0, 960, 544) == [], "the app's first position: the middle"
    assert at(2, 300, 200) == rep(2, 300, 200)
    assert at(2, 310, 200) == rep(2, 310, 200), "dragged"
    assert at(0, 320, 200) == rep(0, 320, 200), "let go"
    assert at(0, 960, 544) == [], "the app was opened again"
    assert at(2, 960, 544) == rep(2, 960, 544)


def case_hid_release(t):
    """HID: let go after silence, the pointer stays"""
    s = v.CastHidState()
    s.feed(inp(vin(buttons=3, touch=(1, 500, 600), mouse=(2, 700, 800), keys=b"\x05",
                   rel_buttons=1), totals=(5, 5, 0, 0), touchpad=struct.pack(
                       "<BBBHHBHH", 10, 1, 1, 2, 3, 0, 0, 0)))
    out = {r[0]: r for r in s.release()}
    assert out[3] == v.HID_PAD_NEUTRAL and out[6] == bytes([6]) + bytes(8)
    assert out[4] == struct.pack("<BBHH", 4, 0, 500, 600), out[4]
    assert out[5] == struct.pack("<BBHHb", 5, 0, 700, 800, 0), out[5]
    assert out[7] == v.HID_RELMOUSE_S.pack(7, 0, 0, 0, 0, 0) and out[10][1] == 0
    assert s.release() == []
    # The movement made during the silence doesn't fling the pointer.
    assert moves(s.feed(inp(totals=(900, 900, 0, 0)))) == []
    assert moves(s.feed(inp(totals=(901, 900, 0, 0)))) == [(1, 0, 0, 0)]


def case_hid_device(t):
    """HID: the real /dev/uhid device (skipped without permission)"""
    if not os.access(v.UHID_PATH, os.R_OK | os.W_OK):
        return f"skipped: no access to {v.UHID_PATH}"

    def usb_nodes():        # all find_hidraw() could take
        return [n for n in os.listdir("/sys/class/hidraw") if "HID_ID=0003:0000054C:00001337"
                in v.read_sysfs(f"/sys/class/hidraw/{n}/device/uevent")]

    usb = usb_nodes()
    h = v.CastHid()
    stop = []

    def serve():
        while not stop:
            if select.select([h], [], [], 0.02)[0]:
                quiet(h.handle_event)

    th = threading.Thread(target=serve, daemon=True)
    th.start()
    try:
        assert wait_for(lambda: v.find_vita_pad_event(v.CAST_HID_PHYS)), "no gamepad appeared"
        path = v.find_vita_pad_event(v.CAST_HID_PHYS)
        assert v.find_vita_pad_event() != path, "taken for the USB one"
        assert usb_nodes() == usb, "taken for the Vita's hidraw"
        assert wait_for(lambda: h.state.wheel_fine), "the kernel set no wheel multiplier"
        assert wait_for(lambda: os.access(path, os.R_OK)), f"can't read {path}"
        fd = os.open(path, os.O_RDONLY | os.O_NONBLOCK)
        try:
            with hid_events.Tap() as tap:
                h.feed(inp(vin(buttons=1)))
            assert [hid_events.pad(d)[0] for _, d in tap.of(hid_events.PAD)] == [1], tap.reports
            h.feed(inp(vin(buttons=3)))
            assert len(tap.reports) == 1, "still tapped"
            js = js_events.find(wifi=True)
            assert js and js != js_events.find(), "js_events: not the Wi-Fi gamepad"
            assert wait_for(lambda: select.select([fd], [], [], 0)[0]), "no event"
            events = list(struct.iter_unpack("<qqHHi", os.read(fd, 4096)))
            assert (1, v.BTN_SOUTH, 1) in [e[2:] for e in events], events
        finally:
            os.close(fd)
        ds4 = h.ds4_source()
        h.feed(inp(vin(buttons=2)))
        assert os.read(ds4, 64)[:3] == bytes([3, 2, 0])
        os.close(ds4)
    finally:
        stop.append(1)
        th.join()
        h.close()


# ---- pairing and the search ----

def case_pairing(t):
    """pairing: a wrong code, then the right one"""
    f, store = t.vita(), t.store()
    lines = iter(("000000\n", None))
    quiet(v.net_pair_interactive, store, LOCAL,
          lambda: next(lines) or f.code[:3] + " " + f.code[3:] + "\n", f.port)
    assert len(store.vitas()) == 1
    assert len(v.PairStore(store.path).vitas()) == 1, "not written"


def case_pairing_refused(t):
    """pairing: refused, three wrong codes, nothing typed, no Vita"""
    f, store = t.vita(), t.store()
    f.answer = False
    e = raises(v.net_pair_interactive, store, LOCAL, lambda: f.code + "\n", f.port)
    assert "refused on the Vita" in e, e
    e = raises(v.net_pair_interactive, store, LOCAL, lambda: "1\n", f.port)
    assert "three wrong codes" in e, e
    e = raises(v.net_pair_interactive, store, LOCAL, lambda: "", f.port)
    assert "no code typed" in e, e
    assert not store.vitas()


def case_find(t):
    """search: the Vita answers, its address is remembered"""
    f, store = t.paired()
    found = v.net_find_vitas(store, LOCAL, 0.2, f.port)
    assert list(found) == [LOCAL] and found[LOCAL]["paired"], found
    e = next(iter(store.vitas().values()))
    e["address"] = "192.0.2.1"
    v.net_find_vitas(store, LOCAL, 0.2, f.port)
    assert e["address"] == LOCAL, e
    f.deaf = True
    assert v.net_find_vitas(store, LOCAL, 0.2, f.port) == {}


def case_choose(t):
    """search: one, several, unpaired, busy, none"""
    store = t.store()
    ids = [bytes([i]) * 8 for i in range(3)]
    for i in (0, 1):
        store.add(ids[i], bytes(32))

    def an(i, **kw):
        return {"vita_id": ids[i], "protocol": 1, "paired": i < 2, "pairing_open": True,
                "busy": False, "app": "2.0.0"} | kw

    def choose(found, **kw):
        return v.net_choose_vita(store, find=lambda s, ip: found, **kw)

    assert choose({"a": an(0), "c": an(2)})[0] == "a", "the paired one wins"
    assert "several Vitas paired" in raises(choose, {"a": an(0), "b": an(1)})
    assert "cast pair --vita c" in raises(choose, {"c": an(2)})
    assert "none paired" in raises(choose, {"c": an(2), "d": an(2)})
    assert "busy" in raises(choose, {"a": an(0, busy=True)})
    assert "isn't paired" in raises(choose, {"a": an(0, paired=False)}), "the Vita forgot us"
    assert raises(choose, {}) == v.NET_NOT_FOUND
    assert "no answer from x" in raises(choose, {}, ip="x")
    f, store = t.vita(), t.store()
    addr, _, vid = quiet(v.net_choose_vita, store, LOCAL, True, lambda: f.code + "\n", None, f.port)
    assert addr == LOCAL and store.get(vid), "not paired on the way"


# ---- the link ----

def case_messages(t):
    """link: messages whole and in order, 5 % of datagrams lost"""
    f, store = t.paired(loss=0.05)
    c = t.link(f, store)
    sent = []
    rng = random.Random(2)
    for i in range(150):
        if i % 4:
            au = (AU_P if i % 30 else AU_KEY) + rng.randbytes(rng.choice((500, 9000, 70000)
                                                              if i % 30 == 0 else (500, 9000)))
            before = c.seq
            c.send_au(au, i)
            sent += [(v.MSG_VIDEO, None)] * (c.seq - before)
        else:
            p = rng.randbytes(3840)
            c.send_msg(v.MSG_AUDIO, p)
            sent.append((v.MSG_AUDIO, p))
        time.sleep(0.004)
    assert wait_for(lambda: len(f.msgs) + sum(g[0] for g in f.gaps) >= len(sent)), len(f.msgs)
    seqs = [m[2] for m in f.msgs]
    assert seqs == sorted(set(seqs)), "out of order"
    assert len(f.msgs) == len(sent), f"{len(sent) - len(f.msgs)} lost for good"
    for _, mtype, seq, payload in f.msgs:
        assert sent[seq][0] == mtype and sent[seq][1] in (None, payload), seq
    time.sleep(0.15)
    n = c.stats()["net"]
    assert n["nacks"] and n["resent"] and n["recovered"], n


def case_stats(t):
    """link: stats() has USB's keys, filled from the REPORT"""
    f, store = t.paired()
    f.choice = (7, 1)
    c = t.link(f, store)
    assert c.stats()["choice"] == (7, 1), "the first REPORT is waited for"
    for _ in range(5):
        c.send_au(AU_P, 1)
    assert wait_for(lambda: c.stats()["app_stats"]["shown"] == 5)
    st = c.stats()
    assert USB_STATS <= set(st), USB_STATS - set(st)
    assert st["online"] and st["app"] and st["link"] == "wifi" and st["vita"] == LOCAL
    assert set(st["app_stats"]) == set(v.APP_STATS)
    assert c.version() == {"plugin": "2.1.0-dev", "build": 321, "app": "2.1.0-dev+test"}
    f.deaf = True
    assert wait_for(lambda: not c.stats()["online"], 2), "still online without REPORTs"


def case_control_again(t):
    """link: a map that never arrived is sent again"""
    f, store = t.paired()
    c = t.link(f, store)
    f.lose_first.add(v.MSG_INPUT_MAP)
    c.send_msg(v.MSG_CONFIG, b"c" * 32)
    c.send_msg(v.MSG_INPUT_MAP, b"m" * 100)
    c.send_msg(v.MSG_KEYMAP, b"k" * 3000)
    for i in range(10):
        c.send_au(AU_P, i)
    assert wait_for(lambda: f.of(v.MSG_INPUT_MAP)), "the map never came"
    assert f.of(v.MSG_INPUT_MAP)[0][3] == b"m" * 100
    time.sleep(0.6)
    assert c.stats()["net"]["controls_again"] == 1, c.stats()["net"]
    assert len(f.of(v.MSG_CONFIG)) == len(f.of(v.MSG_KEYMAP)) == 1


def case_refused(t):
    """link: not paired, busy, no answer"""
    f, store = t.paired()
    other = t.store()
    other.add(bytes.fromhex(next(iter(store.vitas()))), bytes(32))
    assert "isn't paired" in raises(t.link, f, other)
    with f.lock:
        f.sec.netsec_set_busy(f.vita.s, 1)
    assert "busy" in raises(t.link, f, store)
    f.deaf = True
    wait, v.NET_HELLO_WAIT_S = v.NET_HELLO_WAIT_S, 0.5
    try:
        assert "no answer" in raises(t.link, f, store)
    finally:
        v.NET_HELLO_WAIT_S = wait


def case_bye(t):
    """link: the STOP and a BYE at the end"""
    f, store = t.paired()
    c = t.link(f, store)
    c.send_au(AU_KEY + bytes(60000), 1)     # still waiting for the pace
    c.send_msg(v.MSG_STOP)
    c.close()
    t.open.remove(c)
    assert wait_for(lambda: f.byes), "no BYE"
    assert f.of(v.MSG_STOP), "no STOP"


def case_drop(t):
    """link: cast _drop loses one picture for good"""
    f, store = t.paired()
    c = t.link(f, store)
    c.send_au(AU_KEY, 0)
    c.drop_next_video()
    c.send_au(AU_KEY, 1)                    # not a keyframe
    c.send_au(AU_P + bytes(5000), 2)
    c.send_au(AU_P, 3)
    assert wait_for(lambda: len(f.msgs) == 3), f.msgs
    assert f.gaps == [(1, 1)], f.gaps
    assert c.stats()["net"]["dropped_aus"] == 1


def case_refresh_command(t):
    """refresh: over Wi-Fi with x264 only; USB's command as before"""
    opts = {"link": "wifi", "encoder": "x264", "fps": 60}
    assert v.cast_refresh_cycle(opts) == 15
    assert v.cast_refresh_cycle({**opts, "fps": 30}) == 8
    assert v.cast_refresh_cycle({**opts, "refresh": 0}) == 0
    assert v.cast_refresh_cycle({**opts, "encoder": "vaapi"}) == 0
    assert v.cast_refresh_cycle({**opts, "link": "usb"}) == 0
    usb = v.cast_ffmpeg_cmd("test", 60, 8_000_000, "x264", key_requests=True)
    wifi = v.cast_ffmpeg_cmd("test", 60, 8_000_000, "x264", key_requests=True, refresh=15)
    assert usb[usb.index("-g") + 1] == "60" and "intra-refresh" not in " ".join(usb)
    i = wifi.index("-g") + 1
    assert wifi[i] == "15"
    wifi[i] = "60"
    assert [a.replace(":intra-refresh=1", "") for a in wifi] == usb, wifi


def case_file_timing(t):
    """sound: a file's picture waits over Wi-Fi with ffmpeg 7 and newer only"""
    def version(n):
        return lambda *a, **kw: subprocess.CompletedProcess(a, 0, f"libavfilter     {n}.  1.100\n")

    real = subprocess.run
    try:
        for n, wifi, sound, want in ((9, True, True, (160, 0)), (9, False, True, (160, 0)),
                                     (10, True, True, (160, 130)), (10, False, True, (30, 0)),
                                     (10, True, False, (30, 0)), (12, True, True, (160, 130))):
            subprocess.run = version(n)
            assert v.cast_file_timing(wifi, sound) == want, (n, wifi, sound)
            held = v.cast_file_timing(wifi, sound, 42)      # a film's sound: one picture more
            assert held == (want[0] + (42 if n >= 10 else 0), want[1]), (n, wifi, sound, held)
    finally:
        subprocess.run = real
    for source in ("test", None):
        today = v.cast_ffmpeg_cmd(source, 60, 8_000_000, "x264", key_requests=True)
        later = v.cast_ffmpeg_cmd(source, 60, 8_000_000, "x264", key_requests=True, delay_ms=130)
        assert "tpad" not in " ".join(today)
        if source:
            i = today.index("-vf") + 1
            assert later[i] == "tpad=start_duration=0.13," + today[i], later[i]
            today[i] = later[i]
        assert later == today, later


def case_film_threads(t):
    """sound: a film is decoded with 4 threads, and its sound waits a picture more"""
    real = v.file_rates
    try:
        for rates, want in ((["24000/1001", "24000/1001"], True), (["24/1", "24/1"], True),
                            (["30/1", "30/1"], True), (["60/1", "60/1"], False),
                            (["60000/1001", "60000/1001"], False), (["90000/1", "0/0"], True),
                            ([], True), (["N/A"], True)):
            v.file_rates = lambda path: rates
            assert (v.decoder_threads("x") == ["-threads", "4"]) == want, rates
        for rates, want in ((["24000/1001", "24000/1001"], 42), (["30/1", "30/1"], 33),
                            (["50/1", "50/1"], 20), (["60/1", "60/1"], 0),
                            (["10/1", "5/1"], 50), (["90000/1", "0/0"], 0), ([], 0)):
            v.file_rates = lambda path: rates
            assert v.rate_change_ms("x", 60) == want, rates
        v.file_rates = lambda path: ["24/1", "24/1"]
        cmd = v.cast_ffmpeg_cmd(__file__, 60, 8_000_000, "x264")    # any file there is
        assert cmd.index("-threads") < cmd.index("-i"), cmd
    finally:
        v.file_rates = real


def case_screen_key_request(t):
    """keyframes: ffmpeg answers a request while it reads a Wayland screen's pipe"""
    if not v.ffmpeg_takes_key_requests():
        return "ffmpeg 6.1 or newer needed"
    r, w = os.pipe()
    cmd = v.cast_ffmpeg_cmd(None, 60, 8_000_000, "x264", key_requests=True, screen_fd=r,
                            refresh=15)
    p = subprocess.Popen(cmd, stdin=subprocess.PIPE, stdout=subprocess.PIPE,
                         stderr=subprocess.DEVNULL, pass_fds=(r,))
    os.close(r)

    def feed():
        picture = bytes([128]) * (v.CAST_W * v.CAST_H * 3 // 2)
        try:
            while True:
                left = memoryview(picture)
                while left:
                    left = left[os.write(w, left):]
                time.sleep(1 / 60)
        except OSError:
            os.close(w)

    threading.Thread(target=feed, daemon=True).start()
    asker = v.KeyframeAsker(p.stdin.fileno())
    data, aus, asked = b"", [], None
    try:
        while len(aus) < 120:
            chunk = os.read(p.stdout.fileno(), 1 << 20)
            assert chunk, "ffmpeg ended"
            data += chunk
            *whole, data = data.split(v.AUD)
            aus += [v.AUD + au for au in whole if au]
            if asked is None and len(aus) >= 50:
                asked = len(aus)
                asker.poll(1, 1.0)
                asker.poll(2, 1.1)
    finally:
        p.kill()
        p.wait()
    keys = [i for i, au in enumerate(aus) if v.is_keyframe(au)]
    assert len(keys) == 2 and keys[0] == 0 and keys[1] >= asked, (keys, asked)


def case_refresh_stream(t):
    """refresh: ffmpeg's stream, one keyframe then sweeps, and one when asked"""
    if not v.ffmpeg_takes_key_requests():
        return "ffmpeg 6.1 or newer needed"
    cmd = v.cast_ffmpeg_cmd("test", 60, 8_000_000, "x264", key_requests=True, refresh=15)
    p = subprocess.Popen(cmd, stdin=subprocess.PIPE, stdout=subprocess.PIPE,
                         stderr=subprocess.DEVNULL)
    asker = v.KeyframeAsker(p.stdin.fileno())
    data, aus, asked = b"", [], None
    try:
        while len(aus) < 150:
            chunk = os.read(p.stdout.fileno(), 1 << 20)
            assert chunk, "ffmpeg ended"
            data += chunk
            *whole, data = data.split(v.AUD)
            aus += [v.AUD + au for au in whole if au]
            if asked is None and len(aus) >= 65:
                asked = len(aus)
                asker.poll(1, 1.0)
                asker.poll(2, 1.1)
    finally:
        p.kill()
        p.wait()
    keys = [i for i, au in enumerate(aus) if v.is_keyframe(au)]
    assert len(keys) == 2 and keys[0] == 0 and keys[1] >= asked, (keys, asked)
    sweeps = [i for i, au in enumerate(aus) if v.starts_cycle(au)]
    assert sweeps[:4] == [0, 15, 30, 45], sweeps


def case_refresh_marks(t):
    """refresh: each picture decodable after a loss, once a keyframe has gone"""
    f, store = t.paired()
    c = t.link(f, store)
    c.refresh = True
    assert c.key_needed()
    assert not c.send_au(AU_P, 0) and not c.send_au(AU_SWEEP, 1)
    assert c.key_needed()
    assert c.send_au(AU_KEY, 2) and not c.key_needed()
    assert not c.send_au(AU_P, 3)
    for n in range(2):                      # and again: no keyframe in between
        c.drop_next_video()
        c.send_au(AU_P, 4)
        c.send_au(AU_P + bytes(v.CAST_PIECE), 5)        # two messages: the first is marked
    assert wait_for(lambda: len(f.marks) == 8), f.marks
    assert [m for _, m in f.marks] == [False, False, True, True] + [True, False] * 2, f.marks
    assert c.stats()["net"]["dropped_aus"] == 2


def case_refresh_off(t):
    """refresh: without it, only the keyframes are marked, as before"""
    f, store = t.paired()
    c = t.link(f, store)
    for au in (AU_KEY, AU_P, AU_SWEEP, AU_KEY, AU_P):
        c.send_au(au, 0)
    assert wait_for(lambda: len(f.marks) == 5), f.marks
    assert [m for _, m in f.marks] == [True, False, False, True, False], f.marks


def case_refresh_back(t):
    """refresh: the app back waits for a keyframe, or a sweep after 0.5 s"""
    f, store = t.paired()
    c = t.link(f, store)
    c.refresh = True
    c.send_au(AU_KEY, 0)
    for session, first in ((2, AU_KEY), (3, AU_SWEEP)):
        with contextlib.redirect_stdout(io.StringIO()):
            f.bye()
            assert wait_for(lambda: f.sessions == session), "no new session"
            assert wait_for(lambda: c.stats()["online"])
        assert c.key_needed()
        c.send_au(AU_SWEEP, 1)              # too early for a sweep
        if first is AU_SWEEP:
            time.sleep(v.NET_KEY_WAIT_S)
        for au in (AU_P, first, AU_P):
            c.send_au(au, 2)
        assert wait_for(lambda: len(f.of(v.MSG_VIDEO, session)) == 4), f.marks
        assert [m for s, m in f.marks if s == session] == [False, False, True, True], f.marks
        assert not c.key_needed()


def case_asker(t):
    """refresh: a keyframe is asked for by a new session or a decode error only"""
    r, w = os.pipe()
    os.set_blocking(r, False)

    def asks(*polls):
        a = v.KeyframeAsker(w)
        for i, (dropped, waits, errors) in enumerate(polls):
            a.poll(dropped, 10 + i / 10, waits, errors)
        try:
            return len(os.read(r, 4096).splitlines())
        except BlockingIOError:
            return 0

    try:
        assert asks((0, False, 0), (1, False, 0), (5, False, 0)) == 0, "an ordinary loss"
        assert asks((5, False, 0), (5, True, 0), (6, True, 0)) == 1, "the app is back"
        assert asks((5, False, 0), (6, False, 0), (6, True, 0)) == 0, "nothing new skipped"
        assert asks((0, False, 0), (0, False, 1), (0, False, 1)) == 1, "a decode error"
        a = v.KeyframeAsker(w)              # over USB: as before
        a.poll(0, 10)
        a.poll(1, 10.1)
        assert a.state()["asked"] == 1
    finally:
        os.close(r)
        os.close(w)


class FakeHid:
    """Stands for CastHid: notes what it's given."""

    def __init__(self):
        self.r, self.w = os.pipe()
        self.state = v.CastHidState()
        self.fed, self.releases, self.reports = [], 0, 0

    def fileno(self):
        return self.r

    def feed(self, i):
        self.fed.append(i)

    def release(self):
        self.releases += 1

    def poll(self, now):
        pass

    def close(self):
        os.close(self.r)
        os.close(self.w)


def case_input(t):
    """link: the controls arrive, and are let go after 300 ms"""
    f, store = t.paired()
    c = t.link(f, store)
    c.hid = h = FakeHid()
    h.state.wheel_fine = True
    assert wait_for(lambda: f.wheel_fine), "PC_STATE doesn't say the wheel is fine"
    data = vin(buttons=5)
    f.input(1, data, (1, 2, 3, 4))
    assert wait_for(lambda: h.fed)
    assert h.fed[0]["vsc_input"] == data and h.fed[0]["pan"] == 4
    assert not h.releases
    assert wait_for(lambda: h.releases, 1)
    time.sleep(0.2)
    assert h.releases == 1, "let go once"


def case_corner_size(t):
    """menu: the corners' size from the Vita, kept per profile; the last change wins"""
    folder = tempfile.mkdtemp(dir=t.tmp)
    real = v.CAST_MAP_FILE, v.CAST_STATE_FILE
    v.CAST_MAP_FILE, v.CAST_STATE_FILE = (os.path.join(folder, n) for n in ("map", "state.json"))

    def write(size):
        with open(v.CAST_MAP_FILE, "w") as f:
            f.write(f"[default]\nFRONT_SIZE = {size}\n[zones]\nFRONT_UL = TL2\n"
                    "[small]\nFRONT_UL = TL2\nFRONT_SIZE = 10\n")

    class Link:
        sent = []

        def send_msg(self, mtype, payload=b""):
            self.sent.append((mtype, payload))

    def answer():
        """(refused, the size the menu shows, the size in the last map)"""
        profiles = [p for m, p in Link.sent if m == v.MSG_PROFILES][-1]
        maps = [p for m, p in Link.sent if m == v.MSG_INPUT_MAP]
        i = 8 + 4 * v.MAP_SOURCES.index("FRONT_UL") + 3
        return profiles[6], profiles[7], maps[-1][i] if maps else None

    out = io.StringIO()
    try:
        with contextlib.redirect_stdout(out):
            write(25)
            menu = v.ProfileMenu(Link(), 0)
            m = v.map_load("zones")
            menu.send(m)
            assert answer() == (0, 25, None), answer()
            menu.send(v.map_load("default"))
            assert answer()[1] == 0, "no corner: no row"
            v.cast_remember_write(True, "zones")
            m = menu.poll((1, v.CHOICE_ZONE_SIZE | 35), m)
            assert m["front_size"] == 35 and answer() == (0, 35, 35), answer()
            assert menu.poll((1, v.CHOICE_ZONE_SIZE | 35), m) is None, "done once"
            assert menu.poll((2, v.CHOICE_ZONE_SIZE | 60), m) is None
            assert answer() == (1, 35, 35), "out of range: refused"
            assert v.cast_remember_read() == {"remember": True, "profile": "zones"}
            v.cast_remember_write(False, None)
            size = lambda name: v.map_load(name)["front_size"]
            assert (size("zones"), size("small"), size("default")) == (35, 10, 25)
            assert v.map_build(v.map_file_read(v.CAST_MAP_FILE), "zones")["front_size"] == 25, \
                "the map file's own"
            v.map_print(v.map_load("zones"))
            assert "FRONT_SIZE = 35 (set on the Vita; 25 in the map file)" in out.getvalue()
            write(30)
            assert size("zones") == 30, "the file changed since: it wins"
            write(25)
            assert size("zones") == 25, "and the old one is forgotten"
            menu.poll((3, v.CHOICE_ZONE_SIZE | 40), m)
            menu.poll((4, v.CHOICE_ZONE_SIZE | 25), m)
            assert size("zones") == 25 and not v.front_sizes_read()
            own = v.map_load(v.CAST_MAP_FILE)       # a file of its own: no profile
            own["entries"][v.MAP_SOURCES.index("FRONT_UL")] = (v.T_PAD, 8, 0)
            assert v.map_zone_size(own) == 0
            for bad in ('[]', '{"front_sizes": 3}', '{"front_sizes": {"zones": [99, 25]}}', '{'):
                with open(v.CAST_STATE_FILE, "w") as f:
                    f.write(bad)
                assert size("zones") == 25 and not v.cast_remember_read()["remember"], bad
    finally:
        v.CAST_MAP_FILE, v.CAST_STATE_FILE = real


def case_app_back(t):
    """link: the app quits and comes back: a new session, the maps again"""
    f, store = t.paired()
    c = t.link(f, store)
    c.send_msg(v.MSG_CONFIG, b"c" * 32)
    c.send_msg(v.MSG_INPUT_MAP, b"m" * 100)
    assert wait_for(lambda: f.of(v.MSG_INPUT_MAP))
    out = io.StringIO()
    with contextlib.redirect_stdout(out):
        f.bye()
        assert wait_for(lambda: not c.stats()["online"], 1)
        c.send_au(AU_P, 1)                  # nobody to send it to
        assert wait_for(lambda: f.sessions == 2), "no new session"
        assert wait_for(lambda: f.of(v.MSG_INPUT_MAP, 2) and f.of(v.MSG_CONFIG, 2))
        assert wait_for(lambda: c.stats()["online"])
        c.send_au(AU_KEY, 2)
        assert wait_for(lambda: f.of(v.MSG_VIDEO, 2))
    assert c.stats()["net"]["reconnects"] == 1
    assert "the app is back" in out.getvalue()


def main():
    ap = argparse.ArgumentParser(description=__doc__.split("\n")[0])
    ap.add_argument("name", nargs="*")
    opts = ap.parse_args()
    cases = [fn for n, fn in globals().items() if n.startswith("case_")
             and (not opts.name or any(x in n for x in opts.name))]
    failed = 0
    with tempfile.TemporaryDirectory() as tmp:
        libs = (sec.build(tmp), proto.build(tmp))
        for fn in cases:
            t = Case(libs, tmp)
            try:
                note = fn(t)
                print(f"{'SKIP' if note else 'ok  '}  {fn.__doc__}" +
                      (f" ({note})" if note else ""), flush=True)
            except Exception:
                failed += 1
                print(f"FAIL  {fn.__doc__}\n{traceback.format_exc()}", flush=True)
            finally:
                t.close()
    print(f"{len(cases) - failed} of {len(cases)} passed")
    return 1 if failed else 0


if __name__ == "__main__":
    sys.exit(main())
