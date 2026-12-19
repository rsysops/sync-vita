/* The cast over Wi-Fi, the app's network side: see net.h. */
#include <psp2/io/fcntl.h>
#include <psp2/io/stat.h>
#include <psp2/kernel/rng.h>
#include <psp2/kernel/sysmem.h>
#include <psp2/kernel/threadmgr.h>
#include <psp2/net/net.h>
#include <psp2/net/netctl.h>
#include <psp2/sysmodule.h>
#include <sodium.h>
#include <stddef.h>
#include <stdio.h>
#include <string.h>
#include "live.h"
#include "log.h"
#include "net.h"
#include "netrx.h"
#include "screen.h"

#define DATA_DIR	"ux0:data/VitaSyncCast"
#define PAIRED_FILE	DATA_DIR "/paired.bin"
#define PAIRED_TMP	DATA_DIR "/paired.tmp"
#define NET_MEM		(1024 * 1024)		/* sceNetInit's pool */
#define RCVBUF		(512 * 1024)		/* a keyframe and more */
#define RECV_WAIT_US	(5 * 1000)		/* the thread's timers' grain */
#define TICK_US		(100 * 1000)		/* netsec_tick, idle */
#define STATUS_US	(1000 * 1000)		/* the Wi-Fi's state */
#define REOPEN_US	(1000 * 1000)
#define ERRORS_REOPEN	20			/* receive errors in a row */

static int ready;
static SceUID mem_uid = -1, rx_uid = -1;
static SceUID lock = -1, msg_sema = -1, thread = -1;
static int sock = -1;
static volatile int quit;

/* With the lock. */
static struct netsec sec;
static struct netrx rx;
static void *rx_mem;
static size_t rx_size;
static int restart_pending;		/* a new session: the next message says so */
static int wheel_fine;
static volatile uint32_t best_rtt;	/* of the session, us; 0: none yet */
static uint32_t report_pkt, input_seq, nack_pkt;
static int wifi_on;
static char wifi_ip[16];
static struct net_pair_view view;
static SceUInt64 result_until;
static int save_pending;
static struct netsec_paired to_save;
static uint32_t send_errors;

/* The reader's own (net_next). */
static unsigned char msg[CAST_MSG_MAX];

/* ---- random bytes: the Vita's, for netsec and libsodium ---- */

static void vita_random(void *buf, size_t len)
{
	unsigned char *p = buf;

	while (len) {
		size_t n = len > 64 ? 64 : len;		/* its most a call */

		sceKernelGetRandomNumber(p, n);
		p += n;
		len -= n;
	}
}

static const char *rb_name(void)
{
	return "sceKernelGetRandomNumber";
}

static uint32_t rb_random(void)
{
	uint32_t v;

	vita_random(&v, sizeof(v));
	return v;
}

static void rb_buf(void * const buf, const size_t size)
{
	vita_random(buf, size);
}

static randombytes_implementation rb_impl = {
	.implementation_name = rb_name,
	.random = rb_random,
	.buf = rb_buf,
};

/* ---- helpers ---- */

static void take(void)
{
	sceKernelLockMutex(lock, 1, NULL);
}

static void give(void)
{
	sceKernelUnlockMutex(lock, 1);
}

/* netsec's "from": the address and the port as they come (network order). */
static uint64_t peer_key(const SceNetSockaddrIn *a)
{
	return (uint64_t)a->sin_addr.s_addr << 16 | a->sin_port;
}

static void peer_addr(uint64_t key, SceNetSockaddrIn *a)
{
	memset(a, 0, sizeof(*a));
	a->sin_len = sizeof(*a);
	a->sin_family = SCE_NET_AF_INET;
	a->sin_addr.s_addr = (uint32_t)(key >> 16);
	a->sin_port = (uint16_t)key;
}

static void peer_text(uint64_t key, char *out, unsigned int size)
{
	SceNetSockaddrIn a;

	peer_addr(key, &a);
	if (!sceNetInetNtop(SCE_NET_AF_INET, &a.sin_addr, out, size))
		snprintf(out, size, "?");
}

