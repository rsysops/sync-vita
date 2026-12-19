#ifndef CAST_PROTO_H
#define CAST_PROTO_H

/*
 * Cast protocol (PC screen and sound to the Vita), shared by the plugin
 * (src/cast.c), the VitaSync Cast app (src/VitaCast) and
 * src/linux/vitactl.py (keep all three in step). Little-endian.
 *
 * PC -> plugin, bulk OUT on interface 6: each USB transfer is one message,
 * a struct cast_msg_hdr then len bytes of payload, CAST_MSG_MAX in all.
 * The PC never sends a transfer whose size is a multiple of 512 (it adds a
 * byte of padding): the plugin's receive ends on a short packet.
 *
 *   CONFIG  payload struct cast_config, sent first and on each change.
 *   VIDEO   H.264 Annex B; one access unit, or a piece of one: CONTINUED
 *           means more of the same access unit follows. KEYFRAME on the
 *           first piece of an IDR access unit.
 *   AUDIO   signed 16-bit PCM, interleaved, at the CONFIG rate/channels.
 *   STOP    the PC stopped casting.
 *   INPUT_MAP  what each of the Vita's controls becomes on the PC (struct
 *           cast_input_map); without one, the app's default layout.
 *   KEYMAP  which key types each character on the PC (struct cast_keymap),
 *           for the text typed on the Vita's system keyboard (target
 *           KEYBOARD); it follows the PC's layout. Without one, nothing
 *           is typed.
 *   PROFILES  the controls profiles of the PC's map file and the one in use
 *           (struct cast_profiles), for the app's menu. What is picked there
 *           comes back through vsc_select and struct cast_stats; the PC
 *           then sends INPUT_MAP, and PROFILES again with its answer.
 *   PC_DELAY  how long the PC's own part of the picture's lag took over the
 *           last second (struct cast_pc_delay), twice a second in a cast of the
 *           screen, for the label of the menu's "FPS and latency". Never
 *           sent again: the next one replaces it.
 * KEYMAP and the KEYBOARD target concern only the app and vitactl.py: the
 * plugin passes every message through whatever its type, so they kept
 * protocol 5 (an older app ignores both, and PC_DELAY). So did the GYRO source and the
 * GYRO_PAUSE and GYRO_HOLD targets (app 2.0.0-dev): an older app drops
 * the map entries past its own count, and ignores kinds it doesn't know.
 * seq counts every message the PC sends; a gap means some were dropped.
 * pts_us: the PC's monotonic clock when the message was made.
 *
 * Plugin -> app: syscalls (library VitaSyncCast, include/cast.h), one
 * message at a time, oldest first.
 * Plugin -> PC: vendor control requests (0xC1, interface 6):
 * CAST_REQ_STATS answers struct cast_stats; CAST_REQ_VERSION (protocol 6)
 * answers struct cast_version.
 *
 * Two protocol numbers: CAST_PROTOCOL is what the PC sees (cast_stats);
 * VSC_PROTOCOL is what vsc_open() returns to the app. An app goes live
 * only when vsc_open() returns the number it was built with, so
 * VSC_PROTOCOL changes only when the app's side changes: protocol 6 is
 * PC-side only, and a 01.03 app still runs on a plugin that speaks it.
 */

#include <stdint.h>

#define CAST_PROTOCOL		10	/* 2: 64-byte app counters (build 147), 3: vsc_input (build 150),
				 * 4: mouse and keyboard reports, INPUT_MAP (build 156),
				 * 5: relative mouse, sticks as pointer or wheel (build 159, 162),
				 * 6: CAST_REQ_VERSION, the app's version (build 200),
				 * 7: 16-bit wheel, horizontal wheel, resolution multiplier,
				 * 8: vsc_motion, the motion report (ID 9),
				 * 9: vsc_select, the menu's choice in cast_stats,
				 * 10: vsc_touchpad, the touchpad report (ID 10) */
