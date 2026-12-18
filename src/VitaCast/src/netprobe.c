/*
 * Test only (./build-cast.sh NETPROBE=1): the app measures the Vita's Wi-Fi
 * for testing/wifi_probe.py instead of casting. It listens on UDP port
 * PROBE_PORT and:
 *
 *   ECHO    answers at once (round trip, and the one-way delay's floor);
 *   DATA    counts it; with PF_REPLY (the last piece of a picture) answers
 *           with when it came and how many pieces of that picture came;
 *   UPLINK  arg = every how many us to send TICK to the PC (0: stop), as the
 *           app's controls would: does traffic from the Vita keep its Wi-Fi
 *           awake?
 *   RESET   zeroes the counters.
 *   CLOCK   arg = the CPU's clock in MHz (scePowerSetArmClockFrequency).
 *   PRIO    arg = the receiving thread's priority (64 is the highest).
 *
 * Every answer carries the Vita's clock (process time, us); the PC's own
 * time comes back as it was sent. Little-endian, as on both ends.
 */
#ifdef NETPROBE

#include <psp2/ctrl.h>
#include <psp2/kernel/sysmem.h>
#include <psp2/kernel/threadmgr.h>
#include <psp2/net/net.h>
#include <psp2/net/netctl.h>
#include <psp2/power.h>
#include <psp2/sysmodule.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include "log.h"
#include "netprobe.h"
#include "screen.h"

#define PROBE_PORT	47620
#define PROBE_MAGIC	0x504E5356u	/* "VSNP" */
#define NET_MEM		(1024 * 1024)
#define RCVBUF		(512 * 1024)

enum { PT_ECHO = 1, PT_DATA = 2, PT_UPLINK = 3, PT_RESET = 4, PT_CLOCK = 5, PT_PRIO = 6,
       PT_ECHO_REPLY = 0x81, PT_DATA_REPLY = 0x82, PT_TICK = 0x83 };
#define PF_REPLY	0x01

struct probe_hdr {
	uint32_t magic;
	uint8_t  type, flags;
	uint16_t reserved;
	uint32_t seq;
	uint32_t arg;		/* DATA: the picture's number; UPLINK: interval */
	uint64_t pc_us;		/* the PC's clock when sent */
} __attribute__((packed));

struct probe_reply {
	struct probe_hdr h;	/* the packet answered, type changed */
	uint64_t vita_us;	/* when it came (TICK: when sent) */
	uint32_t received;	/* DATA packets since RESET */
	uint32_t frame_pieces;	/* DATA_REPLY: pieces of picture arg that came */
	uint64_t bytes;		/* DATA bytes since RESET */
} __attribute__((packed));

_Static_assert(sizeof(struct probe_hdr) == 24, "probe_hdr");
_Static_assert(sizeof(struct probe_reply) == 48, "probe_reply");

static int sock = -1;
static unsigned int probe_port;
static volatile int quit;
static volatile uint32_t uplink_us;
static SceNetSockaddrIn pc_addr;
static volatile int have_pc;
static volatile uint32_t received, recv_errors;
static volatile uint64_t received_bytes;

static void reply(const struct probe_hdr *h, uint8_t type, uint64_t at,
		  uint32_t pieces, const SceNetSockaddrIn *to)
{
	struct probe_reply r;

	r.h = *h;
	r.h.type = type;
	r.vita_us = at;
	r.received = received;
	r.frame_pieces = pieces;
	r.bytes = received_bytes;
	sceNetSendto(sock, &r, sizeof(r), 0, (const SceNetSockaddr *)to, sizeof(*to));
}

