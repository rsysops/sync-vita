# Performance

> [!WARNING]
> Avoid casting and capturing at the same time. It works, but it can overload the
> PC: the sound crackles and the picture falls behind.

Measured with the same Vita, over USB 2.0, on two PCs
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
