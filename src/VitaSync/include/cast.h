#ifndef CAST_H
#define CAST_H

#include <psp2kern/udcd.h>
#include "cast_proto.h"

/*
 * Cast (PC screen and sound to the Vita), plugin side: the PC writes
 * messages to the vendor interface 6 (bulk OUT, EP7); the plugin queues
 * them for the VitaSync Cast app, which takes them through the syscalls
 * below. Protocol: cast_proto.h.
 */

/* module_start: memory, event flags, thread. ep = the bulk OUT endpoint.
 * Returns < 0 on failure; the rest of the plugin works without. */
int cast_init(SceUdcdEndpoint *ep);

/* module_stop. */
void cast_fini(void);

/* The PC is attached and USB is ours (1), or not. Safe in USB callbacks
 * and hooks. */
void cast_set_online(int online);

/* The PC's HID driver is setting our devices up (main.c: it just set the
 * wheel's multiplier, as Linux does each time it makes them). A few seconds
 * later the relative mouse moves right and back by one, once: Cinnamon
 * (muffin) hides the PC's pointer when a touchscreen appears, and shows it
 * again only when another device than the last one is used, so whoever kept
 * to the same mouse or touchpad had no pointer. Safe in USB callbacks. */
void cast_pc_probed(void);

/* Fill *out (for the control requests). Safe in USB callbacks. */
void cast_get_stats(struct cast_stats *out);
void cast_get_version(struct cast_version *out);

/* ---- Syscalls (library VitaSyncCast) ---- */

#define VSC_E_NOT_OPEN		((int)0x80010009)	/* EBADF */
#define VSC_E_FAULT		((int)0x8001000E)	/* EFAULT */
#define VSC_E_TOO_BIG		((int)0x80010022)	/* ERANGE: didn't fit, dropped */

/* Starts reading: empties the queue. Returns VSC_PROTOCOL. An app 2.0.0+
 * passes VSC_OPEN_MAGIC and its version string (at most 31 characters),
 * which the PC reads with CAST_REQ_VERSION; with anything else in magic,
 * the app's version shows as VSC_APP_OLDER. */
int vsc_open(uint32_t magic, const char *version);

/* The oldest message: fills *info and copies its payload (up to max
 * bytes) to buf. Waits up to timeout_us (1 s at most) for one. Returns
 * the payload size, 0 if none came, < 0 on error. An app that doesn't
 * call this for 500 ms counts as gone: messages are dropped meanwhile,
 * and counted as "no app" (dropped_no_app), not "queue full". */
int vsc_next(struct vsc_info *info, void *buf, unsigned int max,
	     unsigned int timeout_us);

/* The app's counters, passed on to the PC. */
int vsc_report(const struct vsc_app_stats *stats);

/* Stops reading. */
int vsc_close(void);

/* The Vita's controls as the PC's gamepad and touchscreen (struct
 * vsc_input, report IDs forced): each report goes out when it differs from
 * what the PC last got. Call it every few ms while a stream plays; 300 ms
 * without a call and the PC gets everything released. Returns flags
 * (VSC_IN_PS_KNOWN, VSC_IN_PS: cast_proto.h; build 168+; VSC_IN_WHEEL_FINE:
 * protocol 7), or < 0. */
int vsc_input(const struct vsc_input *in);

/* The Vita's motion (struct cast_hid_motion, report ID forced; protocol
 * 8): sent once to the PC's hidraw readers, by the next vsc_input (call
 * it just before) or cast_input_tick. Returns 0, or < 0. */
int vsc_motion(const struct cast_hid_motion *m);

/* The fingers on the touchpad's panel (struct cast_hid_touchpad, report ID
 * forced, count capped; protocol 10): sent when it differs from what the
 * PC has, by the next vsc_input or cast_input_tick; count 0 once the app
 * stops calling vsc_input. Returns 0, or < 0. */
int vsc_touchpad(const struct cast_hid_touchpad *t);

/* What the user picked in the app's menu (cast_proto.h: a profile's index
 * or CAST_CHOICE_*; protocol 9): the PC reads it in struct cast_stats.
 * Returns its number, 1 to 255, which the PC's answer names (struct
 * cast_profiles). */
int vsc_select(unsigned int choice);

/* The plugin's version and what it's doing (struct vsc_status:
 * cast_proto.h). Needs no vsc_open. Returns 0, or < 0. */
int vsc_status(struct vsc_status *out);

/* uvc_thread, every loop: retries reports EP2 was too busy for, and
 * releases everything when the app stopped calling vsc_input, and reads
 * the PS button for vsc_input (build 168+). */
void cast_input_tick(void);

/* main.c: queues one HID input report on EP2 (0, or < 0 if EP2 is busy or
 * USB is not ours). */
int cast_hid_send(const void *report, unsigned int len);

/* main.c: 1 once the PC set the relative mouse's resolution multiplier
 * (wheel units are then 1/120 notch), 0 before. */
int cast_hid_wheel_fine(void);

/* main.c: VSC_ST_USB and VSC_ST_VIDEO, as they are now. */
uint32_t cast_usb_state(void);

#endif