#define VSC_PROTOCOL		5	/* vsc_open()'s return: unchanged since protocol 5 */
#define CAST_MSG_MAGIC		0x31435356u	/* "VSC1" */
#define CAST_MSG_MAX		(64 * 1024)	/* header included */
#define CAST_REQ_STATS		0x01
#define CAST_REQ_VERSION	0x02	/* protocol 6 */

enum cast_msg_type {
	CAST_MSG_CONFIG	= 0,
	CAST_MSG_VIDEO	= 1,
	CAST_MSG_AUDIO	= 2,
	CAST_MSG_STOP	= 3,
	CAST_MSG_INPUT_MAP = 4,	/* struct cast_input_map (protocol 4) */
	CAST_MSG_KEYMAP	= 5,	/* struct cast_keymap (app 01.01) */
	CAST_MSG_PROFILES = 6,	/* struct cast_profiles (app 2.0.0-dev) */
	CAST_MSG_PC_DELAY = 7,	/* struct cast_pc_delay (app 2.0.0-dev) */
};

#define CAST_F_KEYFRAME		0x01
#define CAST_F_CONTINUED	0x02

struct cast_msg_hdr {
	uint32_t magic;
	uint8_t  type;
	uint8_t  flags;
	uint16_t reserved;
	uint32_t seq;
	uint32_t len;		/* payload bytes after this header */
	uint64_t pts_us;
} __attribute__((packed));

#define CAST_HDR_SIZE		24
#define CAST_PAYLOAD_MAX	(CAST_MSG_MAX - CAST_HDR_SIZE)

struct cast_config {
	uint16_t width, height;
	uint16_t fps;
	uint16_t audio_channels;	/* 0: no sound */
	uint32_t audio_rate;
	uint16_t av_offset_ms;		/* sound held back this long */
	uint16_t reserved0;
	uint32_t reserved[4];
} __attribute__((packed));

/* From a change on the PC's screen to the send, on average. The pts_us of a
 * VIDEO message is that send. */
struct cast_pc_delay {
	uint32_t tenth_ms;
} __attribute__((packed));

/* What vsc_next() gives about the message it returns. */
struct vsc_info {
	uint32_t type, flags, seq, len;
	uint64_t pts_us;
	uint32_t queued;	/* messages still waiting after this one */
	uint32_t reserved;
} __attribute__((packed));

/* The app's counters, given with vsc_report() and passed on to the PC.
 * Totals since vsc_open unless said otherwise. */
struct vsc_app_stats {
	uint32_t decoded;	/* access units decoded */
	uint32_t shown;		/* pictures shown */
	uint32_t hidden;	/* pictures decoded but not shown (catching up) */
	uint32_t errors;	/* decodes that failed */
	uint32_t dropped;	/* access units skipped (gaps, waiting for a keyframe);
				 * reported at once when skipping starts and stops (app
				 * 2.0.0-dev): vitactl.py makes a keyframe when it grows */
	int32_t  last_error;
	uint32_t decode_avg_us;	/* over the last report period */
	uint32_t decode_max_us;	/* over the last report period */
	uint32_t au_queued;	/* access units waiting for the decoder, now */
	uint32_t audio_msgs;	/* AUDIO messages taken */
	uint32_t audio_level_ms; /* sound buffered, now */
	uint32_t audio_target_ms; /* what the buffer aims at (the A/V offset) */
	uint32_t audio_underruns; /* the buffer ran dry: silence, then refill */
	uint32_t audio_trimmed;	/* sample frames dropped to keep the level */
	uint32_t audio_padded;	/* sample frames repeated to keep the level */
	uint32_t audio_overflows; /* AUDIO messages that didn't fit */
} __attribute__((packed));

/* The Vita's controls to the PC (plugin build 150+): the app fills these
 * HID input reports and hands them over with vsc_input(); the plugin sends
 * each on the HID interface when it changes. Layouts follow the report
 * descriptor (usb_descriptors.h). */
#define CAST_HID_GAMEPAD_ID	3
#define CAST_HID_TOUCH_ID	4

