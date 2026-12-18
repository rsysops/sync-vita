#ifndef NET_PROTO_H
#define NET_PROTO_H

/*
 * Cast over Wi-Fi: the datagrams between src/linux/vitactl.py and the
 * VitaSync Cast app (src/VitaCast), over UDP, without the plugin (keep both
 * in step; vitactl.py mirrors these as NET_*). Little-endian. The messages
 * themselves are cast_proto.h's, as over USB: this file only carries them.
 *
 * Why it looks this way (docs/NOTES.md, "Cast over Wi-Fi"): the Vita's
 * Wi-Fi loses 0.25 to 6 % of datagrams, more when they come close together,
 * and a datagram cut into IP fragments is lost far more often. So:
 * - a datagram is at most NET_DGRAM_MAX bytes, never IP-fragmented, and the
 *   PC paces them (about 20 Mbit/s);
 * - the app asks again for what is missing (NET_NACK) and the PC resends it
 *   at once; only after NET_GIVEUP_US is a message given up, and the app
 *   waits for a keyframe only if a video message was among those lost.
 * - an app may bind UDP ports from 1337 to 30000; from 40000 up the Vita
 *   refuses (EACCES). 1337 is VitaShell's FTP.
 *
 * Every datagram: struct net_hdr, len bytes of payload, then NET_MAC_SIZE
 * bytes of MAC over all that (zeros until pairing: step 2 of the Wi-Fi cast).
 * Types below 0x80 go from the PC to the Vita, from 0x80 the other way.
 *
 *   NET_FRAG      PC -> Vita. struct net_frag, then a piece of one cast
 *                 message (its struct cast_msg_hdr and payload, as one USB
 *                 transfer carries it). pkt counts FRAG datagrams from 0 in
 *                 a session, and a message's datagrams have consecutive
 *                 numbers, so any piece tells which numbers the others have.
 *                 A resent datagram keeps its number (NET_F_RESENT).
 *   NET_PC_STATE  PC -> Vita, 10 a second: struct net_pc_state. Its
 *                 frag_next tells the app of FRAG datagrams lost at the end
 *                 of a burst, which no later piece reveals.
 *   NET_NACK      Vita -> PC: struct net_nack, FRAG numbers to send again.
 *   NET_REPORT    Vita -> PC, every 500 ms and at once when the app starts
 *                 or stops skipping pictures: struct net_report.
 *   NET_INPUT     Vita -> PC, when the controls change and at least every
 *                 NET_INPUT_KEEP_US: struct net_input. 300 ms without one
 *                 (NET_INPUT_GONE_US) and the PC releases everything.
 *
 * pkt of the other types counts that type's own datagrams (step 2 checks
 * them against replays).
 */

#include <stdint.h>
#include "cast_proto.h"

#define NET_PROTOCOL		1
#define NET_PORT		9303
#define NET_MAGIC		0x314E5356u	/* "VSN1" */
#define NET_DGRAM_MAX		1400		/* whole datagram, MAC included */
#define NET_MAC_SIZE		16

enum net_type {
	NET_FRAG	= 0x01,
	NET_PC_STATE	= 0x02,
	/* 0x10-0x1F and 0x90-0x9F: discovery, pairing and sessions (step 2). */
	NET_NACK	= 0x81,
	NET_REPORT	= 0x82,
	NET_INPUT	= 0x83,
};

#define NET_F_RESENT		0x01	/* FRAG: sent again, after a NACK */
#define NET_F_VIDEO		0x02	/* FRAG: a piece of a VIDEO message */

struct net_hdr {
	uint32_t magic;			/* NET_MAGIC */
	uint8_t  type;			/* enum net_type */
	uint8_t  flags;			/* NET_F_* */
	uint16_t len;			/* payload bytes, MAC not included */
	uint32_t session;
	uint32_t pkt;			/* see above */
} __attribute__((packed));

#define NET_HDR_SIZE		16
#define NET_PAYLOAD_MAX		(NET_DGRAM_MAX - NET_HDR_SIZE - NET_MAC_SIZE)

struct net_frag {
	uint32_t msg_seq;		/* the message's struct cast_msg_hdr seq */
	uint32_t vcount;		/* VIDEO messages sent, this one included */
	uint16_t frag;			/* this piece, from 0 */
	uint16_t frags;			/* pieces in the message */
} __attribute__((packed));

#define NET_FRAG_SIZE		12
/* Every piece but the last carries exactly this much. */
#define NET_PIECE_MAX		(NET_PAYLOAD_MAX - NET_FRAG_SIZE)
#define NET_FRAGS_MAX		((CAST_MSG_MAX + NET_PIECE_MAX - 1) / NET_PIECE_MAX)

