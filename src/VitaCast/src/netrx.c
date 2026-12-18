/* The cast over Wi-Fi, receiving side: see netrx.h. */
#include <string.h>
#include "netrx.h"

/* a comes before b, in numbers that wrap. */
static int before(uint32_t a, uint32_t b)
{
	return (int32_t)(a - b) < 0;
}

size_t netrx_mem_size(void)
{
	return (size_t)NETRX_SLOTS * CAST_MSG_MAX;
}

int netrx_init(struct netrx *rx, void *mem, size_t size)
{
	unsigned int i;

	if (size < netrx_mem_size())
		return -1;
	memset(rx, 0, sizeof(*rx));
	for (i = 0; i < NETRX_SLOTS; i++)
		rx->slot[i].buf = (unsigned char *)mem + (size_t)i * CAST_MSG_MAX;
	rx->rtt_us = NET_NACK_RETRY_MIN_US;
	return 0;
}

void netrx_set_rtt(struct netrx *rx, uint32_t rtt_us)
{
	rx->rtt_us = rtt_us;
}

/* ---- Missing datagrams: a ring, oldest (and lowest) first ---- */

static struct netrx_missing *miss_at(struct netrx *rx, unsigned int k)
{
	return &rx->missing[(rx->miss_head + k) % NETRX_MISSING_MAX];
}

static void miss_pop(struct netrx *rx)
{
	rx->miss_head = (rx->miss_head + 1) % NETRX_MISSING_MAX;
	rx->miss_count--;
}

/* Drops from the front what came after all, and what waited too long. */
static void give_up(struct netrx *rx, uint64_t now)
{
	while (rx->miss_count) {
		struct netrx_missing *m = miss_at(rx, 0);

		if (m->pending) {
			if (now - m->first_seen < NET_GIVEUP_US)
				break;
			rx->st.given_up++;
		}
		miss_pop(rx);
	}
}

/* The oldest datagram still awaited, or 0 if none. */
static struct netrx_missing *miss_first(struct netrx *rx)
{
	unsigned int k;

	for (k = 0; k < rx->miss_count; k++) {
		struct netrx_missing *m = miss_at(rx, k);

		if (m->pending)
			return m;
	}
	return 0;
}

/* Datagrams up to (not including) upto were sent: those not seen yet are
 * missing from now on. */
static void extend(struct netrx *rx, uint32_t upto, uint64_t now)
{
	uint32_t n;

	if (!before(rx->highest, upto))
		return;
	n = upto - rx->highest;
	if (n > NETRX_MISSING_MAX) {	/* far too many: only the last ones */
		rx->st.given_up += n - NETRX_MISSING_MAX;
		rx->highest = upto - NETRX_MISSING_MAX;
	}
	while (rx->highest != upto) {
		struct netrx_missing *m;

		if (rx->miss_count == NETRX_MISSING_MAX) {
			if (miss_at(rx, 0)->pending)
				rx->st.given_up++;
			miss_pop(rx);
		}
		m = miss_at(rx, rx->miss_count++);
		m->pkt = rx->highest++;
		m->pending = 1;
		m->first_seen = now;
		m->last_asked = 0;
	}
}

/* pkt came: 1 if it was awaited or new, 0 if it is a duplicate (or came
 * after being given up). */
static int take_pkt(struct netrx *rx, uint32_t pkt, uint64_t now)
{
	unsigned int k;

	if (!before(pkt, rx->highest)) {
		extend(rx, pkt, now);
		rx->highest = pkt + 1;
		return 1;
	}
	for (k = 0; k < rx->miss_count; k++) {
		struct netrx_missing *m = miss_at(rx, k);

		if (m->pkt == pkt) {
			if (!m->pending)
				return 0;
			m->pending = 0;
			rx->st.recovered++;
			return 1;
		}
		if (before(pkt, m->pkt))
			break;
	}
	return 0;
}

/* ---- Messages ---- */

static struct netrx_slot *slot_of(struct netrx *rx, uint32_t seq)
{
	unsigned int i;

