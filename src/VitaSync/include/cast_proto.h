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
 * seq counts every message the PC sends; a gap means some were dropped.
 * pts_us: the PC's monotonic clock when the message was made.
 *
 * Plugin -> app: syscalls (library VitaSyncCast, include/cast.h), one
 * message at a time, oldest first.
 * Plugin -> PC: vendor control request CAST_REQ_STATS (0xC1, interface 6)
 * answers struct cast_stats.
 */

#include <stdint.h>

#define CAST_PROTOCOL		3	/* 2: 64-byte app counters (build 147), 3: vsc_input (build 150) */
#define CAST_MSG_MAGIC		0x31435356u	/* "VSC1" */
#define CAST_MSG_MAX		(64 * 1024)	/* header included */
#define CAST_REQ_STATS		0x01

enum cast_msg_type {
	CAST_MSG_CONFIG	= 0,
	CAST_MSG_VIDEO	= 1,
	CAST_MSG_AUDIO	= 2,
	CAST_MSG_STOP	= 3,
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
	uint32_t dropped;	/* access units skipped (gaps, waiting for a keyframe) */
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

struct vsc_input {
	struct cast_hid_gamepad pad;
	struct cast_hid_touch touch;
	uint8_t reserved[18];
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
	uint16_t dropped_full;		/* the app's queue was full */
	uint16_t dropped_no_app;	/* no app was reading */
	struct vsc_app_stats app;	/* as last reported by the app */
} __attribute__((packed));

_Static_assert(sizeof(struct cast_msg_hdr) == CAST_HDR_SIZE, "cast_msg_hdr size");
_Static_assert(sizeof(struct cast_config) == 32, "cast_config size");
_Static_assert(sizeof(struct vsc_info) == 32, "vsc_info size");
_Static_assert(sizeof(struct vsc_app_stats) == 64, "vsc_app_stats size");
_Static_assert(sizeof(struct cast_stats) == 96, "cast_stats size");
_Static_assert(sizeof(struct cast_hid_gamepad) == 8, "cast_hid_gamepad size");
_Static_assert(sizeof(struct cast_hid_touch) == 6, "cast_hid_touch size");
_Static_assert(sizeof(struct vsc_input) == 32, "vsc_input size");

#endif
