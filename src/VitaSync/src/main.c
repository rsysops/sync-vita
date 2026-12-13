#include <psp2kern/kernel/modulemgr.h>
#include <psp2kern/kernel/threadmgr.h>
#include <psp2kern/kernel/sysmem.h>
#include <psp2kern/kernel/cpu.h>
#include <psp2kern/udcd.h>
#include <psp2kern/display.h>
#include <psp2kern/ctrl.h>
#include <psp2kern/kernel/suspend.h>
#include <psp2kern/lowio/iftu.h>
#include <psp2kern/kernel/sysmem/data_transfers.h>
#include <taihen.h>
#include <string.h>
#include <psp2/touch.h>
#include "usb_descriptors.h"
#include "uvc.h"
#include "audio.h"
#include "files.h"
#include "cast.h"
#include "speaker.h"
#include "rowdma.h"
#include "wake.h"
#include "version.h"
#include "bootlog.h"

/* Debug log (make DEBUG=1): lines are buffered and written to
 * ux0:dump/VitaSync_log.txt by DFLUSH(), or by DFLUSH_SAFE() once VitaShell's
 * USB transfer may be open (see dbg_flush_if_safe). Only call these from
 * module_start and uvc_thread, never from USB or hook callbacks. DCALL(expr) evaluates
 * expr, logs its return code and yields it; without DEBUG it is just expr.
 * With BOOT=1 the result also goes to the start-up log (bootlog.h). */
