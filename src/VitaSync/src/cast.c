/*
 * Cast: messages the PC writes to the cast interface (bulk OUT, EP7),
 * queued for the VitaSync Cast app. Protocol in include/cast_proto.h.
 *
 * One kernel thread keeps exactly one receive queued. Each receive goes
 * into the next free slot of a FIFO of CAST_MSG_MAX slots; the app takes
 * the oldest with vsc_next(). When the FIFO is full, or no app is reading,
 * the receive goes to a scratch slot and the message is dropped: the PC's
 * writes never stall. A drop counts as "queue full" only if the app reads
 * again within APP_GONE_US; one that goes away (suspended in the
 * background, or quit) leaves a full FIFO behind, and the drops of the
 * half second before it counts as gone are "no app" too.
 *
 * Only the scratch slot is allocated at boot. The FIFO (MAX_SLOTS slots,
 * 1 MiB) is allocated the first time an app opens the stream: build 141,
 * which took 4.25 MiB at boot, stopped taiHEN from starting (henlo:
 * 0x8002D011, 2026-12-07). The thread allocates it, at vsc_open's request:
 * allocated in the app's syscall, it was the app's, and went when the app
 * was killed while a receive into it was still queued at SceUdcd; from
 * then on VitaShell's USB transfer failed (USBStor_Driver's start:
 * 0x8024410A) until a reboot, and the plugin kept using that block
 * (2026-12-16, docs/TESTING.md Y4).
 *
 * USB callbacks only record the completion and wake the thread. A request
 * structure is reused only once SceUdcd has given it back: if a detach
 * doesn't bring it back, the thread waits for it.
 *
 * Producer (the thread) and consumer (vsc_next) share the FIFO through
 * q_tail and q_head, each written by one side only.
 */
#include <psp2kern/kernel/threadmgr.h>
#include <psp2kern/kernel/sysmem.h>
#include <psp2kern/kernel/sysmem/data_transfers.h>
#include <psp2kern/kernel/cpu.h>
#include <psp2kern/ctrl.h>
#include <psp2kern/udcd.h>
#include <stddef.h>
#include <string.h>
#include "cast.h"
#include "version.h"
#include "bootlog.h"

#define EV_DONE		1	/* the receive completed */
#define EV_WAKE		2	/* online state changed, or exiting */
#define EV_ALLOC	4	/* vsc_open wants the FIFO */
#define EV_MSG		1	/* (msg_ev) a message was queued */
#define EV_ALLOCATED	2	/* (msg_ev) the thread tried to allocate it */

#define IDLE_TICK_US	(1000 * 1000)
#define APP_GONE_US	(500 * 1000)
#define NEXT_MAX_WAIT_US (1000 * 1000)
#define ALLOC_WAIT_US	(2000 * 1000)
#define VSC_E_TIMEOUT	((int)0x8001003C)	/* ETIMEDOUT: no answer */
#define MAX_SLOTS	16

static SceUdcdEndpoint *ep_out;
static SceUID scratch_uid = -1;
static unsigned char *scratch;		/* one slot, from boot */
static SceUID slots_uid = -1;
static unsigned char *volatile slots;	/* nslots slots, from the first vsc_open */
static volatile int alloc_ret;		/* the last try: 0 or < 0 */
static volatile unsigned int nslots;
static SceUID ev_id = -1;		/* thread */
static SceUID msg_ev_id = -1;		/* vsc_next */
static SceUID thread_id = -1;

static volatile int online;
static volatile int exiting;
static volatile unsigned int online_gen;

static SceUdcdDeviceRequest req;
static volatile int owned;		/* queued at SceUdcd */
static volatile int done_rc;
static volatile unsigned int done_len;

/* FIFO: slot i holds message number n with i = n % nslots. */
static volatile unsigned int q_head;	/* next to read (vsc_next) */
static volatile unsigned int q_tail;	/* next to fill (thread) */
static unsigned int slot_len[MAX_SLOTS];

static volatile int app_open;
static volatile SceInt64 app_last_call;	/* last vsc_next, system time */
static struct vsc_app_stats app_stats;
/* The version of the last app that opened the stream since boot (empty:
 * none; VSC_APP_OLDER: an app older than 1.0); kept after it quits. */
static char app_version[32];
/* The last choice in the app's menu (vsc_select): its number (low byte, 0:
 * none) and the choice, in one word so the PC never reads half of it. */
static volatile unsigned int choice;

static volatile unsigned int st_transfers, st_errors, st_bad;
static volatile unsigned int st_dropped_full, st_dropped_no_app;
/* Dropped while the FIFO was full and the app still counted as present:
 * not reported until it's known whether the app reads again within
 * APP_GONE_US ("queue full": it fell behind) or not ("no app": a reading
 * app empties the FIFO at once, so it was suspended or quit). */
