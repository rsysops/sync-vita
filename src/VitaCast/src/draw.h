#ifndef DRAW_H
#define DRAW_H

#include <stdint.h>

/* The idle screen's pixels: what the app shows when no picture comes (the
 * state, hints) and its spinner. Plain C on an A8B8G8R8 buffer of
 * VIDEO_WIDTH x VIDEO_HEIGHT, no Vita calls: it also builds on the PC for
 * a preview. screen.c puts it on the Vita's screen. */

enum screen_kind {
	SCREEN_WAITING,		/* no cast yet */
	SCREEN_STOPPED,		/* the PC sent STOP */
	SCREEN_LOST,		/* no message for 2 s, without STOP */
	SCREEN_NO_PLUGIN,	/* the plugin isn't loaded, no test file */
	SCREEN_OLD_PLUGIN,	/* the plugin is older than the app's protocol */
	SCREEN_OLD_APP,		/* the app's protocol is older than the plugin's */
	SCREEN_FAILED,		/* setup failed: detail says which step */
};

/* The status row above the footer: what the plugin says of itself. */
struct draw_status {
	int known;		/* 0: the plugin can't tell (older than the app) */
	int usb;		/* the Vita's USB is the plugin's */
	int pc;			/* a PC is connected to it */
	int video;		/* the PC captures the Vita's screen */
	char plugin[28];	/* its version */
};

/* The spinner's square, which draw_spinner changes and nothing else does. */
#define SPIN_X		452
#define SPIN_Y		177
#define SPIN_SIZE	56

/* Whether a screen has the status row. */
int draw_has_status(enum screen_kind kind);

/* Draws a whole screen but the spinner. detail: a line under the state
 * (SCREEN_FAILED: the step and its error), or NULL. st: for the status
 * row, on the screens that have one; NULL: no row. */
void draw_screen(uint32_t *fb, int pitch, enum screen_kind kind, const char *detail,
		 const struct draw_status *st);

/* Draws the spinner at time ms over what is in its square. */
void draw_spinner(uint32_t *fb, int pitch, unsigned int ms);

#endif
