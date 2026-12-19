"""The cast controls map in a window: `vitactl.py map edit [PROFILE]`.

One row per Vita control, each with a list of targets (any KEY_ name can be
typed in it too) and a "Press..." button that takes the next key, key
combination or mouse button. Save writes the profile into the map file
(vitactl.py's CAST_MAP_FILE, comments kept); Apply also sends it to a
running cast. GTK 3 through PyGObject; vitactl.py imports this file only for
`map edit`, so vitactl itself needs nothing but the standard library.
"""
import gi

gi.require_version("Gtk", "3.0")
gi.require_version("Gdk", "3.0")
from gi.repository import Gdk, Gtk  # noqa: E402

MOUSE_BUTTONS = {1: "MOUSE_LEFT", 2: "MOUSE_MIDDLE", 3: "MOUSE_RIGHT"}


def run(v, profile):
    """v: the vitactl module (its tables and map functions). A file with a
    bad line raises v.VitaError, naming it, before the window opens."""
    path = v.map_file_ensure()
    sections = v.map_file_read(path)
    for name in set(sections) | {"default"}:
        v.map_build(sections, name, path)
    win = MapWindow(v, path, profile)
    win.connect("destroy", Gtk.main_quit)
    win.show_all()
    Gtk.main()


def scroll_past(widget, event):
    """The wheel over a row scrolls the window. GTK's lists and numbers take
    it for themselves: on the way down the window, it changed the values it
    passed over (Tab saved as F5, seen 2026-12-19)."""
    widget.stop_emission_by_name("scroll-event")
    return False        # on to the scrolled window


