/*
 * The start-up log (bootlog.h, make BOOT=1, test only).
 *
 * Events go to a RAM ring from anywhere; a thread on core 1 (the plugin's
 * others are all on core 0) appends them to the file every 20 ms, synced at
 * once, so a crash loses the last 20 to 50 ms. The thread ends 10 s after the
 * plugin took USB, and nothing is written after that. How a start ended is
 * its last line (testing/usb_starts.py reads the file):
 *
 * - "held": the 10 s went by;
 * - "going down": a restart, a power-off or a sleep was asked for. The system
 *   says so 3.6 s before USB leaves (build 108). That line is the last one:
 *   writing files later in a shutdown blocks it;
 * - anything else: the Vita crashed, or was powered off by force.
 */
#include <psp2kern/kernel/threadmgr.h>
#include <psp2kern/io/fcntl.h>
#include <psp2kern/io/stat.h>
#include <stdio.h>
#include "bootlog.h"
#include "version.h"

#define BOOT_FILE	"ur0:data/VitaSync_boot.txt"
#define BOOT_FILE_MAX	(512 * 1024)	/* then it starts again */
#define RING		256		/* a power of two */
#define FLUSH_US	(20 * 1000)
#define ALIVE_US	(100 * 1000)
#define HELD_US		(10 * 1000 * 1000)
#define LINE_MAX	96

struct boot_event {
	unsigned int us;
	const char *name;
	int value;
	volatile unsigned int seq;	/* its index + 1, once filled in */
};

static struct boot_event ring[RING];
static volatile unsigned int head;
static volatile int ended;		/* nothing more to store */
static volatile int down;
static volatile unsigned int taken_us;	/* 0: USB not taken yet */
static volatile int run;
static SceUID thread_id = -1;

static unsigned int now_us(void)
{
	return (unsigned int)ksceKernelGetSystemTimeWide();
}

void boot_ev(const char *name, int value)
{
	struct boot_event *e;
	unsigned int i;

	if (ended)
		return;
	i = __sync_fetch_and_add(&head, 1);
	e = &ring[i % RING];
	e->us = now_us();
	e->name = name;
	e->value = value;
	__atomic_store_n(&e->seq, i + 1, __ATOMIC_RELEASE);
}

void bootlog_usb_taken(void)
{
	unsigned int t = now_us();

	taken_us = t ? t : 1;
}

void bootlog_going_down(int eventid)
{
	if (down || ended)
		return;
	boot_ev("going down", eventid);
	down = 1;
}

static void append(const char *buf, int len)
{
	SceUID fd = ksceIoOpen(BOOT_FILE, SCE_O_WRONLY | SCE_O_CREAT | SCE_O_APPEND, 6);
	int st;

	if (fd < 0)
		return;
	ksceIoWrite(fd, buf, len);
	ksceIoSyncByFd(fd, &st);
	ksceIoClose(fd);
}

/* One event as a line in buf (LINE_MAX bytes free); its length. */
static int event_line(char *buf, const struct boot_event *e)
{
	/* A long name (DCALL's) is cut, not its value. */
	char name[64];
	int i;

	for (i = 0; i < (int)sizeof(name) - 1 && e->name[i]; i++)
		name[i] = e->name[i];
	name[i] = 0;
	return snprintf(buf, LINE_MAX, "%10u %s = 0x%X\n", e->us, name, e->value);
}

static int boot_thread(SceSize args, void *argp)
{
	static char buf[4096];
	unsigned int tail = 0, last_write = 0;
	int held = 0, last = 0, n;
	SceIoStat st;

	(void)args;
	(void)argp;
	ksceIoMkdir("ur0:data", 6);
	if (ksceIoGetstat(BOOT_FILE, &st) >= 0 && st.st_size > BOOT_FILE_MAX)
		ksceIoRemove(BOOT_FILE);
	n = snprintf(buf, sizeof(buf), "\n==== start, " VITASYNC_VERSION " build %d, %s %s\n",
		     VITASYNC_BUILD, __DATE__, __TIME__);

	while (!last || tail != head) {
		unsigned int t = now_us();

		if (!last) {
			last = down || !run;
			if (taken_us && t - taken_us >= HELD_US && !last)
				held = last = 1;
			if (last) {		/* only what's stored by now */
				ended = 1;
				__sync_synchronize();
			}
		}

		if (head - tail > RING) {
			n += snprintf(buf + n, sizeof(buf) - n, "%10u (%u events lost)\n",
				      t, head - tail - RING);
			tail = head - RING;
		}
		while (tail != head && n < (int)sizeof(buf) - 2 * LINE_MAX) {
			struct boot_event *e = &ring[tail % RING];

			if (__atomic_load_n(&e->seq, __ATOMIC_ACQUIRE) != tail + 1)
				break;		/* being filled in: next time */
			n += event_line(buf + n, e);
			tail++;
		}
		if (held && tail == head)
			n += snprintf(buf + n, LINE_MAX, "%10u held\n", t);
		else if (!n && taken_us && t - last_write >= ALIVE_US)
			n = snprintf(buf, sizeof(buf), "%10u alive\n", t);
		if (n) {
			append(buf, n);
			n = 0;
			last_write = t;
		}
		if (!last || tail != head)
			ksceKernelDelayThread(FLUSH_US);
	}
	return 0;
}

void bootlog_start(void)
{
	run = 1;
	thread_id = ksceKernelCreateThread("vitasync_boot", boot_thread,
					   0x3B, 0x2000, 0, 0x20000, 0);
	if (thread_id >= 0)
		ksceKernelStartThread(thread_id, 0, NULL);
}

void bootlog_stop(void)
{
	if (thread_id < 0)
		return;
	run = 0;
	ksceKernelWaitThreadEnd(thread_id, NULL, NULL);
	ksceKernelDeleteThread(thread_id);
	thread_id = -1;
}
