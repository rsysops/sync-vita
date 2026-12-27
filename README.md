# VitaSync

Play your Linux PC on a PS Vita, or control the Vita from the PC: over the USB cable or, to
cast, over Wi-Fi.

<p align="center">
  <img src="docs/demo.webp" width="960" alt="The Vita's screen on a Linux PC, driven with vitactl.py: LiveArea, then a file sent over VitaShell's FTP">
</p>

<p align="center"><em>
  The Vita driven and recorded from the PC with <code>vitactl.py</code>, here by Claude.
  No hands on the Vita.
</em></p>

## What you can do

**Cast the PC to the Vita**

- Get the PC's screen and sound on the Vita, at 60 frames per second and about 0.1 s behind the PC.
- Use the Vita as the PC's gamepad, touchscreen, mouse and keyboard, gyroscope included.

**Control the Vita from the PC**

- See and hear it live, take screenshots, record videos.
- Press its buttons, move its sticks, touch its screen and rear touchpad.
- Copy files to and from it without VitaShell, even while a game runs.

VitaSync has three parts: a plugin for the Vita, `vitactl.py`, the command you run on the PC,
and the VitaSync Cast app for the Vita, which you only need to cast.

## What you need

- A PS Vita that loads taiHEN plugins (HENkaku, henlo and the like), with VitaShell.
- A Linux PC with Python 3 and `ffmpeg`. VitaSync doesn't run on Windows.
- The Vita's USB cable. To cast only, Wi-Fi is enough.
- To cast the PC's screen: `pactl` (PulseAudio or PipeWire), and an X11 session with `xinput`,
  or [Wayland](docs/CASTING.md#wayland) on KDE.

## Install

Download every file of the [latest release](https://github.com/rsysops/sync-vita/releases/latest)
into one folder on the PC, and open a terminal in that folder.

1. **Put the plugin on the Vita.** With VitaShell (USB or FTP), copy `VitaSync.skprx` to
   `ur0:tai/`. Then open `ur0:tai/config.txt` and add the plugin just under the `*KERNEL` line:

   ```
   *KERNEL
   ur0:tai/VitaSync.skprx
   ```

2. **Restart the Vita,** and run henlo if that's how your plugins load. Plug in the USB cable
   and wait about 15 s.

3. **Let the PC talk to the Vita** (only once):

   ```bash
   chmod +x vitactl.py
   sudo cp 70-vitasync.rules /etc/udev/rules.d/
   sudo udevadm control --reload && sudo udevadm trigger
   ```

4. **Check:** this must show the same version for `vitactl` and `plugin`.

   ```bash
   ./vitactl.py version
   ```

5. **To cast, install the app.** Send it to the Vita, then open `ux0:downloads/` in VitaShell and
   install `VitaSyncCast.vpk`:

   ```bash
   ./vitactl.py push VitaSyncCast.vpk ux0:downloads/
   ```

No cable? Copy both files with VitaShell's FTP, and skip step 4.

> ⚠️ The plugin runs in the Vita's kernel, so a bug can hang the console. If that happens, or if the
> Vita doesn't start properly, restart it and hold **L** while plugins load: that skips them.

## Cast the PC to the Vita

Open **VitaSync Cast** on the Vita, then on the PC:

```bash
./vitactl.py cast start              # the PC's screen and sound
./vitactl.py cast start movie.mkv    # or a video file
./vitactl.py cast stop
```

- **Over Wi-Fi:** unplug the cable and run the same command. The first time, type the code shown on
  the Vita, then press × on the Vita.
- **In games,** the Vita is a gamepad, with nothing to set up. Its screen is a touchscreen.
- **On the desktop,** use the `desktop` profile: a stick moves the pointer, △ opens a keyboard.
  Run `map edit` once first: it creates the profiles, and lets you change what each control does
  ([it needs GTK 3](docs/CASTING.md#changing-what-a-control-does)).

  ```bash
  ./vitactl.py map edit desktop
  ./vitactl.py cast start --map desktop
  ```

- **On the Vita,** hold START + SELECT for 1 s to open the menu: change profile, show the frame rate
  and the delay, or quit.

All the options, the controls, Wi-Fi and Wayland: **[Casting](docs/CASTING.md)**.

## Control the Vita from the PC

```bash
./vitactl.py watch start                 # start the video, needed for the next two
./vitactl.py shot screen.png             # take a screenshot
./vitactl.py record 10 clip.mkv          # record the next 10 seconds
./vitactl.py watch stop

./vitactl.py press CROSS                 # press a button
./vitactl.py touch 480 272               # touch the middle of the screen

./vitactl.py push save.zip ux0:data/     # copy a file to the Vita
./vitactl.py pull ux0:data/save.zip .    # and back
```

The Vita is also a USB camera and a sound card, both called "PSVita", so OBS, VLC or ffplay can show
it live. A script or an AI agent can drive it too, as in the video above.

Video, sound, input, files and scripts: **[Controlling the Vita](docs/CONTROL.md)**.

## Update

Download the new release, then:

```bash
chmod +x vitactl.py
./vitactl.py push --yes VitaSync.skprx ur0:tai/VitaSync.skprx
```

Restart the Vita. If you cast, install the new `VitaSyncCast.vpk` too (step 5 above). If
`70-vitasync.rules` changed, do step 3 again. The plugin, the app and `vitactl.py` must come from the
same release: `./vitactl.py version` warns when they don't.

## If something goes wrong

Start with `./vitactl.py status`: it shows what the PC sees of the Vita.

- **The PC doesn't see the Vita:** check the line in `config.txt`, run henlo again if you use it, and
  close VitaShell's USB transfer. If only access is refused, do step 3 of the install again.
- **VitaSync Cast shows a yellow screen:** the plugin isn't loaded, or isn't from the same release as
  the app.
- **"no Vita answered" over Wi-Fi:** leave the app open on its waiting screen, on the same network as
  the PC. Then try `cast start --vita` with the address shown at the bottom of that screen.
- **`watch start` fails:** unplug the cable, plug it back in and try once more. Otherwise, restart the
  Vita.

Everything else: **[Troubleshooting](docs/TROUBLESHOOTING.md)**. Known problems:
[TODO](docs/TODO.md).

## More

- [Performance](docs/PERFORMANCE.md): the delay and the frame rates, measured on two PCs.
- [Building VitaSync](BUILD.md): for developers, with the tests and the protocols.
- `./vitactl.py --help`: every command.

## Thanks

VitaSync stands on the work of:

- **xerpi**, [vita-udcd-uvc](https://github.com/xerpi/vita-udcd-uvc): the plugin VitaSync grew from,
  which makes the Vita a USB camera.
- **jeff**, [VitaSync](https://github.com/jeff20001-new/VitaSync): started VitaSync from that plugin,
  added control of the Vita over USB, and wrote a Windows app, which lives in that repository.
- **devnoname120**, [vitastream](https://github.com/devnoname120/vitastream): how to keep the Vita's
  speaker playing while its sound goes to the PC.

## Licence

VitaSync is under the [GNU General Public License, version 3](LICENSE). The plugin also contains code
by xerpi and jeff, published without a licence: it stays theirs until they agree to this one.
Everything that comes from others is in [THIRD-PARTY.md](THIRD-PARTY.md).