static volatile unsigned int st_dropped_pending;
/* Back after APP_GONE_US away, the app first reads what the FIFO held
 * when it left (up to stale_end): a full FIFO meanwhile is its absence's
 * doing, so the drops count as "no app" (seen 2026-12-10: one "queue full"
 * in about one return out of four). */
static volatile int stale;
static volatile unsigned int stale_end;
static volatile unsigned long long st_bytes;
static volatile int st_last_error;

/* Slot i of the FIFO; nslots = the scratch slot. */
static unsigned char *slot(unsigned int i)
{
	return i < nslots ? slots + i * CAST_MSG_MAX : scratch;
}

static SceUID alloc_phycont(const char *name, SceKernelMemBlockType type,
			    unsigned int size, unsigned char **base)
{
	SceKernelAllocMemBlockKernelOpt opt;
	SceUID uid;

	memset(&opt, 0, sizeof(opt));
	opt.size = sizeof(opt);
	opt.attr = SCE_KERNEL_ALLOC_MEMBLOCK_ATTR_PHYCONT |
		   SCE_KERNEL_ALLOC_MEMBLOCK_ATTR_HAS_ALIGNMENT;
	opt.alignment = 4 * 1024;
	uid = ksceKernelAllocMemBlock(name, type, size, &opt);
	if (uid < 0)
		return uid;
	if (ksceKernelGetMemBlockBase(uid, (void **)base) < 0) {
		ksceKernelFreeMemBlock(uid);
		return -1;
	}
	return uid;
}

/* The FIFO, as many slots as the kernel gives, up to MAX_SLOTS. In the
 * thread only (see the top of the file). From the kernel's physically
 * contiguous partition first: in the kernel's root partition, where the
 * scratch slot is, 1 MiB didn't fit and the FIFO had 8 slots (2026-12-16:
 * the app, back from the background, then dropped messages for a full
 * queue; in the app's syscall the same type had come from the app's
 * memory). KERNEL_ROOT_UMAIN_NC_RW is refused (0x80024A00). */
static void alloc_slots(void)
{
	static const SceKernelMemBlockType types[] = {
		SCE_KERNEL_MEMBLOCK_TYPE_KERNEL_ROOT_PHYCONT_NC_RW,
		SCE_KERNEL_MEMBLOCK_TYPE_KERNEL_ROOT_NC_RW,
	};
	unsigned char *base = NULL;
	unsigned int n = 0, t;
	SceUID uid = -1;

	if (slots)
		return;
	for (t = 0; t < sizeof(types) / sizeof(types[0]) && uid < 0; t++) {
		for (n = MAX_SLOTS; n >= 4; n /= 2) {
			uid = alloc_phycont("vitasync_cast_q", types[t],
					    n * CAST_MSG_MAX, &base);
			if (uid >= 0)
				break;
		}
	}
	if (uid < 0) {
		alloc_ret = uid;
		return;
	}
	slots_uid = uid;
	nslots = n;
	alloc_ret = 0;
	__sync_synchronize();
	slots = base;
}

static int app_present(void)
{
	return app_open && ksceKernelGetSystemTimeWide() - app_last_call < APP_GONE_US;
}

/* Counts the pending drops as "no app" (gone) or "queue full". Called from
 * the thread, the app's syscalls and the stats request: atomic. */
static void settle_pending(int gone)
{
	unsigned int n = __sync_lock_test_and_set(&st_dropped_pending, 0);

	if (n)
		__sync_fetch_and_add(gone ? &st_dropped_no_app : &st_dropped_full, n);
}

static void on_done(SceUdcdDeviceRequest *r)
{
	done_rc = r->returnCode;
	done_len = r->transmitted;
	owned = 0;
	ksceKernelSetEventFlag(ev_id, EV_DONE);
}

static unsigned int wait_bits(SceUID ev, unsigned int bits, unsigned int timeout_us)
{
	unsigned int seen = 0;
	SceUInt to = timeout_us;

	if (ksceKernelWaitEventFlag(ev, bits, SCE_EVENT_WAITOR |
				    SCE_EVENT_WAITCLEAR_PAT, &seen, &to) < 0)
		return 0;
	return seen & bits;
}

