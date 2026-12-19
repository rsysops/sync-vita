# Performance

> [!WARNING]
> Avoid casting and capturing at the same time. It works, but it can overload the
> PC: the sound crackles and the picture falls behind.

Measured with the same Vita, over USB 2.0 unless said otherwise, on two PCs
([more about them](HARDWARE.md#the-pcs)). The tables that compare them are from
2026-12-14, the other figures from the week before, mostly on the laptop.

- **Laptop:** Core i5-8265U, Intel UHD 620, Linux Mint (X11), 1080p screen.
- **Desktop:** Ryzen 7 7700, Radeon RX 7800 XT, Bazzite (KDE, Wayland), 4K screen.

## Casting: PC to Vita

The PC's screen takes **about 0.1 s** to show on the Vita, in 960x544 at 60 frames/s.

```mermaid
flowchart LR
  subgraph PC
    A["1. Capture<br/>and scale"] --> B["2. Encode<br/>(H.264)"]
  end
  B --> C["3. USB"] --> D
  subgraph Vita
    D["4. Queue"] --> E["5. Decode"] --> F["6. Decoder's<br/>buffer"] --> G["7. Wait for<br/>the display"]
  end
```

Time in ms, by the resolution of the PC's screen (544p is 960x544, the Vita's own):

| step | laptop<br>544p | laptop<br>720p | laptop<br>1080p | desktop<br>544p | desktop<br>720p | desktop<br>1080p | desktop<br>4K |
|---|---|---|---|---|---|---|---|
| 1. Capture and scale | 27 | 26 | 32 | 12 | 16 | 18 | 36 |
| 2. Encode (x264, 8 Mbit/s) | 11 | 11 | 11 | 4 | 4 | 4 | 4 |
| 3. USB (estimated) | 1 to 2 | 1 to 2 | 1 to 2 | 1 to 2 | 1 to 2 | 1 to 2 | 1 to 2 |
| 4. Queue | 1 | 1 | 1 | < 1 | < 1 | < 1 | < 1 |
| 5. Decode | 6 | 6 | 6 | 6 | 6 | 6 | 6 |
| 6. Decoder's buffer (2 frames) | 34 | 34 | 34 | 33 | 33 | 33 | 33 |
| 7. Wait for the display | 17 | 17 | 17 | 13 | 13 | 13 | 13 |
| **Total, about** | **98** | **97** | **103** | **70** | **74** | **76** | **94** |
| Screen to Vita and back, timed in one go | – | – | 93 to 97 | – | – | – | 101 to 104 |
| Frames shown a second | – | – | 58.5 | – | – | – | 59.8 |

Only step 1 was timed at every resolution. The others were timed at 1080p on the laptop
and 4K on the desktop, and repeated in the other columns: the picture is always shrunk
to 960x544 before them. The time there and back also includes a button's signal to the PC.

- **Cast from a 1080p screen rather than 4K:** about 18 ms less. Going lower gains
  little: a total is only good to about 10 ms.
- **`--encoder vaapi`** (the graphics chip) is about 9 ms faster on the laptop, and no
  faster on the desktop. It takes load off the processor on both.
- **Sound** comes 2 to 42 ms after the picture.
- **A button** pressed on the Vita reaches the PC in about 12 ms.

### The label on the Vita

The app's menu can show the frames a second and the delay over the picture (**FPS and
latency**), twice a second, averaged over the last second:

| part | from | to |
|---|---|---|
| PC | a change on the PC's screen | the encoded picture leaves |
| Transfer | there | the whole picture is in the app |
| Vita | there | the display's refresh that shows it |

The PC's part is the sum of three:

- **The desktop** drawing the change, up to where a grab can see it. Only
  `vitactl.py cast measure` can tell: it flashes a small square in the corner of the screen
  and looks for it in the grabbed pictures, 30 times. The result is kept for that screen (its
  size, X11 or Wayland), and counts as 0 until then. `status` says if it's missing.
- **The wait for the next grab:** half a frame on average, 8 ms at 60 fps.
- **From the grab to the send,** timed on every picture.

