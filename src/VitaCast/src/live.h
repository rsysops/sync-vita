#ifndef LIVE_H
#define LIVE_H

#include "vsc.h"

/* The live stream from the plugin (vsc_open succeeded): a reader thread
 * takes every message as it comes, sound to audio.c and access units to a
 * queue of its own, and a decoder thread shows them (video.c). */

/* Starts both threads. 0 or < 0. */
int live_start(void);

/* Stops them (each notices within 100 ms). */
void live_stop(void);

/* A stream plays: a message came in the last second, and not STOP. */
int live_streaming(void);

/* Fills in what the app reports to the plugin (vsc_report). Call it every
 * report period: the decode average and maximum restart each call. */
void live_get_stats(struct vsc_app_stats *out);

/* Waits up to timeout_us for the reader to start or stop skipping pictures
 * for want of a keyframe. 1: it did, or it has gone on skipping for 100 ms,
 * and dropped is its count now (report it at once: the PC answers with a
 * keyframe). 0: nothing happened. */
int live_wait_drop(unsigned int timeout_us, uint32_t *dropped);

#endif
