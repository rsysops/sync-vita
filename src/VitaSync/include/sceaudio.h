#ifndef SCEAUDIO_H
#define SCEAUDIO_H

#include <stdint.h>

/* What the plugin reads in SceAudio's own data (sceaudio.c). Only on the
 * SceAudio builds it knows; elsewhere nothing is read. */

/* Physical I2S register blocks by output index. 0-2 are capture ports,
 * 6 has none. */
extern const uint32_t sceaudio_i2s_phys[8];

/* SceAudio's data segment, or NULL: SceAudio isn't loaded yet (asked again
 * next time) or isn't a known build (checked once). */
const volatile unsigned char *sceaudio_data(void);

/* The monitor modes of the final mix (path 0, SrcMix1 main) and of the
 * mix that feeds it (path 1, SrcMix0 main). */
#define SCEAUDIO_MODE_LOCAL	0	/* speaker or headphones */
#define SCEAUDIO_MODE_HDMI	1
#define SCEAUDIO_MODE_READBACK	2	/* read to RAM: Bluetooth or a capture */

/* A path's mode now, or -1 if SceAudio isn't a known build. */
int sceaudio_mix_mode(int path);

#endif