static int receiver(SceSize args, void *argp)
{
	static unsigned char buf[2048];
	uint32_t frame = 0xFFFFFFFFu, pieces = 0;

	(void)args;
	(void)argp;
	while (!quit) {
		SceNetSockaddrIn from;
		unsigned int fromlen = sizeof(from);
		const struct probe_hdr *h = (const void *)buf;
		int n = sceNetRecvfrom(sock, buf, sizeof(buf), 0, (SceNetSockaddr *)&from,
				       &fromlen);
		uint64_t at = now_us();

		if (n < 0) {
			if ((unsigned int)n != SCE_NET_ERROR_EAGAIN)
				recv_errors++;
			continue;
		}
		if (n < (int)sizeof(*h) || h->magic != PROBE_MAGIC)
			continue;
		switch (h->type) {
		case PT_ECHO:
			reply(h, PT_ECHO_REPLY, at, 0, &from);
			break;
		case PT_DATA:
			received++;
			received_bytes += n;
			if (h->arg != frame) {
				frame = h->arg;
				pieces = 0;
			}
			pieces++;
			if (h->flags & PF_REPLY)
				reply(h, PT_DATA_REPLY, at, pieces, &from);
			break;
		case PT_UPLINK:
			pc_addr = from;
			have_pc = 1;
			uplink_us = h->arg;
			log_line("uplink: every %u us", (unsigned int)h->arg);
			reply(h, PT_ECHO_REPLY, at, 0, &from);
			break;
		case PT_RESET:
			received = 0;
			received_bytes = 0;
			frame = 0xFFFFFFFFu;
			pieces = 0;
			log_line("reset");
			reply(h, PT_ECHO_REPLY, at, 0, &from);
			break;
		case PT_CLOCK:
			log_line("clock %u MHz = 0x%08X (now %d MHz, bus %d)",
				 (unsigned int)h->arg, scePowerSetArmClockFrequency((int)h->arg),
				 scePowerGetArmClockFrequency(), scePowerGetBusClockFrequency());
			reply(h, PT_ECHO_REPLY, at, 0, &from);
			break;
		case PT_PRIO:
			log_line("receiver priority %u = 0x%08X", (unsigned int)h->arg,
				 sceKernelChangeThreadPriority(0, (int)h->arg));
			reply(h, PT_ECHO_REPLY, at, 0, &from);
			break;
		default:
			break;
		}
	}
	return sceKernelExitDeleteThread(0);
}

static int uplink(SceSize args, void *argp)
{
	struct probe_hdr h;
	uint32_t seq = 0;

	(void)args;
	(void)argp;
	memset(&h, 0, sizeof(h));
	h.magic = PROBE_MAGIC;
	while (!quit) {
		uint32_t every = uplink_us;

		if (!every || !have_pc) {
			sceKernelDelayThread(10 * 1000);
			continue;
		}
		h.seq = seq++;
		h.arg = every;
		reply(&h, PT_TICK, now_us(), 0, &pc_addr);
		sceKernelDelayThread(every);
	}
	return sceKernelExitDeleteThread(0);
}

static int quit_held(void)
{
	static SceUInt64 since;
	SceCtrlData pad;

	memset(&pad, 0, sizeof(pad));
	sceCtrlPeekBufferPositive(0, &pad, 1);
	if ((pad.buttons & (SCE_CTRL_START | SCE_CTRL_SELECT)) !=
	    (SCE_CTRL_START | SCE_CTRL_SELECT)) {
		since = 0;
		return 0;
	}
	if (!since)
		since = now_us();
	return now_us() - since >= 1000 * 1000;
}

