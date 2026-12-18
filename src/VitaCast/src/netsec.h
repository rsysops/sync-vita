#ifndef NETSEC_H
#define NETSEC_H

#include <stddef.h>
#include <stdint.h>
#include "net_proto.h"

/*
 * The cast over Wi-Fi, the Vita's side of pairing and sessions
 * (net_proto.h): answers PROBE, PAIR_*, HELLO; checks every session
 * datagram's MAC and signs the app's own. Plain C and libsodium, no Vita
 * call: the caller passes the time, where datagrams come from (an opaque
 * number, e.g. address << 16 | port), and random bytes through a callback.
 * One thread at a time (the caller locks). It also builds on the PC, where
 * testing/net_sec_test.py runs it against vitactl.py's side.
 *
 * The caller keeps the paired PCs in a file (paired.bin): netsec_init
 * reads its bytes, and when NETSEC_EV_SAVE comes back, struct
 * netsec_paired (s->paired) is what to write.
 */

#define NETSEC_PAIRED_MAX	4		/* a fifth replaces the oldest */
#define NETSEC_FILE_MAGIC	0x31505356u	/* "VSP1" */
/* Another PC's HELLO is turned away (BUSY) while the session in use took a
 * datagram this recently. */
#define NETSEC_BUSY_US		(2ull * 1000 * 1000)
#define NETSEC_REPLY_MAX	160		/* the largest answer kept to repeat */

struct netsec_pc {
	uint8_t  pc_id[NET_ID_SIZE];
	char     name[NET_NAME_SIZE];
	uint8_t  key[NET_KEY_SIZE];	/* K */
	uint32_t order;			/* 0: free; the highest was paired last */
} __attribute__((packed));

/* paired.bin, as is (little-endian, as both the Vita and the PC are). */
struct netsec_paired {
	uint32_t magic;			/* NETSEC_FILE_MAGIC */
	uint32_t next_order;
	uint8_t  vita_id[NET_ID_SIZE];
	struct netsec_pc pc[NETSEC_PAIRED_MAX];
} __attribute__((packed));

/* What happened, for the app (bits). */
#define NETSEC_EV_SHOW_CODE	0x01	/* show netsec_code() */
#define NETSEC_EV_ASK		0x02	/* ask "Pair with <netsec_pair_name()>?", then netsec_user() */
#define NETSEC_EV_PAIRED	0x04	/* back to the idle screen: paired */
#define NETSEC_EV_PAIR_FAILED	0x08	/* back to the idle screen: s->pair.reason */
#define NETSEC_EV_SESSION	0x10	/* a new session took over: reset netrx */
#define NETSEC_EV_BYE		0x20	/* the PC ended the session */
#define NETSEC_EV_SAVE		0x40	/* write s->paired to paired.bin */

enum netsec_pair_state {
	NETSEC_PAIR_NONE,
	NETSEC_PAIR_COMMITTED,		/* COMMIT sent, waiting for NONCE */
	NETSEC_PAIR_REVEALED,		/* the code shows, waiting for CONFIRM */
	NETSEC_PAIR_ASKING,		/* CONFIRM right, waiting for the user */
	NETSEC_PAIR_DONE,		/* both answer a repeated datagram again, */
	NETSEC_PAIR_FAILED,		/* until a new PAIR_START or the timeout */
};

struct netsec_session {
	uint32_t id;			/* 0: none */
	uint64_t peer;			/* where its last good datagram came from */
	uint64_t last_rx;
	uint8_t  pc_id[NET_ID_SIZE];
	uint8_t  na[NET_NONCE_SIZE];
	uint8_t  ks[NET_KEY_SIZE];
	uint32_t pc_state_pkt;		/* replays: the last PC_STATE taken */
	int      pc_state_seen;
	uint8_t  reply[NETSEC_REPLY_MAX];	/* the HELLO_OK, for a HELLO repeated */
	size_t   reply_len;
};

