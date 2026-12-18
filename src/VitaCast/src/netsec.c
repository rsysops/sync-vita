/*
 * The cast over Wi-Fi: pairing and sessions, the Vita's side (netsec.h,
 * net_proto.h). X25519 and BLAKE2b come from libsodium (vitasdk has it).
 */

#include <string.h>
#include <sodium.h>
#include "netsec.h"

#define H_SIZE		32	/* H(x): BLAKE2b-256 */

static const char PAIR_LABEL[] = "VitaSync pair";
static const char SESSION_LABEL[] = "VitaSync session";

/* ---- helpers ---- */

static void hash(uint8_t *out, size_t out_len, const void *msg, size_t len,
		 const uint8_t *key)
{
	crypto_generichash_blake2b(out, out_len, msg, len, key, key ? NET_KEY_SIZE : 0);
}

/* A datagram: header, payload, then MAC(key, both), or zeros without key. */
static size_t build(void *out, uint8_t type, uint8_t flags, uint32_t session, uint32_t pkt,
		    const void *payload, size_t len, const uint8_t *key)
{
	struct net_hdr h;
	uint8_t *o = out;

	if (len > NET_PAYLOAD_MAX)
		return 0;
	h.magic = NET_MAGIC;
	h.type = type;
	h.flags = flags;
	h.len = (uint16_t)len;
	h.session = session;
	h.pkt = pkt;
	memcpy(o, &h, sizeof(h));
	if (len)
		memcpy(o + sizeof(h), payload, len);
	if (key)
		hash(o + sizeof(h) + len, NET_MAC_SIZE, o, sizeof(h) + len, key);
	else
		memset(o + sizeof(h) + len, 0, NET_MAC_SIZE);
	return sizeof(h) + len + NET_MAC_SIZE;
}

/* The MAC at the end of a datagram, checked in constant time. */
static int mac_ok(const uint8_t *d, size_t len, const uint8_t *key)
{
	uint8_t mac[NET_MAC_SIZE];

	hash(mac, sizeof(mac), d, len - NET_MAC_SIZE, key);
	return sodium_memcmp(mac, d + len - NET_MAC_SIZE, NET_MAC_SIZE) == 0;
}

static int newer(uint32_t a, uint32_t b)
{
	return (int32_t)(a - b) > 0;
}

static struct netsec_pc *find_pc(struct netsec *s, const uint8_t *pc_id)
{
	for (int i = 0; i < NETSEC_PAIRED_MAX; i++)
		if (s->paired.pc[i].order &&
		    memcmp(s->paired.pc[i].pc_id, pc_id, NET_ID_SIZE) == 0)
			return &s->paired.pc[i];
	return NULL;
}

static int pairing(const struct netsec *s)
{
	return s->pair.state == NETSEC_PAIR_COMMITTED || s->pair.state == NETSEC_PAIR_REVEALED ||
	       s->pair.state == NETSEC_PAIR_ASKING;
}

static void wipe_secrets(struct netsec *s)
{
	sodium_memzero(s->pair.sk, sizeof(s->pair.sk));
	sodium_memzero(s->pair.k, sizeof(s->pair.k));
}

static void end_session(struct netsec_session *se)
{
	sodium_memzero(se, sizeof(*se));
}

/* Keeps an answer, to send again when the same datagram comes again. */
static size_t keep_reply(uint8_t *keep, size_t *keep_len, const void *out, size_t len)
{
	if (len <= NETSEC_REPLY_MAX) {
		memcpy(keep, out, len);
		*keep_len = len;
	}
	return len;
}

static size_t again(const uint8_t *keep, size_t keep_len, void *out)
{
	memcpy(out, keep, keep_len);
	return keep_len;
}

static size_t pair_fail_to(uint8_t reason, void *out)
{
	struct net_pair_fail f = { .reason = reason };

	return build(out, NET_PAIR_FAIL, 0, 0, 0, &f, sizeof(f), NULL);
}

/* The pairing in progress fails: answer kept, secrets gone. */
static size_t pair_fail(struct netsec *s, uint8_t reason, void *out)
{
	size_t n = pair_fail_to(reason, out);

	s->pair.state = NETSEC_PAIR_FAILED;
	s->pair.reason = reason;
	s->st.pairings_failed++;
	wipe_secrets(s);
	return keep_reply(s->pair.reply, &s->pair.reply_len, out, n);
}