/* With the lock. */
static void send_to(uint64_t key, const void *data, size_t len)
{
	SceNetSockaddrIn a;

	if (sock < 0 || !len)
		return;
	peer_addr(key, &a);
	if (sceNetSendto(sock, data, len, 0, (const SceNetSockaddr *)&a, sizeof(a)) < 0)
		send_errors++;
}

/* A datagram of the session, signed, to its PC (lock held). */
static void send_session(uint8_t type, uint32_t pkt, const void *payload, size_t len)
{
	uint8_t out[NET_DGRAM_MAX];
	size_t n = netsec_seal(&sec, type, 0, pkt, payload, len, out);

	if (n)
		send_to(sec.cur.peer, out, n);
}

static void log_counters(const char *why)
{
	struct netrx_stats r;

	netrx_get_stats(&rx, &r);
	log_line("Wi-Fi %s: %u datagrams (%u twice), %u asked again, %u recovered, %u given up; "
		 "%u messages, %u lost (%u with video); refused: %u bad, %u bad MAC, "
		 "%u replayed, %u reflected, %u wrong session; %u sends failed",
		 why, r.datagrams, r.duplicates, r.asked, r.recovered, r.given_up, r.messages,
		 r.messages_lost, r.video_gaps, sec.st.bad, sec.st.bad_mac, sec.st.replayed,
		 sec.st.reflected, sec.st.wrong_session, send_errors);
}

static const char *reason_text(int r)
{
	switch (r) {
	case NET_PAIR_E_CODE: return "wrong code";
	case NET_PAIR_E_REFUSED: return "refused";
	case NET_PAIR_E_TIMEOUT: return "timeout";
	case NET_PAIR_E_NOT_IDLE: return "not on the idle screen";
	case NET_PAIR_E_BUSY: return "busy";
	case NET_PAIR_E_CANCELLED: return "cancelled";
	case NET_PAIR_E_PROTOCOL: return "another protocol";
	case NET_PAIR_E_KEY: return "bad key";
	default: return "?";
	}
}

/* What netsec says happened (lock held). */
static void on_events(int ev, uint64_t now)
{
	char who[16];

	if (ev & NETSEC_EV_SESSION) {
		if (rx_mem)
			netrx_init(&rx, rx_mem, rx_size);
		report_pkt = input_seq = nack_pkt = 0;
		wheel_fine = 0;
		best_rtt = 0;
		restart_pending = 1;
		peer_text(sec.cur.peer, who, sizeof(who));
		log_line("Wi-Fi: session %08X from %s", (unsigned int)sec.cur.id, who);
	}
	if (ev & NETSEC_EV_BYE) {
		log_counters("session ended (BYE)");
	}
	if (ev & NETSEC_EV_SHOW_CODE) {
		view.show = NET_PAIR_SHOW_CODE;
		view.code = netsec_code(&sec);
		snprintf(view.name, sizeof(view.name), "%s", netsec_pair_name(&sec));
		view.gen++;
		log_line("pairing: code shown, for %s", view.name);
	}
	if (ev & NETSEC_EV_ASK) {
		view.show = NET_PAIR_SHOW_ASK;
		view.gen++;
		log_line("pairing: the code matched, asking the user");
	}
	if (ev & NETSEC_EV_PAIRED) {
		view.show = NET_PAIR_SHOW_DONE;
		view.gen++;
		result_until = now + NET_PAIR_RESULT_US;
		log_line("pairing: paired with %s", view.name);
	}
	if (ev & NETSEC_EV_PAIR_FAILED) {
		view.show = NET_PAIR_SHOW_FAILED;
		view.reason = sec.pair.reason;
		view.gen++;
		result_until = now + NET_PAIR_RESULT_US;
		log_line("pairing: failed (%s)", reason_text(sec.pair.reason));
	}
	if (ev & NETSEC_EV_SAVE) {
		to_save = sec.paired;
		save_pending = 1;
	}
}

/* NACK what's missing now (lock held). */
static void nack_now(uint64_t now)
{
	struct net_nack n;
	int count;

	if (!sec.cur.id || !rx_mem)
		return;
	count = netrx_nack(&rx, now, &n);
	if (count > 0)
		send_session(NET_NACK, nack_pkt++, &n,
			     offsetof(struct net_nack, range) + count * sizeof(n.range[0]));
}