class MapWindow(Gtk.Window):
    def __init__(self, v, path, profile):
        super().__init__(title="VitaSync Cast controls")
        self.v, self.path = v, path
        self.set_default_size(620, 880)
        outer = Gtk.Box(orientation=Gtk.Orientation.VERTICAL, spacing=8, margin=12)
        self.add(outer)

        top = Gtk.Box(spacing=6)
        top.pack_start(Gtk.Label(label="Profile"), False, False, 0)
        self.profiles = Gtk.ComboBoxText()
        self.profiles.connect("changed", self.on_profile)
        top.pack_start(self.profiles, True, True, 0)
        new = Gtk.Button(label="New profile…")
        new.connect("clicked", self.on_new)
        top.pack_start(new, False, False, 0)
        outer.pack_start(top, False, False, 0)

        grid = Gtk.Grid(column_spacing=8, row_spacing=4)
        self.rows = {}
        for i, key in enumerate(v.MAP_SOURCES):
            grid.attach(Gtk.Label(label=v.MAP_LABELS[key], xalign=0), 0, i, 1, 1)
            combo = Gtk.ComboBoxText.new_with_entry()
            combo.set_hexpand(True)
            for target in self.targets(key):
                combo.append_text(target)
            grid.attach(combo, 1, i, 1, 1)
            if key not in v.MAP_ON_OFF and key not in (v.MAP_GYRO, v.MAP_TOUCHPAD):
                press = Gtk.Button(label="Press…")
                press.set_tooltip_text("Takes the next key, combination or mouse button")
                press.connect("clicked", self.on_press, key)
                grid.attach(press, 2, i, 1, 1)
            combo.connect("scroll-event", scroll_past)
            self.rows[key] = combo
        self.numbers = {}
        for j, (key, label) in enumerate((
                ("LONGPRESS_MS", "Long press after (ms, 0: none)"),
                ("MOVE_THRESHOLD", "A still finger may drift (panel units)"),
                ("STICK_SPEED", "Stick as mouse or wheel: speed (1-100)"),
                ("GYRO_SPEED_X", "Gyroscope as mouse: pixels per degree across (1-100)"),
                ("GYRO_SPEED_Y", "Gyroscope as mouse: pixels per degree up/down (1-100)"),
                ("FRONT_SIZE", "Front screen corners: size (10-50 % of the screen)"))):
            _, lo, hi = v.MAP_NUMBERS[key]
            spin = Gtk.SpinButton.new_with_range(lo, hi, {"LONGPRESS_MS": 10, "MOVE_THRESHOLD": 5}
                                                 .get(key, 1))
            grid.attach(Gtk.Label(label=label, xalign=0), 0, len(v.MAP_SOURCES) + j, 1, 1)
            grid.attach(spin, 1, len(v.MAP_SOURCES) + j, 1, 1)
            spin.connect("scroll-event", scroll_past)
            self.numbers[key] = spin
        scroll = Gtk.ScrolledWindow()
        scroll.set_policy(Gtk.PolicyType.NEVER, Gtk.PolicyType.AUTOMATIC)
        scroll.add(grid)
        outer.pack_start(scroll, True, True, 0)

        bottom = Gtk.Box(spacing=6)
        self.status = Gtk.Label(xalign=0)
        self.status.set_line_wrap(True)
        bottom.pack_start(self.status, True, True, 0)
        save = Gtk.Button(label="Save")
        save.connect("clicked", lambda b: self.save())
        apply = Gtk.Button(label="Save and apply")
        apply.set_tooltip_text("Also sends it to the cast running now")
        apply.connect("clicked", self.on_apply)
        bottom.pack_end(apply, False, False, 0)
        bottom.pack_end(save, False, False, 0)
        outer.pack_start(bottom, False, False, 0)

        self.sections = {}
        self.reload(profile)

    def targets(self, key):
        v = self.v
        if key in v.MAP_STICKS:
            return ["on", "none"] + list(v.STICK_TARGETS)
        if key in v.MAP_ON_OFF:
            return ["on", "none"]
        if key == v.MAP_GYRO:
            return ["none"] + list(v.GYRO_TARGETS)
        if key == v.MAP_TOUCHPAD:
            return ["none"] + list(v.TOUCHPAD_TARGETS)
        gyro = list(v.GYRO_BUTTON_TARGETS) if key != "LONGPRESS" else []
        return (["none", "KEYBOARD", "KEYBOARD_LINES"] + gyro + list(v.PAD_TARGETS) +
                list(v.HAT_TARGETS) + list(v.MOUSE_TARGETS) + list(v.COMMON_KEYS))

    def profile(self):
        return self.profiles.get_active_text() or "default"

    def reload(self, profile):
        self.sections = self.v.map_file_read(self.path)
        names = ["default"] + sorted(p for p in self.sections if p != "default")
        if profile not in names:
            names.append(profile)
        self.profiles.remove_all()
        for name in names:
            self.profiles.append_text(name)
        self.profiles.set_active(names.index(profile))     # on_profile fills the rows

    def on_profile(self, combo):
        profile = self.profile()
        try:
            m = self.v.map_build(self.sections, profile, self.path)
        except self.v.VitaError as e:
            self.error(str(e))
            return
        for key, combo in self.rows.items():
            combo.get_child().set_text(m["text"][key])
        self.numbers["LONGPRESS_MS"].set_value(m["longpress_ms"])
        self.numbers["MOVE_THRESHOLD"].set_value(m["move"])
        self.numbers["STICK_SPEED"].set_value(m["stick_speed"])
        self.numbers["GYRO_SPEED_X"].set_value(m["gyro_speed_x"])
        self.numbers["GYRO_SPEED_Y"].set_value(m["gyro_speed_y"])
        self.numbers["FRONT_SIZE"].set_value(m["front_size"])
        self.status.set_text(f"[{profile}] in {self.path}")

    def on_new(self, button):
        dlg = Gtk.Dialog(title="New profile", transient_for=self, modal=True)
        dlg.add_buttons("Cancel", Gtk.ResponseType.CANCEL, "Create", Gtk.ResponseType.OK)
        entry = Gtk.Entry(activates_default=True)
        entry.set_placeholder_text("name, e.g. desktop")
        dlg.set_default_response(Gtk.ResponseType.OK)
        box = dlg.get_content_area()
        box.set_spacing(6)
        box.set_margin_start(12)
        box.set_margin_end(12)
        box.pack_start(Gtk.Label(label="It starts as a copy of what is shown now.",
                                 xalign=0), False, False, 0)
        box.pack_start(entry, False, False, 0)
        dlg.show_all()
        ok = dlg.run() == Gtk.ResponseType.OK
        name = entry.get_text().strip().lower()
        dlg.destroy()
        if not ok or not name:
            return
        if not all(c.isalnum() or c in "_.-" for c in name):
            self.error("A profile name is letters, digits, _ . and - only.")
            return
        shown = self.collect()
        if shown is None:
            return
        self.profiles.append_text(name)
        self.profiles.set_active(len(self.profiles.get_model()) - 1)
        self.show_values(shown)
        self.status.set_text(f"[{name}]: new, not saved yet")

    def show_values(self, values):
        for key, text in values.items():
            if key in self.rows:
                self.rows[key].get_child().set_text(text)
            else:
                self.numbers[key].set_value(int(text))

    def collect(self):
        """{NAME: canonical text} of what is shown, or None after saying
        what's wrong."""
        v, values = self.v, {}
        for key, combo in self.rows.items():
            text = combo.get_child().get_text()
            try:
                values[key] = v.map_target_name(*v.map_target(key, text), source=key)
            except ValueError as e:
                self.error(f"{v.MAP_LABELS[key]} ({key}): {e}")
                return None
        for key, spin in self.numbers.items():
            spin.update()
            values[key] = str(spin.get_value_as_int())
        return values

    def save(self):
        """Writes the profile; [default] gets every line, another profile
        only those that differ from [default]. True when saved."""
        v, profile = self.v, self.profile()
        values = self.collect()
        if values is None:
            return False
        if profile != "default":
            base = v.map_build(self.sections, "default", self.path)
            base_values = dict(base["text"], LONGPRESS_MS=str(base["longpress_ms"]),
                               MOVE_THRESHOLD=str(base["move"]),
                               STICK_SPEED=str(base["stick_speed"]),
                               GYRO_SPEED_X=str(base["gyro_speed_x"]),
                               GYRO_SPEED_Y=str(base["gyro_speed_y"]),
                               FRONT_SIZE=str(base["front_size"]))
            values = {k: (t if t != base_values[k] else None) for k, t in values.items()}
        try:
            v.map_file_set(self.path, profile, values)
        except OSError as e:
            self.error(f"{self.path}: {e.strerror}")
            return False
        self.sections = v.map_file_read(self.path)
        self.status.set_text(f"[{profile}] saved in {self.path}")
        return True

    def on_apply(self, button):
        v, profile = self.v, self.profile()
        if not self.save():
            return
        if not v.cast_pid():
            self.status.set_text(f"[{profile}] saved; no cast running to apply it to")
            return
        try:
            m = v.map_load(profile)
            sent = v.map_send_request(m)
        except v.VitaError as e:
            self.error(str(e))
            return
        self.status.set_text(f"[{profile}] saved and " +
                             ("sent to the cast" if sent else "NOT taken by the cast (3 s)"))

    def on_press(self, button, key):
        v = self.v
        dlg = Gtk.Dialog(title=v.MAP_LABELS[key], transient_for=self, modal=True)
        dlg.add_button("Cancel", Gtk.ResponseType.CANCEL)
        area = Gtk.EventBox()
        area.set_size_request(380, 150)
        label = Gtk.Label(label="Press a key or a combination,\nor click here with a mouse "
                                "button.\n\nShortcuts the desktop keeps (Alt+Tab, Super)\n"
                                "can be typed in the list instead.")
        label.set_justify(Gtk.Justification.CENTER)
        area.add(label)
        area.add_events(Gdk.EventMask.BUTTON_PRESS_MASK)
        dlg.get_content_area().pack_start(area, True, True, 0)
        held, result = [], []
        order = list(v.KEY_MODIFIERS)

        def done(target):
            result.append(target)
            dlg.response(Gtk.ResponseType.OK)

        def key_press(w, ev):
            name = v.KEY_BY_CODE.get(ev.hardware_keycode - 8)
            if name in v.KEY_MODIFIERS:
                if name not in held:
                    held.append(name)
            elif name is None:
                label.set_text(f"Key code {ev.hardware_keycode} has no name here:\n"
                               "type a KEY_ name in the list instead.")
            else:
                done("+".join(sorted(held, key=order.index) + [name]))
            return True

        def key_release(w, ev):
            name = v.KEY_BY_CODE.get(ev.hardware_keycode - 8)
            if name in held:
                done("+".join(sorted(held, key=order.index)))
            return True

        def click(w, ev):
            if ev.type == Gdk.EventType.BUTTON_PRESS and ev.button in MOUSE_BUTTONS:
                done(MOUSE_BUTTONS[ev.button])
            return True

        dlg.connect("key-press-event", key_press)
        dlg.connect("key-release-event", key_release)
        area.connect("button-press-event", click)
        dlg.show_all()
        dlg.run()
        dlg.destroy()
        if result:
            self.rows[key].get_child().set_text(result[0])

    def error(self, text):
        dlg = Gtk.MessageDialog(transient_for=self, modal=True,
                                message_type=Gtk.MessageType.ERROR,
                                buttons=Gtk.ButtonsType.CLOSE, text=text)
        dlg.run()
        dlg.destroy()
