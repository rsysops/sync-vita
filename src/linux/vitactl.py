#!/usr/bin/env python3
"""Drive a PS Vita running the VitaSync plugin from Linux: see its screen and
send it buttons, sticks and touches over USB.

  vitactl.py watch start|stop|status   keep the screen in latest.png (3 fps);
                                       when the Vita leaves USB (VitaShell's USB
                                       transfer, the cable), watch waits and
                                       restarts once it's back, until watch stop
             start --size WxH          video size: 960x544 (default), 896x504,
                                       864x488, 480x272 (all ~60 frames/s);
                                       shots are always 960x544
             start --audio             also the Vita's sound (plugin build 101+),
                                       kept with the video for `record`; the Vita
                                       keeps playing it (build 107+; before, or on
                                       an unknown firmware, silent until `watch stop`)
  vitactl.py press BTN... [ms]         tap buttons (default 150 ms)
  vitactl.py hold BTN... ms            hold buttons
  vitactl.py stick L|R x y ms          move a stick (0-255, 128 = centre)
  vitactl.py touch [T] x y [ms]        one finger (default 150 ms)
  vitactl.py touch2 [T] x1 y1 x2 y2 [ms]   two fingers
  vitactl.py swipe [T] x1 y1 x2 y2 [ms]    one finger moving (default 300 ms)
  vitactl.py pinch [T] x y d1 d2 [ms]      two fingers spreading from d1 to d2 apart
  vitactl.py shot NAME                 save the next screen frame as NAME
  vitactl.py record SECONDS FILE.mkv [--before S]
                                       save every frame of the next SECONDS (and
                                       of the S seconds before, up to 15) to FILE;
                                       the sound is shifted to match the picture
  vitactl.py analyze FILE.mkv          frame rate, freezes, sudden changes and
                                       input-to-screen delays of a recording; with
                                       sound: loudness, silences, sudden sounds and
                                       input-to-sound delays
  vitactl.py run FILE                  run commands from FILE (plus "wait ms")
  vitactl.py kill                      quit the game in front: PS, then peel its
                                       LiveArea page off (run it from the game)
  vitactl.py status                    devices, watch, and what the Vita reports
  vitactl.py version                   this script's, the plugin's and the Cast
                                       app's versions, and whether they match

Cast the PC's screen and sound to the Vita, the Vita's controls back as a
gamepad, touchscreen, mouse and keyboard (plugin build 153+; 156+ for the
mouse and keyboard, 159+ for the sticks as a mouse; VitaSync Cast app
running):
  vitactl.py cast start [SOURCE] [--usb | --wifi | --vita IP] [--fps N]
                       [--bitrate 8M] [--encoder x264|vaapi]
                       [--qp N] [--no-sound] [--no-default-sink | --also-local]
                       [--av-offset MS] [--map PROFILE|FILE] [--kbd-layout fr|us]
                       [--pick-screen]
                                       Over USB when the Vita is on its cable
                                       (with the plugin), else over Wi-Fi;
                                       --usb or --wifi forces one. Wi-Fi: the
                                       Vita is searched on the network (and at
                                       its last address); --vita IP gives the
                                       address the app's idle screen shows. The
                                       first time, the PC pairs with it (below)
                                       SOURCE: nothing (the whole screen), an
                                       area WxH+X+Y (X11 only), a video file, or
                                       --test. Under Wayland, the desktop asks
                                       which screen the first time, or again with
                                       --pick-screen (needs wayland_grab.py);
                                       x264 aims at --bitrate, vaapi (Intel GPU)
                                       uses a constant --qp (default 24).
                                       Over Wi-Fi, x264 goes on after a lost
                                       picture (a few wrong blocks for 0.2 s)
                                       where vaapi waits for a keyframe.
                                       Screen sound: on the Vita instead of the
                                       PC, until cast stop (the "PSVita" output
                                       becomes the PC's default).
                                       --also-local: on both (the Vita ~0.1 s
                                       later). --no-default-sink: only what you
                                       send to the "PSVita" output.
                                       --av-offset: sound held back
                                       on the Vita (default 80 ms; for a file
                                       or the test pattern 30, or 160 over
                                       Wi-Fi or with an ffmpeg older than 7,
                                       a little more for a film; more: fewer
                                       cuts over Wi-Fi; less
                                       with a Bluetooth headset, which
                                       adds its own delay). --kbd-layout:
                                       the PC's layout, for the text typed
                                       on the Vita's keyboard (default: the
                                       desktop's first)
                                       --map: what the controls do (below)
                                       With watch running, x264 and watch
                                       can starve the CPU: both starts warn
  vitactl.py cast stop
  vitactl.py cast pair [--vita IP]     pair this PC with the Vita for Wi-Fi (once):
                                       the app on its idle screen shows a code,
                                       typed here, then cross on the Vita
  vitactl.py cast pair --list          the Vitas paired with this PC
  vitactl.py cast unpair VITA_ID|IP|--all   this PC forgets a Vita (the Vita
                                       keeps this PC until a fifth one pairs)
  vitactl.py cast map PROFILE|FILE     change what the controls do, live
  vitactl.py cast map --show [PROFILE|FILE]   print a map (default: the one in use)
  vitactl.py map learn [PROFILE]       press a Vita control, then the key or mouse
                                       button it should be (cast running)
  vitactl.py map edit [PROFILE]        the same in a window (GTK 3)
  vitactl.py cast measure              how long the desktop takes to show a change
                                       (10 s, once for each screen): the delay
                                       shown on the Vita (START + SELECT, "FPS
                                       and latency") then counts it
  vitactl.py cast --bench [SECONDS]    measure the link to the Vita (default 10 s)

  The map file is ~/.config/vitasync/cast-map.conf: [default], then profiles
  that change some of its lines, as in cast-map.example.conf. On the Vita,
  START + SELECT held for 1 s during a cast opens a menu that changes the
  profile too (plugin and app 2.0.0 of protocol 9); with its "Remember"
  on, `cast start` without --map takes the last profile used. A line is
  CONTROL = TARGET. Controls: CROSS CIRCLE TRIANGLE SQUARE L R SELECT START
  UP DOWN LEFT RIGHT REAR_UL REAR_UR REAR_LL REAR_LR LONGPRESS (a finger held
  still on the screen), LSTICK RSTICK (on, none, MOUSE: moves the pointer,
  SCROLL: the wheel, up/down and left/right, smooth with plugin and app
  2.0.0 of protocol 7; plugin build 159+), TOUCH (on or none), PS (plugin
  build 168+: during a cast the Vita's shell doesn't get it), GYRO (turning
  the Vita, app 2.0.0: none; MOUSE, which moves the pointer; or PAD, a
  virtual DualShock 4 on the PC, with the gamepad's buttons and sticks and
  the motion, for games that read a controller's gyro: plugin 2.0.0 of
  protocol 8, and the udev rule's /dev/uhid line), FRONT_UL FRONT_UR
  FRONT_LL FRONT_LR (corners of the front screen, as buttons; none, the
  default, leaves them to the touchscreen; app 2.0.0). Targets: none;
  gamepad SOUTH EAST NORTH WEST TL TR TL2 TR2 SELECT START MODE THUMBL THUMBR
  HAT_UP HAT_DOWN HAT_LEFT HAT_RIGHT; MOUSE_LEFT MOUSE_RIGHT MOUSE_MIDDLE;
  Linux key names, KEY_ESC or KEY_LEFTALT+KEY_TAB (US key positions: on
  AZERTY, KEY_Q types "a"); KEYBOARD (not for the sticks or TOUCH) opens
  the Vita's own keyboard, whose text is typed on the PC with OK;
  KEYBOARD_LINES the same over several lines: its ↵ is a new line, ○ types
  it all (app 2.0.0+; an older app opens one line); GYRO_PAUSE (the gyro
  stops while it is held) and GYRO_HOLD (the gyro works only while it is
  held), for a button, a corner or PS. Plus LONGPRESS_MS (0: no long
  press, the finger touches at once), MOVE_THRESHOLD (front panel units,
  1920 across), STICK_SPEED (1-100, default 20: 1000 pixels/s, 15 wheel
  notches/s at full tilt), GYRO_SPEED_X and GYRO_SPEED_Y (1-100, default
  20: pixels per degree turned, across and up and down), FRONT_SIZE (the
  front corners' size, 10-50 % of the screen, default 25). Mouse buttons click
  where the pointer is; the long press, where the finger is.

  Casting over Wi-Fi (app 2.0.0): the PC and the Vita pair once; then
  every datagram of a cast is signed with a key only they have, so nobody
  else on the network can cast to the Vita or type on this PC through it.
  Nothing is encrypted (the Wi-Fi is). The keys are in
  ~/.config/vitasync/paired.json. The Vita listens on UDP port 20000; a
  firewall on this PC may block the search's answers, not the cast: then
  --vita IP. The Vita's controls arrive as the same "SONY PSVita" devices
  as over USB, made through /dev/uhid (the udev rule).

Files on the Vita, over the same USB cable (plugin build 119+, no VitaShell):
  vitactl.py ls [PATH]                 list a folder (default ux0:)
  vitactl.py stat PATH                 size, date and mode (0606: apps may read/write)
  vitactl.py pull [-r] REMOTE [LOCAL]  copy to the PC (-r: a folder)
  vitactl.py push [-r] LOCAL REMOTE    copy to the Vita (REMOTE ending in / or
                                       an existing folder: into it)
  vitactl.py mkdir PATH                create a folder
  vitactl.py rm PATH                   delete one file
  vitactl.py rmdir PATH                delete an empty folder
  vitactl.py mv OLD NEW                rename or move
  Paths look like ux0:data/file. Only ux0: ur0: uma0: imc0: xmc0: grw0: are
  served. Deleting or replacing anything asks first ([y/N]); without a
  terminal it's refused unless --yes is given. -r never replaces a file.
  An interrupted push or pull keeps what it copied as NAME.vstmp beside the
  target; the next push or pull of that file resumes from there (once its
  last 64 KiB match). --no-resume starts over.

Buttons: SELECT START UP RIGHT DOWN LEFT L R TRIANGLE CIRCLE CROSS SQUARE,
PS VOLUP VOLDOWN (plugin build 90+/91+), L3 R3 (PS TV and controllers only).

Touch positions are screenshot pixels (960x544). T is optional:
  --rear      the rear touchpad, at the point behind that screen pixel (build 91+)
  --force N   pressure 1-128 (default 128)

Input works with or without `watch`; `shot` and `record` need it. While it
runs, `watch` also keeps every frame of the last ~20 s in memory, so `record
--before` can save something that already happened. Input commands log their
time, so a recording shows when each input was sent. The plugin releases
all input when the video stream stops, so don't stop `watch` in the middle
of an input command. Standard library only.
"""

import array
import collections
import errno
import fcntl
import glob
import hashlib
import hmac
import json
import math
import os
import random
import re
import select
import shlex
import shutil
import signal
import socket
import struct
import subprocess
import sys
import threading
import time
import unicodedata
from datetime import datetime, timezone

# The release version; release.sh writes it here. "dev": a repository
# checkout, read from the VERSION file (see vitactl_version).
VERSION = "dev"

# SceCtrl bit values. The first 16 bits go in report bytes 1-2.
BUTTONS = {
    "SELECT": 0x0001, "L3": 0x0002, "R3": 0x0004, "START": 0x0008,
    "UP": 0x0010, "RIGHT": 0x0020, "DOWN": 0x0040, "LEFT": 0x0080,
    "L": 0x0100, "R": 0x0200,
    "TRIANGLE": 0x1000, "CIRCLE": 0x2000, "CROSS": 0x4000, "SQUARE": 0x8000,
    # Kernel buttons: not in the 16-bit mask, sent as bits of report byte 11.
    "PS": 0x10000, "VOLUP": 0x100000, "VOLDOWN": 0x200000,
}
PS = BUTTONS["PS"]
KERNEL_BUTTON_BITS = {BUTTONS["PS"]: 0x01, BUTTONS["VOLUP"]: 0x02, BUTTONS["VOLDOWN"]: 0x04}

FRONT, REAR = 0, 1
FRONT_MAX_X, FRONT_MAX_Y = 1919, 1087   # front panel units (1920x1088)
FORCE_DEFAULT = 128
REAR_BOUNDS_FALLBACK = (0, 1919, 108, 889)   # min X, max X, min Y, max Y

REPORT_ID_OUTPUT = 2      # PC -> Vita, 64 bytes on the wire
REPORT_ID_HEARTBEAT = 1   # Vita -> PC, about every 500 ms
HEARTBEAT_MAGIC = 0xC7
RESEND_S = 0.1            # the plugin drops input after 1 s without reports
# What a write or transfer gets once the Vita has left USB (VitaShell's USB
# transfer opened, cable pulled, reboot).
USB_GONE_ERRNOS = (errno.ENODEV, errno.EPROTO, errno.ESHUTDOWN)
SCREEN_W, SCREEN_H = 960, 544
AUDIO_DEVICE = "hw:CARD=PSVita,DEV=0"   # the plugin's USB sound card (build 101+)
# How much later the sound reaches the PC than the picture of the same moment
# (its time in the Vita's buffers, minus the video's own delay); `record`
# shifts the sound back by this much. Measured on 2026-11-23 with build 106 at
# 960x544: closing a submenu in Settings (the slide and the sound start
# together), 17 presses, median 17 ms, 16 of them -3 to +30 ms (one frame).
# Opening one isn't usable: its first change, a highlight flash, is too small
# for `analyze` to see. 480x272 (60 frames/s) gave the same: median 22 ms
# over 10 presses, and the sound itself is no faster. Re-measure the same way
# if the plugin's buffering changes: `analyze` prints the median as "sound vs
# picture".
AUDIO_DELAY_S = 0.017
# Sizes the plugin offers (scaled by the Vita's hardware), with the frames/s
# measured over USB 2 with plugin build 117: 960x544 53, 896x504 60,
# 864x488 60, 480x272 60 (builds 116 and older: 47, 54, 57, 60).
# (Plugin builds before 106 also offered 1280x720: upscaled, 30 frames/s at
# most, and the size being started when an experimental build hung.)
VIDEO_SIZES = ("960x544", "896x504", "864x488", "480x272")
TOUCH_SCALE = 2           # touch grid is 1920x1088
FRAME_MAX_AGE_S = 3.0     # older than this, the stream is considered stopped
WATCH_SETTLE_S = 2.0      # once the Vita is back on USB, wait this long before restarting the video
RING_SEGMENTS = 20        # watch keeps this many 1 s pieces of full-rate video
PIECE_MAX_S = 60          # a longer one has no real start (copy_piece)
RING_FILES = RING_SEGMENTS + 2   # never list the piece being written
RECORD_BEFORE_MAX_S = 15
INPUT_COMMANDS = ("press", "hold", "stick", "touch", "touch2", "swipe", "pinch", "kill")
UDEV_HINT = ("install the udev rule: sudo cp src/linux/70-vitasync.rules /etc/udev/rules.d/ "
             "&& sudo udevadm control --reload && sudo udevadm trigger")


class VitaError(Exception):
    pass


# ---- state and devices ----

def state_dir():
    base = os.environ.get("XDG_RUNTIME_DIR") or f"/tmp/vitactl-{os.getuid()}"
    path = os.path.join(base, "vitactl")
    os.makedirs(path, exist_ok=True)
    return path


def state_file(name):
    return os.path.join(state_dir(), name)


def read_sysfs(path):
    try:
        with open(path) as f:
            return f.read().strip()
    except OSError:
        return ""


def find_hidraw():
    for node in sorted(glob.glob("/sys/class/hidraw/hidraw*")):
        if "HID_ID=0003:0000054C:00001337" in read_sysfs(node + "/device/uevent"):
            return "/dev/" + os.path.basename(node)
    return None


def find_video():
    for node in sorted(glob.glob("/sys/class/video4linux/video*")):
        if read_sysfs(node + "/name") == "PSVita" and read_sysfs(node + "/index") == "0":
            return "/dev/" + os.path.basename(node)
    return None


NO_HIDRAW = "Vita not found (no 054c:1337 hidraw). Is the plugin running? Check lsusb."


def need_hidraw():
    dev = find_hidraw()
    if not dev:
        raise VitaError(NO_HIDRAW)
    return dev


def open_hidraw(dev, flags):
    try:
        return os.open(dev, flags)
    except PermissionError:
        raise VitaError(f"no permission on {dev}; {UDEV_HINT}")
    except FileNotFoundError:   # gone since find_hidraw()
        raise VitaError(NO_HIDRAW)


# ---- video (watch) ----

def watch_pid():
    """PID of our background ffmpeg, or None."""
    try:
        with open(state_file("ffmpeg.pid")) as f:
            pid = int(f.read().strip())
        with open(f"/proc/{pid}/cmdline", "rb") as f:
            if b"ffmpeg" not in f.read():
                return None
        return pid
    except (OSError, ValueError):
        return None


def frame_age():
    try:
        return time.time() - os.stat(state_file("latest.png")).st_mtime
    except OSError:
        return None


def stop_ffmpeg(pid):
    try:
        os.killpg(pid, signal.SIGTERM)
    except ProcessLookupError:
        return
    for _ in range(30):
        if not os.path.exists(f"/proc/{pid}"):
            break
        time.sleep(0.1)
    else:
        try:
            os.killpg(pid, signal.SIGKILL)
        except ProcessLookupError:
            pass


def recent_uvc_kernel_lines():
    """The last uvcvideo kernel messages from the past minute, if readable."""
    try:
        out = subprocess.run(["journalctl", "-k", "--since=-60s", "--no-pager", "-q"],
                             capture_output=True, text=True, timeout=5).stdout
    except (OSError, subprocess.SubprocessError):
        return []
    return [l for l in out.splitlines() if "uvcvideo" in l][-3:]


def watch_size():
    try:
        with open(state_file("size")) as f:
            return f.read().strip() or "960x544"
    except OSError:
        return "960x544"


def watch_audio():
    try:
        with open(state_file("audio")) as f:
            return f.read().strip() == "1"
    except OSError:
        return False


def audio_card_present():
    try:
        with open("/proc/asound/cards") as f:
            return "PSVita" in f.read()
    except OSError:
        return False


# `watch start` runs `watch _run` in the background: a small supervisor that
# starts ffmpeg as its child. When the Vita leaves USB (VitaShell's USB
# transfer, the cable, a reboot), the supervisor waits for it, with no time
# limit, and restarts the video once it's back: a single attempt each time,
# never a loop (see start_ffmpeg). Its state is in watch.state, its events
# in watch.log.

def watch_sup_pid():
    """PID of the watch supervisor, or None."""
    try:
        with open(state_file("watch.pid")) as f:
            pid = int(f.read().strip())
        with open(f"/proc/{pid}/cmdline", "rb") as f:
            if b"watch\0_run" not in f.read():
                return None
        return pid
    except (OSError, ValueError):
        return None


def watch_status():
    """The supervisor's state: {"state": starting|running|waiting|failed,
    "since": time, "msg": text}, or {}."""
    try:
        with open(state_file("watch.state")) as f:
            return json.load(f)
    except (OSError, ValueError):
        return {}


def watch_set_state(state, msg=""):
    tmp = state_file("watch.state.tmp")
    with open(tmp, "w") as f:
        json.dump({"state": state, "since": time.time(), "msg": msg}, f)
    os.replace(tmp, state_file("watch.state"))


def watch_log(msg):
    with open(state_file("watch.log"), "a") as f:
        f.write(f"{time.strftime('%H:%M:%S')} {msg}\n")


def remove_state(*names):
    for name in names:
        try:
            os.remove(state_file(name))
        except OSError:
            pass


def stop_child(proc):
    if proc.poll() is None:
        proc.terminate()
        try:
            proc.wait(timeout=3)
        except subprocess.TimeoutExpired:
            proc.kill()
            proc.wait()


def vita_on_usb(audio):
    return bool(find_video() and find_hidraw() and (not audio or audio_card_present()))


def start_ffmpeg(size, audio, stop=()):
    """Start ffmpeg (a child of the caller) and wait for its first frame.
    Returns (process, video device); raises VitaError if it doesn't start."""
    video = find_video()
    if not video:
        raise VitaError("Vita video not found (no /dev/video* named PSVita). Is the plugin running?")
    if audio and not audio_card_present():
        raise VitaError("no PSVita sound card (arecord -l); the plugin needs build 101 or later")
    latest = state_file("latest.png")
    log_path = state_file("ffmpeg.log")
    ring = ring_dir()
    shutil.rmtree(ring, ignore_errors=True)
    os.makedirs(ring)
    # One process, one stream: latest.png at 3 fps for `shot`, and every frame
    # in 1 s pieces stamped with wall-clock time (-ts mono2abs, -copyts) for
    # `record`. Each piece starts at time 0 (concat needs real lengths); the
    # list keeps its wall-clock start. The pieces wrap around, so memory use
    # stays bounded.
    # With --audio, the Vita's sound card is a second input: ALSA stamps its
    # packets with the wall clock too, so the pieces carry both in sync.
    # (Stereo is ALSA's default; its -channels option is gone from ffmpeg 9.)
    sound_in = ["-f", "alsa", "-thread_queue_size", "1024", "-sample_rate", "48000",
                "-i", AUDIO_DEVICE] if audio else []
    sound_out = ["-map", "1:a", "-c:a", "pcm_s16le"] if audio else []
    cmd = ["ffmpeg", "-hide_banner", "-loglevel", "warning", "-nostdin", "-y",
           "-f", "v4l2", "-ts", "mono2abs", "-input_format", "nv12",
           "-thread_queue_size", "32", "-video_size", size, "-i", video] + sound_in + [
           "-copyts",
           "-map", "0:v", "-vf", f"fps=3,scale={SCREEN_W}:{SCREEN_H}",
           "-f", "image2", "-update", "1", "-atomic_writing", "1", latest,
           "-map", "0:v", "-c:v", "libx264", "-preset", "ultrafast", "-crf", "12",
           "-g", "10", "-fps_mode", "passthrough"] + sound_out + [
           "-f", "segment", "-segment_time", "1", "-segment_wrap", str(RING_FILES),
           "-segment_format", "matroska", "-reset_timestamps", "1",
           "-segment_list", os.path.join(ring, "list.csv"), "-segment_list_type", "csv",
           "-segment_list_size", str(RING_SEGMENTS), os.path.join(ring, "%03d.mkv")]
    # A single attempt: on 2026-11-21, three quick retries after the Vita
    # stopped answering video setup requests were followed by a crash.
    started = time.time()
    with open(log_path, "w") as log:
        proc = subprocess.Popen(cmd, stdin=subprocess.DEVNULL, stdout=log,
                                stderr=subprocess.STDOUT)
    with open(state_file("ffmpeg.pid"), "w") as f:
        f.write(str(proc.pid))
    while time.time() - started < 8 and proc.poll() is None and not stop:
        age = frame_age()
        if age is not None and age < time.time() - started:
            return proc, video
        time.sleep(0.1)
    stop_child(proc)
    remove_state("ffmpeg.pid")
    if stop:
        raise VitaError("stopped")
    tail = read_sysfs(log_path).splitlines()[-3:]
    kernel = recent_uvc_kernel_lines()
    raise VitaError(
        "video did not start. ffmpeg said:\n  " + "\n  ".join(tail) +
        ("\nkernel said:\n  " + "\n  ".join(kernel) if kernel else "") +
        "\nDon't retry in a loop (repeated attempts once crashed the Vita). "
        "Unplug and replug the cable, then try once more; if it still fails, "
        "power the Vita off and on and run henlo.")


def watch_run(size, audio):
    """The background supervisor (watch start runs it)."""
    stop = []
    signal.signal(signal.SIGTERM, lambda *a: stop.append(1))
    signal.signal(signal.SIGINT, lambda *a: stop.append(1))
    proc = None

    def pause(seconds):
        end = time.time() + seconds
        while not stop and time.time() < end:
            time.sleep(0.1)

    try:
        watch_set_state("starting")
        try:
            proc, video = start_ffmpeg(size, audio, stop)
        except VitaError as e:
            if not stop:
                watch_set_state("failed", str(e))
            return
        watch_set_state("running")
        watch_log(f"started ({video}, {size}{' with sound' if audio else ''})")
        while True:
            pause(0.5)
            if stop:
                return
            if proc.poll() is None and find_video():
                continue
            # ffmpeg ended or the video device went. ffmpeg may end a moment
            # before the device disappears: give it 2 s.
            end = time.time() + 2
            while find_video() and time.time() < end and not stop:
                time.sleep(0.1)
            if stop:
                return
            if find_video():
                stop_child(proc)
                tail = read_sysfs(state_file("ffmpeg.log")).splitlines()[-3:]
                msg = ("ffmpeg ended while the Vita was still on USB. ffmpeg said:\n  " +
                       "\n  ".join(tail))
                watch_log(msg)
                watch_set_state("failed", msg)
                return
            stop_child(proc)
            proc = None
            remove_state("ffmpeg.pid")
            left = time.time()
            watch_set_state("waiting")
            watch_log("the Vita left USB; waiting for it")
            while True:
                while not stop and not vita_on_usb(audio):
                    time.sleep(0.5)
                if stop:
                    return
                # The plugin has retaken USB; let the video side settle.
                pause(WATCH_SETTLE_S)
                if stop:
                    return
                if vita_on_usb(audio):
                    break
            watch_log(f"back on USB after {time.time() - left:.1f} s; restarting the video")
            watch_set_state("starting")
            try:
                proc, video = start_ffmpeg(size, audio, stop)
            except VitaError as e:
                if not stop:
                    watch_log("restart failed")
                    watch_set_state("failed", str(e))
                return
            watch_set_state("running")
            watch_log(f"restarted ({video}), {time.time() - left:.1f} s after leaving")
    finally:
        if proc:
            stop_child(proc)
        remove_state("ffmpeg.pid")


def watch_start(size="960x544", audio=False):
    if size not in VIDEO_SIZES:
        raise VitaError(f"--size must be one of {', '.join(VIDEO_SIZES)}")
    sup = watch_sup_pid()
    if sup or watch_pid():
        if watch_size() != size or watch_audio() != audio:
            raise VitaError(f"watch is running at {watch_size()}"
                            f"{' with sound' if watch_audio() else ''}; "
                            "`watch stop` first to change size or sound")
        print(f"watch already {watch_state()}")
        return
    # The supervisor checks these too; here they fail at once.
    if not find_video():
        raise VitaError("Vita video not found (no /dev/video* named PSVita). Is the plugin running?")
    if audio and not audio_card_present():
        raise VitaError("no PSVita sound card (arecord -l); the plugin needs build 101 or later")
    remove_state("watch.state", "watch.log", "ffmpeg.pid")
    with open(state_file("size"), "w") as f:
        f.write(size)
    with open(state_file("audio"), "w") as f:
        f.write("1" if audio else "0")
    with open(state_file("watch.log"), "a") as log:
        proc = subprocess.Popen([sys.executable, os.path.abspath(__file__), "watch", "_run",
                                 size, "1" if audio else "0"],
                                stdin=subprocess.DEVNULL, stdout=log, stderr=subprocess.STDOUT,
                                start_new_session=True)
    with open(state_file("watch.pid"), "w") as f:
        f.write(str(proc.pid))
    deadline = time.time() + 12
    while time.time() < deadline:
        st = watch_status()
        if st.get("state") == "running":
            print(f"watch started ({find_video()}); screen in {state_file('latest.png')}")
            # cast.json may not be there yet right after cast start: x264 is the default.
            if cast_pid() and cast_state().get("encoder", "x264") == "x264":
                print(f"warning: {WATCH_CAST_WARNING}")
            return
        if st.get("state") == "failed" or proc.poll() is not None:
            proc.wait()
            msg = st.get("msg") or ("watch's helper ended:\n  " + "\n  ".join(
                read_sysfs(state_file("watch.log")).splitlines()[-5:]))
            remove_state("watch.pid", "watch.state")
            raise VitaError(msg)
        time.sleep(0.1)
    stop_ffmpeg(proc.pid)
    remove_state("watch.pid", "watch.state", "ffmpeg.pid")
    raise VitaError("video did not start within 12 s. Don't retry in a loop (repeated "
                    "attempts once crashed the Vita). Unplug and replug the cable, then try "
                    "once more; if it still fails, power the Vita off and on and run henlo.")


def watch_stop():
    sup, pid = watch_sup_pid(), watch_pid()
    if not sup and not pid:
        remove_state("watch.pid", "watch.state")
        print("watch not running")
        return
    # The supervisor and its ffmpeg share a process group; a watch from an
    # older vitactl is ffmpeg alone, in its own group.
    stop_ffmpeg(sup or pid)
    if pid and sup and os.path.exists(f"/proc/{pid}"):
        try:    # still there after its supervisor (its own group is the supervisor's)
            os.kill(pid, signal.SIGKILL)
        except ProcessLookupError:
            pass
    remove_state("watch.pid", "watch.state", "ffmpeg.pid")
    print("watch stopped")


def watch_state():
    sup, st = watch_sup_pid(), watch_status()
    state = st.get("state")
    if sup and state == "waiting":
        return (f"waiting for the Vita (it left USB {time.time() - st['since']:.0f} s ago); "
                "restarts the video when it's back")
    if sup and state == "starting":
        return "starting the video"
    pid = watch_pid()
    age = frame_age()
    if not pid:
        if not sup and state == "failed":
            return ("stopped: " + st.get("msg", "").replace("\n", "\n        ") +
                    f"\n        (times in {state_file('watch.log')})")
        return "not running"
    if age is None or age > FRAME_MAX_AGE_S:
        return f"running (pid {pid}) but no recent frame" + ("" if age is None else f" (last {age:.0f} s ago)")
    rate = ring_rate()
    rate = f", {rate:.1f} frames/s over the last {RATE_PIECES} s" if rate else ""
    sound = " with sound" if watch_audio() else ""
    return (f"running (pid {pid}) at {watch_size()}{sound}{rate}, last frame {age:.1f} s ago, "
            f"{state_file('latest.png')}")


RATE_PIECES = 5


def ring_rate():
    """Frames per second the Vita delivered over the last complete pieces."""
    pieces = ring_pieces()[-RATE_PIECES:]
    if len(pieces) < 2:
        return None
    frames = 0
    for path, _, _ in pieces:
        r = subprocess.run(["ffprobe", "-v", "error", "-count_packets", "-select_streams", "v:0",
                            "-show_entries", "stream=nb_read_packets", "-of", "csv=p=0", path],
                           capture_output=True, text=True)
        try:
            frames += int(r.stdout.split(",")[0])
        except ValueError:
            return None
    # Right after a start the first pieces can be empty: no figure yet.
    return frames / (pieces[-1][2] - pieces[0][1]) if frames else None


def need_watch():
    age = frame_age()
    if not watch_pid() or age is None or age > FRAME_MAX_AGE_S:
        if watch_sup_pid():
            raise VitaError(f"video is not streaming: watch is {watch_state()}")
        raise VitaError("video is not streaming; run `vitactl.py watch start` first")


def shot(name):
    need_watch()
    # A frame written at least 0.2 s after now, so it shows the effect of the
    # input sent just before, not a frame already in the pipeline.
    after = time.time() + 0.2
    deadline = time.time() + 3
    latest = state_file("latest.png")
    while time.time() < deadline:
        try:
            if os.stat(latest).st_mtime >= after:
                shutil.copyfile(latest, name)
                print(name)
                return
        except OSError:
            pass
        time.sleep(0.05)
    raise VitaError("no new frame within 3 s; is watch still running?")


# ---- recording ----

def ring_dir():
    return state_file("ring")


def log_input(argv):
    """Note when an input command starts, for `record`. Kept short."""
    path = state_file("inputs.log")
    try:
        if os.path.getsize(path) > 200_000:
            with open(path) as f:
                keep = f.readlines()[-500:]
            with open(path, "w") as f:
                f.writelines(keep)
    except OSError:
        pass
    with open(path, "a") as f:
        f.write(f"{time.time():.3f}\t{' '.join(argv)}\n")


def inputs_between(t0, t1):
    out = []
    try:
        with open(state_file("inputs.log")) as f:
            for line in f:
                stamp, _, what = line.rstrip("\n").partition("\t")
                t = float(stamp)
                if t0 <= t <= t1:
                    out.append({"t": round(t - t0, 3), "input": what})
    except (OSError, ValueError):
        pass
    return out


def ring_pieces():
    """[(file, start, end)] in wall-clock seconds, oldest first."""
    out = []
    try:
        with open(os.path.join(ring_dir(), "list.csv")) as f:
            for line in f:
                parts = line.strip().split(",")
                if len(parts) == 3:
                    out.append((os.path.join(ring_dir(), parts[0]),
                                float(parts[1]), float(parts[2])))
    except (OSError, ValueError):
        return []
    return out


def copy_piece(path, start, end, copy):
    """Copies a piece, its timestamps starting at 0; returns its start.
    ffmpeg leaves the first piece's own on the wall clock and lists it as
    starting at 0 (6.1 and 9.0): a recording with it was empty."""
    if end - start < PIECE_MAX_S:
        shutil.copyfile(path, copy)
        return start
    r = run_quiet(["ffprobe", "-v", "error", "-show_entries", "format=start_time",
                   "-of", "csv=p=0", path], "reading the first piece")
    run_quiet(["ffmpeg", "-hide_banner", "-loglevel", "error", "-nostdin", "-y", "-i", path,
               "-map", "0", "-c", "copy", copy], "reading the first piece")
    return float(r.stdout)


def run_quiet(cmd, what):
    r = subprocess.run(cmd, capture_output=True, text=True)
    if r.returncode != 0:
        tail = "\n  ".join(r.stderr.strip().splitlines()[-4:])
        raise VitaError(f"{what} failed:\n  {tail}")
    return r


def warn_audio_route():
    """A note when the plugin isn't capturing the Vita's sound (build 200+)."""
    hid = find_hidraw()
    try:
        hb = read_heartbeat(hid, timeout=1.0) if hid else None
    except VitaError:
        hb = None
    if not hb or hb[63] < 200:
        return
    code, words = audio_route(hb)
    if code in AUDIO_ROUTE_REFUSED:
        print(f"note: the sound will be silent: the Vita's sound route was {words.split(',')[0]}; "
              "the capture starts by itself once the route is free (vitactl.py status)")


def cmd_record(args):
    before = 0.0
    if "--before" in args:
        i = args.index("--before")
        if i + 1 >= len(args):
            raise VitaError("--before needs seconds")
        try:
            before = float(args[i + 1])
        except ValueError:
            raise VitaError(f"bad --before {args[i + 1]!r}")
        args = args[:i] + args[i + 2:]
    if len(args) != 2:
        raise VitaError("usage: record SECONDS FILE.mkv [--before S]")
    try:
        secs = float(args[0])
    except ValueError:
        raise VitaError(f"bad SECONDS {args[0]!r}")
    if not 0 <= secs <= 300 or not 0 <= before <= RECORD_BEFORE_MAX_S or secs + before <= 0:
        raise VitaError(f"SECONDS must be 0-300 and --before 0-{RECORD_BEFORE_MAX_S}, not both 0")
    record(secs, args[1], before)


def record(secs, name, before):
    need_watch()
    now = time.time()
    t0, t1 = now - before, now + secs
    if watch_audio():
        warn_audio_route()
    tmp = os.path.join(state_dir(), f"rec-{os.getpid()}")
    os.makedirs(tmp, exist_ok=True)
    try:
        # Copy each piece as soon as it is complete: the ring wraps after
        # about RING_FILES seconds, so long recordings can't wait until the end.
        saved = {}   # start -> (copy, start, end)
        deadline = t1 + 5
        while True:
            for path, start, end in ring_pieces():
                if end > t0 and start < t1 + AUDIO_DELAY_S and start not in saved:
                    copy = os.path.join(tmp, f"{len(saved):04d}.mkv")
                    saved[start] = (copy, copy_piece(path, start, end, copy), end)
            if saved and max(e for _, _, e in saved.values()) >= t1 + AUDIO_DELAY_S:
                break
            if time.time() > deadline:
                raise VitaError("the video pieces stopped coming; is watch still running?")
            time.sleep(0.2)
        pieces = sorted(saved.values(), key=lambda p: p[1])
        first = pieces[0][1]
        if first > t0 + 0.2:
            print(f"note: frames only from {first - t0:.1f} s after the requested start "
                  "(watch started recently)")
        listing = os.path.join(tmp, "list.txt")
        with open(listing, "w") as f:
            f.writelines(f"file '{p[0]}'\n" for p in pieces)
        start = max(t0, first) - first
        end = start + (t1 - max(t0, first))
        sound = has_audio(pieces[0][0])
        # The sound stamped t + AUDIO_DELAY_S goes with the frame stamped t.
        sound_args = ["-af", f"atrim=start={start + AUDIO_DELAY_S:.3f}:"
                      f"end={end + AUDIO_DELAY_S:.3f},asetpts=PTS-STARTPTS",
                      "-c:a", "pcm_s16le"] if sound else []
        run_quiet(["ffmpeg", "-hide_banner", "-loglevel", "error", "-nostdin", "-y",
                   "-f", "concat", "-safe", "0", "-i", listing,
                   "-vf", f"trim=start={start:.3f}:end={end:.3f},setpts=PTS-STARTPTS",
                   "-c:v", "libx264", "-preset", "veryfast", "-crf", "12",
                   "-fps_mode", "passthrough"] + sound_args + [name], "saving the recording")
    finally:
        shutil.rmtree(tmp, ignore_errors=True)
    t0 = max(t0, first)
    info = {"start": round(t0, 3), "seconds": round(t1 - t0, 3), "audio": sound,
            "inputs": inputs_between(t0, t1)}
    if sound:
        info["audio_delay"] = AUDIO_DELAY_S
    with open(name + ".json", "w") as f:
        json.dump(info, f, indent=1)
    frames = frame_times(name)
    print(f"{name}: {len(frames)} frames over {t1 - t0:.1f} s{' with sound' if sound else ''}, "
          f"{len(info['inputs'])} inputs (in {name}.json)")


# ---- analysis ----

def frame_times(name):
    r = run_quiet(["ffprobe", "-v", "error", "-select_streams", "v:0",
                   "-show_entries", "frame=best_effort_timestamp_time",
                   "-of", "csv=p=0", name], "reading frame times")
    out = []
    for line in r.stdout.split():
        field = line.split(",")[0]
        if field not in ("", "N/A"):
            out.append(float(field))
    return out


def filter_times(name, vf, key):
    """Run a filter chain ending in a logging filter; return what it logged
    for each frame, as {time: text after key}."""
    r = subprocess.run(["ffmpeg", "-hide_banner", "-nostdin", "-i", name, "-vf", vf,
                        "-f", "null", "-"], capture_output=True, text=True)
    out = []
    for line in r.stderr.splitlines():
        if key in line:
            out.append(line)
    return out


def has_audio(name):
    r = subprocess.run(["ffprobe", "-v", "error", "-select_streams", "a", "-show_entries",
                        "stream=index", "-of", "csv=p=0", name], capture_output=True, text=True)
    return bool(r.stdout.strip())


SOUND_STEP = 0.01        # loudness windows: 10 ms
SILENT_DB = -60.0
ONSET_DB = 12.0          # a sudden sound: this much above the 200 ms before it...
ONSET_FLOOR_DB = -50.0   # ...and louder than this


