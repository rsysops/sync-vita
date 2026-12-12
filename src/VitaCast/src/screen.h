#ifndef SCREEN_H
#define SCREEN_H

#include "draw.h"
#include "vsc.h"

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

/* The plugin's state. 0, or < 0: not loaded, or older than vsc_status
 * (vsc_open tells which). */
int screen_plugin_status(struct vsc_status *out);

/* Shows a new screen (see draw.h; detail may be NULL). Its status row
 * follows the plugin's state by itself, through screen_tick. */
void screen_set(enum screen_kind kind, const char *detail);

/* Moves the spinner on the screen last set, and updates its status row. */
void screen_tick(void);

#endif
