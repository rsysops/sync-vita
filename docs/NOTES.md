# Performance notes

The details behind [PERFORMANCE.md](PERFORMANCE.md): what made the lag, encoding,
sound and frame rates better, and what was tried without success. It explains why
things are set the way they are, and saves trying the same dead ends twice.

The figures date from 2026-12-13 or before, nearly all from the laptop. The current
ones, for both PCs, are in [PERFORMANCE.md](PERFORMANCE.md). A date or a commit says
when a figure was measured.

- [The setup](#the-setup)
- [Cast: the picture's lag](#cast-the-pictures-lag)
- [Cast: encoding](#cast-encoding)
- [Cast: sound](#cast-sound)
- [Cast over Wi-Fi: the Vita's Wi-Fi](#cast-over-wi-fi-the-vitas-wi-fi)
- [Capture: video](#capture-video)
- [Capture: sound](#capture-sound)
- [Controls](#controls)
- [Files and raw USB speed](#files-and-raw-usb-speed)
- [Memory on the Vita](#memory-on-the-vita)
- [Not measured yet](#not-measured-yet)
- [Measuring again](#measuring-again)

"Cast" is the PC's screen and sound on the Vita. "Capture" is the Vita's
screen and sound on the PC (`watch`, `record`).

## The setup

Every figure comes from one PC and one Vita. A cast's lag and load depend on
the PC, above all on its processor: another one will give other figures. A first
test on a second PC, and the plan to compare them, are in
[HARDWARE.md](HARDWARE.md).

| PC | | what it does in a cast |
|---|---|---|
| Processor | Intel Core i5-8265U: 4 cores, 8 threads, 1.6 GHz (3.9 at most), 6 MB of cache, 15 W | copies and scales the screen, encodes with x264 (the default) |
| Graphics | Intel UHD Graphics 620, `iHD` driver 24.1.0 | encodes with `--encoder vaapi` |
| Second graphics chip | NVIDIA GeForce MX150 (GP108), switched off (`prime-select intel`) | nothing: it has no video encoder |
| Memory | 16 GB | |
| Screen | 1920x1080 at 60 Hz | scaled down to 960x544 |
| System | Linux Mint 22.3, Cinnamon on X11, "balanced" power mode | its compositor adds 17 ms |
| ffmpeg | 6.1.1 | |

It is a low-power laptop processor. Once its short boost is used up, it runs at
about 1.8 GHz with a video and a cast, far from its 3.9 GHz.

- **Vita:** firmware 3.74, over USB 2.0 (480 Mbit/s).
- **What plays matters.** A 60 fps video that the PC's graphics chip decodes
  (8-bit H.264 in VLC) gives steadier results than YouTube: 60 % of the
  pictures came within 14 to 20 ms of the one before, against 44 %. Only
  compare figures measured on the same video.

## Cast: the picture's lag

### Where the time goes

Measured on 2026-12-12, in milliseconds, casting the PC's screen. "13430eb"
has the sound in its own ffmpeg, no `fps` filter, 4 filter threads, and the
decoder kept at 2 pictures. "Today" (77b6876) also decodes each picture as
soon as it comes.

| step | before | 13430eb | today |
|---|---|---|---|
| PC: drawn to ready to send (17 of it the desktop's compositor) | 114 to 148 | 46 to 48 | the same |
| USB (estimated) | 1 to 2 | 1 to 2 | the same |
| Vita: waiting for the decoder | 23 | 23 | 3 |
| Vita: decoding | 6 | 6 | 6 |
| Vita: held by the decoder | 50 to 67 | 35 | 35 |
| Vita: waiting for the display | 11 | 11 | 17 |
| **whole lag** | **about 230** | **about 125** | **about 110** |

- **Checked with a camera,** for 13430eb only: the two screens filmed
  together with a phone, 18 readable frames in 10 s. The Vita was 100 ms
  behind the PC's screen on average, from 76 to 125. That agrees with the
  table, which starts 17 ms earlier, before the compositor. The phone reads
  its sensor from top to bottom, so it may be up to some 10 ms more.
- **The PC's part reads high.** The test flashes a large picture, which takes
  x264 about twice as long as a still desktop's. It splits into the
  compositor and the wait for the next grab (15 ms), the copy of the screen
  (4 to 9), then scaling and encoding.
- **On the Vita,** today's column was measured on a 60 fps video: 61 ms in
  all, against 75 for 13430eb on the same video.

### There and back

Measured on 2026-12-13 on the laptop (X11) by `testing/loop_latency.py`: a marker
flips in the picture, the app's test build presses a button when that picture
reaches the Vita's screen, and the PC times the button's return. Medians, over
several runs of 40 to 120 flips; VAAPI with its [filler](#filler-after-vaapis-pictures):

| | x264 | VAAPI, `--qp 24` |
|---|---|---|
| The PC's screen, 60 pictures a second | 91 to 106 ms | 82 to 102 |
| The PC's screen, 30 a second | 130 and 131 | 133 to 140 |
| Pictures made by the script, 60 a second | 69 to 72 | 63 |
| Pictures made by the script, 30 a second | 102 and 103 | 91 and 92 |

- **The way back is a few milliseconds of it.** A real button adds 8 ms on average
  (up to 17), as the Vita reads its buttons once per refresh; the marker skips that.
- **The screen costs about 30 ms** more than pictures handed straight to ffmpeg: the
  compositor, the wait for the next grab, and the copy.
- **30 pictures a second is slower,** by 30 to 50 ms, with both encoders. The
  decoder keeps 2 pictures whatever their rate: 33 ms at 60 a second, 67 at 30.
- **VAAPI gains about 8 ms on x264,** on the screen as on the script's pictures. On
  the screen one run differs from the next by 10 ms or more, so only alternating
  runs show it: 87 ms on average over five, against 96 for x264.

### What helped

| change | effect | commit |
|---|---|---|
| The screen's sound gets its own ffmpeg. A single one held the picture back to keep both timestamps level. | with the next one, the PC's part went from 114-148 ms to 50-61 | d8a7798 |
| No `fps` filter, except for a file at another rate. It kept each picture until the next one came. | 16 ms | d8a7798 |
| The decoder is emptied down to 2 pictures. It held 2 to 4 depending on the app's start, and never caught up alone. An empty access unit, up to 4 times a second, makes it let one out about half the time. | 50-67 ms held, down to 35 | d8a7798 |
| 4 threads for ffmpeg's filters, not one per core. | 46 to 48 ms on the PC, not 55 to 59 | 13430eb |
| Each picture is decoded as soon as it comes, not once the one before is on screen. | 10 to 14 ms | 77b6876 |

With pictures decoded on arrival, one that is ready too early waits for the
next refresh. When 30 in a row had to wait, one is skipped to catch up.

### What didn't help

| tried | result |
|---|---|
| An empty access unit after **each** picture (2026-12-10 and 12) | on the test file, 40 pictures/s instead of 60 when repeated; during a cast, only 4 to 8 |
| A tiny picture that changes nothing after each real one, to push it out (2026-12-13) | the decoder takes them without an error, then keeps 4 or 5 pictures: 74 ms on the Vita, not 60 |
| Stopping the decoder after each picture (`sceAvcdecDecodeStop`) | no lag, but each P picture is lost until the next keyframe: about one picture a second is left |
| `sceAvcdecSetDecodeMode(type, 0x80)` | 4 pictures held instead of 5, on the test file only; nothing gained with the empty access unit |
| `sceAvcdecSetLowDelayModeNongameapp` (its arguments guessed) | the app crashes (C2-12828-1) |
| MJPEG, where each picture stands alone (2026-12-12) | too slow to decode: [below](#mjpeg-is-too-slow) |
| 2 filter threads instead of 4 | 10 ms less and half the load on the PC, but the Vita skips 19 to 54 pictures in 25 s, not 0 to 9 |
| Other scalers | nothing gained |
| A 960x544 desktop (`xrandr --scale-from`) | 3 ms less, but less even |
| The "performance" power mode | 1 ms less: the processor runs at about 1.8 GHz in both modes once its short boost is used up |
| Scaling on the graphics chip | the `iHD` driver (Ubuntu's free build) has no video processing; with `i965`, fetching the small picture back takes about 50 ms (20 pictures/s) |

**The tiny picture,** in more detail: a P picture of about 30 bytes that skips
every block and that nothing refers to. Compared within one cast (10 stretches
of 10 s with it, 9 without), the real pictures were still held 36 ms, and
waited 14 ms before the decoder instead of 2. Perhaps the decoder holds
pictures for a time rather than up to a number; that isn't proven.

The decoder's own delay depends on the stream's source. From the test file it
gives each picture 5 access units later (83 ms); during a cast, 2 (9fbbcd5).

### Shortening the display's wait (dropped)

A decoded picture waits 13 to 17 ms for the Vita's next refresh (step 7 in
[PERFORMANCE.md](PERFORMANCE.md#casting-pc-to-vita)). Two ways to shorten that wait
were tried on the laptop on 2026-12-15. Neither one was built.

**Showing the picture at once is refused.** In an app, `sceDisplaySetFrameBuf` with
`SCE_DISPLAY_SETBUF_IMMEDIATE` returned `0x80290006`
(`SCE_DISPLAY_ERROR_INVALID_UPDATETIMING`) every time, 600 times out of 600, and the
screen stayed black. Apps can use only `NEXTFRAME`.

**Timing the PC's pictures on the Vita's refresh gains 7 ms at best.**
- **The setup:**
  - The PC refreshes at 60.00 Hz and the Vita at 59.94 Hz, each on its own clock, so a
    picture can come ready at any point between two Vita refreshes.
  - The `TIMING=1` app flips button Z at each refresh.
  - `loop_latency.py --sync MS` hands its own pictures to ffmpeg MS ms after each
    refresh, as the PC sees it.
  - The runs used x264 and the marker in the middle row (`--middle`), 120 flips a run.
- **The clock:** the Vita refreshed every 16.683 ms, and the refresh's timing stayed
  within 0.6 ms during a run.

| pictures sent | there and back, medians |
|---|---|
| as today, not timed | 78.4 to 79.9 ms (4 runs) |
| 4 ms after a refresh | 73.2 to 73.5 (4 runs) |
| 6 ms after | 71.1 to 71.7 (4 runs): the best |
| 8 ms after | 84.4: one refresh later |

- **The Vita's wait** for its screen dropped from 14 to 15 ms down to 7, and the lag
  varied much less: 90 % of runs within 69 to 74 ms, against 70 to 87. The pictures
  shown a second didn't change.
- **At 6 ms, a few pictures already missed the refresh,** so a real version would aim
  at 4 to 5 ms. That means about 5 to 7 ms gained.
- **This is a best case:** the script makes each picture just when it's wanted.

**Why it was dropped.** A real cast must also grab the screen at that moment, and that
depends on the PC (the X11 and Wayland gains below are estimates, not measured):
- **On X11, the screen can be copied at any moment**, so nothing is lost by choosing
  the moment. But x11grab keeps its own clock, so this would need a grabber of our
  own, which costs more CPU: it must pipe the full-size screen into ffmpeg and draw
  the cursor. The gain would be about 5 to 7 ms.
- **On Wayland it can't be:** KWin hands over a picture right after drawing it, on
  the PC's own refresh. As the two clocks drift apart, holding that picture until the
  Vita's moment costs 0 to 16.7 ms, about 8 ms on average at 60 Hz. That cancels the
  gain, and the lag doesn't get steadier. At 120 Hz it would gain about 3 ms.
- **Either way it needs a protocol change.** The app's counters
  (`struct vsc_app_stats`) are full, so reporting the refresh means a new plugin, a
  new app and a new `vitactl.py`.

That's several evenings of work for about 5 ms, on X11 only. The desktop gains more
elsewhere: casting a 1080p screen rather than 4K saves about 18 ms, for free.

**If it's picked up again:**
- The app measures how long each ready picture waits for its refresh, and reports
  that wait with the refresh period. This needs a new call to the plugin, added the
  way `vsc_select` was, and protocol 10, with a larger `cast_stats`.
- Every half second, `vitactl.py` moves its sending time to keep that wait at about
  5 ms. This also follows the slow drift between the two clocks.
- On X11, a grabber of our own (XShm) copies the screen at that moment.
- On Wayland, pacing `wayland_grab.py`'s `feed()` is worth it only at 120 Hz or more.

**A lead not tried, for the desktop:** run the game in gamescope at 960x544, and cast
its own picture stream rather than the 4K desktop. Capture and scale would then cost
what they cost at 960x544: 12 ms rather than 36. These points are unchecked:
- that the desktop has gamescope;
- that its stream can be read the way KWin's is;
- how fresh its pictures are.

Patching gamescope's timer to follow the Vita's refresh would add the sync too.

**Tools kept:**
- `loop_latency.py --middle` and `--sync MS`;
- in the `TIMING=1` app, the button Z flip at each refresh and the timing of the
  middle row.

### What is left

The decoder's 35 ms, the display's 17 and the PC's 47 (42 on the desktop PC, under
Wayland: [H6](HARDWARE.md#h6-the-cast-of-the-screen)). The leads that remain
are in [TODO.md](../TODO.md). The display's wait comes from pictures that
leave the PC unevenly: the grab is even (99 % within 14 to 20 ms of the one
before), what leaves ffmpeg isn't (48 to 74 %). Shortening it was tried and
dropped: [above](#shortening-the-displays-wait-dropped).

## Cast: encoding

The picture is H.264 at 960x544 (the Vita's own size), 60 frames/s. The
Vita's hardware decoder takes about 6 ms for each, straight into a frame
buffer.

### The x264 settings

`cast_ffmpeg_cmd` in `src/linux/vitactl.py`:

| setting | why |
|---|---|
| `-preset veryfast` | light on the processor |
| `-tune zerolatency` | x264 gives each picture at once, without looking ahead |
| `-bf 0`, `-refs 1` | no picture waits for a later one, and the decoder has a single earlier one to keep |
| `-profile:v main`, `-level 4.1` | what the decoder was proven with, in the first test (06a4098) |
| `aud=1` | a delimiter starts each access unit (one picture), which is where `vitactl.py` cuts the stream |
| `-g 60` | a keyframe each second, so a loss never lasts longer (over Wi-Fi: [intra-refresh](#no-more-keyframes-the-decoder-goes-on-after-a-loss)) |
| 8 Mbit/s, with a buffer of a quarter of a second (`--bitrate`) | keeps keyframes from growing too large |

### Filler after VAAPI's pictures

The Vita's decoder needs some data after a picture before it lets it go: 256 bytes
aren't enough, 1024 are, 16384 do no more. Short of it, the decoder often kept 3
pictures, not 2, and the app's empty access units, sent to bring it back, each cost
a refresh: 56 pictures shown a second, not 60. So `vitactl.py` ends each of VAAPI's
access units with 2 KB of filler (NAL type 12, which decoders skip), 0.12 MB/s in all.

Measured on the laptop on 2026-12-13, there and back, alternating runs:

| | without | with |
|---|---|---|
| The screen, `--qp 24` (5 runs each) | 101 ms | 87 |
| The screen, `--qp 16` (3 runs each) | 102 | 91 |
| The screen, 30 pictures a second (2 runs each) | 164 | 136 |
| A still picture (2 runs each) | 77 | 62 |
| Moving pictures, `--qp 20` (2 runs each) | 69 | 62 |
| Moving pictures, `--qp 10` (1 run each) | 76 | 64 |
| A 1080p60 film, `--qp 16`: shown a second | 55.9 | 59.5 |

- **x264 gains nothing from it,** and gets none.
- **The delimiter of the next picture** (6 bytes) works too when pictures are tiny,
  not when they are large. An end-of-stream mark, or several slices, do nothing.
- **The test pattern stays at 56 to 57 with VAAPI:** its pictures leave the PC in
  uneven pairs (`realtime` filter), which the filler can't help.

### x264 or VAAPI

`--encoder vaapi` encodes on the Intel graphics chip instead of the
processor. Measured on 2026-12-12 with the same 60 fps video:

| | x264, 8 Mbit/s | VAAPI |
|---|---|---|
| Grabbed to ready to send | 26 ms | 20 ms |
| Pictures over 28 ms | 60 % | 5 % |
| On the Vita | 67 ms | 66 ms at `--qp 16` (x264's quality), 64 at 24 |
| Refreshes with nothing new, per second | 1.8 | 2.5 to 3.3 |
| Controls the bitrate | yes | no, only a constant quality (`--qp`) |

VAAPI gained 6 ms on the PC. On the Vita (two casts each), its pictures waited
less (2 ms, not 6) but the decoder held them longer (43 to 47 ms, not 41), so
little was gained there, until the [filler](#filler-after-vaapis-pictures).
Its main advantage is the load it takes off the processor. x264 stays
the default because it keeps to a bitrate and works on any PC.

On this chip, controlling the bitrate needs Intel's HuC firmware: not tried,
see [TODO.md](../TODO.md).

### MJPEG is too slow

With the Vita's JPEG decoder (`sceJpegDecodeMJpegYCbCr`, 960x544, 4:2:0),
where 60 pictures/s leaves 17 ms for each (a2c110d):

| picture's size | time to decode |
|---|---|
| 31 kB | 44 ms |
| 75 kB | 61 ms |
| 225 kB | 116 ms |

Converting the colours adds 1.6 ms. Only mode 0 was timed, at the app's usual
CPU speed, without the split decoder. To try again:

- The JPEG and the output must both be in video memory (`USER_CDRAM_RW`).
  Main memory, even `PHYCONT`, gives 0x80650053.
- The mode is the 5th argument, after the output and its size, not the 3rd as
  `psp2/jpeg.h` says.

### Traps

- **Pictures cut at 65536 bytes** (13430eb). About once a minute, a large
  picture left without its end: ffmpeg stopped halfway, waiting for room in a
  64 KiB pipe, and `vitactl.py` took the silence for the end. The Vita showed
  a damaged picture, or refused the next one (0x8062000D). The pipe is now
  1 MiB, and a picture that stops on a multiple of 4096 bytes gets 50 ms to
  finish.
- **VAAPI's delimiters are wrong** (31971b9). This Intel driver writes those
  of P pictures 4 bits short, and the Vita then sees no picture at all.
  ffmpeg inserts its own instead (`h264_metadata=aud=insert`).
- **`-re` starts with a burst** (31971b9) of about 30 pictures, more than the
  plugin's queue holds. Files and the test pattern use the `realtime` filter.
- **`watch` and an x264 cast together starve the PC** (2026-12-08): x264 took
  228 % of a core, the load reached 16 on 8 threads, and the Vita's sound
  crackled about 1.5 times a second. Both commands warn about it.

### Keyframes on request

When the app misses a message, its picture stays frozen until the next
keyframe: up to a second. It now says so at once, and `vitactl.py` asks
ffmpeg for a keyframe (2524d14). On the Vita, the keyframe came 25 to 216 ms
after the loss (16 losses), and 95 to 132 ms after the app came back from the
background (5 times).

ffmpeg has no command for this. The trick: a filter command shifts the
timestamps by 3 ms, and `-force_key_frames` makes a keyframe of the first
shifted picture. It needs ffmpeg 6.1 or newer. ffmpeg 9 also needs
`-stats_period 0.05`, without which a keyframe took up to 669 ms
([HARDWARE.md](HARDWARE.md#h4-a-cast-without-the-screen)).

## Cast: sound

The sound is raw (48 kHz, stereo, 16-bit), in messages of 20 ms. It reaches
the Vita before the picture, so the app holds it back on purpose, by
`--av-offset`:

| what is cast | default | sound after the picture |
|---|---|---|
| the PC's screen | 80 ms | 2 to 26 ms, from one cast to the next (the same from 65 to 80) |
| a file, or the test pattern | 160 ms up to ffmpeg 6.1 | -19 to -10 ms over three casts (d8a7798); each start moves it by up to 25 ms |
| the same | 30 ms from ffmpeg 7 on | -2 to 27 ms over three casts, with 9.0 ([HARDWARE.md](HARDWARE.md#h4-a-cast-without-the-screen)) |
| the same over Wi-Fi | 160 ms from ffmpeg 7 on, the picture waiting 130 | -9 to 10 ms over nine casts, with 9.0 |
| a file at another rate than the cast's | one of its pictures more from ffmpeg 7 on: 42 ms at 24 a second | -15 to 12 ms over nine casts at 24, 30 and 50 |

- **Lower isn't better.** At 60 ms, the screen's sound came anywhere from
  34 ms before the picture to 28 after. With 80 for a file, it came 78 ms too
  early.
- **A file needs more with ffmpeg 6** because one ffmpeg makes both its picture
  and its sound, and the picture takes longer. From version 7 on, each step has
  its own thread and that lead is gone.
- **Over Wi-Fi, what is held back is also the reserve.** The sound comes
  unevenly, and it cuts whenever the Wi-Fi pauses for longer than that, even
  with nothing lost. From the desktop, in three minutes of test pattern for
  each value: 17 cuts with 30 ms, 21 with 80 (one bad minute, 167 messages
  lost), 4 with 120, 2 with 160, none with 200. So a file's picture waits
  130 ms too (`CAST_FILE_DELAY_MS`, black pictures at the start), and both stay
  together. The old and the new version in turn, five minutes each: 13 cuts,
  then 1. The screen keeps 80 ms, since its lag would show.
- **When the reserve runs dry, the app makes sound up** (`soundbuf.c`, since
  58821f5). It repeats the end of the last sound, over a length that matches
  its pitch, whole for 10 ms then fading until 60, as phone calls do (ITU-T G.711,
  appendix I). It goes on once 20 ms are there, and climbs back to 80 while it plays.
  Before, it was silent until the 80 ms were back. Pauses forced in a cast
  (`testing/sound_gaps.py`), ms of silence on the Vita:

  | 10 pauses of | before | since |
  |---|---|---|
  | 60 ms | 50 | 0 |
  | 100 ms | 135 | 0 |
  | 150 ms | 278 | 0 |

  Over the 30, the app ran dry 21 times and made up 410 ms. Then ten minutes of
  cast in a bad patch of the radio (87 messages lost): dry 29 times, 592 ms made up, no
  silence. In music with nine such pauses, the user heard none. A pause much longer
  than the reserve and the fade together, 140 ms, still leaves a silence.
- **Tried, not kept:**
  - Marking the cast's packets as "video" for the Wi-Fi (`IP_TOS` 0xA0). From the laptop,
    12 minutes each, in turn, at 80 ms: 23 cuts against 28, 81 messages lost
    against 115. Too close to the radio's own ups and downs. "Voice" (0xC0), from the
    desktop, did no better.
  - In simulation only: sending each sound message twice gains nothing clear.
    Playing the sound as it arrives, without waiting for a picture that's late, makes the
    silences about a third shorter but hardly fewer: in a pause, no sound has come.
- **A film's sound came 0.4 s early on the desktop, 0.2 on the laptop,** until
  2026-12-19, over USB too.
  ffmpeg's decoder takes in one picture for each of its threads, one per core,
  before giving the first one back. At 24 pictures a second that adds up, and
  the sound doesn't wait. How early the sound leaves ffmpeg, in ms:

  | | 16 cores, ffmpeg 9.0 | the same, 4 threads | 8 cores, ffmpeg 6.1 | the same, 4 threads |
  |---|---|---|---|---|
  | 24 pictures a second | 366 | 69 | 364 | 162 |
  | 30 | 237 | 58 | 296 | 125 |
  | 50 | 45 | 23 | 170 | 70 |
  | 60 | -8 | -8 | 125 | 37 |

  Under 50 pictures a second, files are now decoded with 4 threads, enough for a
  4K HEVC film on the laptop (2.3 times its speed). Above, nothing changes: the
  160 ms of ffmpeg 6 were measured with all the threads. From ffmpeg 7 on, what
  is left is the `fps` filter, which holds each picture until the next one: the
  sound waits for that too (`rate_change_ms`).
- **It was 100 ms at first, then 180** from 2026-12-08, when the picture was
  about 230 ms late. It came down with the picture's lag on 2026-12-12.
- **Clock drift:** the PC's clock and the Vita's don't run at quite the same
  speed. When the buffer strays 15 ms from its target, the app stretches or
  squeezes 5 ms of sound by one sample. In 7 minutes of music and video,
  0.03 % of the samples were removed and the buffer never ran dry (ac3b73c).
- **A Bluetooth headset** adds its own delay, often 100 to 200 ms, which
  nothing corrects yet. A lower `--av-offset` may sound better.

## Cast over Wi-Fi: the Vita's Wi-Fi

Measured on 2026-12-18 before casting over Wi-Fi, with nothing cast: VitaSync
Cast built with `./build-cast.sh NETPROBE=1` answers `testing/wifi_probe.py`.
The laptop was on Wi-Fi too, so every packet crossed the air twice. The Vita on
channel 6 (2.4 GHz), its signal 70 to 90 %. The Vita's "Use a Wi-Fi connection in
power save mode" (Settings > Power Save Settings) was **off**.

| test | result |
|---|---|
| A small packet every 20 ms, there and back | 3.8 to 4 ms; 8 to 9 at 90 %, 18 to 24 at 99 %, at most 29 to 98 |
| The same, and the Vita sending a small packet every 8 ms | no clear change (median 3.8 ms) |
| One way, PC to Vita, above the quickest | 0.1 to 0.5 ms; 8 to 12 at 99 % |
| 8 Mbit/s as a cast sends it (60 pictures of 16.7 KB and a 60 KB keyframe a second, in datagrams of 1400 bytes), each picture's datagrams sent at once | 1.1 to 6.4 % of datagrams lost; 65 to 93 % of pictures whole |
| The same, paced at 20 Mbit/s | 0.25 to 3.4 % lost; 70 to 98 % of pictures whole |
| A picture fully there, above the quickest packet, paced at 20 Mbit/s | 6 to 7 ms; 14 to 18 at 99 % |
| A keyframe, the same | about 24 ms |

- **Lost datagrams are the problem, not the delay.** No steps of ~100 ms (power
  saving) showed up. But even at the best, about one picture a second lacks a
  datagram. The app then waits for a keyframe, so the picture would freeze about
  once a second.
- **Loss changes a lot from one run to the next,** 0.25 to 6 % for the same test
  within 30 minutes, with the signal moving between 70 and 90 %.
- **It comes from datagrams sent close together.** Alone, every 20 ms, almost none
  is lost at any size (0 of 400 at 1400 bytes). In a row: 0.2 % lost by 2, 0.8 % by
  4, 2.3 % by 8, 13 % by 16. Datagrams of 500 bytes, 8 in a row: 14 %. It is the
  number of datagrams a second that counts, not the bytes: 16 in a row at 1000 a
  second lost 0.5 %, at 2000 a second 14 % (one run each; later runs lost less).
- **The Vita's processor isn't the cause:** at 333 or 444 MHz, with the receiving
  thread at priority 70 or 64, the losses were the same (0 to 0.8 %), and the
  app's receive calls never failed.
- **Large datagrams are worse:** one of 8000 bytes (6 IP fragments) is lost 31 % of
  the time, one of 30000 bytes 63 %. One lost fragment loses it all.
- **A broken picture usually lacks one datagram,** but not always: over four runs of
  30 s, 512 lacked 1, 211 lacked 2, 95 lacked 3, and 119 lacked 4 to 10. One parity
  datagram per picture wouldn't mend most of them; asking again for what is missing
  would, at the cost of one round trip (4 to 10 ms) for those pictures only.
- **Wi-Fi power saving only costs when little is sent.** Turned on for one
  test: with a packet every 20 ms, nothing changed (median 4.1 ms, 99 % within
  29 ms); with one every 100 ms, 99 % came back within 90 ms and the slowest after
  124, against 21 to 33 and 22 to 49 with it off (one run with it on, two off). The
  radio sleeps between packets that come too seldom. A cast sends a picture every
  17 ms and the controls come back every few ms, so it should stay awake; only the
  quiet moments (before a cast, the idle screen) would answer slower. The 8 Mbit/s
  stream, paced, lost 3.2 % with it on, within what it loses with it off.
- **Ports:** an app could bind UDP 1337, 9000, 20000 and 30000; from 40000 up
  the Vita refuses (0x8041010D, permission denied), and 9303 too (refused the
  same way, found when the app first tried it): PlayStation Remote Play's
  9295-9304 seem kept by the system. The cast uses 20000.

### The cast, once it worked

Measured on 2026-12-19 on the laptop, with the Vita 4 to 20 ms away (ping), by
`testing/loop_latency.py --wifi`. The totals are in
[PERFORMANCE.md](PERFORMANCE.md#over-wi-fi).

- **Where the 16 ms go.** The app's "timing:" lines show 4 to 9 of them on the Vita:
  pictures no longer come at an even pace, so they wait a little in the queue, in the
  decoder and for the display. The rest, 8 to 12 ms, is the trip there and back.
- **The test app sends more than a normal one:** it flips a button at each refresh, so
  the controls go out 60 times a second.
- **The losses change within minutes,** with nothing moved: from 0.5 to 6 % of datagrams
  asked again. About two thirds arrive in time.
- **A lost picture stops a cast with keyframes for 0.1 to 0.3 s:** 60 ms before the app gives up,
  then the request, the encoder and a keyframe of some 43 datagrams.
- **The keyframe can be lost too,** as losses come in bursts. The app then said so only
  in its next report, up to 500 ms later. Since 563f38d it reports every 100 ms while it
  skips pictures. With a picture and its keyframe lost on purpose
  (`testing/net_burst.py key 12`), the median of the 12 longest stops went from about
  0.6 s to between 0.41 and 0.48 s. Natural losses mix in, so this is rough. In a bad patch
  that loses two keyframes in a row, a stop of 1 s was still seen.

### No more keyframes: the decoder goes on after a loss

x264's `intra-refresh` makes no large keyframe after the first. A band of fresh picture
sweeps across the screen instead, a little in each picture. Measured on 2026-12-19 with
`testing/refresh_probe.py`, which casts a moving picture it knows and records the Vita's
screen. The app is unchanged: every picture is marked as a keyframe, so the app decodes
the next one whatever is missing. Ten losses a row; medians, with the extremes:

| | lost in a row | the picture stands still | clean again after |
|---|---|---|---|
| USB, keyframes | 1 | 150 ms (34 to 233) | at once |
| USB, refresh over 15 pictures | 1 | 34 (33 to 50) | 225 ms (101 to 400) |
| | 3 | 67 (50 to 84) | 342 (117 to 450) |
| | 15 | 266 (250 to 267) | 300 (167 to 467) |
| Wi-Fi, keyframes | 1 | 258 (50 to 333) | at once |
| Wi-Fi, refresh over 15 pictures | 1 | 75 (50 to 100) | 175 (100 to 434) |
| Wi-Fi again, with `cast start`'s own code (6e9d32d): keyframes | 1 | 200 (83 to 284) | at once |
| | 3 | 117 (100 to 316) | at once |
| the same, refresh over 15 pictures | 1 | 75 (66 to 84) | 217 (67 to 400) |
| | 3 | 117 (84 to 167) | 300 (101 to 1017: real losses followed) |

Over Wi-Fi the app waits 60 ms before it gives up on a picture, so 3 pictures lost can't
take less than 110 ms. Keyframes do as well when a regular one happens to come next, and
much worse when it doesn't.

- **The Vita's decoder takes it:** no decode error in any run, 2 pictures held as before
  (no added lag), and it even starts without the opening keyframe.
- **What shows after a loss** is a few wrong blocks or a strip of the picture, which go
  on moving until the band has passed.
- **A shorter cycle cleans sooner:** with 3 lost, 0.25 to 0.8 s over 30 pictures and 0.7
  to 1.8 s over 60.
- **Smaller pictures:** the largest goes from 55 to 19 KB on detailed content, the average
  stays the same.
- **It costs about 1 dB of quality** at the same bitrate with a cycle of 15 (PSNR 36.2
  against 37.5, on the PC), 0.8 with 30.
- **With real losses** (2026-12-19, six casts of 2 minutes, each in turn): with
  keyframes, 65 gaps stopped the picture for 8.6 s in all, 0.48 s at worst, and the app
  skipped 648 pictures. With refresh, 28 gaps, 15 ms of waiting in all and 30 pictures
  skipped. These waits come after the 60 ms before the app gives up. 54 to 56 pictures
  shown a second against 57 to 58. The radio also lost fewer messages during the refresh
  casts (46 against 118), but it varies too much to say that refresh is the reason.
- **What `cast start` does** (`cast_refresh_cycle()`): refresh over a quarter of a second,
  over Wi-Fi and with x264 only. The cable loses almost nothing, so it would pay the
  quality for no gain; ffmpeg's VAAPI encoder has no such mode. At 30 pictures/s it costs
  1.9 dB instead of 1, as the cycle is only 8 pictures long.
- **A session still starts on a keyframe.** After the app has been away, its first picture
  would be a damaged one. So the PC marks nothing until a real keyframe has gone out; the
  app asks for it, and the picture is back 0.2 to 0.3 s after the session. With an ffmpeg
  older than 6.1, which can't be asked, the PC starts on a new sweep instead, 0.6 to 0.7 s
  after the session. Both were tried five times, the session cut from the PC.
- **A decode error asks for a keyframe too,** as no regular one would come to repair the
  picture. None has been seen.

## Capture: video

### USB is the limit

The Vita's chip converts each frame (2.3 ms) and USB sends it uncompressed
(NV12). At 960x544 a frame is 783,360 bytes and takes 17 ms to send, which is
just what 60 frames/s leaves. Everything else has to happen meanwhile.

| frames/s | 960x544 | 896x504 | 864x488 | 480x272 | commit |
|---|---|---|---|---|---|
| at first | 47 | 54 | 57 | 60 | 87418d7 |
| no 2 ms wait after the conversion | 53 | 60 | 60 | 60 | bad0d1d |
| the next frame is prepared while one is sent | 60 | 60 | 60 | 60 | a7dacde |

These are short recordings, good to about 1 frame/s. Over 30 s (2026-12-13),
960x544 gives 59.1 frames/s, 58.8 with sound.

Preparing the next frame starts as late as possible, so a frame is only about
2 ms older when it leaves.

### The system's overlay

The keyboard, the volume bar and notifications are drawn by the system in a
second picture, which the plugin has to read and blend itself.

| frames/s at 960x544 | keyboard | volume bar | commit |
|---|---|---|---|
| at first (1b049fe) | 17 | 28 | c2ffc2b |
| overlay kept converted in cached memory, a part read again each frame | 39 | 41 | c2ffc2b |
| the next frame is prepared while one is sent | 58 | 58 | a7dacde |

The work runs on core 0, which a game uses too. Its cost there, at 960x544
(2026-12-13):

| ms of core 0 a second | keyboard | volume bar | no overlay |
|---|---|---|---|
| everything on the CPU | 657 | 378 | 60 |
| rows read by DMA, opaque bands drawn by the conversion chip | 119 | 302 | 26 |

- **Reading by DMA.** The system's picture is in video memory, which the CPU
  reads at 49 MB/s whatever the size of the reads: 2.7 ms for 32 rows. A DMA
  copies them in 0.2 to 0.3 ms while the thread sleeps. What cost then was
  cleaning the caches around the copy, nearly as much as the CPU's read; going
  through the L2 cache (coherent copy) leaves only L1 to invalidate. All three
  controllers tried copy right: DMAC2/3 is the fastest, DMAC0/1 close, DMAC4
  about half as fast.
- **The chip draws what is opaque** from one side of the screen to the other:
  30 of the keyboard's 33 bands, in 0.9 ms with the CPU free, against 5.9 ms of
  blending. Only at 960x544. With a narrower rectangle the chip puts the
  colours on the wrong rows (the brightness is right). It draws the overlay as
  it is at that moment, so each band's opacity is checked just before.
- **In a game:** System Shock had run at 58.7 with the volume bar up during a
  capture, 60 without. Since the change it held 60.0 with the bar up (56 s, its
  own log), but standing at a light spot, perhaps not the same one: whether a
  heavier place still loses frames isn't measured.
- **What is left** is the blend of see-through parts: 3.9 ms a frame for the
  volume bar, nearly all of it reading and writing the frame's memory. At
  896x504 and 864x488 the CPU also blends the keyboard (485 and 453 ms a
  second).
- **A change takes up to 0.1 s to show whole** (6 frames) where the CPU blends,
  hence thin stripes as a key's bubble fades above the keyboard. What the chip
  draws changes at once. Reading twice as often would cost the volume bar most
  of what the DMA saved (an estimate).

## Capture: sound

- **17 ms after the picture,** the median of 17 button presses at 960x544
  (4470805); at 480x272, 22 ms over 10. It is the time spent in the Vita's
  buffers. `record` moves the sound back by 17 ms; a program that reads the
  sound card itself gets it late.
- **One USB request at a time,** of 8 ms. With several waiting, the system's
  USB driver failed half of them from the second capture on (ecbb67b).
- **The clocks' drift goes into a buffer** kept around 32 ms. It skips ahead
  after 43 ms too much, or refills after 24 ms too little.
- **35 minutes without a skip** (2026-12-13, f148f04, on a game's menu): no
  empty buffer, no USB error, 47,999.6 samples a second, 59.2 frames/s, and
  34 ms at most between two frames. So the drift stayed under what the buffer
  absorbs. Over several hours, a skip now and then would be normal.

- **No skip under an overlay either** since 2026-12-13. The thread that sends
  the sound had the video thread's priority on the same core, and waited while
  that one blended: about one skip a second with the volume bar up (93 in
  4 minutes at 960x544) or the keyboard at 896x504. One step above, none in
  2 minutes of the first and 1 of the second.

## Controls

- During a cast, the app reads the buttons, sticks and touch panels every
  4 ms, and the plugin sends what changed.
- A press lasts at least 16 ms on the PC, so that a short one isn't missed.
- Motion comes 125 times a second (the Vita has a new value every 8 ms). A
  real DualShock 4 on USB sends 250.

**A button's way to the PC during a cast: 12 ms** (median of 200 presses, 5 % under
4, 5 % over 19; laptop, 2026-12-13). The plugin presses TRIANGLE at random moments;
the time runs from the PC writing that order to the gamepad's report coming back, so
it includes the order's trip to the Vita. Most of it is the wait for the Vita's next
reading of its buttons. A real button's own electronics aren't in it.

**The PC's cursor at a cast's start and stop (2026-12-19).** It jumped to the middle of the
screen with every Wi-Fi cast. The long press has its own absolute pointer, and the app always
sends a position for it, the middle at first. Over Wi-Fi `vitactl.py` makes that pointer anew
for each cast, so the first position was a move. With the cable in as well, the app also gave
the plugin 0,0 during the cast, then the middle at the end: two more jumps, through the USB
pointer. Now `vitactl.py` only takes its position during a press, and the app keeps the last
press's position for the plugin. USB casts alone didn't move the cursor.

One jump was left, to the top left corner: after a long press, the app opened again starts
from 0,0, and the plugin took that for a move. Since 3671b70 the plugin sends the position of
the long press's pointer and of the touchscreen only during a press and for its release.

## Files and raw USB speed

| | speed | commit |
|---|---|---|
| `push`, to `ux0:` | 10.5 MB/s | 9486e5d |
| `pull`, from it | 15 MB/s | 9486e5d |
| `cast --bench`, received by the plugin and thrown away | 38 MB/s | 31971b9 |
| Capture at 960x544, from the Vita | about 47 MB/s (60 frames of 783,360 bytes) | a7dacde |

A cast at 8 Mbit/s needs 1 MB/s, and its sound 0.2: USB is far from its
limit there.

## Memory on the Vita

The kernel has little memory to spare, and that shaped the plugin:

- **The cast's queue (1 MiB) is taken when the app opens,** never at boot. A
  build that took 4.25 MiB at boot kept taiHEN from starting (31971b9).
- **The second frame buffer and the overlay's copy (1.3 MB) are in video
  memory,** since the kernel's has no room. They are taken when needed and
  freed soon after (a7dacde, c2ffc2b).
- **The first frame buffer (768 KiB) falls back to video memory** when the
  kernel's is full. Before that, opening VitaSync Cast right after henlo left
  the plugin without USB until a restart (c367049).

## Not measured yet

- Other PCs: only a second one ([HARDWARE.md](HARDWARE.md#results-so-far)). It
  captures 57 frames/s at 960x544, where the laptop gets 59, for a reason not found
  yet.
- The whole lag of today's cast by camera: only 13430eb was filmed.
- A touch on the Vita, to the PC, and a button's own electronics.
- How late a capture is when watched live on the PC.
- The sound's own lag in a cast. It follows the picture's to within about
  26 ms.
- A long capture of a busy game: the 35 minutes were on a menu.

## Measuring again

| what | with | test |
|---|---|---|
| The PC's part of the cast's lag | `testing/cast_latency.py pc` | [C27](TESTING.md#c27-the-pictures-lag-measured-semi) |
| The Vita's part | `./build-cast.sh TIMING=1`, then the app's log | C27 |
| The whole lag, by camera | `testing/cast_latency.py counter DIR` | C27 |
| The whole lag and the button's return, without a person | `./build-cast.sh TIMING=1`, then `testing/loop_latency.py` | C27 |
| The same over Wi-Fi | the same app, then `testing/loop_latency.py --wifi` | [W5](TESTING.md#w5-the-lag-usb-against-wi-fi-semi) |
| How long a burst of losses stops the picture | `testing/net_burst.py` | W4 |
| What the Vita shows after a lost picture | `testing/refresh_probe.py` | W4 |
| What the Vita plays when the Wi-Fi pauses | `testing/sound_gaps.py` | W9 |
| A cast's sound against its picture | `testing/av_offset.py` | C10 |
| A cast's losses and rates | `vitactl.py status` | C2, C11, C25 |
| The raw speed to the Vita | `vitactl.py cast --bench` | C1 |
| Each step of a capture's frame | `./build-vita.sh TIMING=1` | |
| A recording's frame rate, freezes and sound offset | `vitactl.py analyze` | V2, A1 |
| File speeds | `vitactl.py push` and `pull`, which print them | F5 |
| A capture's sound skips | `vitactl.py status`, which covers the last 0.5 s only | |

Stop `watch` before measuring a cast: it makes the Vita skip more pictures (a
recording has 52 different ones a second, not 55).