def loudness(name):
    """RMS level in dBFS of each 10 ms of the (mono-mixed) sound."""
    r = subprocess.run(["ffmpeg", "-hide_banner", "-loglevel", "error", "-nostdin", "-i", name,
                        "-map", "0:a", "-ac", "1", "-ar", "48000", "-f", "s16le", "-"],
                       capture_output=True)
    pcm = array.array("h")
    pcm.frombytes(r.stdout[:len(r.stdout) // 2 * 2])
    n = int(48000 * SOUND_STEP)
    out = []
    for i in range(0, len(pcm) - n + 1, n):
        power = sum(x * x for x in pcm[i:i + n]) / n
        out.append(10 * math.log10(power / 32768 ** 2) if power > 0 else -120.0)
    return out


def sound_onsets(db):
    """Indexes of windows where a sound starts suddenly."""
    onsets, last = [], -100
    for k in range(20, len(db)):
        before = sorted(db[k - 20:k])[10]
        if db[k] >= before + ONSET_DB and db[k] > ONSET_FLOOR_DB and k - last >= 10:
            onsets.append(k)
            last = k
    return onsets


def sound_section(name, info, lines, events, duration):
    """Add the sound part of the report; returns the onset times."""
    db = loudness(name)
    if not db:
        lines.append("sound: none decoded")
        return []
    k_sound = next((k for k, v in enumerate(db) if v > SILENT_DB), None)
    power = sum(10 ** (v / 10) for v in db) / len(db)
    lines.append(f"sound: {len(db) * SOUND_STEP:.2f} s, peak {max(db):.1f} dB, average "
                 f"{10 * math.log10(power) if power > 0 else -120:.1f} dB, "
                 f"{100 * sum(1 for v in db if v <= SILENT_DB) / len(db):.0f}% silent "
                 f"(below {SILENT_DB:.0f} dB)")
    if k_sound is None:
        lines.append("  silent all along")
        return []
    run = 0
    silences = []
    for k in range(k_sound, len(db) + 1):
        if k < len(db) and db[k] <= SILENT_DB:
            run += 1
            continue
        if run * SOUND_STEP >= 0.1:
            silences.append(((k - run) * SOUND_STEP, run * SOUND_STEP))
        run = 0
    for t, length in silences[:10]:
        lines.append(f"  silence for {length * 1000:.0f} ms from {t:.3f} s")
    onsets = [k * SOUND_STEP for k in sound_onsets(db)]
    for t in onsets[:15]:
        lines.append(f"  sudden sound at {t:.3f} s ({db[int(round(t / SOUND_STEP))]:.0f} dB)")
        events.append((t, "sound"))
    if "audio_delay" in info:
        lines.append(f"  (sound shifted {info['audio_delay'] * 1000:.0f} ms earlier to match the "
                     "picture: its extra delay in the Vita's buffers, measured)")
    else:
        lines.append("  (sound not shifted to match the picture: it comes about 17 ms late; "
                     "made before that correction or not by `record`)")
    return onsets


def sound_response(onsets, t_in):
    """(text, delay in seconds or None)"""
    after = [t for t in onsets if t_in < t <= t_in + 1.5]
    if not after:
        return "no new sound within 1.5 s", None
    return f"sound reacts {(after[0] - t_in) * 1000:.0f} ms later", after[0] - t_in


SMALL_W, SMALL_H = 120, 68   # analysis works on small grey frames


def small_frames(name):
    r = subprocess.run(["ffmpeg", "-hide_banner", "-loglevel", "error", "-nostdin", "-i", name,
                        "-vf", f"scale={SMALL_W}:{SMALL_H},format=gray", "-fps_mode", "passthrough",
                        "-f", "rawvideo", "-"], capture_output=True)
    size = SMALL_W * SMALL_H
    return [r.stdout[i:i + size] for i in range(0, len(r.stdout) - size + 1, size)]


def changed(a, b):
    """Share of pixels that changed clearly between two small frames."""
    return sum(1 for x, y in zip(a, b) if abs(x - y) > 24) / len(a)


def input_response(times, small, t_in, events):
    """When the screen first reacts to an input: the first frame that differs
    from the one at the input by more than the screen changes by itself in
    the 0.3 s before it. Returns (text, delay in seconds or None)."""
    if not small:
        return "no frame comparison", None
    ref = max((i for i, t in enumerate(times) if t <= t_in), default=None)
    if ref is None:
        return "sent before the recording started", None
    start = max((i for i, t in enumerate(times) if t <= t_in - 0.3), default=0)
    by_itself = max((changed(small[start], small[j]) for j in range(start, ref + 1)), default=0)
    for j in range(ref + 1, len(times)):
        if times[j] > t_in + 1.5:
            break
        if changed(small[ref], small[j]) > max(by_itself + 0.02, 0.02):
            events.append((times[j], "response"))
            return f"screen reacts {(times[j] - t_in) * 1000:.0f} ms later", times[j] - t_in
    return "no visible reaction within 1.5 s", None


def analyze(name):
    if not os.path.exists(name):
        raise VitaError(f"no such file: {name}")
    info = {}
    try:
        with open(name + ".json") as f:
            info = json.load(f)
    except (OSError, ValueError):
        pass
    times = frame_times(name)
    if len(times) < 2:
        raise VitaError("fewer than 2 frames in the recording")
    duration = times[-1] - times[0]
    gaps = [b - a for a, b in zip(times, times[1:])]
    typical = sorted(gaps)[len(gaps) // 2]

    # Pictures that differ from the one before (mpdecimate drops repeats).
    unique = []
    for line in filter_times(name, "mpdecimate,showinfo", "pts_time:"):
        try:
            unique.append(float(line.split("pts_time:")[1].split()[0]))
        except (IndexError, ValueError):
            pass
    # Sudden changes: a quarter of the screen or more changing in one frame
    # (cuts, flashes, a dialog appearing).
    small = small_frames(name)
    if len(small) != len(times):
        small = []
    changes = [(times[i], changed(small[i - 1], small[i]))
               for i in range(1, len(small)) if changed(small[i - 1], small[i]) >= 0.25]

    lines = [f"{name}: {len(times)} frames over {duration:.2f} s"]
    lines.append(f"stream: {len(times) / duration:.1f} frames/s delivered, "
                 f"typical gap {typical * 1000:.0f} ms, longest {max(gaps) * 1000:.0f} ms")
    late = [(times[i], g) for i, g in enumerate(gaps) if g > max(2.5 * typical, 0.05)]
    for t, g in late[:10]:
        lines.append(f"  stream gap: {g * 1000:.0f} ms after {t:.3f} s (frames lost or late on USB)")
    events = []
    if unique:
        lines.append(f"picture: {len(unique)} different pictures, "
                     f"{len(unique) / duration:.1f}/s on average (the game's real frame rate, "
                     "if the screen moves all the time)")
        per_s = {}
        for t in unique:
            per_s[int(t)] = per_s.get(int(t), 0) + 1
        lines.append("  per second: " + " ".join(f"{per_s.get(s, 0)}" for s in range(int(duration) + 1)))
        holds = [(a, b - a) for a, b in zip(unique, unique[1:] + [times[-1]]) if b - a >= 0.1]
        for t, h in holds[:15]:
            lines.append(f"  unchanged for {h * 1000:.0f} ms from {t:.3f} s")
            events.append((t + h, "after-still"))
    for t, share in changes[:15]:
        lines.append(f"  sudden change at {t:.3f} s ({share * 100:.0f}% of the screen)")
        events.append((max(t - typical, 0), "before-change"))
        events.append((t, "change"))
    onsets = sound_section(name, info, lines, events, duration) if has_audio(name) else None
    gaps_av = []   # sound reaction minus screen reaction, per input
    for inp in info.get("inputs", []):
        screen, t_screen = input_response(times, small, inp["t"], events)
        line = f"  input at {inp['t']:.3f} s: {inp['input']}, {screen}"
        if onsets is not None:
            sound, t_sound = sound_response(onsets, inp["t"])
            line += ", " + sound
            # Further apart, they are most likely not the same event (an input
            # that only woke a cursor, paired with the next input's sound).
            if t_screen is not None and t_sound is not None and abs(t_sound - t_screen) <= 0.25:
                gaps_av.append(t_sound - t_screen)
        lines.append(line)
    if len(gaps_av) >= 3:
        gaps_av.sort()
        lines.append(f"sound vs picture: the sound reacts {gaps_av[len(gaps_av) // 2] * 1000:+.0f} ms "
                     f"after the screen (median of {len(gaps_av)} inputs, "
                     f"{gaps_av[0] * 1000:+.0f} to {gaps_av[-1] * 1000:+.0f} ms)")

    if not small:
        lines.append("  (frame comparison skipped: frame count mismatch)")
    out = os.path.splitext(name)[0] + "-analysis"
    shutil.rmtree(out, ignore_errors=True)
    os.makedirs(out)
    for i, (t, kind) in enumerate(sorted(set(events))[:24], 1):
        run_quiet(["ffmpeg", "-hide_banner", "-loglevel", "error", "-nostdin", "-y",
                   "-ss", f"{t:.3f}", "-i", name, "-frames:v", "1",
                   os.path.join(out, f"{i:02d}-{t:07.3f}s-{kind}.png")], "saving a frame")
    # One overview sheet: 16 frames spread over the recording, 4x4, 960x544.
    step = max(len(times) // 16, 1)
    run_quiet(["ffmpeg", "-hide_banner", "-loglevel", "error", "-nostdin", "-y", "-i", name,
               "-vf", f"select='not(mod(n\\,{step}))',scale=240:136,tile=4x4",
               "-fps_mode", "passthrough", "-frames:v", "1", os.path.join(out, "sheet.png")],
              "making the overview sheet")
    lines.append(f"sheet.png: 16 frames, one every {step * duration / len(times):.2f} s, "
                 "left to right, top to bottom")
    if onsets is not None:
        run_quiet(["ffmpeg", "-hide_banner", "-loglevel", "error", "-nostdin", "-y", "-i", name,
                   "-filter_complex",
                   # Square-root scale so quiet sounds show; black background.
                   f"color=c=black:s=960x200[bg];"
                   f"[0:a]aformat=channel_layouts=mono,"
                   f"showwavespic=s=960x200:colors=white:scale=sqrt[w];"
                   f"[bg][w]overlay=format=auto,"
                   f"drawgrid=w={max(960 / max(duration, 0.1), 2):.2f}:h=200:color=gray@0.6",
                   "-frames:v", "1", os.path.join(out, "audio.png")], "drawing the waveform")
        lines.append("audio.png: the waveform, a grey line every second")
    lines.append(f"pictures and this report: {out}/")
    with open(os.path.join(out, "report.txt"), "w") as f:
        f.write("\n".join(lines) + "\n")
    print("\n".join(lines))


# ---- input ----

# Report layout (64 bytes): 0 report ID, 1-2 buttons, 3-6 sticks, 7 touch
# flags, 8-10 front finger 1, 11 kernel buttons, 12-14 front finger 2,
# 15-17 rear finger 1, 18 unused, 19-21 rear finger 2, 22/23 front/rear force.
# Byte 18 must stay 0: up to plugin build 126 it made the plugin kill the game
# with ksceAppMgrKillProcess, which crashed the Vita (2026-12-05, 3 out of 3).
# Each finger: 12-bit X and Y in panel units, packed in 3 bytes.
FINGER_SLOTS = {FRONT: ((0x01, 8), (0x02, 12)), REAR: ((0x04, 15), (0x08, 19))}
FORCE_BYTE = {FRONT: 22, REAR: 23}


def report(buttons=0, lx=128, ly=128, rx=128, ry=128, fingers=None, forces=None):
    """fingers: {FRONT|REAR: [(x, y), ...]} in panel units, at most 2 per panel.
    forces: {FRONT|REAR: 1-128}; missing means the plugin's default (128)."""
    r = bytearray(64)
    r[0] = REPORT_ID_OUTPUT
    r[1], r[2] = buttons & 0xFF, (buttons >> 8) & 0xFF
    r[3], r[4], r[5], r[6] = lx, ly, rx, ry
    for port, points in (fingers or {}).items():
        for (flag, off), (tx, ty) in zip(FINGER_SLOTS[port], points):
            r[7] |= flag
            r[off], r[off + 1] = tx & 0xFF, ty & 0xFF
            r[off + 2] = ((tx >> 8) & 0x0F) | (((ty >> 8) & 0x0F) << 4)
    for port, force in (forces or {}).items():
        r[FORCE_BYTE[port]] = force
    for bit, flag in KERNEL_BUTTON_BITS.items():
        if buttons & bit:
            r[11] |= flag
    return bytes(r)


NEUTRAL = report()
LEFT_AFTER_INPUT = "vitactl: the Vita left USB after the input; the release wasn't sent (harmless)"


def send(steps):
    """steps: list of (report, seconds). Each report is resent every 100 ms
    for its duration; a neutral report always ends the command.
    If the Vita leaves USB during the input, that's an error; if it leaves
    only after (a press that opens VitaShell's USB transfer), the missing
    release is harmless: the plugin drops input after 1 s without reports."""
    fd = open_hidraw(need_hidraw(), os.O_WRONLY)
    start = time.time()
    total_ms = round(sum(secs for _, secs in steps) * 1000)
    gone = False
    try:
        for rep, secs in steps:
            end = time.time() + secs
            while True:
                os.write(fd, rep)
                left = end - time.time()
                if left <= 0:
                    break
                time.sleep(min(RESEND_S, left))
    except OSError as e:
        if e.errno not in USB_GONE_ERRNOS:
            raise
        gone = True
        done_ms = round((time.time() - start) * 1000)
        if done_ms < total_ms - 5:
            raise VitaError(f"the Vita left USB during the input (after {done_ms} of {total_ms} ms)")
        # Only the last resend failed: the input was complete.
        print(LEFT_AFTER_INPUT, file=sys.stderr)
    finally:
        try:
            if not gone:
                try:
                    os.write(fd, NEUTRAL)
                except OSError as e:
                    if e.errno not in USB_GONE_ERRNOS:
                        raise
                    print(LEFT_AFTER_INPUT, file=sys.stderr)
        finally:
            try:
                os.close(fd)
            except OSError:
                pass


def parse_buttons(names):
    mask = 0
    for n in names:
        bit = BUTTONS.get(n.upper())
        if bit is None:
            raise VitaError(f"unknown button {n!r}; known: {' '.join(BUTTONS)}")
        mask |= bit
    return mask


def parse_int(s, what, lo, hi):
    try:
        v = int(s)
    except ValueError:
        raise VitaError(f"{what} must be a number, not {s!r}")
    if not lo <= v <= hi:
        raise VitaError(f"{what} must be {lo}-{hi}, not {v}")
    return v


def parse_ms(s):
    return parse_int(s, "duration (ms)", 1, 600000) / 1000


def cmd_press(args, default_ms):
    """BTN... [ms]: a trailing number is the duration."""
    if args and args[-1].isdigit():
        secs, names = parse_ms(args[-1]), args[:-1]
    elif default_ms is None:
        raise VitaError("hold needs a duration in ms: hold BTN... ms")
    else:
        secs, names = default_ms / 1000, args
    if not names:
        raise VitaError("no button given")
    send([(report(buttons=parse_buttons(names)), secs)])


def cmd_stick(args):
    if len(args) != 4 or args[0].upper() not in ("L", "R"):
        raise VitaError("usage: stick L|R x y ms")
    x = parse_int(args[1], "x", 0, 255)
    y = parse_int(args[2], "y", 0, 255)
    secs = parse_ms(args[3])
    rep = report(lx=x, ly=y) if args[0].upper() == "L" else report(rx=x, ry=y)
    send([(rep, secs)])


def rear_bounds():
    """Rear touchpad active area (min X, max X, min Y, max Y) in panel units,
    as the plugin reads it from the Vita (heartbeat bytes 38-45, build 91+).
    Cached in the state folder: it never changes."""
    cache = state_file("rear_bounds")
    try:
        with open(cache) as f:
            b = tuple(int(v) for v in f.read().split())
        if len(b) == 4:
            return b
    except (OSError, ValueError):
        pass
    hb = read_heartbeat(need_hidraw())
    if not hb:
        # No heartbeat: the values a Vita reported on 2026-11-21
        # (build 92 debug log: X 0-1919, Y 108-889).
        return REAR_BOUNDS_FALLBACK
    b = tuple(int.from_bytes(hb[i:i + 2], "little", signed=True) for i in (38, 40, 42, 44))
    if hb[63] < 91 or b[1] <= b[0] or b[3] <= b[2]:
        raise VitaError(f"the plugin (build {hb[63]}) doesn't report the rear touchpad; "
                        "--rear needs build 91 or later")
    with open(cache, "w") as f:
        f.write(" ".join(str(v) for v in b))
    return b


def to_panel(port, x, y):
    """Screenshot pixel -> panel units. The rear maps the whole screen onto
    the rear's active area: the point behind that screen pixel."""
    x = min(max(round(x), 0), SCREEN_W - 1)
    y = min(max(round(y), 0), SCREEN_H - 1)
    if port == FRONT:
        return min(x * TOUCH_SCALE, FRONT_MAX_X), min(y * TOUCH_SCALE, FRONT_MAX_Y)
    min_x, max_x, min_y, max_y = rear_bounds()
    return (min_x + round(x * (max_x - min_x) / (SCREEN_W - 1)),
            min_y + round(y * (max_y - min_y) / (SCREEN_H - 1)))


def parse_touch_args(args, usage, counts):
    """Pull --rear and --force N out of args; check the positional count."""
    port, forces, pos = FRONT, {}, []
    it = iter(args)
    for a in it:
        if a == "--rear":
            port = REAR
        elif a == "--force":
            forces = {"force": parse_int(next(it, ""), "force", 1, 128)}
        else:
            pos.append(a)
    if len(pos) not in counts:
        raise VitaError("usage: " + usage)
    return port, {port: forces["force"]} if forces else {}, pos


def parse_point(xs, ys):
    return (parse_int(xs, "x", 0, SCREEN_W - 1), parse_int(ys, "y", 0, SCREEN_H - 1))


def touch_steps(port, forces, path, secs, step_s=0.016):
    """Reports for fingers following path(t) -> [(x, y), ...] for t in 0..1."""
    n = max(1, round(secs / step_s))
    steps = []
    for i in range(n + 1):
        pts = [to_panel(port, x, y) for x, y in path(i / n)]
        steps.append((report(fingers={port: pts}, forces=forces), secs / (n + 1)))
    return steps


def cmd_touch(args):
    port, forces, pos = parse_touch_args(
        args, "touch [--rear] [--force N] x y [ms]  (screenshot pixels 960x544)", (2, 3))
    p = parse_point(pos[0], pos[1])
    secs = parse_ms(pos[2]) if len(pos) == 3 else 0.15
    send([(report(fingers={port: [to_panel(port, *p)]}, forces=forces), secs)])


def cmd_touch2(args):
    port, forces, pos = parse_touch_args(
        args, "touch2 [--rear] [--force N] x1 y1 x2 y2 [ms]", (4, 5))
    p1, p2 = parse_point(pos[0], pos[1]), parse_point(pos[2], pos[3])
    secs = parse_ms(pos[4]) if len(pos) == 5 else 0.15
    pts = [to_panel(port, *p1), to_panel(port, *p2)]
    send([(report(fingers={port: pts}, forces=forces), secs)])


def cmd_swipe(args):
    port, forces, pos = parse_touch_args(
        args, "swipe [--rear] [--force N] x1 y1 x2 y2 [ms]", (4, 5))
    (x1, y1), (x2, y2) = parse_point(pos[0], pos[1]), parse_point(pos[2], pos[3])
    secs = parse_ms(pos[4]) if len(pos) == 5 else 0.3
    send(touch_steps(port, forces,
                     lambda t: [(x1 + (x2 - x1) * t, y1 + (y2 - y1) * t)], secs))


def cmd_pinch(args):
    port, forces, pos = parse_touch_args(
        args, "pinch [--rear] [--force N] x y d1 d2 [ms]  "
              "(d1 -> d2: horizontal spacing in pixels; d2 > d1 zooms in)", (4, 5))
    x, y = parse_point(pos[0], pos[1])
    d1 = parse_int(pos[2], "d1", 0, SCREEN_W - 1)
    d2 = parse_int(pos[3], "d2", 0, SCREEN_W - 1)
    secs = parse_ms(pos[4]) if len(pos) == 5 else 0.5

    def path(t):
        half = (d1 + (d2 - d1) * t) / 2
        return [(x - half, y), (x + half, y)]

    send(touch_steps(port, forces, path, secs))


# Quitting a game the way a person does: PS shows the game's LiveArea page,
# then a finger peels the page off from its top-right corner, which closes
# the app. The swipe is systemshock-vita's (docs/TESTING.md). KILL_WAIT_S
# lets LiveArea come up before the swipe.
KILL_WAIT_S = 1.5
KILL_PEEL = ((885, 60), (300, 450), 0.6)


def cmd_kill():
    send([(report(buttons=BUTTONS["PS"]), 0.15)])
    time.sleep(KILL_WAIT_S)
    (x1, y1), (x2, y2), secs = KILL_PEEL
    send(touch_steps(FRONT, {},
                     lambda t: [(x1 + (x2 - x1) * t, y1 + (y2 - y1) * t)], secs))
    print("PS and peel sent; check with a shot that LiveArea's page is gone")


# ---- status ----

def read_heartbeat(dev, timeout=1.5):
    fd = open_hidraw(dev, os.O_RDONLY)
    try:
        end = time.time() + timeout
        while time.time() < end:
            ready, _, _ = select.select([fd], [], [], end - time.time())
            if not ready:
                break
            buf = os.read(fd, 64)
            if len(buf) >= 64 and buf[0] == REPORT_ID_HEARTBEAT and buf[1] == HEARTBEAT_MAGIC:
                return buf
    finally:
        os.close(fd)
    return None


# The Vita's sound route (heartbeat byte 59 low nibble, byte 61 bits 2 and
# 4-7; plugin build 200+, src/VitaSync/include/audio.h). The capture refuses
# a route someone else holds: a Bluetooth headset reads the mix in readback
# mode itself, HDMI uses mode 1.
AUDIO_ROUTES = {0: "no capture since boot",
                1: "checked and taken",
                2: "taken unchecked (SceAudio not recognised)",
                3: "refused: the mix is already read elsewhere "
                   "(a Bluetooth headset or another capture), silence",
                4: "refused: the sound goes to HDMI, silence",
                5: "taken by the system during the capture "
                   "(a Bluetooth headset or HDMI), silence"}
AUDIO_ROUTE_REFUSED = (3, 4, 5)
MIX_MODES = ("local", "HDMI", "readback", "?")


def audio_route(hb):
    """The sound route code and its description, from a heartbeat."""
    code = hb[59] & 0x0F
    return code, AUDIO_ROUTES.get(code, f"state {code}")


def button_names(mask):
    return " ".join(n for n, b in BUTTONS.items() if mask & b) or "none"


# ---- versions (release 2.0.0+) ----
#
# One release version for vitactl.py, the plugin and the VitaSync Cast app:
# the VERSION file at the top of the repository. Builds stamp it with "-dev"
# (version.sh); release.sh stamps the plain version, here too.

def vitactl_version():
    """VERSION if release.sh stamped it, else the repository's VERSION
    file + "-dev"."""
    if VERSION != "dev":
        return VERSION
    try:
        here = os.path.dirname(os.path.realpath(__file__))
        with open(os.path.join(here, "..", "..", "VERSION")) as f:
            v = f.read().strip()
        return f"{v}-dev" if v else "unknown"
    except OSError:
        return "unknown"


def versions_with(found, note=None):
    return {"vitactl": vitactl_version(), "plugin": None, "build": None, "app": None,
            "note": note} | (found or {})


def read_versions():
    """vitactl's, the plugin's and the last Cast app's versions. During a
    cast, the cast process holds the interface: its cast.json has them."""
    if cast_pid():
        try:
            with open(state_file("cast.json")) as f:
                found = json.load(f).get("versions")
        except (OSError, ValueError):
            found = None
        return versions_with(found, None if found else "the cast hasn't read them yet")
    try:
        with VitaCast() as c:
            return versions_with(c.version())
    except VitaError as e:
        return versions_with(None, str(e))


def same_release(a, b):
    """Versions equal but for a test flavour (+probe, +planes)."""
    return a.split("+")[0] == b.split("+")[0]


def version_warnings(v):
    """Lines to warn with when the Vita's parts aren't vitactl's release."""
    mine, out = v["vitactl"], []
    if v["note"]:
        return out
    if not v["plugin"]:
        out.append(f"the plugin is older than 2.0.0 (vitactl.py is {mine}): "
                   "install the plugin from the same release")
    elif not same_release(v["plugin"], mine):
        out.append(f"the plugin is {v['plugin']}, vitactl.py {mine}: "
                   "use the same release for both")
    if v["app"] == CAST_APP_OLDER:
        out.append(f"the VitaSync Cast app is older than 2.0.0 (vitactl.py is {mine}): "
                   "install the app from the same release")
    elif v["app"] and not same_release(v["app"], mine):
        out.append(f"the VitaSync Cast app is {v['app']}, vitactl.py {mine}: "
                   "use the same release for both")
    return out


def print_versions(v, short=False):
    if v["note"]:
        plugin = app = f"? ({v['note']})"
    else:
        plugin = f"{v['plugin']} (build {v['build']})" if v["plugin"] else \
            "older than 2.0.0" + ("" if short else " (its build: vitactl.py status)")
        app = ("older than 2.0.0" if v["app"] == CAST_APP_OLDER else v["app"]) or \
            ("none since the Vita started" if v["plugin"] else "? (the plugin can't tell)")
    if short:
        print(f"versions: vitactl {v['vitactl']}, plugin {plugin}, Cast app {app}")
    else:
        print(f"vitactl   {v['vitactl']}\nplugin    {plugin}\nCast app  {app}")
    for line in version_warnings(v):
        print(f"warning: {line}")


def cmd_status():
    hid, video = find_hidraw(), find_video()
    print(f"hidraw: {hid or 'not found'}")
    print(f"video:  {video or 'not found'}")
    print(f"watch:  {watch_state()}")
    print_cast_state()
    versions = read_versions()
    print_versions(versions, short=True)
    if not hid:
        return
    hb = read_heartbeat(hid)
    if not hb:
        note = "" if watch_pid() else " (it may only arrive while video streams: watch start)"
        print(f"heartbeat: none within 1.5 s{note}")
        return
    # Byte 29: bit 0 front finger, 1 PS, 2 VOL+, 3 VOL-, 4 rear finger,
    # 5 stick emulation on (build 123+), 6 system overlay in the picture
    # (build 126+).
    held = hb[7] | (hb[8] << 8)
    for bit, name in ((0x02, "PS"), (0x04, "VOLUP"), (0x08, "VOLDOWN")):
        if hb[29] & bit:
            held |= BUTTONS[name]
    build = hb[63]
    if build == 255 and versions["build"]:
        build = versions["build"]     # past 255 (version.h): the version request has it
    print(f"plugin: build {build}, video stream {'on' if hb[21] else 'off'}, "
          f"input {'active' if hb[2] else 'idle'}, {hb[3] | (hb[4] << 8)} reports received")
    if build < 91:
        print(f"  (build {build} predates " +
              ("PS, " if build < 90 else "") +
              "VOLUP/VOLDOWN, two fingers, the rear touchpad and pressure)")
    print(f"held by vitactl: {button_names(held)}; "
          f"front touch {'down' if hb[29] & 0x01 else 'up'}" +
          (f", rear touch {'down' if hb[29] & 0x10 else 'up'}" if build >= 91 else ""))
    if build >= 91:
        b = [int.from_bytes(hb[i:i + 2], "little", signed=True) for i in (38, 40, 42, 44)]
        print(f"touch reads patched in the last 0.5 s: front {hb[30]}, rear {hb[31]}; "
              f"rear touchpad X {b[0]}-{b[1]}, Y {b[2]}-{b[3]}")
    # Before build 96, hb[9] held a debug probe, so SELECT, START and the
    # D-pad (bits 0-7) weren't reported.
    console = (hb[10] << 8) | (hb[11] << 16) | (hb[12] << 24)
    if build >= 96:
        console |= hb[9]
    note = "" if build >= 96 else " (SELECT, START and D-pad not reported)"
    emulation = f" (stick emulation {'on' if hb[29] & 0x20 else 'off'})" if build >= 123 else ""
    # The kernel buttons too (PS, VOL+, VOL-): the plugin's read sees a
    # real PS, locked or not, but not vitactl's emulated one (2026-12-09).
    print(f"console sees: {button_names(console)}{note}; "
          f"sticks L {hb[13]},{hb[14]} R {hb[15]},{hb[16]}{emulation}")
    # Byte 47 bits 2-3 (later 2.0.0-dev builds; 0 before, or not up yet).
    mem = (hb[47] >> 2) & 3 if build >= 200 else 0
    if mem:
        print("frame buffer: " + {1: "in the kernel's RAM",
                                  2: "in video memory (the kernel's RAM was full)",
                                  3: "none, no memory left: no video (retried at each "
                                     "second of a capture)"}[mem])
    if build >= 126 and hb[21]:
        print("system overlay (keyboard, volume, notifications): " +
              ("in the picture" if hb[29] & 0x40 else "none"))
    if build >= 97:
        st = hb[19]
        words = [w for bit, w in ((0x01, "PC listening"), (0x02, "streaming"),
                                  (0x08, "capturing the Vita's sound"),
                                  (0x10, "route taken back once"),
                                  (0x20, "monitor functions not found, silence"),
                                  (0x40, "capture failed, silence"),
                                  (0x80, "a stream had to start with old requests queued")
                                  if build >= 99 else (0, ""))
                 if st & bit]
        if not st & 0x04:
            words.insert(0, "NOT READY")
        if build >= 98:
            errors = f"{hb[62]} failed, last code ends in {hb[18]:02X}" if hb[62] \
                else "no failures"
        else:
            errors = f"{hb[62] >> 4} failed completions, {hb[62] & 0x0F} failed sends"
        print(f"audio: {', '.join(words) or 'idle'}; last 0.5 s: {hb[60] * 4} packets, "
              f"{errors}, {hb[59] >> 4} underruns/overflows")
        if build >= 200 and st & 0x40 and hb[61] & 0x08:
            print("  (the capture failed: the route was reset 5 times within about 1 s "
                  "of capture)")
        if build >= 200:
            # The hook is installed at the first capture: "not watched"
            # before one is normal.
            print(f"audio route (last capture): {audio_route(hb)[1]}; mixers now: "
                  f"SrcMix1 {MIX_MODES[(hb[61] >> 4) & 3]}, "
                  f"SrcMix0 {MIX_MODES[(hb[61] >> 6) & 3]}; "
                  f"system routing {'watched' if hb[61] & 0x04 else 'not watched'}")
        if build >= 107 and st & 0x08:
            speaker = {0: "muted", 1: "playing the captured sound",
                       2: "muted (firmware not recognised)",
                       3: "muted (playing it failed)"}[hb[61] & 3]
            print(f"Vita speaker: {speaker}")
    if build >= 135:
        print_files_state(hb[5], hb[6], hb[58])


FILES_WHERE = ("waits for the PC", "waits for a request", "waits for a response to go",
               "waits for GET/LIST data to go", "waits for PUT data",
               "in ksceUdcdReqRecv", "in ksceUdcdReqSend", "in ksceUdcdReqCancelAll",
               "waits for a cancelled request", "in the filesystem")


def print_files_state(st, cancels, timeouts):
    """Heartbeat bytes 5, 6, 58 (build 135+): the plugin's file thread."""
    where = FILES_WHERE[st & 0x0F] if (st & 0x0F) < len(FILES_WHERE) else f"state {st & 0x0F}"
    queued = [w for bit, w in ((0x20, "receive"), (0x10, "send")) if st & bit]
    print(f"file thread: {where}, {'moving' if st & 0x80 else 'still'}"
          f"{', queued: ' + ' + '.join(queued) if queued else ''}"
          f"{'' if st & 0x40 else ', offline'}; since boot: "
          f"{timeouts} timeouts, {cancels & 0x0F} cancels not returned, "
          f"{cancels >> 4} returned late")


# ---- files over USB (plugin build 119+) ----
#
# The plugin's vendor interface 5 (one bulk IN, one bulk OUT endpoint; the
# Vita numbers them itself, so they're read from sysfs), claimed through
# usbdevfs. Protocol: src/VitaSync/include/files.h (keep both in step).
# Deleting or overwriting anything asks first; without a terminal it needs
# --yes. Nothing recursive deletes or overwrites.

FILES_IF = 5
FILES_REQ_MAGIC, FILES_RESP_MAGIC = 0x31465356, 0x31525356   # "VSF1", "VSR1"
FILES_REQ_SIZE, FILES_RESP_SIZE = 1024, 64
FILES_CHUNK = 256 * 1024
FILES_PATH_MAX = FILES_REQ_SIZE - 32 - 8
FILES_OVERWRITE = 1
FILES_KEEP = 2          # PUT: the plugin keeps <path>.vstmp if we stop
FILES_RESUME = 4        # PUT: the plugin appends to <path>.vstmp
RESUME_CHECK = 64 * 1024    # bytes of a partial copy compared before resuming
OP_PING, OP_STAT, OP_LIST, OP_GET, OP_PUT, OP_MKDIR, OP_REMOVE, OP_RMDIR, OP_RENAME = range(9)
FILES_TIMEOUT_MS = 10000
FILES_ALLOWED = ("ux0:", "ur0:", "uma0:", "imc0:", "xmc0:", "grw0:")
S_IFDIR = 0o010000
USBDEVFS_CLAIMINTERFACE = 0x8004550F
USBDEVFS_RELEASEINTERFACE = 0x80045510
USBDEVFS_BULK = 0xC0185502      # _IOWR('U', 2, struct usbdevfs_bulktransfer), 64-bit
USBDEVFS_CONTROL = 0xC0185500   # _IOWR('U', 0, struct usbdevfs_ctrltransfer), 64-bit
SCE_ERRORS = {
    0x80010002: "no such file or folder",
    0x80010005: "input/output error",
    0x8001000D: "refused (only " + " ".join(FILES_ALLOWED) + ")",
    0x80010011: "already exists",
    0x80010014: "not a folder",
    0x80010015: "is a folder",
    0x80010016: "invalid request",
    0x8001001C: "no space left",
    0x8001003C: "timed out",
    0x8001005A: "folder not empty",
}


def sce_error(code):
    code &= 0xFFFFFFFF
    return SCE_ERRORS.get(code, f"error 0x{code:08X}")


class FilesError(VitaError):
    def __init__(self, code, what):
        super().__init__(f"{what}: {sce_error(code)}")
        self.code = code & 0xFFFFFFFF


def find_usb_device():
    for node in sorted(glob.glob("/sys/bus/usb/devices/*")):
        if (read_sysfs(node + "/idVendor") == "054c"
                and read_sysfs(node + "/idProduct") == "1337"):
            bus, dev = read_sysfs(node + "/busnum"), read_sysfs(node + "/devnum")
            if bus and dev:
                return node, f"/dev/bus/usb/{int(bus):03d}/{int(dev):03d}"
    return None, None


class VitaUsb:
    """One of the plugin's vendor interfaces (class ff), claimed through
    usbdevfs: its bulk endpoints (numbered by the Vita, so read from sysfs),
    and one transfer buffer of buf_size bytes."""

    def __init__(self, ifnum, what, missing, buf_size):
        import ctypes
        self.ctypes = ctypes
        self.ifnum, self.what = ifnum, what
        node, path = find_usb_device()
        if not path:
            raise VitaError("Vita not found (no 054c:1337). Is the plugin running? Check lsusb.")
        intf = f"{node}/{os.path.basename(node)}:1.{ifnum}"
        if read_sysfs(intf + "/bInterfaceClass") != "ff":
            raise VitaError(missing)
        self.ep_in = self.ep_out = None
        for ep in glob.glob(intf + "/ep_*"):
            addr = int(read_sysfs(ep + "/bEndpointAddress") or "0", 16)
            if read_sysfs(ep + "/type") == "Bulk":
                if addr & 0x80:
                    self.ep_in = addr
                else:
                    self.ep_out = addr
        try:
            self.fd = os.open(path, os.O_RDWR)
        except PermissionError:
            raise VitaError(f"no permission on {path}; {UDEV_HINT}")
        try:
            fcntl.ioctl(self.fd, USBDEVFS_CLAIMINTERFACE, struct.pack("I", ifnum))
        except OSError as e:
            os.close(self.fd)
            raise VitaError(f"can't claim the {what} interface: {e}")
        self.buf = ctypes.create_string_buffer(buf_size)

    def close(self):
        try:
            fcntl.ioctl(self.fd, USBDEVFS_RELEASEINTERFACE, struct.pack("I", self.ifnum))
        except OSError:
            pass
        os.close(self.fd)

    def __enter__(self):
        return self

    def __exit__(self, *exc):
        self.close()

    def _bulk(self, ep, length, timeout_ms):
        # Mutable, so ioctl returns the byte count rather than a copy.
        arg = bytearray(struct.pack("IIIxxxxQ", ep, length, timeout_ms,
                                    self.ctypes.addressof(self.buf)))
        try:
            return fcntl.ioctl(self.fd, USBDEVFS_BULK, arg, True)
        except TimeoutError:
            raise FilesError(0x8001003C, "USB")
        except OSError as e:
            if e.errno == errno.ETIMEDOUT:
                raise FilesError(0x8001003C, "USB")
            if e.errno in USB_GONE_ERRNOS:
                raise VitaError("the Vita went away (USB transfer opened, or unplugged)")
            raise VitaError(f"USB transfer failed: {e}")

    def control_in(self, request, length, timeout_ms=1000):
        """Vendor IN control request to this interface (0xC1)."""
        data = self.ctypes.create_string_buffer(length)
        arg = bytearray(struct.pack("BBHHHIxxxxQ", 0xC1, request, 0, self.ifnum, length,
                                    timeout_ms, self.ctypes.addressof(data)))
        try:
            n = fcntl.ioctl(self.fd, USBDEVFS_CONTROL, arg, True)
        except OSError as e:
            raise VitaError(f"{self.what}: control request failed: {e}")
        return data.raw[:n]


class VitaFiles(VitaUsb):
    def __init__(self):
        super().__init__(FILES_IF, "file",
                         "the plugin has no file transfer (build 119 or newer needed; "
                         "vitactl.py status shows the build)", FILES_CHUNK)
        if self.ep_in is None or self.ep_out is None:
            self.close()
            raise VitaError("the plugin's file interface has no bulk endpoints")
        self.seq = int.from_bytes(os.urandom(4), "little") or 1
        self.ping()

    def send(self, data, timeout_ms=FILES_TIMEOUT_MS):
        self.ctypes.memmove(self.buf, data, len(data))
        n = self._bulk(self.ep_out, len(data), timeout_ms)
        if n != len(data):
            raise VitaError(f"USB: sent {n} of {len(data)} bytes")

    def recv(self, n, timeout_ms=FILES_TIMEOUT_MS):
        got = self._bulk(self.ep_in, n, timeout_ms)
        return self.buf.raw[:got]

    def recv_exact(self, n):
        data = self.recv(n)
        if len(data) != n:
            raise VitaError(f"USB: got {len(data)} of {n} bytes")
        return data

    def request(self, op, path="", arg=0, flags=0, path2=None):
        raw = path.encode("utf-8") + b"\0"
        if path2 is not None:
            raw += path2.encode("utf-8") + b"\0"
        if len(raw) > FILES_PATH_MAX:
            raise VitaError("path too long")
        # Sent twice at most: right after a push that was interrupted, the
        # plugin still waits up to 5 s for that push's data and takes this
        # request for it; it then drops the push and listens again. (The
        # first try was not carried out then, so trying again is safe; at
        # worst a retried rm/mv/push reports "no such file" or "exists".)
        for attempt in (1, 2):
            self.seq = (self.seq + 1) & 0xFFFFFFFF
            pkt = struct.pack("<IIIIQII", FILES_REQ_MAGIC, self.seq, op, flags, arg,
                              len(raw), 0) + raw
            try:
                self.send(pkt.ljust(FILES_REQ_SIZE, b"\0"))
                return self.response(timeout_s=6 if attempt == 1 else 12)
            except FilesError as e:
                if e.code != 0x8001003C or attempt == 2:
                    raise

    def response(self, timeout_s=15):
        """The response to the last request. Anything else arriving first (data
        of a transfer an earlier command gave up) is skipped."""
        deadline = time.monotonic() + timeout_s
        while True:
            left_ms = int((deadline - time.monotonic()) * 1000)
            if left_ms <= 0:
                break
            try:
                data = self.recv(512, timeout_ms=max(left_ms, 50))
            except FilesError as e:
                if e.code != 0x8001003C:
                    raise
                break
            if len(data) == FILES_RESP_SIZE:
                magic, seq, status, mode, size = struct.unpack_from("<IIiIQ", data)
                if magic == FILES_RESP_MAGIC and seq == self.seq:
                    y, mo, d, h, mi, sec = struct.unpack_from("<HBBBBB", data, 24)
                    offset, = struct.unpack_from("<Q", data, 32)
                    return {"status": status, "mode": mode, "size": size,
                            "mtime": vita_time(y, mo, d, h, mi, sec), "offset": offset}
        raise FilesError(0x8001003C, "no answer from the plugin")

    def check(self, r, what):
        if r["status"] < 0:
            raise FilesError(r["status"], what)
        return r

    def ping(self):
        r = self.request(OP_PING)
        if r["status"] != 0 or r["size"] != 1:
            raise VitaError(f"unexpected file protocol {r['size']} (this vitactl.py speaks 1)")

    def stat(self, path):
        """The file or folder's details, or None if it doesn't exist."""
        r = self.request(OP_STAT, path)
        if r["status"] == -0x7FFEFFFE:        # 0x80010002, not found
            return None
        r = self.check(r, path)
        r["is_dir"] = bool(r["mode"] & S_IFDIR)
        return r

    def list(self, path):
        r = self.check(self.request(OP_LIST, path), path)
        data = self.recv_exact(r["size"]) if r["size"] else b""
        entries, off = [], 0
        while off < len(data):
            name_len, is_dir, _, _, size = struct.unpack_from("<HBBIQ", data, off)
            y, mo, d, h, mi, sec = struct.unpack_from("<HBBBBB", data, off + 16)
            name = data[off + 24:off + 24 + name_len].decode("utf-8", "replace")
            entries.append({"name": name, "is_dir": bool(is_dir), "size": size,
                            "mtime": vita_time(y, mo, d, h, mi, sec)})
            off += 24 + name_len
        return entries, bool(r["mode"] & 0x80000000)

    def get(self, path, out, progress, offset=0, check=b""):
        """Write the file from offset on to out. With check, the first
        len(check) bytes must be those: else nothing is written and False is
        returned (the rest of the transfer is left; the next request stops
        it)."""
        r = self.check(self.request(OP_GET, path, offset), path)
        left = r["size"]
        progress.start(offset + left, offset + len(check))
        while left:
            n = min(left, FILES_CHUNK)
            data = self.recv_exact(n)
            if check:
                k = min(len(check), n)
                if data[:k] != check[:k]:
                    return False
                data, check = data[k:], check[k:]
                n -= k
                left -= k
            out.write(data)
            left -= n
            progress.add(n)
        return not check

    def read_at(self, path, offset, n):
        """n bytes from offset (at most what the file has)."""
        r = self.check(self.request(OP_GET, path, offset), path)
        data = b""
        left = r["size"]
        while left and len(data) < n:
            data += self.recv_exact(min(left, FILES_CHUNK))
            left -= min(left, FILES_CHUNK)
        # Whatever is still coming is skipped by the next request's response().
        return data[:n]

    def put(self, path, src, size, flags, progress, resume_at=0):
        """Send src to path. With FILES_RESUME in flags, resume_at is where
        the partial copy was checked to end. Returns where sending started."""
        r = self.request(OP_PUT, path, size, flags)
        self.check(r, path)
        offset = r["offset"]
        if offset and offset != resume_at:
            raise VitaError(f"{path}: the partial copy on the Vita changed meanwhile "
                            f"({mib(offset)}, not {mib(resume_at)}); push again")
        src.seek(offset)
        progress.start(size, offset)
        left = size - offset
        while left:
            n = min(left, FILES_CHUNK)
            data = src.read(n)
            if len(data) != n:
                raise VitaError(f"{path}: the local file changed while being sent")
            self.send(data)
            left -= n
            progress.add(n)
        self.check(self.response(timeout_s=60), path)
        return offset

    def simple(self, op, path, what, flags=0, path2=None):
        return self.check(self.request(op, path, flags=flags, path2=path2), what)


class Progress:
    """Bytes and MB/s on stderr while a transfer runs, then one summary line."""

    def __init__(self, label):
        self.label, self.total, self.done, self.t0, self.shown = label, 0, 0, 0.0, 0.0
        self.first = 0

    def start(self, total, done=0):
        """done: bytes already there (a resumed copy); the rate counts only
        what moves now."""
        self.total, self.done, self.first, self.t0 = total, done, done, time.monotonic()

    def add(self, n):
        self.done += n
        now = time.monotonic()
        if sys.stderr.isatty() and now - self.shown > 0.3:
            self.shown = now
            print(f"\r{self.label}: {mib(self.done)} / {mib(self.total)}  "
                  f"{self.rate():.1f} MB/s ", end="", file=sys.stderr, flush=True)

    def rate(self):
        dt = time.monotonic() - self.t0
        return (self.done - self.first) / dt / 1e6 if dt > 0 else 0.0

    def finish(self):
        if sys.stderr.isatty():
            print("\r\033[K", end="", file=sys.stderr)
        dt = time.monotonic() - self.t0
        resumed = f", resumed at {mib(self.first)}" if self.first else ""
        print(f"{self.label}: {self.done} bytes in {dt:.1f} s ({self.rate():.1f} MB/s{resumed})")


def mib(n):
    return f"{n / 1048576:.1f} MiB"


def remote_join(base, name):
    return base + name if base.endswith((":", "/")) else base + "/" + name


def remote_name(path):
    return path.rstrip("/").split("/")[-1].split(":")[-1]


def confirm(question, yes):
    if yes:
        return True
    if not sys.stdin.isatty():
        raise VitaError(f"{question}: not done (no terminal to confirm; add --yes)")
    return input(f"{question} [y/N] ").strip().lower() in ("y", "yes")


def vita_time(y, mo, d, h, mi, sec):
    """A date from the Vita (UTC) in the PC's local time, "" if unset."""
    if not y:
        return ""
    try:
        t = datetime(y, mo, d, h, mi, sec, tzinfo=timezone.utc).astimezone()
    except ValueError:      # a date the Vita got wrong: show it raw
        return f"{y:04d}-{mo:02d}-{d:02d} {h:02d}:{mi:02d}"
    return t.strftime("%Y-%m-%d %H:%M")


def describe(st):
    kind = "folder" if st["is_dir"] else f"{st['size']} bytes"
    if st["mtime"]:
        kind = f"{kind}, {st['mtime']}"
    # 0400/0200: an app may read/write; 0004/0002: the system only.
    return f"{kind}, mode {st['mode'] & 0o777:04o}"


def cmd_ls(v, path):
    entries, truncated = v.list(path)
    for e in sorted(entries, key=lambda e: (not e["is_dir"], e["name"].lower())):
        size = "<dir>" if e["is_dir"] else str(e["size"])
        print(f"{size:>12}  {e['mtime']:16}  {e['name']}{'/' if e['is_dir'] else ''}")
    if truncated:
        print("(listing cut: too many entries)")


def cmd_stat(v, path):
    st = v.stat(path)
    if st is None:
        raise VitaError(f"{path}: {sce_error(0x80010002)}")
    print(f"{path}: {describe(st)}")


def resume_pull(v, remote, tmp, progress):
    """Continue an interrupted pull into tmp if its last RESUME_CHECK bytes
    match the Vita's file there. False if there is nothing to resume, or it
    doesn't match (nothing written then)."""
    try:
        have = os.path.getsize(tmp)
    except OSError:
        return False
    st = v.stat(remote)
    if st is None or st["is_dir"] or not 0 < have < st["size"]:
        return False
    k = min(RESUME_CHECK, have)
    with open(tmp, "r+b") as out:
        out.seek(have - k)
        check = out.read(k)
        out.seek(have)
        if v.get(remote, out, progress, have - k, check):
            return True
    print(f"{tmp}: the partial copy doesn't match {remote}; starting over", file=sys.stderr)
    return False


def pull_file(v, remote, local, yes, resume=True):
    if os.path.isdir(local):
        local = os.path.join(local, remote_name(remote))
    if os.path.exists(local) and not confirm(f"replace local {local}", yes):
        raise VitaError("not done")
    tmp = local + ".vstmp"
    progress = Progress(f"pull {remote}")
    try:
        if not (resume and resume_pull(v, remote, tmp, progress)):
            with open(tmp, "wb") as out:
                v.get(remote, out, progress)
        os.replace(tmp, local)
    except BaseException:
        try:
            have = os.path.getsize(tmp)
        except OSError:
            have = 0
        if resume and have:
            print(f"\nkept the partial copy {tmp} ({mib(have)}): pull again to resume",
                  file=sys.stderr)
        else:
            try:
                os.remove(tmp)
            except OSError:
                pass
        raise
    progress.finish()


def cmd_pull(v, args, yes, recursive, resume):
    if not 1 <= len(args) <= 2:
        raise VitaError("usage: pull [-r] [--no-resume] REMOTE [LOCAL]")
    remote = args[0]
    local = args[1] if len(args) == 2 else "."
    st = v.stat(remote)
    if st is None:
        raise VitaError(f"{remote}: {sce_error(0x80010002)}")
    if not st["is_dir"]:
        pull_file(v, remote, local, yes, resume)
        return
    if not recursive:
        raise VitaError(f"{remote} is a folder: pull -r")
    root = os.path.join(local, remote_name(remote)) if os.path.isdir(local) else local
    # List everything first: nothing is written if a single local file exists.
    plan, todo = [], [(remote, root)]
    while todo:
        rdir, ldir = todo.pop()
        plan.append(("dir", rdir, ldir))
        entries, truncated = v.list(rdir)
        if truncated:
            raise VitaError(f"{rdir}: too many entries to list")
        for e in entries:
            r, l = remote_join(rdir, e["name"]), os.path.join(ldir, e["name"])
            if e["is_dir"]:
                todo.append((r, l))
            else:
                plan.append(("file", r, l))
    conflicts = [l for kind, _, l in plan if kind == "file" and os.path.exists(l)]
    if conflicts:
        raise VitaError("pull -r never replaces files; these exist already:\n  "
                        + "\n  ".join(conflicts))
    for kind, r, l in plan:
        if kind == "dir":
            os.makedirs(l, exist_ok=True)
        else:
            pull_file(v, r, l, False, resume)


def partial_push(v, local, tmp, size):
    """Where an interrupted push of local left tmp on the Vita, if its last
    RESUME_CHECK bytes match local's there; 0 if there is nothing to
    resume."""
    st = v.stat(tmp)
    if st is None or st["is_dir"] or not 0 < st["size"] < size:
        return 0
    have = st["size"]
    k = min(RESUME_CHECK, have)
    there = v.read_at(tmp, have - k, k)
    with open(local, "rb") as f:
        f.seek(have - k)
        if f.read(k) == there:
            return have
    print(f"{tmp}: the partial copy doesn't match {local}; starting over", file=sys.stderr)
    return 0


def push_file(v, local, remote, yes, resume=True):
    size = os.path.getsize(local)
    st = v.stat(remote)
    flags = 0
    if st is not None:
        if st["is_dir"]:
            raise VitaError(f"{remote}: {sce_error(0x80010015)}")
        if not confirm(f"replace {remote} ({describe(st)}) with {local} ({size} bytes)", yes):
            raise VitaError("not done")
        flags = FILES_OVERWRITE
    resume_at = 0
    if resume:
        flags |= FILES_KEEP
        resume_at = partial_push(v, local, remote + ".vstmp", size)
        if resume_at:
            flags |= FILES_RESUME
    progress = Progress(f"push {remote}")
    try:
        with open(local, "rb") as src:
            v.put(remote, src, size, flags, progress, resume_at)
    except BaseException:
        if resume and progress.done:
            print(f"\nthe partial copy stays on the Vita as {remote}.vstmp: "
                  "push again to resume", file=sys.stderr)
        raise
    progress.finish()
    after = v.stat(remote)
    if after is None or after["size"] != size:
        raise VitaError(f"{remote}: size on the Vita doesn't match ({after and after['size']} "
                        f"for {size})")


def cmd_push(v, args, yes, recursive, resume):
    if len(args) != 2:
        raise VitaError("usage: push [-r] [--no-resume] LOCAL REMOTE")
    local, remote = args
    if not os.path.exists(local):
        raise VitaError(f"{local}: no such local file or folder")
    target = v.stat(remote)
    into = remote.endswith((":", "/")) or (target is not None and target["is_dir"])
    if not os.path.isdir(local):
        if into:
            remote = remote_join(remote, os.path.basename(local))
        push_file(v, local, remote, yes, resume)
        return
    if not recursive:
        raise VitaError(f"{local} is a folder: push -r")
    root = remote_join(remote, os.path.basename(os.path.normpath(local))) if into else remote
    # Check every destination first: push -r only creates, it never replaces.
    plan, conflicts = [], []
    for ldir, dirs, files in os.walk(local):
        dirs.sort()
        rel = os.path.relpath(ldir, local)
        rdir = root if rel == "." else remote_join(root, rel.replace(os.sep, "/"))
        plan.append(("dir", None, rdir))
        for f in sorted(files):
            r = remote_join(rdir, f)
            if v.stat(r) is not None:
                conflicts.append(r)
            plan.append(("file", os.path.join(ldir, f), r))
    if conflicts:
        raise VitaError("push -r never replaces files; these exist already:\n  "
                        + "\n  ".join(conflicts))
    for kind, l, r in plan:
        if kind == "dir":
            st = v.stat(r)
            if st is None:
                v.simple(OP_MKDIR, r, r)
            elif not st["is_dir"]:
                raise VitaError(f"{r}: exists and is not a folder")
        else:
            push_file(v, l, r, False, resume)


def cmd_rm(v, path, yes):
    st = v.stat(path)
    if st is None:
        raise VitaError(f"{path}: {sce_error(0x80010002)}")
    if st["is_dir"]:
        raise VitaError(f"{path} is a folder: rmdir (empty folders only)")
    if not confirm(f"delete {path} ({describe(st)})", yes):
        raise VitaError("not done")
    v.simple(OP_REMOVE, path, path)
    print(f"deleted {path}")


def cmd_rmdir(v, path, yes):
    st = v.stat(path)
    if st is None:
        raise VitaError(f"{path}: {sce_error(0x80010002)}")
    if not st["is_dir"]:
        raise VitaError(f"{path} is a file: rm")
    entries, _ = v.list(path)
    if entries:
        raise VitaError(f"{path}: {sce_error(0x8001005A)} ({len(entries)} entries); "
                        "only empty folders are deleted")
    if not confirm(f"delete the empty folder {path}", yes):
        raise VitaError("not done")
    v.simple(OP_RMDIR, path, path)
    print(f"deleted {path}")


def cmd_mv(v, old, new, yes):
    if v.stat(old) is None:
        raise VitaError(f"{old}: {sce_error(0x80010002)}")
    st = v.stat(new)
    flags = 0
    if st is not None:
        if st["is_dir"]:
            raise VitaError(f"{new}: {sce_error(0x80010015)}")
        if not confirm(f"replace {new} ({describe(st)}) with {old}", yes):
            raise VitaError("not done")
        flags = FILES_OVERWRITE
    v.simple(OP_RENAME, old, old, flags=flags, path2=new)
    print(f"{old} -> {new}")


FILE_COMMANDS = ("ls", "stat", "pull", "push", "rm", "rmdir", "mkdir", "mv")


def run_file_command(cmd, args):
    yes = "--yes" in args
    recursive = "-r" in args
    resume = "--no-resume" not in args
    args = [a for a in args if a not in ("--yes", "-r", "--no-resume")]
    if recursive and cmd not in ("pull", "push"):
        raise VitaError(f"{cmd} has no -r (nothing is deleted recursively)")
    if not resume and cmd not in ("pull", "push"):
        raise VitaError(f"{cmd} has no --no-resume")
    with VitaFiles() as v:
        if cmd == "ls":
            cmd_ls(v, args[0] if args else "ux0:")
        elif cmd == "pull":
            cmd_pull(v, args, yes, recursive, resume)
        elif cmd == "push":
            cmd_push(v, args, yes, recursive, resume)
        elif len(args) != (2 if cmd == "mv" else 1):
            raise VitaError(f"usage: {cmd} " + ("OLD NEW" if cmd == "mv" else "PATH"))
        elif cmd == "stat":
            cmd_stat(v, args[0])
        elif cmd == "rm":
            cmd_rm(v, args[0], yes)
        elif cmd == "rmdir":
            cmd_rmdir(v, args[0], yes)
        elif cmd == "mkdir":
            v.simple(OP_MKDIR, args[0], args[0])
            print(f"created {args[0]}")
        elif cmd == "mv":
            cmd_mv(v, args[0], args[1], yes)


# ---- cast (PC to Vita, plugin build 153+; mouse and keyboard 156+) ----
#
# The plugin's vendor interface 6 (one bulk OUT endpoint): each USB transfer
# is one message for the VitaSync Cast app (src/VitaCast). Counters: vendor
# control request CAST_REQ_STATS. Protocol: src/VitaSync/include/cast_proto.h
# (keep both in step).
#
# `cast start` runs `cast _run` in the background: ffmpeg captures (X11
# screen or area, a file, or a test pattern) and encodes low-latency H.264
# with access unit delimiters; each access unit goes out as VIDEO messages
# as soon as it's complete. Sound comes out of the same ffmpeg on a second
# pipe, 48 kHz stereo 16-bit, and goes out in 20 ms AUDIO messages: from a
# null sink "PSVita" (psvita_cast, loaded while casting the screen), the
# file's own sound, or beeps with --test. The Vita's counters land in
# cast.json in the state folder every 0.5 s, for `status`; they are read
# every 0.1 s, to make a keyframe as soon as the app waits for one
# (KeyframeAsker).

CAST_IF = 6
CAST_REQ_STATS = 0x01
CAST_REQ_VERSION = 0x02                 # protocol 6 (plugin 2.0.0, build 200)
CAST_STATS_SIZE = 96                    # 100 from protocol 9: the menu's choice
CAST_VERSION = struct.Struct("<HH28s32s")   # plugin build, reserved, plugin, app
CAST_APP_OLDER = "older"                # the last app passed no version
CAST_MSG_MAGIC = 0x31435356            # "VSC1"
CAST_MSG_MAX = 64 * 1024
CAST_HDR = struct.Struct("<IBBHIIQ")   # magic, type, flags, reserved, seq, len, pts_us
CAST_PIECE = CAST_MSG_MAX - CAST_HDR.size - 512
CAST_CONFIG = struct.Struct("<HHHHIHH16x")
MSG_CONFIG, MSG_VIDEO, MSG_AUDIO, MSG_STOP = range(4)
MSG_PC_DELAY = 7        # u32: PcDelay's, in 0.1 ms
GRAB_TIME = struct.Struct("<Qd")         # wayland_grab.py: picture number, time.time()
F_KEYFRAME, F_CONTINUED = 0x01, 0x02
CAST_W, CAST_H = 960, 544
AUD = b"\x00\x00\x00\x01\x09"
AU_QUIET_S = 0.003      # no more bytes for this long: the access unit is complete
# ... unless it stops at a whole number of pages: ffmpeg was cut off in the
# middle of one, waiting for room in the pipe. Large keyframes were sent
# without their end, at 65536 bytes, every minute or so (found 2026-12-12):
# the Vita then showed a damaged picture or asked for another keyframe.
AU_STALL_S = 0.05       # then the rest has this long to come
PIPE_PAGE = 4096
PIPE_BYTES = 1 << 20    # room for any access unit (Linux's limit for a user)
# After each access unit, a filler NAL unit (type 12: decoders skip it). The
# Vita's decoder seems to read about 1 KB ahead: without more data after a
# picture, it often kept it until the next one came, 17 ms later, when they
# were tiny (a still desktop) or large (--qp 16: 56 shown a second, not 60).
# VAAPI's only: x264's gain nothing. Measured 2026-12-13: 256 bytes don't
# help, 1024 do, 16384 no more.
AU_FILLER = b"\x00\x00\x00\x01\x0c" + b"\xff" * 2042 + b"\x80"
# One receive each (fits the plugin's buffer, ends on a short packet). Not
# messages: the plugin counts them as bad, which the bench ignores.
CAST_BENCH_BLOCK = CAST_MSG_MAX - 1
CAST_RATE, CAST_CHANNELS = 48000, 2
CAST_AUDIO_BYTES = CAST_RATE // 50 * CAST_CHANNELS * 2     # 20 ms
# How long the Vita holds the sound back. The screen's, measured 2026-12-12
# with a video played on the desktop (docs/TESTING.md, C27): from one cast to
# the next, the sound comes 2 to 26 ms after the picture with anything from
# 65 to 80; with 60, 34 ms before to 28 after. It was 180 until the
# picture's lag went from about 230 to 130 ms (110 now).
CAST_AV_OFFSET_MS = 80
# A file's or the test pattern's: one ffmpeg makes both the picture and the
# sound. Up to ffmpeg 6.1, the sound leaves it 160 ms before the picture (C10:
# 80 gave the sound 78 ms early). From 7.0 on, whose steps each have a thread,
# only 30 to 40 ms: 160 gave the sound 130 ms late, 30 puts it 2 ms before to
# 27 after (2026-12-13: ffmpeg alone with 6.1 to 9.1, on the Vita with 9.0).
CAST_AV_OFFSET_FILE_MS = 30
CAST_AV_OFFSET_FILE_OLD_MS = 160
# Over Wi-Fi the sound comes unevenly, and what the Vita holds back is all it
# has to play meanwhile: with 30 ms, 17 cuts in 3 minutes, with 160, 2
# (2026-12-19). So a file's picture waits this long too, and the sound as much
# longer. Nobody minds a file's lag; the screen's would show.
CAST_FILE_DELAY_MS = 130
LAVFILTER_7_0 = 10          # libavfilter's major version in ffmpeg 7.0
CAST_SINK = "psvita_cast"
# cast.log's lines about a Wayland screen.
SCREEN_ASKING = "the desktop is asking which screen to share"
SCREEN_READY = "Wayland screen: "       # then its size and name
APP_STATS_V1 = ("decoded", "shown", "errors", "dropped", "last_error",
                "decode_avg_us", "decode_max_us", "audio_xruns")
APP_STATS = ("decoded", "shown", "hidden", "errors", "dropped", "last_error",
             "decode_avg_us", "decode_max_us", "au_queued", "audio_msgs",
             "audio_level_ms", "audio_target_ms", "audio_underruns", "audio_trimmed",
             "audio_padded", "audio_overflows")


class VitaCast(VitaUsb):
    def __init__(self):
        super().__init__(CAST_IF, "cast",
                         "the plugin has no cast interface (build 138 or newer needed; "
                         "vitactl.py status shows the build)", CAST_MSG_MAX)
        if self.ep_out is None:
            self.close()
            raise VitaError("the plugin's cast interface has no bulk OUT endpoint")
        self.seq = 0
        self.protocol = None

    def stats(self):
        # Ask for 64 bytes first: a plugin with only 64 (protocol 1) would
        # fill whole packets and never end a longer request (it times out).
        if self.protocol is None:
            raw = self.control_in(CAST_REQ_STATS, 64)
            self.protocol = struct.unpack_from("<H", raw)[0] if len(raw) >= 2 else 0
        raw = self.control_in(CAST_REQ_STATS, 64 if self.protocol < 2 else
                              CAST_STATS_SIZE + (4 if self.protocol >= CAST_PROTOCOL_MENU else 0))
        if len(raw) < 64:
            raise VitaError(f"cast: short stats ({len(raw)} bytes)")
        (proto, state, transfers, nbytes, errors, last, queued, bad, drop_full,
         drop_no_app) = struct.unpack_from("<HHIQIiHHHH", raw)
        if proto >= 2 and len(raw) >= CAST_STATS_SIZE:
            app = dict(zip(APP_STATS, struct.unpack_from("<IIIIIiIIIIIIIIII", raw, 32)))
        else:   # plugin builds 138-144
            app = dict.fromkeys(APP_STATS, 0)
            app.update(zip(APP_STATS_V1, struct.unpack_from("<IIIIiIII", raw, 32)))
        # What was picked in the app's menu: (its number, 0 for none; the choice).
        choice = tuple(raw[96:98]) if len(raw) >= CAST_STATS_SIZE + 4 else (0, 0)
        return {"protocol": proto, "online": bool(state & 1), "app": bool(state & 2),
                "transfers": transfers, "bytes": nbytes, "errors": errors,
                "last_error": last & 0xFFFFFFFF, "queued": queued, "bad": bad,
                "dropped_full": drop_full, "dropped_no_app": drop_no_app, "app_stats": app,
                "choice": choice}

    def version(self):
        """The plugin's and the last app's versions (CAST_REQ_VERSION):
        {"plugin", "build", "app"}; plugin None before protocol 6."""
        if self.protocol is None:
            self.stats()
        if self.protocol < 6:
            return {"plugin": None, "build": None, "app": None}
        raw = self.control_in(CAST_REQ_VERSION, CAST_VERSION.size)
        if len(raw) < CAST_VERSION.size:
            raise VitaError(f"cast: short version ({len(raw)} bytes)")
        build, _, plugin, app = CAST_VERSION.unpack_from(raw)
        text = lambda b: b.split(b"\0", 1)[0].decode("ascii", "replace")
        return {"plugin": text(plugin), "build": build, "app": text(app) or None}

    def write(self, n, timeout_ms=2000):
        return self._bulk(self.ep_out, n, timeout_ms)

    def send_msg(self, mtype, payload=b"", flags=0, pts_us=None):
        """One message; payload of at most CAST_PIECE bytes."""
        if pts_us is None:
            pts_us = time.monotonic_ns() // 1000
        data = CAST_HDR.pack(CAST_MSG_MAGIC, mtype, flags, 0, self.seq, len(payload),
                             pts_us) + payload
        if len(data) % 512 == 0:
            data += b"\0"   # the Vita's receive ends on a short packet
        self.seq = (self.seq + 1) & 0xFFFFFFFF
        self.ctypes.memmove(self.buf, data, len(data))
        n = self.write(len(data))
        if n != len(data):
            raise VitaError(f"cast: wrote {n} of {len(data)} bytes")

    def send_au(self, au, pts_us):
        return cast_send_au(self, au, pts_us)


def cast_send_au(link, au, pts_us, mark=False):
    """An access unit in VIDEO messages of at most CAST_PIECE bytes, through
    link.send_msg (VitaCast over USB, VitaCastNet over Wi-Fi). Returns
    whether it is a keyframe. mark: flagged as one whatever it is, so that
    the app decodes it even right after a loss."""
    key = is_keyframe(au)
    for off in range(0, len(au), CAST_PIECE):
        piece = au[off:off + CAST_PIECE]
        flags = (F_KEYFRAME if (key or mark) and off == 0 else 0) | \
            (F_CONTINUED if off + CAST_PIECE < len(au) else 0)
        link.send_msg(MSG_VIDEO, piece, flags, pts_us)
    return key


def has_nal(au, kind):
    i = au.find(b"\x00\x00\x01")
    while i >= 0 and i + 3 < len(au):
        if au[i + 3] & 0x1F == kind:
            return True
        i = au.find(b"\x00\x00\x01", i + 3)
    return False


def is_keyframe(au):
    """An IDR slice (NAL type 5) in this access unit."""
    return has_nal(au, 5)


def starts_cycle(au):
    """With intra-refresh, a new sweep begins at this access unit: x264
    writes the SPS (NAL type 7) again there."""
    return has_nal(au, 7)


# ---- cast over Wi-Fi: the datagrams ----
#
# The same messages as over USB, carried in UDP datagrams between this script
# and the VitaSync Cast app, without the plugin. Protocol:
# src/VitaSync/include/net_proto.h (keep both in step); the app's receiving
# side is src/VitaCast/src/netrx.c, and testing/net_proto_test.py runs it
# against NetSender through a lossy link. The Vita's Wi-Fi loses datagrams,
# more when they come close together (docs/NOTES.md, "Cast over Wi-Fi"): so
# NetSender paces them, keeps the last NET_HISTORY and sends again those the
# app asks for (NET_NACK).

NET_PROTOCOL = 1
NET_PORT = 20000                # the Vita refuses 9295-9304 (Remote Play) and 40000 up; 1337 is VitaShell's FTP
NET_MAGIC = 0x314E5356          # "VSN1"
NET_DGRAM_MAX = 1400            # never IP-fragmented: a fragment lost loses it all
NET_MAC_SIZE = 16
NET_HDR = struct.Struct("<IBBHII")      # magic, type, flags, payload len, session, pkt
NET_FRAG_HDR = struct.Struct("<IIHH")   # msg_seq, vcount, frag, frags
NET_PAYLOAD_MAX = NET_DGRAM_MAX - NET_HDR.size - NET_MAC_SIZE
NET_PIECE_MAX = NET_PAYLOAD_MAX - NET_FRAG_HDR.size
NET_FRAG, NET_PC_STATE = 0x01, 0x02
NET_NACK, NET_REPORT, NET_INPUT = 0x81, 0x82, 0x83
NET_F_RESENT, NET_F_VIDEO = 0x01, 0x02
NET_NACK_HDR = struct.Struct("<HH")     # count, reserved
NET_NACK_RANGE = struct.Struct("<IHH")  # first pkt, count, reserved
NET_NACK_RANGES = 32
NET_PC_STATE_S = struct.Struct("<QIB3xI12x")    # echo_vita_us, frag_next, flags, resent
NET_PC_WHEEL_FINE = 0x01
NET_SEQ_NONE = 0xFFFFFFFF
NET_LAST = ("config", "input_map", "keymap", "profiles")
NET_COUNTERS = ("datagrams", "duplicates", "asked", "recovered", "given_up", "messages",
                "messages_lost", "video_gaps")
# vita_us, app stats, choice seq, choice, last seqs, counters
NET_REPORT_S = struct.Struct("<Q64sBB2x4I8I16x")
NET_APP_STATS = struct.Struct("<IIIIIiIIIIIIIIII")
# seq, flags, vsc_input, rel x and y, wheel and pan totals, motion, touchpad
NET_INPUT_S = struct.Struct("<IB3x40siiii17s12s3x")
NET_IN_MOTION, NET_IN_TOUCHPAD = 0x01, 0x02
NET_INPUT_GONE_S = 0.3          # then everything is released
NET_PACE_BPS = 20_000_000       # 2026-12-18: 1 to 3 % lost at once, 0.25 to 1.3 % paced
NET_HISTORY = 512               # datagrams kept to send again (about 0.5 s of a cast)


def net_datagram(dtype, flags, session, pkt, payload, mac=None):
    """One datagram: header, payload, MAC (zeros until pairing)."""
    body = NET_HDR.pack(NET_MAGIC, dtype, flags, len(payload), session, pkt) + payload
    return body + (mac(body) if mac else bytes(NET_MAC_SIZE))


def net_parse(data):
    """(type, flags, session, pkt, payload), or None if it isn't one of ours.
    The MAC is not checked here."""
    if len(data) < NET_HDR.size + NET_MAC_SIZE:
        return None
    magic, dtype, flags, plen, session, pkt = NET_HDR.unpack_from(data)
    if magic != NET_MAGIC or NET_HDR.size + plen + NET_MAC_SIZE != len(data):
        return None
    return dtype, flags, session, pkt, data[NET_HDR.size:NET_HDR.size + plen]


def net_parse_nack(payload):
    """The FRAG numbers a NACK asks for, as (first, count) ranges."""
    if len(payload) < NET_NACK_HDR.size:
        return []
    count = min(NET_NACK_HDR.unpack_from(payload)[0], NET_NACK_RANGES,
                (len(payload) - NET_NACK_HDR.size) // NET_NACK_RANGE.size)
    return [NET_NACK_RANGE.unpack_from(payload, NET_NACK_HDR.size + i * NET_NACK_RANGE.size)[:2]
            for i in range(count)]


def net_parse_report(payload):
    """A REPORT as a dict: vita_us, app_stats (as VitaCast.stats), choice,
    last (seq of the last CONFIG, INPUT_MAP, KEYMAP, PROFILES, None for
    none) and the receiver's counters."""
    if len(payload) < NET_REPORT_S.size:
        return None
    v = NET_REPORT_S.unpack_from(payload)
    rep = {"vita_us": v[0], "app_stats": dict(zip(APP_STATS, NET_APP_STATS.unpack(v[1]))),
           "choice": (v[2], v[3]),
           "last": {k: (None if s == NET_SEQ_NONE else s) for k, s in zip(NET_LAST, v[4:8])}}
    rep.update(zip(NET_COUNTERS, v[8:16]))
    return rep


def net_parse_input(payload):
    """An INPUT as a dict: seq, flags, vsc_input (40 bytes, as the plugin gets
    it), rel_x, rel_y, wheel, pan (running totals), motion, touchpad (the
    reports' bytes)."""
    if len(payload) < NET_INPUT_S.size:
        return None
    seq, flags, vin, rx, ry, wheel, pan, motion, touchpad = NET_INPUT_S.unpack_from(payload)
    return {"seq": seq, "flags": flags, "vsc_input": vin, "rel_x": rx, "rel_y": ry,
            "wheel": wheel, "pan": pan, "motion": motion, "touchpad": touchpad}


class NetSender:
    """The cast's messages as FRAG datagrams: numbered, paced, kept to be sent
    again. It hands each datagram to send(bytes) and never reads: whoever
    receives (the socket's thread, or a test) passes NACKs to nack(). Call
    pump(now) whenever something was queued or asked for, and again at the
    time it returns."""

    def __init__(self, send, session=0, pace_bps=NET_PACE_BPS, mac=None):
        self._send = send
        self.session = session
        self.pace_bps = pace_bps        # 0: no pacing
        self.mac = mac
        self.seq = 0            # cast messages (struct cast_msg_hdr's seq)
        self.vcount = 0         # VIDEO messages
        self.pkt = 0            # FRAG datagrams numbered so far
        self.state_pkt = 0      # PC_STATE datagrams
        self.queue = collections.deque()        # FRAG numbers not sent yet
        self.again = collections.deque()        # asked for again: these go first
        self.history = {}       # pkt -> (flags, FRAG payload)
        self.burst = 2 * NET_DGRAM_MAX
        self.tokens = self.burst
        self.paced_at = None
        self.sent = self.resent = self.too_old = 0

    def queue_msg(self, mtype, payload=b"", flags=0, pts_us=None):
        """One message (at most CAST_MSG_MAX with its header), as
        VitaCast.send_msg sends it over USB."""
        if pts_us is None:
            pts_us = time.monotonic_ns() // 1000
        msg = CAST_HDR.pack(CAST_MSG_MAGIC, mtype, flags, 0, self.seq, len(payload),
                            pts_us) + payload
        if len(msg) > CAST_MSG_MAX:
            raise VitaError(f"cast: message of {len(msg)} bytes")
        video = mtype == MSG_VIDEO
        self.vcount += video
        frags = -(-len(msg) // NET_PIECE_MAX)
        dflags = NET_F_VIDEO if video else 0
        for i in range(frags):
            piece = msg[i * NET_PIECE_MAX:(i + 1) * NET_PIECE_MAX]
            self.history[self.pkt] = (dflags, NET_FRAG_HDR.pack(self.seq, self.vcount, i, frags)
                                      + piece)
            self.history.pop(self.pkt - NET_HISTORY, None)
            self.queue.append(self.pkt)
            self.pkt = (self.pkt + 1) & 0xFFFFFFFF
        self.seq = (self.seq + 1) & 0xFFFFFFFF

    def queue_au(self, au, pts_us):
        """An access unit, in VIDEO messages as VitaCast.send_au cuts it.
        Returns whether it is a keyframe."""
        key = is_keyframe(au)
        for off in range(0, len(au), CAST_PIECE):
            piece = au[off:off + CAST_PIECE]
            flags = (F_KEYFRAME if key and off == 0 else 0) | \
                (F_CONTINUED if off + CAST_PIECE < len(au) else 0)
            self.queue_msg(MSG_VIDEO, piece, flags, pts_us)
        return key

    def nack(self, ranges):
        """The app asks for these again: (first, count) FRAG numbers."""
        waiting = set(self.again)
        unsent = self.queue[0] if self.queue else None     # it and those after
        for first, count in ranges:
            for p in range(first, first + count):
                p &= 0xFFFFFFFF
                if p not in self.history:
                    self.too_old += 1
                elif unsent is not None and (p - unsent) & 0x80000000 == 0:
                    continue        # not sent yet
                elif p not in waiting:
                    self.again.append(p)
                    waiting.add(p)

    def pump(self, now):
        """Sends what the pace allows by now. Returns when to call again, or
        None when nothing waits."""
        if self.pace_bps:
            if self.paced_at is not None:
                self.tokens = min(self.burst,
                                  self.tokens + (now - self.paced_at) * self.pace_bps / 8)
            self.paced_at = now
        while self.again or self.queue:
            resend = bool(self.again)
            p = self.again[0] if resend else self.queue[0]
            if p not in self.history:       # it waited too long: NET_HISTORY newer ones
                (self.again if resend else self.queue).popleft()
                self.too_old += 1
                continue
            dflags, payload = self.history[p]
            data = net_datagram(NET_FRAG, dflags | (NET_F_RESENT if resend else 0),
                                self.session, p, payload, self.mac)
            # A byte's slack: float rounding must not leave it a hair short,
            # asking to be called again at the same instant.
            if self.pace_bps and self.tokens < len(data) - 1:
                return now + max((len(data) - self.tokens) * 8 / self.pace_bps, 1e-5)
            (self.again if resend else self.queue).popleft()
            self.tokens -= len(data)
            self._send(data)
            self.sent += 1
            self.resent += resend
        return None

    def pc_state(self, echo_vita_us=0, wheel_fine=False):
        """A PC_STATE datagram, sent at once (not paced: it's small). Its
        frag_next is the first FRAG not sent yet: those still waiting for the
        pace are not missing."""
        frag_next = self.queue[0] if self.queue else self.pkt
        payload = NET_PC_STATE_S.pack(echo_vita_us, frag_next,
                                      NET_PC_WHEEL_FINE if wheel_fine else 0, self.resent)
        self._send(net_datagram(NET_PC_STATE, 0, self.session, self.state_pkt, payload,
                                self.mac))
        self.state_pkt = (self.state_pkt + 1) & 0xFFFFFFFF


# ---- cast over Wi-Fi: pairing and sessions ----
#
# The PC's side (the app's is src/VitaCast/src/netsec.c; the protocol, with
# why it looks this way, is in net_proto.h). Stdlib only: hashlib's BLAKE2b,
# and X25519 here in Python (RFC 7748), slow (a few ms) but only needed when
# pairing and opening a session. testing/net_sec_test.py runs these against
# netsec.c.

NET_PROBE, NET_PAIR_START, NET_PAIR_NONCE, NET_PAIR_CONFIRM = 0x10, 0x11, 0x12, 0x13
NET_HELLO, NET_BYE, NET_PAIR_CANCEL = 0x14, 0x15, 0x16
NET_ANNOUNCE, NET_PAIR_COMMIT, NET_PAIR_REVEAL, NET_PAIR_DONE = 0x90, 0x91, 0x92, 0x93
NET_PAIR_FAIL, NET_HELLO_OK, NET_BYE_VITA = 0x94, 0x95, 0x96
NET_FROM_VITA = 0x80
NET_ID_SIZE, NET_KEY_SIZE, NET_NONCE_SIZE, NET_NAME_SIZE = 8, 32, 16, 32
NET_CODE_MOD = 1_000_000
NET_PAIR_TIMEOUT_S = 120
NET_PROBE_S = struct.Struct("<HH8s")                    # protocol, reserved, pc_id
NET_ANNOUNCE_S = struct.Struct("<HBB8s32s")             # protocol, flags, reserved, vita_id, app
NET_AN_PAIRED, NET_AN_PAIRING_OPEN, NET_AN_BUSY = 0x01, 0x02, 0x04
NET_PAIR_START_S = struct.Struct("<HH8s32s32s")         # protocol, reserved, pc_id, PKa, name
NET_PAIR_COMMIT_S = struct.Struct("<8s32s32s")          # vita_id, PKb, commit
NET_PAIR_FAIL_S = struct.Struct("<B3x")
NET_PAIR_REASONS = {1: "the code didn't match", 2: "refused on the Vita",
                    3: "no answer in time", 4: "the app isn't on its home screen",
                    5: "the Vita is pairing with another PC", 6: "cancelled",
                    7: "the app's protocol differs (update vitactl.py or the app)",
                    8: "a bad key"}
NET_HELLO_S = struct.Struct("<HH8s16s")                 # protocol, reserved, pc_id, Na
# protocol, status, reserved, session, vita_id, Na echoed, Nb, struct cast_version
NET_HELLO_OK_S = struct.Struct("<HBBI8s16s16s64s")
NET_HS_OK, NET_HS_NOT_PAIRED, NET_HS_BUSY, NET_HS_PROTOCOL = 0, 1, 2, 3
NET_HELLO_STATUS = {NET_HS_NOT_PAIRED: "this PC isn't paired with the Vita",
                    NET_HS_BUSY: "the Vita is busy: it's casting over USB, or from "
                                 "another PC",
                    NET_HS_PROTOCOL: "the app's protocol differs (update vitactl.py or the app)"}
NET_PAIR_LABEL = b"VitaSync pair"
NET_SESSION_LABEL = b"VitaSync session"

_P25519 = 2 ** 255 - 19


def x25519(k, u=None):
    """X25519 (RFC 7748): the secret k times the point u (32 bytes each;
    None: the base point)."""
    k = bytearray(k)
    k[0] &= 248
    k[31] = (k[31] & 127) | 64
    k = int.from_bytes(k, "little")
    x1 = 9 if u is None else int.from_bytes(u, "little") & ((1 << 255) - 1)
    p = _P25519
    x2, z2, x3, z3, swap = 1, 0, x1, 1, 0
    for t in range(254, -1, -1):
        bit = (k >> t) & 1
        if swap ^ bit:
            x2, x3, z2, z3 = x3, x2, z3, z2
        swap = bit
        a, b, c, d = x2 + z2, x2 - z2, x3 + z3, x3 - z3
        aa, bb, da, cb = a * a % p, b * b % p, d * a % p, c * b % p
        e = aa - bb
        x3, z3 = (da + cb) ** 2 % p, x1 * (da - cb) ** 2 % p
        x2, z2 = aa * bb % p, e * (aa + 121665 * e) % p
    if swap:
        x2, z2 = x3, z3
    return (x2 * pow(z2, p - 2, p) % p).to_bytes(32, "little")


def net_hash(data, key=b"", size=32):
    """H(x) (BLAKE2b-256), or keyed: as libsodium's crypto_generichash."""
    return hashlib.blake2b(data, digest_size=size, key=key).digest()


def net_mac(key, body):
    """MAC(k, x): keyed BLAKE2b-128."""
    return net_hash(body, key, NET_MAC_SIZE)


def net_mac_ok(key, data):
    """A datagram's MAC (its last 16 bytes) checked in constant time."""
    return hmac.compare_digest(net_mac(key, data[:-NET_MAC_SIZE]), data[-NET_MAC_SIZE:])


def net_pc_name():
    """This PC's name for the Vita: the host name, cut to fit 31 bytes."""
    name = socket.gethostname().encode("utf-8")[:NET_NAME_SIZE - 1]
    return name.decode("utf-8", "ignore").encode("utf-8")


def net_text(b):
    return b.split(b"\0", 1)[0].decode("utf-8", "replace")


class NetPairError(VitaError):
    pass


class NetPair:
    """The PC's side of pairing. start() gives the first datagram; pass
    every answer to take(), which gives the next one to send (or None). Once
    code is set, the user types the code the Vita shows: confirm(typed)
    gives the CONFIRM, or None when it doesn't match (try again, or
    cancel()). done is set by a good PAIR_DONE: then vita_id and key are the
    ones to keep. A Vita's PAIR_FAIL raises NetPairError. last is the last
    datagram sent, to send again when no answer comes."""

    def __init__(self, pc_id, name=None, rnd=os.urandom):
        self.pc_id, self.rnd = pc_id, rnd
        self.name = net_pc_name() if name is None else name
        self.sk = rnd(32)
        self.pka = x25519(self.sk)
        self.na = rnd(NET_NONCE_SIZE)
        self.vita_id = self.pkb = self.commit = self.nb = self.key = self.code = None
        self.done = False
        self.last = None

    def _send(self, dtype, payload):
        self.last = net_datagram(dtype, 0, 0, 0, payload)
        return self.last

    def start(self):
        return self._send(NET_PAIR_START, NET_PAIR_START_S.pack(
            NET_PROTOCOL, 0, self.pc_id, self.pka, self.name))

    def take(self, data):
        d = net_parse(data)
        if d is None or d[2] != 0:
            return None
        dtype, _, _, _, payload = d
        if dtype == NET_PAIR_FAIL and len(payload) == NET_PAIR_FAIL_S.size:
            reason = NET_PAIR_FAIL_S.unpack(payload)[0]
            raise NetPairError("pairing: " + NET_PAIR_REASONS.get(reason, f"error {reason}"))
        if dtype == NET_PAIR_COMMIT and len(payload) == NET_PAIR_COMMIT_S.size:
            if self.pkb is None:
                self.vita_id, self.pkb, self.commit = NET_PAIR_COMMIT_S.unpack(payload)
            return self._send(NET_PAIR_NONCE, self.na)
        if dtype == NET_PAIR_REVEAL and len(payload) == NET_NONCE_SIZE and self.pkb:
            if self.nb is None:
                if net_hash(self.pkb + self.pka + payload) != self.commit:
                    raise NetPairError("pairing: the Vita's answer doesn't match its "
                                       "commitment (someone else on the network?)")
                shared = x25519(self.sk, self.pkb)
                if shared == bytes(32):
                    raise NetPairError("pairing: " + NET_PAIR_REASONS[8])
                self.nb = payload
                ab = self.pka + self.pkb + self.na + self.nb
                self.code = "%06d" % (int.from_bytes(net_hash(ab)[:8], "little") % NET_CODE_MOD)
                self.key = net_hash(NET_PAIR_LABEL + ab, shared)
                self.sk = None
            return None
        if dtype == NET_PAIR_DONE and len(payload) == NET_MAC_SIZE and self.key:
            want = net_mac(self.key, b"vita" + self.vita_id + self.pc_id)
            if hmac.compare_digest(want, payload):
                self.done = True
        return None

    def confirm(self, typed):
        typed = "".join(c for c in typed if not c.isspace())
        if self.code is None or typed != self.code:
            return None
        return self._send(NET_PAIR_CONFIRM, net_mac(self.key, b"pc" + self.pc_id + self.vita_id))

    def cancel(self):
        return self._send(NET_PAIR_CANCEL, b"")


class NetSession:
    """A session's keys and checks. seal() signs a PC -> Vita datagram;
    open() checks one from the Vita (type, session, MAC, and a pkt newer
    than the last of its type) and returns (type, flags, pkt, payload), or
    None, counted in bad, bad_mac, reflected, wrong_session, replayed. Its
    mac is what NetSender takes."""

    def __init__(self, session, ks, vita_id=b"", version=None):
        self.session, self.ks, self.vita_id = session, ks, vita_id
        self.version = version or {}
        self.last_pkt = {}
        self.bad = self.bad_mac = self.reflected = self.wrong_session = self.replayed = 0

    def mac(self, body):
        return net_mac(self.ks, body)

    def seal(self, dtype, flags, pkt, payload):
        return net_datagram(dtype, flags, self.session, pkt, payload, self.mac)

    def open(self, data):
        d = net_parse(data)
        if d is None:
            self.bad += 1
            return None
        dtype, flags, session, pkt, payload = d
        if not dtype & NET_FROM_VITA:
            self.reflected += 1
            return None
        if dtype not in (NET_NACK, NET_REPORT, NET_INPUT, NET_BYE_VITA):
            self.bad += 1
            return None
        if session != self.session:
            self.wrong_session += 1
            return None
        if not net_mac_ok(self.ks, data):
            self.bad_mac += 1
            return None
        last = self.last_pkt.get(dtype)
        if last is not None and not 0 < (pkt - last) & 0xFFFFFFFF < 0x80000000:
            self.replayed += 1
            return None
        self.last_pkt[dtype] = pkt
        return dtype, flags, pkt, payload


class NetHello:
    """Opening a session with a paired Vita: datagram() is the HELLO (send it
    again until an answer); take(answer) returns the NetSession, None if
    it isn't the answer, or raises NetPairError when the Vita says no
    (status NOT_PAIRED, BUSY, PROTOCOL). Then send something of the
    session at once (a PC_STATE): the Vita switches to it on the first
    datagram that passes."""

    def __init__(self, pc_id, key, rnd=os.urandom):
        self.pc_id, self.key = pc_id, key
        self.na = rnd(NET_NONCE_SIZE)
        self._dgram = net_datagram(NET_HELLO, 0, 0, 0,
                                   NET_HELLO_S.pack(NET_PROTOCOL, 0, pc_id, self.na),
                                   lambda body: net_mac(key, body))

    def datagram(self):
        return self._dgram

    def take(self, data):
        d = net_parse(data)
        if d is None or d[0] != NET_HELLO_OK or len(d[4]) != NET_HELLO_OK_S.size:
            return None
        _, status, _, session, vita_id, na, nb, ver = NET_HELLO_OK_S.unpack(d[4])
        if na != self.na:
            return None
        if status == NET_HS_NOT_PAIRED:
            # Not signed (the Vita has no key for us): only believed as an
            # answer to this HELLO, and nothing is forgotten because of it.
            raise NetPairError("cast: " + NET_HELLO_STATUS[status])
        if not net_mac_ok(self.key, data):
            return None
        if status != NET_HS_OK:
            raise NetPairError("cast: " + NET_HELLO_STATUS.get(status, f"error {status}"))
        build, _, plugin, app = CAST_VERSION.unpack(ver)
        ks = net_hash(NET_SESSION_LABEL + self.na + nb + struct.pack("<I", session), self.key)
        return NetSession(session, ks, vita_id, {"plugin": net_text(plugin), "build": build,
                                                 "app": net_text(app) or None})


def net_probe(pc_id):
    return net_datagram(NET_PROBE, 0, 0, 0, NET_PROBE_S.pack(NET_PROTOCOL, 0, pc_id))


def net_parse_announce(data):
    """An ANNOUNCE as {"vita_id", "protocol", "paired", "pairing_open",
    "busy", "app"}, or None."""
    d = net_parse(data)
    if d is None or d[0] != NET_ANNOUNCE or len(d[4]) != NET_ANNOUNCE_S.size:
        return None
    protocol, flags, _, vita_id, app = NET_ANNOUNCE_S.unpack(d[4])
    return {"vita_id": vita_id, "protocol": protocol, "paired": bool(flags & NET_AN_PAIRED),
            "pairing_open": bool(flags & NET_AN_PAIRING_OPEN),
            "busy": bool(flags & NET_AN_BUSY), "app": net_text(app)}


class PairStore:
    """paired.json, next to cast-map.conf: this PC's id (made once) and the
    Vitas paired with it, by vita_id in hex: {"name", "key" (hex), "address",
    "paired"}. Mode 0600: the keys let whoever has them cast to the Vita
    and type on this PC through it."""

    def __init__(self, path=None):
        self.path = path or os.path.join(os.path.dirname(CAST_MAP_FILE), "paired.json")
        try:
            with open(self.path) as f:
                self.data = json.load(f)
        except FileNotFoundError:
            self.data = {}
        except (OSError, ValueError) as e:
            raise VitaError(f"{self.path}: {e}")
        self.data.setdefault("vitas", {})

    @property
    def pc_id(self):
        if not self.data.get("pc_id"):
            self.data["pc_id"] = os.urandom(NET_ID_SIZE).hex()
            self.save()
        return bytes.fromhex(self.data["pc_id"])

    def vitas(self):
        return self.data["vitas"]

    def get(self, vita_id):
        """(key, entry) of a paired Vita, or None."""
        e = self.data["vitas"].get(vita_id.hex())
        return (bytes.fromhex(e["key"]), e) if e else None

    def add(self, vita_id, key, address=None, name=None):
        self.data["vitas"][vita_id.hex()] = {
            "name": name or "Vita " + vita_id.hex()[:6], "key": key.hex(), "address": address,
            "paired": datetime.now(timezone.utc).isoformat(timespec="seconds")}
        self.save()

    def remember_address(self, vita_id, address):
        e = self.data["vitas"].get(vita_id.hex())
        if e and e.get("address") != address:
            e["address"] = address
            self.save()

    def forget(self, vita_id):
        if self.data["vitas"].pop(vita_id.hex(), None) is None:
            return False
        self.save()
        return True

    def save(self):
        os.makedirs(os.path.dirname(self.path), exist_ok=True)
        tmp = self.path + ".tmp"
        fd = os.open(tmp, os.O_WRONLY | os.O_CREAT | os.O_TRUNC, 0o600)
        with os.fdopen(fd, "w") as f:
            os.fchmod(f.fileno(), 0o600)
            json.dump(self.data, f, indent=1)
        os.replace(tmp, self.path)


# ---- cast over Wi-Fi: finding the Vita, pairing, the link ----
#
# `cast start` uses VitaCastNet instead of VitaCast when the Vita isn't on
# USB (or with --wifi): the same messages, in datagrams (NetSender), and the
# Vita's controls, which the app sends in INPUT datagrams, made into the
# same HID devices as the plugin's on a /dev/uhid device (CastHid). A
# `net` thread does all the socket work, so cast_run's loop doesn't change.

NET_FIND_S = 1.0                # ANNOUNCEs collected for this long
NET_HELLO_WAIT_S = 5.0
NET_HELLO_RESEND_S = 0.3
NET_EXCHANGE_RESEND_S = 0.5     # pairing: the last datagram again
NET_STATE_S = 0.1               # a PC_STATE this often
NET_REPORT_ONLINE_S = 1.0       # the app counts as there while REPORTs come this often
NET_RECONNECT_S = 3.0           # no REPORT for this long: HELLO again (the app restarted)
NET_RESEND_CONTROL_S = 0.3      # a control message the app hasn't taken by then goes again
NET_KEY_WAIT_S = 0.5            # refresh: a session without a keyframe by then starts on a sweep
NET_FIRST_REPORT_S = 1.5        # the opening waits this long for the app's first REPORT
NET_NOT_FOUND = ("no Vita answered on the network. Is VitaSync Cast open on the Vita, on its "
                 "idle screen, with Wi-Fi on and the same network as this PC? A firewall "
                 "can block the search's answers: give the address the app's idle screen "
                 "shows, with --vita IP")


def net_socket(broadcast=False):
    s = socket.socket(socket.AF_INET, socket.SOCK_DGRAM)
    if broadcast:
        s.setsockopt(socket.SOL_SOCKET, socket.SO_BROADCAST, 1)
    s.setsockopt(socket.SOL_SOCKET, socket.SO_RCVBUF, 1 << 20)
    s.bind(("0.0.0.0", 0))
    return s


def net_recv(s, timeout):
    """(data, address), or (None, None) after timeout seconds."""
    try:
        r, _, _ = select.select([s], [], [], max(timeout, 0))
        if r:
            return s.recvfrom(2048)
    except OSError:     # an ICMP error, or the network went away
        pass
    return None, None


def net_find_vitas(store, ip=None, wait=NET_FIND_S, port=NET_PORT):
    """{address: ANNOUNCE} of the Vitas that answer a PROBE: ip's, or by
    broadcast and at every address remembered. The addresses of paired
    Vitas are remembered."""
    s = net_socket(broadcast=ip is None)
    probe = net_probe(store.pc_id)
    targets = [ip] if ip else ["255.255.255.255"] + [
        e["address"] for e in store.vitas().values() if e.get("address")]
    found = {}
    try:
        start = time.monotonic()
        end, again = start + wait, start + wait / 2       # sent twice: UDP loses some
        for rnd in (0, 1):
            for t in dict.fromkeys(targets):
                try:
                    s.sendto(probe, (t, port))
                except OSError:     # no route (no network): nothing answers
                    pass
            until = again if rnd == 0 else end
            while True:
                left = until - time.monotonic()
                if left <= 0:
                    break
                data, addr = net_recv(s, left)
                a = data and net_parse_announce(data)
                if a and addr[1] == port:
                    found[addr[0]] = a
    finally:
        s.close()
    for addr, a in found.items():
        store.remember_address(a["vita_id"], addr)
    return found


def net_vita_line(addr, a, store):
    flags = [w for w, on in (("paired", a["paired"] and store.get(a["vita_id"])),
                             ("busy", a["busy"])) if on]
    return (f"{addr}: Vita {a['vita_id'].hex()}, app {a['app'] or '?'}"
            f"{' (' + ', '.join(flags) + ')' if flags else ''}")


def net_choose_vita(store, ip=None, interactive=False, read_line=None, find=None,
                    port=NET_PORT):
    """(address, ANNOUNCE, vita_id) of the Vita to cast to over Wi-Fi: the
    one paired Vita that answers. An unpaired one is paired first when
    interactive (a terminal), else it's an error that says how. find: for
    the tests, instead of net_find_vitas."""
    found = find(store, ip) if find else net_find_vitas(store, ip, port=port)
    if not found:
        raise VitaError(f"no answer from {ip}: is VitaSync Cast open on the Vita, with Wi-Fi "
                        "on?" if ip else NET_NOT_FOUND)
    paired = {addr: a for addr, a in found.items() if a["paired"] and store.get(a["vita_id"])}
    if len(paired) > 1:
        raise VitaError("several Vitas paired with this PC answered:\n  " + "\n  ".join(
            net_vita_line(addr, a, store) for addr, a in paired.items()) +
            "\nchoose one with --vita IP")
    if not paired and len(found) > 1:
        raise VitaError("several Vitas answered, none paired with this PC:\n  " + "\n  ".join(
            net_vita_line(addr, a, store) for addr, a in found.items()) +
            "\npair one with `vitactl.py cast pair --vita IP`")
    addr, a = next(iter((paired or found).items()))
    if a["busy"]:
        raise VitaError(f"the Vita at {addr} is busy: it's casting over USB, or from another PC")
    if not paired:
        if not interactive:
            raise VitaError(f"the Vita at {addr} isn't paired with this PC: pair it once with "
                            f"`vitactl.py cast pair --vita {addr}` (in a terminal)")
        print(f"The Vita at {addr} isn't paired with this PC yet: pairing it first.", flush=True)
        net_pair_interactive(store, addr, read_line, port)
    return addr, a, a["vita_id"]


def net_exchange(s, to, p, datagram, seconds, done):
    """Sends datagram (again every NET_EXCHANGE_RESEND_S) and passes the
    answers from to to p.take, sending what it gives, until done() or
    seconds are up."""
    until = time.monotonic() + seconds
    last = datagram
    s.sendto(last, to)
    sent_at = time.monotonic()
    while not done():
        now = time.monotonic()
        if now > until:
            raise NetPairError("pairing: no answer from the Vita (is VitaSync Cast on its "
                               "idle screen?)")
        data, addr = net_recv(s, min(NET_EXCHANGE_RESEND_S - (now - sent_at), until - now))
        if data is None:
            if time.monotonic() - sent_at >= NET_EXCHANGE_RESEND_S:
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


def net_pair_interactive(store, ip, read_line=None, port=NET_PORT):
    """Pairs this PC with the Vita at ip: the user types the code the Vita
    shows (read_line, default stdin), then presses cross on the Vita. The
    key goes to store. Returns the vita_id; raises VitaError (NetPairError)
    when it doesn't pair."""
    read_line = read_line or sys.stdin.readline
    s = net_socket()
    to = (ip, port)
    p = NetPair(store.pc_id)
    try:
        net_exchange(s, to, p, p.start(), 10, lambda: p.code is not None)
        print("The Vita shows a 6-digit code: type it here.", flush=True)
        for tries in range(3):
            print("Code: ", end="", flush=True)
            line = read_line()
            if not line:
                s.sendto(p.cancel(), to)
                raise NetPairError("pairing: no code typed")
            conf = p.confirm(line)
            if conf:
                break
            print("That isn't the code the Vita shows." + (" Try again." if tries < 2 else ""),
                  flush=True)
        else:
            s.sendto(p.cancel(), to)
            raise NetPairError("pairing: three wrong codes; start again for a new code")
        print("The code matches: press cross on the Vita to pair (circle refuses).", flush=True)
        net_exchange(s, to, p, conf, NET_PAIR_TIMEOUT_S, lambda: p.done)
    except KeyboardInterrupt:
        try:
            s.sendto(p.cancel(), to)
        except OSError:
            pass
        raise NetPairError("pairing cancelled")
    finally:
        s.close()
    store.add(p.vita_id, p.key, ip)
    print(f"Paired with the Vita at {ip} (Vita {p.vita_id.hex()}).", flush=True)
    return p.vita_id


class VitaCastNet:
    """The cast to a paired Vita over Wi-Fi, with what cast_run uses of
    VitaCast: send_msg, send_au, stats(), version(), protocol, seq. Opening
    it opens a session (HELLO); NetPairError when the Vita says no.

    A `net` thread receives (NACKs answered, REPORTs kept, INPUTs made into
    HID reports by CastHid) and keeps the pace. Control messages (CONFIG,
    INPUT_MAP, KEYMAP, PROFILES) are kept and sent again when a REPORT shows
    the app hasn't taken them; when the app goes quiet (it quit, or went to
    the background) a new HELLO is tried until it answers, and they all go
    again."""

    def __init__(self, address, vita_id, key, pc_id, pace_bps=NET_PACE_BPS, hid=True,
                 port=NET_PORT, first_report_s=NET_FIRST_REPORT_S):
        self.address, self.vita_id, self.key, self.pc_id = address, vita_id, key, pc_id
        self.pace_bps = pace_bps
        self.protocol = CAST_PROTOCOL_TOUCHPAD  # the Wi-Fi app is 2.0.0: all of it
        self.control_names = {MSG_CONFIG: "config", MSG_INPUT_MAP: "input_map",
                              MSG_KEYMAP: "keymap", MSG_PROFILES: "profiles"}
        self.lock = threading.RLock()
        self.sock = socket.socket(socket.AF_INET, socket.SOCK_DGRAM)
        self.sock.setsockopt(socket.SOL_SOCKET, socket.SO_RCVBUF, 1 << 20)
        self.sock.connect((address, port))     # only the Vita's datagrams come in
        self.wake_r, self.wake_w = os.pipe()
        os.set_blocking(self.wake_r, False)
        os.set_blocking(self.wake_w, False)
        self.controls = {}      # message type -> [seq or None, payload, flags, sent at]
        self.report = self.report_at = self.input_at = None
        self.released = True
        self.wake = None
        self.rehello = self.rehello_at = None
        self.rehello_note = None
        self.ended = None       # why the session ended (the app's BYE)
        self.drop_video = self.stopping = False
        # The encoder makes no regular keyframes (cast_ffmpeg_cmd's refresh):
        # every picture is marked as one, so the app goes on after a loss.
        # Not until a session has had a clean picture to start from, though.
        self.refresh = self.marking = False
        self.thread = self.hid = self.hid_error = None
        self.counts = dict.fromkeys(("nacks", "reports", "inputs", "bytes", "send_errors",
                                     "controls_again", "reconnects", "dropped_aus"), 0)
        self.sender = None
        try:
            self.sess = self._hello()
            self.opened_at = time.monotonic()
            self.sender = self._new_sender()
            if hid:
                try:
                    self.hid = CastHid()
                except (VitaError, OSError) as e:
                    self.hid_error = str(e)
                    print(f"controls: none over Wi-Fi: {e}", flush=True)
            self.thread = threading.Thread(target=self._run, name="net", daemon=True)
            self.thread.start()
        except BaseException:
            self.close()
            raise
        # The menu's last choice comes with the first REPORT: an earlier
        # cast's choice must not count as a new one (ProfileMenu).
        end = time.monotonic() + first_report_s
        while self.report is None and time.monotonic() < end:
            time.sleep(0.01)

    # -- opening --

    def _hello(self):
        h = NetHello(self.pc_id, self.key)
        end = time.monotonic() + NET_HELLO_WAIT_S
        sent_at = 0.0
        while True:
            now = time.monotonic()
            if now >= end:
                raise VitaError(f"cast: no answer from the Vita at {self.address} (is "
                                "VitaSync Cast open, with Wi-Fi on?)")
            if now - sent_at >= NET_HELLO_RESEND_S:
                self._send_raw(h.datagram())
                sent_at = now
            try:
                r, _, _ = select.select([self.sock], [], [],
                                        max(0, min(sent_at + NET_HELLO_RESEND_S, end) - now))
                data = self.sock.recv(2048) if r else None
            except OSError:
                data = None
            if data:
                sess = h.take(data)
                if sess:
                    self.hello_ms = round((time.monotonic() - sent_at) * 1000)
                    return sess

    def _new_sender(self):
        sender = NetSender(self._send_raw, session=self.sess.session, mac=self.sess.mac,
                           pace_bps=self.pace_bps)
        sender.pc_state(0, self._wheel_fine())     # the Vita takes the session on this
        self.marking = False
        return sender

    def _wheel_fine(self):
        return bool(self.hid and self.hid.state.wheel_fine)

    def _send_raw(self, data):
        try:
            self.sock.send(data)
            self.counts["bytes"] += len(data)
        except OSError:     # the app's port closed (ICMP), or the network went away
            self.counts["send_errors"] += 1

    # -- what cast_run calls --

    @property
    def seq(self):
        with self.lock:
            return self.sender.seq if self.sender else 0

    def send_msg(self, mtype, payload=b"", flags=0, pts_us=None):
        with self.lock:
            if mtype in self.control_names:
                self.controls[mtype] = [self.sender.seq if self.sender else None, payload,
                                        flags, time.monotonic()]
            if self.sender is None:     # between sessions: only the controls are kept
                return
            self.sender.queue_msg(mtype, payload, flags, pts_us)
            self._pump()

    def send_au(self, au, pts_us):
        with self.lock:
            if self.drop_video and self.sender and not is_keyframe(au):
                # `cast _drop`: its datagrams are numbered, then never
                # sent, nor sent again when asked: the app gives up on
                # them and waits for a keyframe, as after a real loss.
                self.drop_video = False
                s, first = self.sender, self.sender.pkt
                s.queue_au(au, pts_us)
                count = (s.pkt - first) & 0xFFFFFFFF
                while s.queue and (s.queue[-1] - first) & 0xFFFFFFFF < count:
                    s.history.pop(s.queue.pop(), None)
                self.counts["dropped_aus"] += 1
                self._pump()
                return False
            if self.refresh and self.sender and not self.marking:
                # An ffmpeg that can't be asked for a keyframe never makes
                # another one: a new sweep does then, and cleans the picture.
                self.marking = is_keyframe(au) or (
                    time.monotonic() - self.opened_at > NET_KEY_WAIT_S and starts_cycle(au))
            return cast_send_au(self, au, pts_us, self.marking)

    def key_needed(self):
        """With refresh: the app still waits for this session's keyframe."""
        with self.lock:
            return not self.marking

    def drop_next_video(self):
        with self.lock:
            self.drop_video = True

    def ds4_source(self):
        """A socket that gets the gamepad, motion and touchpad reports, for
        the virtual DS4 (GYRO = PAD), as the Vita's hidraw gives them."""
        if not self.hid:
            raise VitaError(f"GYRO = PAD: no controls over Wi-Fi ({self.hid_error})")
        return self.hid.ds4_source()

    def version(self):
        return dict(self.sess.version)

    def stats(self):
        now = time.monotonic()
        with self.lock:
            rep, sess, sender = self.report, self.sess, self.sender
            online = (self.report_at is not None and not self.ended and
                      now - self.report_at < NET_REPORT_ONLINE_S)
            app = dict(rep["app_stats"]) if rep else dict.fromkeys(APP_STATS, 0)
            net = {k: (rep[k] if rep else 0) for k in NET_COUNTERS}
            net.update(self.counts)
            net.update({"sent": sender.sent if sender else 0,
                        "resent": sender.resent if sender else 0,
                        "too_old": sender.too_old if sender else 0,
                        "queued": len(sender.queue) if sender else 0,
                        "bad": sess.bad, "bad_mac": sess.bad_mac, "replayed": sess.replayed,
                        "reflected": sess.reflected, "wrong_session": sess.wrong_session,
                        "hello_ms": self.hello_ms, "session": f"{sess.session:08X}",
                        "reconnecting": self.rehello is not None,
                        "ended": self.ended, "rehello_note": self.rehello_note,
                        "controls": (self.hid.reports if self.hid else None),
                        "controls_error": self.hid_error})
            return {"protocol": self.protocol, "online": online, "app": online,
                    "transfers": net["sent"], "bytes": self.counts["bytes"],
                    "errors": self.counts["send_errors"], "last_error": 0,
                    "queued": net["queued"],
                    "bad": sess.bad + sess.bad_mac + sess.replayed + sess.reflected,
                    "dropped_full": 0, "dropped_no_app": 0, "app_stats": app,
                    "choice": rep["choice"] if rep else (0, 0),
                    "link": "wifi", "vita": self.address, "vita_id": self.vita_id.hex(),
                    "net": net}

    # -- the net thread --

    def _pump(self):
        """Sends what the pace allows (under the lock); the thread is woken
        when the rest has a time."""
        if self.sender is None:
            return
        wake = self.sender.pump(time.monotonic())
        if wake is not None and (self.wake is None or wake < self.wake):
            try:
                os.write(self.wake_w, b"w")
            except OSError:
                pass
        self.wake = wake

    def _run(self):
        next_state = time.monotonic()
        while not self.stopping:
            now = time.monotonic()
            with self.lock:
                wake = self.wake
            timeout = min(0.02, next_state - now, (wake - now) if wake is not None else 1)
            fds = [self.sock, self.wake_r] + ([self.hid] if self.hid else [])
            try:
                ready, _, _ = select.select(fds, [], [], max(timeout, 0))
            except (OSError, ValueError):
                break
            if self.wake_r in ready:
                try:
                    os.read(self.wake_r, 64)
                except OSError:
                    pass
            if self.hid and self.hid in ready:
                try:
                    self.hid.handle_event()
                except OSError as e:
                    print(f"controls: {e}", flush=True)
            if self.sock in ready:
                try:
                    data = self.sock.recv(2048)
                except OSError:
                    data = None
                if data:
                    self._datagram(data, time.monotonic())
            now = time.monotonic()
            with self.lock:
                self._pump()
                if now >= next_state:
                    next_state = now + NET_STATE_S
                    self._tick(now)
            if self.hid:
                try:
                    self.hid.poll(now)
                    if (not self.released and self.input_at is not None
                            and now - self.input_at > NET_INPUT_GONE_S):
                        self.released = True
                        self.hid.release()      # no INPUT for 300 ms: as the plugin
                except OSError as e:
                    print(f"controls: {e}", flush=True)

    def _tick(self, now):
        if self.rehello:
            if now - self.rehello_at >= 0.5:
                self._send_raw(self.rehello.datagram())
                self.rehello_at = now
            return
        quiet_since = self.report_at if self.report_at is not None else self.opened_at
        if self.ended or now - quiet_since > NET_RECONNECT_S:
            # The app quit or went away: a new session when it's back.
            self.rehello = NetHello(self.pc_id, self.key)
            self.rehello_at = 0.0
            self.sender = None
            self.wake = None
            print(f"Wi-Fi: {self.ended or 'no news from the app'}: waiting for it to come "
                  "back", flush=True)
            return
        self.sender.pc_state(0, self._wheel_fine())

    def _datagram(self, data, now):
        with self.lock:
            if self.rehello:
                try:
                    sess = self.rehello.take(data)
                except NetPairError as e:
                    if str(e) != self.rehello_note:
                        self.rehello_note = str(e)
                        print(f"Wi-Fi: {e}; trying again", flush=True)
                    return
                if sess:
                    self._session_back(sess, now)
                return
            got = self.sess.open(data)
            if not got:
                return
            dtype, _, _, payload = got
            if dtype == NET_NACK:
                self.counts["nacks"] += 1
                self.sender.nack(net_parse_nack(payload))
                self._pump()
            elif dtype == NET_REPORT:
                rep = net_parse_report(payload)
                if rep:
                    # The echo goes at once: the app's round trip.
                    self.sender.pc_state(rep["vita_us"], self._wheel_fine())
                    self.report, self.report_at = rep, now
                    self.counts["reports"] += 1
                    self._check_controls(rep, now)
            elif dtype == NET_INPUT:
                inp = net_parse_input(payload)
                if inp:
                    self.counts["inputs"] += 1
                    self.input_at = now
                    self.released = False
                    if self.hid:
                        try:
                            self.hid.feed(inp)
                        except OSError as e:
                            print(f"controls: {e}", flush=True)
            elif dtype == NET_BYE_VITA:
                self.ended = "the app ended the session"

    def _check_controls(self, rep, now):
        for mtype, ctl in self.controls.items():
            seq, payload, flags, sent_at = ctl
            if seq is None or now - sent_at < NET_RESEND_CONTROL_S:
                continue
            last = rep["last"][self.control_names[mtype]]
            if last is not None and (last - seq) & 0xFFFFFFFF < 0x80000000:
                continue            # taken (that one or a later one)
            ctl[0], ctl[3] = self.sender.seq, now
            self.sender.queue_msg(mtype, payload, flags)
            self.counts["controls_again"] += 1
        self._pump()

    def _session_back(self, sess, now):
        self.sess, self.rehello, self.rehello_note, self.ended = sess, None, None, None
        self.opened_at = now
        self.report = self.report_at = None
        self.sender = self._new_sender()
        self.counts["reconnects"] += 1
        print(f"Wi-Fi: new session {sess.session:08X} (the app is back)", flush=True)
        for mtype in (MSG_CONFIG, MSG_INPUT_MAP, MSG_KEYMAP, MSG_PROFILES):
            ctl = self.controls.get(mtype)
            if ctl:
                ctl[0], ctl[3] = self.sender.seq, now
                self.sender.queue_msg(mtype, ctl[1], ctl[2])
        self._pump()

    # -- closing --

    def close(self):
        self.stopping = True
        if self.thread:
            self.thread.join(timeout=2)
            self.thread = None
        with self.lock:
            if self.sender:
                end = time.monotonic() + 0.5    # the STOP cast_run just queued
                while time.monotonic() < end:
                    wake = self.sender.pump(time.monotonic())
                    if wake is None:
                        break
                    time.sleep(max(0.0, min(wake - time.monotonic(), 0.01)))
                for _ in range(3):
                    self._send_raw(self.sess.seal(NET_BYE, 0, 0, b""))
            self.sender = None
        if self.hid:
            self.hid.close()
            self.hid = None
        for fd in (self.wake_r, self.wake_w):
            try:
                os.close(fd)
            except OSError:
                pass
        self.wake_r = self.wake_w = -1
        self.sock.close()

    def __enter__(self):
        return self

    def __exit__(self, *exc):
        self.close()


def cmd_cast_bench(seconds):
    with VitaCast() as c:
        c.ctypes.memmove(c.buf, (bytes(range(256)) * (CAST_BENCH_BLOCK // 256 + 1))[:CAST_BENCH_BLOCK],
                         CAST_BENCH_BLOCK)
        before = c.stats()
        sent, slowest, t0 = 0, 0.0, time.monotonic()
        while time.monotonic() - t0 < seconds:
            t1 = time.monotonic()
            n = c.write(CAST_BENCH_BLOCK)
            slowest = max(slowest, time.monotonic() - t1)
            if n != CAST_BENCH_BLOCK:
                raise VitaError(f"cast: wrote {n} of {CAST_BENCH_BLOCK} bytes")
            sent += n
        elapsed = time.monotonic() - t0
        after = c.stats()
    got = after["bytes"] - before["bytes"]
    errors = after["errors"] - before["errors"]
    print(f"cast bench: {sent / 1e6:.1f} MB in {elapsed:.1f} s = {sent / elapsed / 1e6:.2f} MB/s "
          f"({sent * 8 / elapsed / 1e6:.0f} Mbit/s), slowest {CAST_BENCH_BLOCK // 1024} KB write {slowest * 1000:.0f} ms")
    print(f"Vita counted {got / 1e6:.1f} MB in {after['transfers'] - before['transfers']} "
          f"transfers, {errors} errors" +
          (f" (last 0x{after['last_error']:08X})" if errors else "") +
          ("" if got == sent else f"; MISMATCH: sent {sent} bytes, Vita counted {got}"))


def parse_rate(text):
    m = re.fullmatch(r"(\d+(?:\.\d+)?)([kKmM]?)", text)
    if not m:
        raise VitaError(f"bad rate {text!r} (e.g. 8M, 3500k)")
    return int(float(m.group(1)) * {"": 1, "k": 1e3, "K": 1e3, "m": 1e6, "M": 1e6}[m.group(2)])


def has_audio_stream(path):
    try:
        out = subprocess.run(["ffprobe", "-v", "error", "-select_streams", "a",
                              "-show_entries", "stream=index", "-of", "csv=p=0", path],
                             capture_output=True, text=True, timeout=10).stdout
    except (OSError, subprocess.TimeoutExpired):
        return False
    return bool(out.strip())


def file_rates(path):
    """The file's frame rates as ffprobe writes them: [r_frame_rate,
    avg_frame_rate], "24000/1001" for example; [] if it can't tell."""
    try:
        out = subprocess.run(["ffprobe", "-v", "error", "-select_streams", "v:0", "-show_entries",
                              "stream=r_frame_rate,avg_frame_rate", "-of", "csv=p=0", path],
                             capture_output=True, text=True, timeout=10).stdout
    except (OSError, subprocess.TimeoutExpired):
        return []
    return out.strip().replace(",", " ").split()


def has_frame_rate(path, fps):
    """The file's pictures come at exactly fps, evenly."""
    return file_rates(path) == [f"{fps}/1"] * 2


def picture_rate(path):
    """The file's average pictures a second, 0 if ffprobe can't tell."""
    num, _, den = (file_rates(path) or ["0/0"])[-1].partition("/")
    try:
        return int(num) / int(den or 1)
    except (ValueError, ZeroDivisionError):
        return 0


def decoder_threads(path):
    """ffmpeg's options to decode a file. Its decoder takes in a picture for
    each of its threads, one per core, before it gives the first one back. At
    24 pictures a second that's 0.3 s on 8 cores and 0.7 on 16, and the sound
    doesn't wait: a film's came 0.2 to 0.4 s early (2026-12-19). With 4 it
    lines up, and 4 are enough for 4K HEVC. At 60 pictures a second the wait
    is short, and cast_file_timing's figures were measured with it."""
    return ["-threads", "4"] if picture_rate(path) < 50 else []


def rate_change_ms(path, fps):
    """How long the fps filter (cast_ffmpeg_cmd) holds each of the file's
    pictures: until the next one, 42 ms at 24 a second. 0 when it isn't used,
    and no more than 50, for a file with hardly any pictures."""
    if has_frame_rate(path, fps):
        return 0
    rate = picture_rate(path)
    return round(min(1000 / rate, 50)) if rate else 0


# A keyframe on request. ffmpeg has no command for it, but it takes filter
# commands on its stdin: KeyframeAsker shifts the pictures' timestamps by
# KEY_SHIFT_S (the setpts filter named "key"), and -force_key_frames makes a
# keyframe of the first picture whose timestamp isn't where the shift before
# put it. Nothing else reads the timestamps: the stream out has none.
# Measured 2026-12-12 with ffmpeg 6.1.1, x264 and VAAPI: the keyframe came
# 21 to 135 ms after the request (ffmpeg reads its stdin every 100 ms).
KEY_SHIFT_S = 0.003
KEY_SHIFTS = 3          # shifts of 0, 1 and 2 times that, in turn: under a frame's time


class PcDelay:
    """The PC's own part of the picture's lag, for the Vita's label: from a
    change on the screen to the send. One line or record says when picture N
    was grabbed, and the Nth access unit out is that picture (there is one for
    each: -fps_mode passthrough). On X11 ffmpeg says it (cast_ffmpeg_cmd's
    times_fd: the pictures' input timestamps, which -copyts leaves on the wall
    clock), under Wayland wayland_grab.py does. before_ms: what comes before
    the grab, the same for every picture (desktop_delay)."""

    PERIOD_S = 0.5      # a message this often, the average of the last two
    MAX_S = 2.0         # more than that isn't a lag, but a clock that was set

    def __init__(self, fd, records, before_ms=0.0):
        self.fd, self.records, self.before_ms = fd, records, before_ms
        os.set_blocking(fd, False)
        self.buf, self.grabbed = b"", {}
        self.n = 0              # access units so far
        self.delays, self.older = [], []
        self.next_at = None
        self.ms = self.ms_at = None     # the last message's, without before_ms

    def read(self):
        """Fills .grabbed: {picture's number: time.time() of its grab}, 0 for
        an old picture sent again."""
        while True:
            try:
                chunk = os.read(self.fd, 1 << 16)
            except BlockingIOError:
                break
            if not chunk:
                break
            self.buf += chunk
        if self.records:
            size = GRAB_TIME.size
            whole = len(self.buf) // size * size
            for n, at in GRAB_TIME.iter_unpack(self.buf[:whole]):
                self.grabbed[n] = at
            self.buf = self.buf[whole:]
            return
        *lines, self.buf = self.buf.split(b"\n")
        for line in lines:
            try:
                n, pts, base = line.split()
                num, den = base.split(b"/")
                self.grabbed[int(n)] = int(pts) * int(num) / int(den)
            except ValueError:
                pass            # no timestamp

    def next(self):
        """When the next picture out was grabbed, None if that isn't known.
        Its time is already there: it's written before the picture is."""
        self.read()
        at = self.grabbed.get(self.n)
        for n in [n for n in self.grabbed if n <= self.n]:
            del self.grabbed[n]
        self.n += 1
        return at

    def sent(self):
        """The next access unit is about to go."""
        at = self.next()
        delay = time.time() - at if at else -1
        if 0 < delay < self.MAX_S:
            self.delays.append(delay)

    def message(self, now):
        """Twice a second, the PC_DELAY message's payload, if there is one."""
        if self.next_at is None:
            self.next_at = now + self.PERIOD_S
        if now < self.next_at:
            return None
        self.next_at = now + self.PERIOD_S
        both = self.older + self.delays
        self.older, self.delays = self.delays, []
        if not both:
            return None
        self.ms = sum(both) / len(both) * 1000
        self.ms_at = now
        return struct.pack("<I", round((self.ms + self.before_ms) * 10))

    def state(self, now):
        return round(self.ms, 1) if self.ms_at and now - self.ms_at < 3 else None


# What comes before the grab: the desktop drawing the change (and, under
# Wayland, handing its picture over), then the wait for the next grab, half a
# picture's time on average. The desktop's share takes a square flashing on
# the screen to be measured, so `cast measure` does it once, and the casts of
# the same screen add it.

class Square:
    """A small square in the top left corner of the PC's screen (X11, or
    Xwayland), black or white. Above everything, and it takes no focus."""

    def __init__(self):
        import ctypes
        try:
            x = self.x = ctypes.CDLL("libX11.so.6")
        except OSError as e:
            raise VitaError(f"cast measure: {e}")
        ptr, ulong, num = ctypes.c_void_p, ctypes.c_ulong, ctypes.c_int
        uint = ctypes.c_uint

        class Attributes(ctypes.Structure):     # XSetWindowAttributes
            _fields_ = [("pixmaps", ulong * 4), ("gravity", num * 3), ("planes", ulong * 2),
                        ("save_under", num), ("masks", ctypes.c_long * 2),
                        ("override_redirect", num), ("colormap", ulong), ("cursor", ulong)]
        for name, res, args in (
                ("XOpenDisplay", ptr, [ctypes.c_char_p]),
                ("XDefaultRootWindow", ulong, [ptr]),
                ("XDisplayWidth", num, [ptr, num]),
                ("XDisplayHeight", num, [ptr, num]),
                ("XCreateSimpleWindow", ulong,
                 [ptr, ulong, num, num, uint, uint, uint, ulong, ulong]),
                ("XChangeWindowAttributes", num, [ptr, ulong, ulong, ptr]),
                ("XSetWindowBackground", num, [ptr, ulong, ulong]),
                ("XClearWindow", num, [ptr, ulong]),
                ("XMapRaised", num, [ptr, ulong]),
                ("XSync", num, [ptr, num]),
                ("XCloseDisplay", num, [ptr])):
            f = getattr(x, name)
            f.restype, f.argtypes = res, args
        self.d = d = x.XOpenDisplay(None)
        if not d:
            raise VitaError("cast measure: no X11 display (nor Xwayland)")
        self.w, self.h = x.XDisplayWidth(d, 0), x.XDisplayHeight(d, 0)
        self.side = max(32, round(64 * self.w / CAST_W))
        self.win = x.XCreateSimpleWindow(d, x.XDefaultRootWindow(d), 0, 0, self.side, self.side,
                                         0, 0, 0)
        a = Attributes(override_redirect=1)
        x.XChangeWindowAttributes(d, self.win, 1 << 9, ctypes.byref(a))
        x.XMapRaised(d, self.win)
        x.XSync(d, 0)

    def show(self, white):
        """Returns the time.time() of the change."""
        at = time.time()
        self.x.XSetWindowBackground(self.d, self.win, 0xFFFFFF if white else 0)
        self.x.XClearWindow(self.d, self.win)
        self.x.XSync(self.d, 0)
        return at

    def close(self):
        self.x.XCloseDisplay(self.d)


def x11_screen():
    """The X11 screen as `cast measure` names it, None if it can't tell."""
    try:
        import ctypes
        x = ctypes.CDLL("libX11.so.6")
        x.XOpenDisplay.restype, x.XOpenDisplay.argtypes = ctypes.c_void_p, [ctypes.c_char_p]
        for f in (x.XDisplayWidth, x.XDisplayHeight):
            f.argtypes = [ctypes.c_void_p, ctypes.c_int]
        x.XCloseDisplay.argtypes = [ctypes.c_void_p]
        d = x.XOpenDisplay(None)
        if not d:
            return None
        name = f"x11 {x.XDisplayWidth(d, 0)}x{x.XDisplayHeight(d, 0)}"
        x.XCloseDisplay(d)
        return name
    except (OSError, AttributeError):
        return None


def desktop_delay(screen):
    """The desktop's share on that screen, in ms, as `cast measure` kept it;
    None if it wasn't measured there."""
    kept = cast_kept_read().get("desktop_delay")
    ms = kept.get(screen) if isinstance(kept, dict) and screen else None
    return ms if isinstance(ms, (int, float)) and 0 <= ms < 500 else None


def match_flips(flips, pictures, within_s=0.5):
    """The delay (s) from each flip, (time, white), to the grab of the first
    picture that shows it; pictures: (time of the grab, 0 if unknown, white).
    A flip that no picture shows before the next one is left out."""
    out = []
    ends = [at for at, _ in flips[1:]] + [float("inf")]
    for (at, white), end in zip(flips, ends):
        end = min(end, at + within_s)
        seen = [got for got, shown in pictures if at < got < end and shown == white]
        if seen:
            out.append(min(seen) - at)
    return out


def cmd_cast_measure():
    """cast measure: the desktop's share of the lag, for the Vita's label."""
    if cast_pid():
        raise VitaError("a cast is running: vitactl.py cast stop first")
    if not ffmpeg_takes_key_requests():
        raise VitaError("cast measure: the Vita only shows the PC's part with ffmpeg 6.1 or newer")
    fps, count = 60, 30
    grab = proc = square = times_w = flasher = None
    pictures, flips, over = [], [], threading.Event()
    try:
        if on_wayland():
            print("choose the screen you cast if your desktop asks", flush=True)
            grab = WaylandGrab(fps)
            ready = grab.wait_ready()
            screen = f"wayland {ready}"
        square = Square()
        if grab:
            times, fd = PcDelay(grab.times, records=True), grab.video
            size = CAST_W * CAST_H * 3 // 2     # I420
            # The square's middle in the scaled picture, past the bars. Xwayland
            # may count in other pixels than the screen's: only shapes compare.
            w, h = map(int, ready.split()[0].split("x"))
            scale = min(CAST_W / w, CAST_H / h)
            half = w * scale * square.side / square.w / 2
            x = round((CAST_W - w * scale) / 2 + half)
            y = round((CAST_H - h * scale) / 2 + half)
            middle = slice(y * CAST_W + x - 8, y * CAST_W + x + 8)
        else:
            screen = f"x11 {square.w}x{square.h}"
            times_r, times_w = os.pipe()
            times, size = PcDelay(times_r, records=False), square.side ** 2
            mid = square.side // 2 * square.side + square.side // 2
            middle = slice(mid - 8, mid + 8)
            # The whole screen, as a cast does, then the square alone.
            proc = subprocess.Popen(
                ["ffmpeg", "-copyts", "-nostdin", "-v", "error", "-thread_queue_size", "64",
                 "-f", "x11grab", "-framerate", str(fps), "-draw_mouse", "0",
                 "-i", os.environ.get("DISPLAY", ":0"), "-map", "0:v:0",
                 "-vf", f"crop={square.side}:{square.side}:0:0,format=gray",
                 "-fps_mode", "passthrough", "-enc_time_base", "1:1000000",
                 "-c:v", "rawvideo", "-threads", "1",
                 "-stats_enc_post", f"pipe:{times_w}", "-stats_enc_post_fmt", "{n} {ptsi} {tbi}",
                 "-flush_packets", "1", "-f", "rawvideo", "pipe:1"],
                stdin=subprocess.DEVNULL, stdout=subprocess.PIPE, pass_fds=(times_w,))
            os.close(times_w)
            times_w = None
            fd = proc.stdout.fileno()

        def flash():
            over.wait(1)
            for i in range(count):
                if over.is_set():
                    return
                flips.append((square.show(i % 2 == 0), i % 2 == 0))
                over.wait(random.uniform(0.2, 0.35))
            over.set()

        print(f"a small square flashes in the top left corner of the screen for "
              f"{count * 0.275 + 1:.0f} s: leave it uncovered", flush=True)
        flasher = threading.Thread(target=flash, daemon=True)
        flasher.start()
        buf = bytearray()
        while not over.is_set():
            if not select.select([fd], [], [], 0.25)[0]:
                continue
            chunk = os.read(fd, size - len(buf))
            if not chunk:
                raise VitaError("cast measure: the screen's pictures stopped")
            buf += chunk
            if len(buf) == size:
                luma = buf[middle]
                pictures.append((times.next() or 0, sum(luma) > 125 * len(luma)))
                buf.clear()
    finally:
        over.set()
        if flasher:
            flasher.join()
        if proc:
            proc.kill()
            proc.wait()
            os.close(times.fd)
        if times_w is not None:
            os.close(times_w)
        if grab:
            grab.stop()
        if square:
            square.close()
    found = sorted(match_flips(flips, pictures))
    if len(found) < count * 2 // 3:
        raise VitaError(f"cast measure: the square was seen {len(found)} times of {count} in the "
                        "cast's picture. It has to be uncovered, on the screen that is cast")
    total = found[len(found) // 2] * 1000
    ms = round(max(0.0, total - 500 / fps), 1)
    kept = cast_kept_read().get("desktop_delay")
    cast_kept_write(desktop_delay={**(kept if isinstance(kept, dict) else {}), screen: ms})
    print(f"from a change on the screen to its grab: {total:.0f} ms (median of {len(found)}; "
          f"{found[len(found) // 10] * 1000:.0f} to {found[-1 - len(found) // 10] * 1000:.0f}), "
          f"of which the wait for the next picture {500 / fps:.0f}")
    print(f"kept for {screen}: the next casts add it to the delay shown on the Vita")


def cast_refresh_cycle(opts):
    """Pictures x264's intra-refresh takes to sweep across the screen, 0 for
    keyframes. Over Wi-Fi only: a lost picture there stopped the cast until
    the next keyframe, 258 ms, and now for 75. Over USB nothing is lost, and
    it costs 1 dB of quality. A quarter of a second cleans the picture
    soonest (docs/NOTES.md). ffmpeg's VAAPI encoder has no such mode."""
    if opts.get("refresh") is not None:     # the test scripts
        return opts["refresh"]
    if opts.get("link") != "wifi" or opts["encoder"] != "x264":
        return 0
    return max(2, round(opts["fps"] / 4))


def ffmpeg_takes_key_requests():
    """setpts takes a new expression while running (ffmpeg 6.1 and newer)."""
    try:
        out = subprocess.run(["ffmpeg", "-hide_banner", "-h", "filter=setpts"],
                             capture_output=True, text=True, timeout=10,
                             stdin=subprocess.DEVNULL).stdout
    except (OSError, subprocess.TimeoutExpired):
        return False
    return bool(re.search(r"^\s+expr\s+<string>\s+\S*T", out, re.M))


def on_wayland():
    """The desktop is a Wayland session. Over SSH, where XDG_SESSION_TYPE says
    tty, its socket tells, if something answers there: the file can outlive
    the session."""
    kind = os.environ.get("XDG_SESSION_TYPE")
    if kind in ("x11", "wayland"):
        return kind == "wayland"
    run = os.environ.get("XDG_RUNTIME_DIR") or f"/run/user/{os.getuid()}"
    for path in glob.glob(os.path.join(run, "wayland-[0-9]")):
        with socket.socket(socket.AF_UNIX) as s:
            try:
                s.connect(path)
                return True
            except OSError:
                pass
    return False


class WaylandGrab:
    """wayland_grab.py, started: the Wayland desktop's screen as raw I420
    pictures of CAST_W x CAST_H on .video, to be read by ffmpeg."""

    def __init__(self, fps, log=None):
        # .times: when each picture was grabbed (GRAB_TIME, for PcDelay). The
        # grabber doesn't wait if nobody reads it.
        path = os.path.join(os.path.dirname(os.path.abspath(__file__)), "wayland_grab.py")
        if not os.path.exists(path):
            raise VitaError(f"casting a Wayland screen needs {path}, which comes with vitactl.py")
        self.video, video_w = os.pipe()
        self.status, status_w = os.pipe()
        self.times, times_w = os.pipe()
        widen_pipe(self.video)
        self.lines = b""
        self.proc = subprocess.Popen(
            [sys.executable, path, str(fps), str(CAST_W), str(CAST_H), str(video_w),
             str(status_w), CAST_SCREEN_FILE, str(times_w)],
            stdin=subprocess.DEVNULL, stdout=log, stderr=log,
            pass_fds=(video_w, status_w, times_w))
        for fd in (video_w, status_w, times_w):
            os.close(fd)

    def read(self, timeout):
        """The next status line as [word, text], None without one yet."""
        while b"\n" not in self.lines:
            if not select.select([self.status], [], [], timeout)[0]:
                return None
            chunk = os.read(self.status, 4096)
            if not chunk:
                return ["error", "the screen's grabber ended"]
            self.lines += chunk
        line, _, self.lines = self.lines.partition(b"\n")
        return (line.decode(errors="replace").split(" ", 1) + [""])[:2]

    def wait_ready(self, stop=()):
        """Until the pictures come; None if stop was filled meanwhile."""
        while not stop:
            said = self.read(0.2)
            if not said:
                continue
            word, text = said
            if word == "error":
                raise VitaError(text)
            if word == "asking":
                print(SCREEN_ASKING, flush=True)
            elif word == "ready":
                print(f"{SCREEN_READY}{text}", flush=True)
                return text
        return None

    def why_ended(self):
        said = self.read(1)
        return said[1] if said else "the screen's grabber ended"

    def stop(self):
        self.proc.terminate()
        try:
            self.proc.wait(timeout=3)
        except subprocess.TimeoutExpired:
            self.proc.kill()
            self.proc.wait()
        for fd in (self.video, self.status, self.times):
            os.close(fd)


def cast_file_timing(wifi, sound=True, held_ms=0):
    """(how long the Vita holds back a file's sound, how long the picture
    waits here before it leaves), in ms. held_ms: rate_change_ms, which the
    sound waits for too. It depends on ffmpeg's version, told by
    libavfilter's (a build from git has no version number)."""
    try:
        out = subprocess.run(["ffmpeg", "-version"], capture_output=True, text=True,
                             timeout=10, stdin=subprocess.DEVNULL).stdout
    except (OSError, subprocess.TimeoutExpired):
        out = ""
    m = re.search(r"^libavfilter\s+(\d+)\.", out, re.M)
    old = m and int(m.group(1)) < LAVFILTER_7_0
    if old:         # its sound already leaves that much earlier, at any rate
        return CAST_AV_OFFSET_FILE_OLD_MS, 0
    delay = CAST_FILE_DELAY_MS if wifi and sound else 0
    return CAST_AV_OFFSET_FILE_MS + delay + held_ms, delay


def cast_ffmpeg_cmd(source, fps, bitrate, encoder, qp=24, audio_fd=None, key_requests=False,
                    screen_fd=None, refresh=0, delay_ms=0, times_fd=None):
    """ffmpeg reading source (test, a file, or an X11 area 'WxH+X+Y' / None for
    the whole screen) and writing Annex B H.264 with AUDs to stdout. x264 aims
    at bitrate; VAAPI uses constant QP (this PC's Intel driver offers no other
    rate control for H.264). With audio_fd, the sound (beeps for the test, the
    file's own) goes to that file descriptor as 48 kHz stereo s16le; a file
    without sound gets none. The screen's sound isn't made here: it takes a
    process of its own (cast_sound_cmd). With key_requests, keyframes can be
    asked for on its stdin (KeyframeAsker). screen_fd: where WaylandGrab
    writes the screen, read instead of X11's. refresh (x264 only): no regular
    keyframes, but a band of fresh picture that crosses the screen in that
    many pictures, over and over (cast_refresh_cycle). delay_ms: a file's
    picture (or the test's) leaves that much later than its sound
    (cast_file_timing), after as much black. times_fd (an X11 screen, with
    key_requests): when each picture was grabbed goes there, for PcDelay."""
    # Four threads for the filters: ffmpeg's own choice, one per core, takes
    # 10 ms longer a picture on 8 cores. Fewer (2 or 3) halve the PC's load
    # and gain 10 ms more, but the pictures leave less evenly and the Vita
    # skips more of them (19 to 54 in 25 s, against 0 to 9; 2026-12-12).
    cmd = ["ffmpeg", "-hide_banner", "-loglevel", "warning", "-filter_threads", "4"]
    if not key_requests:
        cmd += ["-nostdin"]
    else:
        # ffmpeg 9 reads its stdin once per stats period, 0.5 s by default: a
        # keyframe then came up to 520 ms after the request (2026-12-13).
        # ffmpeg 6.1 reads it every 100 ms whatever the period.
        cmd += ["-stats_period", "0.05"]
    if encoder == "vaapi":
        cmd += ["-vaapi_device", "/dev/dri/renderD128"]
    # Test and file sources are paced with the realtime filter (below), not
    # -re: -re catches up on ffmpeg's start-up with a burst of ~30 frames,
    # more than the Vita's 16-message queue holds.
    paced = source == "test" or bool(source and os.path.exists(source))
    if source == "test":
        cmd += ["-f", "lavfi", "-i", f"testsrc2=s={CAST_W}x{CAST_H}:r={fps}"]
    elif source and os.path.exists(source):
        cmd += decoder_threads(source) + ["-stream_loop", "-1", "-i", source]
    elif screen_fd is not None:
        # A short queue: the grabber keeps the latest picture when ffmpeg is
        # behind, so waiting here would only add lag.
        cmd += ["-thread_queue_size", "2", "-f", "rawvideo", "-pixel_format", "yuv420p",
                "-video_size", f"{CAST_W}x{CAST_H}", "-framerate", str(fps),
                # Not pipe:N: with such an input, ffmpeg no longer reads its
                # stdin, so it ignored the keyframe requests.
                "-i", f"/dev/fd/{screen_fd}"]
    else:
        display = os.environ.get("DISPLAY", ":0")
        cmd += ["-thread_queue_size", "64", "-f", "x11grab", "-framerate", str(fps),
                "-draw_mouse", "1"]
        if source:
            m = re.fullmatch(r"(\d+)x(\d+)\+(\d+)\+(\d+)", source)
            if not m:
                raise VitaError(f"cast: {source!r} is neither a file nor an area WxH+X+Y")
            w, h, x, y = m.groups()
            cmd += ["-video_size", f"{w}x{h}", "-i", f"{display}+{x},{y}"]
        else:
            cmd += ["-i", display]
        if times_fd is not None:
            # Global, and nothing else sees it: the filters number the
            # pictures again, from 0.
            cmd.insert(1, "-copyts")
    audio_in = None     # (input index, filter)
    if audio_fd is not None:
        if source == "test":
            # A 1 kHz beep at the start of every second.
            cmd += ["-f", "lavfi", "-i", f"sine=frequency=1000:beep_factor=4:sample_rate={CAST_RATE}"]
            audio_in = ("1:a:0", "arealtime")
        elif paced and has_audio_stream(source):
            audio_in = ("0:a:0", "arealtime")
    # The fps filter holds each picture until the next one (16 ms at 60
    # pictures/s, measured 2026-12-12), so only a file at another rate gets
    # it. The others come at the right rate already: numbering them is
    # enough, and keeps the timestamps even, which -force_key_frames needs
    # (below; the grab's own jitter would look like requests).
    if paced and source != "test" and not has_frame_rate(source, fps):
        pace = f"fps={fps}"
    else:
        pace = f"setpts=N/({fps}*TB)"
    # Before realtime, which then also waits for the black pictures.
    wait = f"tpad=start_duration={delay_ms / 1000:g}," if paced and delay_ms else ""
    vf = (wait + ("realtime," if paced else "") +
          f"{pace},scale={CAST_W}:{CAST_H}:force_original_aspect_ratio=decrease,"
          f"pad={CAST_W}:{CAST_H}:(ow-iw)/2:(oh-ih)/2,setsar=1")
    x264_params = "aud=1"
    if key_requests:
        vf += ",settb=1/90000,setpts@key=expr=PTS"
        x264_params += ":force-cfr=1"       # the rate control mustn't see the shifts
    if refresh:
        x264_params += ":intra-refresh=1"
    rate = ["-b:v", str(bitrate), "-maxrate", str(bitrate), "-bufsize", str(bitrate // 4)]
    if encoder == "vaapi":
        cmd += ["-vf", vf + ",format=nv12,hwupload", "-c:v", "h264_vaapi",
                "-profile:v", "main", "-level", "41", "-bf", "0", "-g", str(fps),
                "-async_depth", "1", "-rc_mode", "CQP", "-qp", str(qp),
                # Not -aud 1: this PC's driver writes the P-frame delimiters
                # 4 bits short (09 80), which hides every P slice from the
                # Vita's decoder. ffmpeg's own delimiters are right.
                "-bsf:v", "h264_metadata=aud=insert"]
    else:
        cmd += ["-vf", vf + ",format=yuv420p", "-c:v", "libx264", "-preset", "veryfast",
                "-tune", "zerolatency", "-profile:v", "main", "-level", "4.1", "-refs", "1",
                "-bf", "0", "-g", str(refresh or fps), "-x264-params", x264_params] + rate
    cmd = cmd[:cmd.index("-vf")] + ["-map", "0:v:0"] + cmd[cmd.index("-vf"):]
    if key_requests:
        shift = f"t-n/{fps}"    # ld(0): the shift of the last keyframe made here
        cmd += ["-fps_mode", "passthrough", "-enc_time_base", "1:90000", "-force_key_frames",
                f"expr:if(gt(abs({shift}-ld(0)),{KEY_SHIFT_S / 2}),st(0,{shift})+10,0)"]
        if encoder != "vaapi":
            cmd += ["-forced-idr", "1"]     # VAAPI makes them IDR by itself
    if times_fd is not None:
        cmd += ["-stats_enc_post", f"pipe:{times_fd}",
                "-stats_enc_post_fmt", "{n} {ptsi} {tbi}"]
    cmd += ["-flush_packets", "1", "-f", "h264", "pipe:1"]
    if audio_in:
        cmd += ["-map", audio_in[0], "-af", audio_in[1], "-ar", str(CAST_RATE),
                "-ac", str(CAST_CHANNELS), "-c:a", "pcm_s16le", "-flush_packets", "1",
                "-f", "s16le", f"pipe:{audio_fd}"]
    return cmd


def widen_pipe(fd):
    """Room for a whole access unit, so that ffmpeg writes it in one go."""
    try:
        fcntl.fcntl(fd, fcntl.F_SETPIPE_SZ, PIPE_BYTES)
    except (AttributeError, OSError):   # Python 3.9 and older, or a lower limit
        pass


def au_complete(size, quiet_s):
    """No byte came for quiet_s after these size bytes: is the access unit
    whole?"""
    return quiet_s >= (AU_STALL_S if size % PIPE_PAGE == 0 else AU_QUIET_S)


def cast_sound_cmd(also_local):
    """ffmpeg writing the screen's sound to stdout as 48 kHz stereo s16le:
    the PSVita sink's monitor, or with also_local the default output's, which
    keeps playing on the PC. Not in the picture's ffmpeg: that one holds the
    pictures back to keep their timestamps level with the sound's (80 to
    150 ms, measured 2026-12-12)."""
    return ["ffmpeg", "-hide_banner", "-loglevel", "warning", "-nostdin",
            "-f", "pulse", "-fragment_size", "1920",
            "-i", "@DEFAULT_MONITOR@" if also_local else f"{CAST_SINK}.monitor",
            "-ar", str(CAST_RATE), "-ac", str(CAST_CHANNELS), "-c:a", "pcm_s16le",
            "-flush_packets", "1", "-f", "s16le", "pipe:1"]


def pactl(*args):
    r = subprocess.run(["pactl", *args], capture_output=True, text=True, timeout=10)
    if r.returncode != 0:
        raise VitaError(f"pactl {' '.join(args)}: {r.stderr.strip() or r.returncode}")
    return r.stdout.strip()


def cast_sink_unload_stale():
    """Unloads PSVita sinks left by a cast that was killed."""
    for line in pactl("list", "short", "modules").splitlines():
        if f"sink_name={CAST_SINK}" in line:
            pactl("unload-module", line.split()[0])


CAST_TOUCH_PROP = "Coordinate Transformation Matrix"


def cast_pointer_ids():
    """X input ids of the Vita's absolute pointers, both on the Vita's
    screen: the touchscreen (plugin build 150+) and the absolute mouse
    ("SONY PSVita Mouse" in builds 156-158, "SONY PSVita" from 162). Not the
    relative mouse (162+, "SONY PSVita Mouse"): a matrix would scale its
    movement."""
    try:
        out = subprocess.run(["xinput", "list", "--long"], capture_output=True, text=True,
                             timeout=5).stdout
    except (OSError, subprocess.TimeoutExpired):
        return []
    ids = []
    for block in re.split(r"\n(?=\S|\s*[⎡⎜⎣↳])", out):
        first = block.splitlines()[0] if block else ""
        m = re.search(r"id=(\d+)", first)
        x_mode = re.search(r"Valuator 0:.*?Mode: (\w+)", block, re.S)  # X; scrolling is relative
        if (m and "PSVita" in first and "pointer" in first and x_mode
                and x_mode.group(1) == "absolute"):
            ids.append(m.group(1))
    return ids


def cast_touch_matrix(source):
    """The matrix that puts a touch on the Vita's picture onto the same spot
    of the PC's screen: the cast area, scaled to fit 960x544 with bars."""
    try:
        out = subprocess.run(["xrandr", "--current"], capture_output=True, text=True,
                             timeout=5).stdout
        m = re.search(r"current (\d+) x (\d+)", out)
        rw, rh = int(m.group(1)), int(m.group(2))
    except (OSError, subprocess.TimeoutExpired, AttributeError):
        return None
    m = re.fullmatch(r"(\d+)x(\d+)\+(\d+)\+(\d+)", source or "")
    w, h, x, y = (int(v) for v in m.groups()) if m else (rw, rh, 0, 0)
    scale = min(CAST_W / w, CAST_H / h)
    ox, oy = (CAST_W - w * scale) / 2, (CAST_H - h * scale) / 2
    return [CAST_W / (scale * rw), 0, (x - ox / scale) / rw,
            0, CAST_H / (scale * rh), (y - oy / scale) / rh,
            0, 0, 1]


def cast_touch_map(matrix):
    """Sets the matrix of the Vita's touchscreen and mouse (None: identity,
    the whole screen)."""
    matrix = matrix or [1, 0, 0, 0, 1, 0, 0, 0, 1]
    for dev in cast_pointer_ids():
        subprocess.run(["xinput", "set-prop", dev, CAST_TOUCH_PROP,
                        *(f"{v:.6f}" for v in matrix)], capture_output=True, timeout=5)


def cast_touch_map_new(matrix, before, stop, wait_s=10.0):
    """Over Wi-Fi the touchscreen and the mouse are made with the link: waits
    (in a thread) until X has both, besides those of before (the USB ones,
    with the cable in), then sets their matrix."""
    end = time.monotonic() + wait_s
    while not stop and time.monotonic() < end:
        new = [i for i in cast_pointer_ids() if i not in before]
        if len(new) >= 2:
            cast_touch_map(matrix)
            print(f"touchscreen and mouse: {', '.join(new)}", flush=True)
            return
        time.sleep(0.3)
    if not stop:
        print("touchscreen and mouse: not found", flush=True)


# ---- the gyro as a gamepad: a virtual DualShock 4 (GYRO = PAD) ----
#
# With GYRO = PAD in the map (app 2.0.0, plugin protocol 8), the app
# sends the Vita's motion, which the plugin passes on as vendor input
# report 9 (struct cast_hid_motion: 1/16 degree a second, 1/8192 g). The
# cast then makes a wired DualShock 4 (054c:05c4) through /dev/uhid, which
# hid-playstation, SDL and Steam know, gyro included, and feeds it the
# generic gamepad's report 3 plus the motion. The generic "SONY PSVita"
# gamepad is grabbed meanwhile, so games don't get every press twice.

UHID_PATH = "/dev/uhid"
UHID_EVENT_SIZE = 4 + 4372      # struct uhid_event: type, then the largest request
(UHID_DESTROY, UHID_START, UHID_STOP, UHID_OPEN, UHID_CLOSE, UHID_OUTPUT) = range(1, 7)
UHID_GET_REPORT, UHID_GET_REPORT_REPLY, UHID_CREATE2, UHID_INPUT2 = 9, 10, 11, 12
UHID_SET_REPORT, UHID_SET_REPORT_REPLY = 13, 14
BUS_USB = 3
EVIOCGRAB = 0x40044590
CAST_PROTOCOL_MOTION = 8
CAST_PROTOCOL_TOUCHPAD = 10
HID_GAMEPAD_ID, HID_MOTION_ID, HID_TOUCHPAD_ID = 3, 9, 10
HID_TOUCHPAD_SIZE = 12          # struct cast_hid_touchpad
PAD_TOUCHPAD_CLICK = 1 << 15    # the generic gamepad's spare bit
DS4_NAME = b"PS Vita (VitaSync) as DualShock 4"
# Locally administered, so it can't be a real controller's (hid-playstation
# refuses a MAC it already has).
DS4_MAC = bytes((0x02, 0x56, 0x53, 0x50, 0x56, 0x01))

# A wired DualShock 4's reports, with their real IDs and sizes: input 1
# (sticks, hat and 14 buttons, a counter, L2/R2, then 54 bytes: motion,
# status, touch), output 5, features 2 (calibration), 0x12 (pairing),
# 0xa3 (firmware). hid-playstation and SDL read the bytes, not the usages.
DS4_DESCRIPTOR = bytes((
    0x05, 0x01, 0x09, 0x05, 0xA1, 0x01,                 # Gamepad
    0x85, 0x01,
    0x09, 0x30, 0x09, 0x31, 0x09, 0x32, 0x09, 0x35,     # X Y Z Rz: the sticks
    0x15, 0x00, 0x26, 0xFF, 0x00, 0x75, 0x08, 0x95, 0x04, 0x81, 0x02,
    0x09, 0x39, 0x15, 0x00, 0x25, 0x07, 0x35, 0x00, 0x46, 0x3B, 0x01,
    0x65, 0x14, 0x75, 0x04, 0x95, 0x01, 0x81, 0x42,     # hat, 8 = none
    0x65, 0x00,
    0x05, 0x09, 0x19, 0x01, 0x29, 0x0E, 0x15, 0x00, 0x25, 0x01,
    0x75, 0x01, 0x95, 0x0E, 0x81, 0x02,                 # 14 buttons
    0x06, 0x00, 0xFF, 0x09, 0x20, 0x75, 0x06, 0x95, 0x01, 0x15, 0x00,
    0x25, 0x3F, 0x81, 0x02,                             # report counter
    0x05, 0x01, 0x09, 0x33, 0x09, 0x34, 0x15, 0x00, 0x26, 0xFF, 0x00,
    0x75, 0x08, 0x95, 0x02, 0x81, 0x02,                 # Rx Ry: L2 R2
    0x06, 0x00, 0xFF, 0x09, 0x21, 0x95, 0x36, 0x81, 0x02,  # 54 bytes
    0x85, 0x05, 0x09, 0x22, 0x95, 0x1F, 0x91, 0x02,     # output 5: 31 bytes
    0x85, 0x02, 0x09, 0x24, 0x95, 0x24, 0xB1, 0x02,     # feature 2: 36
    0x85, 0x12, 0x09, 0x25, 0x95, 0x0F, 0xB1, 0x02,     # feature 0x12: 15
    0x85, 0xA3, 0x09, 0x26, 0x95, 0x30, 0xB1, 0x02,     # feature 0xa3: 48
    0xC0,
))


def ds4_feature(rnum):
    """A feature report's bytes, report ID first, or None."""
    if rnum == 0x02:
        # Gyro: bias 0, +-8640 at +-540 degrees/s, so a unit is 1/16
        # degree/s; accel: +-8192 at +-1 g. The Vita's report 9 units.
        return struct.pack("<B3h6h2h6h2x", 0x02, 0, 0, 0,
                           8640, -8640, 8640, -8640, 8640, -8640, 540, 540,
                           8192, -8192, 8192, -8192, 8192, -8192)
    if rnum == 0x12:
        return bytes((0x12,)) + DS4_MAC[::-1] + bytes(9)
    if rnum == 0xA3:
        r = bytearray(49)
        r[0] = 0xA3
        r[1:12] = b"Dec 11 2026"
        struct.pack_into("<H", r, 35, 0x0100)           # hardware
        struct.pack_into("<H", r, 41, 0x0100)           # firmware
        return bytes(r)
    return None


# The generic gamepad's buttons (bit = Linux code - BTN_SOUTH) on the
# DualShock 4: (report byte, bit).
DS4_BUTTONS = {
    0: (5, 5), 1: (5, 6), 3: (5, 7), 4: (5, 4),         # SOUTH EAST NORTH WEST: X O /\ []
    6: (6, 0), 7: (6, 1), 8: (6, 2), 9: (6, 3),         # TL TR TL2 TR2: L1 R1 L2 R2
    10: (6, 4), 11: (6, 5), 13: (6, 6), 14: (6, 7),     # SELECT START THUMBL THUMBR
    12: (7, 0),                                         # MODE: PS
}


class Ds4Touch:
    """The Vita's report 10 (fingers on one panel, already in touchpad
    units) as the DS4's two touch points. A finger keeps its point and its
    tracking ID while it stays down: hid-playstation gives each point its
    own multitouch slot, so a finger moving to the other point would look
    like the first one jumping. Each new finger gets the next ID (7 bits),
    as on a real DS4."""

    def __init__(self):
        self.slots = [None, None]   # (Vita finger ID, tracking ID, x, y) or None
        self.next_id = 0
        self.packets = 0            # byte 34: counts the touch changes

    @property
    def points(self):
        """[(point, tracking ID, x, y)] of the points down."""
        return [(i, s[1], s[2], s[3]) for i, s in enumerate(self.slots) if s]

    def update(self, data):
        """Takes a report 10; False if nothing changed."""
        count = min(data[1], 2)
        fingers = {}
        for i in range(count):
            vid, x, y = struct.unpack_from("<BHH", data, 2 + 5 * i)
            fingers[vid] = (min(x, 1919), min(y, 942))
        slots = [s if s and s[0] in fingers else None for s in self.slots]
        for i, s in enumerate(slots):
            if s:
                slots[i] = (s[0], s[1]) + fingers.pop(s[0])
        for vid, (x, y) in fingers.items():     # new fingers: a free point each
            i = slots.index(None)
            slots[i] = (vid, self.next_id, x, y)
            self.next_id = (self.next_id + 1) & 0x7F
        if slots == self.slots:
            return False
        self.slots = slots
        self.packets = (self.packets + 1) & 0xFF
        return True

    def clear(self):
        """The Vita went away: no finger."""
        if self.slots == [None, None]:
            return False
        self.slots = [None, None]
        self.packets = (self.packets + 1) & 0xFF
        return True


def ds4_report(pad, motion, counter, ts=None, touch=None):
    """DS4 input report 1 (64 bytes) from the Vita's report 3 (pad),
    report 9 (motion), either None until it came, and its touchpad (a
    Ds4Touch, or None). ts: the DS4 timestamp (5.33 us units) for a report
    without a new sample: then the gyro reads 0 and the acceleration is the
    last one."""
    r = bytearray(64)
    r[0] = 0x01
    r[1:5] = pad[4:8] if pad else b"\x80\x80\x80\x80"
    r[5] = (pad[3] & 0x0F) if pad else 8
    buttons = struct.unpack_from("<H", pad, 1)[0] if pad else 0
    for bit, (i, b) in DS4_BUTTONS.items():
        if buttons & (1 << bit):
            r[i] |= 1 << b
    r[7] |= (counter & 0x3F) << 2
    r[8] = 255 if buttons & (1 << 8) else 0             # L2, R2: all or nothing
    r[9] = 255 if buttons & (1 << 9) else 0
    if motion:
        us, gx, gy, gz, ax, ay, az = struct.unpack_from("<I6h", motion, 1)
        if ts is not None:
            gx = gy = gz = 0
        else:
            ts = ds4_ts(us)
        # The Vita's axes: x right, y up the screen, z out of it. The DS4's:
        # x right, y out of its face (+1 g lying flat), z towards the
        # player. So its y is our z, and its z our -y, as SDL does for the
        # Steam Deck; unchanged, Steam showed turning as rolling and back
        # (2026-12-12). At most 32767 either way (the app clamps).
        # Byte 12, between the timestamp and the gyro, is the temperature.
        struct.pack_into("<Hx6h", r, 10, ts, gx, gz, -gy, ax, az, -ay)
    elif ts is not None:
        struct.pack_into("<H", r, 10, ts)
    if buttons & PAD_TOUCHPAD_CLICK:
        r[7] |= 0x02                                    # the touchpad's click
    r[30] = 0x1B                                        # on the cable, battery full
    r[33] = 1                                           # one touch report:
    r[34] = touch.packets if touch else 0
    r[35] = r[39] = 0x80                                # bit 7: no finger
    for i, tid, x, y in (touch.points if touch else ()):
        # Then 12 bits of X and 12 of Y, little-endian.
        struct.pack_into("<BBBB", r, 35 + 4 * i, tid & 0x7F, x & 0xFF,
                         (x >> 8) | ((y & 0x0F) << 4), y >> 4)
    return bytes(r)


def ds4_ts(us):
    """A DS4 timestamp (5.33 us units, 16 bits) from microseconds."""
    return (us * 3 // 16) & 0xFFFF


# Motion older than this: the app stopped sending it (its keyboard is up),
# so button changes go out at once instead of with the next sample.
DS4_MOTION_STALE_S = 0.05


def vita_pad_phys_ok(dev, phys):
    """Is the input device at sysfs dev the wanted Vita: the Wi-Fi cast's
    (phys CAST_HID_PHYS), or with phys None the USB one?"""
    p = read_sysfs(dev + "/phys")
    return p.startswith(phys) if phys else not p.startswith(CAST_HID_PHYS)


def find_vita_pad_event(phys=None):
    """The generic SONY PSVita gamepad's /dev/input/event*, or None: the
    USB one, or with phys CAST_HID_PHYS the Wi-Fi cast's."""
    for js in sorted(glob.glob("/sys/class/input/js*")):
        dev = os.path.realpath(js + "/device")
        if read_sysfs(dev + "/name") != "SONY PSVita" or "054C:1337" not in dev.upper():
            continue
        if not vita_pad_phys_ok(dev, phys):
            continue
        for ev in sorted(glob.glob(dev + "/event*")):
            return "/dev/input/" + os.path.basename(ev)
    return None


class VirtualDS4:
    """A DualShock 4 on /dev/uhid, fed from the Vita's hidraw in a thread;
    over Wi-Fi, from source (a socket of CastHid's, the same reports), and
    the generic gamepad grabbed is the one of that phys."""

    def __init__(self, source=None, phys=None):
        self.uhid = self.hid = self.grab = None
        self.source, self.phys = source, phys
        self.source_used = False
        self.thread = None
        self.stopping = False
        self.reports = 0
        self.motions = 0
        self.touches = 0        # touchpad changes from the Vita
        self.asked = set()      # (event, report number): logged once each

    def _write(self, etype, payload):
        ev = bytearray(UHID_EVENT_SIZE)
        struct.pack_into("<I", ev, 0, etype)
        ev[4:4 + len(payload)] = payload
        os.write(self.uhid, ev)

    def start(self):
        try:
            self.uhid = os.open(UHID_PATH, os.O_RDWR | os.O_CLOEXEC)
        except PermissionError:
            raise VitaError(f"GYRO = PAD: no permission on {UHID_PATH}; {UDEV_HINT} "
                            "(the rule gives /dev/uhid to the logged-in user)")
        except FileNotFoundError:
            raise VitaError(f"GYRO = PAD: no {UHID_PATH} (modprobe uhid)")
        create = bytearray(4372)
        create[0:len(DS4_NAME)] = DS4_NAME
        phys = b"vitasync/ds4"
        create[128:128 + len(phys)] = phys
        uniq = ":".join(f"{b:02x}" for b in DS4_MAC).encode()
        create[192:192 + len(uniq)] = uniq
        struct.pack_into("<HHIIII", create, 256, len(DS4_DESCRIPTOR), BUS_USB,
                         0x054C, 0x05C4, 0x0100, 0)
        create[276:276 + len(DS4_DESCRIPTOR)] = DS4_DESCRIPTOR
        try:
            self._write(UHID_CREATE2, create)
        except OSError:
            os.close(self.uhid)
            self.uhid = None
            raise
        self.stopping = False
        self.thread = threading.Thread(target=self._run, name="ds4", daemon=True)
        self.thread.start()

    def _grab(self):
        path = find_vita_pad_event(self.phys)
        if not path:
            return
        fd = None
        try:
            fd = os.open(path, os.O_RDONLY | os.O_CLOEXEC)
            fcntl.ioctl(fd, EVIOCGRAB, 1)
            self.grab = fd
            print(f"virtual DS4: {path} (the generic gamepad) grabbed", flush=True)
        except OSError as e:
            print(f"virtual DS4: can't grab {path}: {e.strerror}", flush=True)
            if fd is not None:
                os.close(fd)

    def _close_vita(self):
        for name in ("hid", "grab"):
            fd = getattr(self, name)
            if fd is not None:
                try:
                    os.close(fd)        # closing ends the grab
                except OSError:
                    pass
                setattr(self, name, None)

    def _note(self, what, rnum, text):
        if (what, rnum) not in self.asked:
            self.asked.add((what, rnum))
            print(f"virtual DS4: {text}", flush=True)

    def _uhid_event(self):
        ev = os.read(self.uhid, UHID_EVENT_SIZE)
        etype = struct.unpack_from("<I", ev)[0]
        if etype == UHID_GET_REPORT:
            rid, rnum, rtype = struct.unpack_from("<IBB", ev, 4)
            data = ds4_feature(rnum) if rtype == 0 else None
            self._note("get", (rnum, rtype), f"report 0x{rnum:02x} (type {rtype}) asked: "
                       + (f"{len(data)} bytes" if data else "refused"))
            reply = struct.pack("<IHH", rid, 0 if data else errno.EIO, len(data or b""))
            self._write(UHID_GET_REPORT_REPLY, reply + (data or b""))
        elif etype == UHID_SET_REPORT:
            rid, rnum, rtype, size = struct.unpack_from("<IBBH", ev, 4)
            self._note("set", (rnum, rtype), f"report 0x{rnum:02x} (type {rtype}) set: "
                       + ev[12:12 + min(size, 16)].hex())
            self._write(UHID_SET_REPORT_REPLY, struct.pack("<IH", rid, 0))
        elif etype == UHID_OUTPUT:
            size, rtype = struct.unpack_from("<HB", ev, 4 + 4096)
            self._note("out", ev[4], f"output report 0x{ev[4]:02x}, {size} bytes: "
                       + ev[4:4 + min(size, 12)].hex())
        # START, OPEN, CLOSE: nothing to do.

    def _run(self):
        # Every report gets a new timestamp, as from a real controller: games
        # integrate the gyro over it. While motion comes (a sample every 8 ms),
        # a report goes out with each new sample, and a button change waits
        # for it; without motion, a button change goes out at once, its
        # timestamp moved on by the time elapsed.
        pad = motion = None
        touch = Ds4Touch()
        motion_at = sent_at = 0.0
        ts_out = 0
        counter = 0
        next_try = 0
        while not self.stopping:
            now = time.monotonic()
            if self.source is not None:
                # Over Wi-Fi: the source once; the gamepad to grab may
                # appear a moment after the cast's device.
                if self.hid is None and not self.source_used:
                    self.hid, self.source_used = self.source, True
                if self.grab is None and self.hid is not None and now >= next_try:
                    next_try = now + 1
                    self._grab()
            elif self.hid is None and now >= next_try:
                next_try = now + 1
                dev = find_hidraw()
                if dev:
                    try:
                        self.hid = os.open(dev, os.O_RDONLY | os.O_CLOEXEC)
                        self._grab()
                    except OSError:
                        self._close_vita()
            fds = [self.uhid] + ([self.hid] if self.hid is not None else [])
            try:
                ready, _, _ = select.select(fds, [], [], 0.25)
            except OSError:
                break
            try:
                if self.uhid in ready:
                    self._uhid_event()
                if self.hid is not None and self.hid in ready:
                    try:
                        data = os.read(self.hid, 64)
                    except OSError:
                        data = b""
                    if not data:                    # the Vita went away
                        self._close_vita()
                        pad = motion = None
                        if touch.clear():           # the fingers lifted
                            counter += 1
                            sent_at = time.monotonic()
                            self._write(UHID_INPUT2, struct.pack("<H", 64) +
                                        ds4_report(None, None, counter, ts_out, touch))
                            self.reports += 1
                        continue
                    now = time.monotonic()
                    if ((data[0] == HID_GAMEPAD_ID and len(data) >= 8) or
                            (data[0] == HID_TOUCHPAD_ID and len(data) >= HID_TOUCHPAD_SIZE)):
                        if data[0] == HID_GAMEPAD_ID:
                            if data[:8] == pad:
                                continue
                            pad = bytes(data[:8])
                        else:
                            if not touch.update(data):
                                continue
                            self.touches += 1
                        if motion and now - motion_at < DS4_MOTION_STALE_S:
                            continue            # goes with the next sample
                        ts_out = (ts_out + max(1, ds4_ts(int((now - sent_at) * 1e6)))) & 0xFFFF
                        report = ds4_report(pad, motion, counter + 1, ts_out, touch)
                    elif data[0] == HID_MOTION_ID and len(data) >= 17:
                        if motion and data[1:5] == motion[1:5]:
                            continue            # the same sample again
                        motion = bytes(data[:17])
                        motion_at = now
                        self.motions += 1
                        ts_out = ds4_ts(struct.unpack_from("<I", motion, 1)[0])
                        report = ds4_report(pad, motion, counter + 1, touch=touch)
                    else:
                        continue
                    counter += 1
                    sent_at = now
                    self._write(UHID_INPUT2, struct.pack("<H", 64) + report)
                    self.reports += 1
            except OSError as e:
                if self.stopping:
                    break
                print(f"virtual DS4: {e}", flush=True)
                time.sleep(0.25)

    def stop(self):
        self.stopping = True
        if self.thread:
            self.thread.join(timeout=2)
            self.thread = None
        self._close_vita()
        if self.uhid is not None:
            try:
                self._write(UHID_DESTROY, b"")
            except OSError:
                pass
            os.close(self.uhid)
            self.uhid = None


# ---- the Vita's controls on the PC when casting over Wi-Fi (CastHid) ----
#
# Over USB the plugin makes the app's struct vsc_input into HID reports for
# its own interface (input_send_changes, src/VitaSync/src/cast.c). Over
# Wi-Fi the app sends that struct in INPUT datagrams, and this does the
# plugin's part on a /dev/uhid device with the plugin's report descriptor:
# the PC gets the same "SONY PSVita" gamepad, touchscreen, mice and
# keyboard. On the virtual bus, so find_hidraw() (USB only) never takes it
# for the Vita.

CAST_HID_DESCRIPTOR = bytes.fromhex(
    "0600ff0901a10185010902150026ff007508953f810285020903150026ff0075"
    "08953f910285090904150026ff00750895108102850a0905150026ff00750895"
    "0b8102c005010905a101850305091901290f150025017501950f810295018103"
    "05010939150025073500463b0165147504950181426500810309300931093309"
    "34150026ff00350046ff00750895048102c0050d0904a1018504094215002501"
    "75019501810295078103050109301500267f073500467f077510950181020931"
    "263f04463f048102c005010901a10185050901a1000509190129031500250175"
    "019503810295058103050109301500267f073500467f07751095018102093126"
    "3f04463f04810209381581257f35004500750895018106c0c005010902a10185"
    "070901a100050919012903150025013500450075019503810295058103050109"
    "3009311581257f750895028106093816018026ff7f751095018106050c0a3802"
    "8106c0850805010948150025013501457875089501b10235004500c005010906"
    "a1018506050719e029e715002501350045007501950881027508950181031900"
    "2aff00150026ff00750895068100c0"
)
CAST_HID_PHYS = "vitasync/wifi"
BUS_VIRTUAL = 6
HID_TOUCH_ID, HID_MOUSE_ID, HID_KEYBOARD_ID, HID_RELMOUSE_ID, HID_WHEEL_RES_ID = 4, 5, 6, 7, 8
VSC_INPUT_S = struct.Struct("<8s6s7s9s5shhx")  # pad, touch, mouse, keyboard, rel, wheel/pan_fine
HID_PAD_S = struct.Struct("<BHBBBBB")
HID_RELMOUSE_S = struct.Struct("<BBbbhh")        # struct cast_hid_relmouse_report
HID_REL_CAP = 2000              # the plugin's REL_CAP, WHEEL_UNITS, WHEEL_CAP
HID_WHEEL_UNITS = 120
HID_WHEEL_CAP = 20 * HID_WHEEL_UNITS
HID_NUDGE_S = 3.0               # the plugin's NUDGE_US: the pointer shown again
HID_PAD_NEUTRAL = HID_PAD_S.pack(HID_GAMEPAD_ID, 0, 8, 128, 128, 128, 128)


def _clamp(v, lo, hi):
    return lo if v < lo else hi if v > hi else v


def _tdiv(a, b):
    """a / b rounded towards 0, as C does."""
    return abs(a) // b if a >= 0 else -(abs(a) // b)


class CastHidState:
    """The plugin's rules for its HID reports (cast.c), without the device:
    feed(INPUT) and release() give the reports to write. A report goes when
    it differs from the last one sent; the relative mouse's movement comes
    as running totals, so a lost INPUT loses none, and goes out in as many
    reports as it needs."""

    def __init__(self):
        # What the PC has: zeroes but the IDs, so an untouched touchscreen,
        # mouse or keyboard sends nothing, and the gamepad's first report
        # (centred sticks) always goes.
        self.sent = {HID_GAMEPAD_ID: bytes(8), HID_KEYBOARD_ID: bytes([HID_KEYBOARD_ID]) + bytes(8),
                     HID_MOUSE_ID: bytes([HID_MOUSE_ID]) + bytes(6),
                     HID_TOUCH_ID: bytes([HID_TOUCH_ID]) + bytes(5)}
        self.rel = [0, 0, 0, 0]         # x, y, wheel and pan (1/120 notch) not sent yet
        self.rel_buttons = self.rel_sent_buttons = 0
        self.totals = (0, 0, 0, 0)      # the app's, at the last INPUT; None: take the next
        self.tp_sent = None
        self.wheel_fine = False         # the PC set the resolution multiplier

    def feed(self, inp):
        pad, touch, mouse, kbd, rel, _, _ = VSC_INPUT_S.unpack_from(inp["vsc_input"])
        want = {HID_GAMEPAD_ID: bytes([HID_GAMEPAD_ID]) + pad[1:],
                HID_KEYBOARD_ID: bytes([HID_KEYBOARD_ID]) + kbd[1:],
                HID_MOUSE_ID: bytes([HID_MOUSE_ID]) + mouse[1:],
                HID_TOUCH_ID: bytes([HID_TOUCH_ID]) + touch[1:]}
        if not mouse[1] and not self.sent[HID_MOUSE_ID][1]:
            # The absolute pointer is there for the long press: where it was
            # last (the middle at first) isn't a move, or each cast would
            # take the PC's cursor there.
            want[HID_MOUSE_ID] = self.sent[HID_MOUSE_ID]
        self.rel_buttons = rel[1]
        totals = (inp["rel_x"], inp["rel_y"], inp["wheel"], inp["pan"])
        if self.totals is not None:
            for i, cap in enumerate((HID_REL_CAP, HID_REL_CAP, HID_WHEEL_CAP, HID_WHEEL_CAP)):
                d = ((totals[i] - self.totals[i] + (1 << 31)) & 0xFFFFFFFF) - (1 << 31)
                if -cap < self.rel[i] < cap:
                    self.rel[i] += d
        self.totals = totals
        out = self._changes(want)
        if inp["flags"] & NET_IN_MOTION:
            out.append(bytes([HID_MOTION_ID]) + inp["motion"][1:])
        tp = self._touchpad(inp["touchpad"] if inp["flags"] & NET_IN_TOUCHPAD else None)
        if tp:
            out.append(tp)
        return out

    def release(self):
        """Everything let go (no INPUT for NET_INPUT_GONE_S). The touch and
        the mouse keep where they are: a release at 0,0 would move the PC's
        pointer to the corner. The next INPUT's totals are a new start."""
        t, m = self.sent[HID_TOUCH_ID], self.sent[HID_MOUSE_ID]
        want = {HID_GAMEPAD_ID: HID_PAD_NEUTRAL,
                HID_KEYBOARD_ID: bytes([HID_KEYBOARD_ID]) + bytes(8),
                HID_MOUSE_ID: bytes([HID_MOUSE_ID, 0]) + m[2:6] + bytes(1),
                HID_TOUCH_ID: bytes([HID_TOUCH_ID, 0]) + t[2:6]}
        self.rel = [0, 0, 0, 0]
        self.rel_buttons = 0
        self.totals = None
        out = self._changes(want)
        tp = self._touchpad(None)
        if tp:
            out.append(tp)
        return out

    def nudge(self):
        """A move right and back: X shows the pointer again after the
        devices came (the plugin's nudge)."""
        b = self.rel_sent_buttons
        return [HID_RELMOUSE_S.pack(HID_RELMOUSE_ID, b, 1, 0, 0, 0),
                HID_RELMOUSE_S.pack(HID_RELMOUSE_ID, b, -1, 0, 0, 0)]

    def _changes(self, want):
        out = []
        for rid in (HID_GAMEPAD_ID, HID_KEYBOARD_ID, HID_MOUSE_ID, HID_TOUCH_ID):
            if want[rid] != self.sent[rid]:
                out.append(want[rid])
                self.sent[rid] = want[rid]
        for _ in range(64):
            r = self._rel_report()
            if r is None:
                break
            out.append(r)
        return out

    def _rel_report(self):
        fine = self.wheel_fine
        per = 1 if fine else HID_WHEEL_UNITS
        x = _clamp(self.rel[0], -127, 127)
        y = _clamp(self.rel[1], -127, 127)
        w = _clamp(self.rel[2] if fine else _tdiv(self.rel[2], HID_WHEEL_UNITS), -32767, 32767)
        p = _clamp(self.rel[3] if fine else _tdiv(self.rel[3], HID_WHEEL_UNITS), -32767, 32767)
        if self.rel_buttons == self.rel_sent_buttons and not (x or y or w or p):
            return None
        self.rel[0] -= x
        self.rel[1] -= y
        self.rel[2] -= w * per
        self.rel[3] -= p * per
        self.rel_sent_buttons = self.rel_buttons
        return HID_RELMOUSE_S.pack(HID_RELMOUSE_ID, self.rel_buttons, x, y, w, p)

    def _touchpad(self, raw):
        """The touchpad's report when it differs from what the PC has (None:
        the fingers lifted)."""
        if raw is None:
            t = bytes([HID_TOUCHPAD_ID]) + bytes(HID_TOUCHPAD_SIZE - 1)
        else:
            count = min(raw[1], 2)
            t = bytes([HID_TOUCHPAD_ID, count]) + raw[2:2 + 5 * count] + bytes(5 * (2 - count))
        if t == self.tp_sent:
            return None
        self.tp_sent = t
        return t


class CastHid:
    """The Vita's HID devices on /dev/uhid for a cast over Wi-Fi, fed with
    the app's INPUTs (CastHidState's rules). Its owner calls handle_event()
    when fileno() is readable (the kernel's GET and SET_REPORT for the
    wheel's resolution multiplier wait for the answer) and poll() now and
    then. ds4_source() gives the virtual DS4 the gamepad, motion and
    touchpad reports, as it reads them from the Vita's hidraw over USB."""

    def __init__(self):
        self.state = CastHidState()
        self.reports = 0
        self.nudge_at = None
        self.ds4 = None
        self.asked = set()
        try:
            self.uhid = os.open(UHID_PATH, os.O_RDWR | os.O_CLOEXEC)
        except PermissionError:
            raise VitaError(f"no permission on {UHID_PATH}; {UDEV_HINT} (the rule gives "
                            "/dev/uhid to the logged-in user)")
        except FileNotFoundError:
            raise VitaError(f"no {UHID_PATH} (modprobe uhid)")
        create = bytearray(4372)
        name, phys = b"SONY PSVita", CAST_HID_PHYS.encode()
        create[0:len(name)] = name
        create[128:128 + len(phys)] = phys
        struct.pack_into("<HHIIII", create, 256, len(CAST_HID_DESCRIPTOR), BUS_VIRTUAL,
                         0x054C, 0x1337, 0x0100, 0)
        create[276:276 + len(CAST_HID_DESCRIPTOR)] = CAST_HID_DESCRIPTOR
        try:
            self._write(UHID_CREATE2, create)
        except OSError:
            os.close(self.uhid)
            raise

    def fileno(self):
        return self.uhid

    def _write(self, etype, payload):
        ev = bytearray(UHID_EVENT_SIZE)
        struct.pack_into("<I", ev, 0, etype)
        ev[4:4 + len(payload)] = payload
        os.write(self.uhid, ev)

    def _input(self, reports):
        for r in reports:
            self._write(UHID_INPUT2, struct.pack("<H", len(r)) + r)
            self.reports += 1
            if self.ds4 is not None and r[0] in (HID_GAMEPAD_ID, HID_MOTION_ID, HID_TOUCHPAD_ID):
                try:
                    self.ds4.send(r)
                except BlockingIOError:
                    pass                # the DS4 is behind: it gets the next one
                except OSError:
                    self.ds4.close()
                    self.ds4 = None

    def feed(self, inp):
        self._input(self.state.feed(inp))

    def release(self):
        self._input(self.state.release())

    def poll(self, now):
        if self.nudge_at is not None and now >= self.nudge_at:
            self.nudge_at = None
            self._input(self.state.nudge())

    def handle_event(self):
        ev = os.read(self.uhid, UHID_EVENT_SIZE)
        etype = struct.unpack_from("<I", ev)[0]
        if etype == UHID_GET_REPORT:
            rid, rnum, rtype = struct.unpack_from("<IBB", ev, 4)
            data = bytes([HID_WHEEL_RES_ID, int(self.state.wheel_fine)]) \
                if rnum == HID_WHEEL_RES_ID and rtype == 0 else None
            self._write(UHID_GET_REPORT_REPLY, struct.pack(
                "<IHH", rid, 0 if data else errno.EIO, len(data or b"")) + (data or b""))
        elif etype == UHID_SET_REPORT:
            rid, rnum, rtype, size = struct.unpack_from("<IBBH", ev, 4)
            data = ev[12:12 + size]
            if rnum == HID_WHEEL_RES_ID and rtype == 0 and data:
                value = data[1] if len(data) >= 2 and data[0] == HID_WHEEL_RES_ID else data[0]
                on = bool(value & 1)
                if on and not self.state.wheel_fine:
                    self.nudge_at = time.monotonic() + HID_NUDGE_S
                self.state.wheel_fine = on
                if ("wheel", on) not in self.asked:
                    self.asked.add(("wheel", on))
                    print(f"controls: the wheel in 1/120 notch {'on' if on else 'off'}",
                          flush=True)
            self._write(UHID_SET_REPORT_REPLY, struct.pack("<IH", rid, 0))
        # START, STOP, OPEN, CLOSE, OUTPUT: nothing to do.

    def ds4_source(self):
        """A new socket for a virtual DS4 (the one before is closed)."""
        if self.ds4 is not None:
            self.ds4.close()
        mine, theirs = socket.socketpair(socket.AF_UNIX, socket.SOCK_SEQPACKET)
        mine.setblocking(False)
        self.ds4 = mine
        return theirs.detach()

    def close(self):
        if self.ds4 is not None:
            self.ds4.close()
            self.ds4 = None
        try:
            self._write(UHID_DESTROY, b"")
        except OSError:
            pass
        os.close(self.uhid)


def map_touchpad_note(m, protocol=None):
    """Why the map's TOUCHPAD does nothing, or None. protocol: the
    plugin's, when known."""
    i = MAP_SOURCES.index(MAP_TOUCHPAD)
    if len(m["entries"]) <= i or m["entries"][i][0] == T_NONE:
        return None
    if m["entries"][MAP_SOURCES.index(MAP_GYRO)][0] != T_ON:
        return ("TOUCHPAD does nothing without GYRO = PAD (the virtual DualShock 4); "
                "the panel keeps its usual role")
    if protocol is not None and protocol < CAST_PROTOCOL_TOUCHPAD:
        return (f"TOUCHPAD needs the plugin of cast protocol {CAST_PROTOCOL_TOUCHPAD} "
                f"(this one speaks {protocol}): the DS4 has no touchpad, and the panel "
                "keeps its usual role")
    return None


class Ds4Sync:
    """Keeps the virtual DS4 in step with the cast's map. source: over
    Wi-Fi, the link's ds4_source (a new socket for each DS4); None over USB
    (the Vita's hidraw)."""

    def __init__(self, source=None):
        self.source = source
        self.ds4 = None
        self.error = None       # why GYRO = PAD has no DS4 (status shows it)
        self.note = None        # why TOUCHPAD does nothing

    def sync(self, m, protocol):
        want = m["entries"][MAP_SOURCES.index(MAP_GYRO)][0] == T_ON
        self.error = None
        self.note = map_touchpad_note(m, protocol)
        if self.note:
            print(self.note, flush=True)
        if want and (protocol or 0) < CAST_PROTOCOL_MOTION:
            self.error = (f"GYRO = PAD needs the plugin of cast protocol "
                          f"{CAST_PROTOCOL_MOTION} (2.0.0; this one speaks {protocol})")
            print(self.error, flush=True)
            want = False
        if want and not self.ds4:
            fd = None
            try:
                if self.source:
                    fd = self.source()
                ds4 = VirtualDS4(fd, CAST_HID_PHYS) if self.source else VirtualDS4()
                ds4.start()
            except (VitaError, OSError) as e:
                if fd is not None:
                    os.close(fd)
                self.error = str(e)
                print(e, flush=True)
                return
            self.ds4 = ds4
            print("virtual DS4: on", flush=True)
        elif not want and self.ds4:
            self.stop()

    def stop(self):
        if self.ds4:
            self.ds4.stop()
            self.ds4 = None
            print("virtual DS4: off", flush=True)

    def state(self):
        if not self.ds4:
            return {"error": self.error} if self.error else None
        return {"reports": self.ds4.reports, "motions": self.ds4.motions,
                "touches": self.ds4.touches, "touchpad_note": self.note,
                "grabbed": self.ds4.grab is not None}


class KeyframeAsker:
    """Asks the running ffmpeg for a keyframe when the app waits for one: its
    count of skipped access units grew. Without it the picture would stay
    frozen until the next keyframe, up to a second later. With refresh, the
    app goes on after a loss: it's only asked for when a session has to
    start, or when the decoder fails."""

    RETRY_S = 0.3       # no keyframe by then: asked again
    # Once the keyframe asked for is out, the app has to get it and report
    # before its count stops growing.
    SETTLE_S = 0.2

    def __init__(self, fd):
        self.fd = fd            # ffmpeg's stdin; None: it can't be asked
        self.supported = fd is not None
        self.dropped = self.errors = None       # the app's counts at the last poll
        self.needed_at = None   # when the app was first seen waiting
        self.asked_at = None
        self.settled_at = 0.0
        self.shift = 0
        self.asked, self.last_ms, self.max_ms = 0, None, 0

    def poll(self, dropped, now, waits=True, errors=0):
        """waits: a skipped access unit means that the app waits for a
        keyframe. errors: its decode errors, which do too."""
        # A lower count is a new instance of the app, counting from 0.
        grew = waits and self.dropped is not None and dropped != self.dropped and dropped > 0
        grew = grew or (self.errors is not None and errors != self.errors and errors > 0)
        self.dropped, self.errors = dropped, errors
        if self.fd is None or now < self.settled_at:
            return
        if grew and self.needed_at is None:
            self.needed_at = now
        if self.needed_at is None or (self.asked_at is not None
                                      and now - self.asked_at < self.RETRY_S):
            return
        self.shift = (self.shift + 1) % KEY_SHIFTS
        try:
            os.write(self.fd, f"csetpts@key -1 expr PTS+{self.shift * KEY_SHIFT_S}/TB\n".encode())
        except OSError as e:
            print(f"keyframe requests: off ({e})", flush=True)
            self.fd = None
            return
        if self.asked_at is None:
            self.asked += 1
        self.asked_at = now

    def keyframe(self, now):
        """A keyframe went out."""
        if self.needed_at is None:
            return
        self.last_ms = round((now - self.needed_at) * 1000)
        self.max_ms = max(self.max_ms, self.last_ms)
        self.needed_at = self.asked_at = None
        self.settled_at = now + self.SETTLE_S

    def state(self):
        return {"supported": self.supported, "asked": self.asked, "last_ms": self.last_ms,
                "max_ms": self.max_ms}


def cast_open_link(opts):
    """The link cmd_cast_start chose: VitaCast (USB), or VitaCastNet to
    opts["vita"] (Wi-Fi)."""
    if opts.get("link") != "wifi":
        return VitaCast()
    store = PairStore()
    vita_id = bytes.fromhex(opts["vita_id"])
    paired = store.get(vita_id)
    if not paired:
        raise VitaError(f"the Vita at {opts['vita']} isn't paired with this PC any more "
                        "(vitactl.py cast pair)")
    c = VitaCastNet(opts["vita"], vita_id, paired[0], store.pc_id)
    print(f"Wi-Fi: session {c.sess.session:08X} with the Vita at {opts['vita']} "
          f"(answered in {c.hello_ms} ms)", flush=True)
    return c


def cast_run(opts):
    """The background sender (cast start runs it). opts: see cmd_cast_start."""
    source, fps, bitrate = opts["source"], opts["fps"], opts["bitrate"]
    encoder, qp = opts["encoder"], opts["qp"]
    stop, map_req, drop_req = [], [], []
    signal.signal(signal.SIGTERM, lambda *a: stop.append(1))
    signal.signal(signal.SIGINT, lambda *a: stop.append(1))
    signal.signal(signal.SIGUSR1, lambda *a: map_req.append(1))
    signal.signal(signal.SIGUSR2, lambda *a: drop_req.append(1))
    cur_map = opts["map"]
    kbd_layout = opts.get("kbd_layout", "us")
    sink_module = old_default = None
    afd_r = afd_w = None
    if opts["sound"]:
        afd_r, afd_w = os.pipe()
    also_local = bool(opts.get("also_local"))
    key_requests = ffmpeg_takes_key_requests()
    refresh = cast_refresh_cycle(opts)
    screen = source != "test" and not (source and os.path.exists(source))
    grab = None
    if screen and on_wayland():
        # Before the sound: refused or unanswered, nothing has changed.
        grab = WaylandGrab(fps)
        try:
            ready = grab.wait_ready(stop)
        except VitaError:
            grab.stop()
            raise
        if not ready:
            grab.stop()
            print("stopped", flush=True)
            return
    # The PC's part of the lag, for the Vita's label: of a screen only, and with
    # an ffmpeg that has a picture out for each one in (6.1 and newer).
    pc_delay = times_w = None
    if screen and key_requests:
        desktop_ms = desktop_delay(f"wayland {ready}" if grab else x11_screen())
        before_ms = 500 / fps + (desktop_ms or 0)
        if grab:
            pc_delay = PcDelay(grab.times, True, before_ms)
        else:
            times_r, times_w = os.pipe()
            pc_delay = PcDelay(times_r, False, before_ms)
        print(f"the desktop's share of the lag: {desktop_ms} ms", flush=True)
    cmd = cast_ffmpeg_cmd(source, fps, bitrate, encoder, qp, None if screen else afd_w,
                          key_requests, grab.video if grab else None, refresh,
                          opts.get("delay_ms", 0), times_w)
    sound_cmd = cast_sound_cmd(also_local) if screen and opts["sound"] else None
    sound = bool(sound_cmd) or (afd_w is not None and f"pipe:{afd_w}" in cmd)
    if not sound and afd_w is not None:
        os.close(afd_r)
        os.close(afd_w)
        afd_r = afd_w = None
    for c in (cmd, sound_cmd):
        if c:
            print("ffmpeg: " + " ".join(shlex.quote(a) for a in c), flush=True)
    proc = sound_proc = None
    try:
        if sound_cmd and not also_local:
            cast_sink_unload_stale()
            # Read first: the sound server may remember PSVita as the default
            # (a cast that was killed) and pick it as soon as it's there.
            before = pactl("get-default-sink")
            sink_module = pactl("load-module", "module-null-sink", f"sink_name={CAST_SINK}",
                                "sink_properties=device.description=PSVita")
            print(f"sound output PSVita: module {sink_module}", flush=True)
            old_default = before if before != CAST_SINK else None
            if opts["default_sink"]:
                pactl("set-default-sink", CAST_SINK)
            elif old_default:
                pactl("set-default-sink", old_default)
        elif sound and also_local:
            print("sound: the PC's default output (also playing on the PC)", flush=True)
        if grab:
            print("touchscreen and mouse: placed by the desktop", flush=True)
        elif screen and opts.get("link") == "wifi":
            # Their devices come with the link, below.
            threading.Thread(target=cast_touch_map_new, daemon=True, args=(
                cast_touch_matrix(source), cast_pointer_ids(), stop)).start()
        elif screen:
            cast_touch_map(cast_touch_matrix(source))
            print(f"touchscreen and mouse: {', '.join(cast_pointer_ids()) or 'not found'}",
                  flush=True)
        with cast_open_link(opts) as c, open(state_file("cast-ffmpeg.log"), "w") as flog:
            proc = subprocess.Popen(cmd, stdout=subprocess.PIPE, stderr=flog,
                                    stdin=(subprocess.PIPE if key_requests else
                                           subprocess.DEVNULL),
                                    pass_fds=((afd_w,) if sound and not sound_cmd else ()) +
                                    ((grab.video,) if grab else ()) +
                                    ((times_w,) if times_w is not None else ()))
            if times_w is not None:
                os.close(times_w)
                times_w = None
            if sound_cmd:
                sound_proc = subprocess.Popen(sound_cmd, stdout=afd_w, stderr=flog,
                                              stdin=subprocess.DEVNULL)
            if sound:
                os.close(afd_w)
                afd_w = None
            vfd = proc.stdout.fileno()
            widen_pipe(vfd)
            marks = bool(refresh) and isinstance(c, VitaCastNet)
            if marks:
                c.refresh = True
            c.send_msg(MSG_CONFIG, CAST_CONFIG.pack(
                CAST_W, CAST_H, fps, CAST_CHANNELS if sound else 0,
                CAST_RATE if sound else 0, opts["av_offset"], 0))
            c.send_msg(MSG_INPUT_MAP, map_pack(cur_map))
            c.send_msg(MSG_KEYMAP, keymap_pack(kbd_layout))
            print(f"map: {cur_map['name']}; keyboard: {kbd_layout}", flush=True)
            versions = c.version()
            ds4 = Ds4Sync(getattr(c, "ds4_source", None))
            st = c.stats()
            menu = ProfileMenu(c, st["choice"][0])
            menu.send(cur_map)
            ds4.sync(cur_map, st["protocol"])
            app_was = True
            buf, abuf = bytearray(), bytearray()
            aus = keys = sent_bytes = audio_msgs = 0
            asker = KeyframeAsker(proc.stdin.fileno() if key_requests else None)
            lost_at, lost_ms = None, []     # `cast _drop` (test C25)

            def send_au(au):
                nonlocal aus, keys, sent_bytes, lost_at
                if pc_delay:
                    pc_delay.sent()
                if drop_req and lost_at is None and not is_keyframe(au):
                    drop_req.pop()
                    if not marks:       # else no keyframe to wait for
                        lost_at = time.monotonic()
                    if hasattr(c, "drop_next_video"):
                        # Over Wi-Fi: its datagrams are never sent.
                        c.drop_next_video()
                        c.send_au(au, time.monotonic_ns() // 1000)
                    else:
                        # Its sequence number is used up: a gap for the app.
                        c.seq = (c.seq + 1) & 0xFFFFFFFF
                    return
                if opts["encoder"] == "vaapi":
                    au += AU_FILLER
                key = c.send_au(au, time.monotonic_ns() // 1000)
                aus += 1
                keys += key
                sent_bytes += len(au)
                if key:
                    sent_at = time.monotonic()
                    asker.keyframe(sent_at)
                    if lost_at is not None:
                        lost_ms.append(round((sent_at - lost_at) * 1000))
                        lost_at = None

            next_poll = next_stats = t0 = read_at = time.monotonic()
            fds = [vfd] + ([afd_r] if sound else [])
            try:
                while not stop:
                    ready, _, _ = select.select(fds, [], [], AU_QUIET_S if buf else 0.25)
                    now = time.monotonic()
                    if afd_r is not None and afd_r in ready:
                        chunk = os.read(afd_r, 1 << 16)
                        if not chunk:
                            fds.remove(afd_r)
                            if sound_cmd:
                                print("the sound's ffmpeg ended: no more sound", flush=True)
                        abuf += chunk
                        while len(abuf) >= CAST_AUDIO_BYTES:
                            c.send_msg(MSG_AUDIO, bytes(abuf[:CAST_AUDIO_BYTES]))
                            del abuf[:CAST_AUDIO_BYTES]
                            audio_msgs += 1
                    if vfd in ready:
                        chunk = os.read(vfd, 1 << 20)
                        if not chunk:
                            print(grab.why_ended() if grab and proc.wait() == 0 else
                                  "ffmpeg ended", flush=True)
                            break
                        buf += chunk
                        read_at = time.monotonic()
                        # Every access unit followed by the next one's AUD is complete.
                        starts, i = [], buf.find(AUD)
                        while i >= 0:
                            starts.append(i)
                            i = buf.find(AUD, i + len(AUD))
                        for a, b in zip(starts, starts[1:]):
                            send_au(bytes(buf[a:b]))
                        if starts:
                            del buf[:starts[-1]]
                    elif not ready and buf and au_complete(len(buf), now - read_at):
                        # Quiet: the encoder waits for the next picture, so what
                        # we have is one whole access unit.
                        if buf.startswith(AUD):
                            send_au(bytes(buf))
                        buf.clear()
                    delay = pc_delay.message(now) if pc_delay else None
                    if delay:
                        c.send_msg(MSG_PC_DELAY, delay)
                    if map_req:
                        map_req.clear()
                        try:
                            with open(state_file("cast-map.req")) as f:
                                cur_map = json.load(f)
                            os.remove(state_file("cast-map.req"))
                            c.send_msg(MSG_INPUT_MAP, map_pack(cur_map))
                            print(f"map: {cur_map['name']}", flush=True)
                            if cur_map.get("remember"):     # `cast map`, not `map learn`
                                menu.note_profile(cur_map)
                            menu.send(cur_map)
                        except (OSError, ValueError, KeyError) as e:
                            print(f"map request: {e}", flush=True)
                        ds4.sync(cur_map, c.protocol)
                    if now >= next_poll:
                        next_poll = now + 0.1
                        st = c.stats()
                        a = st["app_stats"]
                        if marks:
                            asker.poll(a["dropped"], now, c.key_needed(), a["errors"])
                        else:
                            asker.poll(a["dropped"], now)
                        new_map = menu.poll(st["choice"], cur_map)
                        if new_map:
                            cur_map = new_map
                            ds4.sync(cur_map, c.protocol)
                        if st["app"] and not app_was:
                            # The app came back with its default map.
                            c.send_msg(MSG_INPUT_MAP, map_pack(cur_map))
                            c.send_msg(MSG_KEYMAP, keymap_pack(kbd_layout))
                            menu.send(cur_map)
                            print(f"app back: map {cur_map['name']} sent again", flush=True)
                        if st["app"] and (not app_was or not versions["app"]):
                            versions = c.version()     # the app gave its version
                        app_was = st["app"]
                        if now < next_stats:
                            continue
                        next_stats = now + 0.5
                        menu.check_file(cur_map)
                        st.setdefault("link", "usb")
                        st.update({"time": time.time(), "pid": os.getpid(),
                                   "source": source or "screen", "encoder": encoder,
                                   "bitrate": bitrate, "qp": qp, "fps": fps, "aus": aus,
                                   "keyframes": keys, "refresh": refresh,
                                   "sent_bytes": sent_bytes,
                                   "sound": sound, "audio_msgs": audio_msgs,
                                   "av_offset": opts["av_offset"],
                                   "sink": bool(sink_module),
                                   "also_local": sound and also_local, "elapsed": now - t0,
                                   "map": cur_map, "versions": versions,
                                   "ds4": ds4.state(), "key_requests": asker.state(),
                                   "lost_ms": lost_ms,
                                   "pc_delay_ms": pc_delay.state(now) if pc_delay else None,
                                   "desktop_ms": desktop_ms if pc_delay else None})
                        tmp = state_file("cast.json.tmp")
                        with open(tmp, "w") as f:
                            json.dump(st, f)
                        os.replace(tmp, state_file("cast.json"))
            finally:
                ds4.stop()
                try:
                    c.send_msg(MSG_STOP)
                except VitaError:
                    pass
    finally:
        for p in (proc, sound_proc):
            if p:
                p.terminate()
        for p in (proc, sound_proc):
            if p:
                try:
                    p.wait(timeout=3)
                except subprocess.TimeoutExpired:
                    p.kill()
        if grab:
            grab.stop()
        for fd in (afd_r, afd_w, times_w, pc_delay.fd if pc_delay and not grab else None):
            if fd is not None:
                os.close(fd)
        try:
            if not grab:
                cast_touch_map(None)
        except (OSError, subprocess.TimeoutExpired):
            pass
        # After ffmpeg: what plays on PSVita moves back to the default output.
        # Unless another output was chosen during the cast: that one stays.
        if old_default:
            try:
                if pactl("get-default-sink") == CAST_SINK:
                    pactl("set-default-sink", old_default)
            except (VitaError, OSError, subprocess.TimeoutExpired) as e:
                print(e, flush=True)
        if sink_module:
            try:
                pactl("unload-module", sink_module)
            except (VitaError, OSError, subprocess.TimeoutExpired) as e:
                print(e, flush=True)
    print("stopped", flush=True)


# Both at once starved the PC on the desktop (C13, 2026-12-08: x264 228 %,
# load 16 on 8 cores, the Vita's sound underran ~1.5 times a second). A
# warning only: the C tests run both on purpose, and VAAPI is no drop-in
# default (constant QP, Intel only).
WATCH_CAST_WARNING = ("watch and a cast encoded with x264 can starve the PC's CPU together "
                      "(the Vita's sound crackles, the picture falls behind); "
                      "`vitactl.py watch stop` when you don't need it, "
                      "or cast with --encoder vaapi")


def watch_running():
    return bool(watch_sup_pid() or watch_pid())


def cast_pid():
    try:
        with open(state_file("cast.pid")) as f:
            pid = int(f.read())
        with open(f"/proc/{pid}/cmdline", "rb") as f:
            if b"_run" not in f.read():
                return None
        return pid
    except (OSError, ValueError):
        return None


def wait_screen(proc):
    """Until the running cast has the Wayland screen, or has given up. It
    does within a minute: the grabber doesn't wait longer for an answer."""
    told = False
    while proc.poll() is None:
        with open(state_file("cast.log")) as f:
            said = f.read()
        if SCREEN_READY in said:
            return
        if SCREEN_ASKING in said and not told:
            told = True
            print("choose the screen in the window your desktop just opened, then Share "
                  "(a real screen, not a virtual one); it waits for a minute", flush=True)
        time.sleep(0.1)


def cmd_cast_start(args):
    opts = {"source": None, "fps": 60, "bitrate": 8_000_000, "encoder": "x264", "qp": 24,
            "sound": True, "default_sink": True, "also_local": False,
            "av_offset": None}
    map_spec = kbd_layout = sink_option = None
    pick = False
    link = vita_ip = None
    it = iter(args)
    for a in it:
        if a == "--test":
            opts["source"] = "test"
        elif a in ("--usb", "--wifi"):
            if link and link != a[2:]:
                raise VitaError("--usb and --wifi: one or the other")
            link = a[2:]
        elif a == "--vita":
            vita_ip = next(it, None)
            if not vita_ip:
                raise VitaError("--vita IP (the address the app's idle screen shows)")
        elif a == "--fps":
            opts["fps"] = int(next(it, "60"))
        elif a == "--bitrate":
            opts["bitrate"] = parse_rate(next(it, ""))
        elif a == "--qp":
            opts["qp"] = int(next(it, "24"))
        elif a == "--encoder":
            opts["encoder"] = next(it, "")
            if opts["encoder"] not in ("x264", "vaapi"):
                raise VitaError("--encoder x264|vaapi")
        elif a == "--no-sound":
            opts["sound"] = False
        elif a == "--pick-screen":
            pick = True
        elif a in ("--default-sink", "--no-default-sink"):  # the first: the default by now
            sink_option = a
            opts["default_sink"] = a == "--default-sink"
        elif a == "--also-local":
            opts["also_local"] = True
        elif a == "--av-offset":
            opts["av_offset"] = int(next(it, "0"))
            if not 20 <= opts["av_offset"] <= 500:
                raise VitaError("--av-offset: 20 to 500 ms")
        elif a == "--map":
            map_spec = next(it, None)
            if not map_spec:
                raise VitaError("--map PROFILE|FILE")
        elif a == "--kbd-layout":
            kbd_layout = next(it, None)
            if kbd_layout not in KEYMAP_LAYOUTS:
                raise VitaError(f"--kbd-layout {'|'.join(KEYMAP_LAYOUTS)}")
        elif a.startswith("-"):
            raise VitaError(f"cast start: unknown option {a}")
        else:
            opts["source"] = a
    source, fps, bitrate, encoder, qp = (opts[k] for k in
                                         ("source", "fps", "bitrate", "encoder", "qp"))
    screen = source != "test" and not (source and os.path.exists(source))
    wayland = screen and on_wayland()
    if wayland and source:
        raise VitaError(f"{source}: no such file, and an area of the screen can't be cast under "
                        "Wayland (touches couldn't be put on it): cast the whole screen")
    if pick and not wayland:
        raise VitaError("--pick-screen: only for the screen of a Wayland session")
    if opts["also_local"]:
        if sink_option:
            raise VitaError(f"--also-local and {sink_option}: one or the other (the PC's own "
                            "output, or the PSVita output)")
        if not opts["sound"]:
            raise VitaError("--also-local and --no-sound: one or the other")
        if source == "test" or (source and os.path.exists(source)):
            raise VitaError("--also-local: only when casting the screen (a file and the test "
                            "pattern bring their own sound)")
    if cast_pid():
        print("cast already running (vitactl.py cast stop first)")
        return
    remembered = None if map_spec else remembered_profile()
    opts["map"] = map_load(map_spec) if not remembered else \
        map_load(remembered, profile_only=True)     # a bad map file fails here
    opts["kbd_layout"] = keymap_layout(kbd_layout)
    if vita_ip:
        if link == "usb":
            raise VitaError("--vita and --usb: --vita is for Wi-Fi")
        link = "wifi"
    usb_error = None
    if link != "wifi":
        try:
            with VitaCast() as c:   # fails here, in the foreground, if the plugin can't cast
                versions = versions_with(c.version())
                protocol = c.protocol
            link = "usb"
        except VitaError as e:
            if link == "usb":
                raise
            usb_error = e       # auto: Wi-Fi then
    if link != "usb":
        store = PairStore()
        try:
            addr, announce, vita_id = net_choose_vita(store, vita_ip, sys.stdin.isatty())
        except VitaError as e:
            if usb_error:
                raise VitaError(f"{e}\n(and not on USB: {usb_error})")
            raise
        opts.update({"link": "wifi", "vita": addr, "vita_id": vita_id.hex()})
        protocol = CAST_PROTOCOL_TOUCHPAD
        # The plugin's version comes with the session (status shows it).
        versions = versions_with({"app": announce["app"] or None},
                                 "over Wi-Fi: the app's version only")
        mine = vitactl_version()
        if announce["app"] and not same_release(announce["app"], mine):
            print(f"warning: the VitaSync Cast app is {announce['app']}, vitactl.py {mine}: "
                  "use the same release for both")
    else:
        opts["link"] = "usb"
    offset = CAST_AV_OFFSET_MS
    if not screen:
        offset, opts["delay_ms"] = cast_file_timing(
            opts["link"] == "wifi",
            opts["sound"] and (source == "test" or has_audio_stream(source)),
            0 if source == "test" else rate_change_ms(source, fps))
    if opts["av_offset"] is None:
        opts["av_offset"] = offset
    for line in version_warnings(versions):
        print(f"warning: {line}")
    note = map_touchpad_note(opts["map"], protocol)
    if note:
        print(f"warning: {note}")
    if encoder == "x264" and watch_running():
        print(f"warning: {WATCH_CAST_WARNING}")
    for name in ("cast.json", "cast.log"):
        try:
            os.remove(state_file(name))
        except FileNotFoundError:
            pass
    if pick:
        try:
            os.remove(CAST_SCREEN_FILE)
        except FileNotFoundError:
            pass
    log = open(state_file("cast.log"), "w")
    proc = subprocess.Popen([sys.executable, os.path.abspath(__file__), "cast", "_run",
                             json.dumps(opts)],
                            stdin=subprocess.DEVNULL, stdout=log, stderr=subprocess.STDOUT,
                            start_new_session=True)
    with open(state_file("cast.pid"), "w") as f:
        f.write(str(proc.pid))
    if wayland:
        wait_screen(proc)
    if opts["link"] == "wifi":
        # The session opens in the runner: its answer, or its error.
        end = time.monotonic() + NET_HELLO_WAIT_S + 2
        while proc.poll() is None and time.monotonic() < end:
            with open(state_file("cast.log")) as f:
                if "Wi-Fi: session" in f.read():
                    break
            time.sleep(0.1)
    time.sleep(2)
    if proc.poll() is not None:
        with open(state_file("cast.log")) as f:
            tail = f.read().strip().splitlines()[-6:]
        raise VitaError("cast didn't start:\n  " + "\n  ".join(tail))
    quality = f"QP {qp}" if encoder == "vaapi" else f"{bitrate / 1e6:g} Mbit/s"
    sound = "no sound" if not opts["sound"] else (
        "with its sound" if source == "test" or (source and os.path.exists(source)) else
        "sound from the PC's output (also playing on the PC)" if opts["also_local"] else
        "sound on the Vita instead of the PC (--also-local: on both)" if opts["default_sink"] else
        "sound from the PSVita output")
    where = (f"over Wi-Fi to the Vita at {opts['vita']}" if opts["link"] == "wifi"
             else "over USB")
    print(f"casting {source or 'the screen'} {where} at {fps} fps, {quality} ({encoder}), {sound}, "
          f"controls: map {opts['map']['name']}{', remembered' if remembered else ''}; "
          "`vitactl.py status` shows how it goes")


def cmd_cast_pair(args):
    """cast pair [--vita IP] | cast pair --list"""
    store = PairStore()
    if args == ["--list"]:
        if not store.vitas():
            print(f"no Vita paired with this PC ({store.path})")
        for vid, e in store.vitas().items():
            print(f"Vita {vid}: last at {e.get('address') or '?'}, paired {e.get('paired', '?')}")
        return
    ip = None
    if args[:1] == ["--vita"] and len(args) == 2:
        ip = args[1]
    elif args:
        raise VitaError("usage: cast pair [--vita IP] | cast pair --list")
    if cast_pid():
        raise VitaError("a cast is running: the Vita pairs on the app's idle screen "
                        "(vitactl.py cast stop first)")
    if ip is None:
        found = net_find_vitas(store)
        if not found:
            raise VitaError(NET_NOT_FOUND)
        if len(found) > 1:
            raise VitaError("several Vitas answered:\n  " + "\n  ".join(
                net_vita_line(addr, a, store) for addr, a in found.items()) +
                "\nchoose one with --vita IP")
        ip, a = next(iter(found.items()))
        if a["paired"] and store.get(a["vita_id"]):
            print(f"The Vita at {ip} is already paired with this PC: pairing it again.")
    net_pair_interactive(store, ip)


def cmd_cast_unpair(args):
    """cast unpair VITA_ID|IP|--all: this PC forgets the Vita (the Vita
    keeps it until a fifth PC takes its place)."""
    if len(args) != 1:
        raise VitaError("usage: cast unpair VITA_ID|IP|--all (cast pair --list shows them)")
    store = PairStore()
    gone = [vid for vid, e in store.vitas().items()
            if args[0] == "--all" or args[0].lower() == vid or args[0] == e.get("address")]
    if not gone:
        raise VitaError(f"no paired Vita {args[0]} (cast pair --list shows them)")
    for vid in gone:
        store.forget(bytes.fromhex(vid))
        print(f"Vita {vid}: forgotten by this PC")


def cmd_cast_stop():
    pid = cast_pid()
    if not pid:
        print("cast not running")
        return
    os.kill(pid, signal.SIGTERM)
    for _ in range(50):
        if not os.path.exists(f"/proc/{pid}"):
            break
        time.sleep(0.1)
    else:
        os.kill(pid, signal.SIGKILL)
    os.remove(state_file("cast.pid"))
    print("cast stopped")


def cmd_cast_drop():
    """For test C25: the running cast holds back one access unit, which the
    app sees as a lost message."""
    pid = cast_pid()
    if not pid:
        raise VitaError("cast not running (vitactl.py cast start)")
    os.kill(pid, signal.SIGUSR2)


def print_cast_state():
    pid = cast_pid()
    try:
        with open(state_file("cast.json")) as f:
            st = json.load(f)
    except (OSError, ValueError):
        st = None
    if not pid:
        print("cast:   not running")
        return
    if not st or time.time() - st["time"] > 3:
        print(f"cast:   running (pid {pid}), no counters yet")
        return
    a = st["app_stats"]
    quality = f"QP {st['qp']}" if st["encoder"] == "vaapi" else f"{st['bitrate'] / 1e6:g} Mbit/s"
    kr = st.get("key_requests") or {}
    asked = ""
    keyframes = f"{st['keyframes']} keyframe" + ("" if st["keyframes"] == 1 else "s")
    if kr.get("asked"):
        asked = f" ({kr['asked']} asked for by the Vita" + (
            f", sent within {kr['max_ms']} ms)" if kr["last_ms"] is not None else ")")
    elif kr.get("supported") is False and not st.get("refresh"):
        asked = " (one a second only: ffmpeg older than 6.1)"
    if st.get("refresh"):
        asked += f", the picture refreshed every {st['refresh'] / st['fps']:.2f} s"
    print(f"cast:   {st['source']}, {st['encoder']} {quality}; sent "
          f"{st['aus']} access units ({st['aus'] / max(st['elapsed'], 0.1):.1f}/s), "
          f"{keyframes}{asked}, {st['sent_bytes'] / 1e6:.1f} MB")
    if st.get("link") == "wifi":
        n = st.get("net") or {}
        state = ("app reading" if st["app"] else
                 f"waiting for the app to come back ({n.get('ended') or 'no news'}"
                 + (f"; {n['rehello_note']}" if n.get("rehello_note") else "") + ")"
                 if n.get("reconnecting") else "NO REPORT from the app")
        print(f"        link: Wi-Fi to {st['vita']} (Vita {st['vita_id']}), session "
              f"{n.get('session')}, {state}" +
              (f", opened again {n['reconnects']} x" if n.get("reconnects") else ""))
        print(f"        datagrams: sent {n.get('sent', 0)}, {n.get('resent', 0)} again for "
              f"{n.get('nacks', 0)} NACKs ({n.get('too_old', 0)} asked too late); the app took "
              f"{n.get('datagrams', 0)}, asked again {n.get('asked', 0)}, recovered "
              f"{n.get('recovered', 0)}, gave up on {n.get('given_up', 0)}; messages lost "
              f"{n.get('messages_lost', 0)} ({n.get('video_gaps', 0)} with video)" +
              (f"; controls sent again {n['controls_again']}" if n.get("controls_again") else ""))
        refused = n.get("bad_mac", 0) + n.get("replayed", 0) + n.get("wrong_session", 0) + \
            n.get("reflected", 0) + n.get("bad", 0)
        if refused:
            print(f"        refused: {n.get('bad_mac', 0)} bad MAC, {n.get('replayed', 0)} "
                  f"replayed, {n.get('wrong_session', 0)} of another session, "
                  f"{n.get('reflected', 0)} reflected, {n.get('bad', 0)} malformed")
        print("        controls: " + (f"none ({n['controls_error']})" if n.get("controls_error")
                                       else f"{n.get('inputs', 0)} INPUTs from the app, "
                                       f"{n.get('controls') or 0} HID reports on the PC"))
    else:
        print(f"        link: USB; Vita: app {'reading' if st['app'] else 'NOT reading'}, "
              f"queued {st['queued']}, "
              f"dropped {st['dropped_full']} (queue full) + {st['dropped_no_app']} (no app), "
              f"{st['bad']} bad, {st['errors']} USB errors")
    print(f"        app: {a['decoded']} decoded, {a['shown']} shown, {a['hidden']} hidden, "
          f"{a['dropped']} skipped, {a['errors']} decode errors" +
          (f" (last 0x{a['last_error'] & 0xFFFFFFFF:08X})" if a['errors'] else "") +
          f", decode avg {a['decode_avg_us'] / 1000:.1f} ms max {a['decode_max_us'] / 1000:.1f} ms"
          f", {a['au_queued']} waiting")
    if st.get("pc_delay_ms") is not None:
        wait, desktop = 500 / st["fps"], st.get("desktop_ms")
        print(f"        PC: {st['pc_delay_ms'] + wait + (desktop or 0):.0f} ms: "
              + ("the desktop's share not measured (vitactl.py cast measure)" if desktop is None
                 else f"the desktop {desktop:.0f}")
              + f", the wait for the grab {wait:.0f}, from there to the send "
              f"{st['pc_delay_ms']:.0f}")
    if st.get("sound"):
        origin = ("from the PC's output, also playing there; " if st.get("also_local") else
                  "from the PSVita output; " if st.get("sink") else "")
        print(f"        sound: {origin}sent {st['audio_msgs']} x 20 ms; Vita took {a['audio_msgs']}, "
              f"buffer {a['audio_level_ms']} ms (target {a['audio_target_ms']}), "
              f"{a['audio_underruns']} underruns, {a['audio_trimmed']} trimmed / "
              f"{a['audio_padded']} padded frames, {a['audio_overflows']} overflows")
        if a["audio_underruns"] and st["encoder"] == "x264" and watch_running():
            print(f"        note: sound underruns while watch runs: {WATCH_CAST_WARNING}")
    elif st.get("sound") is False:
        print("        sound: none")
    if st.get("map"):
        print(f"        controls: map {st['map']['name']} (vitactl.py cast map --show)")
    if st.get("ds4"):
        d = st["ds4"]
        if d.get("error"):
            print(f"        virtual DS4: none: {d['error']}")
        else:
            print(f"        virtual DS4: {d['reports']} reports, {d['motions']} with motion, "
                  f"{d.get('touches', 0)} touchpad changes; "
                  f"generic gamepad {'grabbed' if d['grabbed'] else 'NOT grabbed'}")
            if d.get("touchpad_note"):
                print(f"        note: {d['touchpad_note']}")


# ---- cast controls map (plugin build 156+, protocol 4) ----
#
# What each Vita control does on the PC during a cast: a gamepad button,
# a D-pad direction, a key or key combination, a mouse button, or nothing.
# The map file (CAST_MAP_FILE) is INI-like: [default] is the base, every
# other section a profile that overrides some of its lines. The runner
# sends the map after CONFIG, again when the app comes back, and when
# `cast map` asks (request file + SIGUSR1). `map learn` and `map edit`
# (vitamap.py, GTK 3) write the same file.

MSG_INPUT_MAP = 4
CAST_MAP_VERSION = 1
CAST_MAP_HDR = struct.Struct("<HHHH")     # version, count, longpress_ms, move_threshold
CAST_MAP_FILE = os.path.join(os.environ.get("XDG_CONFIG_HOME") or
                             os.path.expanduser("~/.config"), "vitasync", "cast-map.conf")
CAST_MAP_EXAMPLE = os.path.join(os.path.dirname(os.path.abspath(__file__)),
                                "cast-map.example.conf")
(T_NONE, T_PAD, T_HAT, T_KEY, T_MOUSE, T_ON, T_POINTER, T_SCROLL, T_KEYBOARD,
 T_GYRO_PAUSE, T_GYRO_HOLD) = range(11)
KEYBOARD_LINES = 1      # T_KEYBOARD's code: several lines (CAST_KEYBOARD_LINES)

# The Vita's controls in the protocol's order (enum cast_src), with what
# each does when no map says otherwise (the app's own default).
MAP_DEFAULTS = {
    "CROSS": "SOUTH", "CIRCLE": "EAST", "TRIANGLE": "NORTH", "SQUARE": "WEST",
    "L": "TL", "R": "TR", "SELECT": "SELECT", "START": "START",
    "UP": "HAT_UP", "DOWN": "HAT_DOWN", "LEFT": "HAT_LEFT", "RIGHT": "HAT_RIGHT",
    "REAR_UL": "TL2", "REAR_UR": "TR2", "REAR_LL": "THUMBL", "REAR_LR": "THUMBR",
    "LONGPRESS": "MOUSE_RIGHT", "LSTICK": "on", "RSTICK": "on", "TOUCH": "on",
    "PS": "MODE",       # plugin build 168+, app 01.02+
    "GYRO": "none",     # app 2.0.0
    "TOUCHPAD": "none",  # app 2.0.0, protocol 10: only with GYRO = PAD
    "FRONT_UL": "none", "FRONT_UR": "none", "FRONT_LL": "none", "FRONT_LR": "none",
}
MAP_SOURCES = list(MAP_DEFAULTS)
MAP_ON_OFF = ("LSTICK", "RSTICK", "TOUCH")     # on or none; the sticks also MOUSE, SCROLL
MAP_STICKS = ("LSTICK", "RSTICK")
STICK_TARGETS = {"MOUSE": T_POINTER, "SCROLL": T_SCROLL}
MAP_GYRO = "GYRO"                               # none, MOUSE or PAD
# PAD: the motion itself, to a virtual DualShock 4 (plugin protocol 8).
GYRO_TARGETS = {"MOUSE": T_POINTER, "PAD": T_ON}
MAP_TOUCHPAD = "TOUCHPAD"                       # none, FRONT or REAR
TOUCHPAD_FRONT, TOUCHPAD_REAR = 0, 1            # its code (CAST_TOUCHPAD_*)
TOUCHPAD_TARGETS = {"FRONT": TOUCHPAD_FRONT, "REAR": TOUCHPAD_REAR}
# Corner zones of the front screen (app 2.0.0): as buttons; none leaves the
# corner to the touchscreen. FRONT_SIZE, their size, goes in their entries.
MAP_FRONT = ("FRONT_UL", "FRONT_UR", "FRONT_LL", "FRONT_LR")
# Button targets that steer the gyro (any control but the sticks, TOUCH,
# LONGPRESS and GYRO itself); the control sends nothing to the PC.
GYRO_BUTTON_TARGETS = {"GYRO_PAUSE": T_GYRO_PAUSE, "GYRO_HOLD": T_GYRO_HOLD}
MAP_LABELS = {
    "CROSS": "Cross", "CIRCLE": "Circle", "TRIANGLE": "Triangle", "SQUARE": "Square",
    "L": "L", "R": "R", "SELECT": "SELECT", "START": "START",
    "UP": "D-pad up", "DOWN": "D-pad down", "LEFT": "D-pad left", "RIGHT": "D-pad right",
    "REAR_UL": "Rear touchpad, upper left", "REAR_UR": "Rear touchpad, upper right",
    "REAR_LL": "Rear touchpad, lower left", "REAR_LR": "Rear touchpad, lower right",
    "LONGPRESS": "Long press on the screen", "LSTICK": "Left stick",
    "RSTICK": "Right stick", "TOUCH": "Front touchscreen", "PS": "PS button",
    "GYRO": "Gyroscope (turning the Vita)",
    "TOUCHPAD": "DS4 touchpad (with GYRO = PAD)",
    "FRONT_UL": "Front screen, upper left", "FRONT_UR": "Front screen, upper right",
    "FRONT_LL": "Front screen, lower left", "FRONT_LR": "Front screen, lower right",
}
MAP_NUMBERS = {"LONGPRESS_MS": (500, 0, 5000), "MOVE_THRESHOLD": (40, 1, 1000),
               "STICK_SPEED": (20, 1, 100),
               "GYRO_SPEED_X": (20, 1, 100), "GYRO_SPEED_Y": (20, 1, 100),
               "FRONT_SIZE": (25, 10, 50)}      # CAST_ZONE_SIZE, _MIN, _MAX
# Gamepad buttons: bit = HID button - 1 = Linux code - BTN_SOUTH.
PAD_TARGETS = {"SOUTH": 0, "EAST": 1, "C": 2, "NORTH": 3, "WEST": 4, "Z": 5, "TL": 6,
               "TR": 7, "TL2": 8, "TR2": 9, "SELECT": 10, "START": 11, "MODE": 12,
               "THUMBL": 13, "THUMBR": 14,
               # Bit 15 is the generic gamepad's padding: only the virtual
               # DS4 reads it (app 2.0.0; an older app ignores it).
               "TOUCHPAD_CLICK": 15}
HAT_TARGETS = {"HAT_UP": 0, "HAT_RIGHT": 1, "HAT_DOWN": 2, "HAT_LEFT": 3}
MOUSE_TARGETS = {"MOUSE_LEFT": 1, "MOUSE_RIGHT": 2, "MOUSE_MIDDLE": 4}
KEY_MODIFIERS = {"KEY_LEFTCTRL": (29, 0x01), "KEY_LEFTSHIFT": (42, 0x02),
                 "KEY_LEFTALT": (56, 0x04), "KEY_LEFTMETA": (125, 0x08),
                 "KEY_RIGHTCTRL": (97, 0x10), "KEY_RIGHTSHIFT": (54, 0x20),
                 "KEY_RIGHTALT": (100, 0x40), "KEY_RIGHTMETA": (126, 0x80)}
# Key names are Linux's (input-event-codes.h), so they name a key's place on
# a US keyboard: on AZERTY, KEY_Q types "a". Name: (Linux code, HID usage).
KEYS = {f"KEY_{c}": (code, 0x04 + ord(c) - ord("A")) for c, code in zip(
    "ABCDEFGHIJKLMNOPQRSTUVWXYZ",
    (30, 48, 46, 32, 18, 33, 34, 35, 23, 36, 37, 38, 50, 49, 24, 25, 16, 19, 31, 20,
     22, 47, 17, 45, 21, 44))}
KEYS.update({f"KEY_{d}": (2 + (d - 1) % 10, 0x1E + (d - 1) % 10) for d in range(1, 11)})
KEYS["KEY_0"] = KEYS.pop("KEY_10")
KEYS.update({f"KEY_F{n}": (58 + n if n <= 10 else 76 + n, 0x39 + n) for n in range(1, 13)})
KEYS.update({
    "KEY_ENTER": (28, 0x28), "KEY_ESC": (1, 0x29), "KEY_BACKSPACE": (14, 0x2A),
    "KEY_TAB": (15, 0x2B), "KEY_SPACE": (57, 0x2C), "KEY_MINUS": (12, 0x2D),
    "KEY_EQUAL": (13, 0x2E), "KEY_LEFTBRACE": (26, 0x2F), "KEY_RIGHTBRACE": (27, 0x30),
    "KEY_BACKSLASH": (43, 0x31), "KEY_SEMICOLON": (39, 0x33), "KEY_APOSTROPHE": (40, 0x34),
    "KEY_GRAVE": (41, 0x35), "KEY_COMMA": (51, 0x36), "KEY_DOT": (52, 0x37),
    "KEY_SLASH": (53, 0x38), "KEY_CAPSLOCK": (58, 0x39), "KEY_SYSRQ": (99, 0x46),
    "KEY_SCROLLLOCK": (70, 0x47), "KEY_PAUSE": (119, 0x48), "KEY_INSERT": (110, 0x49),
    "KEY_HOME": (102, 0x4A), "KEY_PAGEUP": (104, 0x4B), "KEY_DELETE": (111, 0x4C),
    "KEY_END": (107, 0x4D), "KEY_PAGEDOWN": (109, 0x4E), "KEY_RIGHT": (106, 0x4F),
    "KEY_LEFT": (105, 0x50), "KEY_DOWN": (108, 0x51), "KEY_UP": (103, 0x52),
    "KEY_NUMLOCK": (69, 0x53), "KEY_KPSLASH": (98, 0x54), "KEY_KPASTERISK": (55, 0x55),
    "KEY_KPMINUS": (74, 0x56), "KEY_KPPLUS": (78, 0x57), "KEY_KPENTER": (96, 0x58),
    "KEY_KP1": (79, 0x59), "KEY_KP2": (80, 0x5A), "KEY_KP3": (81, 0x5B),
    "KEY_KP4": (75, 0x5C), "KEY_KP5": (76, 0x5D), "KEY_KP6": (77, 0x5E),
    "KEY_KP7": (71, 0x5F), "KEY_KP8": (72, 0x60), "KEY_KP9": (73, 0x61),
    "KEY_KP0": (82, 0x62), "KEY_KPDOT": (83, 0x63), "KEY_102ND": (86, 0x64),
    "KEY_COMPOSE": (127, 0x65), "KEY_MUTE": (113, 0x7F), "KEY_VOLUMEUP": (115, 0x80),
    "KEY_VOLUMEDOWN": (114, 0x81),
})
KEY_BY_CODE = {code: name for name, (code, _) in {**KEYS, **KEY_MODIFIERS}.items()}
# The window's drop-down lists: the usual targets (any KEY_ name can be typed).
COMMON_KEYS = ("KEY_ESC", "KEY_ENTER", "KEY_SPACE", "KEY_TAB", "KEY_BACKSPACE",
               "KEY_DELETE", "KEY_UP", "KEY_DOWN", "KEY_LEFT", "KEY_RIGHT", "KEY_HOME",
               "KEY_END", "KEY_PAGEUP", "KEY_PAGEDOWN", "KEY_F5", "KEY_F11",
               "KEY_LEFTALT+KEY_TAB", "KEY_LEFTALT+KEY_F4", "KEY_LEFTCTRL+KEY_W",
               "KEY_LEFTMETA", "KEY_LEFTCTRL", "KEY_LEFTSHIFT", "KEY_LEFTALT",
               "KEY_VOLUMEUP", "KEY_VOLUMEDOWN", "KEY_MUTE")


def map_target(source, text):
    """(kind, code, mods) for one line's TARGET; ValueError says what's wrong."""
    t = text.strip().upper().replace(" ", "")
    if t == "NONE":
        return (T_NONE, 0, 0)
    if source == MAP_GYRO:
        if t in GYRO_TARGETS:
            return (GYRO_TARGETS[t], 0, 0)      # map_build sets the speed
        raise ValueError("GYRO is none, MOUSE or PAD")
    if source == MAP_TOUCHPAD:
        if t in TOUCHPAD_TARGETS:
            return (T_ON, TOUCHPAD_TARGETS[t], 0)
        raise ValueError("TOUCHPAD is none, FRONT or REAR")
    if source in MAP_ON_OFF:
        if t == "ON":
            return (T_ON, 0, 0)
        if source in MAP_STICKS and t in STICK_TARGETS:
            return (STICK_TARGETS[t], 0, 0)     # map_build sets the speed
        raise ValueError(f"{source} is on, none" +
                         (", MOUSE or SCROLL" if source in MAP_STICKS else " or nothing else"))
    if t in GYRO_BUTTON_TARGETS:
        if source == "LONGPRESS":
            raise ValueError(f"{t} is for a button, a corner or PS")
        return (GYRO_BUTTON_TARGETS[t], 0, 0)
    if t in PAD_TARGETS:
        return (T_PAD, PAD_TARGETS[t], 0)
    if t in HAT_TARGETS:
        return (T_HAT, HAT_TARGETS[t], 0)
    if t in MOUSE_TARGETS:
        return (T_MOUSE, MOUSE_TARGETS[t], 0)
    if t == "KEYBOARD":
        return (T_KEYBOARD, 0, 0)
    if t == "KEYBOARD_LINES":
        return (T_KEYBOARD, KEYBOARD_LINES, 0)
    if t.startswith("KEY_"):
        code = mods = 0
        for part in t.split("+"):
            if part in KEY_MODIFIERS:
                mods |= KEY_MODIFIERS[part][1]
            elif part in KEYS:
                if code:
                    raise ValueError(f"{text}: one key at most, plus modifiers")
                code = KEYS[part][1]
            else:
                raise ValueError(f"unknown key {part}")
        return (T_KEY, code, mods)
    raise ValueError(f"unknown target {text.strip()!r}")


def map_target_name(kind, code, mods, source=None):
    """The canonical text of SOURCE's entry."""
    if kind == T_ON:
        if source == MAP_TOUCHPAD:
            return "REAR" if code == TOUCHPAD_REAR else "FRONT"
        return "PAD" if source == MAP_GYRO else "on"
    if kind == T_KEYBOARD:
        return "KEYBOARD_LINES" if code == KEYBOARD_LINES else "KEYBOARD"
    for name, k in GYRO_BUTTON_TARGETS.items():
        if kind == k:
            return name
    for name, k in STICK_TARGETS.items():
        if kind == k:
            return name
    for table, k in ((PAD_TARGETS, T_PAD), (HAT_TARGETS, T_HAT), (MOUSE_TARGETS, T_MOUSE)):
        if kind == k:
            return next((n for n, c in table.items() if c == code), "none")
    if kind == T_KEY:
        parts = [n for n, (_, bit) in KEY_MODIFIERS.items() if mods & bit]
        parts += [n for n, (_, usage) in KEYS.items() if usage == code][:1]
        return "+".join(parts) or "none"
    return "none"


def map_file_read(path):
    """{profile: {NAME: (value, line number)}}; lines before any [section]
    belong to [default]. VitaError names the bad line."""
    try:
        with open(path) as f:
            lines = f.read().splitlines()
    except OSError as e:
        raise VitaError(f"cannot read {path}: {e.strerror}")
    sections, cur = {}, None
    for num, raw in enumerate(lines, 1):
        line = raw.split("#", 1)[0].strip()
        if not line or line.startswith(";"):
            continue
        m = re.fullmatch(r"\[\s*([\w.-]+)\s*\]", line)
        if m:
            cur = sections.setdefault(m.group(1).lower(), {})
            continue
        if "=" not in line:
            raise VitaError(f"{path}:{num}: expected CONTROL = TARGET or [profile]")
        if cur is None:
            cur = sections.setdefault("default", {})
        key, value = (s.strip() for s in line.split("=", 1))
        cur[key.upper()] = (value, num)
    return sections


def map_build(sections, profile, path=None, label=None):
    """The map of PROFILE: built-in defaults, then [default], then the
    profile's own lines. Checks every line; VitaError names the bad one."""
    merged = {k: (v, 0) for k, v in MAP_DEFAULTS.items()}
    merged.update({k: (str(v[0]), 0) for k, v in MAP_NUMBERS.items()})
    for sec in dict.fromkeys(("default", profile)):
        merged.update(sections.get(sec, {}))
    where = lambda num: f"{path}:{num}: " if path and num else ""
    text, entries, numbers = {}, [], {}
    for key, (value, num) in merged.items():
        if key in MAP_NUMBERS:
            _, lo, hi = MAP_NUMBERS[key]
            try:
                numbers[key] = int(value)
            except ValueError:
                numbers[key] = None
            if numbers[key] is None or not lo <= numbers[key] <= hi:
                raise VitaError(f"{where(num)}{key}: a number from {lo} to {hi}")
        elif key not in MAP_DEFAULTS:
            raise VitaError(f"{where(num)}unknown control {key} (controls: "
                            f"{' '.join(MAP_SOURCES)} {' '.join(MAP_NUMBERS)})")
    for key in MAP_SOURCES:
        value, num = merged[key]
        try:
            entry = map_target(key, value)
        except ValueError as e:
            raise VitaError(f"{where(num)}{key}: {e}")
        if key == MAP_GYRO and entry[0] == T_POINTER:
            # code: pixels per degree across; mods: up and down (app
            # 2.0.0 reads mods, 0 meaning the same as code).
            entry = (entry[0], numbers["GYRO_SPEED_X"], numbers["GYRO_SPEED_Y"])
        elif entry[0] in (T_POINTER, T_SCROLL):
            entry = (entry[0], numbers["STICK_SPEED"], 0)
        entries.append(entry)
        text[key] = map_target_name(*entry, source=key)
    return {"name": label or profile, "profile": profile, "entries": entries, "text": text,
            "longpress_ms": numbers["LONGPRESS_MS"], "move": numbers["MOVE_THRESHOLD"],
            "stick_speed": numbers["STICK_SPEED"], "gyro_speed_x": numbers["GYRO_SPEED_X"],
            "gyro_speed_y": numbers["GYRO_SPEED_Y"], "front_size": numbers["FRONT_SIZE"]}


def map_load(spec=None, profile_only=False):
    """The map for SPEC: None (the map file's [default], or the built-in
    map without a file), a profile of the map file, or a file of its own
    (its [default]), unless PROFILE_ONLY."""
    if spec and not profile_only and (os.sep in spec or os.path.isfile(spec)):
        if not os.path.isfile(spec):
            raise VitaError(f"no map file {spec}")
        m = map_build(map_file_read(spec), "default", spec, os.path.basename(spec))
    else:
        profile = (spec or "default").lower()
        if not os.path.exists(CAST_MAP_FILE):
            if profile != "default":
                raise VitaError(f"no profile {spec}: there's no {CAST_MAP_FILE} yet "
                                "(vitactl.py map edit, or copy cast-map.example.conf there)")
            return map_build({}, "default", label="default (built in)") | {"spec": None}
        sections = map_file_read(CAST_MAP_FILE)
        if profile != "default" and profile not in sections:
            raise VitaError(f"no profile [{profile}] in {CAST_MAP_FILE} (profiles: "
                            f"{', '.join(sorted(set(sections) | {'default'}))})")
        m = front_size_apply(map_build(sections, profile, CAST_MAP_FILE))
    m["spec"] = spec
    return m


def map_pack(m):
    return CAST_MAP_HDR.pack(CAST_MAP_VERSION, len(m["entries"]), m["longpress_ms"],
                             m["move"]) + b"".join(
        struct.pack("<BBBB", k, c, mods, m.get("front_size", 25) if key in MAP_FRONT else 0)
        for key, (k, c, mods) in zip(MAP_SOURCES, m["entries"]))


def map_print(m):
    print(f"map: {m['name']}")
    for key in MAP_SOURCES:
        print(f"  {key:<10} {m['text'].get(key, 'none'):<22} {MAP_LABELS[key]}")
    note = map_touchpad_note(m)
    if note:
        print(f"  note: {note}")
    print(f"  LONGPRESS_MS = {m['longpress_ms']}" +
          (" (no long press)" if not m["longpress_ms"] else "") +
          f", MOVE_THRESHOLD = {m['move']}, STICK_SPEED = {m.get('stick_speed', 20)}"
          f", GYRO_SPEED_X = {m.get('gyro_speed_x', 20)}"
          f", GYRO_SPEED_Y = {m.get('gyro_speed_y', 20)}"
          f", FRONT_SIZE = {m.get('front_size', 25)}" +
          (f" (set on the Vita; {m['front_size_file']} in the map file)"
           if m.get("front_size_file", m.get("front_size")) != m.get("front_size") else ""))


# ---- the app's menu (START + SELECT held for 1 s; protocol 9) ----
#
# The menu lists the map file's profiles: the runner sends their names
# (struct cast_profiles) and the app answers with an index through the
# plugin (cast_stats), so only this side reads the file. Its "Remember"
# switch keeps the profile in use for the next `cast start` without --map,
# and its "Corner size" row the profile's FRONT_SIZE, both in CAST_STATE_FILE:
# the map file is the user's own.

MSG_PROFILES = 6
CAST_PROTOCOL_MENU = 9
# version, count, current, flags, answer, refused, zone size, error
CAST_PROFILES = struct.Struct("<HBBBBBB120s")
CAST_PROFILES_VERSION, CAST_PROFILES_MAX, CAST_PROFILE_NAME = 1, 32, 32
CAST_PROFILE_NONE = 0xFF
CHOICE_REMEMBER_ON, CHOICE_REMEMBER_OFF = 0x40, 0x41
CHOICE_ZONE_SIZE = 0x80     # | FRONT_SIZE
CAST_STATE_FILE = os.path.join(os.path.dirname(CAST_MAP_FILE), "cast-state.json")
# What the desktop gave for the screen chosen under Wayland, so that the next
# cast doesn't ask: for wayland_grab.py.
CAST_SCREEN_FILE = os.path.join(os.path.dirname(CAST_MAP_FILE), "cast-screen")


def cast_kept_read():
    """What CAST_STATE_FILE holds; {} if it's missing or damaged."""
    try:
        with open(CAST_STATE_FILE) as f:
            st = json.load(f)
        return st if isinstance(st, dict) else {}
    except (OSError, ValueError):
        return {}


def cast_kept_write(**changes):
    st = {**cast_kept_read(), **changes}
    os.makedirs(os.path.dirname(CAST_STATE_FILE), exist_ok=True)
    tmp = CAST_STATE_FILE + ".tmp"
    with open(tmp, "w") as f:
        json.dump(st, f)
    os.replace(tmp, CAST_STATE_FILE)


def cast_remember_read():
    """{"remember": bool, "profile": name or None}; off if the file is
    missing or damaged."""
    st = cast_kept_read()
    profile = st.get("profile")
    return {"remember": st.get("remember") is True,
            "profile": profile if isinstance(profile, str) else None}


def cast_remember_write(remember, profile):
    cast_kept_write(remember=remember, profile=profile)


def front_sizes_read():
    """{profile: [the size set on the Vita, the map file's at that time]}"""
    _, lo, hi = MAP_NUMBERS["FRONT_SIZE"]
    sizes = cast_kept_read().get("front_sizes")
    return {k: v for k, v in (sizes.items() if isinstance(sizes, dict) else ())
            if isinstance(v, list) and len(v) == 2
            and all(type(n) is int and lo <= n <= hi for n in v)}


def front_size_write(profile, size, in_file):
    """Keeps PROFILE's size set on the Vita; the map file's own, or None,
    forgets it."""
    sizes = front_sizes_read()
    sizes.pop(profile, None)
    if size is not None and size != in_file:
        sizes[profile] = [size, in_file]
    cast_kept_write(front_sizes=sizes)


def front_size_apply(m):
    """Gives M, a profile of the map file, the size set on the Vita. The last
    change wins: if the file's FRONT_SIZE has changed since, that one."""
    m["front_size_file"] = m["front_size"]
    size, in_file = front_sizes_read().get(m["profile"], (None, None))
    if size is None:
        return m
    if in_file == m["front_size"]:
        m["front_size"] = size
    else:
        try:
            front_size_write(m["profile"], None, None)
        except OSError:
            pass
    return m


def map_zone_size(m):
    """The corners' size for the app's menu, 0 when it can't change there:
    no corner does anything, or the map isn't a profile."""
    used = any(e[0] != T_NONE for key, e in zip(MAP_SOURCES, m["entries"]) if key in MAP_FRONT)
    return m.get("front_size", 0) if used and map_profile_of(m) else 0


def remembered_profile():
    """The profile `cast start` takes without --map, or None for the usual
    one. A profile that's gone from the map file is only warned about."""
    st = cast_remember_read()
    if not st["remember"] or not st["profile"]:
        return None
    if st["profile"] not in map_profiles():
        print(f"warning: the remembered profile [{st['profile']}] isn't in {CAST_MAP_FILE} "
              "any more: default instead")
        return None
    return st["profile"]


def map_profiles():
    """The map file's profiles: default, then the others in the file's
    order. Only default without a file; VitaError if it can't be read."""
    if not os.path.exists(CAST_MAP_FILE):
        return ["default"]
    return list(dict.fromkeys(["default", *map_file_read(CAST_MAP_FILE)]))


def map_profile_of(m):
    """The map file's profile that map M is, or None (a file of its own,
    `map learn`'s)."""
    if m["spec"] is None:
        return "default"
    return m["profile"] if m["spec"].lower() == m["profile"] and m["spec"] != "learn" else None


def vita_ascii(text, size):
    """TEXT as the app's font can show it, NUL-terminated in SIZE bytes."""
    plain = unicodedata.normalize("NFKD", text)
    plain = "".join(c for c in plain if not unicodedata.combining(c))
    return plain.encode("ascii", "replace")[:size - 1]


def profiles_pack(names, current, remember, answer=0, error=None, zone_size=0):
    names = names[:CAST_PROFILES_MAX]
    index = names.index(current) if current in names else CAST_PROFILE_NONE
    return CAST_PROFILES.pack(CAST_PROFILES_VERSION, len(names), index, int(remember), answer,
                              int(error is not None), zone_size,
                              vita_ascii(error or "", 120)) + \
        b"".join(vita_ascii(n, CAST_PROFILE_NAME).ljust(CAST_PROFILE_NAME, b"\0") for n in names)


class ProfileMenu:
    """The runner's side of the app's menu."""

    def __init__(self, cast, seq):
        self.cast = cast
        self.answered = seq     # an earlier cast's choice isn't for this one
        self.names = ["default"]
        self.stamp = None

    @staticmethod
    def file_stamp():
        try:
            st = os.stat(CAST_MAP_FILE)
            return st.st_mtime_ns, st.st_size
        except OSError:
            return None

    def send(self, cur_map, answer=0, error=None):
        self.stamp = self.file_stamp()
        try:
            self.names = map_profiles()
        except VitaError as e:      # a line it can't read: the names it had
            print(f"profiles: {e}", flush=True)
        self.cast.send_msg(MSG_PROFILES, profiles_pack(
            self.names, map_profile_of(cur_map), cast_remember_read()["remember"], answer, error,
            map_zone_size(cur_map)))

    def check_file(self, cur_map):
        """New names when the map file changed."""
        if self.file_stamp() != self.stamp:
            self.send(cur_map)

    def note_profile(self, m):
        """The profile just changed to M's: the one to remember, if the
        switch is on."""
        profile = map_profile_of(m)
        if profile and cast_remember_read()["remember"]:
            cast_remember_write(True, profile)

    def resize(self, cur_map, size):
        """The profile in use with its corners' size changed, kept for the
        next casts."""
        _, lo, hi = MAP_NUMBERS["FRONT_SIZE"]
        if not map_zone_size(cur_map) or not lo <= size <= hi:
            raise VitaError(f"the corners' size can't be {size} % here")
        profile = map_profile_of(cur_map)
        in_file = map_load(profile, profile_only=True).get("front_size_file", size)
        front_size_write(profile, size, in_file)
        new_map = {**cur_map, "front_size": size, "front_size_file": in_file}
        self.cast.send_msg(MSG_INPUT_MAP, map_pack(new_map))
        print(f"map: {new_map['name']}, FRONT_SIZE {size} (set on the Vita)", flush=True)
        return new_map

    def poll(self, choice, cur_map):
        """Does what was picked in the menu and answers the app. Returns the
        new map, or None if it stays."""
        seq, what = choice
        if not seq or seq == self.answered:
            return None
        self.answered = seq
        new_map = error = None
        try:
            if what in (CHOICE_REMEMBER_ON, CHOICE_REMEMBER_OFF):
                on = what == CHOICE_REMEMBER_ON
                cast_remember_write(on, map_profile_of(cur_map) if on else None)
                print(f"menu: remember the profile: {'on' if on else 'off'}", flush=True)
            elif what >= CHOICE_ZONE_SIZE:
                new_map = self.resize(cur_map, what - CHOICE_ZONE_SIZE)
            elif what >= len(self.names):
                raise VitaError("this profile isn't in the map file any more")
            elif cur_map["spec"] == "learn":
                raise VitaError("vitactl.py map learn is running on the PC")
            else:
                new_map = map_load(self.names[what], profile_only=True)
                self.cast.send_msg(MSG_INPUT_MAP, map_pack(new_map))
                print(f"map: {new_map['name']} (picked on the Vita)", flush=True)
                self.note_profile(new_map)
        except (VitaError, OSError) as e:
            # The file's name is enough on the Vita's screen.
            error = str(e).replace(os.path.dirname(CAST_MAP_FILE) + os.sep, "")
            print(f"menu: {e}", flush=True)
        self.send(new_map or cur_map, seq, error)
        return new_map


# The text typed on the Vita's keyboard (target KEYBOARD) reaches the PC as
# key presses, which the PC reads through its own layout: the app types
# each character with the key this table gives (CAST_MSG_KEYMAP, sent with
# the map). Keys by their Linux names (US positions), each with its levels:
# plain, Shift, AltGr, Shift+AltGr, as in /usr/share/X11/xkb/symbols (fr:
# "basic", with what it takes from "latin" and "pc"). dead_* are dead keys:
# with one, the app types ê as ^ then e.
MSG_KEYMAP = 5
CAST_KEYMAP_VERSION = 1
CAST_KEYMAP_MAX = 512
KEYMAP_ENTRY = struct.Struct("<HBBBBH")     # ch, usage, mods, dead usage, dead mods
KEYMAP_LEVEL_MODS = (0, 0x02, 0x40, 0x42)   # none, left Shift, AltGr (right Alt), both
KEYMAP_DEAD = {     # dead key: (combining mark, the character it types before a space)
    "dead_circumflex": ("̂", "^"), "dead_diaeresis": ("̈", "¨"),
    "dead_grave": ("̀", "`"), "dead_acute": ("́", "´"),
    "dead_tilde": ("̃", "~"),
}
KEYMAP_LAYOUTS = {
    "us": {
        "KEY_GRAVE": "`~", "KEY_1": "1!", "KEY_2": "2@", "KEY_3": "3#", "KEY_4": "4$",
        "KEY_5": "5%", "KEY_6": "6^", "KEY_7": "7&", "KEY_8": "8*", "KEY_9": "9(",
        "KEY_0": "0)", "KEY_MINUS": "-_", "KEY_EQUAL": "=+",
        **{f"KEY_{c}": c.lower() + c for c in "ABCDEFGHIJKLMNOPQRSTUVWXYZ"},
        "KEY_LEFTBRACE": "[{", "KEY_RIGHTBRACE": "]}", "KEY_SEMICOLON": ";:",
        "KEY_APOSTROPHE": "'\"", "KEY_BACKSLASH": "\\|", "KEY_COMMA": ",<",
        "KEY_DOT": ".>", "KEY_SLASH": "/?",
    },
    "fr": {
        "KEY_GRAVE": "²~¬¬", "KEY_1": "&1¹¡", "KEY_2": "é2~⅛", "KEY_3": "\"3#£",
        "KEY_4": "'4{$", "KEY_5": "(5[⅜", "KEY_6": "-6|⅝", "KEY_7": "è7`⅞",
        "KEY_8": "_8\\™", "KEY_9": "ç9^±", "KEY_0": "à0@°", "KEY_MINUS": ")°]¿",
        "KEY_EQUAL": ("=", "+", "}", None),
        "KEY_Q": "aAæÆ", "KEY_W": "zZ«<", "KEY_E": "eE€¢", "KEY_R": "rR¶®",
        "KEY_T": "tTŧŦ", "KEY_Y": "yY←¥", "KEY_U": "uU↓↑", "KEY_I": "iI→ı",
        "KEY_O": "oOøØ", "KEY_P": "pPþÞ",
        "KEY_LEFTBRACE": ("dead_circumflex", "dead_diaeresis", "dead_diaeresis", None),
        "KEY_RIGHTBRACE": ("$", "£", "¤", None),
        "KEY_A": "qQ@Ω", "KEY_S": "sSßẞ", "KEY_D": "dDðÐ", "KEY_F": "fFđª",
        "KEY_G": "gGŋŊ", "KEY_H": "hHħĦ", "KEY_J": ("j", "J", None, None),
        "KEY_K": "kKĸ&", "KEY_L": "lLłŁ", "KEY_SEMICOLON": "mMµº",
        "KEY_APOSTROPHE": ("ù", "%", "dead_circumflex", None),
        "KEY_BACKSLASH": ("*", "µ", "dead_grave", None), "KEY_102ND": "<>|¦",
        "KEY_Z": "wWłŁ", "KEY_X": "xX»>", "KEY_C": "cC¢©", "KEY_V": "vV„‚",
        "KEY_B": "bB“‘", "KEY_N": "nN”’", "KEY_M": (",", "?", "dead_acute", None),
        "KEY_COMMA": ";.•×", "KEY_DOT": ":/·÷", "KEY_SLASH": ("!", "§", None, None),
    },
}


def keymap_table(layout):
    """{character: (usage, mods, dead usage, dead mods)} for a layout of
    KEYMAP_LAYOUTS. The plainest way to type each character wins: a lower
    level, then a key of its own over a dead key."""
    table, dead = {}, {}
    for ch, name in ((" ", "KEY_SPACE"), ("\n", "KEY_ENTER"), ("\t", "KEY_TAB")):
        table[ch] = (KEYS[name][1], 0, 0, 0)
    for level, mods in enumerate(KEYMAP_LEVEL_MODS):
        for name, levels in KEYMAP_LAYOUTS[layout].items():
            sym = levels[level] if level < len(levels) else None
            if not sym:
                continue
            usage = KEYS[name][1]
            if sym in KEYMAP_DEAD:
                dead.setdefault(sym, (usage, mods))
            else:
                table.setdefault(sym, (usage, mods, 0, 0))
    for sym, (dusage, dmods) in dead.items():
        mark, spacing = KEYMAP_DEAD[sym]
        table.setdefault(spacing, (KEYS["KEY_SPACE"][1], 0, dusage, dmods))
        for base in "ACEINOUYaceinouy":
            composed = unicodedata.normalize("NFC", base + mark)
            if len(composed) == 1 and base in table:
                usage, mods = table[base][:2]
                table.setdefault(composed, (usage, mods, dusage, dmods))
    return table


def keymap_pack(layout):
    entries = [KEYMAP_ENTRY.pack(ord(ch), *keys, 0)
               for ch, keys in keymap_table(layout).items() if ord(ch) < 0x10000]
    entries = entries[:CAST_KEYMAP_MAX]
    return struct.pack("<HH", CAST_KEYMAP_VERSION, len(entries)) + b"".join(entries)


def command_output(*cmd):
    try:
        return subprocess.run(cmd, capture_output=True, text=True, timeout=5,
                              stdin=subprocess.DEVNULL).stdout
    except (OSError, subprocess.SubprocessError):
        return ""


def xkb_fields(text, *names):
    """The first value after each name at the start of a line, "" without one."""
    found = [re.search(rf"^\s*{re.escape(n)}[ \t]*([^,\s]*)", text, re.M) for n in names]
    return [m.group(1) if m else "" for m in found]


def wayland_layout():
    """(layout, variant) from the desktop's own settings, else the system's:
    setxkbmap asks Xwayland, which says us whatever the desktop uses."""
    desktop = os.environ.get("XDG_CURRENT_DESKTOP", "").lower()
    for name in ("cinnamon", "gnome"):
        if name in desktop:
            # [('xkb', 'fr+bepo'), ('xkb', 'us')]
            m = re.search(r"\('xkb', '([^'+]+)\+?([^']*)'\)", command_output(
                "gsettings", "get", f"org.{name}.desktop.input-sources", "sources"))
            if m:
                return m.groups()
    if "kde" in desktop:
        text = read_sysfs(os.path.expanduser("~/.config/kxkbrc"))
        layout, variant = xkb_fields(text, "LayoutList=", "VariantList=")
        if layout and re.search(r"^Use=true", text, re.M):
            return layout, variant
    return xkb_fields(command_output("localectl", "status"), "X11 Layout:", "X11 Variant:")


def keymap_layout(want=None):
    """The PC's layout for the Vita's keyboard: want (--kbd-layout), else the
    desktop's first. A layout without a table types as us, with a warning; so
    does a variant (e.g. fr(bepo)), as its base."""
    if want:
        if want not in KEYMAP_LAYOUTS:
            raise VitaError(f"--kbd-layout: {' or '.join(KEYMAP_LAYOUTS)}")
        return want
    layout, variant = wayland_layout() if on_wayland() else xkb_fields(
        command_output("setxkbmap", "-query"), "layout:", "variant:")
    if layout not in KEYMAP_LAYOUTS:
        print(f"warning: keyboard layout {layout or '(unknown)'} has no table: the Vita's "
              "keyboard types as on a US keyboard (--kbd-layout to choose)", file=sys.stderr)
        return "us"
    if variant:
        print(f"warning: keyboard layout {layout}({variant}): the Vita's keyboard types "
              f"as on plain {layout}", file=sys.stderr)
    return layout


def map_file_ensure():
    """The map file, from the example the first time."""
    if not os.path.exists(CAST_MAP_FILE):
        os.makedirs(os.path.dirname(CAST_MAP_FILE), exist_ok=True)
        try:
            shutil.copyfile(CAST_MAP_EXAMPLE, CAST_MAP_FILE)
        except OSError:
            with open(CAST_MAP_FILE, "w") as f:
                f.write("[default]\n")
        print(f"wrote {CAST_MAP_FILE}")
    return CAST_MAP_FILE


def map_file_set(path, profile, values):
    """Sets lines of [profile] (value None: removes the line), keeping the
    rest of the file, comments included; adds the section if missing."""
    with open(path) as f:
        lines = f.read().splitlines()
    start = end = None      # the section's header line and the line after it
    for i, raw in enumerate(lines):
        m = re.fullmatch(r"\s*\[\s*([\w.-]+)\s*\]\s*(#.*)?", raw)
        if m:
            if start is not None:
                end = i
                break
            if m.group(1).lower() == profile:
                start = i
    if start is None:
        while lines and not lines[-1].strip():
            lines.pop()
        lines += ["", f"[{profile}]"]
        start, end = len(lines) - 1, len(lines)
    elif end is None:
        end = len(lines)
    for key, value in values.items():
        for i in range(start + 1, end):
            if re.match(rf"\s*{re.escape(key)}\s*=", lines[i], re.I):
                if value is None:
                    del lines[i]
                    end -= 1
                else:
                    lines[i] = f"{key} = {value}"
                break
        else:
            if value is None:
                continue
            at = end
            while at > start + 1 and not lines[at - 1].strip():
                at -= 1
            lines.insert(at, f"{key} = {value}")
            end += 1
    tmp = path + ".tmp"
    with open(tmp, "w") as f:
        f.write("\n".join(lines) + "\n")
    os.replace(tmp, path)


def map_send_request(m):
    """Hands map M to the running cast; returns once it's sent (or times out)."""
    pid = cast_pid()
    if not pid:
        raise VitaError("cast not running (vitactl.py cast start)")
    tmp = state_file("cast-map.req.tmp")
    with open(tmp, "w") as f:
        json.dump(m, f)
    os.replace(tmp, state_file("cast-map.req"))
    os.kill(pid, signal.SIGUSR1)
    for _ in range(30):
        time.sleep(0.1)
        if not os.path.exists(state_file("cast-map.req")):
            return True
    return False


def cast_state():
    try:
        with open(state_file("cast.json")) as f:
            return json.load(f)
    except (OSError, ValueError):
        return {}


def cmd_cast_map(args):
    if args and args[0] == "--show":
        if len(args) > 1:
            map_print(map_load(args[1]))
        elif cast_pid() and cast_state().get("map"):
            map_print(cast_state()["map"])
        else:
            map_print(map_load(None))
        return
    if len(args) != 1:
        raise VitaError("usage: cast map PROFILE|FILE | cast map --show [PROFILE|FILE]")
    m = map_load(args[0])
    m["remember"] = True        # if the menu's switch is on
    if not map_send_request(m):
        raise VitaError("the cast didn't take the map within 3 s (cast.log may say why)")
    print(f"cast: map {m['name']} sent")
    note = map_touchpad_note(m)
    if note:
        print(f"note: {note}")


# `map learn`: a map that gives every control its own gamepad button, so
# the gamepad (js) tells which one was pressed.
LEARN_PAD = {"CROSS": 0, "CIRCLE": 1, "TRIANGLE": 2, "SQUARE": 3, "L": 4, "R": 5,
             "SELECT": 6, "START": 7, "REAR_UL": 8, "REAR_UR": 9, "REAR_LL": 10,
             "REAR_LR": 11, "LONGPRESS": 12, "PS": 13}
BTN_SOUTH, ABS_HAT0X, ABS_HAT0Y = 0x130, 0x10, 0x11
JS_EVENT = struct.Struct("<IhBB")


def learn_map():
    entries = []
    for key in MAP_SOURCES:
        if key in LEARN_PAD:
            entries.append((T_PAD, LEARN_PAD[key], 0))
        elif key in ("UP", "DOWN", "LEFT", "RIGHT"):
            entries.append((T_HAT, HAT_TARGETS[f"HAT_{key}"], 0))
        else:
            entries.append((T_NONE, 0, 0))   # sticks and touch quiet while learning
    return {"name": "learn", "profile": "learn", "spec": "learn", "entries": entries,
            "text": {k: map_target_name(*e, source=k) for k, e in zip(MAP_SOURCES, entries)},
            "longpress_ms": MAP_NUMBERS["LONGPRESS_MS"][0], "move": MAP_NUMBERS["MOVE_THRESHOLD"][0],
            "stick_speed": MAP_NUMBERS["STICK_SPEED"][0],
            "gyro_speed_x": MAP_NUMBERS["GYRO_SPEED_X"][0],
            "gyro_speed_y": MAP_NUMBERS["GYRO_SPEED_Y"][0],
            "front_size": MAP_NUMBERS["FRONT_SIZE"][0]}


def find_vita_js():
    """The Vita gamepad's /dev/input/js*, with its button and axis maps:
    the Wi-Fi cast's when the cast runs over Wi-Fi."""
    phys = CAST_HID_PHYS if cast_state().get("link") == "wifi" else None
    for path in sorted(glob.glob("/dev/input/js*")):
        dev = os.path.realpath(f"/sys/class/input/{os.path.basename(path)}/device")
        if not vita_pad_phys_ok(dev, phys):
            continue
        try:
            fd = os.open(path, os.O_RDONLY | os.O_NONBLOCK)
        except OSError:
            continue
        try:
            name = array.array("B", bytes(128))
            fcntl.ioctl(fd, (2 << 30) | (128 << 16) | (ord("j") << 8) | 0x13, name)
            if name.tobytes().split(b"\0")[0] != b"SONY PSVita":
                os.close(fd)
                continue
            axes = array.array("B", bytes(64))
            fcntl.ioctl(fd, (2 << 30) | (64 << 16) | (ord("j") << 8) | 0x32, axes)
            buttons = array.array("H", bytes(1024))
            fcntl.ioctl(fd, (2 << 30) | (1024 << 16) | (ord("j") << 8) | 0x34, buttons)
            return fd, list(buttons), list(axes)
        except OSError:
            os.close(fd)
    raise VitaError("no SONY PSVita gamepad in /dev/input/js* (cast running, app in front, "
                    "plugin build 153+?)")


def learn_wait_control(fd, buttons, axes):
    """The next Vita control pressed, by name."""
    by_bit = {bit: key for key, bit in LEARN_PAD.items()}
    while True:
        select.select([fd], [], [])
        try:
            data = os.read(fd, JS_EVENT.size * 32)
        except BlockingIOError:
            continue
        for off in range(0, len(data) - JS_EVENT.size + 1, JS_EVENT.size):
            _, value, typ, num = JS_EVENT.unpack_from(data, off)
            if typ & 0x80 or not value:
                continue
            if typ == 1 and num < len(buttons) and buttons[num] - BTN_SOUTH in by_bit:
                return by_bit[buttons[num] - BTN_SOUTH]
            if typ == 2 and num < len(axes) and axes[num] in (ABS_HAT0X, ABS_HAT0Y):
                if axes[num] == ABS_HAT0X:
                    return "RIGHT" if value > 0 else "LEFT"
                return "DOWN" if value > 0 else "UP"


def xi_events(proc):
    """(type, detail) of each raw XI2 event `xinput test-xi2 --root` prints:
    13 key press, 14 key release, 15 button press."""
    typ = None
    for line in proc.stdout:
        m = re.match(r"EVENT type (\d+)", line)
        if m:
            typ = int(m.group(1))
            continue
        m = re.match(r"\s+detail: (\d+)", line)
        if m and typ in (13, 14, 15):
            yield typ, int(m.group(1))
            typ = None


class XiEvents:
    """xi_events read by a thread, each with the time it came: map learn
    keeps only those after the Vita's control. Read straight from the pipe,
    a touchpad tap made while it waited for the control became that
    control's target (twice START = MOUSE_LEFT, 2026-12-15, C14)."""

    def __init__(self, proc):
        import queue
        self.q = queue.Queue()
        threading.Thread(target=self._run, args=(proc,), daemon=True).start()

    def _run(self, proc):
        for ev in xi_events(proc):
            self.q.put((time.monotonic(), ev))
        self.q.put(None)

    def after(self, since):
        """The events that came at `since` or later; the end of xinput ends it."""
        while True:
            item = self.q.get()
            if item is None:
                self.q.put(None)    # for the next control too
                return
            if item[0] >= since:
                yield item[1]


def learn_wait_target(events):
    """The next key, combination or mouse button on the PC, as a target
    name; "" keeps the current target (Enter), "none" (Backspace)."""
    held = []
    for typ, detail in events:
        if typ == 15:
            target = {1: "MOUSE_LEFT", 2: "MOUSE_MIDDLE", 3: "MOUSE_RIGHT"}.get(detail)
            if target:
                return target
            continue
        name = KEY_BY_CODE.get(detail - 8)
        if typ == 13:
            if name in KEY_MODIFIERS:
                if name not in held:
                    held.append(name)
                continue
            if name is None:
                print(f"  (X key code {detail} has no name here: write it in the file)")
                continue
            if not held and name == "KEY_ENTER":
                return ""
            if not held and name == "KEY_BACKSPACE":
                return "none"
            if name == "KEY_C" and held in (["KEY_LEFTCTRL"], ["KEY_RIGHTCTRL"]):
                raise KeyboardInterrupt     # Ctrl+C, also seen here: stop
            return "+".join(sorted(held, key=list(KEY_MODIFIERS).index) + [name])
        if typ == 14 and name in held:     # modifiers alone
            return "+".join(sorted(held, key=list(KEY_MODIFIERS).index))
    raise VitaError("xinput test-xi2 stopped")


def cmd_map_learn(args):
    profile = (args[0] if args else "default").lower()
    if not cast_pid():
        raise VitaError("map learn needs a cast running (vitactl.py cast start) with "
                        "VitaSync Cast in front")
    path = map_file_ensure()
    sections = map_file_read(path)
    current = map_build(sections, profile, path)
    before = cast_state().get("map") or {}
    restore = before.get("spec") if before.get("spec") != "learn" else None
    fd, buttons, axes = find_vita_js()
    try:
        xi = subprocess.Popen(["xinput", "test-xi2", "--root"], stdout=subprocess.PIPE,
                              stderr=subprocess.DEVNULL, text=True, bufsize=1)
    except OSError as e:
        os.close(fd)
        raise VitaError(f"xinput: {e.strerror}")
    tty = None
    if sys.stdin.isatty():
        import termios
        tty = termios.tcgetattr(sys.stdin)
        quiet = termios.tcgetattr(sys.stdin)
        quiet[3] &= ~(termios.ECHO | termios.ICANON)
        termios.tcsetattr(sys.stdin, termios.TCSANOW, quiet)
    changed = 0
    try:
        if not map_send_request(learn_map()):
            raise VitaError("the cast didn't take the learning map")
        print(f"Learning profile [{profile}] of {path}. Ctrl+C when done.")
        print("(Only what the PC can press is learnt here: TOUCHPAD_CLICK, the gyro, "
              "the touchpad and the front screen's corners go in with `map edit` or the "
              "file.)")
        events = XiEvents(xi)
        while True:
            while select.select([fd], [], [], 0)[0]:    # what came meanwhile
                os.read(fd, 4096)
            print("Waiting for a control on the Vita: a button, the D-pad, a rear "
                  "touchpad corner, or a finger held still on the screen…", flush=True)
            key = learn_wait_control(fd, buttons, axes)
            since = time.monotonic()    # the PC's events before it aren't for it
            label = "" if MAP_LABELS[key] == key else f" ({MAP_LABELS[key]})"
            print(f"{key}{label}: now {current['text'][key]}. Waiting for the PC: press "
                  "a key, a combination or a mouse button (Enter keeps it, "
                  "Backspace: none)", flush=True)
            target = learn_wait_target(events.after(since))
            if target:
                map_file_set(path, profile, {key: target})
                current["text"][key] = target
                changed += 1
                print(f"  {key} = {target}")
            else:
                print(f"  kept {current['text'][key]}")
    except KeyboardInterrupt:
        print()
    finally:
        if tty:
            termios.tcflush(sys.stdin, termios.TCIFLUSH)
            termios.tcsetattr(sys.stdin, termios.TCSANOW, tty)
        xi.terminate()
        os.close(fd)
        try:
            m = map_load(restore)
            map_send_request(m)
            print(f"cast: map {m['name']} back")
        except VitaError as e:
            print(f"vitactl: {e}", file=sys.stderr)
    print(f"{changed} line(s) changed in [{profile}]" +
          ("" if restore == profile or (restore is None and profile == "default")
           else f"; vitactl.py cast map {profile} uses it"))


def cmd_map_edit(args):
    try:
        import vitamap
    except ImportError as e:
        raise VitaError(f"map edit needs GTK 3 for Python (PyGObject): {e}")
    vitamap.run(sys.modules[__name__], (args[0] if args else "default").lower())


# ---- dispatch ----

def run_command(argv):
    if not argv:
        raise VitaError("no command; see vitactl.py --help")
    cmd, args = argv[0].lower(), argv[1:]
    if cmd in INPUT_COMMANDS:
        log_input(argv)
    if cmd in FILE_COMMANDS:
        run_file_command(cmd, args)
        return
    if cmd == "version":
        print_versions(read_versions())
        return
    if cmd == "cast":
        sub = args[0] if args else ""
        if sub == "--bench":
            cmd_cast_bench(float(args[1]) if len(args) > 1 else 10.0)
        elif sub == "start":
            cmd_cast_start(args[1:])
        elif sub == "stop":
            cmd_cast_stop()
        elif sub == "map":
            cmd_cast_map(args[1:])
        elif sub == "pair":
            cmd_cast_pair(args[1:])
        elif sub == "unpair":
            cmd_cast_unpair(args[1:])
        elif sub == "measure" and len(args) == 1:
            cmd_cast_measure()
        elif sub == "_run" and len(args) == 2:
            cast_run(json.loads(args[1]))
        elif sub == "_drop" and len(args) == 1:
            cmd_cast_drop()
        else:
            raise VitaError("usage: cast start [--test | FILE | WxH+X+Y] [--usb | --wifi | "
                            "--vita IP] [--fps N] "
                            "[--bitrate 8M] [--encoder x264|vaapi] [--qp N] [--no-sound] "
                            "[--no-default-sink | --also-local] [--av-offset MS] "
                            "[--map PROFILE|FILE] "
                            "[--kbd-layout fr|us] | "
                            "cast stop | cast pair [--vita IP | --list] | "
                            "cast unpair VITA_ID|IP|--all | "
                            "cast map PROFILE|FILE | cast map --show [PROFILE|FILE] | "
                            "cast measure | cast --bench [SECONDS]")
        return
    if cmd == "map":
        sub = args[0] if args else ""
        if sub == "learn" and len(args) <= 2:
            cmd_map_learn(args[1:])
        elif sub == "edit" and len(args) <= 2:
            cmd_map_edit(args[1:])
        else:
            raise VitaError("usage: map learn [PROFILE] | map edit [PROFILE]")
        return
    if cmd == "watch":
        sub = args[0] if args else ""
        if sub == "start":
            rest, size, audio = args[1:], "960x544", False
            while rest:
                if rest[0] == "--size" and len(rest) >= 2:
                    size, rest = rest[1], rest[2:]
                elif rest[0] == "--audio":
                    audio, rest = True, rest[1:]
                else:
                    raise VitaError("usage: watch start [--size WxH] [--audio]")
            watch_start(size, audio)
        elif sub == "stop":
            watch_stop()
        elif sub == "status":
            print(watch_state())
        elif sub == "_run" and len(args) == 3:
            watch_run(args[1], args[2] == "1")
        else:
            raise VitaError("usage: watch start [--size WxH] [--audio] | stop | status")
    elif cmd == "press":
        cmd_press(args, 150)
    elif cmd == "hold":
        cmd_press(args, None)
    elif cmd == "stick":
        cmd_stick(args)
    elif cmd == "touch":
        cmd_touch(args)
    elif cmd == "touch2":
        cmd_touch2(args)
    elif cmd == "swipe":
        cmd_swipe(args)
    elif cmd == "pinch":
        cmd_pinch(args)
    elif cmd == "shot":
        if len(args) != 1:
            raise VitaError("usage: shot NAME")
        shot(args[0])
    elif cmd == "record":
        cmd_record(args)
    elif cmd == "analyze":
        if len(args) != 1:
            raise VitaError("usage: analyze FILE.mkv")
        analyze(args[0])
    elif cmd == "kill":
        cmd_kill()
    elif cmd == "status":
        cmd_status()
    elif cmd == "wait":
        if len(args) != 1:
            raise VitaError("usage: wait ms")
        time.sleep(parse_ms(args[0]))
    elif cmd == "run":
        if len(args) != 1:
            raise VitaError("usage: run FILE")
        run_file(args[0])
    else:
        raise VitaError(f"unknown command {cmd!r}; see vitactl.py --help")


def run_file(path):
    try:
        with open(path) as f:
            lines = f.readlines()
    except OSError as e:
        raise VitaError(f"cannot read {path}: {e.strerror}")
    for num, line in enumerate(lines, 1):
        words = shlex.split(line, comments=True)
        if not words:
            continue
        if words[0].lower() == "run":
            raise VitaError(f"{path}:{num}: run inside run is not supported")
        print(f"> {' '.join(words)}")
        try:
            run_command(words)
        except VitaError as e:
            raise VitaError(f"{path}:{num}: {e}")


def main():
    if len(sys.argv) < 2 or sys.argv[1] in ("-h", "--help", "help"):
        print(__doc__.strip())
        return 0
    if sys.argv[1] == "--version":
        sys.argv[1] = "version"
    try:
        run_command(sys.argv[1:])
    except VitaError as e:
        print(f"vitactl: {e}", file=sys.stderr)
        return 1
    except KeyboardInterrupt:
        return 130
    return 0


if __name__ == "__main__":
    sys.exit(main())
