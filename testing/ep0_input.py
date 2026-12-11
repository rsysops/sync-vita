#!/usr/bin/env python3
"""Input sent to the Vita over EP0 (a SET_REPORT control request) instead of
the interrupt OUT endpoint that vitactl.py uses.

Windows may send the PC's control report (ID 2, 64 bytes) that way. Linux
writes Output reports on the interrupt endpoint, but a Feature report goes
over EP0: so this sends the same 64 bytes with HIDIOCSFEATURE, which the
plugin applies like the Output report (usb_ep0_req_recv_on_complete in
main.c). Test I5 in docs/TESTING.md.

    ep0_input.py [--status] button NAME... [ms]
    ep0_input.py [--status] touch [--rear] x y [ms]   (screenshot pixels)

The report is resent every 100 ms for the time given (default 1500 ms), then
a neutral one ends it. --status prints `vitactl.py status` halfway through.
"""
import fcntl
import os
import sys
import threading
import time

sys.path.insert(0, os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", "src", "linux"))
import vitactl  # noqa: E402

DEFAULT_MS = 1500


def hidiocsfeature(length):
    # _IOC(_IOC_WRITE | _IOC_READ, 'H', 0x06, length)
    return (3 << 30) | (length << 16) | (ord("H") << 8) | 0x06


def send_ep0(rep, secs, status):
    fd = vitactl.open_hidraw(vitactl.need_hidraw(), os.O_RDWR)
    if status:
        t = threading.Timer(secs / 2, vitactl.cmd_status)
        t.start()
    try:
        end = time.time() + secs
        while True:
            fcntl.ioctl(fd, hidiocsfeature(len(rep)), rep)
            left = end - time.time()
            if left <= 0:
                break
            time.sleep(min(vitactl.RESEND_S, left))
        fcntl.ioctl(fd, hidiocsfeature(len(vitactl.NEUTRAL)), vitactl.NEUTRAL)
    finally:
        os.close(fd)
        if status:
            t.join()


def main(argv):
    status = "--status" in argv
    args = [a for a in argv if a != "--status"]
    if not args or args[0] not in ("button", "touch"):
        raise vitactl.VitaError(__doc__.strip().split("\n\n")[2])
    what, rest = args[0], args[1:]
    secs = DEFAULT_MS / 1000
    if what == "button":
        if rest and rest[-1].isdigit():
            secs = vitactl.parse_ms(rest.pop())
        if not rest:
            raise vitactl.VitaError("usage: ep0_input.py button NAME... [ms]")
        rep = vitactl.report(buttons=vitactl.parse_buttons(rest))
    else:
        port = vitactl.REAR if "--rear" in rest else vitactl.FRONT
        pos = [a for a in rest if a != "--rear"]
        if len(pos) not in (2, 3):
            raise vitactl.VitaError("usage: ep0_input.py touch [--rear] x y [ms]")
        if len(pos) == 3:
            secs = vitactl.parse_ms(pos.pop())
        p = vitactl.parse_point(pos[0], pos[1])
        rep = vitactl.report(fingers={port: [vitactl.to_panel(port, *p)]})
    send_ep0(rep, secs, status)


if __name__ == "__main__":
    try:
        main(sys.argv[1:])
    except vitactl.VitaError as e:
        sys.exit(f"ep0_input: {e}")