static int queue_recv(unsigned char *buf)
{
	unsigned int seen;
	int ret;

	ksceKernelDcacheCleanInvalidateRange(buf, CAST_MSG_MAX);
	ksceKernelPollEventFlag(ev_id, EV_DONE, SCE_EVENT_WAITOR |
				SCE_EVENT_WAITCLEAR_PAT, &seen);
	req = (SceUdcdDeviceRequest){
		.endpoint = ep_out,
		.data = buf,
		.attributes = SCE_UDCD_DEVICE_REQUEST_ATTR_PHYCONT,
		.size = CAST_MSG_MAX,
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
	BOOT_EV("cast: receive queued", ret);
	if (ret < 0)
		owned = 0;
	return ret;
}

static int cast_thread(SceSize args, void *argp)
{
	unsigned int my_gen;
	int target = -1;	/* slot of the queued receive, nslots = scratch */
	int app_was = 0;	/* the app counted as present when it was queued */

	(void)args;
	(void)argp;
	my_gen = online_gen - 1;
	while (!exiting) {
		unsigned int seen;

		if (ksceKernelPollEventFlag(ev_id, EV_ALLOC, SCE_EVENT_WAITOR |
					    SCE_EVENT_WAITCLEAR_PAT, &seen) == 0) {
			alloc_slots();
			ksceKernelSetEventFlag(msg_ev_id, EV_ALLOCATED);
		}
		if (!online) {
			wait_bits(ev_id, EV_WAKE, IDLE_TICK_US);
			continue;
		}
		if (my_gen != online_gen) {
			/* (Re)connected: the detach cancelled our receive. If it
			 * hasn't come back yet, wait for it rather than reuse
			 * a structure SceUdcd may still hold. */
			if (owned) {
				wait_bits(ev_id, EV_DONE | EV_WAKE, IDLE_TICK_US);
				if (owned)
					continue;
			}
			my_gen = online_gen;
		}
		if (!owned) {
			int present = app_present();
			int ret;

			app_was = present && !stale;
			if (slots && present && q_tail - q_head < nslots)
				target = q_tail % nslots;
			else
				target = nslots;
			ret = queue_recv(slot(target));
			if (ret < 0) {
				st_errors++;
				st_last_error = ret;
				wait_bits(ev_id, EV_WAKE, 100 * 1000);
				continue;
			}
		}
		if (!(wait_bits(ev_id, EV_DONE | EV_WAKE, IDLE_TICK_US) & EV_DONE))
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
		{
			const struct cast_msg_hdr *h =
				(const struct cast_msg_hdr *)slot(target);

			ksceKernelDcacheInvalidateRange(slot(target), done_len);
			if (done_len < CAST_HDR_SIZE || h->magic != CAST_MSG_MAGIC ||
			    h->len > done_len - CAST_HDR_SIZE) {
				st_bad++;
				continue;
			}
		}
		if (target == (int)nslots) {
			/* Dropped for want of an app when the receive was
			 * queued: "no app", even if it came back since (its
			 * return mustn't make it "queue full"). */
			if (app_was && app_present() && !stale) {
				__sync_fetch_and_add(&st_dropped_pending, 1);
			} else {
				if (!app_present())
					settle_pending(1);
				__sync_fetch_and_add(&st_dropped_no_app, 1);
			}
			continue;
		}
		slot_len[target] = done_len;
		__sync_synchronize();
		q_tail = q_tail + 1;
		ksceKernelSetEventFlag(msg_ev_id, EV_MSG);
	}
	return 0;
}

int cast_init(SceUdcdEndpoint *ep)
{
	int ret = -1;

	ep_out = ep;
	nslots = 0;
	scratch_uid = alloc_phycont("vitasync_cast", SCE_KERNEL_MEMBLOCK_TYPE_KERNEL_ROOT_NC_RW,
				    CAST_MSG_MAX, &scratch);
	if (scratch_uid < 0)
		return scratch_uid;

	ev_id = ksceKernelCreateEventFlag("vitasync_cast_ev", 0, 0, NULL);
	if (ev_id < 0) {
		ret = ev_id;
		goto err_mem;
	}
	msg_ev_id = ksceKernelCreateEventFlag("vitasync_cast_msg", 0, 0, NULL);
	if (msg_ev_id < 0) {
		ret = msg_ev_id;
		goto err_ev;
	}

	/* Below uvc_thread (0x3C) and the sound threads, above files (0x60):
	 * a cast stream is live, a file copy can wait. */
	thread_id = ksceKernelCreateThread("vitasync_cast", cast_thread,
					   0x50, 0x2000, 0, 0x10000, 0);
	if (thread_id < 0) {
		ret = thread_id;
		goto err_msg_ev;
	}
	ret = ksceKernelStartThread(thread_id, 0, NULL);
	if (ret < 0)
		goto err_thread;
	return 0;

err_thread:
	ksceKernelDeleteThread(thread_id);
	thread_id = -1;
err_msg_ev:
	ksceKernelDeleteEventFlag(msg_ev_id);
	msg_ev_id = -1;
err_ev:
	ksceKernelDeleteEventFlag(ev_id);
	ev_id = -1;
err_mem:
	ksceKernelFreeMemBlock(scratch_uid);
	scratch_uid = -1;
	scratch = NULL;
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
	if (msg_ev_id >= 0) {
		ksceKernelDeleteEventFlag(msg_ev_id);
		msg_ev_id = -1;
	}
	if (ev_id >= 0) {
		ksceKernelDeleteEventFlag(ev_id);
		ev_id = -1;
	}
	if (slots_uid >= 0) {
		ksceKernelFreeMemBlock(slots_uid);
		slots_uid = -1;
		slots = NULL;
	}
	if (scratch_uid >= 0) {
		ksceKernelFreeMemBlock(scratch_uid);
		scratch_uid = -1;
		scratch = NULL;
	}
}

/* ---- Controls to the PC (vsc_input) ---- */

#define INPUT_GONE_US	(300 * 1000)

static struct vsc_input in_latest;	/* what the app last gave */
static struct vsc_input in_sent;	/* what the PC has; zeroes: unknown */
static volatile SceUInt64 in_last_call;
static volatile int in_lock;
/* The relative mouse's movement the PC hasn't had yet (vsc_input adds,
 * sending takes): pixels, and for the wheels 1/120 notch. Capped, so a
 * stalled link doesn't fling the pointer. */
static volatile int rel_dx, rel_dy, rel_wheel, rel_pan;
#define REL_CAP		2000
#define WHEEL_UNITS	120	/* per notch */
#define WHEEL_CAP	(20 * WHEEL_UNITS)
static unsigned int in_next;	/* the report looked at first: each gets its turn */
/* The motion (vsc_motion, protocol 8): sent once, the latest sample. */
static struct cast_hid_motion motion_latest;
static volatile int motion_pending;
/* The touchpad's fingers (vsc_touchpad, protocol 10): sent when they
 * differ from what the PC has, so a lifted finger always gets there.
 * tp_sent zeroed: unknown (its ID never matches). */
static struct cast_hid_touchpad tp_latest = {CAST_HID_TOUCHPAD_ID, 0, {{0}}};
static struct cast_hid_touchpad tp_sent;

/* The move that shows the PC's pointer again after a connection
 * (cast_pc_probed, cast.h). USB callbacks only set NUDGE_NONE and
 * NUDGE_PROBED; cast_input_tick and the sending take it on from there, by
 * compare and swap, so a detach meanwhile isn't undone. Not through rel_dx:
 * cast_input_tick empties that while no app is there, and a lost half would
 * leave the pointer off by one. */
#define NUDGE_US	(3 * 1000 * 1000)	/* X adds the devices within 0.1 s */
enum { NUDGE_NONE, NUDGE_PROBED, NUDGE_WAIT, NUDGE_RIGHT, NUDGE_LEFT };
static volatile int nudge;
static SceUInt64 nudge_at;	/* NUDGE_WAIT: when to start (cast_input_tick only) */

/* Everything released. The touch and the mouse keep the position the PC
 * last got: a release at 0,0 moves the PC's pointer to the top left
 * corner (build 150). */
static void input_neutral(struct vsc_input *in)
{
	memset(in, 0, sizeof(*in));
	in->pad.id = CAST_HID_GAMEPAD_ID;
	in->pad.hat = CAST_HAT_NONE;
	in->pad.lx = in->pad.ly = in->pad.rx = in->pad.ry = 128;
	in->touch.id = CAST_HID_TOUCH_ID;
	in->touch.x = in_sent.touch.x;
	in->touch.y = in_sent.touch.y;
	in->mouse.id = CAST_HID_MOUSE_ID;
	in->mouse.x = in_sent.mouse.x;
	in->mouse.y = in_sent.mouse.y;
	in->keyboard.id = CAST_HID_KEYBOARD_ID;
	in->rel.id = CAST_HID_RELMOUSE_ID;
}

/* The five reports inside struct vsc_input. */
static const struct {
	unsigned short off, len;
} in_reports[] = {
	{offsetof(struct vsc_input, pad), sizeof(struct cast_hid_gamepad)},
	{offsetof(struct vsc_input, keyboard), sizeof(struct cast_hid_keyboard)},
	{offsetof(struct vsc_input, mouse), sizeof(struct cast_hid_mouse)},
	{offsetof(struct vsc_input, touch), sizeof(struct cast_hid_touch)},
	{offsetof(struct vsc_input, rel), sizeof(struct cast_hid_relmouse)},
};
#define IN_REPORTS	(sizeof(in_reports) / sizeof(in_reports[0]))
#define IN_SLOTS	(IN_REPORTS + 3)	/* then the motion, the nudge, the touchpad */

static int clamp8(int v)
{
	return v < -127 ? -127 : v > 127 ? 127 : v;
}

static int clamp16(int v)
{
	return v < -32767 ? -32767 : v > 32767 ? 32767 : v;
}

/* A wheel's part of the next report: all of it in 1/120 notch once the PC
 * set the multiplier, else the whole notches (the rest waits). */
static int16_t wheel_out(int units, int fine)
{
	return (int16_t)clamp16(fine ? units : units / WHEEL_UNITS);
}

/* The relative mouse's next report: its buttons, and as much of the
 * movement left as one report holds. 0: nothing to send. */
static int rel_report(const struct vsc_input *want, struct cast_hid_relmouse_report *r,
		      int fine)
{
	r->id = CAST_HID_RELMOUSE_ID;
	r->buttons = want->rel.buttons;
	r->x = (int8_t)clamp8(rel_dx);
	r->y = (int8_t)clamp8(rel_dy);
	r->wheel = wheel_out(rel_wheel, fine);
	r->pan = wheel_out(rel_pan, fine);
	return r->buttons != in_sent.rel.buttons || r->x || r->y || r->wheel || r->pan;
}

/* The touch and the absolute pointer only count while pressed, and for the
 * release. Up, with the PC knowing it, a new position isn't news: sent, it
 * takes the PC's cursor there (to the top left corner after a long press
 * and the app opened again, whose positions start anew; 2026-12-19). */
static int only_moved_up(const struct vsc_input *want, unsigned int off)
{
	if (off == offsetof(struct vsc_input, touch))
		return !want->touch.tip && !in_sent.touch.tip;
	if (off == offsetof(struct vsc_input, mouse))
		return !want->mouse.buttons && !want->mouse.wheel &&
		       !in_sent.mouse.buttons;
	return 0;
}

/* One report per call at most: EP2 stays busy until the host polls it.
 * The search starts after the last report sent, so a stick moving the
 * pointer (a report every call) doesn't hold the others back. */
static void input_send_changes(const struct vsc_input *want)
{
	unsigned int k, i;

	if (__sync_val_compare_and_swap(&in_lock, 0, 1) != 0)
		return;
	if (online) {
		for (k = 0; k < IN_SLOTS; k++) {
			i = (in_next + k) % IN_SLOTS;
			if (i == IN_REPORTS) {
				if (!motion_pending)
					continue;
				if (cast_hid_send(&motion_latest, sizeof(motion_latest)) == 0)
					motion_pending = 0;
			} else if (i == IN_REPORTS + 2) {
				struct cast_hid_touchpad t = tp_latest;

				if (memcmp(&t, &tp_sent, sizeof(t)) == 0)
					continue;
				if (cast_hid_send(&t, sizeof(t)) == 0)
					tp_sent = t;
			} else if (i == IN_REPORTS + 1) {
				struct cast_hid_relmouse_report r;
				int step = nudge;

				if (step != NUDGE_RIGHT && step != NUDGE_LEFT)
					continue;
				memset(&r, 0, sizeof(r));
				r.id = CAST_HID_RELMOUSE_ID;
				r.buttons = in_sent.rel.buttons;
				r.x = step == NUDGE_RIGHT ? 1 : -1;
				if (cast_hid_send(&r, sizeof(r)) == 0)
					__sync_val_compare_and_swap(&nudge, step,
						step == NUDGE_RIGHT ? NUDGE_LEFT : NUDGE_NONE);
			} else if (in_reports[i].off == offsetof(struct vsc_input, rel)) {
				struct cast_hid_relmouse_report r;
				int fine = cast_hid_wheel_fine();
				int per = fine ? 1 : WHEEL_UNITS;

				if (!rel_report(want, &r, fine))
					continue;
				if (cast_hid_send(&r, sizeof(r)) == 0) {
					in_sent.rel.buttons = r.buttons;
					__sync_fetch_and_sub(&rel_dx, r.x);
					__sync_fetch_and_sub(&rel_dy, r.y);
					__sync_fetch_and_sub(&rel_wheel, r.wheel * per);
					__sync_fetch_and_sub(&rel_pan, r.pan * per);
				}
			} else {
				const unsigned char *w = (const unsigned char *)want + in_reports[i].off;
				unsigned char *sent = (unsigned char *)&in_sent + in_reports[i].off;

				if (memcmp(w, sent, in_reports[i].len) == 0 ||
				    only_moved_up(want, in_reports[i].off))
					continue;
				if (cast_hid_send(w, in_reports[i].len) == 0)
					memcpy(sent, w, in_reports[i].len);
			}
			in_next = i + 1;
			break;
		}
	}
	__sync_synchronize();
	in_lock = 0;
}

/* The PS button, read here in the plugin's own thread: the same read made
 * in vsc_input (the app's process) never sees it, locked or not (seen
 * 2026-12-09, build 165, which did that). Neither sees vitactl's emulated PS. */
static volatile int ps_down;

void cast_input_tick(void)
{
	struct vsc_input want;
	SceCtrlData pad;

	memset(&pad, 0, sizeof(pad));
	ps_down = ksceCtrlPeekBufferPositive(0, &pad, 1) >= 0 &&
		  (pad.buttons & SCE_CTRL_PSBUTTON);

	if (nudge == NUDGE_PROBED) {
		nudge_at = ksceKernelGetSystemTimeWide() + NUDGE_US;
		__sync_val_compare_and_swap(&nudge, NUDGE_PROBED, NUDGE_WAIT);
	} else if (nudge == NUDGE_WAIT && ksceKernelGetSystemTimeWide() >= nudge_at) {
		__sync_val_compare_and_swap(&nudge, NUDGE_WAIT, NUDGE_RIGHT);
	}

	if (in_last_call &&
	    ksceKernelGetSystemTimeWide() - in_last_call < INPUT_GONE_US)
		want = in_latest;
	else {
		input_neutral(&want);	/* also the first report after a connect */
		rel_dx = rel_dy = rel_wheel = rel_pan = 0;
		motion_pending = 0;
		if (tp_latest.count) {	/* the app's fingers: lifted */
			memset(&tp_latest, 0, sizeof(tp_latest));
			tp_latest.id = CAST_HID_TOUCHPAD_ID;
		}
	}
	input_send_changes(&want);
}

int vsc_input(const struct vsc_input *uin)
{
	struct vsc_input in;
	uint32_t state;
	int ret = 0;

	ENTER_SYSCALL(state);
	if (ksceKernelCopyFromUser(&in, uin, sizeof(in)) < 0) {
		ret = VSC_E_FAULT;
	} else {
		in.pad.id = CAST_HID_GAMEPAD_ID;
		in.touch.id = CAST_HID_TOUCH_ID;
		in.mouse.id = CAST_HID_MOUSE_ID;
		in.keyboard.id = CAST_HID_KEYBOARD_ID;
		in.rel.id = CAST_HID_RELMOUSE_ID;
		memset(in.reserved, 0, sizeof(in.reserved));
		if (rel_dx > -REL_CAP && rel_dx < REL_CAP)
			__sync_fetch_and_add(&rel_dx, in.rel.x);
		if (rel_dy > -REL_CAP && rel_dy < REL_CAP)
			__sync_fetch_and_add(&rel_dy, in.rel.y);
		/* Wheels in 1/120 notch: rel.wheel is whole notches (an
		 * older app sends only that), wheel_fine and pan_fine 1/120
		 * (protocol 7). */
		if (rel_wheel > -WHEEL_CAP && rel_wheel < WHEEL_CAP)
			__sync_fetch_and_add(&rel_wheel, in.rel.wheel * WHEEL_UNITS +
					     in.wheel_fine);
		if (rel_pan > -WHEEL_CAP && rel_pan < WHEEL_CAP)
			__sync_fetch_and_add(&rel_pan, in.pan_fine);
		in_latest = in;
		in_last_call = ksceKernelGetSystemTimeWide();
		input_send_changes(&in_latest);
		/* The PS button, which the app can't read: as uvc_thread
		 * last saw it (cast_input_tick, every 8 ms at most). */
		ret = VSC_IN_PS_KNOWN | (ps_down ? VSC_IN_PS : 0) |
		      (cast_hid_wheel_fine() ? VSC_IN_WHEEL_FINE : 0);
	}
	EXIT_SYSCALL(state);
	return ret;
}

int vsc_motion(const struct cast_hid_motion *um)
{
	struct cast_hid_motion m;
	uint32_t state;
	int ret = 0;

	ENTER_SYSCALL(state);
	if (ksceKernelCopyFromUser(&m, um, sizeof(m)) < 0) {
		ret = VSC_E_FAULT;
	} else {
		/* Kept until a send has a turn: the app's vsc_input right
		 * after, or uvc_thread's tick. A send copies the report, so
		 * it never sees half a sample... unless this lands while it
		 * copies: then a torn sample, and the next one comes in 4 ms. */
		m.id = CAST_HID_MOTION_ID;
		motion_latest = m;
		motion_pending = 1;
	}
	EXIT_SYSCALL(state);
	return ret;
}

int vsc_touchpad(const struct cast_hid_touchpad *ut)
{
	struct cast_hid_touchpad t;
	uint32_t state;
	int ret = 0;

	ENTER_SYSCALL(state);
	if (ksceKernelCopyFromUser(&t, ut, sizeof(t)) < 0) {
		ret = VSC_E_FAULT;
	} else {
		unsigned int i;

		t.id = CAST_HID_TOUCHPAD_ID;
		if (t.count > CAST_TOUCHPAD_FINGERS)
			t.count = CAST_TOUCHPAD_FINGERS;
		for (i = t.count; i < CAST_TOUCHPAD_FINGERS; i++)
			memset(&t.finger[i], 0, sizeof(t.finger[i]));
		/* A send copies it first; one landing during that copy
		 * makes a torn report, but tp_latest then still differs
		 * from tp_sent, so the next turn sends it whole. */
		tp_latest = t;
	}
	EXIT_SYSCALL(state);
	return ret;
}

void cast_pc_probed(void)
{
	nudge = NUDGE_PROBED;
}

void cast_set_online(int on)
{
	if (ev_id < 0)
		return;
	/* A new connection: the PC's devices start blank. The gamepad gets a
	 * centred report (its sticks would read 0, full left and up); the
	 * touchscreen, the mice and the keyboard nothing until they're used
	 * (a mouse report would move the pointer), but for the relative
	 * mouse's nudge (cast_pc_probed). Only a detach stops that one: the
	 * attach callback may run after the PC's SET_REPORT. */
	memset(&in_sent, 0, sizeof(in_sent));
	in_sent.touch.id = CAST_HID_TOUCH_ID;
	in_sent.mouse.id = CAST_HID_MOUSE_ID;
	in_sent.keyboard.id = CAST_HID_KEYBOARD_ID;
	in_sent.rel.id = CAST_HID_RELMOUSE_ID;
	rel_dx = rel_dy = rel_wheel = rel_pan = 0;
	motion_pending = 0;
	memset(&tp_sent, 0, sizeof(tp_sent));
	if (!on)
		nudge = NUDGE_NONE;
	if (!on && online)
		ksceUdcdReqCancelAll(ep_out);
	online = on ? 1 : 0;
	online_gen++;
	ksceKernelSetEventFlag(ev_id, EV_WAKE);
}

void cast_get_stats(struct cast_stats *out)
{
	unsigned int queued = q_tail - q_head;

	if (!app_present())
		settle_pending(1);	/* even if no message comes after */
	memset(out, 0, sizeof(*out));
	out->protocol = CAST_PROTOCOL;
	out->state = (online ? CAST_ST_ONLINE : 0) | (app_present() ? CAST_ST_APP : 0);
	out->transfers = st_transfers;
	out->bytes = st_bytes;
	out->errors = st_errors;
	out->last_error = st_last_error;
	out->queued = (uint16_t)queued;
	out->bad = (uint16_t)st_bad;
	out->dropped_full = (uint16_t)st_dropped_full;
	out->dropped_no_app = (uint16_t)st_dropped_no_app;
	out->app = app_stats;
	{
		unsigned int c = choice;

		out->choice_seq = (uint8_t)c;
		out->choice = (uint8_t)(c >> 8);
	}
}

/* The version, after a prefix that release.sh looks for in the plugin: a
 * version as short as "1.0" can't be searched for alone, and the compiler
 * may turn it into a constant in the code. */
#define VERSION_PREFIX	"VitaSync plugin "
static const char plugin_version[] __attribute__((used)) =
	VERSION_PREFIX VITASYNC_VERSION;

/* out: zeroed, size bytes. */
static void copy_version(char *out, unsigned int size)
{
	/* A literal: its size counts the NUL. */
	memcpy(out, plugin_version + sizeof(VERSION_PREFIX) - 1,
	       sizeof(VITASYNC_VERSION) < size ? sizeof(VITASYNC_VERSION) : size - 1);
}

void cast_get_version(struct cast_version *out)
{
	memset(out, 0, sizeof(*out));
	out->plugin_build = VITASYNC_BUILD;
	copy_version(out->plugin, sizeof(out->plugin));
	memcpy(out->app, app_version, sizeof(out->app));
	out->app[sizeof(out->app) - 1] = 0;
}

/* ---- Syscalls ---- */

int vsc_open(uint32_t magic, const char *uversion)
{
	uint32_t state;
	int ret = VSC_PROTOCOL;

	ENTER_SYSCALL(state);
	if (magic == VSC_OPEN_MAGIC && uversion) {
		char v[sizeof(app_version)];

		memset(v, 0, sizeof(v));
		if (ksceKernelStrncpyFromUser(v, uversion, sizeof(v) - 1) < 0)
			memcpy(v, "?", 2);
		v[sizeof(v) - 1] = 0;
		memcpy(app_version, v, sizeof(v));
	} else {
		memset(app_version, 0, sizeof(app_version));
		memcpy(app_version, VSC_APP_OLDER, sizeof(VSC_APP_OLDER));
	}
	if (!slots) {
		unsigned int seen;

		/* Allocated by the thread: the kernel's, not this app's. A
		 * stale answer (an earlier vsc_open that gave up) is cleared. */
		ksceKernelPollEventFlag(msg_ev_id, EV_ALLOCATED, SCE_EVENT_WAITOR |
					SCE_EVENT_WAITCLEAR_PAT, &seen);
		ksceKernelSetEventFlag(ev_id, EV_ALLOC | EV_WAKE);
		if (!wait_bits(msg_ev_id, EV_ALLOCATED, ALLOC_WAIT_US))
			ret = VSC_E_TIMEOUT;
		else if (!slots)
			ret = alloc_ret;
	}
	if (slots) {
		settle_pending(1);	/* the last instance never read again */
		q_head = q_tail;
		stale = 0;
		app_last_call = ksceKernelGetSystemTimeWide();
		app_open = 1;
		memset(&app_stats, 0, sizeof(app_stats));
	}
	EXIT_SYSCALL(state);
	return ret;
}

int vsc_next(struct vsc_info *uinfo, void *ubuf, unsigned int max,
	     unsigned int timeout_us)
{
	struct vsc_info info;
	const struct cast_msg_hdr *h;
	unsigned int head;
	uint32_t state;
	SceInt64 now;
	int ret;

	ENTER_SYSCALL(state);
	if (!app_open || !slots) {
		ret = VSC_E_NOT_OPEN;
		goto out;
	}
	now = ksceKernelGetSystemTimeWide();
	if (now - app_last_call >= APP_GONE_US) {
		settle_pending(1);
		stale_end = q_tail;
		stale = q_tail != q_head;
	} else {
		settle_pending(0);
	}
	app_last_call = now;
	if (timeout_us > NEXT_MAX_WAIT_US)
		timeout_us = NEXT_MAX_WAIT_US;
	head = q_head;
	if (q_tail == head) {
		wait_bits(msg_ev_id, EV_MSG, timeout_us);
		app_last_call = ksceKernelGetSystemTimeWide();
		if (q_tail == head) {
			ret = 0;
			goto out;
		}
	}
	__sync_synchronize();
	h = (const struct cast_msg_hdr *)slot(head % nslots);
	memset(&info, 0, sizeof(info));
	info.type = h->type;
	info.flags = h->flags;
	info.seq = h->seq;
	info.len = h->len;
	info.pts_us = h->pts_us;
	info.queued = q_tail - head - 1;
	if (h->len > max) {
		ret = VSC_E_TOO_BIG;
	} else if (ksceKernelCopyToUser(ubuf, (const unsigned char *)h + CAST_HDR_SIZE,
					h->len) < 0 ||
		   ksceKernelCopyToUser(uinfo, &info, sizeof(info)) < 0) {
		ret = VSC_E_FAULT;
	} else {
		ret = (int)h->len;
	}
	q_head = head + 1;	/* taken, even when it couldn't be copied */
	if (stale && (int)(q_head - stale_end) >= 0)
		stale = 0;	/* caught up */
out:
	EXIT_SYSCALL(state);
	return ret;
}

int vsc_report(const struct vsc_app_stats *ustats)
{
	struct vsc_app_stats s;
	uint32_t state;
	int ret = 0;

	ENTER_SYSCALL(state);
	if (ksceKernelCopyFromUser(&s, ustats, sizeof(s)) < 0)
		ret = VSC_E_FAULT;
	else
		app_stats = s;
	EXIT_SYSCALL(state);
	return ret;
}

int vsc_close(void)
{
	uint32_t state;

	ENTER_SYSCALL(state);
	app_open = 0;
	EXIT_SYSCALL(state);
	return 0;
}

int vsc_select(unsigned int which)
{
	unsigned int seq;
	uint32_t state;

	ENTER_SYSCALL(state);
	seq = (choice & 0xFF) + 1;	/* one caller: the app's input thread */
	if (seq > 0xFF)
		seq = 1;
	choice = seq | (which & 0xFF) << 8;
	EXIT_SYSCALL(state);
	return (int)seq;
}

int vsc_status(struct vsc_status *uout)
{
	struct vsc_status s;
	uint32_t state;
	int ret = 0;

	ENTER_SYSCALL(state);
	memset(&s, 0, sizeof(s));
	s.flags = cast_usb_state() | (online ? VSC_ST_PC : 0);
	s.plugin_build = VITASYNC_BUILD;
	copy_version(s.plugin, sizeof(s.plugin));
	if (ksceKernelCopyToUser(uout, &s, sizeof(s)) < 0)
		ret = VSC_E_FAULT;
	EXIT_SYSCALL(state);
	return ret;
}