/* One datagram (lock held). */
static void on_datagram(const uint8_t *d, int len, const SceNetSockaddrIn *from, uint64_t now)
{
	uint8_t out[NET_DGRAM_MAX];
	size_t out_len;
	int ev;
	int take_it = netsec_receive(&sec, d, (size_t)len, peer_key(from), now, out, &out_len,
				     &ev);
	const struct net_hdr *h = (const void *)d;

	if (out_len)
		send_to(peer_key(from), out, out_len);
	on_events(ev, now);
	if (!take_it || !rx_mem)
		return;
	if (h->type == NET_FRAG) {
		netrx_datagram(&rx, d, (unsigned int)len - NET_MAC_SIZE, now);
		sceKernelSignalSema(msg_sema, 1);
	} else if (h->type == NET_PC_STATE && h->len >= sizeof(struct net_pc_state)) {
		struct net_pc_state st;

		memcpy(&st, d + NET_HDR_SIZE, sizeof(st));
		netrx_sent_up_to(&rx, st.frag_next, now);
		if (st.echo_vita_us && st.echo_vita_us <= now &&
		    now - st.echo_vita_us < 1000000) {
			uint32_t rtt = (uint32_t)(now - st.echo_vita_us);

			netrx_set_rtt(&rx, rtt);
			if (rtt && (!best_rtt || rtt < best_rtt))
				best_rtt = rtt;
		}
		wheel_fine = !!(st.flags & NET_PC_WHEEL_FINE);
		sceKernelSignalSema(msg_sema, 1);
	}
}

static void save_paired(const struct netsec_paired *p)
{
	SceUID fd = sceIoOpen(PAIRED_TMP, SCE_O_WRONLY | SCE_O_CREAT | SCE_O_TRUNC, 0666);
	int n, ret;

	if (fd < 0) {
		log_line("paired.bin: open = 0x%08X", fd);
		return;
	}
	n = sceIoWrite(fd, p, sizeof(*p));
	sceIoClose(fd);
	if (n != (int)sizeof(*p)) {
		log_line("paired.bin: write = 0x%08X", n);
		return;
	}
	sceIoRemove(PAIRED_FILE);
	ret = sceIoRename(PAIRED_TMP, PAIRED_FILE);
	log_line("paired.bin written (rename = 0x%08X)", ret);
}

static int open_socket(void)
{
	static int last_err;		/* logged once, not at each retry */
	SceNetSockaddrIn a;
	int s, v, ret;

	s = sceNetSocket("vsc_net", SCE_NET_AF_INET, SCE_NET_SOCK_DGRAM, SCE_NET_IPPROTO_UDP);
	if (s < 0) {
		if (s != last_err)
			log_line("Wi-Fi: socket = 0x%08X", s);
		last_err = s;
		return s;
	}
	v = RCVBUF;
	sceNetSetsockopt(s, SCE_NET_SOL_SOCKET, SCE_NET_SO_RCVBUF, &v, sizeof(v));
	v = RECV_WAIT_US;
	sceNetSetsockopt(s, SCE_NET_SOL_SOCKET, SCE_NET_SO_RCVTIMEO, &v, sizeof(v));
	memset(&a, 0, sizeof(a));
	a.sin_len = sizeof(a);
	a.sin_family = SCE_NET_AF_INET;
	a.sin_port = sceNetHtons(NET_PORT);
	a.sin_addr.s_addr = SCE_NET_INADDR_ANY;
	ret = sceNetBind(s, (const SceNetSockaddr *)&a, sizeof(a));
	if (ret < 0) {
		if (ret != last_err)
			log_line("Wi-Fi: bind %u = 0x%08X (tried again every second)",
				 NET_PORT, ret);
		last_err = ret;
		sceNetSocketClose(s);
		return ret;
	}
	last_err = 0;
	log_line("Wi-Fi: listening on UDP %u", NET_PORT);
	return s;
}