struct netsec_stats {
	uint32_t bad;			/* not ours, or the wrong size */
	uint32_t bad_mac;
	uint32_t replayed;		/* PC_STATE not newer than the last */
	uint32_t reflected;		/* a Vita -> PC type */
	uint32_t wrong_session;
	uint32_t not_paired;		/* HELLO from a PC not paired */
	uint32_t probes, hellos, sessions;
	uint32_t pairings, pairings_failed;
};

struct netsec {
	void (*random)(void *buf, size_t len);
	struct netsec_paired paired;
	struct cast_version version;	/* for ANNOUNCE and HELLO_OK */
	int idle;			/* the idle screen shows: pairing allowed */
	int busy;			/* a USB cast holds the stream */
	struct {
		int state;		/* enum netsec_pair_state */
		uint8_t reason;		/* enum net_pair_reason, when FAILED */
		uint64_t started, peer;
		uint8_t pc_id[NET_ID_SIZE];
		char name[NET_NAME_SIZE];
		uint8_t sk[NET_KEY_SIZE], pka[NET_KEY_SIZE], pkb[NET_KEY_SIZE];
		uint8_t na[NET_NONCE_SIZE], nb[NET_NONCE_SIZE], k[NET_KEY_SIZE];
		uint32_t code;
		uint8_t reply[NETSEC_REPLY_MAX];
		size_t reply_len;
	} pair;
	struct netsec_session cur;	/* the session in use */
	struct netsec_session next;	/* a new HELLO's, until a datagram of it passes */
	struct netsec_stats st;
};

/* file, len: paired.bin's bytes (NULL, 0: none yet). Returns NETSEC_EV_SAVE
 * when there was no valid file: a new vita_id was made. */
int netsec_init(struct netsec *s, void (*random)(void *buf, size_t len),
		const struct cast_version *version, const void *file, size_t len);

/* The idle screen shows (pairing allowed) or not. Leaving it cancels a
 * pairing, at the next netsec_tick. */
void netsec_set_idle(struct netsec *s, int idle);

/* A USB cast holds the stream (1) or not: meanwhile HELLO gets
 * NET_HS_BUSY and ANNOUNCE says NET_AN_BUSY. */
void netsec_set_busy(struct netsec *s, int busy);

/* Any datagram from the network (MAC included). Returns 1 when it is a
 * session datagram that passed every check and is the caller's to handle
 * (NET_FRAG, NET_PC_STATE): s->cur is its session. 0 otherwise (handled
 * here, or dropped and counted). When *out_len isn't 0, send out (at least
 * NET_DGRAM_MAX bytes) back to from. *events: NETSEC_EV_*. */
int netsec_receive(struct netsec *s, const void *dgram, size_t len, uint64_t from,
		   uint64_t now, void *out, size_t *out_len, int *events);

/* The user's answer to NETSEC_EV_ASK (yes: cross). Returns events; when
 * *out_len isn't 0, send out to *to. */
int netsec_user(struct netsec *s, int yes, uint64_t now, void *out, size_t *out_len,
		uint64_t *to);

/* Now and then (every 100 ms or so): a pairing given up (timeout, or the
 * idle screen left). Returns events, and maybe a datagram as netsec_user. */
int netsec_tick(struct netsec *s, uint64_t now, void *out, size_t *out_len, uint64_t *to);

/* A Vita -> PC datagram of the session in use, signed. Returns its length,
 * or 0 (no session, or too long). Send it to s->cur.peer. */
size_t netsec_seal(struct netsec *s, uint8_t type, uint8_t flags, uint32_t pkt,
		   const void *payload, size_t len, void *out);

/* The code to show (NETSEC_EV_SHOW_CODE), 0 to 999999, and the PC's name
 * (NUL-terminated). */
uint32_t netsec_code(const struct netsec *s);
const char *netsec_pair_name(const struct netsec *s);

/* Forgets a paired PC (and ends its session). Returns NETSEC_EV_SAVE, or 0
 * if it wasn't paired. */
int netsec_forget(struct netsec *s, const uint8_t pc_id[NET_ID_SIZE]);

_Static_assert(sizeof(struct netsec_pc) == 76, "netsec_pc size");
_Static_assert(sizeof(struct netsec_paired) == 320, "netsec_paired size");

#endif
