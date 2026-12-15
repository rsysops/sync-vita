#ifndef TIMING_H
#define TIMING_H

#include <stdint.h>

/* Where a cast picture's time goes, from its message's arrival in the app
 * to the vblank that shows it: one line every 10 s in the log. Only in a
 * build with ./build-cast.sh TIMING=1 (testing/cast_latency.py has the PC's
 * part); otherwise these calls are empty.
 *
 * The same build answers testing/loop_latency.py, which times the whole way
 * from the PC to the screen and back: while the picture on screen has that
 * script's marker in its first state, the gamepad's button C, which no
 * control of the Vita gives, is held. */

#ifdef TIMING_PROBE

/* Reader: the first piece of an access unit, for queue slot slot; queued:
 * messages still waiting in the plugin. */
void timing_arrived(unsigned int slot, unsigned int queued);

/* Decoder thread: the unit in slot is taken, and gets this pts; waiting:
 * units behind it. */
void timing_taken(unsigned int slot, uint64_t pts, unsigned int waiting);

/* The same thread: its decode ran from t0 (process time) to now. */
void timing_decoded(uint64_t pts, uint64_t t0);

/* The same thread: the picture of the unit pts was just set to be shown at
 * the next vblank.
 * replaced: the one set before it never got there.
 * waited: us it was kept for the one before to be seen.
 * pixels: the picture, pitch pixels a line. */
void timing_shown(uint64_t pts, int replaced, unsigned int waited,
		  const void *pixels, unsigned int pitch);

/* Input thread: the marker's button, and button Z flipped at each vblank
 * (testing/loop_latency.py --sync), to be added to the gamepad's. */
uint16_t timing_buttons(void);

#else

static inline void timing_arrived(unsigned int slot, unsigned int queued)
{
	(void)slot;
	(void)queued;
}

static inline void timing_taken(unsigned int slot, uint64_t pts, unsigned int waiting)
{
	(void)slot;
	(void)pts;
	(void)waiting;
}

static inline void timing_decoded(uint64_t pts, uint64_t t0)
{
	(void)pts;
	(void)t0;
}

static inline void timing_shown(uint64_t pts, int replaced, unsigned int waited,
				const void *pixels, unsigned int pitch)
{
	(void)pixels;
	(void)pitch;
	(void)waited;
	(void)replaced;
	(void)pts;
}

static inline uint16_t timing_buttons(void)
{
	return 0;
}

#endif
#endif