static void status_check(void)
{
	SceNetCtlInfo info;
	int st = -1, on;
	char ip[16] = "";

	sceNetCtlInetGetState(&st);
	on = st == SCE_NETCTL_STATE_CONNECTED &&
	     sceNetCtlInetGetInfo(SCE_NETCTL_INFO_GET_IP_ADDRESS, &info) >= 0;
	if (on)
		snprintf(ip, sizeof(ip), "%s", info.ip_address);
	take();
	if (on != wifi_on || strcmp(ip, wifi_ip)) {
		log_line("Wi-Fi: %s%s", on ? "connected, " : "not connected", ip);
		wifi_on = on;
		memcpy(wifi_ip, ip, sizeof(ip));
	}
	give();
}

static int net_main(SceSize args, void *argp)
{
	static uint8_t buf[2048];
	SceUInt64 next_tick = 0, next_status = 0, reopen_at = 0;
	unsigned int errors = 0;

	(void)args;
	(void)argp;
	while (!quit) {
		SceNetSockaddrIn from;
		unsigned int fromlen = sizeof(from);
		SceUInt64 now;
		int n = -1;

		if (sock >= 0) {
			n = sceNetRecvfrom(sock, buf, sizeof(buf), 0, (SceNetSockaddr *)&from,
					   &fromlen);
			if (n < 0 && (unsigned int)n != SCE_NET_ERROR_EAGAIN) {
				/* The app back from the background, the Wi-Fi
				 * gone: a socket that only fails is opened
				 * again. */
				if (++errors == 1)
					log_line("Wi-Fi: receive = 0x%08X", n);
				if (errors >= ERRORS_REOPEN) {
					log_line("Wi-Fi: socket closed after %u errors, opened again "
						 "in 1 s", errors);
					take();
					sceNetSocketClose(sock);
					sock = -1;
					give();
					reopen_at = now_us() + REOPEN_US;
				} else {
					sceKernelDelayThread(10 * 1000);
				}
			} else {
				errors = 0;
			}
		} else {
			sceKernelDelayThread(RECV_WAIT_US);
			if (now_us() >= reopen_at) {
				int s = open_socket();

				take();
				sock = s;
				give();
				if (s < 0)
					reopen_at = now_us() + REOPEN_US;
			}
		}
		now = now_us();
		take();
		if (n >= 0)
			on_datagram(buf, n, &from, now);
		nack_now(now);
		if (now >= next_tick) {
			uint8_t out[NET_DGRAM_MAX];
			size_t out_len;
			uint64_t to;
			int ev;

			next_tick = now + TICK_US;
			netsec_set_idle(&sec, !live_streaming());
			ev = netsec_tick(&sec, now, out, &out_len, &to);
			if (out_len)
				send_to(to, out, out_len);
			on_events(ev, now);
		}
		give();
		if (save_pending) {
			struct netsec_paired p;

			take();
			p = to_save;
			save_pending = 0;
			give();
			save_paired(&p);
		}
		if (now >= next_status) {
			next_status = now + STATUS_US;
			status_check();
		}
	}
	return sceKernelExitDeleteThread(0);
}

static void *alloc(const char *name, size_t size, SceUID *uid)
{
	void *p = NULL;

	*uid = sceKernelAllocMemBlock(name, SCE_KERNEL_MEMBLOCK_TYPE_USER_RW,
				      (size + 0xFFF) & ~0xFFFu, NULL);
	if (*uid < 0)
		return NULL;
	sceKernelGetMemBlockBase(*uid, &p);
	return p;
}

static void load_paired(void)
{
	struct netsec_paired file;
	struct cast_version ver;
	struct vsc_status st;
	SceUID fd = sceIoOpen(PAIRED_FILE, SCE_O_RDONLY, 0);
	int n = 0, ev;

	if (fd >= 0) {
		n = sceIoRead(fd, &file, sizeof(file));
		sceIoClose(fd);
	}
	memset(&ver, 0, sizeof(ver));
	if (screen_plugin_status(&st) == 0) {
		ver.plugin_build = st.plugin_build;
		snprintf(ver.plugin, sizeof(ver.plugin), "%s", st.plugin);
	}
	snprintf(ver.app, sizeof(ver.app), "%s", APP_VERSION);
	ev = netsec_init(&sec, vita_random, &ver, n > 0 ? &file : NULL, n > 0 ? (size_t)n : 0);
	{
		unsigned int i, count = 0;

		for (i = 0; i < NETSEC_PAIRED_MAX; i++)
			count += sec.paired.pc[i].order != 0;
		log_line("Wi-Fi: %u PC(s) paired%s", count,
			 ev & NETSEC_EV_SAVE ? " (no paired.bin: a new Vita id)" : "");
	}
	if (ev & NETSEC_EV_SAVE)
		save_paired(&sec.paired);
}

