# Testing VitaSync on the Vita

Project facts for the `vita-testing` skill.

## Connection

```bash
MOUNT=/media/ryan/352C-A00F        # ux0: over VitaShell's USB mode (lsusb 054c:05d3)
VITA_IP=192.168.1.241              # VitaShell's FTP server
FTP_PORT=1337
VITACTL=/home/ryan/Documents/Loisirs/Jeux/PSVita/Dev/sync-vita/src/linux/vitactl.py
```

From plugin build 119 the plugin itself is the first link: `$VITACTL ls ux0:`
(the udev rule in `src/linux/70-vitasync.rules` is installed, with its line for
`/dev/bus/usb`). Measured: push 10.5 MB/s, pull 15 MB/s.

## Folder on ux0:

`downloads/` (`ux0:downloads/`), only when the plugin link isn't available.
Debug builds write their log to `ur0:data/VitaSync_log.txt`: the plugin link
reads it there; USB transfer doesn't expose `ur0:` (then the user copies it
to `ux0:downloads/` in VitaShell first).

## Flavours

Default: **release**.

| flavour | build command | build output |
|---|---|---|
| release | `./build-vita.sh` | `src/VitaSync/VitaSync.skprx` |
| debug | `./build-vita.sh DEBUG=1` | `src/VitaSync/VitaSync.skprx` |

Both flavours write the same file, so the last build wins. There's no `.vpk`,
`.self`, title ID or app: VitaSync is a kernel plugin.

Both flavours print 4 warnings that are already in the code (a dropped `const`
and always-true checks in `main.c`, among others), plus unused-code warnings
from the disabled audio code. Only new warnings count. `build-vita.sh` fails
if the plugin imports the user-mode `SceLibKernel`.

## Destination

`ur0:tai/VitaSync.skprx` (`config.txt` already loads it in `*KERNEL`).

**With the plugin link (build 119+ running):**

1. `$VITACTL pull ur0:tai/VitaSync.skprx "$DEST/VitaSync-previous.skprx"`:
   the rollback copy stays on the PC (never on the Vita);
2. ask the user, then
   `$VITACTL push --yes src/VitaSync/VitaSync.skprx ur0:tai/VitaSync.skprx`
   (it replaces the file the running plugin was loaded from: fine, the
   plugin runs from memory);
3. the user powers the Vita off, powers it on, and runs henlo with "Mount
   sd2vita and exit".

If the new build doesn't come back (no `054c:1337`), the plugin link is
gone with it: the user puts the rollback copy back through USB transfer or
FTP, below.

**Otherwise:** copy the `.skprx` to `downloads/`. The user moves it over
`ur0:tai/VitaSync.skprx` in VitaShell, then powers off and on and runs
henlo.

The plugin takes over USB about 40 s after that (`lsusb`: `054c:1337`, video
on the `/dev/video*` named "PSVita", HID on a `/dev/hidraw*`). With the
release build, `vitactl.py status` shows the build number (121 as of
2026-11-26). The test flavour `./build-vita.sh PROBE=1` (build 122) logs every
USB call to `ur0:data/VitaSync_probe.txt` (TODO.md).

Opening VitaShell's USB transfer stops the plugin; the card mounts on the PC
in about 1 s. Closing it brings the plugin back by itself about 5 s later
(`1337` again), with no reboot needed.

**USB transfer and the freeze (TODO.md):** up to build 110, opening USB
transfer after a video capture froze the Vita until it was forced off (hold
power). From build 111 it works after video and input. Twice (2026-11-25),
VitaShell still hung ~30 s after input had been sent into it during a capture;
PS frees it. After a hang while closing, the Vita hasn't re-read `ux0:`
(files the PC copied don't show): reboot before writing to `ux0:`.

**Input after `watch stop`:** from build 115 it works about 1 s after the
stop (the plugin notices the PC stopped reading). With older builds it's
lost until the next `watch start` or USB transfer.

## Results

`RESULTS="VitaSync_log.txt"`, `DEST=/tmp/sync-vita-...`

- `VitaSync_log.txt` (debug flavour only), in `ur0:data/`: the plugin's
  startup and USB events. With the plugin link: `$VITACTL pull
  ur0:data/VitaSync_log.txt "$DEST/"`. Otherwise the user copies it to
  `ux0:downloads/` first. Each plugin load starts it afresh, so after a
  freeze the user boots with **L** held when leaving henlo's menu (no
  plugins, so no plugin link either), then copies it.

## Never touched

`ur0:tai/config.txt` and the other plugins in `ur0:tai/` (henkaku, taihen,
gamesd, PSVshell, kubridge). Nothing else on `ux0:` belongs to this project.

## What to test from

`~/Desktop/vitasync-handoff.md`, "How to check it works". The end-to-end
scenario (video, sound, input, FTP): `TESTING.md`. For USB transfer and the
freeze: `TODO.md`.

## Reading results

`VitaSync_log.txt`, in order:

- the build date and time (UTC);
- each `module_start` step with its return code. Return codes are hex:
  `0x00000000` means OK, and a hook or object UID (`0x0001xxxx`) also means
  success;
- `uvc_thread: started`, then the 15 s wait;
- each USB step in `uvc_start`. Stopping `USBPSPCommunicationDriver` and
  `USBSerDriver` returns `0x80243002` when they weren't running, which is
  normal. `uvc_start() = 0x00000000` means the plugin owns USB;
- `reference states`: the raw driver states recorded right after the boot
  takeover (`0x02` running, `0x01` stopped). Later `states:` lines are
  written whenever a state or the driver's start/stop callbacks change;
- `rear panel`: the rear touchpad's active area, read from the Vita;
- `retaking USB`, its steps, then `retake OK` or `retake failed`;
- events: `attach` and `detach`, `stream on` (with format, frame index and
  frame interval in 100 ns units) and `stream off`, `first HID report
  received`, `HID receive errors: N` (one per detach is normal), and
  `send_frame = <error>`;
- `bc:` lines, from the breadcrumb logger thread: `bc: ep0 ...` for each
  setup request from the PC, and a summary (attach/detach/video-abort steps,
  driver start/stop counts, EP3 receives, where `uvc_thread` is) on each
  change and every 5 s. As of build 94 these stop about 25 s after the PC
  connects; see TODO.md.

## Keeping captures

None: logs stay in `/tmp`.
