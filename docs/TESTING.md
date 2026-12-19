# Testing VitaSync on the Vita

What to check on a real Vita, with the PC it's plugged into, to see that
VitaSync works and keeps working: the plugin taking USB, the Vita's screen
and sound on the PC, input from the PC, files over the cable, VitaShell's
FTP and USB transfer alongside, and casting the PC to the Vita with the
Vita's controls coming back. Most tests run by themselves:
[`testing/run-auto.py`](../testing/run-auto.py) runs every **auto** test in
order and writes a report; the others need a look at a shot, the user's
eyes or ears, or the user's hands.

## Contents

- [Last passes](#last-passes)
- [How to use it](#how-to-use-it)
- [Before you start](#before-you-start)
- [Quick pass](#quick-pass)
- [B: start-up](#b-start-up)
- [V: video](#v-video)
- [A: the Vita's sound](#a-the-vitas-sound)
- [I: input from the PC](#i-input-from-the-pc)
- [F: files over USB](#f-files-over-usb)
- [Y: VitaShell alongside](#y-vitashell-alongside)
- [C: cast to the Vita](#c-cast-to-the-vita)
- [W: cast over Wi-Fi](#w-cast-over-wi-fi)
- [Normal, not failures](#normal-not-failures)
- [Which tests for which change](#which-tests-for-which-change)
- [Not covered here](#not-covered-here)

## Last passes

The last run each test passed in, filled in after each run (see
[How to use it](#how-to-use-it)). "—": no pass recorded yet. All on the
laptop: other PCs have their results in [HARDWARE.md](HARDWARE.md).

| test | last pass | commit | plugin build |
|---|---|---|---|
| Quick pass | 2026-12-19 | 9a5b648 | 200 |
| B1 | 2026-12-19 | 9a5b648 | 200 |
| B2 | 2026-12-19 | 9a5b648 | 200 |
| B3 | 2026-12-15 | 674ca1e | 200 |
| B4 | 2026-12-19 | 9a5b648 | 200 |
| B5 | 2026-12-15 | 674ca1e | 200 |
| V1 | 2026-12-19 | 9a5b648 | 200 |
| V2 | 2026-12-19 | 9a5b648 | 200 |
| V3 | 2026-12-19 | 9a5b648 | 200 |
| V4 | 2026-12-15 | 674ca1e | 200 |
| V5 | 2026-12-19 | 9a5b648 | 200 |
| A1 | 2026-12-19 | 9a5b648 | 200 |
| A2 | 2026-12-15 | 674ca1e | 200 |
| A3 | 2026-12-15 | 674ca1e | 200 |
| A4 | 2026-12-15 | 674ca1e | 200 |
| I1 | 2026-12-19 | 9a5b648 | 200 |
| I2 | 2026-12-19 | 9a5b648 | 200 |
| I3 | 2026-12-19 | 9a5b648 | 200 |
| I4 | 2026-12-15 | 674ca1e | 200 |
| I5 | 2026-12-19 | 9a5b648 | 200 |
| I6 | 2026-12-19 | 9a5b648 | 200 |
| I7 | 2026-12-15 | 674ca1e | 200 |
| I8 | 2026-12-15 | 674ca1e | 200 |
| F1 | 2026-12-19 | 9a5b648 | 200 |
| F2 | 2026-12-19 | 9a5b648 | 200 |
| F3 | 2026-12-19 | 9a5b648 | 200 |
| F4 | 2026-12-19 | 9a5b648 | 200 |
| F5 | 2026-12-19 | 9a5b648 | 200 |
| F6 | 2026-12-19 | 9a5b648 | 200 |
| Y1 | 2026-12-15 | 674ca1e | 200 |
| Y2 | 2026-12-15 | 674ca1e | 200 |
| Y3 | 2026-12-15 | 674ca1e | 200 |
| Y4 | 2026-12-16 | 7a0ceea | 200 |
| C1 | 2026-12-19 | 9a5b648 | 200 |
| C2 | 2026-12-19 | 667410d | 200 |
| C3 | 2026-12-19 | 9a5b648 | 200 |
| C4 | 2026-12-19 | 667410d | 200 |
| C5 | 2026-12-19 | 667410d | 200 |
| C6 | 2026-12-19 | 667410d | 200 |
| C7 | 2026-12-19 | 667410d | 200 |
| C8 | 2026-12-19 | 667410d | 200 |
| C9 | 2026-12-19 | 9a5b648 | 200 |
| C10 | 2026-12-19 | 9a5b648 | 200 |
| C11 | 2026-12-19 | 9a5b648 | 200 |
| C12 | 2026-12-19 | 8fb731e | 200 |
| C13 | 2026-12-19 | 0cc5374 | 200 |
| C14 | 2026-12-19 | 8fb731e | 200 |
| C15 | 2026-12-17 | dfe2c1f | 200 |
| C16 | 2026-12-19 | 0cc5374 | 200 |
| C17 | 2026-12-19 | 0cc5374 | 200 |
| C18 | 2026-12-19 | 8fb731e | 200 |
| C19 | 2026-12-19 | 9a5b648 | 200 |
| C20 | 2026-12-19 | 9a5b648 | 200 |
| C21 | 2026-12-15 | 674ca1e | 200 |
| C22 | 2026-12-19 | 0cc5374 | 200 |
| C23 | 2026-12-19 | 0cc5374 | 200 |
| C24 | 2026-12-19 | 8fb731e | 200 |
| C25 | 2026-12-19 | 9a5b648 | 200 |
| C26 | 2026-12-19 | d747c0d (release build) | 200 |
| C27 | 2026-12-17 | 3d406b6 | 200 |
| C28 | 2026-12-19 | 667410d | 200 |
| C29 | 2026-12-19 (auto part; by finger at 8fb731e) | 667410d | 200 |
| C30 | 2026-12-19 (auto part; the outlines in shots at 667410d) | a49faa2 (release build) | 200 |
| W1 | 2026-12-19 | 563f38d | 200 |
| W2 | 2026-12-19 | a49faa2 (release build) | 200 |
| W3 | 2026-12-19 | 563f38d | 200 |
| W4 | 2026-12-19 | 6e9d32d | 200 |
| W5 | 2026-12-19 | c5cefaf | 200 |
| W6 | 2026-12-19 | 9a5b648 | 200 |
| W7 | 2026-12-19 | 8fb731e | 200 |
| W8 | 2026-12-19 | 6e9d32d | 200 |
| W9 | 2026-12-19 | 58821f5 | 200 |
| W10 | 2026-12-19 | 3671b70 | 200 |

**For 2.0.0,** not every test is run again: one whose code hasn't changed since its last
pass keeps it.

- **Kept:** B3, B5, V4, A2 to A4, I4, I7, I8, Y1 to Y4 (the plugin outside `cast.c`, the
  same since 2026-12-15); C21 (C20 covers it), C27, W1, W3 to W5, W8 to W10.
- **Run again on 2026-12-19, all passed** (the app changed with the cast over Wi-Fi): C12 to
  C14, C16 to C18, C22 to C24, the part of C29 with a finger, W7.
- **Not run again:** C15, skipped. It keeps its pass of 2026-12-17, from before the cast over
  Wi-Fi.
- **With the release's own build** (`release.sh` at d747c0d), on 2026-12-19: C26, and quick
  checks of a cast over USB and over Wi-Fi, of the capture with its sound and of PS. All
  passed; the Wi-Fi lost pictures in bursts (TODO.md).
- **Again at a49faa2,** once the front screen's corners were in (the same plugin, a new app):
  C30, W2, a cast over USB, and the `ds4-alt` profile (its four corners give L2, R2, L3 and R3
  on the DualShock 4, the middle its touchpad, the rear touchpad nothing). All passed.
- **Again at 7619d95** (the same plugin and app; `vitactl.py` and the example map changed):
  `net_cast_test.py`, 27 of 27, and a Wi-Fi cast of the desktop's Wayland screen, the app quit
  and opened again twice: one keyframe each time, sent within 96 ms of the request, the
  picture clean.
- **Again at d682d7d,** with the corners' size in the menu (the same plugin, a new app): C28,
  C30 and C31, then a cast over USB and one over Wi-Fi with `ds4-alt`: the outlines follow the
  size from 10 to 50 %, and the size is still there after `cast stop` and `cast start`. All
  passed.
- **Again at 196c2d8,** with the profile list dragged by a finger (the same plugin, a new app):
  `zones_test.py`, C28, C31 and C32, then the list by hand. All passed.
- **Again at 46c6470,** with the pictures a second and the lag on the Vita's screen (the same
  plugin, a new app): `zones_test.py`, `meter_test.py`, C25, C28, C31, C32 and C33, then the
  label next to `loop_latency.py`, with the PC loaded, and over Wi-Fi from the two PCs. All
  passed.
- **Again at 4cd2cec,** with the desktop's share in the lag and the label changing twice a
  second (the same plugin, a new app): `meter_test.py`, `zones_test.py`, `net_cast_test.py`
  (28 of 28) and C33, then the label recorded for 8 s in a cast over USB (a change every 483
  to 517 ms, the PC's part as in `status`), and `cast measure` on the two PCs. All passed. Not
  run again then: the label next to `loop_latency.py`, done later that day with the `TIMING=1`
  app: 2 to 8 ms over in six casts. Then a cast over Wi-Fi from each of the two
  PCs, 25 s each: 0 and 1 message lost, 0 decode errors, the label `59|28:6:75` from the
  laptop and `60|39:6:58` from the desktop. With the release's own build (`release.sh` at
  db819d8, the same plugin file), a short cast over USB.

## How to use it

- Each test has an ID (`C6`), a tag, the commits it covers, then **Do**
  (what to do), **Pass** (what must be seen) and **Record** (what goes in
  the report).
- The tags:
  - **auto**: `testing/run-auto.py` runs it and judges it;
  - **shots**: `vitactl` does it all, but someone looks at the shots (the
    runner marks it `look`; Claude reads them through the `vita-testing`
    skill);
  - **semi**: it needs the user's eyes, ears or hands for part of it;
  - **by hand**: the user does it.
- After a change, run the [quick pass](#quick-pass), then the tests that
  [the changed code](#which-tests-for-which-change) calls for. Before a
  merge into `master`, run the whole catalogue.
- A failed test is recorded and the run goes on. A freeze, the Vita
  leaving USB or a lost heartbeat stops it: take a shot if the video still
  works, say what was being done, and show the user. The runner stops by
  itself in those cases.
- After a run, each test that passed gets the run's date, the short commit
  (`git rev-parse --short HEAD`) and the plugin build (`vitactl.py status`)
  in [Last passes](#last-passes): `report.md` lists the rows ready to
  paste. A failed or skipped test keeps its old row; a `-dirty` tree
  (changes under `src/` or in the build scripts) doesn't count. The Quick pass row changes only when all its tests pass in
  one run.
- Claude runs it through the `vita-testing` skill: the project's facts
  (vitactl's path, the folders, what is never touched) are in
  `.claude/vita-testing.md`.

## Before you start

- **The Vita:** henlo run, the plugin up (`lsusb` shows `054c:1337`, about
  40 s after henlo's menu), VitaShell's USB transfer closed. For B, V, A, I
  and F, LiveArea in front. For C, **VitaSync Cast** installed
  (`ux0:app/VSCT00001`), and opened when asked; its version must match the
  plugin's cast protocol (a yellow screen says which is too old, or that
  the plugin isn't loaded, otherwise).
- **The PC:** the udev rule installed (`src/linux/70-vitasync.rules`),
  ffmpeg, PulseAudio or PipeWire (`pactl`), and an X11 session with `xinput`, or a
  Wayland one on KDE.
  **Under Wayland, the runner skips C5, C6, C7 and C28:** it can't detach the
  Vita's mouse and keyboard there, so the test clicks and keys would reach the
  desktop. What else changes is in [HARDWARE.md](HARDWARE.md#h2-x11-or-wayland).
- **The setup:**

  ```bash
  VITACTL=src/linux/vitactl.py
  DEST=/tmp/sync-vita-tests-$(date +%Y%m%d-%H%M); mkdir -p "$DEST"
  testing/run-auto.py --dest "$DEST"            # every auto test, about 14 minutes
  testing/run-auto.py --quick --dest "$DEST"    # the quick pass
  testing/run-auto.py --only C6,C7              # some tests
  ```

  The runner never deletes or replaces anything on the Vita: the F tests
  write under a new `ux0:data/VitaSync-test/<run>/`, and at the end it
  prints the commands that remove it, each run only after a `[y/N]`.
  **Claude asks the user before each one** (one OK, one command). It stops
  a cast it started; a cast already running is stopped only with
  `--stop-cast` or a yes. During the C input tests it **floats** the
  Vita's X devices (`xinput float`): test clicks and keys reach the PC's
  kernel, which the runner reads, but not the desktop. They are put back
  at the end.
- **By hand**, every shot goes to `$DEST`, numbered:
  `$VITACTL shot "$DEST/01-<what>.png"`. Look at each one before the next
  input.

## Quick pass

About 3 minutes with the runner (`testing/run-auto.py --quick`), after any
change: B1, B2, B4, V1 (look at its shot), I2, F1, then with VitaSync
Cast open: C1, C2, C4, C6, C19.

## B: start-up

### B1. The plugin takes USB (auto)

Commits: 5e1bec9, a14b6cf, 1899fdd, 319857d.

- **Do:** after henlo, wait for `054c:1337` in `lsusb`, then
  `$VITACTL status`.
- **Pass:** `054c:1337` there; `status` finds the hidraw and video devices
  and shows `plugin: build N`.
- **Record:** the build.

### B2. The PC's input devices (auto)

Commits: 02a55bf (gamepad, touchscreen), 7cea219 (keyboard, pointer),
d5cfe4e (mouse; the pointer gets its own device).

- **Do:** `grep Name= /proc/bus/input/devices`; the absolute pointers X
  sees (`vitactl.cast_pointer_ids()`, the touch area's devices).
- **Pass:** "SONY PSVita" twice (the gamepad and the long press's
  absolute pointer), "SONY PSVita Touchscreen", "SONY PSVita Mouse", "SONY
  PSVita Keyboard"; two absolute pointers in X (the pointer and the
  touchscreen; not the mouse, which is relative).
- **Record:** the names.

### B3. The pointer stays put, and visible, at connect (semi)

Commits: 7cea219, 1965fbc (visible again).

- **Do:** the user leaves the PC's mouse pointer somewhere in the middle of
  the screen, restarts the Vita and runs henlo, then goes on with the same
  touchpad or mouse as before. Again with the plugin coming back after
  VitaShell's USB transfer closes.
- **Pass:** when the plugin comes up, the pointer hasn't moved (1 px at
  most), and it is visible about 5 s later. In Cinnamon it disappears for
  about 3 s first: muffin hides it when a touchscreen appears, and the
  plugin's mouse then moves right and back by one, which shows it again.
  Nothing else is sent to the touchscreen, the pointer or the mouse until
  they're used.
- **Record:** what the user saw. In Cinnamon, the visibility can be read:
  `gdbus call --session --dest org.Cinnamon --object-path /org/Cinnamon
  --method org.Cinnamon.Eval "imports.gi.Meta.CursorTracker.get_for_display(global.display).get_pointer_visible()"`.

### B4. The plugin's version (auto)

Commits: 2ccd87a.

- **Do:** `$VITACTL version`, and `status` for the build.
- **Pass:** the plugin's version is vitactl's (`2.0.0-dev` from the
  repository, the plain version from a release), its build is the one
  `status` shows, and no `warning:` line.
- **Record:** the output.

### B5. The plugin comes up with the kernel's memory full (semi)

Commits: c367049.

- **Do:** the user restarts the Vita, runs henlo and opens VitaSync Cast
  right away, before the plugin takes USB (about 40 s). Then `$VITACTL
  status`, and `watch start` with a shot.
- **Pass:** `054c:1337` comes up as in B1, and `status` says "frame buffer:
  in video memory (the kernel's RAM was full)"; the video runs at its usual
  rate (V2). "In the kernel's RAM" means the app was opened too late:
  nothing was tested, start again.
- **Record:** the "frame buffer" line, the frame rate.

## V: video

### V1. The Vita's screen on the PC (shots)

Commits: 8496559, 87418d7, bad0d1d.

- **Do:** `$VITACTL watch start`, `$VITACTL watch status`, a shot.
- **Pass:** the last frame is under 1 s old; the shot is 960x544 and shows
  what the Vita shows.
- **Record:** the frame's age, what the shot shows.

### V2. Video sizes and frame rates (auto)

Commits: 87418d7, a1a2a24, bad0d1d.

- **Do:** for 480x272 and 960x544: `watch start --size WxH`, `record 4`,
  `analyze`.
- **Pass:** "frames/s delivered": at least 55 at both sizes
  (about 60 is normal).
- **Record:** both rates.

### V3. Input right after watch stop (auto)

Commits: bf04255.

- **Do:** `watch stop`, 1.5 s, then `hold L 1500` and `status` during it.
- **Pass:** "console sees: L".
- **Record:** the line.

### V4. `watch start` lights a dark screen (semi)

Commits: 2ca6af3.

- **Do:** `watch stop`, no cast (while `watch` runs, the plugin keeps the
  screen lit). Open the VitaSync Cast app and leave it on its idle
  screen ("Waiting for the PC"): it keeps the Vita out of standby while the screen dims, then
  goes dark (as in C15). Leave the Vita untouched until the screen is
  off, then `$VITACTL watch start` (video only) and a shot. Then `watch
  stop`, unlock, back to the app, wait until the screen is off again,
  and do the same with `watch start --audio`.
- **Pass:** both times the Vita's screen lights by itself within about a
  second of `watch start`, without a touch, and the shot is live: the
  Vita locked itself when the screen went off, so it shows the lock
  screen with the current time, not the app's idle screen.
- **Record:** what the user sees, the build `status` gives.

### V5. Control requests back to back (auto, whole run only)

Commits: 9f37c1f.

`watch start` froze the Vita now and then (kernel log: `Failed to query
(GET_CUR) UVC probe control : -110`): the Vita's USB driver, SceUdcd, can
wait forever, interrupts off, for data that came right behind its request.
The plugin works around it (`uvc_udcd_process_request`, `ep0_wait_data` in
`main.c`). Before that, the probes froze the Vita within 12, every time.

- **Do:** `watch stop`, then `testing/probe_stress.py`:
  - `--stats --input --count 10000`, three times: the probes `watch start`
    sends, without the video, with other requests and input meanwhile;
  - `--reports --count 30000`: input reports over the control endpoint;
  - `--start --count 10`: real `watch start` / `watch stop`.
- **Pass:** every run says "passed". At the first failure the script stops
  and says what still answers; the Vita is then probably frozen (hold the
  power button, then henlo).
- **Record:** the counts and the slowest request.

## A: the Vita's sound

### A1. The Vita's sound in watch, record and analyze (auto)

Commits: c9f6802, ecbb67b, 8e96e19, 4470805, f6c8dc5.

- **Do:** `watch start --audio`; `record 5` during VOLUP then VOLDOWN (the
  volume's own click); `analyze`.
- **Pass:** `watch status` says "with sound"; `analyze` has a `sound:`
  section. "Silent all along" passes too if nothing played (the volume
  click is quiet at low volume).
- **Record:** the sound line.

### A2. The Vita's speaker during the capture (semi)

Commits: 3019731.

- **Do:** with the Vita's volume up, `watch start --audio`, then play
  something with sound on the Vita (the PS button's sound, a game); `status`.
- **Pass:** the user still hears it on the Vita; VOL± still changes it;
  `status` says "Vita speaker: playing the captured sound".
- **Record:** what the user heard.

### A3. A Bluetooth headset during sound capture (semi)

- **Do:** (a) connect a Bluetooth headset, play something on the Vita,
  `status`; (b) `watch start --audio`, `record 5`, `status`; (c) `watch
  stop`; (d) disconnect the headset; (e) without the headset, `watch start
  --audio`, then connect it, `status`; (f) disconnect it with `watch`
  still running, `status`, `record 5`, `analyze`; `watch stop`.
- **Pass:** the headset sounds normal all along and the speaker after it;
  in (b) `record` notes the sound will be silent and `status` says
  "refused"; in (e) `status` says "taken by the system"; in (f) `status`
  says "capturing the Vita's sound" again and `analyze` finds sound.
- **Record:** the "audio route" lines: which mixer the headset puts in
  readback (SrcMix1, SrcMix0 or both), and what the user heard.

### A4. Wired earphones during sound capture (semi)

- **Do:** `watch start --audio`, something playing on the Vita; plug
  earphones into the jack, `status`, `record 5`, `analyze`; unplug them,
  `status`, `record 5`, `analyze`; `watch stop`.
- **Pass:** the sound moves to the earphones, then back to the speaker,
  normal both times, VOL± works; `status` says "capturing the Vita's
  sound" after each (with "route taken back once"), and both recordings
  have sound. Up to e10407a the capture failed on the unplug: a 5th
  route reset in the same capture.
- **Record:** the two sound lines.

## I: input from the PC

### I1. Swipes and the volume bar (shots)

Commits: 96f82a3, 1b049fe.

- **Do:** on LiveArea: `swipe 480 450 480 100` and a shot, `swipe 480 100
  480 450` and a shot, `press VOLUP` and a shot right away, `press VOLDOWN`.
- **Pass:** the page changes, then comes back; the volume bar shows (from
  build 126 the system's overlay is in the picture, over games too).
- **Record:** what each shot shows.

### I2. Buttons held, sticks left alone (auto)

Commits: 96f82a3, 1d83696, 4f621f9.

- **Do:** `status`, then `hold L 1500`, `status` during it and after. Hands
  off the sticks.
- **Pass:** during: "console sees: L", both sticks where they were before
  (±12; at rest they may be off 128); after: nothing held, front and rear
  touch up.
- **Record:** both lines.

### I3. Front and rear touch (auto)

Commits: 96f82a3.

- **Do:** `touch 480 272 1500`, then `touch --rear 480 272 1500`, `status`
  during each.
- **Pass:** "front touch down", then "rear touch down", and touch reads
  patched for each.
- **Record:** the lines.

### I4. Quitting the app in front (shots)

Commits: 2636b7b.

- **Do:** open VitaSync Cast (or any app), then `$VITACTL kill` and a shot.
- **Pass:** LiveArea, without the app's page (PS, then the page peeled off).
- **Record:** the shot.

### I5. Input over EP0 (SET_REPORT) (auto)

Commits: 68e77da.

The PC's report sent as a SET_REPORT on EP0, the way Windows may send it,
instead of the interrupt endpoint `vitactl.py` uses. Linux sends it there
as a Feature report (`testing/ep0_input.py`, `HIDIOCSFEATURE`).

- **Do:** `testing/ep0_input.py button L 1500`, then
  `testing/ep0_input.py touch 480 272 1500`, `status` during each and after
  (`--status` prints it halfway through).
- **Pass:** "console sees: L", then "front touch down" with touch reads
  patched, "reports received" going up; after: nothing held, both touches
  up.
- **Record:** the lines.

### I6. `status` sees the sticks (auto)

Commits: 4f621f9.

- **Do:** `status`, then `stick L 255 0 1500` and `stick R 0 255 1500`,
  `status` during each and after. Hands off the sticks.
- **Pass:** during: the moved stick at those values plus its distance from
  128 at rest (±3: the firmware adds the two; at rest at 122, 255 gives
  249), the other where it was before (±3), "stick emulation on"; after:
  both back (±3), emulation off.
- **Record:** the values.

### I7. The other stick stays the user's (semi)

Commits: 4f621f9.

- **Do:** the user holds the left stick about halfway to the right;
  `status`. Still holding it, `stick R 255 128 1500` and `status` during it.
- **Pass:** `status` shows the left stick where it's held, both times (not
  twice as far the second time); the right one near 255,128 the second time.
- **Record:** both lines.

### I8. Taps in the system message box (semi)

Commits: 54a0ffd.

- **Do:** in an app that opens the system's message box (`sceMsgDialog`;
  the user opens it), hold a tap away from its buttons
  (`touch 480 240 1500`) with `status` during it, then `touch` each button
  (one button: 480,445; two: 305,445 and 655,445). Then the same box
  closed by the user's finger.
- **Pass:** `status` shows about 60 front reads patched in 0.5 s, against 30
  with no box; one tap closes the box, with the button tapped; the finger
  works as before.
- **Record:** the reads, and what each tap did.

## F: files over USB

The plugin's own file transfer, over the cable (build 121+). The runner
works in `ux0:data/VitaSync-test/<run>/`; by hand, use a new folder there
too.

### F1. Push, stat, pull (auto)

Commits: 9486e5d, 6c97679.

- **Do:** `push testing/usb-test.txt` into the folder, `stat` it, `pull` it
  back, compare.
- **Pass:** 175 bytes both ways, identical.
- **Record:** the `stat` line.

### F2. mkdir, mv, ls (auto)

Commits: 9486e5d.

- **Do:** `mkdir` a subfolder, push a file into it as `a.txt`, `mv` it to
  `b.txt`, `ls`.
- **Pass:** `b.txt` listed, `a.txt` gone.
- **Record:** the listing.

### F3. Folders with -r (auto)

Commits: 9486e5d.

- **Do:** a local folder with three files, one in a subfolder (70 KB of
  random bytes among them): `push -r`, `pull -r`, compare.
- **Pass:** all three back, identical.
- **Record:** the result.

### F4. What is refused (auto)

Commits: 9486e5d.

- **Do:** `ls vs0:`; `push` over an existing file without `--yes` and
  without a terminal.
- **Pass:** both refused (vs0: isn't served; replacing needs a yes).
- **Record:** both messages.

### F5. Speed (auto)

Commits: 9486e5d, abbdc3f.

- **Do:** an 8 MiB random file: `push`, `pull`, compare.
- **Pass:** identical, both at least 5 MB/s (about 10 up, 15 down is
  usual).
- **Record:** both rates.

### F6. An interrupted copy resumes (auto)

Commits: 4753328.

- **Do:** a 32 MiB random file: `push`, Ctrl+C halfway, `stat` the
  `.vstmp` left on the Vita, `push` again; `pull`, Ctrl+C halfway, `pull`
  again; compare.
- **Pass:** both second copies say "resumed at" (not 0), the file comes
  back identical, no local `.vstmp` is left.
- **Record:** the two partial sizes and where each copy resumed.

## Y: VitaShell alongside

VitaShell is opened through VitaDeploy (VitaDeploy > File Manager). While
its FTP server runs in the background, PS is locked until it's closed:
SELECT brings the dialog back, ○ Cancel disconnects. The FTP address comes
from `.claude/vita-testing.md` (`VITA_IP`, `FTP_PORT`;
`FTP="ftp://$VITA_IP:$FTP_PORT"`).

### Y1. FTP in the background, with the video on (shots)

Commits: 2812a75, 96f82a3.

- **Do:** with `watch` running, open VitaDeploy > File Manager (`press`
  UP/DOWN/CROSS, reading the shots). In VitaShell's settings (START), set
  **SELECT button** to FTP and leave them. `press SELECT`, a shot,
  `press CROSS` (keep it in the background), a shot, then
  `curl -sS --connect-timeout 5 "$FTP/ux0:/" | head -5` and `watch status`.
- **Pass:** the dialog shows the FTP address; after OK an icon shows left
  of the clock; `curl` lists the card; the last frame is still under 1 s
  old.
- **Record:** the address, what SELECT was set to before (it stays on FTP).

### Y2. A file over FTP, read on screen (shots)

Commits: 2812a75.

- **Do:** `curl -sS --fail -T testing/ftp-test.txt
  "$FTP/ux0:/data/VitaSync-test/ftp-test.txt"` (the folder made first with
  `$VITACTL mkdir`), then its size (`curl -sSI ... | grep Content-Length`).
  In the File Manager, open it (the list doesn't refresh by itself: leave
  the folder and come back in), a shot, `press CIRCLE`. Then delete it
  over FTP (`curl -Q "DELE /ux0:/data/VitaSync-test/ftp-test.txt"`), **after
  asking the user**.
- **Pass:** 161 bytes both sides; the shot shows every line of
  [testing/ftp-test.txt](../testing/ftp-test.txt), with `Marker:
  VITACTL-FTP-7F3A`; after the delete, the listing no longer has it.
- **Record:** the text as read.

### Y3. Closing FTP (shots)

Commits: 2812a75.

- **Do:** `press SELECT` (the dialog), `press CIRCLE` (Cancel), a shot;
  `curl -sS --connect-timeout 5 "$FTP/ux0:/"`; `press PS`, a shot.
- **Pass:** the icon by the clock is gone, `curl` fails to connect, PS
  reaches LiveArea.
- **Record:** each check.

### Y4. VitaShell's USB transfer, and back (semi)

Commits: cf99c1f, 5808754, b6df1ac.

- **Do:** after some video and input, the user opens VitaShell's USB
  transfer (START in VitaShell, or SELECT set to USB), checks the card
  shows up on the PC, then closes it.
- **Pass:** `054c:1337` leaves while USB transfer is open, the Vita's card
  appears, and `watch status` says "waiting for the Vita"; after closing it,
  `054c:1337` is back by itself within about 5 s, `watch` restarts by itself
  (`watch status` running, a new shot, no `watch start`) and input works
  again. No freeze.
- **Record:** the times (`$XDG_RUNTIME_DIR/vitactl/watch.log` has when the
  Vita left, came back and the video restarted), anything that hung.

## C: cast to the Vita

The PC's picture and sound on the Vita (VitaSync Cast), the Vita's
controls back on the PC. The runner starts `cast start --test` with the
built-in map and asks the user to open the app if it isn't reading. The
input tests read what the plugin sent from the PSVita's hidraw device
(`testing/hid_events.py`) and the gamepad from `/dev/input/js*`
(`testing/js_events.py`); X isn't used for them (see
[Normal, not failures](#normal-not-failures)).

### C1. The link to the Vita (auto)

Commits: 12f36b5.

- **Do:** with no cast running, `cast --bench 5`.
- **Pass:** at least 10 MB/s.
- **Record:** the rate.

### C2. The test pattern on the Vita (auto)

Commits: 06a4098, 31971b9, ac3b73c.

- **Do:** `cast start --test`, the app reading; the cast's counters 20 s
  apart; `record 5` with `watch` and `analyze`.
- **Pass:** at least 55 pictures shown a second, no drop for a full queue,
  no decode error, no sound underrun; the recording has at least 40
  different pictures a second (`watch` itself delivers about 53).
- **Record:** the counters, the recorded rate.

### C3. Stop and start (auto)

Commits: 31971b9.

- **Do:** `cast stop`, 3 s, a shot; `cast start --test` again, a shot.
- **Pass:** the stopped shot is the app's idle screen, dark blue on the
  whole (no channel of the mean colour over 90, blue the highest);
  the app reads the new cast and the picture changes.
- **Record:** both colours.

### C4. The gamepad (auto)

Commits: 02a55bf, 7cea219.

- **Do:** with the built-in map: `press` × ○ △ □ L R SELECT START, `touch
  --rear` in each corner (200,100 760,100 200,450 760,450), `press UP`,
  `stick L 255 0`, `stick R 0 255`, while reading js.
- **Pass:** buttons 0, 1, 3, 4, 6, 7, 10, 11 and 8, 9, 13, 14 (the rear
  corners), nothing else; both sticks to their ends; the hat's Y axis up.
- **Record:** the buttons and axes seen.

### C5. Tap and drag on the touchscreen (auto)

Commits: 02a55bf, 7cea219.

- **Do:** `touch 480 272 100`, then `swipe 100 100 600 400 400`, reading
  the reports.
- **Pass:** the tap: tip down at panel 960,544, then up at the same place
  (a tap is held 16 ms at least); the drag: tip down from about 200,200 to
  about 1200,800, released where it last was (not at 0,0: build 150 moved
  the pointer to the corner); no mouse button.
- **Record:** the reports.

### C6. Long press: a right-click under the finger (auto)

Commits: 7cea219, d5cfe4e.

- **Do:** `touch 300 200 800`, reading the reports.
- **Pass:** a pointer report with the right button at panel 600,400, then
  released; no touchscreen tip (a still finger waits 500 ms before it is
  anything).
- **Record:** the reports.

### C7. A map: keys, mouse, nothing, sticks as mouse (auto)

Commits: 7cea219, d5cfe4e, 9e01fd0.

- **Do:** `cast map` a file with START = KEY_ESC, SELECT =
  KEY_LEFTCTRL+KEY_A, R = MOUSE_RIGHT, REAR_UL = none, RSTICK = MOUSE,
  LSTICK = SCROLL; then `press START`, `press SELECT`, `press R`, `touch
  --rear 200 100`, `stick R 255 128 500`, `stick L 128 0 500`, `stick L
  255 128 500`.
- **Pass:** a keyboard report with Esc (0x29); one with Ctrl and A (mods
  1, key 4); the mouse's right button; no gamepad button 8; the mouse
  moving right more than 50 px; the wheel turning up in 1/120 notch (the
  PC set the resolution multiplier; protocol 7): at least 240 in all, not
  only multiples of 120 (whole notches would give about 7); the horizontal
  wheel turning right, at least 240.
- **Record:** each.

### C8. Changing the map live; a bad line refused (auto)

Commits: 7cea219.

- **Do:** `cast map` back to the built-in map, `touch --rear 200 100`; then
  `cast map` a file whose line 2 is `START = KEY_ESCAPE`; `cast map --show`.
- **Pass:** the rear corner is gamepad button 8 again, without restarting
  the cast; the bad file is refused, naming line 2; `--show` names the map
  in use.
- **Record:** the messages.

### C9. The cast's sound (auto)

Commits: ac3b73c.

- **Do:** `watch start --audio`, `record 5` of the test pattern, `analyze`.
- **Pass:** the sound is there all along: average above −40 dB, under 10 %
  silent. (The pattern's sound is a 1 kHz tone that gets louder for a
  moment each second, so `analyze` finds no "sudden sound": that needs
  quiet before it.)
- **Record:** the sound line.

### C10. The A/V offset, measured (auto)

Commits: ac3b73c.

- **Do:** `testing/av_offset.py make` a clip (black, a white flash and a
  beep together at each second), `cast start` it, `record 8` with sound,
  `testing/av_offset.py measure` the recording. Twice: at 60 pictures a second,
  then at 24, as a film (`make CLIP.mkv 24`). The runner casts over USB; by
  hand, the same with `cast start --wifi`, the cable still in to record.
- **Pass:** for each clip, at least 4 flashes paired with beeps; sound after
  picture within ±80 ms (the cast holds the sound back by `--av-offset`: by
  default 30 ms for a file, 160 over Wi-Fi or with an ffmpeg older than 7, and
  one picture more at 24; the desktop's 80 is C27's). Each cast start skews a
  file's picture and sound by up to about ±25 ms.
- **Record:** the median and the spread. If it is far from 0 over several
  starts, change `CAST_AV_OFFSET_FILE_MS` in `vitactl.py` by that much
  (`CAST_AV_OFFSET_FILE_OLD_MS` with an ffmpeg older than 7).

### C11. The desktop for a minute (auto, whole run only)

Commits: 31971b9, ac3b73c, 02a55bf.

- **Do:** `cast start` (the screen, its sound through the "PSVita" output),
  the counters 60 s apart; then back to the test pattern.
- **Pass:** at least 50 pictures shown a second, no drop for a full queue,
  no sound underrun; the cast's log names the touchscreen's and pointer's
  X ids (under Wayland, "placed by the desktop"); after the cast, the PC's default output is the one it was.
- **Record:** the counters.

### C12. The app in the background releases everything (semi)

Commits: 02a55bf, 29988a8.

- **Do:** with a cast and `testing/hid_events.py 15 --pad` running, the
  user holds ×, then START + SELECT for 1 s as well (the app's menu
  opens), and only then lets go; then picks "Quit the app", and opens the
  app again. (Until build 162 this was done with PS, which goes to the PC
  during a cast since build 168; until the menu, START + SELECT quit.)
- **Pass:** when the menu opens, one gamepad report with no button, with
  every button released at once, and nothing after it; the cast goes on
  after coming back (the map is sent again: the cast's log says "app
  back").
- **Then, the counters:** PS is locked while pictures come, so the app
  goes to the background just before a cast starts: `cast stop`, wait
  3 s, then `$VITACTL press PS & sleep 0.1; $VITACTL cast start --test`.
  4 s later `status` shows "app NOT reading, queued 16" (the queue filled
  before the plugin counted the app gone; it holds 8 or 4 when the kernel
  was short of RAM as the app first opened); touch Continue (480,315) and
  read it again 4 s later. If the app stayed in front (PS lost the race
  to the cast's first message), try again. Do it five times.
- **Pass:** "queue full" stays at 0, away and back; only "no app" grows.
  Back, `status` has one keyframe asked for by the Vita (ffmpeg 6.1 and
  newer), sent within 400 ms. (Until 2026-12-17, 1 or 2 "queue full" in
  about one round out of five: the app's reader wrote its log lines to the
  memory card itself and stopped for up to 176 ms after a return.)
- **Then, PS:** back from the last round, with the cast still running,
  `$VITACTL press PS` three times, a shot after each; then `cast stop` and
  `press PS` once more.
- **Pass:** during the cast the picture stays (no LiveArea); after the
  stop, LiveArea opens. The app's log has, after "log opened again", "back
  from the background: PS lock was on" then "PS button locked: it goes to
  the PC (0x00000000)", and "PS button unlocked" at the stop (until
  2026-12-16 the lock was lost there: each PS opened LiveArea).
- **Record:** the reports' times; the counters of each round.

### C13. On the desktop, by hand (semi)

Commits: 31971b9, ac3b73c, 7cea219, d5cfe4e.

- **Do:** `cast start --map desktop` (the profile from
  `src/linux/cast-map.example.conf`), with `watch` stopped (both at once
  starve the PC's CPU: the sound crackles); the user plays a video on the PC
  (its sound goes to the Vita by itself),
  then uses the Vita: taps, drags, a long press, the right stick, the left
  stick, L and R.
- **Pass:** the picture is smooth and the sound clean and in step (on the
  speaker, earphones or a Bluetooth headset); a tap clicks where tapped; a
  long press opens the right-click menu there; the pointer stays where the
  finger lifts; the right stick moves the pointer (a half push already
  does), the left one scrolls (the first notch at once); L and R click where
  the pointer is.
- **Record:** what the user says.

### C14. Editing the map (semi)

Commits: 7cea219, d5cfe4e.

- **Do:** with a cast running: `vitactl.py map learn test`, click on the
  PC (touchpad or mouse), then press START on the Vita, then F5 on the PC
  (on the Acer laptop, F5 without Fn is Super+P: `KEY_LEFTMETA+KEY_P`),
  then Ctrl+C; `vitactl.py map edit test`, change a row, Save and apply.
- **Pass:** `~/.config/vitasync/cast-map.conf` gets `[test]` with `START =
  KEY_F5`, comments kept: the click before START isn't learned (until
  2026-12-17 it was: `START = MOUSE_LEFT`); the window shows the file's
  values and its change lands in the file and, with `cast map --show`, in
  the cast.
- **Record:** the lines written.

### C15. The screen stays on during a cast (semi)

Commits: e45982d.

- **Do:** in the Vita's settings (Power Save Settings), set standby to its
  shortest time. `watch stop` (the plugin keeps the screen lit itself
  while the video or sound streams, which would hide the app's part).
  `cast start` with a video playing on the PC; leave the
  Vita untouched for longer than that time. Then `cast stop` with the app
  still open and wait until the screen is off, then `cast start` again.
- **Pass:** during the cast the screen stays bright and the Vita doesn't go
  to standby. After `cast stop` the screen dims, then turns off, but the
  Vita stays out of standby. On the next `cast start` the screen lights up
  by itself. The app's log (`ux0:data/VitaSyncCast/log.txt`) has
  "stream: screen kept on (display on = 0x00000000)" and "stream stopped:
  screen may dim" at each switch.
- **Record:** what the user sees, the log lines.

### C16. The Vita's keyboard types on the PC (semi)

Commits: 0dcf032, the `KEYBOARD_LINES` one (○ types the text).

- **Do:** `cast start` with a map where TRIANGLE = KEYBOARD (the
  `desktop` profile of `cast-map.example.conf`, or a copy of it as a map
  file), with a text editor focused on the PC; Caps Lock off. Press △ and
  type ``Azerty éèàçù âêë @#{[|`\^]} 123`` plus a letter the PC's layout
  lacks (ñ on fr), then ↵. Open it again, type `two`, and close it with
  ○. Open it again, type, and close it with the ✕ at the top left, by
  hand (a `vitactl.py touch` there doesn't close it). Open it once more
  and hold START + SELECT for 2 s, then hold them again and pick "Quit the
  app" in the menu.
- **Pass:** the editor gets exactly the text typed, minus ñ (in the PC's
  layout, which `cast start` writes to its log as "keyboard: fr"), then
  `two`; the ✕ types nothing; while the keyboard shows, the sound goes on
  and nothing reaches the PC (the editor keeps the focus through all the
  taps); after it closes, the picture moves again at once and the press
  that closed it doesn't reach the PC (○ is Backspace in `desktop`:
  nothing is erased). The first START + SELECT closes the keyboard (START
  counts as OK, empty text: nothing typed), the second opens the menu. The
  app's log has "keyboard: open", "keyboard: closed (result 0x00000000,
  button 2, N characters ...)" (button 1 for ○; result 0x00000001,
  button 0 for the ✕) and "keyboard: typed N characters, 1 skipped ...
  U+00F1".
- **Record:** the text that came out, the log lines (frames per second).

On 2026-12-11 (d7e2134), only what changed: ↵ typed `one`, ○ typed
`two`, the ✕ typed nothing. The accented text and START + SELECT were not
run again, so the last full pass stays 0dcf032.

### C17. The PS button goes to the PC (semi)

Commits: 10c41a9. Not automatic: vitactl's PS is an emulated kernel
button, which the plugin's read of the controls doesn't see.

- **Do:** `cast start` with the default map, the app in front; run
  `testing/js_events.py 60` on the PC. On the Vita, press PS, then hold it
  2 s, then hold ✕ 2 s. Then `cast stop`, wait 2 s, and hold PS 2 s. Then
  `cast start` again, quit with START + SELECT and the menu, and press PS.
- **Pass:** during the cast, `js_events.py` shows button 12 (MODE) for
  each PS press (about 2 s for the hold) and 0 (SOUTH) for ✕; the Vita
  stays on the picture: no LiveArea, no stop symbol, no quick menu. After
  `cast stop`, and after quitting, PS opens the quick menu or LiveArea as
  usual. The app's log has "PS button locked: it goes to the PC
  (0x00000000)" at each start and "PS button unlocked: the Vita's again
  (0x00000000)" at each stop.
- **Record:** what `js_events.py` printed, the log lines.

### C18. The idle screen (semi)

Commits: 911cb35, 2e906ad, bd4ee8c.

- **Do:** `watch start`, no cast; open the app. Two shots 0.3 s apart.
  `cast start --test`, 3 s, `cast stop`, a shot within 1 s and another
  3 s later. `cast start --test` again, 3 s, then kill it without its
  STOP: `P=$(cat /run/user/$(id -u)/vitactl/cast.pid); K=$(pgrep -P $P);
  kill -9 $P` (not `pgrep -f "cast _run"`: it also matches the shell
  running it), 3.5 s, a shot, then `kill $K` (its ffmpeg, which `cast
  stop` no longer finds). Then `watch stop`: the user reads the bottom row,
  unplugs the cable, reads it, plugs it back in, reads it. Then leave the
  app untouched until the screen is off.
- **Pass:** the first shots show "VitaSync Cast", "Waiting for the PC",
  the four `vitactl.py cast` commands and the footer with the app's
  version; they differ only in the spinner under the state line. After
  `cast stop`: "The cast stopped" in both shots, and "stop" in the app's
  log (up to 01.03's first build, STOP was taken for a timeout: "No
  picture for 2 s" and "no stream for 2 s" instead). After the kill: "No
  picture for 2 s".
  The spinner turns on all of them. Above the footer, the plugin's version
  (green dot), "PC connected" (green) and "Video capture on: it can slow a
  cast" (amber); "Video capture off" within a second of `watch stop`. Cable
  out: "No PC on the USB cable", and "Connect the Vita to the PC with its
  USB cable." under the spinner; back in: "PC connected" again. Opened right
  after henlo, before the plugin takes USB (about 40 s): "USB used by the
  system" (amber), then "PC connected" by itself. The log has
  "plugin <version> (build N), state 0x…". Without `watch`, the screen still
  dims and goes off as in C15 (the spinner doesn't count as a cast): the
  app's log has no "stream: screen kept on" between the casts.
- **Record:** the shots, the app's version on screen.

### C19. The app's version (auto)

Commits: 2ccd87a.

- **Do:** with the app reading a cast, `$VITACTL version`; the cast's
  `cast.json` has the same under `versions`.
- **Pass:** the Cast app's version is vitactl's, no `warning:` line. An
  app older than 2.0.0 shows as "older than 2.0.0" with a warning.
- **Record:** the output.

### C20. Sound on both (auto, whole run only)

Commits: dac8c66.

- **Do:** `cast start --also-local` (the screen, its sound from the PC's
  default output); a 1 kHz tone played on the PC's default output (it
  beeps on the PC), `record 5` with `watch --audio`, `analyze`; then back
  to the test pattern.
- **Pass:** the recording has the tone all along: average above −40 dB,
  under 10 % silent; no "PSVita" output loaded during the cast; the PC's
  default output is the one it was.
- **Record:** the sound line.

### C21. Sound on both, by ear (semi)

Commits: dac8c66.

- **Do:** `cast start --also-local`, the user plays a video on the PC
  (any player, no output to pick); then lowers the PC's volume, mutes it,
  unmutes it; then switches the PC's default output (headphones, a
  Bluetooth headset, HDMI) during the cast, and back.
- **Pass:** the sound plays on the PC and on the Vita, the Vita's about
  0.1 s behind, in step with the Vita's picture; the cast goes on through
  the switches (`status`: the app reading, sound messages going up).
- **Record:** whether the PC's volume and mute change the Vita's sound,
  and whether the Vita keeps the sound after a switch of output (or falls
  silent until the cast restarts).

On 2026-12-11 (dac8c66): sound on both, the Vita slightly behind; the
PC's volume and mute leave the Vita's sound as it was (PipeWire's monitor
comes before the output's volume); the cast followed every switch, to the
headphones (a port of the same output) and to a Bluetooth headset, then
from its hands-free mode to its A2DP mode (each a new output). Hands-free
mode (16 kHz mono) sounds bad in the headset: Cinnamon's Sound settings
(its input meter) and the "Handsfree" device put it there; choose the
"Headset" device or the A2DP profile.

### C22. Several lines from the Vita's keyboard (semi)

Commits: the `KEYBOARD_LINES` one.

- **Do:** `cast start` with a map where SQUARE = KEYBOARD_LINES and
  TRIANGLE = KEYBOARD (the `desktop` profile of `cast-map.example.conf`,
  or a copy of it as a map file), a text editor focused on the PC, Caps
  Lock off. Press □ and type `ab`, ↵ ("Saut de ligne"), `cd`, ↵, ↵, `ef`,
  then close with the collapse button (bottom left). □ again: `gh`, then
  ○. □ again: `zz`, then the ✕ at the top left, by hand. Then △: `one`,
  ↵. Throughout, hold the Vita with a finger resting on its back (the
  rear corners are none in `desktop`).
- **Pass:** the dialog has no clear button in its text box, and ↵ starts
  a new line in it without closing it. The editor gets `ab`, `cd`, an
  empty line, `ef`, then `gh`, then `one`; `zz` never comes. The controls
  reach the PC again as soon as the keyboard closes, finger on the back or
  not (a control mapped to none isn't waited for). The app's
  log has "keyboard: open (several lines)", then "keyboard: closed
  (result 0x00000000, button 1, 9 characters, 0 CR, 3 LF ...)" for the
  first, result 0x00000001 for the ✕, and "keyboard: open" (no "several
  lines") for △.
- **Record:** the text that came out, the log lines.

### C23. The gyroscope moves the pointer (semi)

Commits: the `GYRO` one.

- **Do:** `cast start` on the desktop with a map file whose `[default]`
  is the example's `desktop` profile plus `GYRO = MOUSE`,
  `REAR_UL = GYRO_HOLD`, `GYRO_SPEED_X = 10` and `GYRO_SPEED_Y = 5`. A
  finger on the upper left of the rear touchpad, turn the Vita right and
  left, then tilt its top towards you and away; lift the finger, turn it
  again. Hold it still with the finger on for a few seconds. Then move the
  pointer with the right stick and scroll with the left one. Then, the
  finger kept on the corner, press △ and close the keyboard with its ✕,
  and turn the Vita without lifting the finger. Last, `cast map` the same
  file with `REAR_UL = GYRO_PAUSE`, and the same through the keyboard.
- **Pass:** with the finger on, turning right moves the pointer right and
  tilting the top towards you moves it up, half as fast up and down as
  across; held still, it doesn't creep. With the finger off it stays put.
  The sticks still move the pointer and scroll. Through the keyboard, the
  finger kept on: GYRO_HOLD keeps the gyro working, GYRO_PAUSE keeps it
  paused (until 2026-12-17 the corner was held back like a press: the gyro
  stopped until the finger was lifted). With GYRO_PAUSE, the gyro
  moves the pointer until the finger touches. `cast map --show` lists
  `GYRO MOUSE` and both speeds. The app's log has "input: motion sampling
  0x00000000 ..." and "gyro: turned x ..., y ..., z ... (units)" lines
  each time the finger lifts.
- **Record:** how the pointer moved, the log lines.

On 2026-12-11 (ec46533, plugin build 200): the pointer followed the Vita
with the finger on and stayed put with it off, at 10 across and 5 up and
down, and the sticks moved it and scrolled. With GYRO_PAUSE it followed
the Vita until the finger touched. Held still, 10 s windows logged
"turned x 0.00, y 0.00, z 0.00": no creep.

### C24. The gyroscope as a DualShock 4 (semi)

Commits: 1e38e42, b62c2a4 (axes).

- **Before:** the udev rule of this version installed, and `/dev/uhid`
  open to the user (`getfacl /dev/uhid`; `sudo modprobe uhid` if not).
- **Do:** `cast start` with a map file whose `[default]` has `GYRO = PAD`
  and `REAR_UL = GYRO_PAUSE`, then start the app. In Steam, Settings >
  Controller > PS4 Controller, the gyro calibration page: the Vita flat on
  the table for 5 s; turn it right and left, tilt its top towards you and
  away, roll it left and right; then turn it with a finger on the upper
  left of the rear touchpad. Press × ○ □ △ L R SELECT START and the D-pad,
  move both sticks. Then `cast map desktop`, `cast map` the file again,
  `cast stop`.
- **Pass:** `journalctl -k` has "Registered DualShock4 controller" and no
  error. Flat on the table, the three speeds stay within about 1 °/s of 0.
  Each movement moves its own bar (tilting: pitch, the first; turning:
  yaw, the second; rolling: roll, the third), the right way, with no
  jump. With
  the finger on the back, all three read 0. The buttons and sticks show on
  the PS4 controller, and nothing on "SONY PSVita". `status` has "virtual
  DS4: N reports, N with motion; generic gamepad grabbed". The app's log
  has "input: motion dead band off" and "input: motion to the PC
  0x00000000". The DualShock 4 goes away with `desktop` and with `cast
  stop`, and comes back with the file.
- **Record:** what Steam showed, the `status` line.

Read the motion back with Steam, the kernel or SDL, not with a script that
shares `ds4_report`'s idea of the layout: on 2026-12-11 the gyro was one
byte too early (byte 12 is the temperature), and the check had the same
mistake.

On 2026-12-12 (1e38e42's code): Steam's page calm at rest and following
each movement; 16,067 reports, none with a repeated timestamp, at rest
under about 1 °/s (one peak at 2.8), and 0 with the finger on the back.
Steam's SDL 3.4 read the same motion (gravity 9.73 m/s²). The buttons and
sticks were read on the DualShock 4's event device the day before, with
the same mapping code. That run missed that yaw and roll were swapped:
noticed later that day, fixed in b62c2a4 (lying flat, gravity is on the
DualShock 4's y).

### C25. A lost picture comes back at once (auto)

Commits: 2524d14.

- **Do:** `cast start --test`, then 8 times `cast _drop` (the cast holds back
  one access unit and skips its number: the app sees a lost message), 1.1
  to 2 s apart; then 20 s with nothing lost.
- **Pass:** each time a keyframe leaves the PC within 400 ms of the loss (they
  come once a second without a request), at least 6 of the 8 asked for; no
  request in the quiet 20 s, no decode error, at least 55 pictures shown a
  second. Skipped with an ffmpeg older than 6.1.
- **Record:** the delays. The app's log has its side: "gap: seq N after N",
  then "picture back after N ms, N skipped".

### C26. No plugin (by hand)

Commits: bd4ee8c.

Needs no `test.h264` in `ux0:data/VitaSyncCast/`: the app would play it.

- **Do:** restart the Vita and hold **L** when leaving henlo's menu (no
  plugins), then open the app. Then quit, restart normally, and read the
  app's log before opening it again.
- **Pass:** a yellow screen, "The VitaSync plugin isn't loaded", with the
  line `config.txt` needs, and no status row; START + SELECT quits (no
  menu without a cast); no
  C2-12828-1 error (calling a syscall the plugin doesn't have crashes the
  app: `vsc.h`). The log has "no plugin cast", and its "stubs:" line shows
  `E3A0F000` second for both calls (`EF000000` when the plugin has them).
- **Also, after adding a syscall:** the new app with the plugin from before
  it: the app opens, "Plugin older than the app" at the bottom, and
  `cast start --test` works.
- **Record:** the "stubs:" line.

### C27. The picture's lag, measured (semi)

Commits: this test's own.

- **Do:** these parts.
  - **The PC's:** `testing/cast_latency.py pc`, without a cast, the desktop
    otherwise still. A small window flashes about twice a second. Under Wayland it
    reads the screen as the cast does, so the desktop may ask which one first.
    The same with `--no-encode` stops before the encoder.
  - **The encoding:** `testing/cast_latency.py encode FILE`, with a 60 fps video.
    No window and no Vita. The flash above isn't right for it: its noise takes
    x264 about twice as long as a video.
  - **The Vita's:** with the app built by `./build-cast.sh TIMING=1`, cast
    the screen for a minute with something moving on it, then pull the app's
    log and read its "timing:" lines.
  - **The whole, by photo:** `testing/cast_latency.py counter DIR`, open
    `DIR/counter.html` in a browser, cast the screen, and film the PC's
    screen and the Vita together for 10 s, or photograph them about 12
    times. The lag is the PC's number minus the Vita's.
  - **The whole and back, automatic:** with the same TIMING=1 app open and no
    cast running, `testing/loop_latency.py --screen`, then without `--screen`.
    It takes cast start's `--encoder`, `--fps`, `--qp` and `--bitrate`, opens no
    window without `--screen`, and needs nobody. Around 100 ms with the screen and
    70 without, no more than a few flips unanswered.
- **Pass:** the PC's part under 70 ms (median); on the Vita, the decoder
  back to 2 pictures within a second or so of taking more, the total under
  75 ms on average, at least 57 pictures a second.
- **The content matters:** a 60 fps video that the PC's graphics chip
  decodes (8-bit H.264 in VLC) gives steadier results than YouTube: 60 % of the
  pictures came within 14 to 20 ms of the one before, against 44 %.
- **Record:** the three figures. If the lag moved by more than 20 ms, check
  `CAST_AV_OFFSET_MS` too, with a video played on the desktop (C10 casts a
  file, which takes another path through ffmpeg).

The results so far are in
[PERFORMANCE.md](PERFORMANCE.md#casting-pc-to-vita). Film the two screens
side by side: a phone reads its sensor from top to bottom, so a screen at the
bottom of the frame is seen up to some 10 ms later.

### C28. The app's menu: the profile from the Vita (auto, the rest semi)

Commits: the menu's (cast protocol 9).

- **Do:** with a map file that has another profile than `[default]`:
  `cast map` a map of its own, `hold START SELECT 1300` (the menu opens),
  `press DOWN`, `press CROSS`; open it again, go down to "Remember last
  profile", `press CROSS` twice, `press CIRCLE`; open it again and `touch`
  the first row; then `press START SELECT 300` and `press CROSS`; then, in
  one go (one report a step, so square never goes up between them):
  square held, the menu opened, closed with ○, ✕ pressed, square let go and
  pressed again. The runner puts the map and the remembered profile back.
- **Pass:** the cast's map is the file's second profile, and stays after ○;
  the tap makes it `default`, and the menu closes (seen 2026-12-13: it
  said "The PC didn't answer" at once and stayed open);
  `~/.config/vitasync/cast-state.json` follows the switch, over and back;
  none of these presses reaches the PC while the menu shows; the short
  START + SELECT does (gamepad buttons 10 and 11 in one report) and opens
  nothing: the cross after it reaches the PC too. With square held through
  the menu, the PC gets square, everything released as the menu opens, the
  cross (square still held), and square again only when pressed again:
  never ○, and nothing when square is let go (until 2026-12-16 the cross
  was held back too, as long as square was down).
- **By hand, after a change to the menu** (semi): on the desktop with a
  video playing, the menu shows over the picture, which goes on, and is
  gone at once when closed; a tap on a row picks it, a tap outside closes;
  `ds4` makes the DualShock 4 appear (`status`), another profile takes it
  away; a bad line in the profile picked shows in the menu, with its
  number; "Quit the app" quits; START + SELECT held 1 s again quits too.
  Without a cast, the same hold quits. With "Remember" on, `cast stop` then
  `cast start` says "map NAME, remembered".
- **Record:** the runner's line; what the user sees. The app's log has
  "menu: open", "menu: choice ..." and "profiles: ... (the menu's choice)".

### C29. The DualShock 4's touchpad (auto, the rest semi)

Commits: the touchpad's (cast protocol 10).

- **Before:** as C24 (the udev rule, `/dev/uhid`), and the plugin and the
  app of this version.
- **Do:** the runner sends a map with `GYRO = PAD`, `TOUCHPAD = FRONT`
  and `SELECT = TOUCHPAD_CLICK`, then `touch 480 272 400`, `touch2 240 136
  720 408 400`, `press SELECT`; then the same map with `TOUCHPAD = REAR`,
  `touch --rear 480 272 400` and `touch --rear 200 100 400` (a corner).
  It reads the virtual DualShock 4's hidraw (what games get) and the
  Vita's own, then puts the default map back.
- **Pass:** one point near (961, 472), then none; two points near (480,
  236) and (1441, 708), with tracking IDs the first touch didn't have,
  then none; SELECT sets the touchpad's click (report 1, byte 7, bit 1)
  and not the gamepad's SELECT; the Vita's touchscreen (report 4) never
  goes down. With REAR: one point near the middle, and the corner is a
  point, not L2. The DualShock 4 goes away with the default map.
- **By hand, after a change to the touchpad** (semi): with the `ds4`
  profile and `SELECT = TOUCHPAD_CLICK`, Steam's PS4 controller page (or
  `evtest` on "PS Vita (VitaSync) as DualShock 4 Touchpad") shows each
  finger where it is, two at once, the click on SELECT, and the first
  finger staying put when the second lifts. A finger kept on the screen
  while START + SELECT opens the menu: the PC sees it lifted, and nothing
  until it is lifted and put down again after the menu closes.
- **Record:** the runner's line; what the user sees. The app's log has
  "input: touchpad (front panel) to the PC 0x00000000".

### C30. The front screen's corner zones (auto, the rest semi)

Commits: the zones' (`FRONT_UL` to `FRONT_LR`).

- **Do:** the runner sends a map with `FRONT_UL = TL2` and `FRONT_LR = KEY_F9`, then touches
  the upper left corner, slides from it to the middle, holds it while a second finger taps
  the middle, taps the middle alone, drags from the middle into the corner, touches the
  lower right corner, then the upper right one, which has nothing. Last, with the default
  map, the upper left corner again.
- **Pass:** a corner with a target presses it once, as long as the finger is down, even once
  it has slid out, and the touchscreen gets nothing; the middle is the touchscreen, also
  while a corner is held; a drag that ends in a corner stays a drag; a corner with nothing,
  or the default map, is the touchscreen. Nothing stays pressed.
- **By hand, after a change to the zones** (shots, semi): with a profile that maps corners
  (`ds4-alt` in `cast-map.example.conf`), the outlines and their labels show for about 3 s
  when the cast starts and when the profile is picked in the menu, then nothing is left of
  them. Two thumbs on two corners press both, while a third finger drags in the middle. A
  thumb kept on a corner while START + SELECT opens the menu: the PC sees it released, and
  nothing until it's lifted and put down again after the menu closes. With `ds4` and a corner
  mapped, the corner isn't on the DualShock 4's touchpad.
- **Record:** the runner's line; what the user sees.

### C31. The corners' size from the app's menu (auto, the rest semi)

Commits: the size row's (`CAST_CHOICE_ZONE_SIZE`).

- **Before:** a profile with `FRONT_UL = TL2` and `FRONT_SIZE` at 25 in the map file
  (`ds4-alt` of `cast-map.example.conf`).
- **Do:** the runner picks that profile and touches a point at 31 % of the width and 29 % of
  the height; opens the menu, goes down to "Corner size", `press RIGHT` twice, ○; touches the
  point again; opens the menu again and taps the row's `<`. It puts the map and
  `cast-state.json` back.
- **Pass:** the point presses L2 only at 35 %; the size is 35 in the cast and for the next one,
  then 30 after the tap; nothing reaches the PC while the menu shows.
- **By hand, after a change to the row** (shots, semi): the corners' outlines show behind the
  menu while the bar is on the row, and follow the size; held, ← and → go on to 10 and 50; the
  row isn't there for a profile without a corner (`default`). The size is still there after
  `cast stop` and `cast start`.
- **Record:** the runner's line; what the user sees.

### C32. A long profile list, dragged in the app's menu (auto, the rest semi)

Commits: the dragged list's (`menu_drag`). `testing/zones_test.py` checks the rows on the PC.

- **Do:** the runner starts a cast with a map file of 20 profiles, in a temporary
  `XDG_CONFIG_HOME` (the real one isn't touched); opens the menu, swipes five rows up, then taps the first row. It stops that cast at the end.
- **Pass:** the swipe picks nothing (the map stays `default`); the tap picks the 6th profile,
  `p05`; nothing reaches the PC while the menu shows.
- **By hand, after a change to the list** (semi): with more than 6 profiles, over a moving
  picture, the list follows the finger by whole rows and stops at both ends; the bar stays on
  screen; a finger lifted outside the panel after a drag doesn't close it; a tap still picks.
- **Record:** the runner's line; what the user sees.

### C33. The pictures a second and the lag, on the Vita's screen (auto, the rest semi)

Commits: the label's (`CAST_MSG_PC_DELAY`). `testing/meter_test.py` checks the figures on the
PC, with casts made up for it.

- **Do:** the runner casts the screen, goes to "FPS and latency" in the menu and takes a shot
  with each value: Off, Short, Detail, → again, then × (around to Off). It puts the Vita's
  setting back.
- **Pass:** no label with Off, a wider one with Detail than with Short; the PC's part is in
  `status`; nothing reaches the PC while the menu shows.
- **By hand, after a change to the figures** (shots, semi): with the `TIMING=1` app,
  `vitactl.py cast measure`, then `testing/loop_latency.py --screen` while the label shows.
  The two should agree to about 10 ms ([PERFORMANCE.md](PERFORMANCE.md#the-label-on-the-vita)); the
  loop also counts the button's way back, 3 to 4 ms. With the PC
  loaded, it goes up, then comes back. Over Wi-Fi, the transfer is longer. The setting is
  still there after the app is quit and opened.
- **Record:** the runner's line; the label's figures next to `loop_latency.py`'s.

## W: cast over Wi-Fi

The same cast, with no cable ([README](../README.md#wi-fi)). The Vita and the PC are on
the same network, and VitaSync Cast shows its Wi-Fi address at the bottom of its idle
screen. `vitactl`'s input, shots and file commands still need the cable: a test that
drives the Vita leaves it in and forces Wi-Fi with `--wifi`.

A cast over Wi-Fi makes its own "SONY PSVita" devices on the PC, next to the plugin's when
the cable is in. `testing/js_events.py --wifi` reads the Wi-Fi gamepad.

### W1. Pairing (semi)

Commits: 3abd86b, 00ef0f9, 9ba05b1.

- **Do:** `cast unpair --all`, then `cast pair` in a terminal, the app on its idle
  screen.
  - Type a wrong code, then the right one, and press ○ on the Vita.
  - Run `cast pair` again, type the right code, press ×, then run
    `cast pair --list`.
- **Pass:** the wrong code gets "Try again" and the Vita keeps showing the same code.
  After ○, the PC says it was refused and `--list` is empty. After ×, `--list` shows
  the Vita with its address. The idle screen is back each time.
- **Record:** what each side said.

### W2. Cast and controls over Wi-Fi (auto with the cable, semi without)

Commits: 00ef0f9, 9ba05b1.

- **Do:** `cast start --test --wifi`; the counters 20 s apart; then every button, rear
  corner, the D-pad and both sticks, as in C4, read on the Wi-Fi gamepad. The runner
  skips it when no paired Vita answers.
- **Pass:** `status` says "link: Wi-Fi"; at least 55 pictures shown a second, no decode
  error; every control arrives on the Wi-Fi gamepad, and none on the USB one. Under 55 with
  messages lost is the radio: run it again (on 2026-12-19, 52.7 with 19 lost, then 56.5,
  57.6 and 54.8 with 1 to 6). Under 55 with nothing lost is a fault.
- **Without the cable** (semi): unplug it, run `cast start --test`, and have the user
  look, listen, and press each button with `testing/js_events.py 30 --wifi` running. It
  picks Wi-Fi by itself. The picture is smooth, the beeps are clear, the buttons arrive,
  and `cast stop` brings the idle screen back.
- **Record:** pictures a second, datagrams asked again and recovered, messages lost.

### W3. Finding the Vita (semi)

Commits: 9ba05b1.

- **Do:** each time `cast start --test --wifi`, then `cast stop`:
  - as it is;
  - with `--vita` and the right address;
  - with `--vita` and an address nothing uses;
  - with the app closed.
- **Pass:** the first two cast. The other two fail within a few seconds, with a message
  that says what to check, and leave no cast running.
- **On a PC with a firewall:** the same. If the search finds nothing, `--vita` still
  works.
- **Record:** the messages.

### W4. A lost picture comes back (semi)

Commits: 1f80534, 9ba05b1, 563f38d, 6e9d32d.

With x264 the picture goes on by itself; with VAAPI it waits for a keyframe. Unlock the
Vita first: the script reads its screen.

- **x264:** `cast start --test --wifi`, then 8 times `cast _drop`, about 1 s apart: the
  cast holds back one picture for good. Then `cast stop`, and:
  - `testing/refresh_probe.py --wifi --seconds 45 --keep DIR`
  - `testing/refresh_probe.py --wifi --lose 1 --against DIR/refresh-15-lose0.mkv`, then
    the same with `--lose 3`. The script makes its clip the first time (2 minutes), and
    takes a few more to read each recording.
- **Pass:** `cast.json` (in `$XDG_RUNTIME_DIR/vitactl/`) has 8 `dropped_aus`, one
  keyframe and none asked for. The median standstill is under 100 ms with 1 lost and
  under 150 with 3 (75 and 117 on 2026-12-19), and the picture is clean again within
  0.5 s. No decode error.
- **VAAPI:** `cast start --test --wifi --encoder vaapi`, 8 times `cast _drop`, then read
  `lost_ms` in `cast.json`. Then `cast stop`, `testing/net_burst.py second` and
  `testing/net_burst.py key`: two losses in a row.
- **Pass:** each time a keyframe leaves the PC within 400 ms. After the pairs, the median
  stop is under 250 ms with `second` and under 500 with `key` (180 and 424 on
  2026-12-19).
- Natural losses add to both: look at the app's log and run it again if one is over.
- **Record:** the delays, and the scripts' lines. In the app's log, "gap" then "picture
  back after N ms".

### W5. The lag, USB against Wi-Fi (semi)

Commits: 9ba05b1, c5cefaf.

- **Do:** with the app built by `./build-cast.sh TIMING=1` and the Vita left in one
  place, `testing/loop_latency.py` and `testing/loop_latency.py --wifi` in turn, at least
  twice each; then the same with `--screen`, and with `--encoder vaapi`.
- **Pass:** USB gives about what [PERFORMANCE.md](PERFORMANCE.md#casting-pc-to-vita)
  says, or the two aren't comparable. Wi-Fi adds
  under 25 ms (16 on 2026-12-19).
- **Record:** the medians, the slowest 5 %, the messages lost.

### W6. The protocol and the signatures, on the PC (by hand)

Commits: 1f80534, 3abd86b, 9ba05b1.

- **Do:** `testing/net_proto_test.py`, `testing/net_sec_test.py`,
  `testing/net_cast_test.py`, `testing/soundbuf_test.py`, `testing/zones_test.py` and `testing/meter_test.py`. They need a C compiler, and no
  Vita: they run the app's own receiver, sessions and sound player against the PC's side.
  `--quick` shortens the first two.
- **Pass:** every case. Among others: 5 % of datagrams lost, late or twice; a datagram
  changed, replayed, or signed with another key is refused; a wrong code never pairs;
  sound missing for 20 ms leaves no silence and no click.
- **Record:** the last line of each.

### W7. The Vita goes away and comes back (semi)

Commits: 9ba05b1.

- **Do:** during `cast start --test` without the cable:
  - quit the app (START + SELECT for 1 s, "Quit the app") with a button held, wait 5 s,
    open it again;
  - put the Vita to sleep with the power button, wait 10 s, wake it, and go back to the
    app if it isn't in front.
- **Pass:** nothing stays pressed on the PC. Each time the cast resumes by itself within
  a few seconds of the app being back, with its sound and its controls profile, and a
  clean picture from the first one. `status` says "opened again", and one keyframe asked
  for each time.
- **Record:** `status` while the Vita is away and after; the app's log.

### W8. USB is unchanged (auto)

Commits: 9ba05b1.

- **Do:** with the cable in and the Vita on Wi-Fi too, `cast start --test` with no
  option, then C2, C3 and C4.
- **Pass:** `status` says "link: USB", and the three tests pass.
- **Record:** their lines.

### W9. The sound when the Wi-Fi pauses (by hand, then the ears)

Commits: 58821f5.

- **Do:** with the cable in and no cast running, `testing/sound_gaps.py`: 30 pauses of 60,
  100 and 150 ms forced in a steady tone, and the silences in the Vita's sound. It takes 3
  minutes. Then `testing/sound_gaps.py listen FILE` with some music, and listen to the Vita.
- **Pass:** no silence for the pauses of 60 and 100 ms, and under 100 ms in all for the ten
  of 150 (the app of 2026-12-18: 50, 135 and 278 ms). What the radio adds by itself is
  counted apart, as long as it doesn't fall on a forced pause. By ear: at most a slight
  waver, no click.
- **Record:** the four lines, and the app log's "stop; sound since the app started" line.

### W10. The PC's cursor stays put (semi)

Commits: 3cc6b85, 3671b70.

- **Do:** leave the PC's cursor away from the middle of the screen and don't touch the
  mouse. Start and stop a cast twice over USB (`cast start --usb`), then twice over Wi-Fi
  (`--wifi`). Then, during a Wi-Fi cast, a long press on the Vita's screen. Last, with the
  cable in: a long press during a USB cast, stop it, quit VitaSync Cast (START + SELECT for
  1 s), open it again and start another USB cast.
- **Pass:** the cursor stays where it was at each start and stop (2 px at most, about 4 s
  after a start). The long press still opens the right-click menu under the finger.
- **Record:** which start or stop moved it, and to where.

## Normal, not failures

- **Video:** about 60 frames/s at every size; at 960x544 with the system's
  overlay in the picture, about 58 (keyboard or volume bar). A game that
  barely keeps 60 may lose a frame or two a second while an overlay shows
  during a capture (System Shock: 58.7 with the volume bar up, before the DMA
  reads of 2026-12-13; 60.0 since, but at a light spot). An overlay's
  fade (a pressed key's bubble) shows as thin stripes for about 0.1 s, but
  not on the keyboard itself at 960x544. One HID receive error
  per detach.
- **VitaShell's USB transfer** stops the plugin; closing it brings the
  plugin back by itself about 5 s later, with no reboot. Twice (2026-11-25)
  VitaShell hung for about 30 s after input during a capture; PS freed it.
- **No sleep during a capture:** while `watch` streams, a short press on
  the power button doesn't put the Vita to sleep (the plugin keeps it
  awake, on purpose); after `watch stop` it does.
- **Cast counters:** drops "(no app)"
  while the app is closed or in the background, including the half second
  before the plugin counts it gone.
- **Wi-Fi:** some datagrams asked again in every cast, most of them recovered. Now and
  then a message lost, with a short stop of the picture: it depends on the radio, and
  changes from one minute to the next.
- **"N bad" in the cast counters** after `cast --bench` (C1): the bench's
  blocks aren't messages.
- **`status` right after `cast map`** may show the old map for up to 0.5 s
  (the counters file is written twice a second).
- **X with floated devices** (what the runner does) loses touch ends and
  some button releases, though the reports are right (seen 2026-12-07):
  which is why the C tests read hidraw, not X.
- **START + SELECT** (1 s: the app's menu, or quitting without a cast):
  during a cast the PC gets a short press of the one that went down first
  (Esc or Alt+Tab with the `desktop` profile), and both, when they're let
  go, if that was sooner than 1 s. Without
  a cast running (or with a plugin older than build 168), PS alone only
  puts the app in the background: to replace its eboot, peel off its
  LiveArea page too. During a cast PS goes to the PC (C17).
- **Long captures with sound:** no underrun or overflow in 35 minutes of
  `watch --audio` (2026-12-13, build 200, a game's menu), nor in 2 minutes
  with the volume bar up: the plugin's
  buffer absorbs the two clocks' drift. Over hours, one now and then would
  be that drift (a jump of about 40 ms), not a fault.
- **The app's log:** "log opened again (write = 0x80010013)" after the app
  was in the background: the Vita closes its files there.

## Which tests for which change

| changed | tests |
|---|---|
| `src/VitaSync/src/rowdma.c`, the overlay in `main.c` | V1, V2, I1, I8, and `watch start --audio` at 896x504 and 960x544 with the keyboard, then the volume bar up: right pictures, no underrun |
| `src/VitaSync/src/main.c`: USB, video, input, retake | B1, B5, V1 to V5, I1 to I3, I5 to I8, Y4, the quick pass |
| `src/VitaSync/include/usb_descriptors.h` | B1, B2, V1, A1, C4 to C7, C24, C29 |
| `src/VitaSync/src/audio.c`, `speaker.c`, `sceaudio.c` | A1 to A4, V4 |
| `src/VitaSync/src/files.c`, `include/files.h` | F1 to F6 |
| `src/VitaSync/src/cast.c`, `include/cast_proto.h` | C1 to C12, C17 to C19, C24 to C26, C28, C29 |
| `src/VitaCast/**` (the app) | C2 to C13, C15 to C19, C22 to C33, W2 |
| The app's `soundbuf.c`, `audio.c` | W6, W9, C2, C9, C10 |
| `src/VitaSync/include/net_proto.h`; the app's `net.c`, `netrx.c`, `netsec.c`, `link.c` | W1 to W4, W6 to W8 |
| `VERSION`, `version.sh`, the build scripts, `release.sh`, `include/version.h` | B1, B4, C19 |
| `src/linux/vitactl.py`: watch, record, analyze | V1 to V3, A1, C2, C9, C10 |
| `src/linux/vitactl.py`: input commands | I1 to I4, I6, V3, C4 |
| `src/linux/vitactl.py`: files | F1 to F6 |
| `src/linux/vitactl.py`: cast, maps, keymaps; `vitamap.py`, `cast-map.example.conf` | C1 to C14, C16, C20 to C25, C27 to C29, C33 |
| `src/linux/vitactl.py`: `VitaCastNet`, `NetSender`, `CastHid`, pairing and search | W1 to W4, W6 to W8, C24 over Wi-Fi |
| `src/linux/wayland_grab.py` | C11, C25 and C27 on a Wayland desktop, and the approval by hand: refused, left for a minute, accepted, stopped from the tray ([H6](HARDWARE.md#h6-the-cast-of-the-screen)) |
| `src/linux/70-vitasync.rules` | B2, F1, C24, W2 |
| `testing/*.py` | the tests that use them, then the quick pass |
| The docs only | none |

## Not covered here

- **Can't be set off on purpose:** the file transfer that stops answering
  and the freeze after it (TODO.md), a sleep during a capture.
- **Old commits with nothing left to test:** the Windows app and its
  tutorial (removed in 87a059f), the renames (07becda, eb87ce9), the build
  scripts (5e1bec9, a14b6cf) beyond B1, the docs and TODO commits.
- **Wi-Fi from other PCs:** a PC on Ethernet ([TODO.md](../TODO.md)) and a firewall that
  blocks the search have not been tried. Bazzite's lets it through
  ([HARDWARE.md](HARDWARE.md#h7-the-cast-over-wi-fi)).
- **Other PCs:** Wayland (the cast captures X11 only), other USB ports and
  VAAPI on other GPUs than this PC's Intel. [HARDWARE.md](HARDWARE.md) plans
  them.
