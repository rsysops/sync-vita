#ifndef INPUT_H
#define INPUT_H

/* The Vita's controls to the PC while a stream plays: a thread reads the
 * buttons, sticks and both touch panels every 4 ms and gives the plugin a
 * gamepad report and a touchscreen report (vsc_input), which it sends on
 * as HID input when they change.
 *
 * Gamepad (Linux codes): cross SOUTH, circle EAST, triangle NORTH, square
 * WEST, L TL, R TR, SELECT, START, D-pad hat, sticks X/Y and RX/RY. The
 * rear touchpad's quadrants are buttons, as on a PS TV: upper left TL2,
 * upper right TR2, lower left THUMBL, lower right THUMBR.
 * Touchscreen: the front panel's first finger. */

int input_start(void);
void input_stop(void);	/* the PC gets everything released */

#endif
