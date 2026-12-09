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
	SCREEN_NO_PLUGIN,	/* no cast in the plugin, no test file */
	SCREEN_FAILED,		/* setup failed: detail says which step */
};

/* The spinner's square, which draw_spinner changes and nothing else does. */
#define SPIN_X		452
#define SPIN_Y		177
#define SPIN_SIZE	56

/* Draws a whole screen but the spinner. detail: a line under the state
 * (SCREEN_FAILED: the step and its error), or NULL. */
void draw_screen(uint32_t *fb, int pitch, enum screen_kind kind, const char *detail);

/* Draws the spinner at time ms over what is in its square. */
void draw_spinner(uint32_t *fb, int pitch, unsigned int ms);

#endif
