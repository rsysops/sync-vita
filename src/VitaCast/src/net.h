#ifndef NET_H
#define NET_H

#include <stdint.h>
#include "net_proto.h"
#include "netsec.h"
#include "vsc.h"

/*
 * The cast over Wi-Fi, the app's network side (net_proto.h): one UDP
 * socket on NET_PORT and a thread that answers discovery and pairing
 * (netsec.c), checks every datagram, puts the PC's messages back together
 * (netrx.c) and asks again for what's missing. link.c takes the messages
 * (net_next) and sends the app's reports and controls (net_report,
 * net_input). Without Wi-Fi (or if anything here fails) the app works over
 * USB as before.
 */

/* Wi-Fi up and its thread running; also when the Vita isn't connected (it
 * waits). Returns 0, or < 0: no Wi-Fi cast this time (logged). */
int net_start(void);
void net_stop(void);

/* net_start worked. */
int net_ready(void);

/* What the reader needs of a gap (see live.c). */
struct link_gap {
	int known;		/* the link knows what was lost (Wi-Fi) */
	unsigned int lost;	/* messages lost just before this one */
	int video_lost;		/* and a VIDEO message was among it */
	int restart;		/* a new stream: forget the last seq */
};

/* The next message of the PC's session, as vsc_next gives one: *info and
 * the payload in buf. Returns the payload's length, or -1 if none came in
 * timeout_us. gap: what was lost before it. */
int net_next(struct vsc_info *info, void *buf, unsigned int max, unsigned int timeout_us,
	     struct link_gap *gap);

/* A session is open (a PC said HELLO and its datagrams pass). */
int net_session(void);

/* The PC of the session, as text ("192.168.1.10"), for the log. */
void net_peer(char *out, unsigned int size);

/* A USB cast holds the stream: HELLO is answered BUSY meanwhile. */
void net_set_busy(int busy);

/* To the session's PC, signed: struct net_report (the receive counters are
 * filled here) and struct net_input (its seq too). Nothing without a
 * session. */
void net_report(struct net_report *r);
void net_input(struct net_input *in);

/* The session's shortest round trip so far, in us; 0: none yet. */
unsigned int net_best_rtt_us(void);

/* The PC takes the wheel in 1/120 notch (its last PC_STATE). */
int net_wheel_fine(void);

/* The Vita's Wi-Fi: 1 and its address in ip, or 0 (off, not connected, or
 * no Wi-Fi cast). */
int net_status(char ip[16]);

/* Pairing, for the idle screen. */
enum net_pair_show {
	NET_PAIR_SHOW_NONE,
	NET_PAIR_SHOW_CODE,	/* "type this code on the PC" */
	NET_PAIR_SHOW_ASK,	/* "pair with <name>?": net_pair_answer */
	NET_PAIR_SHOW_DONE,	/* paired: shown NET_PAIR_RESULT_US */
	NET_PAIR_SHOW_FAILED,	/* reason: enum net_pair_reason */
};
#define NET_PAIR_RESULT_US	(3 * 1000 * 1000)

struct net_pair_view {
	int show;		/* enum net_pair_show */
	uint32_t code;
	char name[NET_NAME_SIZE];
	int reason;
	unsigned int gen;	/* changes whenever the rest does */
};

void net_pair_view(struct net_pair_view *out);

/* The user's answer to NET_PAIR_SHOW_ASK (yes: cross). */
void net_pair_answer(int yes);

#endif
