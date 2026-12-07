/* The Vita's controls to the PC: see input.h. */
#include <psp2/ctrl.h>
#include <psp2/kernel/threadmgr.h>
#include <psp2/touch.h>
#include <stddef.h>
#include <string.h>
#include "input.h"
#include "live.h"
#include "log.h"

#define TICK_US		(4 * 1000)
/* A press, tap or long press lasts at least this long (16 ms): the plugin
 * sends one report per call, so four reports changing together take four
 * ticks, and a shorter press could be lost. */
#define MIN_TICKS	4

static SceUID thread = -1;
static volatile int quit;
static int rear_mid_x = 960, rear_mid_y = 445;	/* from the panel's active area */

/* ---- The map ---- */

/* Two copies: the reader thread fills the one not in use, then switches. */
static struct cast_input_map maps[2];
static volatile int map_cur;

static const unsigned int src_buttons[] = {	/* enum cast_src order, up to RIGHT */
	SCE_CTRL_CROSS, SCE_CTRL_CIRCLE, SCE_CTRL_TRIANGLE, SCE_CTRL_SQUARE,
	SCE_CTRL_LTRIGGER, SCE_CTRL_RTRIGGER, SCE_CTRL_SELECT, SCE_CTRL_START,
	SCE_CTRL_UP, SCE_CTRL_DOWN, SCE_CTRL_LEFT, SCE_CTRL_RIGHT,
};

static void default_map(struct cast_input_map *m)
{
	static const struct cast_map_entry def[CAST_SRC_COUNT] = {
		[CAST_SRC_CROSS]	= {CAST_T_PAD, 0, 0, 0},	/* SOUTH */
		[CAST_SRC_CIRCLE]	= {CAST_T_PAD, 1, 0, 0},	/* EAST */
		[CAST_SRC_TRIANGLE]	= {CAST_T_PAD, 3, 0, 0},	/* NORTH */
		[CAST_SRC_SQUARE]	= {CAST_T_PAD, 4, 0, 0},	/* WEST */
		[CAST_SRC_L]		= {CAST_T_PAD, 6, 0, 0},	/* TL */
		[CAST_SRC_R]		= {CAST_T_PAD, 7, 0, 0},	/* TR */
		[CAST_SRC_SELECT]	= {CAST_T_PAD, 10, 0, 0},
		[CAST_SRC_START]	= {CAST_T_PAD, 11, 0, 0},
		[CAST_SRC_UP]		= {CAST_T_HAT, 0, 0, 0},
		[CAST_SRC_DOWN]		= {CAST_T_HAT, 2, 0, 0},
		[CAST_SRC_LEFT]		= {CAST_T_HAT, 3, 0, 0},
		[CAST_SRC_RIGHT]	= {CAST_T_HAT, 1, 0, 0},
		[CAST_SRC_REAR_UL]	= {CAST_T_PAD, 8, 0, 0},	/* TL2 */
		[CAST_SRC_REAR_UR]	= {CAST_T_PAD, 9, 0, 0},	/* TR2 */
		[CAST_SRC_REAR_LL]	= {CAST_T_PAD, 13, 0, 0},	/* THUMBL */
		[CAST_SRC_REAR_LR]	= {CAST_T_PAD, 14, 0, 0},	/* THUMBR */
		[CAST_SRC_LONGPRESS]	= {CAST_T_MOUSE, CAST_MOUSE_RIGHT, 0, 0},
		[CAST_SRC_LSTICK]	= {CAST_T_ON, 0, 0, 0},
		[CAST_SRC_RSTICK]	= {CAST_T_ON, 0, 0, 0},
		[CAST_SRC_TOUCH]	= {CAST_T_ON, 0, 0, 0},
	};

	memset(m, 0, sizeof(*m));
	m->version = CAST_MAP_VERSION;
	m->count = CAST_SRC_COUNT;
	m->longpress_ms = 500;
	m->move_threshold = 40;
	memcpy(m->entry, def, sizeof(def));
}