/* Buttons: bit n = HID button n + 1, which Linux maps to BTN_GAMEPAD + n. */
#define CAST_PAD_SOUTH		(1u << 0)	/* cross */
#define CAST_PAD_EAST		(1u << 1)	/* circle */
#define CAST_PAD_NORTH		(1u << 3)	/* triangle */
#define CAST_PAD_WEST		(1u << 4)	/* square */
#define CAST_PAD_TL		(1u << 6)	/* L */
#define CAST_PAD_TR		(1u << 7)	/* R */
#define CAST_PAD_TL2		(1u << 8)	/* rear touch, upper left */
#define CAST_PAD_TR2		(1u << 9)	/* rear touch, upper right */
#define CAST_PAD_SELECT		(1u << 10)
#define CAST_PAD_START		(1u << 11)
#define CAST_PAD_THUMBL		(1u << 13)	/* rear touch, lower left */
#define CAST_PAD_THUMBR		(1u << 14)	/* rear touch, lower right */
/* Bit 15 is padding in the descriptor: hid-generic ignores it, hidraw
 * carries it. vitactl.py's virtual DualShock 4 reads it as the touchpad's
 * click (target TOUCHPAD_CLICK, CAST_T_PAD code 15; app 2.0.0-dev). */
#define CAST_PAD_TOUCHPAD	(1u << 15)
#define CAST_HAT_NONE		8		/* 0 up, then clockwise to 7 */

struct cast_hid_gamepad {
	uint8_t  id;		/* CAST_HID_GAMEPAD_ID */
	uint16_t buttons;
	uint8_t  hat;		/* low 4 bits */
	uint8_t  lx, ly, rx, ry;
} __attribute__((packed));

struct cast_hid_touch {
	uint8_t  id;		/* CAST_HID_TOUCH_ID */
	uint8_t  tip;		/* bit 0: a finger on the front panel */
	uint16_t x, y;		/* front panel units, 1920 x 1088 */
} __attribute__((packed));

/* Protocol 4: an absolute pointer, so a long press right-clicks where the
 * finger is (the touchscreen alone can't: it has no other button). */
#define CAST_HID_MOUSE_ID	5
#define CAST_HID_KEYBOARD_ID	6
#define CAST_MOUSE_LEFT		0x01
#define CAST_MOUSE_RIGHT	0x02
#define CAST_MOUSE_MIDDLE	0x04

struct cast_hid_mouse {
	uint8_t  id;		/* CAST_HID_MOUSE_ID */
	uint8_t  buttons;	/* CAST_MOUSE_* */
	uint16_t x, y;		/* front panel units, as the touchscreen */
	int8_t   wheel;
} __attribute__((packed));

struct cast_hid_keyboard {
	uint8_t  id;		/* CAST_HID_KEYBOARD_ID */
	uint8_t  mods;		/* bit 0 left Ctrl, 1 left Shift, 2 left Alt, 3 left GUI,
				 * 4-7 the same on the right */
	uint8_t  reserved;
	uint8_t  keys[6];	/* HID usage IDs (page 7), 0: none */
} __attribute__((packed));

/* Protocol 5: a relative mouse, moved by a stick; mapped mouse buttons
 * click on it, where the pointer is. The absolute mouse above keeps the
 * long press, which clicks where the finger is. */
#define CAST_HID_RELMOUSE_ID	7

struct cast_hid_relmouse {
	uint8_t  id;		/* CAST_HID_RELMOUSE_ID */
	uint8_t  buttons;	/* CAST_MOUSE_* */
	int8_t   x, y;		/* movement */
	int8_t   wheel;		/* clicks, up positive */
} __attribute__((packed));

/* Protocol 7: the relative mouse's report as the PC gets it (the plugin
 * builds it; vsc_input keeps struct cast_hid_relmouse). wheel and pan are
 * in 1/120 notch once the PC set the resolution multiplier (feature report
 * CAST_HID_WHEEL_RES_ID, value 1), in whole notches before. */
#define CAST_HID_WHEEL_RES_ID	8

struct cast_hid_relmouse_report {
	uint8_t  id;		/* CAST_HID_RELMOUSE_ID */
	uint8_t  buttons;	/* CAST_MOUSE_* */
	int8_t   x, y;		/* movement */
	int16_t  wheel;		/* up positive */
	int16_t  pan;		/* right positive */
} __attribute__((packed));