/* Asking again: given up this long after a missing datagram was first
 * noticed; asked again every NET_NACK_RETRY_MIN_US, or 1.5 round trips if
 * longer. */
#define NET_GIVEUP_US		(60 * 1000)
#define NET_NACK_RETRY_MIN_US	(10 * 1000)
#define NET_NACK_RANGES		32

struct net_nack_range {
	uint32_t first;			/* FRAG pkt */
	uint16_t count;
	uint16_t reserved;
} __attribute__((packed));

struct net_nack {
	uint16_t count;			/* ranges used */
	uint16_t reserved;
	struct net_nack_range range[NET_NACK_RANGES];
} __attribute__((packed));

#define NET_PC_WHEEL_FINE	0x01	/* the PC takes the wheel in 1/120 notch */

struct net_pc_state {
	uint64_t echo_vita_us;		/* vita_us of the last REPORT: the app's round trip */
	uint32_t frag_next;		/* FRAG datagrams sent so far: the next one's pkt */
	uint8_t  flags;			/* NET_PC_* */
	uint8_t  reserved0[3];
	uint32_t resent;		/* FRAG datagrams sent again since the session began */
	uint32_t reserved[3];
} __attribute__((packed));

/* What the app took last of each message the PC must be sure of: the PC
 * sends it again while the app's seq is older than its own. */
enum net_last {
	NET_LAST_CONFIG, NET_LAST_INPUT_MAP, NET_LAST_KEYMAP, NET_LAST_PROFILES,
	NET_LAST_COUNT
};
#define NET_SEQ_NONE		0xFFFFFFFFu

struct net_report {
	uint64_t vita_us;		/* the app's clock when sent */
	struct vsc_app_stats app;	/* as vsc_report gives the plugin */
	uint8_t  choice_seq;		/* the menu's last choice, as struct cast_stats */
	uint8_t  choice;
	uint16_t reserved0;
	uint32_t last_seq[NET_LAST_COUNT];	/* NET_SEQ_NONE: none yet */
	/* The receiver's counters since the session began (netrx). */
	uint32_t datagrams;		/* FRAG datagrams taken */
	uint32_t duplicates;		/* the same one twice */
	uint32_t asked;			/* datagrams asked for again (each time) */
	uint32_t recovered;		/* missing ones that came after all */
	uint32_t given_up;		/* missing ones given up */
	uint32_t messages;		/* messages handed on whole */
	uint32_t messages_lost;
	uint32_t video_gaps;		/* gaps with a VIDEO message lost */
	uint32_t reserved[4];
} __attribute__((packed));

#define NET_IN_MOTION		0x01	/* motion holds a new sample */
#define NET_IN_TOUCHPAD		0x02	/* touchpad is the app's (GYRO = PAD) */
#define NET_INPUT_KEEP_US	(50 * 1000)
#define NET_INPUT_GONE_US	(300 * 1000)

/* The controls. in.rel's x, y and wheel and in.wheel_fine and pan_fine are
 * not used: rel_x .. pan are running totals since the session began, so a
 * lost datagram loses no movement (the PC sends the difference). */
struct net_input {
	uint32_t seq;			/* counts NET_INPUT datagrams */
	uint8_t  flags;			/* NET_IN_* */
	uint8_t  reserved0[3];
	struct vsc_input in;		/* buttons, touch, mice, keyboard */
	int32_t  rel_x, rel_y;		/* the relative mouse */
	int32_t  wheel, pan;		/* 1/120 notch, up and right positive */
	struct cast_hid_motion motion;
	struct cast_hid_touchpad touchpad;
	uint8_t  reserved1[3];
} __attribute__((packed));

_Static_assert(sizeof(struct net_hdr) == NET_HDR_SIZE, "net_hdr size");
_Static_assert(sizeof(struct net_frag) == NET_FRAG_SIZE, "net_frag size");
_Static_assert(NET_PIECE_MAX == 1356, "net piece size");
_Static_assert(NET_FRAGS_MAX <= 64, "a message's pieces fit a 64-bit mask");
_Static_assert(sizeof(struct net_nack_range) == 8, "net_nack_range size");
_Static_assert(sizeof(struct net_nack) == 260, "net_nack size");
_Static_assert(sizeof(struct net_pc_state) == 32, "net_pc_state size");
_Static_assert(sizeof(struct net_report) == 140, "net_report size");
_Static_assert(sizeof(struct net_input) == 96, "net_input size");
_Static_assert(sizeof(struct net_report) <= NET_PAYLOAD_MAX, "net_report fits");

#endif
