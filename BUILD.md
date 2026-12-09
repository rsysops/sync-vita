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
   plugin build 153 or newer. The fonts of its idle screen are in
   `src/VitaCast/src/font_data.c`, made with PIL by
   `python3 src/VitaCast/tools/make_font.py` (only to change a font or a
   size).

To update the plugin later, no VitaShell needed: copy the new build over the
old one with `./src/linux/vitactl.py push --yes src/VitaSync/VitaSync.skprx
ur0:tai/VitaSync.skprx`, then restart the Vita. To update the app, close it
and copy only the new `src/VitaCast/build/eboot.bin` over
`ux0:app/VSCT00001/eboot.bin`.
