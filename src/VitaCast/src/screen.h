#ifndef SCREEN_H
#define SCREEN_H

#include "draw.h"

/* The idle screen on the Vita: what draw.c draws, shown through video_draw,
 * with its spinner turning so the app doesn't look frozen. One thread at a
 * time calls screen_set and screen_tick (the decoder in live mode, main
 * otherwise), and only while no pictures come. */

/* Every SCREEN_TICK_US while idle, screen_tick moves the spinner. */
#define SCREEN_TICK_US	(66 * 1000)

/* The memory for the screen as drawn (2 MiB). 0 or < 0: then the screens
 * are plain colours, as before. */
int screen_init(void);
void screen_fini(void);

/* Shows a new screen (see draw.h; detail may be NULL). */
void screen_set(enum screen_kind kind, const char *detail);

/* Moves the spinner on the screen last set. */
void screen_tick(void);

#endif
