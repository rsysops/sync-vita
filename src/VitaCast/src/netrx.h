#ifndef NETRX_H
#define NETRX_H

#include <stddef.h>
#include <stdint.h>
#include "net_proto.h"

/*
 * The cast over Wi-Fi, receiving side: FRAG datagrams in, whole cast
 * messages out, in order, with NACKs for what is missing (net_proto.h).
 * Plain C, no Vita call: the caller passes the time and the memory, and
 * one thread at a time calls these (the caller locks). It also builds on
 * the PC, where testing/net_proto_test.py runs it against vitactl.py's
 * sender through a lossy link.
 *
 * Messages come out in seq order. One that lacks a piece holds those after
 * it until the piece comes, or until it is given up (NET_GIVEUP_US after the
 * piece was first missed): then it counts as lost, and the next message out
 * says how many were lost before it and whether a VIDEO one was among them.
 */

#define NETRX_SLOTS		12		/* messages being put together */
#define NETRX_MISSING_MAX	512		/* datagrams missing at once */

struct netrx_gap {
	uint32_t lost;		/* messages given up just before this one */
	uint32_t video_lost;	/* 1: a VIDEO message among them */
};

struct netrx_stats {
	uint32_t datagrams, duplicates, asked, recovered, given_up;
	uint32_t messages, messages_lost, video_gaps;
	uint32_t bad;		/* not a FRAG this receiver can take */
	uint32_t no_slot;	/* pieces dropped: every slot in use */
};

struct netrx_slot {
	int used;
	uint32_t seq;		/* msg_seq */
	uint32_t first_pkt;	/* pkt of piece 0 */
	uint32_t vcount;
	uint16_t frags, got;
	uint64_t mask;		/* pieces here */
	uint32_t len;		/* known once the last piece came; 0 before */
	int video;
	unsigned char *buf;	/* CAST_MSG_MAX bytes */
};

struct netrx_missing {
	uint32_t pkt;
	int pending;		/* 0: came after all (left in place, skipped) */
	uint64_t first_seen, last_asked;
};

struct netrx {
	struct netrx_slot slot[NETRX_SLOTS];
	/* Missing FRAG numbers, oldest first: they are noticed in pkt order,
	 * so the oldest is also the lowest, and they are given up in order. */
	struct netrx_missing missing[NETRX_MISSING_MAX];
	unsigned int miss_head, miss_count;
	uint32_t highest;	/* the pkt after the highest known to be sent */
	uint32_t next_seq;	/* the message to hand on next */
	int started;		/* next_seq is known (first piece seen) */
	uint32_t vcount_out;	/* VIDEO messages handed on or lost, as counted */
	struct netrx_gap gap;	/* lost since the last message handed on */
	uint32_t rtt_us;
	struct netrx_stats st;
};

/* The memory init needs: NETRX_SLOTS messages of CAST_MSG_MAX. */
size_t netrx_mem_size(void);

/* A new session: FRAG numbers start at 0. mem: netrx_mem_size() bytes,
 * kept until the end. Returns 0, or -1 if size is too small. */
int netrx_init(struct netrx *rx, void *mem, size_t size);

/* The round trip, for asking again (default: NET_NACK_RETRY_MIN_US). */
void netrx_set_rtt(struct netrx *rx, uint32_t rtt_us);

/* A datagram whose MAC was checked: struct net_hdr and its payload, MAC
 * left out (len counts only those). Takes NET_FRAG; ignores other types. */
void netrx_datagram(struct netrx *rx, const void *data, unsigned int len, uint64_t now);

/* NET_PC_STATE's frag_next: FRAG datagrams up to there were sent. */
void netrx_sent_up_to(struct netrx *rx, uint32_t frag_next, uint64_t now);

/* What to ask for again now, in *out. Returns its range count (0: send no
 * NACK). Gives up what waited too long first. */
int netrx_nack(struct netrx *rx, uint64_t now, struct net_nack *out);

/* The next whole message (struct cast_msg_hdr and payload) into buf.
 * Returns its length, 0 if none is ready, -1 if it doesn't fit max (it is
 * then dropped and counted lost). *gap: what was lost just before it. */
int netrx_next(struct netrx *rx, uint64_t now, void *buf, unsigned int max,
	       struct netrx_gap *gap);

/* When to call netrx_nack / netrx_next again at the latest, even if nothing
 * comes; UINT64_MAX: only when something comes. */
uint64_t netrx_deadline(const struct netrx *rx);

void netrx_get_stats(const struct netrx *rx, struct netrx_stats *out);

#endif