/* In vsc_input, rel.x, rel.y and rel.wheel are the movement since the
 * app's previous call: the plugin adds them up and sends them in as many
 * reports as they need, so none is lost when a report has to wait.
 * wheel_fine and pan_fine (protocol 7) are wheel movement too, in 1/120
 * notch, added to rel.wheel; an older plugin ignores them (it zeroes the
 * bytes that were reserved). */
struct vsc_input {
	struct cast_hid_gamepad pad;
	struct cast_hid_touch touch;
	struct cast_hid_mouse mouse;		/* protocol 4 */
	struct cast_hid_keyboard keyboard;	/* protocol 4 */
	struct cast_hid_relmouse rel;		/* protocol 5 */
	int16_t wheel_fine;			/* protocol 7: up positive */
	int16_t pan_fine;			/* protocol 7: right positive */
	uint8_t reserved[1];
} __attribute__((packed));

/* Protocol 8: the Vita's motion, for vitactl.py's virtual DualShock 4
 * (GYRO = PAD). The app hands it over with vsc_motion() every tick; the
 * plugin sends it as an input report of the vendor collection, so only
 * hidraw readers get it. Axes are the Vita's: x to the right, y towards
 * the top of the screen, z out of it. */
#define CAST_HID_MOTION_ID	9

struct cast_hid_motion {
	uint8_t  id;		/* CAST_HID_MOTION_ID */
	uint32_t timestamp_us;	/* when the sample was taken (sceMotion's host time) */
	int16_t  gyro[3];	/* angular velocity, 1/16 degree a second */
	int16_t  accel[3];	/* acceleration, 1/8192 g; at rest, +1 g on the axis
				 * pointing up (sceMotion's, negated) */
} __attribute__((packed));

/* Protocol 10: up to two fingers of one panel, for the virtual DualShock
 * 4's touchpad (GYRO = PAD and TOUCHPAD = FRONT or REAR). The app scales
 * them to the DS4's touchpad and hands them over with vsc_touchpad() when
 * they change; the plugin sends the report (vendor collection, hidraw
 * only) when it differs from what the PC has, and count 0 once the app
 * stops calling vsc_input. */
#define CAST_HID_TOUCHPAD_ID	10
#define CAST_TOUCHPAD_FINGERS	2
#define CAST_TOUCHPAD_W		1920	/* the DS4's touchpad: x 0-1919 */
#define CAST_TOUCHPAD_H		943	/* y 0-942 */

struct cast_touchpad_finger {
	uint8_t  id;		/* the Vita's SceTouchReport id */
	uint16_t x, y;		/* touchpad units */
} __attribute__((packed));

struct cast_hid_touchpad {
	uint8_t  id;		/* CAST_HID_TOUCHPAD_ID */
	uint8_t  count;		/* fingers down, 0 to CAST_TOUCHPAD_FINGERS */
	struct cast_touchpad_finger finger[CAST_TOUCHPAD_FINGERS];	/* unused: zeroes */
} __attribute__((packed));

/* vsc_input's return value (plugin build 168+; it kept protocol 5: an
 * older app ignores it, and an older plugin returns 0). The PS button
 * goes to the PC through the plugin, since an app can't read it. */
#define VSC_IN_PS		0x1	/* the PS button is down */
#define VSC_IN_PS_KNOWN		0x2	/* this plugin reports PS: the app may lock it */
#define VSC_IN_WHEEL_FINE	0x4	/* protocol 7: the PC takes 1/120 notches */

/* What each of the Vita's controls becomes on the PC (CAST_MSG_INPUT_MAP,
 * PC -> app). One entry per source, in enum cast_src order; sources past
 * count keep the app's default. */
