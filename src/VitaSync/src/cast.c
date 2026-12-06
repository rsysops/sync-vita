/*
 * Cast: what the PC writes to the cast interface (bulk OUT, EP7). Protocol
 * in include/cast.h.
 *
 * One kernel thread keeps exactly one receive queued, and queues the next
 * one when it completes. USB callbacks only record the completion and wake
 * it. As in files.c, a request structure is reused only once SceUdcd has
 * given it back: if a cancel doesn't bring it back, the thread waits for
 * the completion (or the next online change) before queueing again.
 */
#include <psp2kern/kernel/threadmgr.h>
#include <psp2kern/kernel/sysmem.h>
#include <psp2kern/kernel/cpu.h>
#include <psp2kern/udcd.h>
#include <string.h>
#include "cast.h"

#define EV_DONE		1	/* the receive completed */
#define EV_WAKE		2	/* online state changed, or exiting */

#define IDLE_TICK_US	(1000 * 1000)

static SceUdcdEndpoint *ep_out;
static SceUID mem_uid = -1;
static unsigned char *mem;
static SceUID ev_id = -1;
static SceUID thread_id = -1;

static volatile int online;
static volatile int exiting;
static volatile unsigned int online_gen;

static SceUdcdDeviceRequest req;
static volatile int owned;		/* queued at SceUdcd */
static volatile int done_rc;
static volatile unsigned int done_len;

static volatile unsigned int st_transfers, st_errors;
static volatile unsigned long long st_bytes;
static volatile int st_last_error;

static void on_done(SceUdcdDeviceRequest *r)
{
	done_rc = r->returnCode;
	done_len = r->transmitted;
	owned = 0;
	ksceKernelSetEventFlag(ev_id, EV_DONE);
}

static unsigned int wait_bits(unsigned int bits, unsigned int timeout_us)
{
	unsigned int seen = 0;
	SceUInt to = timeout_us;

	if (ksceKernelWaitEventFlag(ev_id, bits, SCE_EVENT_WAITOR |
				    SCE_EVENT_WAITCLEAR_PAT, &seen, &to) < 0)
		return 0;
	return seen & bits;
}

static int queue_recv(void)
{
	unsigned int seen;
	int ret;

	ksceKernelDcacheCleanInvalidateRange(mem, CAST_RECV_SIZE);
	ksceKernelPollEventFlag(ev_id, EV_DONE, SCE_EVENT_WAITOR |
				SCE_EVENT_WAITCLEAR_PAT, &seen);
	req = (SceUdcdDeviceRequest){
		.endpoint = ep_out,
		.data = mem,
		.attributes = SCE_UDCD_DEVICE_REQUEST_ATTR_PHYCONT,
		.size = CAST_RECV_SIZE,
		.isControlRequest = 0,
		.onComplete = on_done,
		.transmitted = 0,
		.returnCode = 0,
		.next = NULL,
		.unused = NULL,
		.physicalAddress = NULL
	};
	owned = 1;
	ret = ksceUdcdReqRecv(&req);
	if (ret < 0)
		owned = 0;
	return ret;
}

static int cast_thread(SceSize args, void *argp)
{
	unsigned int my_gen;

	(void)args;
	(void)argp;
	my_gen = online_gen - 1;
	while (!exiting) {
		if (!online) {
			wait_bits(EV_WAKE, IDLE_TICK_US);
			continue;
		}
		if (my_gen != online_gen) {
			/* (Re)connected: the detach cancelled our receive. If it
			 * hasn't come back yet, wait for it rather than reuse
			 * a structure SceUdcd may still hold. */
			if (owned) {
				wait_bits(EV_DONE | EV_WAKE, IDLE_TICK_US);
				if (owned)
					continue;
			}
			my_gen = online_gen;
		}
		if (!owned) {
			int ret = queue_recv();

			if (ret < 0) {
				st_errors++;
				st_last_error = ret;
				wait_bits(EV_WAKE, 100 * 1000);
				continue;
			}
		}
		if (!(wait_bits(EV_DONE | EV_WAKE, IDLE_TICK_US) & EV_DONE))
			continue;
		if (my_gen != online_gen)
			continue;	/* cancelled by a detach: not counted */
		if (done_rc < 0) {
			st_errors++;
			st_last_error = done_rc;
			continue;
		}
		st_transfers++;
		st_bytes += done_len;
	}
	return 0;
}

int cast_init(SceUdcdEndpoint *ep)
{
	SceKernelAllocMemBlockKernelOpt opt;
	int ret;

	ep_out = ep;

	memset(&opt, 0, sizeof(opt));
	opt.size = sizeof(opt);
	opt.attr = SCE_KERNEL_ALLOC_MEMBLOCK_ATTR_PHYCONT |
		   SCE_KERNEL_ALLOC_MEMBLOCK_ATTR_HAS_ALIGNMENT;
	opt.alignment = 4 * 1024;
	mem_uid = ksceKernelAllocMemBlock("vitasync_cast", 0x10208006,
					  CAST_RECV_SIZE, &opt);
	if (mem_uid < 0)
		return mem_uid;
	ret = ksceKernelGetMemBlockBase(mem_uid, (void **)&mem);
	if (ret < 0)
		goto err_mem;

	ev_id = ksceKernelCreateEventFlag("vitasync_cast_ev", 0, 0, NULL);
	if (ev_id < 0) {
		ret = ev_id;
		goto err_mem;
	}

	/* Below uvc_thread (0x3C) and the sound threads, above files (0x60):
	 * a cast stream is live, a file copy can wait. */
	thread_id = ksceKernelCreateThread("vitasync_cast", cast_thread,
					   0x50, 0x2000, 0, 0x10000, 0);
	if (thread_id < 0) {
		ret = thread_id;
		goto err_ev;
	}
	ret = ksceKernelStartThread(thread_id, 0, NULL);
	if (ret < 0)
		goto err_thread;
	return 0;

err_thread:
	ksceKernelDeleteThread(thread_id);
	thread_id = -1;
err_ev:
	ksceKernelDeleteEventFlag(ev_id);
	ev_id = -1;
err_mem:
	ksceKernelFreeMemBlock(mem_uid);
	mem_uid = -1;
	mem = NULL;
	return ret;
}

void cast_fini(void)
{
	if (thread_id >= 0) {
		exiting = 1;
		cast_set_online(0);
		ksceKernelWaitThreadEnd(thread_id, NULL, NULL);
		ksceKernelDeleteThread(thread_id);
		thread_id = -1;
	}
	if (ev_id >= 0) {
		ksceKernelDeleteEventFlag(ev_id);
		ev_id = -1;
	}
	if (mem_uid >= 0) {
		ksceKernelFreeMemBlock(mem_uid);
		mem_uid = -1;
		mem = NULL;
	}
}

void cast_set_online(int on)
{
	if (ev_id < 0)
		return;
	if (!on && online)
		ksceUdcdReqCancelAll(ep_out);
	online = on ? 1 : 0;
	online_gen++;
	ksceKernelSetEventFlag(ev_id, EV_WAKE);
}

void cast_get_stats(struct cast_stats *out)
{
	memset(out, 0, sizeof(*out));
	out->protocol = CAST_PROTOCOL;
	out->transfers = st_transfers;
	out->bytes = st_bytes;
	out->errors = st_errors;
	out->last_error = st_last_error;
	out->online = online;
}