#ifdef DEBUG
#include "log.h"
#define DLOG(...)	LOG_TO_FILE(__VA_ARGS__)
#define DFLUSH()	log_flush()
#else
#define DLOG(...)	((void)0)
#define DFLUSH()	((void)0)
#endif
#define DCALL(expr)	({ int r__ = (int)(expr); \
			   DLOG(#expr " = 0x%08X\n", r__); \
			   BOOT_EV(#expr, r__); r__; })

/* Heartbeat (report ID 1 to the PC every ~500 ms), read by vitactl.py
 * status. Build 93 turned it off to test whether it caused the USB transfer
 * freeze (fixed in build 111): it froze anyway, so it is on again. */
#ifndef ENABLE_HEARTBEAT
#define ENABLE_HEARTBEAT 1
#endif

/* Breadcrumbs (DEBUG): USB callbacks and uvc_thread record where they are;
 * a logger thread writes every change to the log. Added to find where
 * VitaShell's USB transfer freezes the Vita after the PC used the HID
 * interface. No file IO here: callbacks only store numbers. */
#ifdef DEBUG
static volatile unsigned int bc_attach_step, bc_detach_step;
static volatile unsigned int bc_abort_n, bc_abort_step, bc_uvc_where;
static volatile unsigned int bc_ep3_done_n;
static volatile int bc_ep3_last_rc;
struct bc_ep0_req {
	unsigned char type, req;
	unsigned short value, index, length;
};
#define BC_EP0_RING 32
static struct bc_ep0_req bc_ep0_ring[BC_EP0_RING];
static volatile unsigned int bc_ep0_head;
#define BC(var, v)	((var) = (v))
#else
#define BC(var, v)	((void)0)
#endif

#define ALIGN(x, a)			(((x) + ((a) - 1)) & ~((a) - 1))
#define UNUSED(x)			((void)x)

#define UVC_DRIVER_NAME			"VITASYNC"
#define UVC_USB_PID			0x1337

#define MAX_UVC_VIDEO_FRAME_SIZE	VIDEO_FRAME_SIZE_NV12(960, 544)

/* Wait between the IFTU conversion and the USB send. Builds up to 115
 * waited 2000 us (kept from the build that hid audio in the frames).
 * Build 102 found the conversion finished when ksceIftuCsc returns (no torn
 * frame on a fast scroll) and gained up to 13 frames/s without it, but
 * stop/starts then hung; build 115's stop detection removed the stuck frame
 * behind that. 0 since build 117; 2000 brings the old behaviour back. */
#define IFTU_WAIT_US			0

#define UVC_PAYLOAD_HEADER_SIZE		12
#define UVC_PAYLOAD_SIZE(frame_size)	(UVC_PAYLOAD_HEADER_SIZE + (frame_size))
#define MAX_UVC_PAYLOAD_TRANSFER_SIZE	UVC_PAYLOAD_SIZE(MAX_UVC_VIDEO_FRAME_SIZE)

#define SCE_DISPLAY_PIXELFORMAT_BGRA5551 0x50000000

/* Standard HID class request, used by Windows to push an Output Report
 * over the control endpoint (EP0) instead of the interrupt OUT endpoint. */
#ifndef HID_SET_REPORT
#define HID_SET_REPORT 0x09
#endif
#ifndef HID_GET_REPORT
#define HID_GET_REPORT 0x01
#endif
/* wValue of a GET/SET_REPORT for the wheel's resolution multiplier: report
 * type 3 (feature) in the high byte, the report ID in the low one. */
#define HID_FEATURE_WHEEL_RES	((3 << 8) | CAST_HID_WHEEL_RES_ID)

int ksceOledDisplayOn();
int ksceOledDisplayOff();
int ksceOledGetBrightness();
int ksceOledSetBrightness(int brightness);

int ksceLcdDisplayOn();
int ksceLcdDisplayOff();
int ksceLcdGetBrightness();
int ksceLcdSetBrightness(int brightness);

/* Copied from DolceSDK */
typedef struct SceIftuPlaneState_updated {
	SceIftuFrameBuf fb;
	unsigned int unk20;
	unsigned int unk24;
	unsigned int unk28;
	unsigned int src_w;
	unsigned int src_h;
	unsigned int dst_x;
	unsigned int dst_y;
	unsigned int src_x;
	unsigned int src_y;
	unsigned int crop_top;
	unsigned int crop_bot;
	unsigned int crop_left;
	unsigned int crop_right;
} SceIftuPlaneState_updated;

#define UVC_FRAME_PADDING_SIZE (16 - UVC_PAYLOAD_HEADER_SIZE)
struct uvc_frame {
	unsigned char padding[UVC_FRAME_PADDING_SIZE];
	unsigned char header[UVC_PAYLOAD_HEADER_SIZE];
	unsigned char data[];
} __attribute__((packed));

static const struct uvc_streaming_control uvc_probe_control_setting_default = {
	.bmHint				= 0,
	.bFormatIndex			= FORMAT_INDEX_UNCOMPRESSED_NV12,
	.bFrameIndex			= 1,
	.dwFrameInterval		= FPS_TO_INTERVAL(60),
	.wKeyFrameRate			= 0,
	.wPFrameRate			= 0,
	.wCompQuality			= 0,
	.wCompWindowSize		= 0,
	.wDelay				= 0,
	.dwMaxVideoFrameSize		= MAX_UVC_VIDEO_FRAME_SIZE,
	.dwMaxPayloadTransferSize	= MAX_UVC_PAYLOAD_TRANSFER_SIZE,
	.dwClockFrequency		= 0,
	.bmFramingInfo			= 0,
	.bPreferedVersion		= 1,
	.bMinVersion			= 0,
	.bMaxVersion			= 0,
};

static struct uvc_streaming_control uvc_probe_control_setting;

static struct {
	unsigned char buffer[64];
	SceUdcdEP0DeviceRequest ep0_req;
} pending_recv;

static SceUID uvc_thread_id;
static SceUID uvc_event_flag_id;
static int uvc_thread_run;
/* Set from USB callbacks and hooks, read by uvc_thread. */
static volatile int stream;
/* Set when something is about to take USB from us (VitaShell's USB
 * transfer, see usb_yield), cleared when we take it back (usb_retake).
 * While set, nothing of ours goes out on USB and our driver answers no
 * request. */
static volatile int usb_yielded;

/* The frame buffers, uvc_thread only. 0 lives from boot to uvc_stop (or a
 * new frame size); 1 only while the video streams: the next frame is
 * prepared in one while the other is sent (frame_ahead). */
struct frame_buf {
	SceUID uid;
	struct uvc_frame *addr;
	int ready;		/* holds a frame to send: its size, its age */
	unsigned int w, h, at_us;
};
static struct frame_buf frame_bufs[2] = { { .uid = -1 }, { .uid = -1 } };
static unsigned int frame_bufs_size;	/* what 0 was allocated for; 0: none */
/* Where buffer 0 is, for the heartbeat (0: not tried yet). */
enum { FRAME_MEM_RAM = 1, FRAME_MEM_CDRAM, FRAME_MEM_NONE };
static unsigned char frame_mem;
SceUID uvc_frame_req_evflag;

#define PC_HID_INTERFACE CONTROL_HID_INTERFACE
#define PC_HID_EP_IN HID_EP_IN
#define PC_HID_EP_OUT HID_EP_OUT
#define PC_HID_REPORT_ID_OUTPUT HID_REPORT_ID_OUTPUT
#define PC_HID_REPORT_SIZE 64

static unsigned char pc_hid_report[PC_HID_REPORT_SIZE] __attribute__((aligned(64)));
static SceUdcdDeviceRequest pc_hid_recv_req;
static volatile int pc_control_active;
static volatile unsigned int pc_buttons;
/* Kernel buttons from report byte 11 (bit 0 PS, bit 1 VOL+, bit 2 VOL-),
 * as SceCtrl bits. They can only be emulated through the kernelButtons
 * mask, never the user one. */
static volatile unsigned int pc_kbuttons;
static volatile unsigned char pc_lx = 128, pc_ly = 128, pc_rx = 128, pc_ry = 128;
static volatile unsigned int pc_hid_recv_ok;
static volatile unsigned int pc_hid_recv_err;
static volatile int pc_ret_button_emu;
static volatile int pc_ret_analog_emu;

/* ---- Touch injection (PC -> Vita front screen and rear touchpad) ----
 * Up to two fingers per panel. Coordinates are raw panel units: the
 * front is 1920x1088; the rear's active area is read from the Vita
 * (rear_panel_info) and the PC maps onto it. */
#define TOUCHSCREEN_WIDTH  1920
#define TOUCHSCREEN_HEIGHT 1088
#define PC_TOUCH_PORTS     2	/* SCE_TOUCH_PORT_FRONT, SCE_TOUCH_PORT_BACK */
#define PC_TOUCH_FINGERS   2
#define PC_TOUCH_FORCE_DEFAULT 128

struct pc_finger {
	volatile unsigned char down;
	volatile unsigned char id;
	volatile unsigned short x, y;
};
static struct pc_finger pc_fingers[PC_TOUCH_PORTS][PC_TOUCH_FINGERS];
static volatile unsigned char pc_touch_force[PC_TOUCH_PORTS];
static unsigned char pc_touch_next_id;
static volatile unsigned char h_peek, h_peekR, h_read, h_readR, h_peek2, h_read2;
static volatile unsigned int touch_patch_hits;
/* Reads patched per panel since the last heartbeat: shows whether the
 * running app reads that panel at all. */
static volatile unsigned char touch_patched_reads[PC_TOUCH_PORTS];

static int pc_touch_any(int port)
{
	int f;

	for (f = 0; f < PC_TOUCH_FINGERS; f++)
		if (pc_fingers[port][f].down)
			return 1;
	return 0;
}

static void pc_touch_release_all(void)
{
	int p, f;

	for (p = 0; p < PC_TOUCH_PORTS; p++)
		for (f = 0; f < PC_TOUCH_FINGERS; f++)
			pc_fingers[p][f].down = 0;
}

/* No "quit the game" here any more (build 129). Up to build 126, report
 * byte 18 made uvc_thread call ksceAppMgrKillProcess on the process
 * reading touch. On 2026-12-05 (firmware 3.74) that crashed the Vita 3
 * times out of 3, on 2 games, with and without video: the call returned
 * 0, then the system went down within 0.7 s, no core dump. vitactl.py's
 * kill now presses PS and peels the LiveArea page off instead (the
 * system's own way), and byte 18 is ignored. */

static volatile unsigned char touch_edge_history;
static volatile unsigned char last_read_count;
static volatile unsigned int rx_sequence;

/* Ground truth: last REAL touch seen flowing through the driver
 * (physical finger), captured when we're not injecting. */
static volatile unsigned short real_touch_x;
static volatile unsigned short real_touch_y;
static volatile unsigned char real_touch_seen;
static volatile unsigned char real_touch_down;

/* Rear touchpad active area as reported by the panel driver, sent in the
 * heartbeat so the PC can map positions onto it. Read once from
 * uvc_thread (thread context), not from a hook. */
static SceTouchPanelInfo rear_panel_info;
extern int ksceTouchGetPanelInfo(unsigned int port, SceTouchPanelInfo *info);

static void rear_panel_info_read(void)
{
	memset(&rear_panel_info, 0, sizeof(rear_panel_info));
	if (ksceTouchGetPanelInfo(SCE_TOUCH_PORT_BACK, &rear_panel_info) < 0)
		memset(&rear_panel_info, 0, sizeof(rear_panel_info));
}

/* Hooking the SceTouch driver's read paths globally (same technique as
 * VitaControl/ds34vita): every process asking for touch data gets our
 * injected report instead of nothing. */
static tai_hook_ref_t touch_peek_ref;
static tai_hook_ref_t touch_peek_region_ref;
static tai_hook_ref_t touch_read_ref;
static tai_hook_ref_t touch_read_region_ref;
static tai_hook_ref_t touch_peek2_ref;
static tai_hook_ref_t touch_read2_ref;
static tai_hook_ref_t touch_peek_region_ext_ref;
static SceUID touch_peek_hook_uid = -1;
static SceUID touch_peek_region_hook_uid = -1;
static SceUID touch_read_hook_uid = -1;
static SceUID touch_read_region_hook_uid = -1;
static SceUID touch_peek2_hook_uid = -1;
static SceUID touch_read2_hook_uid = -1;
static SceUID touch_peek_region_ext_hook_uid = -1;
static tai_hook_ref_t svc_peek_ref;
static tai_hook_ref_t svc_peek_region_ref;
static tai_hook_ref_t svc_read_ref;
static tai_hook_ref_t svc_read_region_ref;
static SceUID svc_peek_hook_uid = -1;
static SceUID svc_peek_region_hook_uid = -1;
static SceUID svc_read_hook_uid = -1;
static SceUID svc_read_region_hook_uid = -1;

/* Touch hooks are installed once and kept for the module lifetime:
 * runtime taiHookRelease while a game thread executes the patched
 * function caused intermittent kernel panics. Between sessions they
 * simply pass real digitizer data through untouched. */
static volatile int touch_hooks_installed;
static volatile int touch_hooks_wanted;
#define TOUCH_HOOKS_ENABLED 1

/* The PC's fingers in place of what one buffer holds. */
static void inject_touch(int port, SceTouchData *data)
{
	SceUInt64 ts = data->timeStamp;
	SceUInt32 st = data->status;
	int f, n = 0;

	memset(data, 0, sizeof(SceTouchData));
	data->timeStamp = ts;
	data->status = st;
	for (f = 0; f < PC_TOUCH_FINGERS; f++) {
		const struct pc_finger *pf = &pc_fingers[port][f];

		if (!pf->down)
			continue;
		data->report[n].id = pf->id ? pf->id : 1;
		data->report[n].force = pc_touch_force[port];
		data->report[n].x = (short)pf->x;
		data->report[n].y = (short)pf->y;
		data->report[n].info = 0;
		n++;
	}
	data->reportNum = n;
}

static void patch_touch_data(int port, SceTouchData *data, int count)
{
	int i;

	if ((port != SCE_TOUCH_PORT_FRONT && port != SCE_TOUCH_PORT_BACK) ||
	    !data || count <= 0)
		return;

	/* Ground truth capture + passthrough when idle: while the PC is not
	 * pressing, the REAL digitizer data must flow untouched � writing
	 * empty history here would erase physical finger input. */
	if (!pc_touch_any(port)) {
		int any = 0;
		/* The ground-truth capture below is for the front only. */
		if (port != SCE_TOUCH_PORT_FRONT)
			return;
		for (i = 0; i < count; i++) {
			if (data[i].reportNum > 0) {
				real_touch_x = data[i].report[0].x;
				real_touch_y = data[i].report[0].y;
				real_touch_seen = 1;
				any = 1;
				break;
			}
		}
		real_touch_down = any ? 1 : 0;

		touch_edge_history = (unsigned char)(touch_edge_history << 1);
		last_read_count = (unsigned char)count;
		return;
	}

	touch_patch_hits++;
	if (touch_patched_reads[port] < 255)
		touch_patched_reads[port]++;
	if (port == SCE_TOUCH_PORT_FRONT) {
		touch_edge_history = (unsigned char)((touch_edge_history << 1) | 1);
		last_read_count = (unsigned char)count;
	}

	/* PROVEN configuration: steady pressed fingers at the given points,
	 * preserving each buffer's timestamp/status. One report per finger
	 * held, each with the id it got when it touched down (a new contact
	 * gets a new id, like a real digitizer: some games ignore repeated
	 * contacts reusing an old id). */
	for (i = 0; i < count; i++)
		inject_touch(port, &data[i]);
}

typedef int (*touch_call3_t)(int, SceTouchData *, int);
typedef int (*touch_call4_t)(int, SceTouchData *, int, int);

/* Chain-aware original call: if another plugin hooked the same function
 * AFTER us, we must call ITS replacement first (psvshell/osyscall6 are
 * co-installed here). */
#define TOUCH_CALL_OLD(ref, type, ...) \
	({ struct _tai_hook_user *cur__ = (struct _tai_hook_user *)(ref); \
	   struct _tai_hook_user *nxt__ = \
		(struct _tai_hook_user *)cur__->next; \
	   nxt__ ? ((type)nxt__->func)(__VA_ARGS__) \
	         : ((type)cur__->old)(__VA_ARGS__); })

static int ksceTouchPeek_patched(int port, SceTouchData *data, int count)
{
	if (h_peek < 255) h_peek++;
	int ret = TOUCH_CALL_OLD(touch_peek_ref, touch_call3_t, port, data, count);
	patch_touch_data(port, data, count);
	return ret;
}

static int ksceTouchPeekRegion_patched(int port, SceTouchData *data, int count, int region)
{
	if (h_peekR < 255) h_peekR++;
	int ret = TOUCH_CALL_OLD(touch_peek_region_ref, touch_call4_t, port, data, count, region);
	patch_touch_data(port, data, count);
	return ret;
}

static int ksceTouchRead_patched(int port, SceTouchData *data, int count)
{
	if (h_read < 255) h_read++;
	int ret = TOUCH_CALL_OLD(touch_read_ref, touch_call3_t, port, data, count);
	patch_touch_data(port, data, count);
	return ret;
}

static int ksceTouchReadRegion_patched(int port, SceTouchData *data, int count, int region)
{
	if (h_readR < 255) h_readR++;
	int ret = TOUCH_CALL_OLD(touch_read_region_ref, touch_call4_t, port, data, count, region);
	patch_touch_data(port, data, count);
	return ret;
}

/* The "2" variants share the same signature and are what some SDK
 * versions of games call instead. */
static int sceTouchPeek2_patched(int port, SceTouchData *data, int count)
{
	if (h_peek2 < 255) h_peek2++;
	int ret = TOUCH_CALL_OLD(touch_peek2_ref, touch_call3_t, port, data, count);
	patch_touch_data(port, data, count);
	return ret;
}

static int sceTouchRead2_patched(int port, SceTouchData *data, int count)
{
	if (h_read2 < 255) h_read2++;
	int ret = TOUCH_CALL_OLD(touch_read2_ref, touch_call3_t, port, data, count);
	patch_touch_data(port, data, count);
	return ret;
}

/* The system message box (sceMsgDialog) reads the panel only through this
 * one: ScePaf, which draws it in the game's process, imports PeekRegion and
 * PeekRegionExt, and the box never went through the first (2026-12-13).
 * `data` is the game's own memory: copied in and out, one buffer at a
 * time. */
static int sceTouchPeekRegionExt_patched(int port, SceTouchData *data, int count, int region)
{
	int ret = TOUCH_CALL_OLD(touch_peek_region_ext_ref, touch_call4_t, port, data, count, region);
	SceTouchData d;
	int i;

	if ((port != SCE_TOUCH_PORT_FRONT && port != SCE_TOUCH_PORT_BACK) ||
	    !data || !pc_touch_any(port))
		return ret;
	for (i = 0; i < ret && i < count && i < 64; i++) {
		if (ksceKernelCopyFromUser(&d, &data[i], sizeof(d)) < 0)
			break;
		inject_touch(port, &d);
		if (ksceKernelCopyToUser(&data[i], &d, sizeof(d)) < 0)
			break;
	}
	if (i > 0 && touch_patched_reads[port] < 255)
		touch_patched_reads[port]++;
	return ret;
}

/* Install/remove the seven SceTouch interceptors. Removal fully restores
 * the stock touchscreen (hooks released, not just neutralized). */
static void touch_hooks_install(void)
{
#if TOUCH_HOOKS_ENABLED
	if (touch_hooks_installed)
		return;

	touch_peek_hook_uid = taiHookFunctionExportForKernel(KERNEL_PID,
		&touch_peek_ref, "SceTouch", TAI_ANY_LIBRARY, 0xBAD1960B,
		ksceTouchPeek_patched);
	touch_peek_region_hook_uid = taiHookFunctionExportForKernel(KERNEL_PID,
		&touch_peek_region_ref, "SceTouch", TAI_ANY_LIBRARY, 0x9B3F7207,
		ksceTouchPeekRegion_patched);
	touch_read_hook_uid = taiHookFunctionExportForKernel(KERNEL_PID,
		&touch_read_ref, "SceTouch", TAI_ANY_LIBRARY, 0x70C8AACE,
		ksceTouchRead_patched);
	touch_read_region_hook_uid = taiHookFunctionExportForKernel(KERNEL_PID,
		&touch_read_region_ref, "SceTouch", TAI_ANY_LIBRARY, 0x9A91F624,
		ksceTouchReadRegion_patched);
	touch_peek2_hook_uid = taiHookFunctionExportForKernel(KERNEL_PID,
		&touch_peek2_ref, "SceTouch", TAI_ANY_LIBRARY, 0x3AD3D0A1,
		sceTouchPeek2_patched);
	touch_read2_hook_uid = taiHookFunctionExportForKernel(KERNEL_PID,
		&touch_read2_ref, "SceTouch", TAI_ANY_LIBRARY, 0x39401BEA,
		sceTouchRead2_patched);
	touch_peek_region_ext_hook_uid = taiHookFunctionExportForKernel(KERNEL_PID,
		&touch_peek_region_ext_ref, "SceTouch", TAI_ANY_LIBRARY, 0x2CF6D7E2,
		sceTouchPeekRegionExt_patched);

	touch_hooks_installed = 1;
#endif /* TOUCH_HOOKS_ENABLED */
}

static void touch_hooks_remove(void)
{
	if (!touch_hooks_installed)
		return;

	if (touch_peek_hook_uid > 0) {
		taiHookReleaseForKernel(touch_peek_hook_uid, touch_peek_ref);
		touch_peek_hook_uid = -1;
	}
	if (touch_peek_region_hook_uid > 0) {
		taiHookReleaseForKernel(touch_peek_region_hook_uid, touch_peek_region_ref);
		touch_peek_region_hook_uid = -1;
	}
	if (touch_read_hook_uid > 0) {
		taiHookReleaseForKernel(touch_read_hook_uid, touch_read_ref);
		touch_read_hook_uid = -1;
	}
	if (touch_read_region_hook_uid > 0) {
		taiHookReleaseForKernel(touch_read_region_hook_uid, touch_read_region_ref);
		touch_read_region_hook_uid = -1;
	}
	if (touch_peek2_hook_uid > 0) {
		taiHookReleaseForKernel(touch_peek2_hook_uid, touch_peek2_ref);
		touch_peek2_hook_uid = -1;
	}
	if (touch_read2_hook_uid > 0) {
		taiHookReleaseForKernel(touch_read2_hook_uid, touch_read2_ref);
		touch_read2_hook_uid = -1;
	}
	if (touch_peek_region_ext_hook_uid > 0) {
		taiHookReleaseForKernel(touch_peek_region_ext_hook_uid, touch_peek_region_ext_ref);
		touch_peek_region_ext_hook_uid = -1;
	}

	touch_hooks_installed = 0;
}

/* The firmware adds the emulated sticks to the console's own, as distances
 * from 128 (seen 2026-12-12: at rest at 122, an injected 255 reads 249, and
 * an injected 122 reads 116). So 128 leaves a stick to the user, and the
 * stick the PC doesn't move gets 128. Builds 123 to 200 meant to pass that
 * one's own value instead, which would have counted it twice; they passed
 * 128 all the same, their reads being digital (see uvc_thread).
 * The emulation is only set while the PC moves a stick (anything but
 * 128,128). Until build 121, the release forced 128,128 (user) and 0,0
 * (kernel) for 4 samples: games saw a nudge. */
static volatile int pc_analog_on;

/* uiMake 0: the slot stops at once (nothing is forced afterwards). If the
 * firmware ignored it, the slot would still expire after the 2 samples
 * pc_control_apply gives it. */
static void pc_analog_off(void)
{
	if (!pc_analog_on)
		return;
	pc_analog_on = 0;
	ksceCtrlSetAnalogEmulation(0, 0, 128, 128, 128, 128,
	                           128, 128, 128, 128, 0);
}

static void pc_control_apply(void)
{
    int ret_a, ret_b;
    int slot;

    if (!pc_control_active)
        return;

    /* Separate slots: writing the analog emulation into the same slot as
     * the buttons appears to wipe the button part of the slot. */
    {
        unsigned char lx = pc_lx, ly = pc_ly, rx = pc_rx, ry = pc_ry;

        if (lx != 128 || ly != 128 || rx != 128 || ry != 128) {
            pc_analog_on = 1;
            ret_a = ksceCtrlSetAnalogEmulation(0, 0, lx, ly, rx, ry,
                                               lx, ly, rx, ry, 2);
        } else {
            pc_analog_off();
            ret_a = 0;
        }
    }

    /* Try everything at once: every available slot (they combine), both
     * the user-space and kernel-space masks, and a long uiMake. The
     * shoulder-trigger bits (0x100/0x200) seem to be dropped by the
     * firmware's merge step, so also inject their L1/R1 aliases
     * (0x400/0x800) as a fallback. */
    {
        unsigned int b = pc_buttons | ((pc_buttons & 0x0300u) << 2);
        /* PS and volume only in the kernel mask: user masks can't carry
         * them. */
        unsigned int kb = b | pc_kbuttons;
        ret_b = 0;
        for (slot = 1; slot <= 3; slot++) {
            ret_b |= ksceCtrlSetButtonEmulation(0, (unsigned char)slot,
                                                b, kb, 60);
        }
    }
    pc_ret_button_emu = ret_b;
    pc_ret_analog_emu = ret_a;
}

static void pc_control_release(void)
{
	int slot;

	pc_control_active = 0;
	pc_buttons = 0;
	pc_kbuttons = 0;
	pc_touch_release_all();
	pc_lx = pc_ly = pc_rx = pc_ry = 128;
	for (slot = 1; slot <= 3; slot++) {
		ksceCtrlSetButtonEmulation(0, (unsigned char)slot, 0, 0, 60);
	}
	pc_analog_off();
}

/* One finger from the report: 3 bytes, 12-bit X then 12-bit Y (byte 0 =
 * X low, byte 1 = Y low, byte 2 = X high nibble | Y high nibble << 4). */
static void pc_apply_finger(int port, int f, int down, const unsigned char *p)
{
	struct pc_finger *pf = &pc_fingers[port][f];
	unsigned int tx = (unsigned int)p[0] | (((unsigned int)p[2] & 0x0F) << 8);
	unsigned int ty = (unsigned int)p[1] | ((((unsigned int)p[2] >> 4) & 0x0F) << 8);

	if (tx >= TOUCHSCREEN_WIDTH)  tx = TOUCHSCREEN_WIDTH - 1;
	if (ty >= TOUCHSCREEN_HEIGHT) ty = TOUCHSCREEN_HEIGHT - 1;
	pf->x = (unsigned short)tx;
	pf->y = (unsigned short)ty;
	if (down && !pf->down) {
		/* New contact -> new finger id, never 0. */
		if (++pc_touch_next_id == 0)
			pc_touch_next_id = 1;
		pf->id = pc_touch_next_id;
	}
	pf->down = down ? 1 : 0;
}

/* Shared helper: apply a freshly received 64-byte PC report, whichever
 * transport (interrupt endpoint or EP0 SET_REPORT) it arrived through.
 * Layout: 1-2 buttons, 3-6 sticks, 7 touch flags (bit 0/1 front fingers,
 * bit 2/3 rear fingers), 8-10 front finger 1, 11 kernel buttons (bit 0 PS,
 * bit 1 VOL+, bit 2 VOL-), 12-14 front finger 2, 15-17 rear finger 1,
 * 18 unused (quit the game up to build 126), 19-21 rear finger 2, 22/23
 * front/rear force (0 = 128). */
static void pc_hid_apply_report(const unsigned char *report)
{
	if (report[0] != PC_HID_REPORT_ID_OUTPUT)
		return;

	pc_buttons = (unsigned int)report[1] |
	             ((unsigned int)report[2] << 8);
	pc_kbuttons = ((report[11] & 0x01) ? SCE_CTRL_PSBUTTON : 0) |
	              ((report[11] & 0x02) ? SCE_CTRL_VOLUP : 0) |
	              ((report[11] & 0x04) ? SCE_CTRL_VOLDOWN : 0);
	pc_lx = report[3];
	pc_ly = report[4];
	pc_rx = report[5];
	pc_ry = report[6];

	{
		unsigned char fl = report[7];

		pc_touch_force[SCE_TOUCH_PORT_FRONT] =
			report[22] ? report[22] : PC_TOUCH_FORCE_DEFAULT;
		pc_touch_force[SCE_TOUCH_PORT_BACK] =
			report[23] ? report[23] : PC_TOUCH_FORCE_DEFAULT;
		pc_apply_finger(SCE_TOUCH_PORT_FRONT, 0, fl & 0x01, &report[8]);
		pc_apply_finger(SCE_TOUCH_PORT_FRONT, 1, fl & 0x02, &report[12]);
		pc_apply_finger(SCE_TOUCH_PORT_BACK, 0, fl & 0x04, &report[15]);
		pc_apply_finger(SCE_TOUCH_PORT_BACK, 1, fl & 0x08, &report[19]);
	}

	pc_control_active = 1;
	pc_control_apply();
}

/* A PC report has arrived, on either transport: counts it for the
 * watchdog in uvc_thread (1 s without one releases control), asks for the
 * touch hooks, then applies it. */
static void pc_hid_report_received(const unsigned char *report)
{
	rx_sequence++;
	touch_hooks_wanted = 1;
	pc_hid_apply_report(report);
}

static void pc_hid_recv_on_complete(SceUdcdDeviceRequest *req)
{
	BOOT_EV("EP3 received", req->returnCode);
	BC(bc_ep3_done_n, bc_ep3_done_n + 1);
	BC(bc_ep3_last_rc, req->returnCode);
	if (req->returnCode < 0) {
		if (pc_hid_recv_err < 255)
			pc_hid_recv_err++;
		/* Flush whatever half-received packet is stuck in the
		 * endpoint before trying again. */
		ksceUdcdReqCancelAll(&endpoints[3]);
		ksceUdcdClearFIFO(&endpoints[3]);
	} else {
		if (pc_hid_recv_ok < 0xFFFF)
			pc_hid_recv_ok++;
		if (req->transmitted >= 7) {
			/* While the USB DMA was writing the report, the CPU
			 * may have speculatively re-cached the buffer's stale
			 * contents. Discard the cache before reading, or we
			 * apply zeros instead of the real report. */
			ksceKernelDcacheInvalidateRange(pc_hid_report,
							sizeof(pc_hid_report));
			pc_hid_report_received(pc_hid_report);
		}
	}

	/* Always re-arm, even after an error: a single bad transfer must
	 * not kill the control channel permanently. Except once USB is being
	 * given away: the cancel lands here, and a new request would be left
	 * behind for whoever takes USB. Attach arms it again. */
	if (usb_yielded)
		return;
	memset(pc_hid_report, 0, sizeof(pc_hid_report));
	pc_hid_report[0] = PC_HID_REPORT_ID_OUTPUT;
	ksceKernelDcacheCleanInvalidateRange(pc_hid_report, sizeof(pc_hid_report));
	pc_hid_recv_req = (SceUdcdDeviceRequest){
		.endpoint = &endpoints[3],
		.data = pc_hid_report,
		.attributes = 0,
		.size = sizeof(pc_hid_report),
		.isControlRequest = 0,
		.onComplete = &pc_hid_recv_on_complete,
		.transmitted = 0,
		.returnCode = 0,
		.next = NULL,
		.unused = NULL,
		.physicalAddress = NULL
	};

	ksceUdcdReqRecv(&pc_hid_recv_req);
}

static int pc_hid_start_receive(void)
{
	memset(pc_hid_report, 0, sizeof(pc_hid_report));
	pc_hid_report[0] = PC_HID_REPORT_ID_OUTPUT;
	pc_hid_recv_req = (SceUdcdDeviceRequest){
		.endpoint = &endpoints[3],
		.data = pc_hid_report,
		.attributes = 0,
		.size = sizeof(pc_hid_report),
		.isControlRequest = 0,
		.onComplete = &pc_hid_recv_on_complete,
		.transmitted = 0,
		.returnCode = 0,
		.next = NULL,
		.unused = NULL,
		.physicalAddress = NULL
	};
	ksceKernelDcacheCleanInvalidateRange(pc_hid_report, sizeof(pc_hid_report));
	return ksceUdcdReqRecv(&pc_hid_recv_req);
}

/* ---- EP2 (HID IN): one request at a time ----
 * The heartbeat is sent here. UDCD does not tolerate nested requests on
 * the same endpoint (that caused a panic when a game started). */
static unsigned char ep2_pkt[64] __attribute__((aligned(64)));
static SceUdcdDeviceRequest ep2_req;
static volatile int ep2_busy;

static void ep2_on_complete(SceUdcdDeviceRequest *req)
{
	(void)req;
	BOOT_EV("EP2 sent", req->returnCode);
	ep2_busy = 0;
}

/* Copie pkt puis envoie ; -1 si le canal est encore occup�. */
static int ep2_try_send(const unsigned char *pkt, unsigned int len)
{
	/* Atomic test-and-set: only the winner touches ep2_req/ep2_pkt, so two
	 * callers can never put nested requests on EP2. */
	int old = __sync_val_compare_and_swap(&ep2_busy, 0, 1);
	if (old != 0)
		return -1;

	if (len > sizeof(ep2_pkt))
		len = sizeof(ep2_pkt);
	memcpy(ep2_pkt, pkt, len);

	ep2_req = (SceUdcdDeviceRequest){
		.endpoint = &endpoints[2],
		.data = ep2_pkt,
		.attributes = 0,
		.size = len,
		.isControlRequest = 0,
		.onComplete = &ep2_on_complete,
		.transmitted = 0,
		.returnCode = 0,
		.next = NULL,
		.unused = NULL,
		.physicalAddress = NULL
	};

	ksceKernelDcacheCleanRange(ep2_pkt, sizeof(ep2_pkt));
	int r = ksceUdcdReqSend(&ep2_req);
	if (r != 0) {
		/* Requ�te possiblement � moiti� enregistr�e c�t� driver :
		 * purge EP2 AVANT de rendre le jeton, sinon la compl�tion
		 * tardive de l'orphelin retombe pendant le remplissage du
		 * prochain paquet (requ�tes imbriqu�es = panique). */
		ksceUdcdReqCancelAll(&endpoints[2]);
		ep2_busy = 0;
	}
	return r;
}

/*
 * Sleep, power off and reboot: no video frame may be pending when the
 * system takes USB down. Before build 110, a reboot with the cable in hung
 * for ~20 s and then powered the Vita off whenever the video had been used
 * in that boot: either frames were still being sent, or, after a
 * video stop, uvc_thread was stuck waiting on a frame that never went out.
 * A reboot that never used the video, or with the cable pulled, was fine.
 *
 * Build 108 recorded what the kernel sends (2026-11-24): a reboot and a
 * sleep send the same "going down" events, 0x100, 0x102, ..., 0x202, 0x201,
 * 0x200, 0x400, then 0x401 every ~10 ms for 3.6 s until USB goes; a wake
 * sends "resume" events (0x100002, 0x400000). The ids don't tell sleep from
 * reboot, so this does the same for both: on each "going down" event, stop
 * the video, cancel the frame request and release uvc_thread if it waits
 * on one; on "resume", streaming may start again. No waiting here, no file
 * IO (the debug build that waited 500 ms here blocked the shutdown for
 * good). The events repeat, which covers a frame queued between two.
 */
int ksceKernelUnregisterSysEventHandler(SceUID uid);	/* in the stub, not the header */

static SceUID sysevent_uid = -1;
static volatile int going_down;	/* between a "going down" event and a resume */

/* The cast gamepad and touchscreen reports (cast.c) go out on EP2 between
 * heartbeats, from the app's vsc_input syscall or uvc_thread. Set while
 * one is being queued: usb_yield waits for it, as for uvc_busy. */
static volatile int cast_hid_busy;

int cast_hid_send(const void *report, unsigned int len)
{
	int r = -1;

	cast_hid_busy = 1;
	__sync_synchronize();
	if (!usb_yielded && !going_down)
		r = ep2_try_send(report, len);
	cast_hid_busy = 0;
	return r;
}

/* The relative mouse's resolution multiplier (feature report
 * CAST_HID_WHEEL_RES_ID): 1 once the PC set it, then wheel units are 1/120
 * notch. A HID driver reads the report descriptor before it sets the
 * multiplier: that read clears it (and so does detach). Not attach: its
 * callback may run after the PC's SET_REPORT. */
static volatile int hid_wheel_res_on;

int cast_hid_wheel_fine(void)
{
	return hid_wheel_res_on;
}

/* Set while uvc_thread waits for a frame transfer to complete (before
 * build 115, after a video stop it could wait there forever). */
static volatile int uvc_frame_waiting;
/* Set from just before a frame request is queued until it completes. */
static volatile int uvc_frame_pending;
/* When that frame was queued (ms since boot, 32 bits so another thread
 * reads it in one go). See uvc_watchdog_thread. */
static volatile unsigned int uvc_frame_sent_ms;

/* Cancel the frame request still queued, if any, and let uvc_thread go on
 * if it waits for it. The caller has set stream = 0 (or going_down, or
 * usb_yielded) first, so uvc_frame_req_submit_phycont queues no new one.
 * Without this, a frame queued just as the PC stops reading never
 * completes: uvc_thread waits forever, and whoever stops USB next (a
 * reboot, VitaShell's USB transfer) hangs on it. Called from other threads
 * than uvc_thread (the 103 crash came from cancelling in uvc_thread while
 * streaming). No waiting, no file IO. */
static void uvc_frame_release(void)
{
	__sync_synchronize();
	if (uvc_frame_pending || uvc_frame_waiting) {
		ksceUdcdReqCancelAll(&endpoints[1]);
		/* A cancel may not call the completion. */
		uvc_frame_pending = 0;
		ksceKernelSetEventFlag(uvc_frame_req_evflag, 1);
	}
}

static int sysevent_handler(int resume, int eventid, void *args, void *opt)
{
	(void)eventid;
	(void)args;
	(void)opt;
	if (resume) {
		going_down = 0;
		BOOT_EV("resume event", eventid);
	} else {
		bootlog_going_down(eventid);
		going_down = 1;		/* uvc_thread sends no more frames */
		/* No file transfer either: file IO blocks a shutdown. */
		files_set_online(0);
		cast_set_online(0);
		stream = 0;
		/* Each repeated event cancels again while the frame hasn't
		 * completed. */
		uvc_frame_release();
	}
	return 0;
}

/* Rows bands of the system overlay blended into the last frame (0: none,
 * see overlay_blend). Shown in the heartbeat. */
static volatile unsigned int overlay_bands;

static void pc_hid_send_input_heartbeat(void)
{
	static unsigned char hb[PC_HID_REPORT_SIZE] __attribute__((aligned(64)));
	SceCtrlData pad;
	static unsigned char seq;

	memset(hb, 0, sizeof(hb));

	/* Snapshot of the REAL controller state as the console sees it
	 * right now (physical presses + whatever the ctrl driver merged),
	 * so the PC app can display ground truth for diagnosis. */
	memset(&pad, 0, sizeof(pad));
	ksceCtrlPeekBufferPositive(0, &pad, 1);

	hb[0] = HID_REPORT_ID_INPUT; /* diag rides on report id 1 for now */
	hb[1] = 0xC7; /* magic */
	hb[2] = pc_control_active ? 1 : 0;
	hb[3] = (unsigned char)(pc_hid_recv_ok & 0xFF);
	hb[4] = (unsigned char)((pc_hid_recv_ok >> 8) & 0xFF);
	/* hb[59] low nibble and hb[61] bits 3-7: the quit-the-game state up
	 * to build 126, then 0; the sound route since build 200 (set below).
	 * hb[5], hb[6], hb[58]: the same up to build 126, the file thread's
	 * state since build 135 (set below). */
	hb[7] = (unsigned char)(pc_buttons & 0xFF);
	hb[8] = (unsigned char)((pc_buttons >> 8) & 0xFF);
	hb[9]  = (unsigned char)(pad.buttons & 0xFF);
	hb[10] = (unsigned char)((pad.buttons >> 8) & 0xFF);
	hb[11] = (unsigned char)((pad.buttons >> 16) & 0xFF);
	hb[12] = (unsigned char)((pad.buttons >> 24) & 0xFF);
	hb[13] = pad.lx;
	hb[14] = pad.ly;
	hb[15] = pad.rx;
	hb[16] = pad.ry;
	hb[17] = (unsigned char)pc_ret_button_emu;
	hb[18] = 0; /* audio: last failure code, set below */
	hb[19] = 0; /* audio state: set below */
	hb[20] = ++seq;

	/* Video-side ground truth: is the UVC stream active and what did
	 * the host negotiate? */
	hb[21] = stream ? 1 : 0;
	hb[22] = uvc_probe_control_setting.bFormatIndex;
	hb[23] = uvc_probe_control_setting.bFrameIndex;
	hb[24] = (unsigned char)(uvc_probe_control_setting.dwFrameInterval & 0xFF);
	hb[25] = (unsigned char)((uvc_probe_control_setting.dwFrameInterval >> 8) & 0xFF);
	hb[26] = (unsigned char)((uvc_probe_control_setting.dwFrameInterval >> 16) & 0xFF);
	hb[27] = (unsigned char)((uvc_probe_control_setting.dwFrameInterval >> 24) & 0xFF);

	/* Touch-injection ground truth: hook install status + current
	 * injected state. */
	hb[28] = (unsigned char)((touch_peek_hook_uid > 0 ? 1 : 0) |
	                         (touch_peek_region_hook_uid > 0 ? 2 : 0) |
	                         (touch_read_hook_uid > 0 ? 4 : 0) |
	                         (touch_read_region_hook_uid > 0 ? 8 : 0) |
	                         (touch_peek2_hook_uid > 0 ? 16 : 0) |
	                         (touch_read2_hook_uid > 0 ? 32 : 0) |
	                         (touch_peek_region_ext_hook_uid > 0 ? 64 : 0));
	/* bit 0 front finger, 1 PS, 2 VOL+, 3 VOL-, 4 rear finger,
	 * 5 stick emulation on (build 123), 6 system overlay in the picture
	 * (build 126) */
	hb[29] = (pc_touch_any(SCE_TOUCH_PORT_FRONT) ? 0x01 : 0) |
	         ((pc_kbuttons & SCE_CTRL_PSBUTTON) ? 0x02 : 0) |
	         ((pc_kbuttons & SCE_CTRL_VOLUP) ? 0x04 : 0) |
	         ((pc_kbuttons & SCE_CTRL_VOLDOWN) ? 0x08 : 0) |
	         (pc_touch_any(SCE_TOUCH_PORT_BACK) ? 0x10 : 0) |
	         (pc_analog_on ? 0x20 : 0) |
	         ((stream && overlay_bands) ? 0x40 : 0);
	/* Reads patched per panel since the last heartbeat. */
	hb[30] = touch_patched_reads[SCE_TOUCH_PORT_FRONT];
	hb[31] = touch_patched_reads[SCE_TOUCH_PORT_BACK];
	hb[32] = h_peek;
	hb[33] = h_peekR;
	hb[34] = h_read;
	hb[35] = h_readR;
	hb[36] = h_peek2;
	hb[37] = h_read2;
	/* Rear touchpad active area (little-endian): min X, max X, min Y, max Y. */
	hb[38] = (unsigned char)(rear_panel_info.minAaX & 0xFF);
	hb[39] = (unsigned char)(((unsigned short)rear_panel_info.minAaX >> 8) & 0xFF);
	hb[40] = (unsigned char)((unsigned short)rear_panel_info.maxAaX & 0xFF);
	hb[41] = (unsigned char)(((unsigned short)rear_panel_info.maxAaX >> 8) & 0xFF);
	hb[42] = (unsigned char)(rear_panel_info.minAaY & 0xFF);
	hb[43] = (unsigned char)(((unsigned short)rear_panel_info.minAaY >> 8) & 0xFF);
	hb[44] = (unsigned char)((unsigned short)rear_panel_info.maxAaY & 0xFF);
	hb[45] = (unsigned char)(((unsigned short)rear_panel_info.maxAaY >> 8) & 0xFF);
	hb[46] = (unsigned char)((svc_peek_hook_uid > 0 ? 1 : 0) |
	                         (svc_peek_region_hook_uid > 0 ? 2 : 0) |
	                         (svc_read_hook_uid > 0 ? 4 : 0) |
	                         (svc_read_region_hook_uid > 0 ? 8 : 0));
	/* Bits 2-3: where the frame buffer is (FRAME_MEM_*). */
	hb[47] = (unsigned char)((real_touch_seen ? 1 : 0) | (real_touch_down ? 2 : 0) |
	                         (frame_mem << 2));
	hb[48] = (unsigned char)(real_touch_x & 0xFF);
	hb[49] = (unsigned char)((real_touch_x >> 8) & 0xFF);
	hb[50] = (unsigned char)(real_touch_y & 0xFF);
	hb[51] = (unsigned char)((real_touch_y >> 8) & 0xFF);
	hb[52] = touch_edge_history;
	hb[53] = last_read_count;
	hb[54] = (unsigned char)(rx_sequence & 0xFF);
	hb[55] = (unsigned char)((rx_sequence >> 8) & 0xFF);
	hb[56] = (unsigned char)((rx_sequence >> 16) & 0xFF);
	hb[57] = (unsigned char)((rx_sequence >> 24) & 0xFF);
	{
		/* USB audio: state, packets/4, errors, underruns, last failure
		 * code; the sound route and the mixers' modes (audio.h). */
		unsigned char xruns, route, route_bits;

		audio_heartbeat(&hb[19], &hb[60], &hb[62], &xruns, &hb[18]);
		audio_route_heartbeat(&route, &route_bits);
		hb[59] = (unsigned char)((xruns << 4) | (route & 0x0F));
		/* Bits 0-1: the Vita's speaker during sound capture
		 * (speaker.h); bits 2-7: the route (audio.h). */
		hb[61] = (unsigned char)((speaker_state() & 3) | (route_bits & 0xFC));
	}
	/* File transfer: where its thread is, and counters (files.h). */
	files_heartbeat(&hb[5], &hb[6], &hb[58]);
	hb[63] = VITASYNC_HB_BUILD;	/* version.h */

	ep2_try_send(hb, 64);
	touch_patched_reads[SCE_TOUCH_PORT_FRONT] = 0;
	touch_patched_reads[SCE_TOUCH_PORT_BACK] = 0;
}

static int uvc_frame_init(unsigned int size);
static int uvc_frame_term();
static int frame_ahead(unsigned int sent_us);
static void uvc_frame2_term(void);

#if defined(USB_PROBE) || defined(PLANES_PROBE) || defined(TIMING_PROBE)
#include <psp2kern/io/fcntl.h>
#include <psp2kern/io/stat.h>
#include <stdio.h>

/* Test flavours only: one line appended to a file on ur0:data, synced at
 * once so a forced power-off keeps it. uvc_thread or hooks only. */
static void probe_write(const char *file, const char *buf, int len, int truncate)
{
	SceUID fd;
	int st;

	ksceIoMkdir("ur0:data", 6);
	fd = ksceIoOpen(file, SCE_O_WRONLY | SCE_O_CREAT |
			(truncate ? SCE_O_TRUNC : SCE_O_APPEND), 6);
	if (fd < 0)
		return;
	ksceIoWrite(fd, buf, len);
	ksceIoSyncByFd(fd, &st);
	ksceIoClose(fd);
}
#endif

#if defined(DISPLAY_OFF_OLED) || defined(DISPLAY_OFF_LCD)
static int prev_brightness;
#endif

/* The USB controller's registers (bus 2), from SceUdcd's data segment: set by
 * udcd_regs_find when SceUdcd is the one read on 2026-12-12, else NULL.
 * SceUdcd fills in the address itself when it starts. */
#define UDCD_NID		0x7C44A78Bu
#define UDCD_REGS_OFF		0x165C
static volatile unsigned int *volatile *udcd_regs;
#define REG_INTR	(0x24 / 4)	/* bit 0 setup, 1 status stage, 5 data */
#define REG_EP0_CTL	(0x230 / 4)
#define REG_EP0_STAGE	(0x234 / 4)
#define REG_EP0_COUNT	(0x238 / 4)	/* bytes in EP0's FIFO */

/* In the stub, not the header (as in sceaudio.c). */
int module_get_offset(SceUID pid, SceUID modid, int segidx, size_t offset,
		      uintptr_t *addr);

static void udcd_regs_find(const tai_module_info_t *udcd)
{
	uintptr_t p;

	if (udcd->module_nid == UDCD_NID &&
	    module_get_offset(KERNEL_PID, udcd->modid, 1, UDCD_REGS_OFF, &p) >= 0)
		udcd_regs = (volatile unsigned int *volatile *)p;
}

#ifdef USB_PROBE
/* EP0 events for the probe flavour, in RAM: no file IO in USB callbacks.
 * probe_ep0_thread writes them once EP0 has been quiet. */
struct ep0_ev {
	unsigned int us;
	char what;		/* S setup, s send, r receive queued, d its data is
				 * there (ret: us waited), c receive done */
	unsigned char type, req;
	unsigned short value, index, length;
	int ret;
	/* The controller's EP0 registers then. */
	unsigned int intr, stage, count, ctl;
};
#define EP0_EV_RING	64
static struct ep0_ev ep0_ev_ring[EP0_EV_RING];
static volatile unsigned int ep0_ev_head;
static volatile unsigned int probe_uvc_loops, probe_watchdog_loops;
/* Receives queued with the last request's status stage not handled yet, the
 * longest wait for the data, and the waits given up. */
static volatile unsigned int ep0_late_status, ep0_wait_max, ep0_wait_fail;

static void ep0_ev(char what, const SceUdcdEP0DeviceRequest *r, int ret)
{
	struct ep0_ev *e = &ep0_ev_ring[__sync_fetch_and_add(&ep0_ev_head, 1) %
					EP0_EV_RING];

	e->us = (unsigned int)ksceKernelGetSystemTimeWide();
	e->what = what;
	e->type = r ? r->bmRequestType : 0;
	e->req = r ? r->bRequest : 0;
	e->value = r ? r->wValue : 0;
	e->index = r ? r->wIndex : 0;
	e->length = r ? r->wLength : 0;
	e->ret = ret;
	if (udcd_regs && *udcd_regs) {
		volatile unsigned int *regs = *udcd_regs;

		e->intr = regs[REG_INTR];
		e->stage = regs[REG_EP0_STAGE];
		e->count = regs[REG_EP0_COUNT];
		e->ctl = regs[REG_EP0_CTL];
	}
}

#define EP0_EV(what, r, ret)	ep0_ev(what, r, ret)
#else
#define EP0_EV(what, r, ret)	((void)0)
#endif

static int usb_ep0_req_send(const void *data, unsigned int size)
{
	static SceUdcdDeviceRequest req;
	int ret;

	req = (SceUdcdDeviceRequest){
		.endpoint = &endpoints[0],
		.data = (void *)data,
		.attributes = 0,
		.size = size,
		.isControlRequest = 0,
		.onComplete = NULL,
		.transmitted = 0,
		.returnCode = 0,
		.next = NULL,
		.unused = NULL,
		.physicalAddress = NULL
	};

	ksceKernelDcacheCleanRange(data, size);

	ret = ksceUdcdReqSend(&req);
	EP0_EV('s', NULL, ret);
	return ret;
}

static void usb_ep0_req_recv_on_complete(SceUdcdDeviceRequest *req);

#define EP0_DATA_WAIT_US	500

/*
 * Waits for the data of the receive just queued on EP0. The PC sends it right
 * after the request, some 20 us later. SceUdcd handles the interrupts it finds
 * together in a fixed order: when the end of the last request (its status
 * stage) comes with or just after this one, it would take it for this one's
 * and end it before its data, with the same freeze as in
 * uvc_udcd_process_request. It doesn't when EP0's FIFO has something.
 */
static void ep0_wait_data(void)
{
	volatile unsigned int *regs;
	SceInt64 t0;
	unsigned int us = 0;

	if (!udcd_regs || !*udcd_regs)
		return;
	regs = *udcd_regs;
#ifdef USB_PROBE
	if (regs[REG_INTR] & 2)
		ep0_late_status++;
#endif
	t0 = ksceKernelGetSystemTimeWide();
	while (!regs[REG_EP0_COUNT] && us < EP0_DATA_WAIT_US)
		us = (unsigned int)(ksceKernelGetSystemTimeWide() - t0);
#ifdef USB_PROBE
	if (us > ep0_wait_max)
		ep0_wait_max = us;
	if (us >= EP0_DATA_WAIT_US)
		ep0_wait_fail++;
#endif
	EP0_EV('d', NULL, us);
}

static int usb_ep0_enqueue_recv_for_req(const SceUdcdEP0DeviceRequest *ep0_req)
{
	static SceUdcdDeviceRequest req;
	int ret;
	unsigned int size;

	pending_recv.ep0_req = *ep0_req;
	/* Never more than the buffer holds, whatever wLength says. */
	size = pending_recv.ep0_req.wLength;
	if (size > sizeof(pending_recv.buffer))
		size = sizeof(pending_recv.buffer);

	req = (SceUdcdDeviceRequest){
		.endpoint = &endpoints[0],
		.data = (void *)pending_recv.buffer,
		.attributes = 0,
		.size = size,
		.isControlRequest = 0,
		.onComplete = &usb_ep0_req_recv_on_complete,
		.transmitted = 0,
		.returnCode = 0,
		.next = NULL,
		.unused = NULL,
		.physicalAddress = NULL
	};

	ksceKernelDcacheCleanInvalidateRange(pending_recv.buffer, size);

	ret = ksceUdcdReqRecv(&req);
	EP0_EV('r', NULL, ret);
	if (ret >= 0 && size)
		ep0_wait_data();
	return ret;
}

static int uvc_frame_req_init(void)
{
	uvc_frame_req_evflag = ksceKernelCreateEventFlag("uvc_frame_req_evflag", 0, 0, NULL);
	if (uvc_frame_req_evflag < 0) {
		return uvc_frame_req_evflag;
	}

	return 0;
}

static int uvc_frame_req_fini(void)
{
	int ret;

	ret = ksceKernelDeleteEventFlag(uvc_frame_req_evflag);
	if (ret < 0)
		return ret;

	return 0;
}

/* When the last frame's request completed (us, 32 bits). */
static volatile unsigned int uvc_frame_done_us;
/* When it was queued (uvc_thread only). */
static unsigned int uvc_frame_sent_us;

static void uvc_frame_req_submit_phycont_on_complete(SceUdcdDeviceRequest *req)
{
	uvc_frame_done_us = (unsigned int)ksceKernelGetSystemTimeWide();
	uvc_frame_pending = 0;
	ksceKernelSetEventFlag(uvc_frame_req_evflag, 1);
}

static int uvc_frame_req_submit_phycont(const void *data, unsigned int size)
{
	static SceUdcdDeviceRequest req;
	int ret;

	req = (SceUdcdDeviceRequest){
		.endpoint = &endpoints[1],
		.data = (void *)data,
		.attributes = SCE_UDCD_DEVICE_REQUEST_ATTR_PHYCONT,
		.size = size,
		.isControlRequest = 0,
		.onComplete = uvc_frame_req_submit_phycont_on_complete,
		.transmitted = 0,
		.returnCode = 0,
		.next = NULL,
		.unused = NULL,
		.physicalAddress = NULL
	};

	/* Not once the video has stopped, the system is going down
	 * (sysevent_handler) or USB is being given away (usb_yield). Pending
	 * is set before the check and the stoppers clear stream before
	 * testing pending (uvc_frame_release), so either we see the stop or
	 * they see this frame. */
	uvc_frame_pending = 1;
	__sync_synchronize();
	if (!stream || going_down || usb_yielded) {
		uvc_frame_pending = 0;
		return 0;
	}
	uvc_frame_sent_ms = (unsigned int)(ksceKernelGetSystemTimeWide() / 1000);
	/* A release while nothing waited leaves the flag set: it must not
	 * end this frame's wait early. (A poll that clears what it finds;
	 * it fails harmlessly when the flag isn't set.) */
	{
		unsigned int stale;

		ksceKernelPollEventFlag(uvc_frame_req_evflag, 1,
					SCE_EVENT_WAITOR | SCE_EVENT_WAITCLEAR_PAT,
					&stale);
	}
	uvc_frame_sent_us = (unsigned int)ksceKernelGetSystemTimeWide();
	ret = ksceUdcdReqSend(&req);
	if (ret < 0) {
		uvc_frame_pending = 0;
		return ret;
	}

	/* The next frame's work, while this one goes out. A stop meanwhile
	 * (uvc_frame_release) sees the frame pending and sets the flag: the
	 * wait below then returns at once. */
	if (frame_ahead(uvc_frame_sent_us))
		return 0;	/* it saw the flag (and cleared it) */

	BC(bc_uvc_where, 5);
	uvc_frame_waiting = 1;
	ret = ksceKernelWaitEventFlagCB(uvc_frame_req_evflag, 1, SCE_EVENT_WAITOR |
					SCE_EVENT_WAITCLEAR_PAT, NULL, NULL);
	uvc_frame_waiting = 0;
	BC(bc_uvc_where, 6);

	return ret;
}

static void uvc_handle_video_streaming_req_recv(const SceUdcdEP0DeviceRequest *req)
{
	struct uvc_streaming_control *streaming_control =
		(struct uvc_streaming_control *)pending_recv.buffer;

	switch (req->wValue >> 8) {
	case UVC_VS_PROBE_CONTROL:
		switch (req->bRequest) {
		case UVC_SET_CUR:
			uvc_probe_control_setting.bFormatIndex = streaming_control->bFormatIndex;
			uvc_probe_control_setting.bFrameIndex = streaming_control->bFrameIndex;
			uvc_probe_control_setting.dwFrameInterval = streaming_control->dwFrameInterval;
			break;
		}
		break;
	case UVC_VS_COMMIT_CONTROL:
		switch (req->bRequest) {
		case UVC_SET_CUR:
			uvc_probe_control_setting.bFormatIndex = streaming_control->bFormatIndex;
			uvc_probe_control_setting.bFrameIndex = streaming_control->bFrameIndex;
			uvc_probe_control_setting.dwFrameInterval = streaming_control->dwFrameInterval;

			/* The last video's end may not have been noticed yet
			 * (uvc_watchdog_thread): its frame, unread for nearly
			 * a second, must not stop this one. */
			uvc_frame_sent_ms = (unsigned int)(ksceKernelGetSystemTimeWide() / 1000);
			__sync_synchronize();
			stream = 1;
			ksceKernelSetEventFlag(uvc_event_flag_id, 1);
			break;
		}
		break;
	}
}

/* Handles the completion of an EP0 receive we ourselves queued. Used both
 * for the UVC probe/commit SET_CUR flow and for HID SET_REPORT (PC control
 * data pushed over the control endpoint instead of the interrupt OUT one). */
void usb_ep0_req_recv_on_complete(SceUdcdDeviceRequest *req)
{
	EP0_EV('c', &pending_recv.ep0_req, req->returnCode);
	switch (pending_recv.ep0_req.wIndex & 0xFF) {
	case STREAM_INTERFACE:
		uvc_handle_video_streaming_req_recv(&pending_recv.ep0_req);
		break;
	case PC_HID_INTERFACE:
		/* No cache invalidate in either branch, as for UVC's SET_CUR:
		 * SceUdcd copies EP0 data into the buffer through the cache,
		 * and an invalidate drops it (the wheel's SET_REPORT read
		 * 00 00 that way, transmitted 2, 2026-12-11). */
		if (pending_recv.ep0_req.bRequest == HID_SET_REPORT &&
		    pending_recv.ep0_req.wValue == HID_FEATURE_WHEEL_RES &&
		    req->transmitted >= 2) {
			if (pending_recv.buffer[0] == CAST_HID_WHEEL_RES_ID) {
				hid_wheel_res_on = pending_recv.buffer[1] & 1;
				if (hid_wheel_res_on)
					cast_pc_probed();
			}
		} else if (pending_recv.ep0_req.bRequest == HID_SET_REPORT &&
		    req->transmitted >= 7) {
			if (pc_hid_recv_ok < 0xFFFF)
				pc_hid_recv_ok++;
			pc_hid_report_received(pending_recv.buffer);
		}
		break;
	}
}

static void uvc_handle_interface_ctrl_req(const SceUdcdEP0DeviceRequest *req)
{
}

static void uvc_handle_input_terminal_req(const SceUdcdEP0DeviceRequest *req)
{
}

static void uvc_handle_output_terminal_req(const SceUdcdEP0DeviceRequest *req)
{
}

static void uvc_handle_video_streaming_req(const SceUdcdEP0DeviceRequest *req)
{
	switch (req->wValue >> 8) {
	case UVC_VS_PROBE_CONTROL:
		switch (req->bRequest) {
		case UVC_GET_INFO:
			break;
		case UVC_GET_LEN:
			break;
		case UVC_GET_MIN:
		case UVC_GET_MAX:
		case UVC_GET_DEF:
			usb_ep0_req_send(&uvc_probe_control_setting_default,
					 sizeof(uvc_probe_control_setting_default));
			break;
		case UVC_GET_CUR:
			usb_ep0_req_send(&uvc_probe_control_setting,
					 sizeof(uvc_probe_control_setting));
			break;
		case UVC_SET_CUR:
			usb_ep0_enqueue_recv_for_req(req);
			break;
		}
		break;
	case UVC_VS_COMMIT_CONTROL:
		switch (req->bRequest) {
		case UVC_GET_INFO:
			break;
		case UVC_GET_LEN:
			break;
		case UVC_GET_CUR:
			usb_ep0_req_send(&uvc_probe_control_setting,
					 sizeof(uvc_probe_control_setting));
			break;
		case UVC_SET_CUR:
			usb_ep0_enqueue_recv_for_req(req);
			break;
		}
		break;
	}
}

static void uvc_handle_video_abort(void)
{
	BC(bc_abort_n, bc_abort_n + 1);
	BC(bc_abort_step, 1);
	if (stream) {
		stream = 0;

		ksceUdcdClearFIFO(&endpoints[1]);
		BC(bc_abort_step, 2);
		pc_control_release();
		BC(bc_abort_step, 3);
		/* HID is left alone: the EP3 receive is still queued and
		 * re-arms itself. Queuing it again here (as before build 111)
		 * put the same request on EP3 twice. */
	}
	/* Even when stream was already 0: after a video stop the last frame
	 * can stay queued, with uvc_thread waiting on it. */
	uvc_frame_release();
	BC(bc_abort_step, 9);
}

static void uvc_handle_set_interface(const SceUdcdEP0DeviceRequest *req)
{
	if ((req->wIndex == STREAM_INTERFACE) && (req->wValue == 0))
		uvc_handle_video_abort();
	if (req->wIndex == AUDIO_STREAM_INTERFACE)
		audio_set_streaming(req->wValue == 1);
}

static void uvc_handle_clear_feature(const SceUdcdEP0DeviceRequest *req)
{
	switch (req->wValue) {
	case USB_FEATURE_ENDPOINT_HALT:
		if ((req->wIndex & USB_ENDPOINT_ADDRESS_MASK) ==
		    endpoints[1].endpointNumber) {
			uvc_handle_video_abort();
		}
		break;
	}
}

static volatile int usb_driver_running;	/* defined with uvc_driver_start */
#ifdef USB_PROBE
/* Callback counts, for the probe's lines (no file IO in callbacks). */
static volatile unsigned int probe_attach_n, probe_detach_n;
static volatile unsigned int probe_drv_start_n, probe_drv_stop_n;
#endif

static int uvc_udcd_process_request(int recipient, int arg, SceUdcdEP0DeviceRequest *req, void *user_data)
{
	if (arg < 0)
		return -1;
	/* udcd keeps calling us after VitaShell's USB transfer has replaced
	 * our device. We used to take its storage class request GET_MAX_LUN
	 * (0xA1 0xFE, interface 0) for one of ours and answer nothing: the PC
	 * waited 10 s before mounting (usbmon, 2026-11-25). */
	if (usb_yielded || !usb_driver_running)
		return -1;
	EP0_EV('S', req, arg);
	BOOT_EV("EP0 request (type, request, value)",
		(unsigned int)req->bmRequestType << 24 |
		(unsigned int)req->bRequest << 16 | req->wValue);

#ifdef DEBUG
	{
		unsigned int h = bc_ep0_head;
		struct bc_ep0_req *e = &bc_ep0_ring[h % BC_EP0_RING];

		e->type = req->bmRequestType;
		e->req = req->bRequest;
		e->value = req->wValue;
		e->index = req->wIndex;
		e->length = req->wLength;
		bc_ep0_head = h + 1;
	}
#endif

	switch (req->bmRequestType) {
	case USB_CTRLTYPE_DIR_DEVICE2HOST |
	     USB_CTRLTYPE_TYPE_CLASS |
	     USB_CTRLTYPE_REC_INTERFACE: /* 0xA1 */
		switch (req->wIndex & 0xFF) {
		case CONTROL_INTERFACE:
			switch (req->wIndex >> 8) {
			case INTERFACE_CTRL_ID:
				uvc_handle_interface_ctrl_req(req);
				break;
			case INPUT_TERMINAL_ID:
				uvc_handle_input_terminal_req(req);
				break;
			case OUTPUT_TERMINAL_ID:
				uvc_handle_output_terminal_req(req);
				break;
			}
			break;
		case STREAM_INTERFACE:
			uvc_handle_video_streaming_req(req);
			break;
		case PC_HID_INTERFACE:
			if (req->bRequest == USB_REQ_GET_DESCRIPTOR &&
				(req->wValue >> 8) == HID_DESCRIPTOR_REPORT) {
				hid_wheel_res_on = 0;
				usb_ep0_req_send(hid_report_descriptor, sizeof(hid_report_descriptor));
			} else if (req->bRequest == HID_GET_REPORT &&
				   req->wValue == HID_FEATURE_WHEEL_RES) {
				static unsigned char res[2] __attribute__((aligned(64)));

				res[0] = CAST_HID_WHEEL_RES_ID;
				res[1] = hid_wheel_res_on ? 1 : 0;
				usb_ep0_req_send(res, req->wLength < sizeof(res) ?
						 req->wLength : sizeof(res));
			}
			break;
		}
		break;
	case USB_CTRLTYPE_DIR_DEVICE2HOST |
	     USB_CTRLTYPE_TYPE_VENDOR |
	     USB_CTRLTYPE_REC_INTERFACE: /* 0xC1 */
		/* Cast counters (cast.h). */
		if ((req->wIndex & 0xFF) == CAST_INTERFACE &&
		    req->bRequest == CAST_REQ_STATS) {
			static struct cast_stats stats __attribute__((aligned(64)));

			cast_get_stats(&stats);
			usb_ep0_req_send(&stats, req->wLength < sizeof(stats) ?
					 req->wLength : sizeof(stats));
		} else if ((req->wIndex & 0xFF) == CAST_INTERFACE &&
			   req->bRequest == CAST_REQ_VERSION) {
			static struct cast_version version __attribute__((aligned(64)));

			cast_get_version(&version);
			usb_ep0_req_send(&version, req->wLength < sizeof(version) ?
					 req->wLength : sizeof(version));
		}
		break;
	case USB_CTRLTYPE_DIR_HOST2DEVICE |
	     USB_CTRLTYPE_TYPE_CLASS |
	     USB_CTRLTYPE_REC_INTERFACE: /* 0x21 */
		switch (req->wIndex & 0xFF) {
		case CONTROL_INTERFACE:
			switch (req->wIndex >> 8) {
			case INTERFACE_CTRL_ID:
				uvc_handle_interface_ctrl_req(req);
				break;
			case INPUT_TERMINAL_ID:
				uvc_handle_input_terminal_req(req);
				break;
			case OUTPUT_TERMINAL_ID:
				uvc_handle_output_terminal_req(req);
				break;
			}
			break;
		case STREAM_INTERFACE:
			uvc_handle_video_streaming_req(req);
			break;
		case PC_HID_INTERFACE:
			/*
			 * Windows may deliver HID Output Reports via a
			 * SET_REPORT class request on EP0 instead of (or in
			 * addition to) the interrupt OUT endpoint. Any
			 * SET_REPORT whose data starts with ID 2 is applied,
			 * whatever its type (Output or Feature): Linux can
			 * only send it on EP0 as a Feature report, which is
			 * how testing/ep0_input.py checks this path.
			 */
			if (req->bRequest == HID_SET_REPORT) {
				usb_ep0_enqueue_recv_for_req(req);
			}
			break;
		}
		break;
	case USB_CTRLTYPE_DIR_DEVICE2HOST |
	     USB_CTRLTYPE_TYPE_STANDARD |
	     USB_CTRLTYPE_REC_INTERFACE: /* 0x81 */
		if ((req->wIndex & 0xFF) == PC_HID_INTERFACE &&
		    req->bRequest == USB_REQ_GET_DESCRIPTOR &&
		    ((req->wValue >> 8) & 0xFF) == HID_DESCRIPTOR_REPORT) {
			hid_wheel_res_on = 0;
			usb_ep0_req_send(hid_report_descriptor, sizeof(hid_report_descriptor));
		}
		break;
	case USB_CTRLTYPE_DIR_HOST2DEVICE |
	     USB_CTRLTYPE_TYPE_STANDARD |
	     USB_CTRLTYPE_REC_INTERFACE: /* 0x01 */
		switch (req->bRequest) {
		case USB_REQ_SET_INTERFACE:
			uvc_handle_set_interface(req);
			break;
		}
		break;
	case USB_CTRLTYPE_DIR_HOST2DEVICE |
	     USB_CTRLTYPE_TYPE_STANDARD |
	     USB_CTRLTYPE_REC_ENDPOINT: /* 0x02 */
		switch (req->bRequest) {
		case USB_REQ_CLEAR_FEATURE:
			uvc_handle_clear_feature(req);
			break;
		}
		break;
	case USB_CTRLTYPE_DIR_DEVICE2HOST |
	     USB_CTRLTYPE_TYPE_STANDARD |
	     USB_CTRLTYPE_REC_DEVICE: /* 0x80 */
		switch (req->wValue >> 8) {
		case 0x0A: /* USB_DT_DEBUG */
			break;
		}
		break;
	default:
		break;
	}

	/*
	 * SceUdcd looks at bRequest again once we return, without looking at
	 * the request's type: 1, 3, 5, 9 and 11 are standard requests without
	 * data to it, and it lets the controller end the transfer at once.
	 * UVC's SET_CUR is 1 too, and HID's SET_REPORT 9, with data: when the
	 * data came that early (requests sent back to back), the PC saw the
	 * request succeed while SceUdcd was still reading the FIFO, which then
	 * emptied, and SceUdcd waits for the missing bytes with interrupts off
	 * and no time limit. That froze the Vita at `watch start` ("Failed to
	 * query (GET_CUR) UVC probe control : -110", 2026-11-21 to 12-11).
	 * req is SceUdcd's own copy: hide the number from it. pending_recv has
	 * the real one. Test V5.
	 */
	if (req->bmRequestType & USB_CTRLTYPE_TYPE_MASK)
		req->bRequest = 0;

	return 0;
}

static int uvc_udcd_change_setting(int interfaceNumber, int alternateSetting, int bus)
{
	BOOT_EV("setting (interface, alternate)", interfaceNumber << 8 | alternateSetting);
	/* The PC opens (alternate 1) or closes (alternate 0) the audio device.
	 * Also seen as SET_INTERFACE in uvc_handle_set_interface; both are
	 * harmless together. */
	if (interfaceNumber == AUDIO_STREAM_INTERFACE)
		audio_set_streaming(alternateSetting == 1);
	return 0;
}

#ifdef DEBUG
/* Counted here, logged by uvc_thread (no file IO in USB callbacks). */
static volatile unsigned int dbg_attach_n, dbg_detach_n;
static volatile int dbg_attach_usb_version;
#endif

static int uvc_udcd_attach(int usb_version, void *user_data)
{
#ifdef USB_PROBE
	probe_attach_n++;
#endif
#ifdef DEBUG
	dbg_attach_usb_version = usb_version;
	dbg_attach_n++;
#endif
	BC(bc_attach_step, 1);
	BOOT_EV("attach", usb_version);

	ksceUdcdClearFIFO(&endpoints[1]);
	ksceUdcdClearFIFO(&endpoints[2]);
	ksceUdcdClearFIFO(&endpoints[3]);
	BC(bc_attach_step, 3);
	pc_control_release();
	BC(bc_attach_step, 4);
	pc_hid_start_receive();
	BC(bc_attach_step, 9);
	BOOT_EV("attach: receive queued", 0);
	files_set_online(1);
	cast_set_online(1);
	BOOT_EV("attach done", 0);

#if defined(DISPLAY_OFF_OLED)
	prev_brightness = ksceOledGetBrightness();
	ksceOledDisplayOff();
#elif defined(DISPLAY_OFF_LCD)
	prev_brightness = ksceLcdGetBrightness();
	ksceLcdDisplayOff();
#endif

	return 0;
}

static void uvc_udcd_detach(void *user_data)
{
#ifdef USB_PROBE
	probe_detach_n++;
#endif
#ifdef DEBUG
	dbg_detach_n++;
#endif
	BC(bc_detach_step, 1);
	BOOT_EV("detach", 0);
	hid_wheel_res_on = 0;
	audio_set_streaming(0);
	files_set_online(0);
	cast_set_online(0);
	uvc_handle_video_abort();
	BC(bc_detach_step, 2);
	ksceUdcdReqCancelAll(&endpoints[3]);
	BC(bc_detach_step, 3);
	pc_control_release();
	BC(bc_detach_step, 9);
	BOOT_EV("detach done", 0);

#if defined(DISPLAY_OFF_OLED)
	ksceOledDisplayOn();
	ksceOledSetBrightness(prev_brightness);
#elif defined(DISPLAY_OFF_LCD)
	ksceLcdDisplayOn();
	ksceLcdSetBrightness(prev_brightness);
#endif
}

static void uvc_udcd_configure(int usb_version, int desc_count, SceUdcdInterfaceSettings *settings, void *user_data)
{
}

/* udcd calls these when our driver is started or stopped, including when
 * VitaShell's USB transfer stops every driver as it opens. One of the two
 * signals the retake check in uvc_thread relies on. (usb_driver_running is
 * declared above uvc_udcd_process_request.) */
#ifdef DEBUG
static volatile unsigned int dbg_drv_start_n, dbg_drv_stop_n;
#endif

static int uvc_driver_start(int size, void *p, void *user_data)
{
	BOOT_EV("our driver starts", 0);
	usb_driver_running = 1;
#ifdef USB_PROBE
	probe_drv_start_n++;
#endif
#ifdef DEBUG
	dbg_drv_start_n++;
#endif
	return 0;
}

static int uvc_driver_stop(int size, void *p, void *user_data)
{
	BOOT_EV("our driver stops", 0);
	usb_driver_running = 0;
#ifdef USB_PROBE
	probe_drv_stop_n++;
#endif
	stream = 0;
	uvc_frame_release();
#ifdef DEBUG
	dbg_drv_stop_n++;
#endif
	return 0;
}

uint32_t cast_usb_state(void)
{
	return (usb_driver_running && !usb_yielded ? VSC_ST_USB : 0) |
	       (stream ? VSC_ST_VIDEO : 0);
}

static SceUdcdDriver uvc_udcd_driver = {
	.driverName			= UVC_DRIVER_NAME,
	.numEndpoints			= 8,
	.endpoints			= endpoints,
	.interface			= &interface,
	.descriptor_hi			= &devdesc_hi,
	.configuration_hi		= &config_hi,
	.descriptor			= &devdesc_full,
	.configuration			= &config_full,
	.stringDescriptors		= NULL,
	.stringDescriptorProduct	= &string_descriptor_product,
	.stringDescriptorSerial		= &string_descriptor_serial,
	.processRequest			= &uvc_udcd_process_request,
	.changeSetting			= &uvc_udcd_change_setting,
	.attach				= &uvc_udcd_attach,
	.detach				= &uvc_udcd_detach,
	.configure			= &uvc_udcd_configure,
	.start				= &uvc_driver_start,
	.stop				= &uvc_driver_stop,
	.user_data			= NULL
};

static int uvc_frame_transfer(struct uvc_frame *frame, unsigned int frame_size,
			      int fid, int eof)
{
	int ret;

	frame->header[0] = UVC_PAYLOAD_HEADER_SIZE;
	frame->header[1] = UVC_STREAM_EOH;

	if (fid)
		frame->header[1] |= UVC_STREAM_FID;
	if (eof)
		frame->header[1] |= UVC_STREAM_EOF;

	ret = uvc_frame_req_submit_phycont(frame->header, frame_size);
	if (ret < 0) {
		return ret;
	}

	return 0;
}

int uvc_start(void);
int uvc_stop(void);
static int usb_takeover(void);
static void usb_restore_mtp(void);

static inline unsigned int display_to_iftu_pixelformat(unsigned int fmt)
{
	switch (fmt) {
	case SCE_DISPLAY_PIXELFORMAT_A8B8G8R8:
	default:
		return SCE_IFTU_PIXELFORMAT_BGRX8888;
	case SCE_DISPLAY_PIXELFORMAT_BGRA5551:
		return SCE_IFTU_PIXELFORMAT_BGRA5551;
	}
}

static inline unsigned int display_pixelformat_bpp(unsigned int fmt)
{
	switch (fmt) {
	case SCE_DISPLAY_PIXELFORMAT_A8B8G8R8:
	default:
		return 4;
	case SCE_DISPLAY_PIXELFORMAT_BGRA5551:
		return 2;
	}
}

static SceIftuCscParams RGB_to_YCbCr_JPEG_csc_params = {
	0, 0x202, 0x3FF,
	0, 0x3FF,     0,
	{
		{ 0x99, 0x12C,  0x3A},
		{0xFAA, 0xF57, 0x100},
		{0x100, 0xF2A, 0xFD7}
	}
};

/* A picture to NV12, scaled to dst_width x dst_height, at these physical
 * addresses (luma, chroma). */
static int iftu_to_nv12(uintptr_t dst_luma, uintptr_t dst_chroma,
			const SceDisplayFrameBufInfo *fb_info,
			int dst_width, int dst_height)
{
	uintptr_t src_paddr = fb_info->paddr;
	unsigned int src_width = fb_info->framebuf.width;
	unsigned int src_width_aligned = ALIGN(src_width, 16);
	unsigned int src_pitch = fb_info->framebuf.pitch;
	unsigned int src_height = fb_info->framebuf.height;
	unsigned int src_pixelfmt = fb_info->framebuf.pixelformat;
	unsigned int src_pixelfmt_bpp = display_pixelformat_bpp(src_pixelfmt);

	SceIftuConvParams params;
	memset(&params, 0, sizeof(params));
	params.size = sizeof(params);
	params.unk04 = 1;
	params.csc_params1 = &RGB_to_YCbCr_JPEG_csc_params;
	params.csc_params2 = NULL;
	params.csc_control = 1;
	params.unk14 = 0;
	params.unk18 = 0;
	params.unk1C = 0;
	params.alpha = 0xFF;
	params.unk24 = 0;

	SceIftuPlaneState_updated src;
	memset(&src, 0, sizeof(src));
	src.fb.pixelformat = display_to_iftu_pixelformat(src_pixelfmt);
	src.fb.width = src_width_aligned;
	src.fb.height = src_height;
	src.fb.leftover_stride = (src_pitch - src_width_aligned) * src_pixelfmt_bpp;
	src.fb.leftover_align = 0;
	src.fb.paddr0 = src_paddr;
	src.unk20 = 0;
	src.unk24 = 0;
	src.unk28 = 0;
	src.src_w = (src_width * 0x10000) / dst_width;
	src.src_h = (src_height * 0x10000) / dst_height;
	src.dst_x = 0;
	src.dst_y = 0;
	src.src_x = 0;
	src.src_y = 0;
	src.crop_top = 0;
	src.crop_bot = 0;
	src.crop_left = 0;
	src.crop_right = 0;

	SceIftuFrameBuf dst;
	memset(&dst, 0, sizeof(dst));
	dst.pixelformat = SCE_IFTU_PIXELFORMAT_NV12;
	dst.width = dst_width;
	dst.height = dst_height;
	dst.leftover_stride = 0;
	dst.leftover_align = 0;
	dst.paddr0 = dst_luma;
	dst.paddr1 = dst_chroma;

	return ksceIftuCsc(&dst, (SceIftuPlaneState *)&src, &params);
}

static int frame_convert_to_nv12(struct uvc_frame *frame,
				 const SceDisplayFrameBufInfo *fb_info,
				 int dst_width, int dst_height)
{
	uintptr_t paddr;

	ksceKernelGetPaddr(frame->data, &paddr);
	return iftu_to_nv12(paddr, paddr + dst_width * dst_height, fb_info,
			    dst_width, dst_height);
}

/*
 * System overlay (build 126). The display has two framebuffers per head:
 * index 0 is the running app's, index 1 belongs to SceShell and is
 * always set. The shell draws LiveArea itself there, and, over an app,
 * the keyboard (sceImeDialog), the volume bar, notifications and the
 * quick menu; elsewhere it is transparent (0,0,0,0). The display blends
 * it over index 0; the capture used to read index 0 only, so none of
 * those showed (build 125's probe, 2026-12-01: both 960x544, A8B8G8R8,
 * pitch 960).
 *
 * After IFTU has converted index 0 to NV12 (done when ksceIftuCsc
 * returns), overlay_blend reads index 1 from the shell's memory (by DMA,
 * rowdma.c, or else ksceKernelCopyFromUserProc, one row at a time) and
 * blends it into the NV12 frame on the CPU, as premultiplied alpha (the shell renders onto a
 * cleared transparent target). To stay cheap while nothing shows, one row
 * per band of 8 is sampled, one band in OVERLAY_ROUND each frame (so a new
 * overlay shows within 6 frames), the sampled row moving through the band
 * from one round to the next (always the middle row up to 2.0.0: bands
 * with content off that row were missed, strips of the keyboard missing).
 * Only bands with content and their neighbours are blended.
 *
 * What costs (timing probe, make TIMING=1, 2026-12-10): reading the
 * shell's framebuffer (CDRAM) runs at about 49 MB/s, 78 us a row, however
 * it is cut into calls; the USB send takes 17 ms a frame, the IFTU 2.3.
 * Build 126 read and converted every row of the bands on before each send
 * and stored into the uncached frame one word at a time: 17 frames/s with
 * the system keyboard up, 28 with the volume bar, 49 in a game without
 * overlay (52 on LiveArea).
 *
 * After 2.0.0 the overlay is kept converted, at the frame's size, in the
 * overlay cache (below; cached CDRAM, the kernel's memory having no room):
 * premultiplied luma, 255 - alpha, premultiplied chroma, and per row the
 * first and last group of 4 pixels with content. Before the send,
 * overlay_blend_cached converts whole the bands that just came on, then
 * blends every row of the bands on from the cache: a run of opaque groups
 * is one memcpy into the frame, a run of translucent ones one read, a
 * blend in a cached copy, one write. During the send (overlay_refresh, from
 * frame_ahead), the sampling of the bands off and one in OVERLAY_ROUND of
 * the rows of the bands on, read again, and converted for the next frame if
 * their hash changed (a change shows within 6 frames, 100 ms). At 960x544
 * the bands opaque from end to end skip the CPU: the IFTU converts them into
 * the frame (overlay_chip_bands), as they are at that moment. If the cache can't be allocated,
 * overlay_blend_direct does build 126's work (with the moving sample and
 * burst writes).
 *
 * Measured at 960x544: 58 frames/s with the keyboard or the volume bar up,
 * 60 without overlay (39, 42 and 53 before frame_ahead, 2026-12-12). Core 0
 * time a second, the rows read by the CPU then by DMA and the opaque bands
 * left to the IFTU (2026-12-13): keyboard 657 then 119 ms, volume bar (all
 * translucent) 378 then 302, no overlay 60 then 26. Most of what's left with
 * the volume bar is reading and writing the frame's memory to blend.
 */
#ifdef TIMING_PROBE
/* Timing probe (make TIMING=1, test only): where a frame's time goes,
 * one line a second in ur0:data/VitaSync_timing.txt. Microseconds. */
#define TIMING_FILE	"ur0:data/VitaSync_timing.txt"
enum { TM_FB, TM_CSC, TM_OVL, TM_READ, TM_CONV, TM_COMP, TM_CHIP, TM_BG, TM_SEND, TM_IDLE, TM_ALL, TM_N };
static unsigned int tm_ahead, tm_late;	/* frames prepared ahead; ready after the send's end */
static unsigned int tm_skipped, tm_partial, tm_ahead_end;
static int tm_err2;			/* the second buffer's allocation */
static int tm_dma_err;			/* rowdma_start */
static unsigned int tm_sum[TM_N], tm_max[TM_N], tm_frames, tm_reads;
static unsigned int tm_opaque, tm_mixed;	/* luma groups blended */
static unsigned int tm_batches, tm_chip_bands;
static unsigned int tm_dma_setup, tm_dma_wait, tm_dma_after;
/* DMA reads checked against the CPU's, since boot: different once, twice. */
static unsigned int tm_dma_checks, tm_dma_differ, tm_dma_wrong;
static unsigned int tm_now(void)
{
	return (unsigned int)ksceKernelGetSystemTimeWide();
}
static void tm_add(int i, unsigned int us)
{
	tm_sum[i] += us;
	if (us > tm_max[i])
		tm_max[i] = us;
}
#endif

#define OVERLAY_MAX_W		960
#define OVERLAY_MAX_H		544
#define OVERLAY_BAND		8
#define OVERLAY_BANDS		(OVERLAY_MAX_H / OVERLAY_BAND)
/* Frames with no overlay before the cache is freed (about 10 s). */
#define OVERLAY_IDLE_FRAMES	600
#define OVC_EMPTY		0xFFFF
/* Frames a whole look at the overlay takes: each reads one row out of this
 * many of the bands on, one band out of this many of the bands off. */
#define OVERLAY_ROUND		6

static unsigned int overlay_row[OVERLAY_MAX_W] __attribute__((aligned(64)));
static unsigned char overlay_band_on[OVERLAY_BANDS];
static unsigned char overlay_band_new[OVERLAY_BANDS];
static unsigned char overlay_found[OVERLAY_BANDS];
static unsigned char overlay_seen[OVERLAY_BANDS];
static unsigned int overlay_phase;
static unsigned int overlay_pass;
static unsigned short overlay_sx[OVERLAY_MAX_W];

/* Overlay cache, uvc_thread only (overlay_blend, overlay_refresh,
 * uvc_frame_term). At
 * ovc_w x ovc_h: ovc_y and ovc_inv one byte per pixel, ovc_uv one Cb/Cr
 * pair per 2 pixels of the even rows, the pairs of pixels 0 and 2 of each
 * group (as the frame's chroma takes them); their alpha is ovc_inv's bytes
 * 0 and 2 of the group. Rows' groups with content: ovc_first..ovc_last
 * (OVC_EMPTY: none). */
static SceUID ovc_uid = -1;
static unsigned char *ovc_y, *ovc_inv, *ovc_uv;
static unsigned int ovc_w, ovc_h, ovc_idle;
static int ovc_failed;
static unsigned short ovc_first[OVERLAY_MAX_H], ovc_last[OVERLAY_MAX_H];
/* A hash of the source row each row was last converted from (0: none), so a
 * row read again and unchanged isn't converted again. */
static unsigned int ovc_hash[OVERLAY_MAX_H];
/* Rows opaque from end to end. */
static unsigned char ovc_opaque[OVERLAY_MAX_H];
/* Bands the IFTU drew last time (overlay_chip_bands): their rows in the
 * cache may be old. */
static unsigned char overlay_band_chip[OVERLAY_BANDS];
static int chip_failed;
/* A frame row's span, built in cached memory before one write. */
static unsigned int overlay_buf[OVERLAY_MAX_W / 4] __attribute__((aligned(64)));
static unsigned int overlay_buf_uv[OVERLAY_MAX_W / 4] __attribute__((aligned(64)));
/* The last failed cache allocation (timing probe). */
static int ovc_err;

static inline unsigned int div255(unsigned int x)
{
	return (x + 1 + (x >> 8)) >> 8;
}

/* Index 1, when it can be blended over index 0: set, owned by a process,
 * 32-bit, no larger than the screen. */
static int overlay_get(int head, SceDisplayFrameBufInfo *ov)
{
	memset(ov, 0, sizeof(*ov));
	ov->size = sizeof(*ov);
	if (ksceDisplayGetProcFrameBufInternal(-1, head, 1, ov) < 0)
		return 0;
	return ov->paddr != 0 && ov->pid > 0 && ov->framebuf.base &&
	       ov->framebuf.pixelformat == SCE_DISPLAY_PIXELFORMAT_A8B8G8R8 &&
	       ov->framebuf.width > 0 && ov->framebuf.width <= OVERLAY_MAX_W &&
	       ov->framebuf.height > 0 && ov->framebuf.height <= OVERLAY_MAX_H &&
	       ov->framebuf.pitch >= ov->framebuf.width;
}

static int overlay_read_row(const SceDisplayFrameBufInfo *ov, unsigned int sy)
{
	const unsigned char *src = (const unsigned char *)ov->framebuf.base +
		sy * ov->framebuf.pitch * 4;
	int ret;
#ifdef TIMING_PROBE
	unsigned int t = tm_now();
#endif

	ret = ksceKernelCopyFromUserProc(ov->pid, overlay_row, src,
					 ov->framebuf.width * 4);
#ifdef TIMING_PROBE
	tm_sum[TM_READ] += tm_now() - t;
	tm_reads++;
#endif
	return ret;
}

/* A read of several rows: by DMA all at once, or each on the CPU when
 * overlay_batch_row asks for it. */
static unsigned short batch_rows[ROWDMA_ROWS];
static int batch_dma;

/* How many rows are worth asking for at once. */
static unsigned int overlay_batch_max(void)
{
	return rowdma_ready() ? ROWDMA_ROWS : 1;
}

/* Reads the n rows in batch_rows. */
static void overlay_batch_read(const SceDisplayFrameBufInfo *ov, unsigned int n)
{
#ifdef TIMING_PROBE
	unsigned int t = tm_now();
#endif

	batch_dma = n && rowdma_ready() &&
		    rowdma_read(ov->paddr, ov->framebuf.pitch * 4,
				ov->framebuf.width * 4, batch_rows, n) >= 0;
#ifdef TIMING_PROBE
	if (batch_dma) {
		tm_sum[TM_READ] += tm_now() - t;
		tm_reads += n;
		tm_batches++;
		tm_dma_setup += rowdma_us[0];
		tm_dma_wait += rowdma_us[1];
		tm_dma_after += rowdma_us[2];
		/* Now and then, against the CPU's read (twice: the overlay may
		 * have just changed). */
		if (!(++tm_dma_checks & 63) &&
		    overlay_read_row(ov, batch_rows[n - 1]) >= 0 &&
		    memcmp(overlay_row, rowdma_row(n - 1), ov->framebuf.width * 4)) {
			tm_dma_differ++;
			if (rowdma_read(ov->paddr, ov->framebuf.pitch * 4,
					ov->framebuf.width * 4, batch_rows, n) >= 0 &&
			    overlay_read_row(ov, batch_rows[n - 1]) >= 0 &&
			    memcmp(overlay_row, rowdma_row(n - 1), ov->framebuf.width * 4))
				tm_dma_wrong++;
		}
	}
#endif
}

/* The i-th of them, NULL if it can't be read. Valid until the next call. */
static const unsigned int *overlay_batch_row(const SceDisplayFrameBufInfo *ov,
					     unsigned int i)
{
	if (batch_dma)
		return rowdma_row(i);
	return overlay_read_row(ov, batch_rows[i]) < 0 ? NULL : overlay_row;
}

static int overlay_row_has_content(const unsigned int *row, unsigned int w)
{
	unsigned int x;

	for (x = 0; x < w; x++)
		if (row[x] >> 24)
			return 1;
	return 0;
}

/* Of a row, never 0. Each step is one to one: one changed pixel
 * always changes it. */
static unsigned int overlay_row_hash(const unsigned int *row, unsigned int w)
{
	unsigned int x, h = w;

	for (x = 0; x < w; x++) {
		h = (h ^ row[x]) * 0x9E3779B1u;
		h = (h << 13) | (h >> 19);
	}
	return h ? h : 1;
}

/* Blend one overlay pixel (premultiplied A8B8G8R8: R in the low byte)
 * into a luma byte. */
/* Luma of an opaque pixel: nothing of the frame shows through. */
static inline unsigned int overlay_luma_opaque(unsigned int px)
{
	return (77 * (px & 0xFF) + 150 * ((px >> 8) & 0xFF) +
		29 * ((px >> 16) & 0xFF)) >> 8;
}

static inline unsigned int overlay_luma(unsigned int px, unsigned int y_old)
{
	unsigned int a = px >> 24;
	unsigned int r = px & 0xFF, g = (px >> 8) & 0xFF, b = (px >> 16) & 0xFF;
	unsigned int v = ((77 * r + 150 * g + 29 * b) >> 8) + div255(y_old * (255 - a));

	return v > 255 ? 255 : v;
}

/* Same for a chroma pair (Cb low byte, Cr high byte), JPEG full range like
 * the IFTU conversion. */
static inline unsigned int overlay_chroma(unsigned int px, unsigned int uv_old)
{
	int a = px >> 24;
	int r = px & 0xFF, g = (px >> 8) & 0xFF, b = (px >> 16) & 0xFF;
	int inv = 255 - a;
	int cb = ((-43 * r - 85 * g + 128 * b) >> 8) + (int)div255(128 * a) +
		 (int)div255((uv_old & 0xFF) * inv);
	int cr = ((128 * r - 107 * g - 21 * b) >> 8) + (int)div255(128 * a) +
		 (int)div255(((uv_old >> 8) & 0xFF) * inv);

	cb = cb < 0 ? 0 : (cb > 255 ? 255 : cb);
	cr = cr < 0 ? 0 : (cr > 255 ? 255 : cr);
	return (unsigned int)cb | ((unsigned int)cr << 8);
}

/* The overlay's own part of a chroma pair, for the cache: what
 * overlay_chroma adds to the frame's share (255 - alpha of it). */
static inline unsigned int overlay_chroma_premul(unsigned int px)
{
	int a = px >> 24;
	int r = px & 0xFF, g = (px >> 8) & 0xFF, b = (px >> 16) & 0xFF;
	int cb = ((-43 * r - 85 * g + 128 * b) >> 8) + (int)div255(128 * a);
	int cr = ((128 * r - 107 * g - 21 * b) >> 8) + (int)div255(128 * a);

	cb = cb < 0 ? 0 : (cb > 255 ? 255 : cb);
	cr = cr < 0 ? 0 : (cr > 255 ? 255 : cr);
	return (unsigned int)cb | ((unsigned int)cr << 8);
}

/* Two 16-bit lanes at once (bytes 0 and 2 of a word, or 1 and 3 shifted
 * down): val + div255(old * inv) per lane, clamped to 255. old and inv
 * lanes hold one byte each, so a product fits its lane. */
static inline unsigned int overlay_blend_lanes(unsigned int val, unsigned int old,
					       unsigned int inv)
{
	unsigned int p, t, v, m;

	p = (old & 0xFFFF) * (inv & 0xFFFF) | ((old >> 16) * (inv >> 16)) << 16;
	t = p + 0x00010001 + ((p >> 8) & 0x00FF00FF);	/* div255, per lane */
	v = val + ((t >> 8) & 0x00FF00FF);
	m = v & 0x01000100;				/* lanes over 255 */
	return (v | (m - (m >> 8))) & 0x00FF00FF;
}

/* Four bytes at once, saturating: ARMv6's UQADD8 (a plain integer
 * instruction, no VFP or NEON register). */
static inline unsigned int overlay_add4(unsigned int a, unsigned int b)
{
#ifdef __arm__
	unsigned int r;

	__asm__("uqadd8 %0, %1, %2" : "=r" (r) : "r" (a), "r" (b) : "cc");
	return r;
#else
	unsigned int r = 0, i;	/* (a build on the PC, to check the blend) */

	for (i = 0; i < 32; i += 8) {
		unsigned int v = ((a >> i) & 0xFF) + ((b >> i) & 0xFF);

		r |= (v > 255 ? 255 : v) << i;
	}
	return r;
#endif
}

/* Four bytes of the frame, all weighted by the same inv (0 to 255), two
 * 16-bit lanes per product, plus the overlay's part. The same result as
 * overlay_blend_lanes, for half its work: most translucent pixels have
 * their neighbours' alpha. */
static inline unsigned int overlay_blend_flat(unsigned int val, unsigned int inv,
					      unsigned int old)
{
	unsigned int a = (old & 0x00FF00FF) * inv;
	unsigned int b = ((old >> 8) & 0x00FF00FF) * inv;

	a += 0x00010001 + ((a >> 8) & 0x00FF00FF);
	b += 0x00010001 + ((b >> 8) & 0x00FF00FF);
	return overlay_add4(val, ((a >> 8) & 0x00FF00FF) | (b & 0xFF00FF00));
}

/* Four luma bytes: cached overlay part + the frame's, weighted by 255 -
 * alpha. */
static inline unsigned int overlay_blend_y4(unsigned int val, unsigned int inv,
					    unsigned int old)
{
	if (inv == ((inv >> 8) | (inv << 24)))
		return overlay_blend_flat(val, inv & 0xFF, old);
	return overlay_blend_lanes(val & 0x00FF00FF, old & 0x00FF00FF,
				   inv & 0x00FF00FF) |
	       overlay_blend_lanes((val >> 8) & 0x00FF00FF, (old >> 8) & 0x00FF00FF,
				   (inv >> 8) & 0x00FF00FF) << 8;
}

/* Two chroma pairs (pixels 0 and 2 of the group): their alpha is the
 * group's inv bytes 0 and 2, for Cb (even bytes) and Cr (odd) alike. */
static inline unsigned int overlay_blend_uv2(unsigned int val, unsigned int inv,
					     unsigned int old)
{
	inv &= 0x00FF00FF;
	if ((inv & 0xFF) == inv >> 16)
		return overlay_blend_flat(val, inv & 0xFF, old);
	return overlay_blend_lanes(val & 0x00FF00FF, old & 0x00FF00FF, inv) |
	       overlay_blend_lanes((val >> 8) & 0x00FF00FF, (old >> 8) & 0x00FF00FF,
				   inv) << 8;
}

static void overlay_cache_release(void)
{
	if (ovc_uid >= 0)
		ksceKernelFreeMemBlock(ovc_uid);
	ovc_uid = -1;
	ovc_y = ovc_inv = ovc_uv = NULL;
	memset(overlay_band_chip, 0, sizeof(overlay_band_chip));
	ovc_w = ovc_h = 0;
	ovc_idle = 0;
}

/* Bands on assume their rows are in the cache: off with it. */
static void overlay_cache_free(void)
{
	overlay_cache_release();
	memset(overlay_band_on, 0, sizeof(overlay_band_on));
}

/* The cache for a dw x dh frame: 0 already there, 1 just allocated
 * (empty: every band on must be converted whole), < 0 none. */
static int overlay_cache_get(unsigned int dw, unsigned int dh)
{
	unsigned int size = dw * dh * 2 + dw * dh / 2, y;
	unsigned char *base;

	if (ovc_uid >= 0 && ovc_w == dw && ovc_h == dh)
		return 0;
	overlay_cache_release();
	/* The kernel's own memory has room for the small sizes only (1.3 MB
	 * at 960x544: NO_FREE_PHYSICAL_PAGE, 640 KB fits); then the kernel's
	 * share of CDRAM, cached (a memcpy from it runs at about 260 MB/s,
	 * 640 from kernel memory, 49 from the shell's framebuffer). */
	ovc_uid = ksceKernelAllocMemBlock("vitasync_overlay",
					  SCE_KERNEL_MEMBLOCK_TYPE_KERNEL_RW,
					  ALIGN(size, 4 * 1024), NULL);
	if (ovc_uid < 0) {
		ovc_err = ovc_uid;
		ovc_uid = ksceKernelAllocMemBlock("vitasync_overlay",
						  SCE_KERNEL_MEMBLOCK_TYPE_KERNEL_CDRAM_L1WBWA_RW,
						  ALIGN(size, 256 * 1024), NULL);
	}
	if (ovc_uid < 0) {
		ovc_err = ovc_uid;
		ovc_uid = -1;
		return ovc_err;
	}
	if (ksceKernelGetMemBlockBase(ovc_uid, (void **)&base) < 0) {
		ksceKernelFreeMemBlock(ovc_uid);
		ovc_uid = -1;
		return -1;
	}
	ovc_y = base;
	ovc_inv = base + dw * dh;
	ovc_uv = base + dw * dh * 2;
	ovc_w = dw;
	ovc_h = dh;
	for (y = 0; y < dh; y++) {
		ovc_first[y] = OVC_EMPTY;
		ovc_hash[y] = 0;
	}
	return 1;
}

/* Convert row (the source row of frame row y) into the cache. */
static void overlay_convert_row(const unsigned int *row, unsigned int y, unsigned int dw)
{
	unsigned int *val = (unsigned int *)(ovc_y + y * dw);
	unsigned int *inv = (unsigned int *)(ovc_inv + y * dw);
	unsigned int *uv = (y & 1) ? NULL : (unsigned int *)(ovc_uv + (y / 2) * dw);
	unsigned int x, g, first = OVC_EMPTY, last = 0;
	unsigned int alpha = 0xFFFFFFFF;

	for (x = 0, g = 0; x < dw; x += 4, g++) {
		unsigned int p0 = row[overlay_sx[x]];
		unsigned int p1 = row[overlay_sx[x + 1]];
		unsigned int p2 = row[overlay_sx[x + 2]];
		unsigned int p3 = row[overlay_sx[x + 3]];

		if (!((p0 | p1 | p2 | p3) >> 24)) {
			inv[g] = 0xFFFFFFFF;
			alpha = 0;
			continue;
		}
		if (first == OVC_EMPTY)
			first = g;
		last = g;
		alpha &= p0 & p1 & p2 & p3;
		val[g] = overlay_luma_opaque(p0) | (overlay_luma_opaque(p1) << 8) |
			 (overlay_luma_opaque(p2) << 16) |
			 (overlay_luma_opaque(p3) << 24);
		inv[g] = (255 - (p0 >> 24)) | ((255 - (p1 >> 24)) << 8) |
			 ((255 - (p2 >> 24)) << 16) | ((255 - (p3 >> 24)) << 24);
		if (uv)
			uv[g] = overlay_chroma_premul(p0) |
				(overlay_chroma_premul(p2) << 16);
	}
	ovc_first[y] = (unsigned short)first;
	ovc_last[y] = (unsigned short)last;
	ovc_opaque[y] = alpha >> 24 == 0xFF;
}

/* Blend groups first..last of a cached row into a frame row (luma, or
 * chroma: then only the alpha of pixels 0 and 2 counts). The frame is
 * uncached: a run of opaque groups is one memcpy from the cache (word
 * stores one by one took 10 ms a frame with the keyboard up), and a run of
 * translucent ones is read in one go, blended in a cached copy and
 * written back in one go. */
static void overlay_composite(unsigned int *frow, const unsigned int *val,
			      const unsigned int *inv, unsigned int first,
			      unsigned int last, int chroma)
{
	unsigned int mask = chroma ? 0x00FF00FF : 0xFFFFFFFF;
	unsigned int g = first, start, m;

	while (g <= last) {
		m = inv[g] & mask;
		if (m == mask) {		/* clear */
			g++;
			continue;
		}
		start = g;
		if (!m) {			/* opaque */
			while (g <= last && !(inv[g] & mask))
				g++;
			memcpy(&frow[start], &val[start], (g - start) * 4);
			continue;
		}
		while (g <= last && (m = inv[g] & mask) != 0 && m != mask)
			g++;
		memcpy(&overlay_buf[start], &frow[start], (g - start) * 4);
		if (chroma)
			for (m = start; m < g; m++)
				overlay_buf[m] = overlay_blend_uv2(val[m], inv[m],
								   overlay_buf[m]);
		else
			for (m = start; m < g; m++)
				overlay_buf[m] = overlay_blend_y4(val[m], inv[m],
								  overlay_buf[m]);
		memcpy(&frow[start], &overlay_buf[start], (g - start) * 4);
	}
}

/* What overlay_refresh works on: the overlay and frame size of the frame
 * being sent (uvc_thread only). */
static SceDisplayFrameBufInfo ovr_ov;
static unsigned int ovr_dw, ovr_dh;
static int ovr_due;

/* A row just read (NULL: it couldn't be) into the cache, as frame row y. If
 * it's the one converted last time, nothing to do: returns 0. */
static int overlay_cache_row(const unsigned int *row, unsigned int y,
			     unsigned int sw, unsigned int dw)
{
	unsigned int hash;

	if (!row) {
		ovc_first[y] = OVC_EMPTY;
		ovc_opaque[y] = 0;
		ovc_hash[y] = 0;
		return 1;
	}
	hash = overlay_row_hash(row, sw);
	if (hash == ovc_hash[y])
		return 0;
	overlay_convert_row(row, y, dw);
	ovc_hash[y] = hash;
	return 1;
}

/*
 * Bands opaque from end to end (nearly all of the keyboard) are converted by
 * the IFTU from the shell's framebuffer straight into the frame, over what
 * it wrote there for the app: no read, no blend on the CPU. Whole rows only:
 * with a narrower rectangle it puts the chroma on the wrong rows
 * (2026-12-13). And at the overlay's own size only.
 *
 * It takes the overlay as it is now, where the cache may be some frames old:
 * a band that isn't opaque any more would come out black. So each time, a
 * few pixels of each band are read first (by DMA, or the IFTU isn't used):
 * a whole overlay that goes, slides or fades shows there. What doesn't is
 * seen by overlay_refresh, which still reads those rows, less often. A band
 * given back to the CPU is converted whole again.
 */
enum { CHIP_NO, CHIP_DRAW, CHIP_DREW };
#define CHIP_SAMPLE	16	/* pixels */

/* Which bands the IFTU draws this time (CHIP_DRAW); those it no longer does
 * join the new ones. */
static void overlay_chip_bands(const SceDisplayFrameBufInfo *ov, unsigned int dw,
			       unsigned int dh)
{
	static unsigned int turn;
	unsigned int nbands = dh / OVERLAY_BAND, k, y, i, n, at;
	int usable = !chip_failed && rowdma_ready() && dw == ov->framebuf.width &&
		     dh == ov->framebuf.height && !(dw & 15) && !(dh % OVERLAY_BAND);
	unsigned char was[OVERLAY_BANDS], band[ROWDMA_ROWS];

	memcpy(was, overlay_band_chip, sizeof(was));
	memset(overlay_band_chip, CHIP_NO, sizeof(overlay_band_chip));
	for (k = 0; usable && k < nbands; k++) {
		if (!overlay_band_on[k] || overlay_band_new[k])
			continue;
		for (y = k * OVERLAY_BAND; y < (k + 1) * OVERLAY_BAND; y++)
			if (ovc_first[y] == OVC_EMPTY || !ovc_opaque[y])
				break;
		if (y == (k + 1) * OVERLAY_BAND)
			overlay_band_chip[k] = CHIP_DRAW;
	}

	/* The first row of each of them, and the last one of the last of a
	 * run; a different place across the screen each time. */
	turn++;
	at = (turn * 7 % (dw / CHIP_SAMPLE)) * CHIP_SAMPLE;
	for (y = 0, n = 0; usable && y <= dh; y++) {
		k = y / OVERLAY_BAND;
		if (y < dh && overlay_band_chip[k] &&
		    (y % OVERLAY_BAND == 0 ||
		     (y % OVERLAY_BAND == OVERLAY_BAND - 1 &&
		      (k + 1 == nbands || !overlay_band_chip[k + 1])))) {
			batch_rows[n] = y;
			band[n++] = k;
		}
		if (n < ROWDMA_ROWS && (y < dh || !n))
			continue;
		if (rowdma_read(ov->paddr + at * 4, ov->framebuf.pitch * 4,
				CHIP_SAMPLE * 4, batch_rows, n) < 0) {
			memset(overlay_band_chip, CHIP_NO, sizeof(overlay_band_chip));
			break;
		}
		for (i = 0; i < n; i++) {
			const unsigned int *px = rowdma_row(i);
			unsigned int x, alpha = 0xFFFFFFFF;

			for (x = 0; x < CHIP_SAMPLE; x++)
				alpha &= px[x];
			if (alpha >> 24 != 0xFF)
				band[i] |= 0x80;
		}
		/* (After the loop above: a run's last band is there twice.) */
		for (i = 0; i < n; i++)
			if (band[i] & 0x80)
				overlay_band_chip[band[i] & 0x7F] = CHIP_NO;
		n = 0;
	}

	for (k = 0; k < OVERLAY_BANDS; k++)
		if (was[k] && !overlay_band_chip[k] && overlay_band_on[k])
			overlay_band_new[k] = 1;
}

/* Draws them, run by run. If the IFTU fails, the CPU draws the band from the
 * cache, as old as it is, and does it alone from the next frame on. */
static void overlay_chip_draw(const SceDisplayFrameBufInfo *ov, unsigned char *nv12,
			      unsigned int dw, unsigned int dh)
{
	unsigned int nbands = dh / OVERLAY_BAND, k, from, y;
	uintptr_t paddr = 0;
#ifdef TIMING_PROBE
	unsigned int t = tm_now();
#endif

	for (k = 0; k < nbands && !chip_failed; ) {
		SceDisplayFrameBufInfo part = *ov;

		if (overlay_band_chip[k] != CHIP_DRAW) {
			k++;
			continue;
		}
		for (from = k; k < nbands && overlay_band_chip[k] == CHIP_DRAW; k++)
			;
		y = from * OVERLAY_BAND;
		part.paddr = ov->paddr + y * ov->framebuf.pitch * 4;
		part.framebuf.height = (k - from) * OVERLAY_BAND;
		if ((!paddr && ksceKernelGetPaddr(nv12, &paddr) < 0) ||
		    iftu_to_nv12(paddr + y * dw, paddr + dw * dh + y / 2 * dw, &part,
				 dw, part.framebuf.height) < 0) {
			chip_failed = 1;
			break;
		}
		memset(overlay_band_chip + from, CHIP_DREW, k - from);
#ifdef TIMING_PROBE
		tm_chip_bands += k - from;
#endif
	}
#ifdef TIMING_PROBE
	tm_sum[TM_CHIP] += tm_now() - t;
#endif
}

/* Before the frame is sent: which bands are on, bands that just came on
 * converted whole (so an overlay shows whole at once), and every row of
 * the bands on blended from the cache. Reading the shell's rows otherwise
 * waits for overlay_refresh. */
static void overlay_blend_cached(const SceDisplayFrameBufInfo *ov,
				 unsigned char *nv12, unsigned int dw,
				 unsigned int dh)
{
	unsigned int sw = ov->framebuf.width, sh = ov->framebuf.height;
	unsigned int nbands = (sh + OVERLAY_BAND - 1) / OVERLAY_BAND;
	unsigned int k, x, y, active = 0;
	int fresh;
#ifdef TIMING_PROBE
	unsigned int tm_t0, tm_r0;
#endif

	/* Bands on: still there while one of their rows had content when
	 * last converted. Bands off: overlay_refresh sampled them. */
	if (ovc_uid >= 0 && ovc_w == dw && ovc_h == dh) {
		for (k = 0; k < nbands; k++)
			if (overlay_band_on[k])
				overlay_found[k] = 0;
		for (y = 0; y < dh; y++) {
			k = (y * sh / dh) / OVERLAY_BAND;
			if (overlay_band_on[k] && ovc_first[y] != OVC_EMPTY)
				overlay_found[k] = 1;
		}
	}
	for (k = 0; k < nbands; k++) {
		unsigned char on = overlay_found[k] ||
			(k > 0 && overlay_found[k - 1]) ||
			(k + 1 < nbands && overlay_found[k + 1]);

		overlay_band_new[k] = on && !overlay_band_on[k];
		overlay_band_on[k] = on;
		active += on;
	}
	overlay_bands = active;
	ovr_ov = *ov;
	ovr_dw = dw;
	ovr_dh = dh;
	ovr_due = 1;
	if (!active) {
		if (ovc_uid >= 0 && ++ovc_idle >= OVERLAY_IDLE_FRAMES)
			overlay_cache_free();
		return;
	}
	ovc_idle = 0;

	fresh = overlay_cache_get(dw, dh);
	if (fresh < 0) {
		/* No memory for it: overlay_blend_direct from now on. */
		ovc_failed = 1;
		ovr_due = 0;
		memset(overlay_band_on, 0, sizeof(overlay_band_on));
		overlay_bands = 0;
		return;
	}
	if (fresh)
		/* An empty cache: every band on is converted whole. */
		memcpy(overlay_band_new, overlay_band_on, sizeof(overlay_band_new));

	for (x = 0; x < dw; x++)
		overlay_sx[x] = (unsigned short)(x * sw / dw);

#ifdef TIMING_PROBE
	tm_t0 = tm_now();
	tm_r0 = tm_sum[TM_READ];
#endif
	overlay_chip_bands(ov, dw, dh);
	for (y = 0; y < dh; ) {
		unsigned short at[ROWDMA_ROWS];
		unsigned int i, n = 0, max = overlay_batch_max();

		for (; y < dh && n < max; y++) {
			unsigned int sy = y * sh / dh;

			k = sy / OVERLAY_BAND;
			if (!overlay_band_on[k] || !overlay_band_new[k])
				continue;
			at[n] = y;
			batch_rows[n++] = sy;
		}
		overlay_batch_read(ov, n);
		for (i = 0; i < n; i++)
			overlay_cache_row(overlay_batch_row(ov, i), at[i], sw, dw);
	}
#ifdef TIMING_PROBE
	tm_sum[TM_CONV] += tm_now() - tm_t0 - (tm_sum[TM_READ] - tm_r0);
#endif
	overlay_chip_draw(ov, nv12, dw, dh);
#ifdef TIMING_PROBE
	tm_t0 = tm_now();
#endif

	for (y = 0; y < dh; y++) {
		unsigned int first = ovc_first[y], last = ovc_last[y];
		const unsigned int *inv = (const unsigned int *)(ovc_inv + y * dw);

		k = (y * sh / dh) / OVERLAY_BAND;
		if (!overlay_band_on[k] || overlay_band_chip[k] == CHIP_DREW ||
		    first == OVC_EMPTY)
			continue;
		overlay_composite((unsigned int *)(nv12 + y * dw),
				  (const unsigned int *)(ovc_y + y * dw), inv,
				  first, last, 0);
		if (!(y & 1))
			overlay_composite((unsigned int *)(nv12 + dw * dh + (y / 2) * dw),
					  (const unsigned int *)(ovc_uv + (y / 2) * dw),
					  inv, first, last, 1);
#ifdef TIMING_PROBE
		for (x = first; x <= last; x++) {
			if (!inv[x])
				tm_opaque++;
			else if (inv[x] != 0xFFFFFFFF)
				tm_mixed++;
		}
#endif
	}
#ifdef TIMING_PROBE
	tm_sum[TM_COMP] += tm_now() - tm_t0;
#endif
}

/* Rows read again at least each frame, however short the time. */
#define OVERLAY_REFRESH_MIN	16
/* Rounds it takes to read all the rows of the bands the IFTU draws. */
#define CHIP_ROUNDS		4

/* While the frame is being sent (frame_ahead; it doesn't touch the frame):
 * for the next frame, one row of some of the bands off (OVERLAY_ROUND), a
 * different row of the band each round, and some of the rows of the bands
 * on, read again, and converted if they changed. Stops budget_us after start_us
 * or once the frame has gone out: the next call goes on from there. */
static void overlay_refresh(unsigned int start_us, unsigned int budget_us)
{
	static unsigned int next_y;	/* where the round stopped */
	static int in_round;
	const SceDisplayFrameBufInfo *ov = &ovr_ov;
	unsigned int sw = ov->framebuf.width, sh = ov->framebuf.height;
	unsigned int dw = ovr_dw, dh = ovr_dh;
	unsigned int nbands = (sh + OVERLAY_BAND - 1) / OVERLAY_BAND;
	unsigned int k, y, i, n, rows = 0;
	unsigned short at[ROWDMA_ROWS];
#ifdef TIMING_PROBE
	unsigned int tm_t0 = tm_now();
#endif

	if (!ovr_due)
		return;
	ovr_due = 0;
	if (!in_round) {
		overlay_phase = (overlay_phase + 1) % OVERLAY_ROUND;
		if (!overlay_phase)
			overlay_pass++;
		next_y = overlay_phase;

		/* (OVERLAY_BANDS / OVERLAY_ROUND rows: one batch.) */
		for (k = overlay_phase, n = 0; k < nbands; k += OVERLAY_ROUND) {
			unsigned int sy = k * OVERLAY_BAND + overlay_pass % OVERLAY_BAND;

			if (overlay_band_on[k])
				continue;
			at[n] = k;
			batch_rows[n++] = sy < sh ? sy : sh - 1;
		}
		overlay_batch_read(ov, n);
		for (i = 0; i < n; i++) {
			const unsigned int *row = overlay_batch_row(ov, i);

			overlay_found[at[i]] = row && overlay_row_has_content(row, sw);
		}
	}
	in_round = 0;

	if (ovc_uid >= 0 && ovc_w == dw && ovc_h == dh && overlay_bands) {
		for (y = next_y; y < dh; ) {
			unsigned int max = overlay_batch_max();

			for (n = 0; y < dh && n < max; y += OVERLAY_ROUND) {
				unsigned int sy = y * sh / dh;

				k = sy / OVERLAY_BAND;
				if (!overlay_band_on[k] || overlay_band_new[k])
					continue;
				/* Only to see whether they're still opaque. */
				if (overlay_band_chip[k] &&
				    (y / OVERLAY_ROUND + overlay_pass) % CHIP_ROUNDS)
					continue;
				at[n] = y;
				batch_rows[n++] = sy;
			}
			if (!n)
				break;
			if (rows >= OVERLAY_REFRESH_MIN &&
			    (!uvc_frame_pending ||
			     (unsigned int)ksceKernelGetSystemTimeWide() -
			     start_us >= budget_us)) {
				in_round = 1;
				next_y = at[0];
#ifdef TIMING_PROBE
				tm_partial++;
#endif
				break;
			}
			rows += n;
			overlay_batch_read(ov, n);
			for (i = 0; i < n; i++)
				if (!overlay_cache_row(overlay_batch_row(ov, i), at[i],
						       sw, dw)) {
#ifdef TIMING_PROBE
					tm_skipped++;
#endif
				}
		}
	}
#ifdef TIMING_PROBE
	tm_sum[TM_BG] += tm_now() - tm_t0;
#endif
}

/* Build 126's blend: reads and converts every row of the bands on, each
 * frame. Only when the cache can't be allocated. */
static void overlay_blend_direct(const SceDisplayFrameBufInfo *ov, unsigned char *nv12,
				 unsigned int dw, unsigned int dh)
{
	unsigned int sw = ov->framebuf.width, sh = ov->framebuf.height;
	unsigned int nbands = (sh + OVERLAY_BAND - 1) / OVERLAY_BAND;
	unsigned int k, x, y, active = 0;
	int cached_sy = -1;

	/* Which bands have something: one row of each, for some of the
	 * bands not being blended (those are checked below while blending),
	 * a different row of the band each round. */
	overlay_phase = (overlay_phase + 1) % OVERLAY_ROUND;
	if (!overlay_phase)
		overlay_pass++;
	for (k = overlay_phase; k < nbands; k += OVERLAY_ROUND) {
		unsigned int sy = k * OVERLAY_BAND + overlay_pass % OVERLAY_BAND;

		if (overlay_band_on[k])
			continue;
		if (sy >= sh)
			sy = sh - 1;
		overlay_found[k] = overlay_read_row(ov, sy) >= 0 &&
				   overlay_row_has_content(overlay_row, sw);
	}
	for (k = 0; k < nbands; k++) {
		overlay_band_on[k] = overlay_found[k] ||
			(k > 0 && overlay_found[k - 1]) ||
			(k + 1 < nbands && overlay_found[k + 1]);
		overlay_seen[k] = 0;
		active += overlay_band_on[k];
	}
	overlay_bands = active;
	if (!active || dw > OVERLAY_MAX_W || (dw & 3) || (dh & 1))
		return;

	for (x = 0; x < dw; x++)
		overlay_sx[x] = (unsigned short)(x * sw / dw);

	for (y = 0; y < dh; y++) {
		unsigned int sy = y * sh / dh;
		unsigned int *frow, *fuv, *yrow, *uvrow, first, last, clear, gap, n;

		if (!overlay_band_on[sy / OVERLAY_BAND])
			continue;
		if ((int)sy != cached_sy) {
			if (overlay_read_row(ov, sy) < 0)
				continue;
			cached_sy = sy;
			if (overlay_row_has_content(overlay_row, sw))
				overlay_seen[sy / OVERLAY_BAND] = 1;
		}
		frow = (unsigned int *)(nv12 + y * dw);
		fuv = (y & 1) ? NULL :
			(unsigned int *)(nv12 + dw * dh + (y / 2) * dw);

		/* The groups with content, and whether the frame shows through
		 * any of them. */
		first = dw;
		last = 0;
		clear = 0;
		gap = 0;
		for (x = 0; x < dw; x += 4) {
			unsigned int p0 = overlay_row[overlay_sx[x]];
			unsigned int p1 = overlay_row[overlay_sx[x + 1]];
			unsigned int p2 = overlay_row[overlay_sx[x + 2]];
			unsigned int p3 = overlay_row[overlay_sx[x + 3]];

			if (!((p0 | p1 | p2 | p3) >> 24)) {
				gap = first != dw;	/* clear inside the span? */
				continue;
			}
			if (first == dw)
				first = x;
			last = x;
			if (gap || (p0 & p1 & p2 & p3) >> 24 != 0xFF)
				clear = 1;
		}
		if (first == dw)
			continue;
		/* The frame is uncached: the span is built in a cached copy
		 * (read in one burst where the frame shows through) and written
		 * back in one burst. */
		n = last - first + 4;
		yrow = overlay_buf;
		uvrow = fuv ? overlay_buf_uv : NULL;
		if (clear) {
			memcpy(&overlay_buf[first / 4], &frow[first / 4], n);
			if (fuv)
				memcpy(&overlay_buf_uv[first / 4], &fuv[first / 4], n);
		}

		/* Four pixels at a time: one luma word, and on even rows the
		 * word holding their two chroma pairs. */
		for (x = first; x <= last; x += 4) {
			unsigned int p0 = overlay_row[overlay_sx[x]];
			unsigned int p1 = overlay_row[overlay_sx[x + 1]];
			unsigned int p2 = overlay_row[overlay_sx[x + 2]];
			unsigned int p3 = overlay_row[overlay_sx[x + 3]];
			unsigned int w;

			if (!((p0 | p1 | p2 | p3) >> 24))
				continue;
			if ((p0 & p1 & p2 & p3) >> 24 == 0xFF) {
				yrow[x / 4] = overlay_luma_opaque(p0) |
					(overlay_luma_opaque(p1) << 8) |
					(overlay_luma_opaque(p2) << 16) |
					(overlay_luma_opaque(p3) << 24);
			} else {
				w = yrow[x / 4];
				yrow[x / 4] = overlay_luma(p0, w & 0xFF) |
					(overlay_luma(p1, (w >> 8) & 0xFF) << 8) |
					(overlay_luma(p2, (w >> 16) & 0xFF) << 16) |
					(overlay_luma(p3, w >> 24) << 24);
			}
			if (uvrow) {
				/* An opaque pixel ignores the old value. */
				w = ((p0 & p2) >> 24 == 0xFF) ? 0x80808080 : uvrow[x / 4];
				uvrow[x / 4] = overlay_chroma(p0, w & 0xFFFF) |
					(overlay_chroma(p2, w >> 16) << 16);
			}
		}
		memcpy(&frow[first / 4], &overlay_buf[first / 4], n);
		if (fuv)
			memcpy(&fuv[first / 4], &overlay_buf_uv[first / 4], n);
	}

	/* Bands blended this frame: still there if a row read had content. */
	for (k = 0; k < nbands; k++)
		if (overlay_band_on[k])
			overlay_found[k] = overlay_seen[k];
}

static void overlay_blend(const SceDisplayFrameBufInfo *ov, unsigned char *nv12,
			  unsigned int dw, unsigned int dh)
{
	if (!ovc_failed && dw <= OVERLAY_MAX_W && dh <= OVERLAY_MAX_H &&
	    !(dw & 3) && !(dh & 1))
		overlay_blend_cached(ov, nv12, dw, dh);
	else
		overlay_blend_direct(ov, nv12, dw, dh);
}

#ifdef PLANES_PROBE
/*
 * Display planes probe (make PLANES=1, test only, build id 131; 128 on
 * build 126's code, 125 on build 123's code). The
 * capture reads framebuffer index 0 of the head; the system keyboard
 * (sceImeDialog) doesn't show in it. This writes a line to
 * ur0:data/VitaSync_planes.txt whenever either index changes (return code,
 * owner, address, size, pitch, format), and captures index 1 instead of
 * index 0 whenever index 1 has a framebuffer, so a shot shows it alone.
 */
#define PLANES_FILE	"ur0:data/VitaSync_planes.txt"

static void planes_probe(int head, SceDisplayFrameBufInfo *capture, int *capture_ret)
{
	static SceDisplayFrameBufInfo last[2];
	static int last_ret[2] = {1, 1};
	static int started;
	SceDisplayFrameBufInfo fb[2];
	int ret[2], i;

	if (going_down)
		return;
	if (!started) {
		char line[64];
		int n = snprintf(line, sizeof(line), "%8u planes probe build 131, head %d\n",
				 (unsigned int)(ksceKernelGetSystemTimeWide() / 1000), head);
		probe_write(PLANES_FILE, line, n, 1);
		started = 1;
	}
	for (i = 0; i < 2; i++) {
		memset(&fb[i], 0, sizeof(fb[i]));
		fb[i].size = sizeof(fb[i]);
		ret[i] = ksceDisplayGetProcFrameBufInternal(-1, head, i, &fb[i]);
		if (ret[i] != last_ret[i] || fb[i].pid != last[i].pid ||
		    fb[i].paddr != last[i].paddr ||
		    fb[i].framebuf.width != last[i].framebuf.width ||
		    fb[i].framebuf.height != last[i].framebuf.height ||
		    fb[i].framebuf.pitch != last[i].framebuf.pitch ||
		    fb[i].framebuf.pixelformat != last[i].framebuf.pixelformat) {
			char line[200];
			int n = snprintf(line, sizeof(line),
				"%8u index %d: ret 0x%08X pid 0x%08X paddr 0x%08X "
				"%ux%u pitch %u format 0x%08X base 0x%08X res %u\n",
				(unsigned int)(ksceKernelGetSystemTimeWide() / 1000), i,
				ret[i], fb[i].pid, (unsigned int)fb[i].paddr,
				fb[i].framebuf.width, fb[i].framebuf.height,
				fb[i].framebuf.pitch, fb[i].framebuf.pixelformat,
				(unsigned int)fb[i].framebuf.base, fb[i].resolution);
			if (n > (int)sizeof(line) - 1)
				n = sizeof(line) - 1;
			probe_write(PLANES_FILE, line, n, 0);
			last[i] = fb[i];
			last_ret[i] = ret[i];
		}
	}
	if (ret[1] >= 0 && fb[1].paddr != 0) {
		*capture = fb[1];
		*capture_ret = ret[1];
	}
}
#endif

/*
 * Preparing the next frame while the current one is sent.
 *
 * At 960x544 a frame's USB send takes about 17 ms, more than the display's
 * 16.7: whatever is done before it (the IFTU conversion, 2.3 ms, then
 * blending the overlay, 6 with the keyboard up) used to come on top: 53
 * frames/s, 39 with the keyboard. So once a frame is queued, frame_ahead
 * prepares the next one in the other buffer, and only the send counts. It
 * starts as late as it can, for the next frame to show what's on the screen
 * when it leaves, not 15 ms before: the overlay's refresh first, then a wait, then the
 * conversion and the blend, done FRAME_AHEAD_MARGIN_US before the send is
 * expected to end. Sizes that fit in a display period one after the other
 * (480x272) stay that way, and so does everything when there is no memory
 * for the second buffer. A picture is about 2 ms older when it leaves than
 * if it had been prepared just before.
 */
#define FRAME_PERIOD_US		16000
#define FRAME_AHEAD_MARGIN_US	1500
/* A prepared frame older than this isn't sent (the video stopped since). */
#define FRAME_AHEAD_MAX_AGE_US	50000

static int frame_cur;			/* the buffer sent last */
static int frame2_failed;		/* no memory for the second one */
static int rowdma_tried;		/* started, or not to be tried again */
/* What a frame takes, for frame_ahead: the send (an average), preparing it
 * (follows a slower one at once, a faster one slowly). */
static unsigned int frame_send_us, frame_prep_us;
static unsigned int frame_w, frame_h;

static int uvc_frame2_init(unsigned int size);

static int frame_prepare(struct frame_buf *buf, unsigned int w, unsigned int h)
{
	SceDisplayFrameBufInfo fb_info, overlay;
	unsigned int start = (unsigned int)ksceKernelGetSystemTimeWide(), us;
	int head = ksceDisplayGetPrimaryHead();
	int ret, has_overlay;
#ifdef TIMING_PROBE
	unsigned int t0, t1;
#endif

	buf->ready = 0;
	memset(&fb_info, 0, sizeof(fb_info));
	fb_info.size = sizeof(fb_info);
	ret = ksceDisplayGetProcFrameBufInternal(-1, head, 0, &fb_info);
	/* An app on index 0: the shell's overlay (index 1) goes on top.
	 * Nothing on index 0 (LiveArea): index 1 is the whole picture. */
	has_overlay = ret >= 0 && fb_info.paddr != 0 && overlay_get(head, &overlay);
	if (ret < 0 || fb_info.paddr == 0)
		ret = ksceDisplayGetProcFrameBufInternal(-1, head, 1, &fb_info);
#ifdef PLANES_PROBE
	planes_probe(head, &fb_info, &ret);
	has_overlay = 0;
#endif
	if (ret < 0)
		return ret;
#ifdef TIMING_PROBE
	t0 = tm_now();
	tm_add(TM_FB, t0 - start);
#endif

	ret = frame_convert_to_nv12(buf->addr, &fb_info, w, h);
	if (ret < 0)
		return ret;
#ifdef TIMING_PROBE
	t1 = tm_now();
	tm_add(TM_CSC, t1 - t0);
#endif

	ovr_due = 0;	/* only for the overlay of this frame */
	if (has_overlay)
		overlay_blend(&overlay, buf->addr->data, w, h);
	else
		overlay_bands = 0;
#ifdef TIMING_PROBE
	tm_add(TM_OVL, tm_now() - t1);
#endif

	/* See IFTU_WAIT_US. */
	if (IFTU_WAIT_US)
		ksceKernelDelayThreadCB(IFTU_WAIT_US);

	buf->w = w;
	buf->h = h;
	buf->at_us = (unsigned int)ksceKernelGetSystemTimeWide();
	buf->ready = 1;
	us = buf->at_us - start;
	frame_prep_us = us > frame_prep_us ? us : frame_prep_us - (frame_prep_us - us) / 8;
	return 0;
}

/* Whether the next frame is worth preparing during a send. */
static int frame_ahead_wanted(void)
{
	return frame_prep_us + frame_send_us > FRAME_PERIOD_US;
}

/* From uvc_frame_req_submit_phycont, the frame queued at sent_us and not
 * waited for yet. 1 if the wait here saw its end (or a stop). */
static int frame_ahead(unsigned int sent_us)
{
	struct frame_buf *next = &frame_bufs[!frame_cur];
	unsigned int due, us;
	int done = 0;

	if (next->uid < 0 || !frame_ahead_wanted()) {
		overlay_refresh(sent_us, 0xFFFFFFFF);
		return 0;
	}

	due = frame_prep_us + FRAME_AHEAD_MARGIN_US;
	due = frame_send_us > due ? frame_send_us - due : 0;
	overlay_refresh(sent_us, due);

	us = (unsigned int)ksceKernelGetSystemTimeWide() - sent_us;
	if (us < due) {
		SceUInt32 timeout = due - us;

		done = ksceKernelWaitEventFlagCB(uvc_frame_req_evflag, 1,
						 SCE_EVENT_WAITOR | SCE_EVENT_WAITCLEAR_PAT,
						 NULL, &timeout) >= 0;
	}
	/* (Failing only means that send_frame prepares it itself.) */
	if (stream && !going_down && !usb_yielded)
		frame_prepare(next, frame_w, frame_h);
#ifdef TIMING_PROBE
	tm_ahead_end = tm_now();
#endif
	return done;
}

#ifdef TIMING_PROBE
/* The thread's run time, in us (checked 2026-12-13: all of a busy loop, none
 * of a sleep). */
static unsigned int tm_run(void)
{
	static SceKernelThreadInfo info;

	memset(&info, 0, sizeof(info));
	info.size = sizeof(info);
	if (ksceKernelGetThreadInfo(ksceKernelGetThreadId(), &info) < 0)
		return 0;
	return (unsigned int)*(SceUInt64 *)&info.runClocks;
}

static void timing_line(void)
{
	static unsigned int last;
	static char line[900];	/* too much for the thread's stack */
	static unsigned int last_run;
	unsigned int now = tm_now(), n, i, run;

	if (!last) {
		n = snprintf(line, sizeof(line), "%8u timing probe: per frame, average/max us\n",
			     now / 1000);
		probe_write(TIMING_FILE, line, n, 1);
		last = now;
		return;
	}
	if (now - last < 1000000 || !tm_frames)
		return;
	run = tm_run();
	/* cpu: the overlay's share, without what the thread waited for (DMA,
	 * IFTU); run: all the thread ran, the callbacks it served too. */
	n = snprintf(line, sizeof(line),
		"%8u %ux%u: %u frames in %u ms (%u ahead, %u late), %u bands, cpu %u us/s, run %u us/s, "
		"2nd buffer %d (0x%08X), cache %d%s (0x%08X): "
		"fb %u/%u csc %u/%u ovl %u/%u (conv %u comp %u; groups opaque %u mixed %u) "
		"chip %u (%u bands) refresh %u (read %u, %u reads, %u same, %u cut short) "
		"dma %s (0x%08X) %u batches setup %u wait %u after %u checks %u/%u/%u send %u/%u idle %u all %u/%u\n",
		now / 1000, frame_w, frame_h,
		tm_frames, (now - last) / 1000, tm_ahead, tm_late, overlay_bands,
		(unsigned int)((unsigned long long)(tm_sum[TM_BG] + tm_sum[TM_OVL] + tm_sum[TM_FB] -
						    tm_dma_wait - tm_sum[TM_CHIP]) *
			       1000 / ((now - last) / 1000)),
		(unsigned int)((unsigned long long)(run - last_run) * 1000 / ((now - last) / 1000)),
		frame_bufs[1].uid >= 0, tm_err2,
		ovc_uid >= 0 ? (int)ovc_w : -1, ovc_failed ? " failed" : "", ovc_err,
		tm_sum[TM_FB] / tm_frames, tm_max[TM_FB],
		tm_sum[TM_CSC] / tm_frames, tm_max[TM_CSC],
		tm_sum[TM_OVL] / tm_frames, tm_max[TM_OVL],
		tm_sum[TM_CONV] / tm_frames, tm_sum[TM_COMP] / tm_frames,
		tm_opaque / tm_frames, tm_mixed / tm_frames,
		tm_sum[TM_CHIP] / tm_frames, tm_chip_bands / tm_frames,
		tm_sum[TM_BG] / tm_frames, tm_sum[TM_READ] / tm_frames,
		tm_reads / tm_frames, tm_skipped / tm_frames, tm_partial,
		rowdma_ready() ? "on" : "off", tm_dma_err, tm_batches,
		tm_dma_setup / tm_frames, tm_dma_wait / tm_frames, tm_dma_after / tm_frames,
		tm_dma_checks / 64, tm_dma_differ, tm_dma_wrong,
		tm_sum[TM_SEND] / tm_frames, tm_max[TM_SEND],
		tm_sum[TM_IDLE] / tm_frames, tm_sum[TM_ALL] / tm_frames, tm_max[TM_ALL]);
	if (n > sizeof(line) - 1)
		n = sizeof(line) - 1;
	probe_write(TIMING_FILE, line, n, 0);
	for (i = 0; i < TM_N; i++)
		tm_sum[i] = tm_max[i] = 0;
	tm_frames = tm_reads = tm_opaque = tm_mixed = 0;
	tm_ahead = tm_late = tm_skipped = tm_partial = 0;
	tm_batches = tm_chip_bands = tm_dma_setup = tm_dma_wait = tm_dma_after = 0;
	last_run = run;
	last = tm_now();
}
#endif

static int send_frame(void)
{
	static int fid = 0;
	static unsigned int failed_us;	/* last failed allocation, 0: none */
	const struct UVC_FRAME_UNCOMPRESSED(2) *frames =
		video_streaming_descriptors.frames_uncompressed_nv12;
	int frame_count = sizeof(video_streaming_descriptors.frames_uncompressed_nv12) /
			  sizeof(video_streaming_descriptors.frames_uncompressed_nv12[0]);
	int index = uvc_probe_control_setting.bFrameIndex;
	struct frame_buf *buf;
	unsigned int us, size;
	int ret;
#ifdef TIMING_PROBE
	unsigned int tm_start = tm_now();
#endif

	if (uvc_probe_control_setting.bFormatIndex != FORMAT_INDEX_UNCOMPRESSED_NV12)
		return 0;

	/* The index comes from the PC: never read past the table. */
	if (index < 1 || index > frame_count)
		index = 1;
	frame_w = frames[index - 1].wWidth;
	frame_h = frames[index - 1].wHeight;
	size = UVC_FRAME_PADDING_SIZE + VIDEO_FRAME_SIZE_NV12(frame_w, frame_h);

	/* A new size, or no buffer yet (no memory at boot): then one try a
	 * second. (No frame is queued here: the last one was waited for.) */
	if (size != frame_bufs_size) {
		us = (unsigned int)ksceKernelGetSystemTimeWide();
		if (failed_us && us - failed_us < 1000 * 1000)
			return 0;
		uvc_frame_term();
		ret = uvc_frame_init(size);
		failed_us = ret < 0 ? (us | 1) : 0;
		if (ret < 0)
			return ret;
		frame_cur = 0;
		frame_send_us = frame_prep_us = 0;
	}

	if (!rowdma_tried) {
		rowdma_tried = 1;
		ret = rowdma_start();
#ifdef TIMING_PROBE
		tm_dma_err = ret;
#endif
	}

	buf = &frame_bufs[!frame_cur];
	us = (unsigned int)ksceKernelGetSystemTimeWide() - buf->at_us;
	if (buf->uid >= 0 && buf->ready && buf->w == frame_w && buf->h == frame_h &&
	    us <= FRAME_AHEAD_MAX_AGE_US) {
		frame_cur = !frame_cur;
#ifdef TIMING_PROBE
		tm_ahead++;
#endif
	} else {
		buf = &frame_bufs[0];
		frame_cur = 0;
		ret = frame_prepare(buf, frame_w, frame_h);
		if (ret < 0)
			return ret;
	}
	buf->ready = 0;
	if (frame_bufs[1].uid < 0 && !frame2_failed && frame_ahead_wanted()) {
		ret = uvc_frame2_init(size);
		frame2_failed = ret < 0;
#ifdef TIMING_PROBE
		tm_err2 = ret;
#endif
	}

	ret = uvc_frame_transfer(buf->addr, UVC_PAYLOAD_SIZE(VIDEO_FRAME_SIZE_NV12(frame_w, frame_h)),
				 fid, 1);
	if (ret < 0)
		return ret;
	fid ^= 1;

	/* A frame cancelled by a stop has no end: the last end is then before
	 * its start, and the difference huge. */
	us = uvc_frame_done_us - uvc_frame_sent_us;
	if (us < 100000)
		frame_send_us = frame_send_us ? (frame_send_us * 7 + us) / 8 : us;
#ifdef TIMING_PROBE
	tm_add(TM_SEND, us < 100000 ? us : 0);
	/* (Only if frame_ahead prepared one during this send.) */
	if (frame_bufs[!frame_cur].ready && tm_ahead_end - uvc_frame_sent_us < 100000) {
		if ((int)(uvc_frame_done_us - tm_ahead_end) > 0)
			tm_sum[TM_IDLE] += uvc_frame_done_us - tm_ahead_end;
		else
			tm_late++;
	}
	tm_add(TM_ALL, tm_now() - tm_start);
	tm_frames++;
	timing_line();
#endif
	return 0;
}

static int display_vblank_cb_func(int notifyId, int notifyCount, int notifyArg, void *common)
{
	static unsigned int frames = 0;
	unsigned int elapsed;

	if (!stream)
		return 0;

	frames += notifyCount;
	elapsed = FPS_TO_INTERVAL(60 / frames);

	if (elapsed >= uvc_probe_control_setting.dwFrameInterval) {
		ksceKernelSetEventFlag(uvc_event_flag_id, 1);
		frames = 0;
	}

	return 0;
}

/* Raw ksceUdcdGetDrvState values read right after the boot takeover, when
 * our driver is known to be running and MTP known to be stopped. Later
 * states are compared with these instead of being decoded: the meaning of
 * the bits did not match vitasdk's documentation on hardware (build of
 * 2026-11-21 read our running driver as stopped and retook USB from
 * itself, which hung USB until reboot). */
static int usb_states_known;
static int usb_ours_running_state, usb_mtp_stopped_state;

static void usb_record_states(void)
{
	usb_ours_running_state = ksceUdcdGetDrvState(UVC_DRIVER_NAME);
	usb_mtp_stopped_state = ksceUdcdGetDrvState("USB_MTP_Driver");
	usb_states_known = usb_ours_running_state >= 0 &&
			   usb_mtp_stopped_state >= 0;
	DLOG("reference states: VITASYNC 0x%08X (running), "
	     "USB_MTP_Driver 0x%08X (stopped), callback says running %d\n",
	     usb_ours_running_state, usb_mtp_stopped_state, usb_driver_running);
}


/* Our driver was stopped: both signals must agree. If either one doesn't
 * behave as expected, no retake happens, which is safe. */
static int usb_ours_evicted(void)
{
	int st = ksceUdcdGetDrvState(UVC_DRIVER_NAME);

	return !usb_driver_running && st >= 0 && st != usb_ours_running_state;
}

static int usb_mtp_restarted(void)
{
	int st = ksceUdcdGetDrvState("USB_MTP_Driver");

	return st >= 0 && st != usb_mtp_stopped_state;
}

/*
 * Stepping aside for VitaShell's USB transfer (build 111).
 *
 * VitaShell (also VitaDeploy's File Manager) opens USB transfer by loading
 * its usbdevice.skprx, whose module_start calls
 * ksceUdcdStopCurrentInternal(2) to stop the current USB drivers, ours
 * included; then it stops MTP and starts its storage device (05d3). Before
 * build 111 it stopped us in whatever state we were in: after a video stop
 * a frame request stayed queued forever, and the Vita froze there.
 *
 * Our hook on ksceUdcdStopCurrentInternal runs first, in the caller's
 * thread. It stops everything we send and cancels everything we have
 * queued, waits (200 ms at most) for uvc_thread to leave a frame or
 * heartbeat it may be in the middle of, then lets the call go on. From then
 * on we queue nothing and answer no request (usb_yielded), until
 * usb_retake takes USB back after VitaShell's transfer closes.
 */
static SceUID udcd_stop_current_hook_uid = -1;
static tai_hook_ref_t udcd_stop_current_ref;
/* Set by uvc_thread while it may queue something on USB (a frame or a
 * heartbeat), after checking usb_yielded. */
static volatile int uvc_busy;
#ifdef DEBUG
static volatile unsigned int dbg_yield_n, dbg_yield_wait_ms, dbg_unyield_n;
#endif

#define USB_YIELD_WAIT_MS	200

#ifdef USB_PROBE
/*
 * USB probe (make PROBE=1, test only, build id 122). Build 111 still left
 * VitaShell stuck for ~30 s (PS frees it) when USB transfer opened or
 * closed after input sent into VitaShell during a capture. A first probe
 * with a status thread and a hook on the cable-state check never saw it
 * happen (4 tries), so this one only writes a line when something is
 * called: the steps of VitaShell's startUsb()/stopUsb(), every udcd
 * start/stop/activate/deactivate (ours, VStor's, MTP's), our yield, and
 * each change the retake check sees. Lines go to
 * ur0:data/VitaSync_probe.txt, synced at once so a forced power-off keeps
 * them. Not while the system goes down (file IO blocks a shutdown).
 */
#define PROBE_FILE	"ur0:data/VitaSync_probe.txt"

/* Time in ms since boot, then the line, then our state. */
#define PROBE(...) do { \
	if (!going_down) { \
		char b__[256]; \
		int n__ = snprintf(b__, sizeof(b__), "%8u ", \
			(unsigned int)(ksceKernelGetSystemTimeWide() / 1000)); \
		n__ += snprintf(b__ + n__, sizeof(b__) - n__, __VA_ARGS__); \
		n__ += snprintf(b__ + n__, sizeof(b__) - n__, \
			" | busy %d wait %d pend %d stream %d yielded %d " \
			"running %d ctrl %d audio_idle %d ep2 %d | attach %u " \
			"detach %u drvstart %u drvstop %u\n", \
			uvc_busy, uvc_frame_waiting, uvc_frame_pending, stream, \
			usb_yielded, usb_driver_running, pc_control_active, \
			audio_idle(), ep2_busy, probe_attach_n, probe_detach_n, \
			probe_drv_start_n, probe_drv_stop_n); \
		if (n__ > (int)sizeof(b__) - 1) \
			n__ = sizeof(b__) - 1; \
		probe_write(PROBE_FILE, b__, n__, 0); \
	} \
} while (0)

/*
 * One pass-through hook per function: up to 4 arguments go through
 * unchanged (all of these take 0 to 3). A line before and after, with the
 * time the call took. arg 0 is shown as a string for ksceUdcdStart/Stop
 * (a kernel pointer to the driver name), as a number otherwise.
 */
struct probe_hook {
	const char *module;
	unsigned int lib, nid;
	const char *name;
	int name_arg;		/* arg 0 is the driver name */
};

static const struct probe_hook probe_hooks[] = {
	{ "SceUdcd", 0xBC05A8FB, 0x9FD733EA, "ksceUdcdStart", 1 },
	{ "SceUdcd", 0xBC05A8FB, 0x1494293B, "ksceUdcdStop", 1 },
	{ "SceUdcd", 0xBC05A8FB, 0x4FDEA423, "ksceUdcdActivate", 0 },
	{ "SceUdcd", 0xBC05A8FB, 0x8AE87657, "ksceUdcdDeactivate", 0 },
	{ "SceMtpIfDriver", 0x5EFA4138, 0xC5327CAC, "sceMtpIfStartDriver", 0 },
	{ "SceMtpIfDriver", 0x5EFA4138, 0xC0CFA3BC, "sceMtpIfStopDriver", 0 },
	{ "SceUsbstorVStorDriver", 0x17F294B9, 0xB606F1AF, "sceUsbstorVStorStart", 0 },
	{ "SceUsbstorVStorDriver", 0x17F294B9, 0x0FD67059, "sceUsbstorVStorStop", 0 },
	{ "SceAppMgr", 0x8AF17416, 0x3EF143BF, "sceAppMgrDestroyOtherApp", 0 },
};
#define PROBE_HOOKS	(sizeof(probe_hooks) / sizeof(probe_hooks[0]))

static SceUID probe_hook_uid[PROBE_HOOKS];
static tai_hook_ref_t probe_ref[PROBE_HOOKS];

typedef int (*probe_fn)(int, int, int, int);

static int probe_call(int i, int a0, int a1, int a2, int a3)
{
	const struct probe_hook *h = &probe_hooks[i];
	struct _tai_hook_user *cur = (struct _tai_hook_user *)probe_ref[i];
	struct _tai_hook_user *nxt = (struct _tai_hook_user *)cur->next;
	SceUInt64 t = ksceKernelGetSystemTimeWide();
	int ret;

	if (h->name_arg && a0)
		PROBE("> %s(%s)", h->name, (const char *)a0);
	else
		PROBE("> %s(0x%X)", h->name, a0);
	ret = nxt ? ((probe_fn)nxt->func)(a0, a1, a2, a3)
		  : ((probe_fn)cur->old)(a0, a1, a2, a3);
	PROBE("< %s = 0x%08X in %u ms", h->name, ret,
	      (unsigned int)((ksceKernelGetSystemTimeWide() - t) / 1000));
	return ret;
}

#define PROBE_HOOK_FN(i) \
	static int probe_hook_##i(int a0, int a1, int a2, int a3) \
	{ return probe_call(i, a0, a1, a2, a3); }
PROBE_HOOK_FN(0) PROBE_HOOK_FN(1) PROBE_HOOK_FN(2) PROBE_HOOK_FN(3)
PROBE_HOOK_FN(4) PROBE_HOOK_FN(5) PROBE_HOOK_FN(6) PROBE_HOOK_FN(7)
PROBE_HOOK_FN(8)

/* Writes the EP0 events after each burst. On another core than the
 * plugin's other threads (all on core 0): if core 0 hangs, this may still
 * run, and the loop counts tell. */
static volatile int probe_ep0_run;
static SceUID probe_ep0_id = -1;

static void probe_write_ev(const struct ep0_ev *e)
{
	char buf[200];
	int n = snprintf(buf, sizeof(buf),
			 "  %10u %c %02X %02X value %04X index %04X len %u ret 0x%08X | "
			 "intr %08X stage %04X count %u ctl %04X\n",
			 e->us, e->what, e->type, e->req, e->value, e->index, e->length,
			 e->ret, e->intr, e->stage, e->count, e->ctl);

	probe_write(PROBE_FILE, buf, n, 0);
}

static int probe_ep0_thread(SceSize args, void *argp)
{
	static char buf[200];
	unsigned int written = 0, seen = 0, quiet = 0, loops = 0, stuck = 0;

	(void)args;
	(void)argp;
	while (probe_ep0_run) {
		unsigned int head = ep0_ev_head;
		int n;

		ksceKernelDelayThread(100 * 1000);
		if (going_down)
			continue;
		/* uvc_thread loops every 8 ms at most. */
		if (probe_uvc_loops == loops && loops) {
			if (++stuck == 10)
				PROBE("uvc_thread hasn't looped for 1 s (%u), watchdog loops %u",
				      loops, probe_watchdog_loops);
		} else {
			stuck = 0;
		}
		loops = probe_uvc_loops;
		if (head != seen) {
			seen = head;
			quiet = 0;
			continue;
		}
		if (head == written || ++quiet < 5)
			continue;
		n = snprintf(buf, sizeof(buf), "%8u EP0: %u events, %u receives with a late status stage, "
			     "waits: max %u us, %u given up; the last events (us):\n",
			     (unsigned int)(ksceKernelGetSystemTimeWide() / 1000), head,
			     ep0_late_status, ep0_wait_max, ep0_wait_fail);
		probe_write(PROBE_FILE, buf, n, 0);
		written = head - written > 24 ? head - 24 : written;
		for (; written != head; written++)
			probe_write_ev(&ep0_ev_ring[written % EP0_EV_RING]);
	}
	return 0;
}

static void probe_install(const tai_module_info_t *udcd)
{
	static const probe_fn fns[] = {
		probe_hook_0, probe_hook_1, probe_hook_2, probe_hook_3,
		probe_hook_4, probe_hook_5, probe_hook_6, probe_hook_7,
		probe_hook_8,
	};
	char line[160];
	unsigned int i;
	int n;

	_Static_assert(sizeof(fns) / sizeof(fns[0]) == PROBE_HOOKS,
		       "one hook function per probe_hooks entry");
	/* Appended: the log of a freeze must survive the restart after it. */
	n = snprintf(line, sizeof(line), "\n==== %8u probe " VITASYNC_VERSION " " __TIME__
		     ", SceUdcd 0x%08X%s\n",
		     (unsigned int)(ksceKernelGetSystemTimeWide() / 1000),
		     (unsigned int)udcd->module_nid, udcd_regs ? "" : " (unknown)");
	probe_write(PROBE_FILE, line, n, 0);
	probe_ep0_run = 1;
	probe_ep0_id = ksceKernelCreateThread("vitasync_probe", probe_ep0_thread,
					      0x3B, 0x2000, 0, 0x20000, 0);
	if (probe_ep0_id >= 0)
		ksceKernelStartThread(probe_ep0_id, 0, NULL);
	for (i = 0; i < PROBE_HOOKS; i++) {
		probe_hook_uid[i] = taiHookFunctionExportForKernel(KERNEL_PID,
			&probe_ref[i], probe_hooks[i].module, probe_hooks[i].lib,
			probe_hooks[i].nid, fns[i]);
		n = snprintf(line, sizeof(line), "         hook %s: 0x%08X\n",
			     probe_hooks[i].name, probe_hook_uid[i]);
		probe_write(PROBE_FILE, line, n, 0);
	}
}

static void probe_remove(void)
{
	unsigned int i;

	if (probe_ep0_id >= 0) {
		probe_ep0_run = 0;
		ksceKernelWaitThreadEnd(probe_ep0_id, NULL, NULL);
		ksceKernelDeleteThread(probe_ep0_id);
		probe_ep0_id = -1;
	}
	for (i = 0; i < PROBE_HOOKS; i++)
		if (probe_hook_uid[i] > 0)
			taiHookReleaseForKernel(probe_hook_uid[i], probe_ref[i]);
}
#else
#define PROBE(...)	((void)0)
#endif

static void usb_yield(void)
{
	int ms;

	usb_yielded = 1;
	stream = 0;
	audio_set_streaming(0);
	pc_control_release();
	/* Lets uvc_thread out if it waits for a frame (with the barrier
	 * that pairs with its uvc_busy). */
	uvc_frame_release();
	PROBE("  yield: stopped sending, frame released");

	for (ms = 0; ms < USB_YIELD_WAIT_MS && (uvc_busy || cast_hid_busy || !audio_idle()); ms++)
		ksceKernelDelayThread(1000);
	PROBE("  yield: waited %d ms", ms);
#ifdef DEBUG
	dbg_yield_n++;
	dbg_yield_wait_ms = ms;
#endif

	/* Nothing of ours is being queued any more: cancel what is left.
	 * EP1 again for a frame queued in the instant before the stop. The
	 * EP3 cancel doesn't re-arm (pc_hid_recv_on_complete). */
	ksceUdcdReqCancelAll(&endpoints[1]);
	uvc_frame_pending = 0;
	ksceKernelSetEventFlag(uvc_frame_req_evflag, 1);
	ksceUdcdReqCancelAll(&endpoints[2]);
	ep2_busy = 0;
	ksceUdcdReqCancelAll(&endpoints[3]);
	ksceUdcdReqCancelAll(&endpoints[4]);
	files_set_online(0);
	ksceUdcdReqCancelAll(&endpoints[5]);
	ksceUdcdReqCancelAll(&endpoints[6]);
	cast_set_online(0);
	ksceUdcdReqCancelAll(&endpoints[7]);
	PROBE("  yield: all requests cancelled");
}

static int udcd_stop_current_hook(int bus)
{
	int ret;
#ifdef USB_PROBE
	SceUInt64 t = ksceKernelGetSystemTimeWide();
#endif

	PROBE("> StopCurrentInternal(bus %d)", bus);
	BOOT_EV("StopCurrentInternal(bus)", bus);
	usb_yield();
	/* TAI_CONTINUE by hand: its (int (*)()) cast means "no arguments"
	 * to this compiler (same as the descriptor hook). */
	{
		struct _tai_hook_user *cur =
			(struct _tai_hook_user *)udcd_stop_current_ref;
		struct _tai_hook_user *nxt =
			(struct _tai_hook_user *)cur->next;

		ret = nxt ? ((int (*)(int))nxt->func)(bus)
			  : ((int (*)(int))cur->old)(bus);
	}
	PROBE("< StopCurrentInternal = 0x%08X in %u ms", ret,
	      (unsigned int)((ksceKernelGetSystemTimeWide() - t) / 1000));
	/* If that didn't stop our driver after all, carry on: arm the HID
	 * receive again (attach won't, nothing reconnects). */
	if (usb_driver_running) {
		usb_yielded = 0;
		pc_hid_start_receive();
#ifdef DEBUG
		dbg_unyield_n++;
#endif
	}
	return ret;
}

/*
 * Detecting a video stop (build 115).
 *
 * The video endpoint is bulk, so the PC's uvcvideo stops a stream with
 * CLEAR_FEATURE(ENDPOINT_HALT) on EP1, which udcd handles itself and never
 * passes to uvc_udcd_process_request: uvc_handle_video_abort doesn't run,
 * stream stays 1, and the last frame stays queued with uvc_thread waiting
 * on it. Input (pc_control_apply) and the heartbeat run in uvc_thread, so
 * they stopped too until the next start.
 *
 * While the PC streams, uvcvideo keeps reads queued and a frame goes out in
 * ~25 ms. A frame left unread for UVC_STOP_TIMEOUT_MS means the PC stopped
 * reading: this thread then does what the abort path would have done. The
 * cancel comes from this thread, after stream = 0, as in sysevent_handler
 * and usb_yield (build 103 crashed cancelling in uvc_thread while still
 * streaming). PC input isn't released: it must keep working.
 */
#define UVC_STOP_TIMEOUT_MS	1000
#define UVC_WATCHDOG_TICK_US	100000

static SceUID uvc_watchdog_id = -1;
static volatile int uvc_watchdog_run;
static volatile unsigned int uvc_stop_detected_n;

static int uvc_watchdog_thread(SceSize args, void *argp)
{
	(void)args;
	(void)argp;
	while (uvc_watchdog_run) {
		ksceKernelDelayThread(UVC_WATCHDOG_TICK_US);
#ifdef USB_PROBE
		probe_watchdog_loops++;
#endif
		if (!stream || !uvc_frame_pending || usb_yielded || going_down)
			continue;
		if ((unsigned int)(ksceKernelGetSystemTimeWide() / 1000) -
		    uvc_frame_sent_ms < UVC_STOP_TIMEOUT_MS)
			continue;

		stream = 0;
		ksceUdcdClearFIFO(&endpoints[1]);
		uvc_frame_release();
		uvc_stop_detected_n++;
		PROBE("video stop detected: frame unread for %u ms",
		      UVC_STOP_TIMEOUT_MS);
	}
	return 0;
}

/* The debug log is on ur0:, which VitaShell's USB transfer never hands to
 * the PC, so it can be written at any time. */
#define DFLUSH_SAFE()	DFLUSH()

/* After VitaShell's USB transfer closes, the port is back in MTP mode
 * (VitaShell restarts only MTP). Clear what the eviction left behind, then
 * take the port again as at boot. If that fails, give it back to MTP so the
 * port is never left dead. */
static int usb_retake(void)
{
	int ret;

	stream = 0;
	pc_control_release();
	/* A heartbeat in flight when the port was taken may never complete,
	 * which would leave ep2_busy set and stop all later heartbeats. */
	ksceUdcdReqCancelAll(&endpoints[2]);
	ep2_busy = 0;
	memcpy(&uvc_probe_control_setting, &uvc_probe_control_setting_default,
	       sizeof(uvc_probe_control_setting));

	DLOG("retaking USB\n");
	PROBE("  retake: taking USB back");
	/* Our requests may go out again (the attach that follows arms the
	 * HID receive). */
	usb_yielded = 0;
	ret = usb_takeover();
	if (ret < 0) {
		DLOG("retake failed (0x%08X), giving USB back to MTP\n", ret);
		PROBE("  retake failed 0x%08X", ret);
		usb_yielded = 1;
		usb_restore_mtp();
	} else {
		DLOG("retake OK\n");
		PROBE("  retake OK");
	}
	DFLUSH_SAFE();
	return ret;
}

#define USB_CHECK_INTERVAL_US	1000000	/* driver states read once a second */
/* Checks in a row (one a second) before retaking. VitaShell restarts MTP
 * in the middle of closing USB transfer, then still unloads its module and
 * re-reads the memory card. Retaking 1.5 s after MTP came back (2 checks,
 * builds 95-112) came while that was going on; 5 leaves it the time. */
#define USB_FREE_CHECKS		5
#define USB_RETAKE_MAX_FAILS	3	/* then stop trying until next load */

static int uvc_thread(SceSize args, void *argp)
{
	SceUID display_vblank_cb_uid;

	stream = 0;
	DLOG("uvc_thread: started\n");
	BOOT_EV("uvc_thread starts", 0);
	/* For the heartbeat's sticks: in SceCtrl's default digital mode they
	 * always read 128. */
	DCALL(ksceCtrlSetSamplingMode(SCE_CTRL_MODE_ANALOG_WIDE));
	/* Retaking the port is only armed once the boot takeover worked and
	 * the reference states could be read. */
	if (DCALL(uvc_start()) == 0)
		usb_record_states();
	BOOT_EV("driver states read", usb_states_known);
	rear_panel_info_read();
	BOOT_EV("rear panel read", 0);
	DLOG("rear panel: X %d-%d, Y %d-%d, force %u-%u\n",
	     rear_panel_info.minAaX, rear_panel_info.maxAaX,
	     rear_panel_info.minAaY, rear_panel_info.maxAaY,
	     rear_panel_info.minForce, rear_panel_info.maxForce);
	int usb_free_checks = 0, usb_retake_fails = 0;
	SceUInt64 next_usb_check = 0;
	/* First write to ux0:. By now (15 s+ after start) henlo has mounted
	 * the SD2Vita, so the log lands on the card the PC mounts. */
	DFLUSH();

#ifdef DEBUG
	unsigned int dbg_attach_seen = 0, dbg_detach_seen = 0, dbg_yield_seen = 0;
	unsigned int dbg_stop_seen = 0;
	int dbg_stream_seen = 0, dbg_rx_logged = 0, dbg_last_frame_err = 0;
	unsigned int dbg_rx_err_seen = 0;
	int dbg_ours_seen = -1, dbg_mtp_seen = -1, dbg_running_seen = -1;
#endif

	display_vblank_cb_uid = ksceKernelCreateCallback("uvc_display_vblank", 0,
							 display_vblank_cb_func, NULL);

	DCALL(ksceDisplayRegisterVblankStartCallback(display_vblank_cb_uid));

	SceUInt64 last_hb = ksceKernelGetSystemTimeWide();
	unsigned int seen_rx = rx_sequence;
	SceUInt64 last_rx_change = last_hb;
	SceUInt64 next_power_tick = 0;
	SceUInt64 last_stream = last_hb;
	int was_streaming = 0;	/* stream as last seen, for the wake at start */
	BOOT_EV("uvc_thread loops", 0);

	while (uvc_thread_run) {
		unsigned int out_bits;

		BC(bc_uvc_where, 1);
#ifdef USB_PROBE
		probe_uvc_loops++;
#endif
		int ret = ksceKernelWaitEventFlagCB(uvc_event_flag_id, 1,
			SCE_EVENT_WAITOR | SCE_EVENT_WAITCLEAR_PAT,
			&out_bits, (SceUInt32[]){8000});

		/* Re-apply the emulated pad continuously: the emulation
		 * expires after uiMake sampling counts. Must run from real
		 * thread context, not from the vblank callback. */
		pc_control_apply();

		SceUInt64 now = ksceKernelGetSystemTimeWide();

		/* The video starts (the PC's commit, set from a USB callback):
		 * light a screen that went dim or dark, or the PC would record
		 * a frozen picture. The keep-awake ticks below follow at once. */
		{
			int streaming = stream;

			if (streaming != was_streaming)
				BOOT_EV("video stream", streaming);
			if (streaming && !was_streaming && !going_down) {
				screen_wake();
				next_power_tick = 0;
			}
			was_streaming = streaming;
		}

		/* The second frame buffer and the overlay's DMA go about 5 s
		 * after the video. */
		if (stream)
			last_stream = now;
		else if ((frame_bufs[1].uid >= 0 || rowdma_tried) && !uvc_frame_pending &&
			 now - last_stream >= 5 * 1000 * 1000)
			uvc_frame2_term();

		/* Garde-eveil : pendant le streaming, annule TOUS les
		 * minuteurs d'economie d'energie du systeme (veille auto,
		 * extinction OLED, assombrissement OLED). Sinon la Vita se
		 * met en standby toute seule au bout d'un moment (et l'ecran
		 * s'assombrit d'abord). Aucun impact en jeu : seule la
		 * bascule power-save est concernee, aucune entree injectee. */
		if (stream && now >= next_power_tick) {
			ksceKernelPowerTick(SCE_KERNEL_POWER_TICK_DISABLE_AUTO_SUSPEND);
			ksceKernelPowerTick(SCE_KERNEL_POWER_TICK_DISABLE_OLED_OFF);
			ksceKernelPowerTick(SCE_KERNEL_POWER_TICK_DISABLE_OLED_DIMMING);
			next_power_tick = now + 10 * 1000 * 1000;
		}

		/* (Re)install touch interceptors once PC reports flow. */
		if (touch_hooks_wanted && !touch_hooks_installed) {
			touch_hooks_install();
			BOOT_EV("touch hooks installed", 0);
			touch_hooks_wanted = 0;
		}

		/* Releases the cast gamepad and touchscreen once the app
		 * stops sending (suspended, quit, crashed). */
		cast_input_tick();

		if (now - last_hb >= 500000) { /* heartbeat every ~500 ms */
			last_hb = now;
#if ENABLE_HEARTBEAT
			/* uvc_busy before the check pairs with usb_yield. */
			uvc_busy = 1;
			__sync_synchronize();
			if (!usb_yielded) {
				BOOT_EV("heartbeat", 0);
				pc_hid_send_input_heartbeat();
				BOOT_EV("heartbeat queued", ep2_busy);
			}
			uvc_busy = 0;
#endif
		}

		/* Take the port back once VitaShell's USB transfer has closed.
		 * Opening it stops every udcd driver (ours too) and MTP, and
		 * closing it restarts only MTP. So "ours evicted + MTP back"
		 * can only mean it has closed. */
		/* Not while the system takes USB down for a sleep or reboot. */
		if (usb_states_known && usb_retake_fails < USB_RETAKE_MAX_FAILS &&
		    !going_down && now >= next_usb_check) {
			next_usb_check = now + USB_CHECK_INTERVAL_US;
#ifdef DEBUG
			{
				int ours = ksceUdcdGetDrvState(UVC_DRIVER_NAME);
				int mtp = ksceUdcdGetDrvState("USB_MTP_Driver");

				if (ours != dbg_ours_seen || mtp != dbg_mtp_seen ||
				    usb_driver_running != dbg_running_seen) {
					dbg_ours_seen = ours;
					dbg_mtp_seen = mtp;
					dbg_running_seen = usb_driver_running;
					DLOG("states: VITASYNC 0x%08X, USB_MTP_Driver 0x%08X, "
					     "callback says running %d (starts %u, stops %u)\n",
					     ours, mtp, dbg_running_seen,
					     dbg_drv_start_n, dbg_drv_stop_n);
					DFLUSH_SAFE();
				}
			}
#endif
#ifdef USB_PROBE
			{
				static int seen_ours = -1, seen_mtp = -1, seen_run = -1;
				int ours = ksceUdcdGetDrvState(UVC_DRIVER_NAME);
				int mtp = ksceUdcdGetDrvState("USB_MTP_Driver");

				if (ours != seen_ours || mtp != seen_mtp ||
				    usb_driver_running != seen_run) {
					seen_ours = ours;
					seen_mtp = mtp;
					seen_run = usb_driver_running;
					PROBE("  retake check: VITASYNC 0x%08X (ref 0x%08X), "
					      "MTP 0x%08X (ref 0x%08X), free checks %d",
					      ours, usb_ours_running_state, mtp,
					      usb_mtp_stopped_state, usb_free_checks);
				}
			}
#endif
			if (usb_ours_evicted() && usb_mtp_restarted()) {
				if (++usb_free_checks >= USB_FREE_CHECKS) {
					usb_free_checks = 0;
					BC(bc_uvc_where, 7);
					if (usb_retake() < 0)
						usb_retake_fails++;
					BC(bc_uvc_where, 8);
				}
			} else {
				usb_free_checks = 0;
			}
		}

		/* Watchdog: if reports stop arriving for >1 s while a
		 * control session is active (app closed, crashed or
		 * unplugged), release everything. NB : on ne retire PLUS
		 * les hooks tactiles ici � taiHookReleaseForKernel sur
		 * une fonction qu'un thread du jeu est en train d'ex�cuter
		 * = use-after-free = panique al�atoire au lancement d'un
		 * jeu (le silence USB >1 s arrive pr�cis�ment pendant la
		 * fen�tre de boot du jeu). Les hooks restent pos�s et
		 * font du pass-through tant que pc_touch_active=0 ; seul
		 * module_stop les d�pose (syst�me au repos). */
		if (rx_sequence != seen_rx) {
			seen_rx = rx_sequence;
			last_rx_change = now;
		} else if (pc_control_active && now - last_rx_change > 1000000ULL) {
			pc_control_release();
			pc_touch_release_all();
			touch_hooks_wanted = 0;
		}

		uvc_busy = 1;
		__sync_synchronize();
		if (ret == 0 && stream && !going_down &&
		    !usb_yielded) {
			BC(bc_uvc_where, 3);
			int sf = send_frame();
			uvc_busy = 0;
			BC(bc_uvc_where, 4);
#ifdef DEBUG
			/* Log each new error code once, not every frame. */
			if (sf < 0 && sf != dbg_last_frame_err) {
				DLOG("send_frame = 0x%08X\n", sf);
				DFLUSH_SAFE();
			}
			if (sf < 0)
				dbg_last_frame_err = sf;
#else
			(void)sf;
#endif
		}
		uvc_busy = 0;

#ifdef DEBUG
		if (uvc_stop_detected_n != dbg_stop_seen) {
			dbg_stop_seen = uvc_stop_detected_n;
			DLOG("video stop detected #%u (frame unread for %u ms)\n",
			     dbg_stop_seen, UVC_STOP_TIMEOUT_MS);
			DFLUSH_SAFE();
		}
		if (dbg_yield_n != dbg_yield_seen) {
			dbg_yield_seen = dbg_yield_n;
			DLOG("yielded USB #%u (StopCurrentInternal), waited %u ms, "
			     "un-yielded %u\n", dbg_yield_seen, dbg_yield_wait_ms,
			     dbg_unyield_n);
			DFLUSH_SAFE();
		}
		if (dbg_attach_n != dbg_attach_seen) {
			dbg_attach_seen = dbg_attach_n;
			DLOG("attach #%u (usb_version %d)\n",
			     dbg_attach_seen, dbg_attach_usb_version);
			DFLUSH_SAFE();
		}
		if (dbg_detach_n != dbg_detach_seen) {
			dbg_detach_seen = dbg_detach_n;
			DLOG("detach #%u\n", dbg_detach_seen);
			DFLUSH_SAFE();
		}
		if (stream != dbg_stream_seen) {
			dbg_stream_seen = stream;
			if (stream)
				DLOG("stream on: format %u frame %u interval %u\n",
				     uvc_probe_control_setting.bFormatIndex,
				     uvc_probe_control_setting.bFrameIndex,
				     (unsigned int)uvc_probe_control_setting.dwFrameInterval);
			else
				DLOG("stream off\n");
			dbg_last_frame_err = 0;
			DFLUSH_SAFE();
		}
		if (!dbg_rx_logged && pc_hid_recv_ok > 0) {
			dbg_rx_logged = 1;
			DLOG("first HID report received\n");
			DFLUSH_SAFE();
		}
		/* Receive errors can repeat fast: report at heartbeat pace. */
		if (now == last_hb && pc_hid_recv_err != dbg_rx_err_seen) {
			dbg_rx_err_seen = pc_hid_recv_err;
			DLOG("HID receive errors: %u\n", dbg_rx_err_seen);
			DFLUSH_SAFE();
		}
#endif
		/* NB : PAS de uvc_frame_term() sur timeout ! L'ancien code
		 * libérait le buffer toutes les 8 ms d'inactivité, parfois
		 * pendant que le DMA USB relisait encore le dernier frame
		 * envoyé → panic LiveArea aléatoire. Le buffer vit jusqu'à
		 * uvc_stop/module_stop, c'est ~700 Ko, la stabilité avant tout. */
	}

	ksceDisplayUnregisterVblankStartCallback(display_vblank_cb_uid);
	ksceKernelDeleteCallback(display_vblank_cb_uid);

	uvc_stop();

	return 0;
}

static int frame_buf_alloc(struct frame_buf *buf, SceKernelMemBlockType type,
			   unsigned int size, SceKernelAllocMemBlockKernelOpt *opt)
{
	SceUID uid = ksceKernelAllocMemBlock("uvc_frame_buffer", type, size, opt);
	int ret;

	if (uid < 0)
		return uid;
	ret = ksceKernelGetMemBlockBase(uid, (void **)&buf->addr);
	if (ret < 0) {
		ksceKernelFreeMemBlock(uid);
		buf->addr = NULL;
		return ret;
	}
	buf->uid = uid;
	buf->ready = 0;
	return 0;
}

static void frame_buf_free(struct frame_buf *buf)
{
	if (buf->uid >= 0)
		ksceKernelFreeMemBlock(buf->uid);
	buf->uid = -1;
	buf->addr = NULL;
	buf->ready = 0;
}

/* The first buffer, in the kernel's RAM, or in its share of CDRAM when that
 * is full (an app opened right after henlo may take the room first). */
static int uvc_frame_init(unsigned int size)
{
	SceKernelAllocMemBlockKernelOpt opt;
	int ret;

	memset(&opt, 0, sizeof(opt));
	opt.size = sizeof(opt);
	opt.attr = SCE_KERNEL_ALLOC_MEMBLOCK_ATTR_PHYCONT |
		   SCE_KERNEL_ALLOC_MEMBLOCK_ATTR_HAS_ALIGNMENT;
	opt.alignment = 4 * 1024;
	ret = frame_buf_alloc(&frame_bufs[0], 0x10208006, ALIGN(size, 4 * 1024), &opt);
	frame_mem = FRAME_MEM_RAM;
	if (ret < 0) {
		DLOG("frame buffer: no RAM (0x%08X), trying CDRAM\n", ret);
		ret = frame_buf_alloc(&frame_bufs[0], SCE_KERNEL_MEMBLOCK_TYPE_KERNEL_CDRAM_RW,
				      ALIGN(size, 256 * 1024), NULL);
		frame_mem = ret < 0 ? FRAME_MEM_NONE : FRAME_MEM_CDRAM;
	}
	if (ret >= 0)
		frame_bufs_size = size;
	return ret;
}

/* The second buffer (frame_ahead), in the kernel's share of CDRAM: its RAM
 * has no room for another 768 KB (NO_FREE_PHYSICAL_PAGE, 2026-12-12). USB
 * and the IFTU are as fast with it; a cached mapping gained nothing. */
static int uvc_frame2_init(unsigned int size)
{
	return frame_buf_alloc(&frame_bufs[1], SCE_KERNEL_MEMBLOCK_TYPE_KERNEL_CDRAM_RW,
			       ALIGN(size, 256 * 1024), NULL);
}

/* Never while a frame is queued: USB may still be reading it. */
static void uvc_frame2_term(void)
{
	frame_buf_free(&frame_bufs[1]);
	frame_cur = 0;
	frame2_failed = 0;
	rowdma_stop();
	rowdma_tried = 0;
	chip_failed = 0;
}

static int uvc_frame_term()
{
	/* A new frame size (or the stream's end): the overlay cache goes
	 * with the frame, and a failed allocation may be tried again. */
	overlay_cache_free();
	ovc_failed = 0;

	uvc_frame2_term();
	frame_buf_free(&frame_bufs[0]);
	frame_bufs_size = 0;

	return 0;
}

/* Take the USB port: stop the system's drivers (MTP...) and start ours.
 * Used at boot by uvc_start, and again by usb_retake after VitaShell's USB
 * transfer had taken the port. */
static int usb_takeover(void)
{
	int ret;

	ret = DCALL(ksceUdcdDeactivate());
	if (ret < 0 && ret != SCE_UDCD_ERROR_INVALID_ARGUMENT) {
		return ret;
	}

	DCALL(ksceUdcdStop("USB_MTP_Driver", 0, NULL));
	DCALL(ksceUdcdStop("USBPSPCommunicationDriver", 0, NULL));
	DCALL(ksceUdcdStop("USBSerDriver", 0, NULL));
	DCALL(ksceUdcdStop("USBDeviceControllerDriver", 0, NULL));

	ret = DCALL(ksceUdcdStart("USBDeviceControllerDriver", 0, NULL));
	if (ret < 0) {
		return ret;
	}

	ret = DCALL(ksceUdcdStart(UVC_DRIVER_NAME, 0, NULL));
	if (ret < 0) {
		goto err_start_uvc_driver;
	}

	ret = DCALL(ksceUdcdActivate(UVC_USB_PID));
	if (ret < 0) {
		goto err_activate;
	}

	return 0;

err_activate:
	ksceUdcdStop(UVC_DRIVER_NAME, 0, NULL);
err_start_uvc_driver:
	ksceUdcdStop("USBDeviceControllerDriver", 0, NULL);
	return ret;
}

/* Give the port back to the system's MTP mode, as uvc_stop does. */
static void usb_restore_mtp(void)
{
	DCALL(ksceUdcdStart("USBDeviceControllerDriver", 0, NULL));
	DCALL(ksceUdcdStart("USB_MTP_Driver", 0, NULL));
	DCALL(ksceUdcdActivate(0x4E4));
}

int uvc_start(void)
{
	int ret;

	DCALL(ksceDisplayWaitSetFrameBufCB());

	ksceKernelDelayThreadCB(15 * 1000 * 1000);
	DLOG("uvc_start: 15 s delay over\n");
	BOOT_EV("uvc_start: 15 s over, going_down", going_down);

	/* All that can fail without USB goes first. */
	ret = DCALL(uvc_frame_req_init());
	if (ret < 0) {
		usb_yielded = 1;	/* USB stays with the system */
		return ret;
	}
	memcpy(&uvc_probe_control_setting, &uvc_probe_control_setting_default,
	       sizeof(uvc_probe_control_setting));

	ret = usb_takeover();
	if (ret < 0) {
		/* Stopped drivers would leave the Vita without USB until a
		 * reboot. */
		usb_yielded = 1;
		usb_restore_mtp();
		bootlog_usb_taken();
		return ret;
	}
	bootlog_usb_taken();

	/* Early, before the first frame. Without memory for it, USB stays up
	 * all the same (input, files, cast) and send_frame tries again. */
	DCALL(uvc_frame_init(UVC_FRAME_PADDING_SIZE + VIDEO_FRAME_SIZE_NV12(960, 544)));

	return 0;
}

int uvc_stop(void)
{
	ksceUdcdDeactivate();
	ksceUdcdStop(UVC_DRIVER_NAME, 0, NULL);
	ksceUdcdStop("USBDeviceControllerDriver", 0, NULL);
	ksceUdcdStart("USBDeviceControllerDriver", 0, NULL);
	ksceUdcdStart("USB_MTP_Driver", 0, NULL);
	ksceUdcdActivate(0x4E4);

	uvc_frame_term();

	return 0;
}

static SceUID SceUdcd_sub_01E1128C_hook_uid = -1;
static tai_hook_ref_t SceUdcd_sub_01E1128C_ref;

static int SceUdcd_sub_01E1128C_hook_func(const SceUdcdConfigDescriptor *config_descriptor, void *desc_data)
{
	int ret;
	SceUdcdConfigDescriptor *dst = desc_data;

	/* Chain-aware: respect hooks installed after ours. */
	{
		struct _tai_hook_user *cur =
			(struct _tai_hook_user *)SceUdcd_sub_01E1128C_ref;
		struct _tai_hook_user *nxt =
			(struct _tai_hook_user *)cur->next;
		ret = nxt
			? ((int (*)(const SceUdcdConfigDescriptor *, void *))nxt->func)
			  (config_descriptor, desc_data)
			: ((int (*)(const SceUdcdConfigDescriptor *, void *))cur->old)
			  (config_descriptor, desc_data);
	}

	/* Only into our own descriptor: this function builds every driver's,
	 * and VitaShell's storage device (05d3) used to get our video IAD
	 * too (lsusb -v, 2026-11-25). */
	if ((config_descriptor == &confdesc_hi ||
	     config_descriptor == &confdesc_full) &&
	    dst->wTotalLength == config_descriptor->wTotalLength) {
		memmove(desc_data + USB_DT_CONFIG_SIZE + sizeof(interface_association_descriptor),
			desc_data + USB_DT_CONFIG_SIZE,
			config_descriptor->wTotalLength - USB_DT_CONFIG_SIZE);

		memcpy(desc_data + USB_DT_CONFIG_SIZE, interface_association_descriptor,
		       sizeof(interface_association_descriptor));

		dst->wTotalLength += sizeof(interface_association_descriptor);

		ksceKernelDcacheCleanRange(desc_data, dst->wTotalLength);
	}

	return ret;
}

#ifdef DEBUG
/* Writes breadcrumb changes and every EP0 request to the log 5 times a
 * second, plus a line every 5 s showing where uvc_thread is. Runs on its
 * own, so it keeps logging if uvc_thread or a USB callback hangs. */
static SceUID dbg_logger_id = -1;
static volatile int dbg_logger_run;

static int dbg_logger_thread(SceSize args, void *argp)
{
	unsigned int seen[9], ep0_seen = 0, ticks = 0;

	(void)args; (void)argp;
	memset(seen, 0, sizeof(seen));
	while (dbg_logger_run) {
		unsigned int now[9];
		unsigned int head = bc_ep0_head;
		int changed;

		now[0] = dbg_attach_n;   now[1] = bc_attach_step;
		now[2] = dbg_detach_n;   now[3] = bc_detach_step;
		now[4] = bc_abort_n;     now[5] = bc_abort_step;
		now[6] = dbg_drv_start_n; now[7] = dbg_drv_stop_n;
		now[8] = bc_ep3_done_n;
		changed = memcmp(now, seen, sizeof(now)) != 0;

		if (head - ep0_seen > BC_EP0_RING) {
			DLOG("bc: %u EP0 requests not logged\n",
			     head - ep0_seen - BC_EP0_RING);
			ep0_seen = head - BC_EP0_RING;
		}
		while (ep0_seen != head) {
			const struct bc_ep0_req *e = &bc_ep0_ring[ep0_seen % BC_EP0_RING];

			DLOG("bc: ep0 type %02X req %02X value %04X index %04X len %u\n",
			     e->type, e->req, e->value, e->index, e->length);
			ep0_seen++;
		}
		if (changed || ++ticks >= 25) {
			DLOG("bc: attach %u step %u, detach %u step %u, abort %u step %u, "
			     "drv start %u stop %u, ep3 done %u rc 0x%08X, uvc_thread at %u\n",
			     now[0], now[1], now[2], now[3], now[4], now[5],
			     now[6], now[7], now[8], bc_ep3_last_rc, bc_uvc_where);
			memcpy(seen, now, sizeof(now));
			ticks = 0;
		}
		log_flush();
		ksceKernelDelayThread(200000);
	}
	return 0;
}
#endif

void _start() __attribute__((weak, alias("module_start")));

int module_start(SceSize argc, const void *args)
{
	int ret;
	tai_module_info_t SceUdcd_modinfo;

#ifdef DEBUG
	log_reset();
#endif
	bootlog_start();
	DLOG("VitaSync debug build " __DATE__ " " __TIME__ "\n");
#ifdef DEBUG
	dbg_logger_run = 1;
	dbg_logger_id = DCALL(ksceKernelCreateThread("vitasync_log", dbg_logger_thread,
						     0x40, 0x4000, 0, 0x10000, 0));
	if (dbg_logger_id >= 0)
		ksceKernelStartThread(dbg_logger_id, 0, NULL);
#endif
	sysevent_uid = DCALL(ksceKernelRegisterSysEventHandler("vitasync_sysevent",
							       sysevent_handler, NULL));

	SceUdcd_modinfo.size = sizeof(SceUdcd_modinfo);
	DCALL(taiGetModuleInfoForKernel(KERNEL_PID, "SceUdcd", &SceUdcd_modinfo));

	udcd_regs_find(&SceUdcd_modinfo);
#ifdef USB_PROBE
	probe_install(&SceUdcd_modinfo);
#endif

	SceUdcd_sub_01E1128C_hook_uid = DCALL(taiHookFunctionOffsetForKernel(KERNEL_PID,
		&SceUdcd_sub_01E1128C_ref, SceUdcd_modinfo.modid, 0,
		0x01E1128C - 0x01E10000, 1, SceUdcd_sub_01E1128C_hook_func));

	/* VitaShell's USB transfer stops USB through this: step aside first
	 * (usb_yield). SceUdcdForDriver, ksceUdcdStopCurrentInternal. */
	udcd_stop_current_hook_uid = DCALL(taiHookFunctionExportForKernel(KERNEL_PID,
		&udcd_stop_current_ref, "SceUdcd", 0xBC05A8FB, 0x0F3595AE,
		udcd_stop_current_hook));

	/* Touch hooks are installed lazily once the PC app talks to us,
	 * and fully removed again when it goes silent (watchdog below). */
	touch_hooks_install();
	touch_hooks_wanted = 1;
	BOOT_EV("touch hooks", touch_peek_hook_uid);
	DLOG("touch hooks: 0x%08X 0x%08X 0x%08X 0x%08X 0x%08X 0x%08X 0x%08X\n",
	     touch_peek_hook_uid, touch_peek_region_hook_uid,
	     touch_read_hook_uid, touch_read_region_hook_uid,
	     touch_peek2_hook_uid, touch_read2_hook_uid,
	     touch_peek_region_ext_hook_uid);

	uvc_thread_id = DCALL(ksceKernelCreateThread("uvc_thread", uvc_thread,
					       0x3C, 0x1000, 0, 0x10000, 0));
	if (uvc_thread_id < 0) {
		goto err_return;
	}

	uvc_event_flag_id = DCALL(ksceKernelCreateEventFlag("uvc_event_flag", 0,
						      0, NULL));
	if (uvc_event_flag_id < 0) {
		goto err_destroy_thread;
	}

	ret = DCALL(ksceUdcdRegister(&uvc_udcd_driver));
	if (ret < 0) {
		goto err_delete_event_flag;
	}

	uvc_thread_run = 1;

	/* USB audio (Vita sound to the PC): optional, the rest works without. */
	ret = DCALL(audio_init(&endpoints[4]));

	/* File transfer (vitactl.py ls/push/pull): optional too. */
	ret = DCALL(files_init(&endpoints[5], &endpoints[6]));

	/* Cast (PC to Vita): optional too. */
	ret = DCALL(cast_init(&endpoints[7]));

	/* Last line before uvc_thread runs: from here on only that thread
	 * writes to the log buffer. */
	DLOG("module_start: starting uvc_thread\n");
	BOOT_EV("module_start: starting uvc_thread", 0);
	uvc_thread_run = 1;
	ret = ksceKernelStartThread(uvc_thread_id, 0, NULL);
	if (ret < 0) {
		DLOG("ksceKernelStartThread(uvc_thread) = 0x%08X\n", ret);
		goto err_unregister;
	}

	/* Optional: without it, input stops after a video stop, as before
	 * build 115. */
	uvc_watchdog_run = 1;
	uvc_watchdog_id = ksceKernelCreateThread("uvc_watchdog",
						 uvc_watchdog_thread, 0x40, 0x1000,
						 0, 0x10000, 0);
	if (uvc_watchdog_id >= 0)
		ksceKernelStartThread(uvc_watchdog_id, 0, NULL);

	return SCE_KERNEL_START_SUCCESS;

err_unregister:
	ksceUdcdUnregister(&uvc_udcd_driver);
err_delete_event_flag:
	ksceKernelDeleteEventFlag(uvc_event_flag_id);
err_destroy_thread:
	ksceKernelDeleteThread(uvc_thread_id);
err_return:
	DFLUSH(); /* may fail if ux0: isn't mounted yet */
	return SCE_KERNEL_START_FAILED;
}

int module_stop(SceSize argc, const void *args)
{
	if (sysevent_uid >= 0) {
		ksceKernelUnregisterSysEventHandler(sysevent_uid);
		sysevent_uid = -1;
	}
	bootlog_stop();
#ifdef DEBUG
	if (dbg_logger_id >= 0) {
		dbg_logger_run = 0;
		ksceKernelWaitThreadEnd(dbg_logger_id, NULL, NULL);
		ksceKernelDeleteThread(dbg_logger_id);
		dbg_logger_id = -1;
	}
#endif
	pc_control_release();
	ksceUdcdReqCancelAll(&endpoints[3]);
	uvc_thread_run = 0;
	audio_set_streaming(0);

	ksceKernelSetEventFlag(uvc_event_flag_id, 1);
	ksceKernelWaitThreadEnd(uvc_thread_id, NULL, NULL);

	audio_fini();
	files_fini();
	cast_fini();

	ksceKernelDeleteEventFlag(uvc_event_flag_id);
	ksceKernelDeleteThread(uvc_thread_id);

	/* It may release a frame (uvc_frame_req_evflag): stop it first. */
	if (uvc_watchdog_id >= 0) {
		uvc_watchdog_run = 0;
		ksceKernelWaitThreadEnd(uvc_watchdog_id, NULL, NULL);
		ksceKernelDeleteThread(uvc_watchdog_id);
		uvc_watchdog_id = -1;
	}

	uvc_frame_req_fini();

	ksceUdcdDeactivate();
	ksceUdcdStop(UVC_DRIVER_NAME, 0, NULL);
	ksceUdcdStop("USBDeviceControllerDriver", 0, NULL);
	ksceUdcdUnregister(&uvc_udcd_driver);

	if (SceUdcd_sub_01E1128C_hook_uid > 0) {
		taiHookReleaseForKernel(SceUdcd_sub_01E1128C_hook_uid,
			SceUdcd_sub_01E1128C_ref);
	}
#ifdef USB_PROBE
	probe_remove();
#endif
	if (udcd_stop_current_hook_uid > 0) {
		taiHookReleaseForKernel(udcd_stop_current_hook_uid,
			udcd_stop_current_ref);
		udcd_stop_current_hook_uid = -1;
	}

	if (touch_peek_hook_uid > 0)
		taiHookReleaseForKernel(touch_peek_hook_uid, touch_peek_ref);
	if (touch_peek_region_hook_uid > 0)
		taiHookReleaseForKernel(touch_peek_region_hook_uid, touch_peek_region_ref);
	if (touch_read_hook_uid > 0)
		taiHookReleaseForKernel(touch_read_hook_uid, touch_read_ref);
	if (touch_read_region_hook_uid > 0)
		taiHookReleaseForKernel(touch_read_region_hook_uid, touch_read_region_ref);
	if (touch_peek2_hook_uid > 0)
		taiHookReleaseForKernel(touch_peek2_hook_uid, touch_peek2_ref);
	if (touch_read2_hook_uid > 0)
		taiHookReleaseForKernel(touch_read2_hook_uid, touch_read2_ref);
	if (touch_peek_region_ext_hook_uid > 0)
		taiHookReleaseForKernel(touch_peek_region_ext_hook_uid, touch_peek_region_ext_ref);
	if (svc_peek_hook_uid > 0)
		taiHookReleaseForKernel(svc_peek_hook_uid, svc_peek_ref);
	if (svc_peek_region_hook_uid > 0)
		taiHookReleaseForKernel(svc_peek_region_hook_uid, svc_peek_region_ref);
	if (svc_read_hook_uid > 0)
		taiHookReleaseForKernel(svc_read_hook_uid, svc_read_ref);
	if (svc_read_region_hook_uid > 0)
		taiHookReleaseForKernel(svc_read_region_hook_uid, svc_read_region_ref);

	return SCE_KERNEL_STOP_SUCCESS;
}