enum cast_src {
	CAST_SRC_CROSS, CAST_SRC_CIRCLE, CAST_SRC_TRIANGLE, CAST_SRC_SQUARE,
	CAST_SRC_L, CAST_SRC_R, CAST_SRC_SELECT, CAST_SRC_START,
	CAST_SRC_UP, CAST_SRC_DOWN, CAST_SRC_LEFT, CAST_SRC_RIGHT,
	CAST_SRC_REAR_UL, CAST_SRC_REAR_UR, CAST_SRC_REAR_LL, CAST_SRC_REAR_LR,
	CAST_SRC_LONGPRESS,	/* a finger held still on the front panel */
	CAST_SRC_LSTICK, CAST_SRC_RSTICK,	/* ON, NONE, POINTER or SCROLL */
	CAST_SRC_TOUCH,				/* ON or NONE */
	CAST_SRC_PS,		/* plugin build 168+, app 01.02+ */
	CAST_SRC_GYRO,		/* turning the Vita (app 2.0.0-dev): NONE; POINTER,
				 * code and mods the speed across and up and down;
				 * or ON, the motion itself (vsc_motion, protocol 8),
				 * for a virtual DualShock 4 on the PC */
	CAST_SRC_TOUCHPAD,	/* the DS4's touchpad (app 2.0.0-dev, protocol 10;
				 * only with GYRO ON): NONE, or ON with code
				 * CAST_TOUCHPAD_FRONT or CAST_TOUCHPAD_REAR. That
				 * panel then does nothing else: FRONT, no PC
				 * touchscreen and no long press; REAR, no corners */
	/* Corner zones of the front screen: as the buttons, or NONE: no zone,
	 * the screen's touch. A finger elsewhere stays the touchscreen's (or
	 * the DS4 touchpad's). Their size is in struct cast_map_entry. */
	CAST_SRC_FRONT_UL, CAST_SRC_FRONT_UR, CAST_SRC_FRONT_LL, CAST_SRC_FRONT_LR,
	CAST_SRC_COUNT
};

enum cast_target_kind {
	CAST_T_NONE	= 0,	/* the PC never sees it */
	CAST_T_PAD	= 1,	/* code: gamepad button 0-14 (Linux BTN_GAMEPAD + code),
				 * or 15: the DS4 touchpad's click (CAST_PAD_TOUCHPAD) */
	CAST_T_HAT	= 2,	/* code: 0 up, 1 right, 2 down, 3 left */
	CAST_T_KEY	= 3,	/* code: HID usage (page 7), mods: as the keyboard report */
	CAST_T_MOUSE	= 4,	/* code: CAST_MOUSE_* */
	CAST_T_ON	= 5,	/* sticks, front touch and the gyro: as themselves */
	CAST_T_POINTER	= 6,	/* a stick or the gyro moves the relative mouse; code:
				 * speed 1-100 */
	CAST_T_SCROLL	= 7,	/* a stick's up/down turns the wheel; code: speed 1-100 */
	CAST_T_KEYBOARD	= 8,	/* a press opens the Vita's keyboard; OK types its text;
				 * code: 0 one line, CAST_KEYBOARD_LINES several */
	CAST_T_GYRO_PAUSE = 9,	/* the gyro does nothing while it is held */
	CAST_T_GYRO_HOLD = 10,	/* the gyro works only while it (or another) is held */
};

/* CAST_SRC_TOUCHPAD's code when ON. */
#define CAST_TOUCHPAD_FRONT	0
#define CAST_TOUCHPAD_REAR	1

/* CAST_T_KEYBOARD's code (app 2.0.0-dev): a multi-line keyboard, whose ↵
 * is a new line. An older app ignores the code and opens one line. */
#define CAST_KEYBOARD_LINES	1

#define CAST_MAP_MAX		32
#define CAST_MAP_VERSION	1

/* A front zone's size, in % of the screen's width and height. */
#define CAST_ZONE_SIZE		25	/* when an entry has 0 */
#define CAST_ZONE_MIN		10
#define CAST_ZONE_MAX		50	/* quarters: no screen left between them */

struct cast_map_entry {
	uint8_t kind, code, mods;
	uint8_t size;			/* CAST_SRC_FRONT_*, the same in the four; else 0 */
} __attribute__((packed));

