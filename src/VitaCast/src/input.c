/* The Vita's controls to the PC: see input.h. */
#include <psp2/ctrl.h>
#include <psp2/kernel/threadmgr.h>
#include <psp2/touch.h>
#include <string.h>
#include "input.h"
#include "live.h"
#include "log.h"

#define TICK_US		(4 * 1000)

static SceUID thread = -1;
static volatile int quit;
static int rear_mid_x = 960, rear_mid_y = 445;	/* from the panel's active area */
/* Where the front finger was last: a release keeps it. A release at 0,0
 * moved the PC's pointer to the top left corner (2026-12-07). */
static uint16_t touch_x, touch_y;

static const struct {
	unsigned int vita, pad;
} button_map[] = {
	{SCE_CTRL_CROSS,	CAST_PAD_SOUTH},
	{SCE_CTRL_CIRCLE,	CAST_PAD_EAST},
	{SCE_CTRL_TRIANGLE,	CAST_PAD_NORTH},
	{SCE_CTRL_SQUARE,	CAST_PAD_WEST},
	{SCE_CTRL_LTRIGGER,	CAST_PAD_TL},
	{SCE_CTRL_RTRIGGER,	CAST_PAD_TR},
	{SCE_CTRL_SELECT,	CAST_PAD_SELECT},
	{SCE_CTRL_START,	CAST_PAD_START},
};

static unsigned int hat(unsigned int b)
{
	int up = !!(b & SCE_CTRL_UP), down = !!(b & SCE_CTRL_DOWN);
	int left = !!(b & SCE_CTRL_LEFT), right = !!(b & SCE_CTRL_RIGHT);

	if (up && down)
		up = down = 0;
	if (left && right)
		left = right = 0;
	if (up)
		return right ? 1 : left ? 7 : 0;
	if (down)
		return right ? 3 : left ? 5 : 4;
	if (right)
		return 2;
	if (left)
		return 6;
	return CAST_HAT_NONE;
}

static void neutral(struct vsc_input *in)
{
	memset(in, 0, sizeof(*in));
	in->pad.id = CAST_HID_GAMEPAD_ID;
	in->pad.hat = CAST_HAT_NONE;
	in->pad.lx = in->pad.ly = in->pad.rx = in->pad.ry = 128;
	in->touch.id = CAST_HID_TOUCH_ID;
	in->touch.x = touch_x;
	in->touch.y = touch_y;
}

static void read_controls(struct vsc_input *in)
{
	SceCtrlData pad;
	SceTouchData front, rear;
	unsigned int i;
	uint16_t buttons = 0;

	neutral(in);
	memset(&pad, 0, sizeof(pad));
	if (sceCtrlPeekBufferPositive(0, &pad, 1) >= 0) {
		for (i = 0; i < sizeof(button_map) / sizeof(button_map[0]); i++)
			if (pad.buttons & button_map[i].vita)
				buttons |= button_map[i].pad;
		in->pad.hat = hat(pad.buttons);
		in->pad.lx = pad.lx;
		in->pad.ly = pad.ly;
		in->pad.rx = pad.rx;
		in->pad.ry = pad.ry;
	}
	memset(&rear, 0, sizeof(rear));
	if (sceTouchPeek(SCE_TOUCH_PORT_BACK, &rear, 1) >= 0)
		for (i = 0; i < rear.reportNum && i < SCE_TOUCH_MAX_REPORT; i++) {
			int x = rear.report[i].x, y = rear.report[i].y;

			if (y < rear_mid_y)
				buttons |= x < rear_mid_x ? CAST_PAD_TL2 : CAST_PAD_TR2;
			else
				buttons |= x < rear_mid_x ? CAST_PAD_THUMBL : CAST_PAD_THUMBR;
		}
	in->pad.buttons = buttons;
	memset(&front, 0, sizeof(front));
	if (sceTouchPeek(SCE_TOUCH_PORT_FRONT, &front, 1) >= 0 && front.reportNum > 0) {
		in->touch.tip = 1;
		in->touch.x = touch_x = (uint16_t)front.report[0].x;
		in->touch.y = touch_y = (uint16_t)front.report[0].y;
	}
}

static int input_thread(SceSize args, void *argp)
{
	struct vsc_input in;
	int sending = 0;

	(void)args;
	(void)argp;
	while (!quit) {
		if (live_streaming()) {
			read_controls(&in);
			vsc_input(&in);		/* the plugin sends what changed */
			sending = 1;
		} else if (sending) {
			neutral(&in);
			vsc_input(&in);
			sending = 0;
		}
		sceKernelDelayThread(TICK_US);
	}
	neutral(&in);
	vsc_input(&in);
	return sceKernelExitDeleteThread(0);
}

int input_start(void)
{
	SceTouchPanelInfo info;

	sceCtrlSetSamplingMode(SCE_CTRL_MODE_ANALOG_WIDE);
	sceTouchSetSamplingState(SCE_TOUCH_PORT_FRONT, SCE_TOUCH_SAMPLING_STATE_START);
	sceTouchSetSamplingState(SCE_TOUCH_PORT_BACK, SCE_TOUCH_SAMPLING_STATE_START);
	memset(&info, 0, sizeof(info));
	if (sceTouchGetPanelInfo(SCE_TOUCH_PORT_BACK, &info) >= 0 && info.maxAaX > info.minAaX) {
		rear_mid_x = (info.minAaX + info.maxAaX) / 2;
		rear_mid_y = (info.minAaY + info.maxAaY) / 2;
	}
	log_line("input: rear touch split at x %d, y %d", rear_mid_x, rear_mid_y);
	quit = 0;
	/* Between the reader (70) and the decoder (80). */
	thread = sceKernelCreateThread("vsc_input", input_thread, 75, 0x2000, 0, 0, NULL);
	if (thread < 0)
		return thread;
	return sceKernelStartThread(thread, 0, NULL);
}

void input_stop(void)
{
	if (thread < 0)
		return;
	quit = 1;
	sceKernelWaitThreadEnd(thread, NULL, NULL);
	thread = -1;
}