int net_start(void)
{
	SceNetInitParam init;
	int ret;

	ret = sceSysmoduleLoadModule(SCE_SYSMODULE_NET);
	if (ret < 0) {
		log_line("no Wi-Fi cast: load NET = 0x%08X", ret);
		return ret;
	}
	init.memory = alloc("vsc_net", NET_MEM, &mem_uid);
	if (!init.memory) {
		log_line("no Wi-Fi cast: memory 0x%08X", mem_uid);
		return mem_uid < 0 ? mem_uid : -1;
	}
	init.size = NET_MEM;
	init.flags = 0;
	ret = sceNetInit(&init);
	if (ret < 0) {
		log_line("no Wi-Fi cast: sceNetInit = 0x%08X", ret);
		net_stop();
		return ret;
	}
	ret = sceNetCtlInit();
	if (ret < 0)
		log_line("Wi-Fi: sceNetCtlInit = 0x%08X", ret);
	randombytes_set_implementation(&rb_impl);
	if (sodium_init() < 0) {
		log_line("no Wi-Fi cast: sodium_init failed");
		net_stop();
		return -1;
	}
	rx_size = netrx_mem_size();
	rx_mem = alloc("vsc_netrx", rx_size, &rx_uid);
	lock = sceKernelCreateMutex("vsc_net", 0, 0, NULL);
	msg_sema = sceKernelCreateSema("vsc_net_msg", 0, 0, 1 << 20, NULL);
	if (!rx_mem || lock < 0 || msg_sema < 0) {
		log_line("no Wi-Fi cast: memory 0x%08X, lock 0x%08X, sema 0x%08X", rx_uid, lock,
			 msg_sema);
		net_stop();
		return -1;
	}
	netrx_init(&rx, rx_mem, rx_size);
	load_paired();
	sock = open_socket();		/* else the thread tries again */
	quit = 0;
	/* Above the reader (70), below the sound (64): a datagram waiting in
	 * the socket is one the reader waits for. */
	thread = sceKernelCreateThread("vsc_net", net_main, 66, 0x4000, 0, 0, NULL);
	if (thread < 0) {
		log_line("no Wi-Fi cast: thread 0x%08X", thread);
		net_stop();
		return thread;
	}
	sceKernelStartThread(thread, 0, NULL);
	ready = 1;
	return 0;
}

void net_stop(void)
{
	if (ready) {
		take();
		if (sec.cur.id) {
			send_session(NET_BYE_VITA, 0, NULL, 0);
			log_counters("at the end");
		}
		give();
	}
	ready = 0;
	quit = 1;
	if (thread >= 0)
		sceKernelWaitThreadEnd(thread, NULL, NULL);
	thread = -1;
	if (sock >= 0)
		sceNetSocketClose(sock);
	sock = -1;
	if (msg_sema >= 0)
		sceKernelDeleteSema(msg_sema);
	msg_sema = -1;
	if (lock >= 0)
		sceKernelDeleteMutex(lock);
	lock = -1;
	sodium_memzero(&sec, sizeof(sec));
	if (mem_uid >= 0) {
		sceNetCtlTerm();
		sceNetTerm();
		sceKernelFreeMemBlock(mem_uid);
	}
	mem_uid = -1;
	if (rx_uid >= 0)
		sceKernelFreeMemBlock(rx_uid);
	rx_uid = -1;
	rx_mem = NULL;
	sceSysmoduleUnloadModule(SCE_SYSMODULE_NET);
}

int net_ready(void)
{
	return ready;
}

int net_next(struct vsc_info *info, void *buf, unsigned int max, unsigned int timeout_us,
	     struct link_gap *gap)
{
	SceUInt64 end = now_us() + timeout_us;

