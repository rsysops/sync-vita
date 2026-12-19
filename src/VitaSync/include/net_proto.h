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
 * bytes of MAC over all that (see pairing and sessions below).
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
 *   NET_REPORT    Vita -> PC, every 500 ms, at once when the app starts or
 *                 stops skipping pictures, and every 100 ms while it skips
 *                 them: struct net_report.
 *   NET_INPUT     Vita -> PC, when the controls change and at least every
 *                 NET_INPUT_KEEP_US: struct net_input. 300 ms without one
 *                 (NET_INPUT_GONE_US) and the PC releases everything.
 *
 * pkt of the other types counts that type's own datagrams: the receiver
 * takes only a pkt newer than the last it took (replays).
 *
 * Pairing and sessions (netsec.c in the app, NetPair / NetHello in
 * vitactl.py). H(x) is BLAKE2b-256, MAC(k, x) keyed BLAKE2b-128. The PC and
 * the Vita pair once; the pair key K stays on both. Each cast then opens a
 * session with HELLO, and every datagram of the session (FRAG, PC_STATE,
 * NACK, REPORT, INPUT, BYE) carries MAC(Ks, header and payload). Nothing is
 * encrypted (the Wi-Fi is): this only stops anyone else on the network from
 * casting to the Vita, or typing on the PC through it.
 *
 * Before a session, session is 0 and the MAC is zeros, except for HELLO and
 * HELLO_OK (MAC(K, header and payload)).
 *
 *   NET_PROBE       PC -> Vita, broadcast or not: who's there?
 *   NET_ANNOUNCE    Vita -> PC: the answer, struct net_announce.
 *
 *   Pairing, with a commitment so the 6 digits can't be found by trying
 *   keys: the Vita commits to its key before it sees the PC's nonce.
 *   NET_PAIR_START   PC -> Vita: struct net_pair_start (its key PKa).
 *                    Taken only while the app's idle screen shows.
 *   NET_PAIR_COMMIT  Vita -> PC: PKb and H(PKb | PKa | Nb).
 *   NET_PAIR_NONCE   PC -> Vita: Na.
 *   NET_PAIR_REVEAL  Vita -> PC: Nb. The PC checks the commitment.
 *       Both now have code = (first 8 bytes of H(PKa | PKb | Na | Nb), a
 *       little-endian u64) mod 1000000, and K = BLAKE2b-256(key = the
 *       X25519 secret, "VitaSync pair" | PKa | PKb | Na | Nb). The Vita
 *       shows the code; the user types it on the PC, which compares.
 *   NET_PAIR_CONFIRM PC -> Vita, when the code matched:
 *                    MAC(K, "pc" | pc_id | vita_id). The Vita then asks
 *                    "Pair with <name>?": cross stores the PC.
 *   NET_PAIR_DONE    Vita -> PC: MAC(K, "vita" | vita_id | pc_id). The PC
 *                    stores the Vita only then.
 *   NET_PAIR_FAIL    Vita -> PC: struct net_pair_fail.
 *   NET_PAIR_CANCEL  PC -> Vita: the user gave up (taken only from the
 *                    address that started the pairing).
 *   A datagram repeated (lost answer) gets the same answer again.
 *
 *   NET_HELLO       PC -> Vita, MAC(K): struct net_hello.
 *   NET_HELLO_OK    Vita -> PC, MAC(K) (but zeros with NET_HS_NOT_PAIRED,
 *                   since there's no K): struct net_hello_ok. Then
 *                   Ks = BLAKE2b-256(key = K, "VitaSync session" | Na | Nb |
 *                   session as a little-endian u32). A new session from the
 *                   same PC replaces the old one only once one of its
 *                   datagrams passed its MAC, so a HELLO replayed can't cut
 *                   a cast.
 *   NET_BYE         either way, MAC(Ks): the session ends.
 */

#include <stdint.h>
#include "cast_proto.h"

#define NET_PROTOCOL		1
#define NET_PORT		20000		/* 9303 is refused (EACCES): PlayStation
					 * Remote Play's 9295-9304 are kept by the
					 * system; 20000 bound in the step 0 test */
#define NET_MAGIC		0x314E5356u	/* "VSN1" */
#define NET_DGRAM_MAX		1400		/* whole datagram, MAC included */
#define NET_MAC_SIZE		16

enum net_type {
	NET_FRAG	= 0x01,
	NET_PC_STATE	= 0x02,
	NET_PROBE	= 0x10,
	NET_PAIR_START	= 0x11,
	NET_PAIR_NONCE	= 0x12,
	NET_PAIR_CONFIRM = 0x13,
	NET_HELLO	= 0x14,
	NET_BYE		= 0x15,
	NET_PAIR_CANCEL	= 0x16,

	NET_NACK	= 0x81,
	NET_REPORT	= 0x82,
	NET_INPUT	= 0x83,
	NET_ANNOUNCE	= 0x90,
	NET_PAIR_COMMIT	= 0x91,
	NET_PAIR_REVEAL	= 0x92,
	NET_PAIR_DONE	= 0x93,
	NET_PAIR_FAIL	= 0x94,
	NET_HELLO_OK	= 0x95,
	NET_BYE_VITA	= 0x96,
};

#define NET_FROM_VITA		0x80	/* types from here go Vita -> PC */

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
	/* vita_us of a REPORT, in a PC_STATE sent the moment it came (the
	 * app's round trip); 0 in the others. */
	uint64_t echo_vita_us;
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

/* ---- pairing and sessions ---- */

#define NET_ID_SIZE		8	/* pc_id, vita_id: random, made once */
#define NET_KEY_SIZE		32	/* X25519 keys, K, Ks */
#define NET_NONCE_SIZE		16
#define NET_NAME_SIZE		32	/* the PC's name, NUL-padded UTF-8 */
#define NET_PAIR_TIMEOUT_US	(120ull * 1000 * 1000)
#define NET_CODE_MOD		1000000

struct net_probe {
	uint16_t protocol;		/* NET_PROTOCOL */
	uint16_t reserved;
	uint8_t  pc_id[NET_ID_SIZE];
} __attribute__((packed));

#define NET_AN_PAIRED		0x01	/* the PROBE's pc_id is paired */
#define NET_AN_PAIRING_OPEN	0x02	/* the idle screen shows: PAIR_START taken */
#define NET_AN_BUSY		0x04	/* casting with another PC */

struct net_announce {
	uint16_t protocol;
	uint8_t  flags;			/* NET_AN_* */
	uint8_t  reserved;
	uint8_t  vita_id[NET_ID_SIZE];
	char     app[32];		/* the app's version, as struct cast_version */
} __attribute__((packed));

struct net_pair_start {
	uint16_t protocol;
	uint16_t reserved;
	uint8_t  pc_id[NET_ID_SIZE];
	uint8_t  pk[NET_KEY_SIZE];	/* PKa */
	char     name[NET_NAME_SIZE];
} __attribute__((packed));

struct net_pair_commit {
	uint8_t  vita_id[NET_ID_SIZE];
	uint8_t  pk[NET_KEY_SIZE];	/* PKb */
	uint8_t  commit[NET_KEY_SIZE];	/* H(PKb | PKa | Nb) */
} __attribute__((packed));

struct net_pair_nonce {
	uint8_t  nonce[NET_NONCE_SIZE];	/* Na (NONCE) or Nb (REVEAL) */
} __attribute__((packed));

struct net_pair_mac {
	uint8_t  mac[NET_MAC_SIZE];	/* CONFIRM, DONE */
} __attribute__((packed));

enum net_pair_reason {
	NET_PAIR_E_CODE = 1,		/* CONFIRM's MAC was wrong */
	NET_PAIR_E_REFUSED,		/* circle on the Vita */
	NET_PAIR_E_TIMEOUT,		/* NET_PAIR_TIMEOUT_US */
	NET_PAIR_E_NOT_IDLE,		/* the idle screen isn't showing */
	NET_PAIR_E_BUSY,		/* pairing with another PC */
	NET_PAIR_E_CANCELLED,		/* PAIR_CANCEL, or the idle screen left */
	NET_PAIR_E_PROTOCOL,		/* NET_PROTOCOL differs */
	NET_PAIR_E_KEY,			/* a key no X25519 secret comes from */
};

struct net_pair_fail {
	uint8_t  reason;		/* enum net_pair_reason */
	uint8_t  reserved[3];
} __attribute__((packed));

struct net_hello {
	uint16_t protocol;
	uint16_t reserved;
	uint8_t  pc_id[NET_ID_SIZE];
	uint8_t  na[NET_NONCE_SIZE];
} __attribute__((packed));

enum net_hello_status {
	NET_HS_OK = 0,			/* session open */
	NET_HS_NOT_PAIRED,		/* no K for this pc_id: pair first */
	NET_HS_BUSY,			/* casting with another PC */
	NET_HS_PROTOCOL,		/* NET_PROTOCOL differs */
};

struct net_hello_ok {
	uint16_t protocol;
	uint8_t  status;		/* enum net_hello_status */
	uint8_t  reserved;
	uint32_t session;		/* never 0 */
	uint8_t  vita_id[NET_ID_SIZE];
	uint8_t  na[NET_NONCE_SIZE];	/* the HELLO's, echoed */
	uint8_t  nb[NET_NONCE_SIZE];
	struct cast_version version;	/* the app's and the plugin's */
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
_Static_assert(sizeof(struct net_probe) == 12, "net_probe size");
_Static_assert(sizeof(struct net_announce) == 44, "net_announce size");
_Static_assert(sizeof(struct net_pair_start) == 76, "net_pair_start size");
_Static_assert(sizeof(struct net_pair_commit) == 72, "net_pair_commit size");
_Static_assert(sizeof(struct net_pair_fail) == 4, "net_pair_fail size");
_Static_assert(sizeof(struct net_hello) == 28, "net_hello size");
_Static_assert(sizeof(struct net_hello_ok) == 112, "net_hello_ok size");

#endif
