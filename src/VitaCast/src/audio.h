#ifndef AUDIO_H
#define AUDIO_H

#include <stdint.h>

/* The PC's sound: 48 kHz stereo signed 16-bit, pushed as it arrives and
 * played through the Vita's main audio port by a thread of its own.
 *
 * The buffer aims at a level, the target: it holds the sound back that
 * long, which both covers the PC's uneven delivery and lines the sound up
 * with the pictures (which come out of the decoder later than they arrive).
 * The PC's sample clock and the Vita's differ a little: when the level
 * drifts off the target, each grain is stretched or squeezed by one sample
 * frame (linear interpolation, 0.4 %) until it is back. When the buffer
 * runs dry, the port gets silence until the target is reached again. */

#define AUDIO_RATE	48000
#define AUDIO_CHANNELS	2

struct audio_stats {
	uint32_t level_ms;	/* buffered now */
	uint32_t target_ms;
	uint32_t underruns;
	uint32_t trimmed;	/* sample frames dropped */
	uint32_t padded;	/* sample frames repeated */
	uint32_t overflows;	/* pushes that didn't fit */
};

/* Opens the port and starts the thread (silence until sound comes).
 * 0 or < 0. */
int audio_init(void);
void audio_fini(void);

/* Sound held back this long (clamped to 20-500 ms). */
void audio_set_target(unsigned int ms);

/* Adds interleaved 16-bit stereo; bytes is a multiple of 4. */
void audio_push(const void *pcm, unsigned int bytes);

/* Drops what is buffered (the stream stopped). */
void audio_flush(void);

void audio_get_stats(struct audio_stats *out);

#endif
