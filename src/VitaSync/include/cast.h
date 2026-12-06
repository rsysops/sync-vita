#ifndef CAST_H
#define CAST_H

#include <psp2kern/udcd.h>

/*
 * Cast (PC screen and sound to the Vita), build 138: the PC writes to the
 * plugin's vendor interface 6 (one bulk OUT endpoint, EP7). For now the
 * plugin only counts what arrives, to measure the link; the stream format
 * and the app that shows it come next.
 *
 * Counters: vendor control request CAST_REQ_STATS (bmRequestType 0xC1,
 * wIndex = CAST_INTERFACE), answered with struct cast_stats.
 * src/linux/vitactl.py reads it (keep both in step).
 */

#define CAST_PROTOCOL		0
#define CAST_REQ_STATS		0x01
#define CAST_RECV_SIZE		(256 * 1024)	/* one receive request */

struct cast_stats {
	unsigned int protocol;
	unsigned int transfers;		/* receives completed with data */
	unsigned long long bytes;
	unsigned int errors;		/* receives that failed */
	int last_error;
	unsigned int online;
	unsigned int reserved[9];
} __attribute__((packed));

_Static_assert(sizeof(struct cast_stats) == 64, "cast_stats size");

/* module_start: memory, event flag, thread. ep = the bulk OUT endpoint.
 * Returns < 0 on failure; the rest of the plugin works without. */
int cast_init(SceUdcdEndpoint *ep);

/* module_stop. */
void cast_fini(void);

/* The PC is attached and USB is ours (1), or not. Safe in USB callbacks
 * and hooks. */
void cast_set_online(int online);

/* Fills *out (for the control request). Safe in USB callbacks. */
void cast_get_stats(struct cast_stats *out);

#endif
