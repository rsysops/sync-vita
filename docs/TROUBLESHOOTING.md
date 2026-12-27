# Troubleshooting

Start with `./vitactl.py status`: it shows the devices, the versions, and what the plugin and the cast report.

- [The Vita and the plugin](#the-vita-and-the-plugin)
- [Casting](#casting)
- [Casting over Wi-Fi](#casting-over-wi-fi)
- [Controlling the Vita](#controlling-the-vita)

Open problems are listed in [TODO.md](TODO.md).

## The Vita and the plugin

### The Vita doesn't start properly, or a plugin misbehaves

Restart it and hold **L** while plugins load (when it starts, or when leaving henlo's menu): that skips them.

### The PC doesn't see the Vita

- Wait about 15 s after the plugins load (after henlo, if you use it).
- Check that `ur0:tai/config.txt` has `ur0:tai/VitaSync.skprx` just under `*KERNEL`.
- Close VitaShell's USB transfer: it takes USB away from the plugin.
- If the PC sees it but access is refused, install `70-vitasync.rules` again
  ([step 3](../README.md#install)).

### VitaShell hangs when opening or closing its USB transfer

It's rare, and lasts about 30 s. PS gets you out. If it happened while closing, restart the Vita before changing
anything on `ux0:`.

## Casting

### VitaSync Cast shows a yellow screen

The app can't reach the plugin, and has no test file to play instead. The screen says why:

- **"The VitaSync plugin isn't loaded":** run henlo without holding L, and check that `ur0:tai/config.txt` has
  `ur0:tai/VitaSync.skprx` under `*KERNEL`. A plugin older than 1.0 may give this message too.
- **"Too old":** install the plugin and the app from the same release.

### VitaSync Cast says "USB used by the system"

The plugin doesn't have USB yet (it takes it about 15 s after henlo), or VitaShell's USB transfer has it.

### The picture freezes for up to a second when coming back to the app

The app waits for the next complete picture. With ffmpeg 6.1 or newer on the PC, it asks for one and gets it in
about 0.2 s. With an older one, it comes once a second, or after about 0.7 s over Wi-Fi; `status` says so.

### The sound crackles and the picture falls behind

The PC's processor may be overloaded, often because `watch` runs at the same time. Stop `watch`, or cast with
`--encoder vaapi` on an Intel GPU.

## Casting over Wi-Fi

### "no Vita answered"

Open VitaSync Cast and leave it on its waiting screen. Check that the bottom of that screen shows a Wi-Fi address,
and that the PC is on the same network. Then try that address: `./vitactl.py cast start --vita ADDRESS`. A
firewall on the PC can block the search, but not the cast.

### "the Vita is busy"

It's already casting, over USB or from another PC. Stop that cast first.

### "isn't paired"

The Vita or the PC has forgotten the other. Run `./vitactl.py cast pair` in a terminal.

### Wrong blocks, or a picture that stops for a moment

The Wi-Fi loses packets. See [what to expect](CASTING.md#wi-fi).

## Controlling the Vita

### `watch start` fails, or `watch status` says "stopped:"

Follow its advice and try once more, but don't retry in a loop. Unplugging the cable and plugging it back in often
helps; otherwise, restart the Vita.

### No sound with a Bluetooth headset

While a headset is connected to the Vita, the PC gets silence: the headset and the capture need the same sound path.
`record` and `status` say so. The capture starts by itself once the headset is disconnected.

### The Vita doesn't go to sleep

It stays awake on purpose while the video or the sound streams. Run `./vitactl.py watch stop` first.