/* ---- init ---- */

int netsec_init(struct netsec *s, void (*random)(void *buf, size_t len),
		const struct cast_version *version, const void *file, size_t len)
{
	memset(s, 0, sizeof(*s));
	s->random = random;
	if (version)
		s->version = *version;
	s->version.app[sizeof(s->version.app) - 1] = 0;
	s->version.plugin[sizeof(s->version.plugin) - 1] = 0;
	if (file && len == sizeof(s->paired)) {
		memcpy(&s->paired, file, sizeof(s->paired));
		if (s->paired.magic == NETSEC_FILE_MAGIC) {
			for (int i = 0; i < NETSEC_PAIRED_MAX; i++) {
				struct netsec_pc *p = &s->paired.pc[i];

				p->name[NET_NAME_SIZE - 1] = 0;
				if (p->order >= s->paired.next_order)
					s->paired.next_order = p->order + 1;
			}
			return 0;
		}
	}
	memset(&s->paired, 0, sizeof(s->paired));
	s->paired.magic = NETSEC_FILE_MAGIC;
	s->paired.next_order = 1;
	s->random(s->paired.vita_id, NET_ID_SIZE);
	return NETSEC_EV_SAVE;
}

void netsec_set_idle(struct netsec *s, int idle)
{
	s->idle = idle;
}

void netsec_set_busy(struct netsec *s, int busy)
{
	s->busy = busy;
}

uint32_t netsec_code(const struct netsec *s)
{
	return s->pair.code;
}

const char *netsec_pair_name(const struct netsec *s)
{
	return s->pair.name;
}

int netsec_forget(struct netsec *s, const uint8_t pc_id[NET_ID_SIZE])
{
	struct netsec_pc *p = find_pc(s, pc_id);

	if (!p)
		return 0;
	sodium_memzero(p, sizeof(*p));
	if (s->cur.id && memcmp(s->cur.pc_id, pc_id, NET_ID_SIZE) == 0)
		end_session(&s->cur);
	if (s->next.id && memcmp(s->next.pc_id, pc_id, NET_ID_SIZE) == 0)
		end_session(&s->next);
	return NETSEC_EV_SAVE;
}

/* ---- discovery ---- */

static size_t on_probe(struct netsec *s, const uint8_t *p, size_t plen, uint64_t now, void *out)
{
	struct net_probe pr;
	struct net_announce a;

	if (plen != sizeof(pr)) {
		s->st.bad++;
		return 0;
	}
	memcpy(&pr, p, sizeof(pr));
	s->st.probes++;
	memset(&a, 0, sizeof(a));
	a.protocol = NET_PROTOCOL;
	if (find_pc(s, pr.pc_id))
		a.flags |= NET_AN_PAIRED;
	if (s->idle && !pairing(s))
		a.flags |= NET_AN_PAIRING_OPEN;
	if (s->busy || (s->cur.id && memcmp(s->cur.pc_id, pr.pc_id, NET_ID_SIZE) != 0 &&
			now - s->cur.last_rx < NETSEC_BUSY_US))
		a.flags |= NET_AN_BUSY;
	memcpy(a.vita_id, s->paired.vita_id, NET_ID_SIZE);
	memcpy(a.app, s->version.app, sizeof(a.app));
	return build(out, NET_ANNOUNCE, 0, 0, 0, &a, sizeof(a), NULL);
}

/* ---- pairing ---- */

