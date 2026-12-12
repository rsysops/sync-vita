#!/usr/bin/env python3
"""How the plugin's starts ended: does USB leave right after it came up?

  usb_starts.py                        the PC's side: starts and short sessions
  usb_starts.py VitaSync_boot.txt      the Vita's side: the start-up log

The PC's side reads the kernel log of every boot (journalctl). A session is the
time from the PC finding 054c:1337 to its disconnect; a Vita that restarts is
back as the stock device 4 to 20 s later.

The start-up log comes from a ./build-vita.sh BOOT=1 plugin:
  src/linux/vitactl.py pull ur0:data/VitaSync_boot.txt DEST/
Each start's last line says how it ended: "held" (10 s went by), "going down"
(a restart or power-off asked for on the Vita), anything else: cut off, by a
crash or a forced power-off.
"""
import argparse
import datetime
import re
import subprocess
import sys

PLUGIN, STOCK = "1337", "04e4"
NAMES = {PLUGIN: "plugin", STOCK: "stock", "05d3": "USB transfer"}


def pc_sessions(since):
    """(found, left, product id) of every Vita session, in order."""
    out = subprocess.run(["journalctl", "_TRANSPORT=kernel", "-o", "short-iso-precise",
                          "--since", since, "--no-pager"],
                         capture_output=True, text=True, check=True).stdout
    open_, sessions = {}, []
    for line in out.splitlines():
        found = re.search(r"usb (\S+): New USB device found, idVendor=054c, idProduct=(\w+)", line)
        left = re.search(r"usb (\S+): USB disconnect", line)
        if not found and not left:
            continue
        when = datetime.datetime.fromisoformat(line.split()[0])
        if found:
            open_[found[1]] = (when, found[2])
        elif left[1] in open_:
            start, pid = open_.pop(left[1])
            sessions.append((start, when, pid))
    return sorted(sessions)


def show_pc(since, short):
    sessions = pc_sessions(since)
    starts = restarts = 0
    for i, (found, left, pid) in enumerate(sessions):
        before = sessions[i - 1] if i else None
        if pid != PLUGIN or not before or before[2] != STOCK or \
                (found - before[1]).total_seconds() > 1:
            continue
        starts += 1
        life = (left - found).total_seconds()
        after = sessions[i + 1] if i + 1 < len(sessions) else None
        if life >= short:
            continue
        gap = (after[0] - left).total_seconds() if after else None
        if after is None:
            what = "nothing since"
        elif after[2] == STOCK and 4 < gap < 20:
            what = f"the Vita restarted (stock device {gap:.1f} s later)"
            restarts += 1
        else:
            what = f"{NAMES.get(after[2], after[2])} {gap:.1f} s later"
        print(f"{found:%Y-%m-%d %H:%M:%S}  {life:5.2f} s  {what}")
    print(f"{starts} starts of the plugin since {since}, {restarts} restarts of the Vita "
          f"within {short:g} s of one")


def boot_starts(text):
    """[(header, lines)] of every start in the log."""
    starts = []
    for line in text.splitlines():
        if line.startswith("==== start"):
            starts.append((line.strip("= "), []))
        elif line.strip() and starts:
            starts[-1][1].append(line)
    return starts


def outcome(lines):
    if not lines:
        return "cut off"
    if lines[-1].endswith(" held"):
        return "held"
    if any(" going down = " in line for line in lines):
        return "going down"
    return "cut off"


def show_boot(path, tail):
    with open(path, encoding="utf-8", errors="replace") as f:
        starts = boot_starts(f.read())
    if not starts:
        sys.exit(f"{path}: no start in it (not a BOOT=1 log?)")
    count = {}
    for i, (header, lines) in enumerate(starts, 1):
        how = outcome(lines)
        # The running start, pulled less than 10 s after USB came up.
        if how == "cut off" and i == len(starts):
            how = "cut off (or still running)"
        count[how] = count.get(how, 0) + 1
        taken = next((int(l.split()[0]) for l in lines if "ksceUdcdActivate" in l), None)
        last = int(lines[-1].split()[0]) if lines else None
        when = "USB not taken" if taken is None else \
            f"last line {(last - taken) / 1e6:.2f} s after taking USB"
        print(f"{i:3}  {how:10}  {when}  ({header})")
        if how != "held":
            for line in lines[-tail:] if tail else []:
                print("       ", line)
    print(", ".join(f"{n} {how}" for how, n in count.items()))


def main():
    p = argparse.ArgumentParser(description=__doc__,
                                formatter_class=argparse.RawDescriptionHelpFormatter)
    p.add_argument("log", nargs="?", help="a pulled VitaSync_boot.txt")
    p.add_argument("--since", default="2026-11-21", help="PC side: first day (default %(default)s)")
    p.add_argument("--short", type=float, default=3, metavar="S",
                   help="PC side: list the sessions under S seconds (default %(default)s)")
    p.add_argument("--tail", type=int, default=25, metavar="N",
                   help="start-up log: last lines shown of a start that didn't hold (default %(default)s)")
    a = p.parse_args()
    if a.log:
        show_boot(a.log, a.tail)
    else:
        show_pc(a.since, a.short)


if __name__ == "__main__":
    main()
