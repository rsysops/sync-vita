# Building VitaSync

For developers. To install the release files instead, see the
[quick start in the README](README.md#quick-start).

You need Docker, and the requirements listed in the
[README](README.md#requirements).

1. **Build the plugin** (Docker image `vitasdk/vitasdk:2026.08`):

   ```bash
   ./build-vita.sh          # writes src/VitaSync/VitaSync.skprx
   ```

2. **Copy it to the Vita.** With VitaShell (USB transfer or FTP), put
   `VitaSync.skprx` in `ur0:tai/`, and add it to `ur0:tai/config.txt`, on
   the line just under the existing `*KERNEL` line:

   ```
   *KERNEL
   ur0:tai/VitaSync.skprx
   ```

3. **Restart the Vita** completely (and run henlo, if that's how your plugins
   load). The plugin takes over USB about 40 s later: `lsusb` shows
   `054c:1337`.

4. **Once, on the PC**, let your user reach the Vita over USB (input, files, cast)
   and keep its USB awake:

   ```bash
   sudo cp src/linux/70-vitasync.rules /etc/udev/rules.d/
   sudo udevadm control --reload && sudo udevadm trigger
   ```

5. **The VitaSync Cast app**, only to cast the PC to the Vita:

   ```bash
   ./build-cast.sh          # writes src/VitaCast/build/VitaSyncCast.vpk
   ./src/linux/vitactl.py push src/VitaCast/build/VitaSyncCast.vpk ux0:downloads/
   ```

   then install `ux0:downloads/VitaSyncCast.vpk` with VitaShell. It needs
   the plugin of the same version. The fonts of its idle screen are in
   `src/VitaCast/src/font_data.c`, made with PIL by
   `python3 src/VitaCast/tools/make_font.py` (only to change a font or a
   size). The app keeps no log; `./build-cast.sh LOG=1` is a test build that
   does. `./build-cast.sh TIMING=1` is another: every 10 s it logs
   where each picture's time goes, from the USB message to the screen
   (`ux0:data/VitaSyncCast/log.txt`, test C27).

To update the plugin later, no VitaShell needed: copy the new build over the
old one with `./src/linux/vitactl.py push --yes src/VitaSync/VitaSync.skprx
ur0:tai/VitaSync.skprx`, then restart the Vita. To update the app, close it
and copy only the new `src/VitaCast/build/eboot.bin` over
`ux0:app/VSCT00001/eboot.bin`.

## Versions and releases

One version covers the whole release: the plugin, the VitaSync Cast app and
`vitactl.py`. It lives in the `VERSION` file at the top (`1.0`), and the
builds stamp it:

- `./build-vita.sh` and `./build-cast.sh` stamp `1.0-dev`, so a build
  from the repository is never taken for the release. `vitactl.py` run from
  `src/linux/` reads `VERSION` and says the same.
- `./release.sh` stamps the plain `1.0` everywhere.

The app's `param.sfo` gets it as `APP_VER` (`01.00`). The plugin's **build
number** follows the version too: MAJOR×100 + MINOR, so 1.0 is build 100 and
1.1 is build 101 (`./version.sh --build`), and MINOR stays under 100. `status`
shows it. The numbers restarted at 1.0: the other build numbers in the code's
comments are older ones, listed in `src/VitaSync/include/version.h`. The
test-only flavours (`PROBE=1`, `PLANES=1`, `TIMING=1`, `BOOT=1`; the app's
`LOG=1`) keep the build and add `+probe`, `+planes`, `+timing`, `+boot` or
`+log` to the version.
To start the next version's work, raise `VERSION` first: the builds in
between are `-dev` builds of it.

`./src/linux/vitactl.py version` shows the three versions. The plugin gives
its own and the app's (the app passes it when it starts). A version that
differs from `vitactl.py`'s gets a warning there, in `status` and at `cast
start`, but nothing is refused.

To make a release:

1. Raise `VERSION` (and commit), with a clean tree.
2. Run `./release.sh`. It refuses a dirty tree or a tag that already
   exists, builds the plugin and the app, checks that each carries the
   version, and puts every release file in `dist/v<version>/`:
   `VitaSync.skprx`, `VitaSyncCast.vpk`, `vitactl.py` (stamped),
   `vitamap.py`, `wayland_grab.py`, `70-vitasync.rules`, `cast-map.example.conf`,
   `vita-testing-skill.zip`, `LICENSE`, `THIRD-PARTY.md` and `SHA256SUMS`.
3. Write the release notes and run the `gh release create` command it
   prints. It publishes nothing itself.
