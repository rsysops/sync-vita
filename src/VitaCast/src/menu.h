#ifndef MENU_H
#define MENU_H

#include <stdint.h>
#include "vsc.h"

/* The menu over a cast: START + SELECT held for 1 s opens it (input.c). It
 * lists the controls profiles of the PC's map file, the size of the front
 * screen's corner zones (zones.h) if the profile has any, whether the next
 * casts start with the one picked, the label with the pictures a second and
 * their lag (meter.h: the app's own setting, the PC isn't told), and quits
 * the app. The picture keeps playing behind it, and the PC gets none of the controls while it shows.
 *
 * The PC keeps the map file: the names come from it (CAST_MSG_PROFILES), a
 * choice goes back through the plugin (vsc_select), and the menu closes
 * when the PC says the profile is in use, or shows why it can't be.
 *
 * Up and down move, cross chooses, left and right change the size or the
 * label, circle closes; a tap on a row (or on its arrows) chooses it, a tap
 * outside closes, a finger dragged scrolls a list too long to fit.
 * START + SELECT held for 1 s again quits, in case the menu can't be seen
 * (it is drawn on the pictures that come). */

int menu_start(void);
void menu_stop(void);

/* The profiles from the PC (len bytes); a wrong version is ignored. Reader
 * thread. */
void menu_set_profiles(const struct cast_profiles *p, unsigned int len);

/* Input thread: opens and closes it, and while it is open, reads the
 * controls (every few ms). */
void menu_open(void);
void menu_close(void);
void menu_tick(void);

int menu_is_open(void);

/* Open, with the bar on the zones' size: they show behind it. */
int menu_on_size(void);

/* The label's mode (enum meter_mode): kept by main.c from one start of the
 * app to the next. Set after menu_start. */
void menu_set_meter(int mode);
int menu_meter(void);

/* "Quit the app" was chosen. */
int menu_quit_chosen(void);

/* Draws the menu, if it is open, over a picture about to be shown
 * (video_set_overlay; decoder thread). */
void menu_paint(uint32_t *fb, int pitch);

#endif