struct cast_input_map {
	uint16_t version;		/* CAST_MAP_VERSION */
	uint16_t count;			/* entries used, <= CAST_MAP_MAX */
	uint16_t longpress_ms;		/* 0: no long press, touches start at once */
	uint16_t move_threshold;	/* panel units a finger moves before a touch starts */
	struct cast_map_entry entry[CAST_MAP_MAX];
} __attribute__((packed));

/* Characters to keys on the PC (CAST_MSG_KEYMAP, PC -> app): the text from
 * the Vita's keyboard is typed one character at a time, each as its entry
 * says. dead_usage, if not 0, is pressed and released first (with
 * dead_mods), as for a dead key: ^ then e for "ê" on AZERTY. Usages and
 * mods as in struct cast_hid_keyboard. */
#define CAST_KEYMAP_VERSION	1
#define CAST_KEYMAP_MAX		512

struct cast_keymap_entry {
	uint16_t ch;			/* UTF-16 code unit */
	uint8_t  usage, mods;
	uint8_t  dead_usage, dead_mods;
	uint16_t reserved;
} __attribute__((packed));

struct cast_keymap {
	uint16_t version;		/* CAST_KEYMAP_VERSION */
	uint16_t count;			/* entries that follow, <= CAST_KEYMAP_MAX */
	struct cast_keymap_entry entry[];
} __attribute__((packed));

/* The controls profiles, for the app's menu (CAST_MSG_PROFILES, PC -> app):
 * sent when a cast starts, when the map, the map file or the app changes,
 * and to answer a choice. The app hands a choice to the plugin with
 * vsc_select, which numbers it; the PC reads both in struct cast_stats and
 * answers with that number. The PC keeps the map file and the maps: the app
 * only knows the names. */
#define CAST_PROFILES_VERSION	1
#define CAST_PROFILES_MAX	32
#define CAST_PROFILE_NAME	32
#define CAST_PROFILE_NONE	0xFF	/* current: the map isn't a profile */
#define CAST_PROFILES_REMEMBER	0x01	/* the next casts start with this profile */

/* vsc_select's choices: a profile's index, or one of these. */
#define CAST_CHOICE_REMEMBER_ON	 0x40
#define CAST_CHOICE_REMEMBER_OFF 0x41
#define CAST_CHOICE_ZONE_SIZE	 0x80	/* | the corner zones' new size, in % */

struct cast_profiles {
	uint16_t version;		/* CAST_PROFILES_VERSION */
	uint8_t  count;			/* names that follow, <= CAST_PROFILES_MAX */
	uint8_t  current;		/* index, or CAST_PROFILE_NONE */
	uint8_t  flags;			/* CAST_PROFILES_* */
	uint8_t  answer;		/* the number of the last choice handled, 0: none */
	uint8_t  refused;		/* that choice couldn't be done: error says why */
	uint8_t  zone_size;		/* the corner zones' size, in %; 0: the menu
					 * can't change it (none mapped, not a profile) */
	char     error[120];		/* ASCII, NUL-terminated */
	char     name[][CAST_PROFILE_NAME];	/* ASCII, NUL-terminated */
} __attribute__((packed));

/* The plugin's state, for the app's idle screen (vsc_status, plugin
 * 2.0.0-dev): only the app sees it, so both protocol numbers stayed. With
 * an older plugin the call fails. */
#define VSC_ST_USB		0x1	/* the Vita's USB is the plugin's */
#define VSC_ST_PC		0x2	/* a PC is connected to it */
#define VSC_ST_VIDEO		0x4	/* the PC captures the Vita's screen */

struct vsc_status {
	uint32_t flags;			/* VSC_ST_* */
	uint16_t plugin_build;
	uint16_t reserved0;
	char plugin[28];		/* as in struct cast_version; never empty */
	uint8_t reserved[28];
} __attribute__((packed));

#define CAST_ST_ONLINE		0x1
#define CAST_ST_APP		0x2	/* an app reads the stream */