void netprobe_run(void)
{
	static char detail[96];
	SceNetInitParam init;
	SceNetSockaddrIn addr;
	SceNetCtlInfo info;
	SceUID mem_uid, rx = -1, tx = -1;
	void *mem;
	int ret, state = -1, v;
	SceUInt64 next_log = 0;

	ret = sceSysmoduleLoadModule(SCE_SYSMODULE_NET);
	log_line("netprobe: load NET = 0x%08X; CPU %d MHz, bus %d MHz", ret,
		 scePowerGetArmClockFrequency(), scePowerGetBusClockFrequency());
	mem_uid = sceKernelAllocMemBlock("vsc_net", SCE_KERNEL_MEMBLOCK_TYPE_USER_RW,
					 NET_MEM, NULL);
	if (mem_uid < 0) {
		log_line("netprobe: no memory 0x%08X", mem_uid);
		return;
	}
	sceKernelGetMemBlockBase(mem_uid, &mem);
	init.memory = mem;
	init.size = NET_MEM;
	init.flags = 0;
	ret = sceNetInit(&init);
	log_line("netprobe: sceNetInit = 0x%08X", ret);
	ret = sceNetCtlInit();
	log_line("netprobe: sceNetCtlInit = 0x%08X", ret);

	sock = sceNetSocket("vsc_probe", SCE_NET_AF_INET, SCE_NET_SOCK_DGRAM,
			    SCE_NET_IPPROTO_UDP);
	log_line("netprobe: socket = 0x%08X", sock);
	if (sock < 0)
		goto out;
	v = RCVBUF;
	ret = sceNetSetsockopt(sock, SCE_NET_SOL_SOCKET, SCE_NET_SO_RCVBUF, &v, sizeof(v));
	log_line("netprobe: SO_RCVBUF %d = 0x%08X", v, ret);
	v = 100 * 1000;		/* us: the receiver checks quit this often */
	sceNetSetsockopt(sock, SCE_NET_SOL_SOCKET, SCE_NET_SO_RCVTIMEO, &v, sizeof(v));
	/* Which ports the Vita lets an app bind (47620 was refused, EACCES,
	 * 2026-12-18): each is tried on a socket of its own, the first that
	 * works is kept. */
	{
		static const unsigned short ports[] = {
			PROBE_PORT, 1337, 9000, 20000, 30000, 40000, 47000, 48000,
			50000, 60000, 0
		};
		unsigned int i;
		int bound = 0;

		for (i = 0; i < sizeof(ports) / sizeof(ports[0]); i++) {
			int s = i == 0 ? sock : sceNetSocket("vsc_probe_try", SCE_NET_AF_INET,
							      SCE_NET_SOCK_DGRAM,
							      SCE_NET_IPPROTO_UDP);

			memset(&addr, 0, sizeof(addr));
			addr.sin_len = sizeof(addr);
			addr.sin_family = SCE_NET_AF_INET;
			addr.sin_port = sceNetHtons(ports[i]);
			addr.sin_addr.s_addr = SCE_NET_INADDR_ANY;
			ret = sceNetBind(s, (const SceNetSockaddr *)&addr, sizeof(addr));
			log_line("netprobe: bind %u = 0x%08X", ports[i], ret);
			if (ret >= 0 && !bound) {
				bound = ports[i];
				if (s != sock) {
					sceNetSocketClose(sock);
					sock = s;
				}
			} else if (s != sock) {
				sceNetSocketClose(s);
			}
		}
		if (!bound)
			goto out;
		probe_port = bound;
		v = RCVBUF;
		sceNetSetsockopt(sock, SCE_NET_SOL_SOCKET, SCE_NET_SO_RCVBUF, &v, sizeof(v));
		v = 100 * 1000;
		sceNetSetsockopt(sock, SCE_NET_SOL_SOCKET, SCE_NET_SO_RCVTIMEO, &v, sizeof(v));
	}

	rx = sceKernelCreateThread("vsc_probe_rx", receiver, 70, 0x4000, 0, 0, NULL);
	tx = sceKernelCreateThread("vsc_probe_tx", uplink, 70, 0x4000, 0, 0, NULL);
	if (rx >= 0)
		sceKernelStartThread(rx, 0, NULL);
	if (tx >= 0)
		sceKernelStartThread(tx, 0, NULL);

	while (!quit_held()) {
		int st = -1;

		sceNetCtlInetGetState(&st);
		if (st != state) {
			state = st;
			memset(&info, 0, sizeof(info));
			if (st == SCE_NETCTL_STATE_CONNECTED &&
			    sceNetCtlInetGetInfo(SCE_NETCTL_INFO_GET_IP_ADDRESS, &info) >= 0)
				snprintf(detail, sizeof(detail), "Wi-Fi probe: %s port %u",
					 info.ip_address, probe_port);
			else
				snprintf(detail, sizeof(detail), "Wi-Fi probe: not connected (%d)", st);
			log_line("netprobe: %s", detail);
			screen_set(SCREEN_WAITING, detail);
		}
		if (now_us() >= next_log) {
			unsigned int rssi = 0, chan = 0;

			next_log = now_us() + 5 * 1000 * 1000;
			if (sceNetCtlInetGetInfo(SCE_NETCTL_INFO_GET_RSSI_PERCENTAGE, &info) >= 0)
				rssi = info.rssi_percentage;
			if (sceNetCtlInetGetInfo(SCE_NETCTL_INFO_GET_CHANNEL, &info) >= 0)
				chan = info.channel;
			log_line("netprobe: %u received, %llu bytes, %u errors; signal %u %%, "
				 "channel %u", (unsigned int)received,
				 (unsigned long long)received_bytes, (unsigned int)recv_errors,
				 rssi, chan);
		}
		/* Awake, screen on: the probe runs with nobody touching the Vita. */
		sceKernelPowerTick(SCE_KERNEL_POWER_TICK_DISABLE_AUTO_SUSPEND);
		sceKernelPowerTick(SCE_KERNEL_POWER_TICK_DISABLE_OLED_OFF);
		screen_tick();
		sceKernelDelayThread(SCREEN_TICK_US);
	}
	quit = 1;
	if (rx >= 0)
		sceKernelWaitThreadEnd(rx, NULL, NULL);
	if (tx >= 0)
		sceKernelWaitThreadEnd(tx, NULL, NULL);
out:
	if (sock >= 0)
		sceNetSocketClose(sock);
	sceNetCtlTerm();
	sceNetTerm();
	sceKernelFreeMemBlock(mem_uid);
	sceSysmoduleUnloadModule(SCE_SYSMODULE_NET);
}

#endif
