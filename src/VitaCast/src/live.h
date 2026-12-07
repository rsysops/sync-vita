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

#endif