	for (i = 0; i < NETRX_SLOTS; i++)
		if (rx->slot[i].used && rx->slot[i].seq == seq)
			return &rx->slot[i];
	return 0;
}

/* The slot of the lowest message after seq, or 0. */
static struct netrx_slot *slot_after(struct netrx *rx, uint32_t seq)
{
	struct netrx_slot *best = 0;
	unsigned int i;

	for (i = 0; i < NETRX_SLOTS; i++) {
		struct netrx_slot *s = &rx->slot[i];

		if (s->used && before(seq, s->seq) && (!best || before(s->seq, best->seq)))
			best = s;
	}
	return best;
}

static struct netrx_slot *slot_new(struct netrx *rx)
{
	unsigned int i;

	for (i = 0; i < NETRX_SLOTS; i++)
		if (!rx->slot[i].used)
			return &rx->slot[i];
	return 0;
}

void netrx_datagram(struct netrx *rx, const void *data, unsigned int len, uint64_t now)
{
	const unsigned char *d = data;
	struct net_hdr h;
	struct net_frag f;
	struct netrx_slot *s;
	unsigned int piece;
	uint32_t first;

	if (len < NET_HDR_SIZE)
		goto bad;
	memcpy(&h, d, sizeof(h));
	if (h.magic != NET_MAGIC || h.type != NET_FRAG)
		goto bad;
	if (h.len != len - NET_HDR_SIZE || h.len < NET_FRAG_SIZE + 1)
		goto bad;
	memcpy(&f, d + NET_HDR_SIZE, sizeof(f));
	piece = h.len - NET_FRAG_SIZE;
	if (f.frags == 0 || f.frags > NET_FRAGS_MAX || f.frag >= f.frags ||
	    piece > NET_PIECE_MAX ||
	    (f.frag + 1 < f.frags && piece != NET_PIECE_MAX) ||
	    (uint32_t)f.frag * NET_PIECE_MAX + piece > CAST_MSG_MAX)
		goto bad;
	first = h.pkt - f.frag;

	if (!take_pkt(rx, h.pkt, now)) {
		rx->st.duplicates++;
		return;
	}
	rx->st.datagrams++;
	/* Not the message's other pieces: the PC paces them, so those after
	 * this one may not have left yet. A lost last piece shows when the next
	 * datagram or NET_PC_STATE's frag_next comes. */

	if (before(f.msg_seq, rx->next_seq))
		return;		/* its message was given up meanwhile */
	s = slot_of(rx, f.msg_seq);
	if (!s) {
		s = slot_new(rx);
		if (!s) {
			rx->st.no_slot++;
			return;
		}
		{
			unsigned char *keep = s->buf;

			memset(s, 0, sizeof(*s));
			s->buf = keep;
		}
		s->used = 1;
		s->seq = f.msg_seq;
		s->first_pkt = first;
		s->vcount = f.vcount;
		s->frags = f.frags;
		s->video = !!(h.flags & NET_F_VIDEO);
	} else if (s->first_pkt != first || s->frags != f.frags || s->vcount != f.vcount) {
		goto bad;
	}
	if (s->mask & (1ull << f.frag))
		return;
	memcpy(s->buf + (size_t)f.frag * NET_PIECE_MAX, d + NET_HDR_SIZE + NET_FRAG_SIZE, piece);
	s->mask |= 1ull << f.frag;
	s->got++;
	if (f.frag + 1 == f.frags)
		s->len = (uint32_t)f.frag * NET_PIECE_MAX + piece;
	return;
bad:
	rx->st.bad++;
}

void netrx_sent_up_to(struct netrx *rx, uint32_t frag_next, uint64_t now)
{
	extend(rx, frag_next, now);
}

static uint32_t retry_us(const struct netrx *rx)
{
	uint32_t r = rx->rtt_us + rx->rtt_us / 2;

	return r > NET_NACK_RETRY_MIN_US ? r : NET_NACK_RETRY_MIN_US;
}