void input_set_map(const struct cast_input_map *in, unsigned int len)
{
	int next = !map_cur;
	struct cast_input_map *m = &maps[next];
	unsigned int i, n;

	if (len < offsetof(struct cast_input_map, entry) || in->version != CAST_MAP_VERSION) {
		log_line("input map: version %u, %u bytes: ignored", len >= 2 ? in->version : 0, len);
		return;
	}
	default_map(m);
	n = in->count;
	if (n > CAST_MAP_MAX)
		n = CAST_MAP_MAX;
	if (len < offsetof(struct cast_input_map, entry) + n * sizeof(struct cast_map_entry))
		n = (len - offsetof(struct cast_input_map, entry)) / sizeof(struct cast_map_entry);
	if (n > CAST_SRC_COUNT)
		n = CAST_SRC_COUNT;	/* sources this app doesn't know */
	for (i = 0; i < n; i++)
		m->entry[i] = in->entry[i];
	m->longpress_ms = in->longpress_ms;
	m->move_threshold = in->move_threshold ? in->move_threshold : 40;
	__sync_synchronize();
	map_cur = next;
	log_line("input map: %u entries, long press %u ms, move %u", n,
		 m->longpress_ms, m->move_threshold);
}

/* ---- Building the reports ---- */

struct build {
	uint16_t pad;
	unsigned int hat_dirs;		/* bit 0 up, 1 right, 2 down, 3 left */
	uint8_t mods, nkeys, keys[6];
	uint8_t mouse;
};

/* One active source, through its map entry. */
static void apply(struct build *b, const struct cast_map_entry *e)
{
	unsigned int i;

	switch (e->kind) {
	case CAST_T_PAD:
		if (e->code < 15)
			b->pad |= (uint16_t)(1u << e->code);
		break;
	case CAST_T_HAT:
		b->hat_dirs |= 1u << (e->code & 3);
		break;
	case CAST_T_KEY:
		b->mods |= e->mods;
		if (!e->code)
			break;
		for (i = 0; i < b->nkeys; i++)
			if (b->keys[i] == e->code)
				return;
		if (b->nkeys < 6)
			b->keys[b->nkeys++] = e->code;
		break;
	case CAST_T_MOUSE:
		b->mouse |= e->code & 7;
		break;
	default:
		break;
	}
}

