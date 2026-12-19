#!/usr/bin/env python3
"""Grabs a Wayland desktop's screen for `vitactl.py cast start`, which starts it.

wayland_grab.py FPS WIDTH HEIGHT VIDEO_FD STATUS_FD TOKEN_FILE [TIMES_FD]

Asks the desktop for a screen (the ScreenCast portal), reads it from PipeWire
with GStreamer, scales it to fit WIDTHxHEIGHT with bars, and writes raw I420
pictures to VIDEO_FD, FPS a second. The approval is remembered in TOKEN_FILE:
without it, the desktop asks which screen to share.

On TIMES_FD, for each picture written, its number from 0 (u64) and when the
desktop gave it (time.time(), a double; 0: the last one, sent again).

On STATUS_FD, one line each:
  asking          the desktop waits for the user's choice
  ready WxH NAME  the pictures start
  error TEXT      it stops there
  closed TEXT     sharing ended after ready

Apart from vitactl.py, which only needs Python's own modules: this needs gi
(PyGObject), GStreamer and its PipeWire plugin.
"""
import os
import signal
import struct
import sys
import threading
import time

BUS_NAME = "org.freedesktop.portal.Desktop"
BUS_PATH = "/org/freedesktop/portal/desktop"
SCREENCAST = "org.freedesktop.portal.ScreenCast"
MONITOR, CURSOR_DRAWN, UNTIL_REVOKED = 1, 2, 2     # the portal's values
ANSWER_S = 60           # for the user to choose
ASKING_S = 1.0          # no answer by then: the desktop is asking the user
PACKAGES = ("Debian, Ubuntu, Mint: python3-gi gir1.2-gst-plugins-base-1.0 gstreamer1.0-pipewire; "
            "Fedora: python3-gobject gstreamer1-plugins-base pipewire-gstreamer")


class GrabError(Exception):
    pass


class Stopped(Exception):
    pass


class Status:
    def __init__(self, fd):
        self.fd = fd

    def say(self, word, text=""):
        try:
            os.write(self.fd, f"{word} {text}".strip().replace("\n", " ").encode() + b"\n")
        except OSError:
            pass        # vitactl.py is gone