int netrx_nack(struct netrx *rx, uint64_t now, struct net_nack *out)
{
	uint32_t retry = retry_us(rx);
	unsigned int k;
	int n = 0;

	give_up(rx, now);
	memset(out, 0, sizeof(*out));
	for (k = 0; k < rx->miss_count; k++) {
		struct netrx_missing *m = miss_at(rx, k);
		struct net_nack_range *r;

		if (!m->pending || (m->last_asked && now - m->last_asked < retry))
			continue;
		r = n ? &out->range[n - 1] : 0;
		if (r && r->first + r->count == m->pkt && r->count < 0xFFFF) {
			r->count++;
		} else {
			if (n == NET_NACK_RANGES)
				break;
			r = &out->range[n++];
			r->first = m->pkt;
			r->count = 1;
		}
		m->last_asked = now;
		rx->st.asked++;
	}
	out->count = (uint16_t)n;
	return n;
}

/* Lost messages: counted, and handed on with the next one. */
static void count_lost(struct netrx *rx, uint32_t n)
{
	rx->gap.lost += n;
	rx->st.messages_lost += n;
}

static void slot_free(struct netrx_slot *s)
{
	s->used = 0;
}

int netrx_next(struct netrx *rx, uint64_t now, void *buf, unsigned int max,
	       struct netrx_gap *gap)
{
	for (;;) {
		struct netrx_slot *s, *later;
		struct netrx_missing *m;
		uint32_t boundary, before_it;
		int len;

		give_up(rx, now);
		s = slot_of(rx, rx->next_seq);
		if (s && s->got == s->frags) {
			/* Whole. Were VIDEO messages lost before it? */
			before_it = s->vcount - (s->video ? 1 : 0);
			if (before_it != rx->vcount_out)
				rx->gap.video_lost = 1;
			rx->vcount_out = s->vcount;
			rx->next_seq++;
			if (s->len > max) {	/* the caller's buffer is too small */
				count_lost(rx, 1);
				if (s->video)
					rx->gap.video_lost = 1;
				len = -1;
			} else {
				memcpy(buf, s->buf, s->len);
				rx->st.messages++;
				len = (int)s->len;
			}
			slot_free(s);
			if (rx->gap.video_lost)
				rx->st.video_gaps++;
			*gap = rx->gap;
			memset(&rx->gap, 0, sizeof(rx->gap));
			return len;
		}
		/* Not whole, or not seen. Could its datagrams still come? Those
		 * before the next message we know of, or before its own end. */
		later = s ? 0 : slot_after(rx, rx->next_seq);
		if (s)
			boundary = s->first_pkt + s->frags;
		else if (later)
			boundary = later->first_pkt;
		else
			return 0;	/* nothing known after it yet */
		if (before(rx->highest, boundary))
			return 0;	/* not all of it was sent yet */
		m = miss_first(rx);
		if (m && before(m->pkt, boundary))
			return 0;	/* still asked for */
		/* Given up. */
		if (s) {
			if (s->video)
				rx->gap.video_lost = 1;
			slot_free(s);
			count_lost(rx, 1);
			rx->next_seq++;
		} else {
			count_lost(rx, later->seq - rx->next_seq);
			rx->next_seq = later->seq;
		}
	}
}

uint64_t netrx_deadline(const struct netrx *rx)
{
	uint32_t retry = retry_us(rx);
	uint64_t when = UINT64_MAX;
	unsigned int k;
	int first = 1;

	for (k = 0; k < rx->miss_count; k++) {
		const struct netrx_missing *m =
			&rx->missing[(rx->miss_head + k) % NETRX_MISSING_MAX];
		uint64_t t;

		if (!m->pending)
			continue;
		if (first) {		/* the oldest: its giving up */
			t = m->first_seen + NET_GIVEUP_US;
			if (t < when)
				when = t;
			first = 0;
		}
		t = m->last_asked ? m->last_asked + retry : m->first_seen;
		if (t < when)
			when = t;
	}
	return when;
}

void netrx_get_stats(const struct netrx *rx, struct netrx_stats *out)
{
	*out = rx->st;
}