	if (!ready)
		return -1;
	for (;;) {
		struct netrx_gap g;
		struct cast_msg_hdr h;
		SceUInt64 now = now_us();
		uint64_t deadline;
		SceUInt wait;
		int n = 0, restart = 0;

		take();
		if (sec.cur.id)
			n = netrx_next(&rx, now, msg, sizeof(msg), &g);
		deadline = netrx_deadline(&rx);
		if (n > 0) {
			restart = restart_pending;
			restart_pending = 0;
		}
		give();
		if (n > 0) {
			memcpy(&h, msg, sizeof(h) < (unsigned int)n ? sizeof(h) : (unsigned int)n);
			if (n < CAST_HDR_SIZE || h.magic != CAST_MSG_MAGIC ||
			    h.len != (uint32_t)n - CAST_HDR_SIZE) {
				log_line("Wi-Fi: not a message (%d bytes)", n);
				continue;
			}
			memset(info, 0, sizeof(*info));
			info->type = h.type;
			info->flags = h.flags;
			info->seq = h.seq;
			info->len = h.len;
			info->pts_us = h.pts_us;
			memcpy(buf, msg + CAST_HDR_SIZE, h.len < max ? h.len : max);
			gap->known = 1;
			gap->lost = g.lost;
			gap->video_lost = g.lost && g.video_lost;
			gap->restart = restart;
			return (int)(h.len < max ? h.len : max);
		}
		if (n < 0)
			continue;	/* too big: dropped, and counted lost */
		now = now_us();
		if (now >= end)
			return -1;
		wait = (SceUInt)(end - now);
		if (deadline != UINT64_MAX) {
			SceUInt d = deadline > now ? (SceUInt)(deadline - now) : 1000;

			if (d < wait)
				wait = d < 1000 ? 1000 : d;
		}
		sceKernelWaitSema(msg_sema, 1, &wait);
	}
}

int net_session(void)
{
	return ready && sec.cur.id != 0;
}

void net_peer(char *out, unsigned int size)
{
	uint64_t p = 0;

	if (ready) {
		take();
		p = sec.cur.peer;
		give();
	}
	peer_text(p, out, size);
}

void net_set_busy(int busy)
{
	if (!ready)
		return;
	take();
	netsec_set_busy(&sec, busy);
	give();
}

void net_report(struct net_report *r)
{
	struct netrx_stats s;

	if (!ready)
		return;
	take();
	if (sec.cur.id) {
		netrx_get_stats(&rx, &s);
		r->vita_us = now_us();
		r->datagrams = s.datagrams;
		r->duplicates = s.duplicates;
		r->asked = s.asked;
		r->recovered = s.recovered;
		r->given_up = s.given_up;
		r->messages = s.messages;
		r->messages_lost = s.messages_lost;
		r->video_gaps = s.video_gaps;
		send_session(NET_REPORT, report_pkt++, r, sizeof(*r));
	}
	give();
}

void net_input(struct net_input *in)
{
	if (!ready)
		return;
	take();
	if (sec.cur.id) {
		in->seq = ++input_seq;
		send_session(NET_INPUT, in->seq, in, sizeof(*in));
	}
	give();
}

unsigned int net_best_rtt_us(void)
{
	return best_rtt;
}

int net_wheel_fine(void)
{
	return wheel_fine;
}

int net_status(char ip[16])
{
	int on = 0;

	ip[0] = 0;
	if (!ready)
		return 0;
	take();
	on = wifi_on;
	memcpy(ip, wifi_ip, 16);
	give();
	return on;
}

void net_pair_view(struct net_pair_view *out)
{
	if (!ready) {
		memset(out, 0, sizeof(*out));
		return;
	}
	take();
	if ((view.show == NET_PAIR_SHOW_DONE || view.show == NET_PAIR_SHOW_FAILED) &&
	    now_us() >= result_until) {
		view.show = NET_PAIR_SHOW_NONE;
		view.gen++;
	}
	*out = view;
	give();
}

void net_pair_answer(int yes)
{
	uint8_t out[NET_DGRAM_MAX];
	size_t out_len;
	uint64_t to;
	int ev;

	if (!ready)
		return;
	take();
	ev = netsec_user(&sec, yes, now_us(), out, &out_len, &to);
	if (out_len)
		send_to(to, out, out_len);
	on_events(ev, now_us());
	give();
}