static size_t on_pair_start(struct netsec *s, const uint8_t *p, size_t plen, uint64_t from,
			    uint64_t now, void *out)
{
	struct net_pair_start st;
	struct net_pair_commit c;
	uint8_t msg[NET_KEY_SIZE * 2 + NET_NONCE_SIZE];

	if (plen != sizeof(st)) {
		s->st.bad++;
		return 0;
	}
	memcpy(&st, p, sizeof(st));
	if (s->pair.state != NETSEC_PAIR_NONE && s->pair.peer == from &&
	    memcmp(s->pair.pka, st.pk, NET_KEY_SIZE) == 0) {
		/* The same START again: answered (COMMIT, or how it ended), or
		 * late, after the pairing went on. */
		if (s->pair.state == NETSEC_PAIR_COMMITTED || !pairing(s))
			return again(s->pair.reply, s->pair.reply_len, out);
		return 0;
	}
	if (pairing(s) && s->pair.peer != from)
		return pair_fail_to(NET_PAIR_E_BUSY, out);
	/* Else a new pairing; one of the same PC in progress goes. */
	if (st.protocol != NET_PROTOCOL)
		return pair_fail_to(NET_PAIR_E_PROTOCOL, out);
	if (!s->idle)
		return pair_fail_to(NET_PAIR_E_NOT_IDLE, out);

	wipe_secrets(s);
	memset(&s->pair, 0, sizeof(s->pair));
	s->pair.peer = from;
	s->pair.started = now;
	memcpy(s->pair.pc_id, st.pc_id, NET_ID_SIZE);
	memcpy(s->pair.name, st.name, NET_NAME_SIZE);
	s->pair.name[NET_NAME_SIZE - 1] = 0;
	memcpy(s->pair.pka, st.pk, NET_KEY_SIZE);
	s->random(s->pair.sk, NET_KEY_SIZE);
	s->random(s->pair.nb, NET_NONCE_SIZE);
	crypto_scalarmult_curve25519_base(s->pair.pkb, s->pair.sk);

	memcpy(c.vita_id, s->paired.vita_id, NET_ID_SIZE);
	memcpy(c.pk, s->pair.pkb, NET_KEY_SIZE);
	memcpy(msg, s->pair.pkb, NET_KEY_SIZE);
	memcpy(msg + NET_KEY_SIZE, s->pair.pka, NET_KEY_SIZE);
	memcpy(msg + 2 * NET_KEY_SIZE, s->pair.nb, NET_NONCE_SIZE);
	hash(c.commit, H_SIZE, msg, sizeof(msg), NULL);
	s->pair.state = NETSEC_PAIR_COMMITTED;
	return keep_reply(s->pair.reply, &s->pair.reply_len, out,
			  build(out, NET_PAIR_COMMIT, 0, 0, 0, &c, sizeof(c), NULL));
}

static size_t on_pair_nonce(struct netsec *s, const uint8_t *p, size_t plen, uint64_t from,
			    void *out, int *events)
{
	uint8_t shared[NET_KEY_SIZE], h[H_SIZE];
	uint8_t msg[sizeof(PAIR_LABEL) - 1 + 2 * NET_KEY_SIZE + 2 * NET_NONCE_SIZE];
	uint8_t *ab = msg + sizeof(PAIR_LABEL) - 1;	/* PKa | PKb | Na | Nb */
	uint64_t c = 0;

	if (plen != NET_NONCE_SIZE) {
		s->st.bad++;
		return 0;
	}
	if (s->pair.peer != from)
		return 0;
	if (s->pair.state == NETSEC_PAIR_REVEALED && memcmp(s->pair.na, p, NET_NONCE_SIZE) == 0)
		return again(s->pair.reply, s->pair.reply_len, out);
	if (s->pair.state != NETSEC_PAIR_COMMITTED)
		return 0;
	memcpy(s->pair.na, p, NET_NONCE_SIZE);
	if (crypto_scalarmult_curve25519(shared, s->pair.sk, s->pair.pka) != 0) {
		*events |= NETSEC_EV_PAIR_FAILED;
		return pair_fail(s, NET_PAIR_E_KEY, out);
	}
	memcpy(msg, PAIR_LABEL, sizeof(PAIR_LABEL) - 1);
	memcpy(ab, s->pair.pka, NET_KEY_SIZE);
	memcpy(ab + NET_KEY_SIZE, s->pair.pkb, NET_KEY_SIZE);
	memcpy(ab + 2 * NET_KEY_SIZE, s->pair.na, NET_NONCE_SIZE);
	memcpy(ab + 2 * NET_KEY_SIZE + NET_NONCE_SIZE, s->pair.nb, NET_NONCE_SIZE);
	hash(h, sizeof(h), ab, sizeof(msg) - (sizeof(PAIR_LABEL) - 1), NULL);
	for (int i = 7; i >= 0; i--)
		c = c << 8 | h[i];
	s->pair.code = (uint32_t)(c % NET_CODE_MOD);
	crypto_generichash_blake2b(s->pair.k, NET_KEY_SIZE, msg, sizeof(msg), shared,
				   sizeof(shared));
	sodium_memzero(shared, sizeof(shared));
	sodium_memzero(s->pair.sk, sizeof(s->pair.sk));

	s->pair.state = NETSEC_PAIR_REVEALED;
	*events |= NETSEC_EV_SHOW_CODE;
	return keep_reply(s->pair.reply, &s->pair.reply_len, out,
			  build(out, NET_PAIR_REVEAL, 0, 0, 0, s->pair.nb, NET_NONCE_SIZE, NULL));
}

