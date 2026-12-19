#ifndef INPUT_H
#define INPUT_H

#include "vsc.h"

/* The Vita's controls to the PC while a stream plays: a thread reads the
 * buttons, sticks and both touch panels every 4 ms and gives the plugin a
 * gamepad, touchscreen, two mouse and a keyboard reports (vsc_input), which it
 * sends on as HID input when they change.
 *
 * What each control does comes from the PC's map (CAST_MSG_INPUT_MAP). The
 * default, until one comes: cross SOUTH, circle EAST, triangle NORTH, square
 * WEST, L TL, R TR, SELECT, START, D-pad hat, sticks X/Y and RX/RY; the rear
 * touchpad's quadrants as on a PS TV (upper left TL2, upper right TR2, lower
 * left THUMBL, lower right THUMBR); the front panel's first finger as the
 * touchscreen, and a still finger held 500 ms as the mouse's right button;
 * PS as MODE (plugin build 168+: then the shell doesn't get PS while a
 * stream plays).
 * The map can make a stick move the pointer or turn the wheel (a relative
 * mouse, plugin build 159+); buttons mapped to mouse buttons click there,
 * where the pointer is, and the long press where the finger is.
 * With GYRO = PAD, TOUCHPAD makes the front or rear panel the PC's virtual
 * DualShock 4's touchpad (two fingers, vsc_touchpad; protocol 10): that
 * panel then does nothing else, but for the front screen's corner zones
 * (FRONT_UL ..), which take the fingers that come down in them (zones.h). */

int input_start(void);
void input_stop(void);	/* the PC gets everything released */

/* A map from the PC (len bytes); a wrong version is ignored. Called by the
 * reader thread; the input thread picks it up at its next read. */
void input_set_map(const struct cast_input_map *m, unsigned int len);

/* Draws the front screen's zones, if the map has any, over a picture about
 * to be shown, for a moment after each new map and while the menu changes
 * their size (zones.h; decoder thread). */
void input_paint_zones(uint32_t *fb, int pitch);

/* The PC's layout (CAST_MSG_KEYMAP, len bytes), as input_set_map. */
void input_set_keymap(const struct cast_keymap *k, unsigned int len);

/* Types text (UTF-16, len characters) on the PC through the keyboard
 * report, with the PC's keymap; the controls wait until it is done. Called
 * by the keyboard's thread when the dialog closed with OK. */
void input_type_text(const uint16_t *text, unsigned int len);

#endif