struct cast_stats {
	uint16_t protocol;
	uint16_t state;			/* CAST_ST_* */
	uint32_t transfers;		/* receives completed with data */
	uint64_t bytes;
	uint32_t errors;		/* receives that failed */
	int32_t  last_error;
	uint16_t queued;		/* messages waiting for the app */
	uint16_t bad;			/* not a message (magic or length) */
	uint16_t dropped_full;		/* the queue was full, the app reading */
	/* No app was reading: closed, or away 500 ms (a suspended app's
	 * drops of that half second included, once it counts as gone). */
	uint16_t dropped_no_app;
	struct vsc_app_stats app;	/* as last reported by the app */
	/* Protocol 9: the last choice in the app's menu (vsc_select), and its
	 * number, 1 to 255 then 1 again; 0: none since the Vita started. */
	uint8_t  choice_seq;
	uint8_t  choice;
	uint16_t reserved;
} __attribute__((packed));

/* CAST_REQ_VERSION's answer (protocol 6). Versions are the release's
 * (the VERSION file), NUL-terminated: "2.0.0", or "2.0.0-dev" for a build
 * that isn't a release. app is the last app to open the stream since the
 * Vita started (it stays after the app quits): empty if none did,
 * VSC_APP_OLDER if it was older than 2.0.0 (it passes no version). */
struct cast_version {
	uint16_t plugin_build;		/* the heartbeat's build number */
	uint16_t reserved;
	char plugin[28];
	char app[32];
} __attribute__((packed));

/* vsc_open()'s arguments: an app that passes its version sets magic to
 * VSC_OPEN_MAGIC (plugin build 200+; an older plugin ignores both, and an
 * older app leaves whatever is in the registers, which the plugin reads
 * only after the magic matches). */
#define VSC_OPEN_MAGIC		0x56435356u	/* "VSCV" */
#define VSC_APP_OLDER		"older"

_Static_assert(sizeof(struct cast_msg_hdr) == CAST_HDR_SIZE, "cast_msg_hdr size");
_Static_assert(sizeof(struct cast_version) == 64, "cast_version size");
_Static_assert(sizeof(struct vsc_status) == 64, "vsc_status size");
_Static_assert(sizeof(struct cast_config) == 32, "cast_config size");
_Static_assert(sizeof(struct vsc_info) == 32, "vsc_info size");
_Static_assert(sizeof(struct vsc_app_stats) == 64, "vsc_app_stats size");
_Static_assert(sizeof(struct cast_stats) == 100, "cast_stats size");
_Static_assert(sizeof(struct cast_hid_gamepad) == 8, "cast_hid_gamepad size");
_Static_assert(sizeof(struct cast_hid_touch) == 6, "cast_hid_touch size");
_Static_assert(sizeof(struct vsc_input) == 40, "vsc_input size");
_Static_assert(sizeof(struct cast_hid_relmouse) == 5, "cast_hid_relmouse size");
_Static_assert(sizeof(struct cast_hid_relmouse_report) == 8, "cast_hid_relmouse_report size");
_Static_assert(sizeof(struct cast_hid_mouse) == 7, "cast_hid_mouse size");
_Static_assert(sizeof(struct cast_hid_keyboard) == 9, "cast_hid_keyboard size");
_Static_assert(sizeof(struct cast_hid_motion) == 17, "cast_hid_motion size");
_Static_assert(sizeof(struct cast_hid_touchpad) == 12, "cast_hid_touchpad size");
_Static_assert(sizeof(struct cast_input_map) == 136, "cast_input_map size");
_Static_assert(sizeof(struct cast_keymap_entry) == 8, "cast_keymap_entry size");
_Static_assert(sizeof(struct cast_keymap) + CAST_KEYMAP_MAX * 8 <= CAST_PAYLOAD_MAX,
	       "cast_keymap fits a message");
_Static_assert(CAST_SRC_COUNT <= CAST_MAP_MAX, "cast_src fits the map");
_Static_assert(sizeof(struct cast_profiles) == 128, "cast_profiles size");
_Static_assert(CAST_PROFILES_MAX <= CAST_CHOICE_REMEMBER_ON, "a choice is one thing");

#endif