/* MAC(K, label | first id | second id): CONFIRM ("pc") and DONE ("vita"). */
static void pair_mac(const struct netsec *s, uint8_t *mac, const char *label,
		     const uint8_t *id1, const uint8_t *id2)
{
	uint8_t msg[4 + 2 * NET_ID_SIZE];
	size_t l = strlen(label);

	memcpy(msg, label, l);
	memcpy(msg + l, id1, NET_ID_SIZE);
	memcpy(msg + l + NET_ID_SIZE, id2, NET_ID_SIZE);
	hash(mac, NET_MAC_SIZE, msg, l + 2 * NET_ID_SIZE, s->pair.k);
}

static size_t on_pair_confirm(struct netsec *s, const uint8_t *p, size_t plen, uint64_t from,
			      void *out, int *events)
{
	uint8_t mac[NET_MAC_SIZE];

	if (plen != NET_MAC_SIZE) {
		s->st.bad++;
		return 0;
	}
	if (s->pair.peer != from)
		return 0;
	if (s->pair.state == NETSEC_PAIR_DONE || s->pair.state == NETSEC_PAIR_FAILED)
		return again(s->pair.reply, s->pair.reply_len, out);
	if (s->pair.state != NETSEC_PAIR_REVEALED)
		return 0;		/* ASKING: the user hasn't answered yet */
	pair_mac(s, mac, "pc", s->pair.pc_id, s->paired.vita_id);
	if (sodium_memcmp(mac, p, NET_MAC_SIZE) != 0) {
		*events |= NETSEC_EV_PAIR_FAILED;
		return pair_fail(s, NET_PAIR_E_CODE, out);
	}
	s->pair.state = NETSEC_PAIR_ASKING;
	*events |= NETSEC_EV_ASK;
	return 0;
}

static size_t on_pair_cancel(struct netsec *s, size_t plen, uint64_t from, void *out,
			     int *events)
{
	if (plen != 0 || s->pair.peer != from || !pairing(s))
		return 0;
	*events |= NETSEC_EV_PAIR_FAILED;
	return pair_fail(s, NET_PAIR_E_CANCELLED, out);
}

int netsec_user(struct netsec *s, int yes, uint64_t now, void *out, size_t *out_len,
		uint64_t *to)
{
	struct netsec_pc *p;
	uint8_t mac[NET_MAC_SIZE];

	(void)now;
	*out_len = 0;
	if (s->pair.state != NETSEC_PAIR_ASKING)
		return 0;
	*to = s->pair.peer;
	if (!yes) {
		*out_len = pair_fail(s, NET_PAIR_E_REFUSED, out);
		return NETSEC_EV_PAIR_FAILED;
	}
	p = find_pc(s, s->pair.pc_id);
	if (!p) {
		for (int i = 0; i < NETSEC_PAIRED_MAX; i++)
			if (!p || s->paired.pc[i].order < p->order)
				p = &s->paired.pc[i];	/* a free one (0), or the oldest */
	}
	/* The PC paired again: its session's K is gone. */
	if (s->cur.id && memcmp(s->cur.pc_id, s->pair.pc_id, NET_ID_SIZE) == 0)
		end_session(&s->cur);
	if (s->next.id && memcmp(s->next.pc_id, s->pair.pc_id, NET_ID_SIZE) == 0)
		end_session(&s->next);
	if (p->order && s->cur.id && memcmp(s->cur.pc_id, p->pc_id, NET_ID_SIZE) == 0)
		end_session(&s->cur);	/* the oldest PC goes */
	memcpy(p->pc_id, s->pair.pc_id, NET_ID_SIZE);
	memcpy(p->name, s->pair.name, NET_NAME_SIZE);
	memcpy(p->key, s->pair.k, NET_KEY_SIZE);
	p->order = s->paired.next_order++;

	pair_mac(s, mac, "vita", s->paired.vita_id, s->pair.pc_id);
	*out_len = keep_reply(s->pair.reply, &s->pair.reply_len, out,
			      build(out, NET_PAIR_DONE, 0, 0, 0, mac, sizeof(mac), NULL));
	s->pair.state = NETSEC_PAIR_DONE;
	s->st.pairings++;
	wipe_secrets(s);
	return NETSEC_EV_PAIRED | NETSEC_EV_SAVE;
}

