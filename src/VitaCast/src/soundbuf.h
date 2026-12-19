#ifndef SOUNDBUF_H
#define SOUNDBUF_H

#include <stdint.h>

/*
 * The PC's sound between its arrival and the Vita's audio port: what is
 * held back, and what to play next. Plain C, no Vita call, so that it also
 * builds on the PC (testing/soundbuf_test.py). audio.c plays it.
 *
 * The buffer aims at a level, the target: it holds the sound back that
 * long, which both covers the PC's uneven delivery and lines the sound up
 * with the pictures (which come out of the decoder later than they arrive).
 * The PC's sample clock and the Vita's differ a little: when the level
 * drifts off the target, each grain is stretched or squeezed by one sample
 * frame (linear interpolation, 0.4 %) until it is back.
 *
 * When it runs dry (the Wi-Fi pauses for longer than the target), the end of
 * the last sound is repeated, fading out: short gaps are hardly heard. The
 * sound goes on as soon as a little of it is there (SB_RESUME), and the level
 * climbs back to the target while it plays.
 */

#define SB_RATE		48000
#define SB_CHANNELS	2
#define SB_GRAIN	256			/* frames for each soundbuf_pull, 5.3 ms */
#define SB_MS(ms)	((ms) * (SB_RATE / 1000))
#define SB_RING		SB_RATE			/* 1 s */
#define SB_LAG_MAX	SB_MS(20)		/* the longest repeat */

struct soundbuf_stats {
	uint32_t underruns;	/* times it ran dry */
	uint32_t bridged;	/* frames made up meanwhile */
	uint32_t silent;	/* frames of silence, once that had faded out */
	uint32_t trimmed;	/* sample frames dropped */
	uint32_t padded;	/* sample frames repeated */
	uint32_t overflows;	/* pushes that didn't fit */
};

struct soundbuf {
	int16_t ring[SB_RING * SB_CHANNELS];
	/* Free-running frame counters, one writer each: push moves tail, pull
	 * moves head. */
	volatile uint32_t head, tail;
	volatile int flush_req;
	volatile unsigned int target;		/* frames */
	struct soundbuf_stats st;

	/* pull's own. */
	int playing;
	int started;		/* played since the start or the last flush */
	uint32_t first;		/* head then: nothing older may be repeated */
	/* The level, smoothed over ~0.35 s (64 grains): it steps by 20 ms with
	 * each message, which alone isn't drift. Kept as 64 x frames. */
	int32_t avg64;
	unsigned int dry;	/* frames since it ran dry */
	unsigned int lag;	/* frames in loop, repeated; 0: nothing to repeat */
	int16_t loop[SB_LAG_MAX * SB_CHANNELS];
	int32_t step[SB_CHANNELS];	/* from the last sound to loop's start */
};

void soundbuf_init(struct soundbuf *sb, unsigned int target_frames);

/* Adds interleaved 16-bit stereo. One thread. */
void soundbuf_push(struct soundbuf *sb, const void *pcm, unsigned int frames);

/* The next SB_GRAIN frames to play. One thread, push's or another. */
void soundbuf_pull(struct soundbuf *sb, int16_t *out);

/* Drops what is buffered, at the next pull. */
void soundbuf_flush(struct soundbuf *sb);

unsigned int soundbuf_level(const struct soundbuf *sb);

#endif
