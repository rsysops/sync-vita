#!/usr/bin/env python3
"""Tries the cast over Wi-Fi against the app, before vitactl.py casts over it.

net_cast_try.py probe [--vita IP] [--wait S]
net_cast_try.py pair --vita IP
net_cast_try.py cast --vita IP [--seconds S] [--fps N] [--bitrate 8M] [--no-sound]

probe: asks who's there (broadcast, or IP) and lists the Vitas that answer.
pair:  pairs this PC with the Vita (the app on its idle screen): type the
       code the Vita shows, then press cross on the Vita. The pairing goes to
       vitactl.py's paired.json (~/.config/vitasync/), where cast start will
       find it.
cast:  opens a session with a paired Vita and sends the test pattern and its
       beeps over Wi-Fi for S seconds (default 30), answering the app's
       NACKs. Prints every second what the app reports, and the Vita's
       buttons as they change.

Protocol: src/VitaSync/include/net_proto.h; the classes are vitactl.py's.
The code typed is read from stdin, one line.
"""
import argparse
import os
import select
import socket
import struct
import subprocess
import sys
import time

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, os.path.join(HERE, "..", "src", "linux"))
import vitactl as v  # noqa: E402

RESEND_S = 0.5
PAD = struct.Struct("<BHBBBBB")     # struct cast_hid_gamepad: id, buttons, hat, sticks
# The gamepad's buttons, as the app's default map makes them (input.c).
BUTTONS = ("cross", "circle", "2", "triangle", "square", "5", "L", "R", "rear-UL", "rear-UR",
           "select", "start", "PS", "rear-LL", "rear-LR", "15")


def open_socket():
    s = socket.socket(socket.AF_INET, socket.SOCK_DGRAM)
    s.setsockopt(socket.SOL_SOCKET, socket.SO_BROADCAST, 1)
    s.setsockopt(socket.SOL_SOCKET, socket.SO_RCVBUF, 1 << 20)
    s.bind(("0.0.0.0", 0))
    return s


def recv(s, timeout):
    """(data, address) or (None, None) after timeout seconds."""
    r, _, _ = select.select([s], [], [], max(timeout, 0))
    if not r:
        return None, None
    return s.recvfrom(2048)


def cmd_probe(opts):
    store = v.PairStore()
    s = open_socket()
    to = (opts.vita or "255.255.255.255", v.NET_PORT)
    s.sendto(v.net_probe(store.pc_id), to)
    end, seen = time.monotonic() + opts.wait, set()
    while time.monotonic() < end:
        data, addr = recv(s, end - time.monotonic())
        a = data and v.net_parse_announce(data)
        if not a or addr[0] in seen:
            continue
        seen.add(addr[0])
        flags = [k for k in ("paired", "pairing_open", "busy") if a[k]]
        print(f"{addr[0]}: Vita {a['vita_id'].hex()}, app {a['app']}, protocol {a['protocol']}"
              f"{', ' + ', '.join(flags) if flags else ''}")
    if not seen:
        print("no answer")
        return 1
    return 0


def exchange(s, to, p, datagram, until, done):
    """Sends datagram (again every RESEND_S) and passes the answers to
    p.take, sending what it gives, until done() or the time is up."""
    last = datagram
    s.sendto(last, to)
    sent_at = time.monotonic()
    while not done():
        now = time.monotonic()
        if now > until:
            raise v.NetPairError("pairing: no answer from the Vita")
        data, addr = recv(s, min(RESEND_S - (now - sent_at), until - now))
        if data is None:
            s.sendto(last, to)
            sent_at = time.monotonic()
            continue
        if addr[0] != to[0]:
            continue
        nxt = p.take(data)
        if nxt is not None:
            last = nxt
            s.sendto(last, to)
            sent_at = time.monotonic()


def cmd_pair(opts):
    store = v.PairStore()
    s = open_socket()
    to = (opts.vita, v.NET_PORT)
    p = v.NetPair(store.pc_id)
    try:
        exchange(s, to, p, p.start(), time.monotonic() + 10, lambda: p.code is not None)
        print("The Vita shows a code.", flush=True)
        for tries in range(3):
            print("Code: ", end="", flush=True)
            typed = sys.stdin.readline()
            conf = p.confirm(typed)
            if conf:
                break
            print("That isn't the code the Vita shows." if tries < 2 else "Three wrong codes.",
                  flush=True)
        else:
            s.sendto(p.cancel(), to)
            return 1
        print("The code matches: press cross on the Vita to pair (circle refuses).", flush=True)
        exchange(s, to, p, conf, time.monotonic() + v.NET_PAIR_TIMEOUT_S, lambda: p.done)
    except v.NetPairError as e:
        print(e)
        return 1
    except KeyboardInterrupt:
        s.sendto(p.cancel(), to)
        print("cancelled")
        return 1
    store.add(p.vita_id, p.key, opts.vita)
    print(f"Paired with Vita {p.vita_id.hex()} ({opts.vita}); stored in {store.path}")
    return 0