int netsec_tick(struct netsec *s, uint64_t now, void *out, size_t *out_len, uint64_t *to)
{
	*out_len = 0;
	if (s->pair.state == NETSEC_PAIR_NONE)
		return 0;
	if (now - s->pair.started < NET_PAIR_TIMEOUT_US && (s->idle || !pairing(s)))
		return 0;
	if (!pairing(s)) {
		/* DONE or FAILED kept long enough: forget it. */
		memset(&s->pair, 0, sizeof(s->pair));
		return 0;
	}
	*to = s->pair.peer;
	*out_len = pair_fail(s, s->idle ? NET_PAIR_E_TIMEOUT : NET_PAIR_E_CANCELLED, out);
	return NETSEC_EV_PAIR_FAILED;
}

/* ---- sessions ---- */

static void session_key(const uint8_t *k, struct netsec_session *se, const uint8_t *nb)
{
	uint8_t msg[sizeof(SESSION_LABEL) - 1 + 2 * NET_NONCE_SIZE + 4];
	uint8_t *m = msg;

	memcpy(m, SESSION_LABEL, sizeof(SESSION_LABEL) - 1);
	m += sizeof(SESSION_LABEL) - 1;
	memcpy(m, se->na, NET_NONCE_SIZE);
	m += NET_NONCE_SIZE;
	memcpy(m, nb, NET_NONCE_SIZE);
	m += NET_NONCE_SIZE;
	for (int i = 0; i < 4; i++)
		*m++ = (uint8_t)(se->id >> (8 * i));
	hash(se->ks, NET_KEY_SIZE, msg, sizeof(msg), k);
}

static size_t on_hello(struct netsec *s, const uint8_t *d, size_t len, uint64_t from,
		       uint64_t now, void *out)
{
	const size_t plen = len - NET_HDR_SIZE - NET_MAC_SIZE;
	struct net_hello h;
	struct net_hello_ok ok;
	struct netsec_pc *pc;
	struct netsec_session *se = &s->next;
	uint8_t nb[NET_NONCE_SIZE];

	if (plen != sizeof(h)) {
		s->st.bad++;
		return 0;
	}
	memcpy(&h, d + NET_HDR_SIZE, sizeof(h));
	memset(&ok, 0, sizeof(ok));
	ok.protocol = NET_PROTOCOL;
	memcpy(ok.vita_id, s->paired.vita_id, NET_ID_SIZE);
	memcpy(ok.na, h.na, NET_NONCE_SIZE);
	pc = find_pc(s, h.pc_id);
	if (!pc) {
		s->st.not_paired++;
		ok.status = NET_HS_NOT_PAIRED;
		return build(out, NET_HELLO_OK, 0, 0, 0, &ok, sizeof(ok), NULL);
	}
	if (!mac_ok(d, len, pc->key)) {
		s->st.bad_mac++;
		return 0;
	}
	s->st.hellos++;
	/* The same HELLO again: its answer was lost. */
	if (s->next.id && memcmp(s->next.pc_id, h.pc_id, NET_ID_SIZE) == 0 &&
	    memcmp(s->next.na, h.na, NET_NONCE_SIZE) == 0)
		return again(s->next.reply, s->next.reply_len, out);
	if (s->cur.id && memcmp(s->cur.pc_id, h.pc_id, NET_ID_SIZE) == 0 &&
	    memcmp(s->cur.na, h.na, NET_NONCE_SIZE) == 0)
		return again(s->cur.reply, s->cur.reply_len, out);

	if (h.protocol != NET_PROTOCOL) {
		ok.status = NET_HS_PROTOCOL;
		return build(out, NET_HELLO_OK, 0, 0, 0, &ok, sizeof(ok), pc->key);
	}
	if (s->busy || (s->cur.id && memcmp(s->cur.pc_id, h.pc_id, NET_ID_SIZE) != 0 &&
			now - s->cur.last_rx < NETSEC_BUSY_US)) {
		ok.status = NET_HS_BUSY;
		return build(out, NET_HELLO_OK, 0, 0, 0, &ok, sizeof(ok), pc->key);
	}

	end_session(se);
	do
		s->random(&se->id, sizeof(se->id));
	while (se->id == 0 || se->id == s->cur.id);
	s->random(nb, sizeof(nb));
	se->peer = from;
	se->last_rx = now;
	memcpy(se->pc_id, h.pc_id, NET_ID_SIZE);
	memcpy(se->na, h.na, NET_NONCE_SIZE);
	session_key(pc->key, se, nb);

	ok.status = NET_HS_OK;
	ok.session = se->id;
	memcpy(ok.nb, nb, NET_NONCE_SIZE);
	ok.version = s->version;
	return keep_reply(se->reply, &se->reply_len, out,
			  build(out, NET_HELLO_OK, 0, 0, 0, &ok, sizeof(ok), pc->key));
}