| `cast measure`, 2026-12-19 | change to grab, the wait included | from one run to the next |
|---|---|---|
| laptop, X11, 1080p | 16 ms | 13 to 26 |
| desktop, Wayland, 4K | 31 ms | 31 to 32 |

On the laptop it depends on how the grabs fall against the screen's refresh, which changes
with each cast: the label can be 10 ms off there.

Checked against the real delay on the laptop (2026-12-19, USB, six casts of the screen, 80
changes timed in each, the label read six times in each): 87 ms measured there and back, less
3.5 for the button's way back; 93 on the label. From one cast to the next, the label's average
was 2 to 8 ms over. A single reading moves more, 77 to 116. The transfer is only good
to a few ms: the two clocks aren't set to each other, so the fastest picture is taken to
have had the shortest trip (1 ms by USB, half the best round trip over Wi-Fi).

### Over Wi-Fi

Wi-Fi adds **about 16 ms**, one refresh of the screen. Measured on 2026-12-19 on the
laptop, there and back, the two links in turn; medians of 200 in each of two runs:

| | USB | Wi-Fi |
|---|---|---|
| The PC's 1080p screen, x264 | 96 and 98 ms | 114 and 113 ms |
| Pictures made by the test, x264 | 71 and 71 | 88 and 86 |
| Pictures made by the test, VAAPI | 63 and 63 | 79 and 80 |
| Frames shown a second | 58.7 to 59.9 | 56.7 to 59.0 |

- **The picture also stops now and then,** when a lost packet can't be sent again in
  time: for 75 ms (median) with x264, then a few wrong blocks for about 0.2 s. Five
  minutes of the PC's screen lost 41 messages and showed 56.9 frames/s. Held in the
  hands, without the cable, 8 minutes of the desktop's screen lost 53 frames, showed
  57.2 frames/s, and the sound broke up 12 times; the user was happy with it.
- **With VAAPI it stops for longer,** as it waits for a whole new picture: half the stops
  under 0.2 s, the longest 0.6 to 1 s. x264 did the same until 6e9d32d
  ([how it changed](NOTES.md#no-more-keyframes-the-decoder-goes-on-after-a-loss)).
- **This costs x264 about 1 dB of quality** against USB, at the same bitrate. The lag
  above was measured before the change; the Vita's decoder holds as many frames as
  before, so it should be the same.
- **The laptop is on Wi-Fi too** (5 GHz, the Vita on 2.4 GHz), so each packet crosses
  the air twice. A PC on Ethernet should do a little better; not measured.

### Tried, not viable

| tried | why not |
|---|---|
| 30 frames/s | 35 to 40 ms slower: the decoder keeps 2 frames, and each lasts twice as long |
| MJPEG instead of H.264 | the Vita needs 44 ms or more to decode a frame, and has 17 |
| Forcing the decoder to keep fewer frames | lost frames, a lower frame rate, or the app crashes |
| Scaling on the laptop's graphics chip | about 50 ms to get the frame back, when the driver can do it at all |
| Fewer threads for scaling (2, not 4) | 10 ms faster, but the Vita skips up to 2 frames a second |

## Capturing: Vita to PC

| size | laptop | desktop |
|---|---|---|
| 960x544 (default) | 58.8 frames/s | 57.3 frames/s |
| 896x504 | 59.9 | 59.9 |
| 864x488 | 59.9 | 59.9 |
| 480x272 | 59.9 | 59.9 |

| | |
|---|---|
| Picture | uncompressed (NV12), seen by the PC as a USB camera |
| Limit | USB 2.0: a 960x544 frame takes 17 ms to send, all the time there is |
| Sound | 48 kHz stereo, 17 ms after the picture; `record` corrects it |
| With the Vita's keyboard or volume bar showing | up to 1 frame/s less at 960x544 |
| Longest test | 35 minutes without a skip in the sound |

How these figures were reached, and the dead ends in detail: [NOTES.md](NOTES.md).