static unsigned int hat(unsigned int d)
{
	int up = d & 1, right = d & 2, down = d & 4, left = d & 8;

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

/* ---- The front panel: touch, tap, long press ---- */

enum { T_IDLE, T_PENDING, T_TOUCH, T_TAP, T_LONG };

static int t_state = T_IDLE;
static SceUInt64 t_since;
static unsigned int t_ticks;
static int p0x, p0y;			/* where the finger came down */
/* Where the pointer was last put: a release keeps it. A release at 0,0
 * moved the PC's pointer to the top left corner (2026-12-07). */
static uint16_t touch_x, touch_y;
static uint16_t mouse_x = 960, mouse_y = 544;
static uint8_t mouse_was;

/* Front finger -> touchscreen tip and position, and whether the long press
 * fires. */
static void front_touch(const struct cast_input_map *m, int down, int x, int y,
			struct vsc_input *in, int *longpress)
{
	int touch_on = m->entry[CAST_SRC_TOUCH].kind == CAST_T_ON;
	int lp_on = m->longpress_ms && m->entry[CAST_SRC_LONGPRESS].kind != CAST_T_NONE;
	SceUInt64 now = now_us();
	int dx = x - p0x, dy = y - p0y;

	*longpress = 0;
	switch (t_state) {
	case T_IDLE:
		if (!down)
			break;
		p0x = x;
		p0y = y;
		t_since = now;
		t_ticks = 0;
		t_state = lp_on ? T_PENDING : T_TOUCH;
		break;
	case T_PENDING:
		if (!down) {
			t_state = T_TAP;	/* a quick tap: a click where it came down */
			t_ticks = 0;
		} else if (dx * dx + dy * dy > m->move_threshold * m->move_threshold) {
			t_state = T_TOUCH;	/* a drag: starts where it came down */
			x = p0x;
			y = p0y;
		} else if (now - t_since >= (SceUInt64)m->longpress_ms * 1000) {
			t_state = T_LONG;
			t_ticks = 0;
		}
		break;
	case T_TOUCH:
		if (!down)
			t_state = T_IDLE;
		break;
	case T_TAP:
		if (++t_ticks >= MIN_TICKS)
			t_state = down ? T_PENDING : T_IDLE;
		if (t_state == T_PENDING) {
			p0x = x;
			p0y = y;
			t_since = now;
		}
		break;
	case T_LONG:
		t_ticks++;
		if (!down && t_ticks >= MIN_TICKS)
			t_state = T_IDLE;
		break;
	}

	if (t_state == T_TOUCH && touch_on) {
		in->touch.tip = 1;
		touch_x = (uint16_t)x;
		touch_y = (uint16_t)y;
	} else if (t_state == T_TAP && touch_on) {
		in->touch.tip = 1;
		touch_x = (uint16_t)p0x;
		touch_y = (uint16_t)p0y;
	} else if (t_state == T_LONG) {
		*longpress = 1;
	}
	in->touch.x = touch_x;
	in->touch.y = touch_y;
}

/* Ticks left of each button or rear corner's (CROSS .. REAR_LR) shortest
 * press, counted from when it went down. */
static uint8_t hold[CAST_SRC_LONGPRESS];
static uint32_t prev_on;

static void press_sources(struct build *b, const struct cast_input_map *m, uint32_t on)
{
	unsigned int i;

	for (i = 0; i < CAST_SRC_LONGPRESS; i++) {
		uint32_t bit = 1u << i;

		if ((on & bit) && !(prev_on & bit))
			hold[i] = MIN_TICKS;
		if ((on & bit) || hold[i])
			apply(b, &m->entry[i]);
		if (hold[i])
			hold[i]--;
	}
	prev_on = on;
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
	in->mouse.id = CAST_HID_MOUSE_ID;
	in->mouse.x = mouse_x;
	in->mouse.y = mouse_y;
	in->keyboard.id = CAST_HID_KEYBOARD_ID;
}

static void read_controls(struct vsc_input *in)
{
	const struct cast_input_map *m = &maps[map_cur];
	struct build b;
	SceCtrlData pad;
	SceTouchData front, rear;
	unsigned int i;
	uint32_t on = 0;
	int longpress;

	neutral(in);
	memset(&b, 0, sizeof(b));
	memset(&pad, 0, sizeof(pad));
	if (sceCtrlPeekBufferPositive(0, &pad, 1) >= 0) {
		for (i = 0; i < sizeof(src_buttons) / sizeof(src_buttons[0]); i++)
			if (pad.buttons & src_buttons[i])
				on |= 1u << i;
		if (m->entry[CAST_SRC_LSTICK].kind == CAST_T_ON) {
			in->pad.lx = pad.lx;
			in->pad.ly = pad.ly;
		}
		if (m->entry[CAST_SRC_RSTICK].kind == CAST_T_ON) {
			in->pad.rx = pad.rx;
			in->pad.ry = pad.ry;
		}
	}
	memset(&rear, 0, sizeof(rear));
	if (sceTouchPeek(SCE_TOUCH_PORT_BACK, &rear, 1) >= 0) {
		unsigned int corners = 0;

		for (i = 0; i < rear.reportNum && i < SCE_TOUCH_MAX_REPORT; i++) {
			int x = rear.report[i].x, y = rear.report[i].y;

			corners |= 1u << ((y < rear_mid_y ? 0 : 2) + (x < rear_mid_x ? 0 : 1));
		}
		on |= corners << CAST_SRC_REAR_UL;	/* UL, UR, LL, LR */
	}
	press_sources(&b, m, on);
	memset(&front, 0, sizeof(front));
	if (sceTouchPeek(SCE_TOUCH_PORT_FRONT, &front, 1) < 0)
		front.reportNum = 0;
	front_touch(m, front.reportNum > 0, front.report[0].x, front.report[0].y, in, &longpress);
	if (longpress) {
		apply(&b, &m->entry[CAST_SRC_LONGPRESS]);
		if (b.mouse && !mouse_was) {
			mouse_x = (uint16_t)p0x;	/* the long press clicks where it is */
			mouse_y = (uint16_t)p0y;
		}
	} else if (b.mouse && !mouse_was) {
		mouse_x = touch_x;	/* a button mapped to the mouse: where the */
		mouse_y = touch_y;	/* last touch left the pointer */
		if (!mouse_x && !mouse_y) {
			mouse_x = 960;	/* no touch yet: the middle, not the corner */
			mouse_y = 544;
		}
	}
	mouse_was = b.mouse;

	in->pad.buttons = b.pad;
	in->pad.hat = hat(b.hat_dirs);
	in->keyboard.mods = b.mods;
	memcpy(in->keyboard.keys, b.keys, sizeof(b.keys));
	in->mouse.buttons = b.mouse;
	in->mouse.x = mouse_x;
	in->mouse.y = mouse_y;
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
			t_state = T_IDLE;
			mouse_was = 0;
			memset(hold, 0, sizeof(hold));
			prev_on = 0;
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

	default_map(&maps[0]);
	map_cur = 0;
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