/* A session datagram: FRAG, PC_STATE, BYE. Returns 1 when it's the
 * caller's. */
static int on_session(struct netsec *s, const uint8_t *d, size_t len, const struct net_hdr *h,
		      uint64_t from, uint64_t now, int *events)
{
	struct netsec_session *se;

	if (h->session && h->session == s->cur.id)
		se = &s->cur;
	else if (h->session && h->session == s->next.id)
		se = &s->next;
	else {
		s->st.wrong_session++;
		return 0;
	}
	if (!mac_ok(d, len, se->ks)) {
		s->st.bad_mac++;
		return 0;
	}
	if (h->type == NET_PC_STATE) {
		if (se->pc_state_seen && !newer(h->pkt, se->pc_state_pkt)) {
			s->st.replayed++;
			return 0;
		}
		se->pc_state_seen = 1;
		se->pc_state_pkt = h->pkt;
	}
	if (se == &s->next) {
		end_session(&s->cur);
		s->cur = s->next;
		memset(&s->next, 0, sizeof(s->next));
		se = &s->cur;
		s->st.sessions++;
		*events |= NETSEC_EV_SESSION;
	}
	se->peer = from;
	se->last_rx = now;
	if (h->type == NET_BYE) {
		end_session(se);
		*events |= NETSEC_EV_BYE;
		return 0;
	}
	return 1;
}

int netsec_receive(struct netsec *s, const void *dgram, size_t len, uint64_t from,
		   uint64_t now, void *out, size_t *out_len, int *events)
{
	const uint8_t *d = dgram;
	const uint8_t *p = d + NET_HDR_SIZE;
	struct net_hdr h;
	size_t plen;

	*out_len = 0;
	*events = 0;
	if (len < NET_HDR_SIZE + NET_MAC_SIZE || len > NET_DGRAM_MAX) {
		s->st.bad++;
		return 0;
	}
	memcpy(&h, d, sizeof(h));
	plen = len - NET_HDR_SIZE - NET_MAC_SIZE;
	if (h.magic != NET_MAGIC || h.len != plen) {
		s->st.bad++;
		return 0;
	}
	if (h.type & NET_FROM_VITA) {
		s->st.reflected++;
		return 0;
	}
	switch (h.type) {
	case NET_FRAG:
	case NET_PC_STATE:
	case NET_BYE:
		return on_session(s, d, len, &h, from, now, events);
	case NET_PROBE:
		*out_len = on_probe(s, p, plen, now, out);
		return 0;
	case NET_PAIR_START:
		*out_len = on_pair_start(s, p, plen, from, now, out);
		return 0;
	case NET_PAIR_NONCE:
		*out_len = on_pair_nonce(s, p, plen, from, out, events);
		return 0;
	case NET_PAIR_CONFIRM:
		*out_len = on_pair_confirm(s, p, plen, from, out, events);
		return 0;
	case NET_PAIR_CANCEL:
		*out_len = on_pair_cancel(s, plen, from, out, events);
		return 0;
	case NET_HELLO:
		*out_len = on_hello(s, d, len, from, now, out);
		return 0;
	default:
		s->st.bad++;
		return 0;
	}
}

size_t netsec_seal(struct netsec *s, uint8_t type, uint8_t flags, uint32_t pkt,
		   const void *payload, size_t len, void *out)
{
	if (!s->cur.id || !(type & NET_FROM_VITA))
		return 0;
	return build(out, type, flags, s->cur.id, pkt, payload, len, s->cur.ks);
}
