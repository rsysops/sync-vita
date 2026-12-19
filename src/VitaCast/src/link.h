#ifndef LINK_H
#define LINK_H

#include "net.h"
#include "vsc.h"

/*
 * Where the cast comes from: the plugin (USB) or the network (Wi-Fi,
 * net.c). The first to bring a message holds the stream until STOP, the
 * end of the Wi-Fi session, or LINK_HOLD_US without a message; the other
 * waits meanwhile. The rest of the app calls these instead of the vsc_*
 * syscalls; over USB they are those calls, unchanged.
 */

#define LINK_HOLD_US	(2 * 1000 * 1000)

enum link_src { LINK_NONE, LINK_USB, LINK_WIFI };

/* Which holds the stream now. */
int link_holder(void);

/* The shortest trip from the PC to here over that link, in us: half the best
 * round trip of the Wi-Fi session, or about what a picture takes by USB. */
unsigned int link_trip_us(void);

/* As vsc_next (info->type untouched when nothing came; the reader thread
 * only), and what was lost before it (gap). */
int link_next(struct vsc_info *info, void *buf, unsigned int max, unsigned int timeout_us,
	      struct link_gap *gap);

/* As vsc_report: over Wi-Fi a REPORT too. */
int link_report(const struct vsc_app_stats *rep);

/* As vsc_input, vsc_motion, vsc_touchpad (the input thread only): over
 * Wi-Fi they become INPUT datagrams, and the plugin gets a neutral report
 * (vsc_input still tells PS; a cable plugged in sends nothing). */
int link_input(const struct vsc_input *in);
int link_motion(const struct cast_hid_motion *m);
int link_touchpad(const struct cast_hid_touchpad *t);

/* As vsc_select, and kept for REPORT. */
int link_select(unsigned int choice);

#endif