class Portal:
    """One ScreenCast session. It lasts as long as this process's D-Bus
    connection."""

    def __init__(self, gio, glib, status, stop):
        self.gio, self.glib, self.status, self.stop = gio, glib, status, stop
        self.calls = 0
        self.closed = False
        try:
            self.bus = gio.bus_get_sync(gio.BusType.SESSION)
            self.bus.call_sync(BUS_NAME, BUS_PATH, "org.freedesktop.DBus.Properties", "Get",
                               glib.Variant("(ss)", (SCREENCAST, "version")), None, 0, 10000, None)
        except glib.Error:
            raise GrabError("this desktop doesn't let programs read its screen under Wayland "
                            "(no ScreenCast portal): log in to an X11 session, or cast a video "
                            "file (cast start FILE) or the test pattern (--test)")

    def call(self, method, signature, args, options, wait=10):
        """Calls the method and waits for its Response signal."""
        v = self.glib.Variant
        self.calls += 1
        token = f"vitasync{os.getpid()}_{self.calls}"
        sender = self.bus.get_unique_name()[1:].replace(".", "_")
        path = f"{BUS_PATH}/request/{sender}/{token}"
        answer = []
        sub = self.bus.signal_subscribe(
            BUS_NAME, "org.freedesktop.portal.Request", "Response", path, None, 0,
            lambda *a: answer.append(a[5].unpack()))
        try:
            self.bus.call_sync(BUS_NAME, BUS_PATH, SCREENCAST, method,
                               v(signature, (*args, dict(options, handle_token=v("s", token)))),
                               None, 0, 10000, None)
            t0, asking = time.monotonic(), False
            while not answer:
                waited = time.monotonic() - t0
                if self.stop or waited > wait:
                    try:    # takes the desktop's window away
                        self.bus.call_sync(BUS_NAME, path, "org.freedesktop.portal.Request",
                                           "Close", None, None, 0, 2000, None)
                    except self.glib.Error:
                        pass
                    if self.stop:
                        raise Stopped
                    raise GrabError("no screen was chosen" if method == "Start" else
                                    f"the desktop didn't answer ({method})")
                if method == "Start" and waited > ASKING_S and not asking:
                    asking = True
                    self.status.say("asking")
                if not self.glib.MainContext.default().iteration(False):
                    time.sleep(0.01)
        finally:
            self.bus.signal_unsubscribe(sub)
        code, results = answer[0]
        if code:
            raise GrabError("sharing the screen was refused on the desktop" if code == 1 else
                            f"the desktop gave up ({method}, {code})")
        return results

    def open(self, token_file):
        """(PipeWire's file descriptor, node, size, name) of the screen chosen."""
        v = self.glib.Variant
        session = self.call("CreateSession", "(a{sv})", (), {
            "session_handle_token": v("s", f"vitasync{os.getpid()}")})["session_handle"]
        self.bus.signal_subscribe(BUS_NAME, "org.freedesktop.portal.Session", "Closed", session,
                                  None, 0, lambda *a: setattr(self, "closed", True))
        options = {"types": v("u", MONITOR), "cursor_mode": v("u", CURSOR_DRAWN),
                   "persist_mode": v("u", UNTIL_REVOKED)}
        token = read_token(token_file)
        if token:
            options["restore_token"] = v("s", token)
        self.call("SelectSources", "(oa{sv})", (session,), options)
        results = self.call("Start", "(osa{sv})", (session, ""), {}, ANSWER_S)
        if not results.get("streams"):
            raise GrabError("the desktop shared no screen")
        node, about = results["streams"][0]
        # KDE can offer a new, empty virtual screen too, though only real ones
        # are asked for. That choice must not be remembered.
        if about.get("source_type", MONITOR) != MONITOR:
            raise GrabError("that was a virtual screen or a window: start again, and choose a "
                            "real screen")
        if results.get("restore_token"):
            write_token(token_file, results["restore_token"])
        reply, fds = self.bus.call_with_unix_fd_list_sync(
            BUS_NAME, BUS_PATH, SCREENCAST, "OpenPipeWireRemote",
            v("(oa{sv})", (session, {})), None, 0, 10000, None, None)
        return fds.get(reply.unpack()[0]), node, about.get("mapping_id", "")


def read_token(path):
    try:
        with open(path) as f:
            return f.read().strip()
    except OSError:
        return ""


def write_token(path, token):
    """Used once: each start gives the next one."""
    os.makedirs(os.path.dirname(path), exist_ok=True)
    tmp = path + ".tmp"
    with open(os.open(tmp, os.O_WRONLY | os.O_CREAT | os.O_TRUNC, 0o600), "w") as f:
        f.write(token)
    os.replace(tmp, path)


class Times:
    """What TIMES_FD gets. A full pipe (nobody reads it) is left alone."""

    def __init__(self, fd, pipeline):
        self.fd, self.pipeline, self.n = fd, pipeline, 0
        if fd is not None:
            os.set_blocking(fd, False)

    def grabbed(self, sample):
        """When the desktop gave this picture: PipeWire stamps it, and the
        scaling comes after."""
        now = time.time()
        clock, pts = self.pipeline.get_clock(), sample.get_buffer().pts
        if clock:
            age = (clock.get_time() - self.pipeline.get_base_time() - pts) / 1e9
            if 0 <= age < 0.5:
                return now - age
        return now

    def wrote(self, at):
        if self.fd is not None:
            try:
                os.write(self.fd, struct.pack("<Qd", self.n, at))
            except OSError:
                pass
        self.n += 1


def picture(sample):
    buf = sample.get_buffer()
    return buf.extract_dup(0, buf.get_size())


def write_all(fd, data):
    view = memoryview(data)
    while view:
        view = view[os.write(fd, view):]


