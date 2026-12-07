#ifndef INPUT_H
#define INPUT_H

#include "vsc.h"

/* The Vita's controls to the PC while a stream plays: a thread reads the
 * buttons, sticks and both touch panels every 4 ms and gives the plugin a
 * gamepad, touchscreen, mouse and keyboard report (vsc_input), which it
 * sends on as HID input when they change.
 *
 * What each control does comes from the PC's map (CAST_MSG_INPUT_MAP). The
 * default, until one comes: cross SOUTH, circle EAST, triangle NORTH, square
 * WEST, L TL, R TR, SELECT, START, D-pad hat, sticks X/Y and RX/RY; the rear
 * touchpad's quadrants as on a PS TV (upper left TL2, upper right TR2, lower
 * left THUMBL, lower right THUMBR); the front panel's first finger as the
 * touchscreen, and a still finger held 500 ms as the mouse's right button. */

int input_start(void);
void input_stop(void);	/* the PC gets everything released */

/* A map from the PC (len bytes); a wrong version is ignored. Called by the
 * reader thread; the input thread picks it up at its next read. */
void input_set_map(const struct cast_input_map *m, unsigned int len);

#endif