def find_paired(store, ip):
    """(vita_id, key) of the Vita at ip: by the address stored, else by
    asking it."""
    for vid, e in store.vitas().items():
        if e.get("address") == ip:
            return bytes.fromhex(vid), bytes.fromhex(e["key"])
    s = open_socket()
    s.sendto(v.net_probe(store.pc_id), (ip, v.NET_PORT))
    data, _ = recv(s, 1.0)
    a = data and v.net_parse_announce(data)
    if a and store.get(a["vita_id"]):
        return a["vita_id"], store.get(a["vita_id"])[0]
    return None, None


def cmd_cast(opts):
    store = v.PairStore()
    vita_id, key = find_paired(store, opts.vita)
    if not key:
        print(f"{opts.vita}: not paired with this PC (net_cast_try.py pair --vita {opts.vita})")
        return 1
    s = open_socket()
    to = (opts.vita, v.NET_PORT)
    h = v.NetHello(store.pc_id, key)
    sess, until = None, time.monotonic() + 5
    try:
        while sess is None:
            if time.monotonic() > until:
                print("no answer to HELLO")
                return 1
            s.sendto(h.datagram(), to)
            data, addr = recv(s, 0.3)
            if data and addr[0] == opts.vita:
                sess = h.take(data)
    except v.NetPairError as e:
        print(e)
        return 1
    print(f"session {sess.session:08X} with Vita {vita_id.hex()}: app {sess.version['app']}, "
          f"plugin {sess.version['plugin']} (build {sess.version['build']})", flush=True)

    sender = v.NetSender(lambda d: s.sendto(d, to), session=sess.session, mac=sess.mac,
                         pace_bps=opts.pace)
    sender.pc_state(0, True)        # the Vita takes the session on this one
    sound = not opts.no_sound
    afd_r = afd_w = None
    if sound:
        afd_r, afd_w = os.pipe()
    cmd = v.cast_ffmpeg_cmd("test", opts.fps, opts.bitrate, "x264", 24, afd_w, False, None)
    proc = subprocess.Popen(cmd, stdout=subprocess.PIPE, stderr=subprocess.DEVNULL,
                            stdin=subprocess.DEVNULL, pass_fds=(afd_w,) if sound else ())
    if sound:
        os.close(afd_w)
    vfd = proc.stdout.fileno()
    v.widen_pipe(vfd)
    sender.queue_msg(v.MSG_CONFIG, v.CAST_CONFIG.pack(
        v.CAST_W, v.CAST_H, opts.fps, v.CAST_CHANNELS if sound else 0,
        v.CAST_RATE if sound else 0, v.CAST_AV_OFFSET_MS, 0))

    buf, abuf = bytearray(), bytearray()
    fds = [s, vfd] + ([afd_r] if sound else [])
    t0 = now = time.monotonic()
    end = t0 + opts.seconds
    next_state, next_print, wake, read_at = now, now + 1, None, now
    report = prev_report = None
    pad_was = None
    nacks = inputs = 0
    try:
        while now < end:
            timeout = min(t for t in (next_state, next_print, wake, end) if t) - now
            if buf:
                timeout = min(timeout, v.AU_QUIET_S)
            ready, _, _ = select.select(fds, [], [], max(timeout, 0))
            now = time.monotonic()
            if s in ready:
                data, addr = s.recvfrom(2048)
                got = addr[0] == opts.vita and sess.open(data)
                if got:
                    dtype, _, _, payload = got
                    if dtype == v.NET_NACK:
                        nacks += 1
                        sender.nack(v.net_parse_nack(payload))
                    elif dtype == v.NET_REPORT:
                        report = v.net_parse_report(payload)
                        if prev_report is None:
                            # The app's counters run since it started (earlier
                            # casts included): the first REPORT is the base.
                            prev_report = report
                        sender.pc_state(report["vita_us"], True)    # its round trip
                    elif dtype == v.NET_INPUT:
                        inputs += 1
                        i = v.net_parse_input(payload)
                        _, buttons, hat, lx, ly, rx, ry = PAD.unpack_from(i["vsc_input"])
                        if (buttons, hat) != pad_was:
                            pad_was = (buttons, hat)
                            down = [BUTTONS[b] for b in range(16) if buttons >> b & 1]
                            print(f"  buttons: {' '.join(down) or '-'}"
                                  f"{'' if hat == 8 else f', hat {hat}'}", flush=True)
                    elif dtype == v.NET_BYE_VITA:
                        print("the Vita ended the session")
                        break
            if sound and afd_r in ready:
                chunk = os.read(afd_r, 1 << 16)
                if not chunk:
                    fds.remove(afd_r)
                abuf += chunk
                while len(abuf) >= v.CAST_AUDIO_BYTES:
                    sender.queue_msg(v.MSG_AUDIO, bytes(abuf[:v.CAST_AUDIO_BYTES]))
                    del abuf[:v.CAST_AUDIO_BYTES]
            if vfd in ready:
                chunk = os.read(vfd, 1 << 20)
                if not chunk:
                    print("ffmpeg ended")
                    break
                buf += chunk
                read_at = now
                starts, i = [], buf.find(v.AUD)
                while i >= 0:
                    starts.append(i)
                    i = buf.find(v.AUD, i + len(v.AUD))
                for a, b in zip(starts, starts[1:]):
                    sender.queue_au(bytes(buf[a:b]), time.monotonic_ns() // 1000)
                if starts:
                    del buf[:starts[-1]]
            elif buf and v.au_complete(len(buf), now - read_at):
                # Quiet: the encoder waits for the next picture (as cast_run).
                if buf.startswith(v.AUD):
                    sender.queue_au(bytes(buf), time.monotonic_ns() // 1000)
                buf.clear()
            if now >= next_state:
                sender.pc_state(0, True)
                next_state = now + 0.1
            wake = sender.pump(time.monotonic())
            if now >= next_print:
                next_print += 1
                if report:
                    a = report["app_stats"]
                    pa = prev_report["app_stats"] if prev_report else None
                    shown = a["shown"] - (pa["shown"] if pa else 0)
                    print(f"{now - t0:5.1f} s  shown {shown}/s, dropped {a['dropped']}, "
                          f"errors {a['errors']}, audio underruns {a['audio_underruns']}; "
                          f"datagrams {report['datagrams']}, asked again {report['asked']}, "
                          f"recovered {report['recovered']}, given up {report['given_up']}, "
                          f"messages lost {report['messages_lost']} "
                          f"(video {report['video_gaps']}); sent {sender.sent}, "
                          f"resent {sender.resent}, NACKs {nacks}, INPUTs {inputs}",
                          flush=True)
                    prev_report = report
                else:
                    print(f"{now - t0:5.1f} s  no REPORT yet; sent {sender.sent}", flush=True)
    except KeyboardInterrupt:
        pass
    finally:
        proc.kill()
        proc.wait()
    sender.queue_msg(v.MSG_STOP)
    while sender.pump(time.monotonic()):
        time.sleep(0.002)
    for _ in range(3):
        s.sendto(sess.seal(v.NET_BYE, 0, 0, b""), to)
    print(f"done: sent {sender.sent} datagrams, {sender.resent} again "
          f"({sender.too_old} asked too late); refused: {sess.bad_mac} bad MAC, "
          f"{sess.replayed} replayed, {sess.wrong_session} wrong session")
    return 0


def main():
    ap = argparse.ArgumentParser(description=__doc__.split("\n")[0])
    sub = ap.add_subparsers(dest="cmd", required=True)
    p = sub.add_parser("probe")
    p.add_argument("--vita")
    p.add_argument("--wait", type=float, default=1.0)
    p = sub.add_parser("pair")
    p.add_argument("--vita", required=True)
    p = sub.add_parser("cast")
    p.add_argument("--vita", required=True)
    p.add_argument("--seconds", type=float, default=30)
    p.add_argument("--fps", type=int, default=60)
    p.add_argument("--bitrate", type=lambda b: int(float(b.rstrip("Mm")) * 1e6)
                   if b[-1] in "Mm" else int(b), default=8_000_000)
    p.add_argument("--pace", type=int, default=v.NET_PACE_BPS, help="bits/s, 0: none")
    p.add_argument("--no-sound", action="store_true")
    opts = ap.parse_args()
    return {"probe": cmd_probe, "pair": cmd_pair, "cast": cmd_cast}[opts.cmd](opts)


if __name__ == "__main__":
    sys.exit(main())