def feed(sink, second, last, fps, fd, stop, failed, times):
    """Passes each new picture on as it comes, at most fps a second, and
    repeats the last one when none comes: a still screen may send nothing,
    and the cast needs a steady rate."""
    period = 1 / fps
    slack = period / 2
    due = time.monotonic()
    at = 0.0            # when the picture to write was grabbed; 0 once it's written
    try:
        times.wrote(at)
        write_all(fd, last)
        while not stop:
            wait = max(0.0, due + slack - time.monotonic())
            sample = sink.try_pull_sample(int(wait * second))
            now = time.monotonic()
            if sample:
                last, at = picture(sample), times.grabbed(sample)
                if now < due - slack:
                    continue        # too early: kept, in case nothing newer comes
            times.wrote(at)
            at = 0.0
            write_all(fd, last)
            due = max(due + period, now + slack)
    except OSError:
        pass                        # the reader is gone
    failed.append(1)


def main():
    fps, width, height, video_fd, status_fd = (int(a) for a in sys.argv[1:6])
    token_file = sys.argv[6]
    times_fd = int(sys.argv[7]) if len(sys.argv) > 7 else None
    status = Status(status_fd)
    stop = []
    for sig in (signal.SIGTERM, signal.SIGINT):
        signal.signal(sig, lambda *a: stop.append(1))
    pipeline = None
    try:
        try:
            import gi
            gi.require_version("Gst", "1.0")
            gi.require_version("GstApp", "1.0")
            from gi.repository import Gio, GLib, Gst, GstApp    # noqa: F401 (try_pull_sample)
        except (ImportError, ValueError) as e:
            raise GrabError(f"casting a Wayland screen needs more packages ({e}). {PACKAGES}")
        Gst.init(None)
        for element in ("pipewiresrc", "videoconvertscale", "appsink"):
            if not Gst.ElementFactory.find(element):
                raise GrabError(f"casting a Wayland screen needs GStreamer's {element}. "
                                f"{PACKAGES}")
        portal = Portal(Gio, GLib, status, stop)
        fd, node, name = portal.open(token_file)
        # video/x-raw alone: pictures in plain memory. 3840x2160 comes at 60 a
        # second that way on a Radeon RX 7800 XT (2026-12-13). bt601: what
        # ffmpeg makes of an X11 screen, and GStreamer's own choice at this
        # size so far; said, in case that changes.
        pipeline = Gst.parse_launch(
            f"pipewiresrc name=src fd={fd} path={node} ! video/x-raw ! "
            "videoconvertscale add-borders=true n-threads=4 ! "
            f"video/x-raw,format=I420,width={width},height={height},"
            "pixel-aspect-ratio=1/1,colorimetry=bt601 ! "
            "appsink name=sink sync=false max-buffers=1 drop=true")
        pipeline.set_state(Gst.State.PLAYING)
        failed = []
        bus = pipeline.get_bus()
        first = None
        sink = pipeline.get_by_name("sink")
        t0 = time.monotonic()
        while first is None:
            first = sink.try_pull_sample(Gst.SECOND // 10)
            message = bus.pop_filtered(Gst.MessageType.ERROR)
            if message:
                raise GrabError(f"PipeWire: {message.parse_error()[0].message}")
            if stop:
                raise Stopped
            if time.monotonic() - t0 > 10:
                raise GrabError("the desktop shared its screen but sent no picture")
        caps = pipeline.get_by_name("src").get_static_pad("src").get_current_caps()
        about = caps.get_structure(0)
        status.say("ready", f"{about.get_int('width')[1]}x{about.get_int('height')[1]} {name}")
        feeder = threading.Thread(target=feed, daemon=True,
                                  args=(sink, Gst.SECOND, picture(first), fps, video_fd,
                                        stop, failed, Times(times_fd, pipeline)))
        feeder.start()
        context = GLib.MainContext.default()
        while not stop and not failed:
            while context.iteration(False):
                pass
            message = bus.pop_filtered(Gst.MessageType.ERROR | Gst.MessageType.EOS)
            if message or portal.closed:
                status.say("closed", "the desktop stopped sharing its screen")
                break
            time.sleep(0.05)
        stop.append(1)
        feeder.join(1)
    except GrabError as e:
        status.say("error", str(e))
    except Stopped:
        pass
    if pipeline:
        pipeline.set_state(Gst.State.NULL)
    # Not sys.exit: the feeder may still be blocked on a reader that's stuck.
    sys.stderr.flush()
    os._exit(0)


if __name__ == "__main__":
    main()
