/* The Vita's controls to the PC: see input.h. */
#include <psp2/appmgr.h>
#include <psp2/ctrl.h>
#include <psp2/kernel/threadmgr.h>
#include <psp2/motion.h>
#include <psp2/shellutil.h>
#include <psp2/touch.h>
#include <stddef.h>
#include <stdio.h>
#include <string.h>
#include "input.h"
#include "kbd.h"
#include "link.h"
#include "live.h"
#include "log.h"
#include "menu.h"
#include "timing.h"
#include "zones.h"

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
		[CAST_SRC_PS]		= {CAST_T_PAD, 12, 0, 0},	/* MODE */
		[CAST_SRC_GYRO]		= {CAST_T_NONE, 0, 0, 0},
		[CAST_SRC_TOUCHPAD]	= {CAST_T_NONE, 0, 0, 0},
		[CAST_SRC_FRONT_UL]	= {CAST_T_NONE, 0, 0, 0},
		[CAST_SRC_FRONT_UR]	= {CAST_T_NONE, 0, 0, 0},
		[CAST_SRC_FRONT_LL]	= {CAST_T_NONE, 0, 0, 0},
		[CAST_SRC_FRONT_LR]	= {CAST_T_NONE, 0, 0, 0},
	};

	memset(m, 0, sizeof(*m));
	m->version = CAST_MAP_VERSION;
	m->count = CAST_SRC_COUNT;
	m->longpress_ms = 500;
	m->move_threshold = 40;
	memcpy(m->entry, def, sizeof(def));
}

static volatile unsigned int map_gen;	/* counts the maps that came */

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
	map_gen++;
	log_line("input map: %u entries, long press %u ms, move %u", n,
		 m->longpress_ms, m->move_threshold);
}

void input_paint_zones(uint32_t *fb, int pitch)
{
	unsigned int gen = map_gen;		/* before map_cur: set after it */
	int resizing = menu_on_size();

	if (menu_is_open() && !resizing)
		return;				/* they show once it closes */
	__sync_synchronize();
	zones_paint(fb, pitch, &maps[map_cur], gen, now_us(), resizing);
}

/* ---- The PS button ---- */

/* The app can't read PS (in user mode its bit means "intercepted"): the
 * plugin reports it in vsc_input's return value (build 168+). While a
 * stream plays, the shell is kept from taking it (no LiveArea, no quick
 * menu), so it only reaches the PC. START + SELECT opens the app's own
 * menu (menu.h), and the lock goes when the stream stops. The shell drops
 * it when the app goes to the background: back during a stream, the app
 * locks PS again (before, each PS then opened LiveArea, 2026-12-15). With
 * an older plugin PS stays the Vita's. */
#define PS_LOCK		(SCE_SHELL_UTIL_LOCK_TYPE_PS_BTN_2 | SCE_SHELL_UTIL_LOCK_TYPE_QUICK_MENU)

static int ps_known;		/* the plugin reports PS */
static int wheel_fine;		/* the PC takes the wheel in 1/120 notch */
static volatile int ps_down;
static int ps_lock_state;	/* 0 free, 1 locked, -1 the lock failed */

/* Hands the reports to the plugin and notes what it says of PS. */
static void send_input(const struct vsc_input *in)
{
	int ret = link_input(in);

	if (ret >= 0 && (ret & VSC_IN_PS_KNOWN))
		ps_known = 1;
	ps_down = ret >= 0 && (ret & VSC_IN_PS);
	wheel_fine = ret >= 0 && (ret & VSC_IN_WHEEL_FINE);
}

/* Locks PS from the shell (want = 1) or frees it. A lock that failed isn't
 * tried again until the stream stops. */
static void ps_lock(int want)
{
	int ret;

	if (want ? ps_lock_state != 0 : ps_lock_state == 0)
		return;
	if (!want && ps_lock_state < 0) {
		ps_lock_state = 0;
		return;
	}
	ret = want ? sceShellUtilLock(PS_LOCK) : sceShellUtilUnlock(PS_LOCK);
	log_line("PS button %s (0x%08X)", want ? "locked: it goes to the PC" :
		 "unlocked: the Vita's again", ret);
	ps_lock_state = !want ? 0 : ret < 0 ? -1 : 1;
}

/* Back from the background (or the Vita from sleep): the lock is taken
 * again at the next tick of a stream. Unlocked first, in case the shell
 * kept it, so that it isn't held twice. A lock that failed is tried again. */
static void ps_lock_check_resume(void)
{
	SceAppMgrSystemEvent ev;
	int ret = 0;

	memset(&ev, 0, sizeof(ev));
	if (sceAppMgrReceiveSystemEvent(&ev) < 0 ||
	    ev.systemEvent != SCE_APPMGR_SYSTEMEVENT_ON_RESUME)
		return;
	if (ps_lock_state > 0)
		ret = sceShellUtilUnlock(PS_LOCK);
	log_line("back from the background: PS lock was %s (unlock 0x%08X)",
		 ps_lock_state > 0 ? "on" : ps_lock_state < 0 ? "failed" : "off", ret);
	ps_lock_state = 0;
}

/* ---- The PC's keyboard layout: which key types each character ---- */

struct keymap {
	unsigned int count;
	struct cast_keymap_entry entry[CAST_KEYMAP_MAX];
};

static struct keymap keymaps[2];	/* as the map: filled, then switched */
static volatile int keymap_cur = -1;	/* -1: none came */

void input_set_keymap(const struct cast_keymap *in, unsigned int len)
{
	int next = keymap_cur == 0 ? 1 : 0;
	struct keymap *k = &keymaps[next];
	unsigned int n;

	if (len < sizeof(*in) || in->version != CAST_KEYMAP_VERSION) {
		log_line("keymap: version %u, %u bytes: ignored", len >= 2 ? in->version : 0, len);
		return;
	}
	n = in->count;
	if (n > CAST_KEYMAP_MAX)
		n = CAST_KEYMAP_MAX;
	if (len < sizeof(*in) + n * sizeof(in->entry[0]))
		n = (len - sizeof(*in)) / sizeof(in->entry[0]);
	memcpy(k->entry, in->entry, n * sizeof(in->entry[0]));
	k->count = n;
	__sync_synchronize();
	keymap_cur = next;
	log_line("keymap: %u characters", n);
}

static const struct cast_keymap_entry *keymap_find(uint16_t ch)
{
	int cur = keymap_cur;
	const struct keymap *k;
	unsigned int i;

	if (cur < 0)
		return NULL;
	k = &keymaps[cur];
	for (i = 0; i < k->count; i++)
		if (k->entry[i].ch == ch)
			return &k->entry[i];
	return NULL;
}

/* ---- Typing the keyboard's text ---- */

#define TYPE_MAX	512

static uint16_t type_buf[TYPE_MAX];
static volatile unsigned int type_len;	/* characters to type; 0: none */
static unsigned int type_pos, type_step, type_ticks, type_skipped;
static uint16_t type_skipped_ch[8];

void input_type_text(const uint16_t *text, unsigned int len)
{
	if (type_len) {
		log_line("keyboard: still typing, text ignored");
		return;
	}
	if (keymap_cur < 0) {
		log_line("keyboard: no keymap from the PC (vitactl.py too old?): "
			 "nothing typed");
		return;
	}
	if (len > TYPE_MAX)
		len = TYPE_MAX;
	memcpy(type_buf, text, len * sizeof(text[0]));
	type_pos = type_step = type_ticks = type_skipped = 0;
	__sync_synchronize();
	type_len = len;
}

/* One tick of typing: the keyboard report for now. Each character: its dead
 * key pressed then released, if it has one, then its key pressed then
 * released, each MIN_TICKS long (the release lets a repeated letter type
 * twice). Characters the PC's layout doesn't have are skipped. */
static void type_tick(struct vsc_input *in)
{
	const struct cast_keymap_entry *e = NULL;

	while (type_pos < type_len) {
		e = keymap_find(type_buf[type_pos]);
		if (e && e->usage)
			break;
		if (type_skipped < sizeof(type_skipped_ch) / sizeof(type_skipped_ch[0]))
			type_skipped_ch[type_skipped] = type_buf[type_pos];
		type_skipped++;
		type_pos++;
		type_step = 0;
		e = NULL;
	}
	if (!e) {
		char list[8 * 7 + 1] = "";
		unsigned int i, n = type_skipped < 8 ? type_skipped : 8;

		for (i = 0; i < n; i++)
			snprintf(list + i * 7, sizeof(list) - i * 7, " U+%04X", type_skipped_ch[i]);
		log_line("keyboard: typed %u characters, %u skipped (not on the PC's layout)%s",
			 type_len - type_skipped, type_skipped, list);
		type_len = 0;
		return;
	}
	if (type_step == 0 && !e->dead_usage)
		type_step = 2;
	switch (type_step) {
	case 0:
		in->keyboard.mods = e->dead_mods;
		in->keyboard.keys[0] = e->dead_usage;
		break;
	case 2:
		in->keyboard.mods = e->mods;
		in->keyboard.keys[0] = e->usage;
		break;
	default:
		break;		/* 1, 3: all released */
	}
	if (++type_ticks >= MIN_TICKS) {
		type_ticks = 0;
		if (++type_step > 3) {
			type_step = 0;
			type_pos++;
		}
	}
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
		if (e->code < 16)	/* 15: the DS4 touchpad's click */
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
static int longpress_was;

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

/* The controls that are down or up: buttons, rear corners, PS, front zones. */
static int is_button(unsigned int src)
{
	return src < CAST_SRC_LONGPRESS || src == CAST_SRC_PS ||
	       (src >= CAST_SRC_FRONT_UL && src <= CAST_SRC_FRONT_LR);
}

/* Ticks left of each one's shortest press, counted from when it went down. */
static uint8_t hold[CAST_SRC_COUNT];
static uint32_t prev_on;

/* Sources mapped to GYRO_HOLD and GYRO_PAUSE, from press_sources: whether
 * there is one, and whether one is down. */
static int gyro_has_hold, gyro_hold_down, gyro_pause_down;

static void press_sources(struct build *b, const struct cast_input_map *m, uint32_t on)
{
	unsigned int i;

	gyro_has_hold = gyro_hold_down = gyro_pause_down = 0;
	for (i = 0; i < CAST_SRC_COUNT; i++) {
		uint32_t bit = 1u << i;

		if (!is_button(i))
			continue;	/* the long press, sticks and touch: elsewhere */

		if (m->entry[i].kind == CAST_T_GYRO_HOLD) {
			gyro_has_hold = 1;
			gyro_hold_down |= !!(on & bit);
		} else if (m->entry[i].kind == CAST_T_GYRO_PAUSE) {
			gyro_pause_down |= !!(on & bit);
		}

		if ((on & bit) && !(prev_on & bit)) {
			hold[i] = MIN_TICKS;
			if (m->entry[i].kind == CAST_T_KEYBOARD)
				kbd_request_open(m->entry[i].code == CAST_KEYBOARD_LINES);
		}
		if ((on & bit) || hold[i])
			apply(b, &m->entry[i]);
		if (hold[i])
			hold[i]--;
	}
	prev_on = on;
}

/* ---- START + SELECT: the app's menu ---- */

#define COMBO		(1u << CAST_SRC_START | 1u << CAST_SRC_SELECT)
#define COMBO_HOLD_US	(1000 * 1000)
#define COMBO_TICKS	12	/* about 50 ms: a game reads the pad once a frame */

static SceUInt64 combo_since;	/* both went down; 0: they aren't */
static int combo_replay;	/* ticks left of the press sent afterwards */

/* Held for 1 s, the two open the menu. Meanwhile the PC gets neither: the
 * desktop profile would keep Alt+Tab down and change windows. Let go
 * sooner, they weren't for the menu: both go to the PC then, as a short
 * press. (The one that went down first was already sent, until the other
 * joined it.) on: the controls down, changed to what the PC gets. */
static void combo_tick(uint32_t *on)
{
	SceUInt64 now = now_us();

	if (combo_replay) {
		combo_replay--;
		*on |= COMBO;
	} else if ((*on & COMBO) == COMBO) {
		if (!combo_since)
			combo_since = now;
		if (now - combo_since >= COMBO_HOLD_US) {
			combo_since = 0;
			menu_open();
		}
		*on &= ~COMBO;
	} else if (combo_since) {
		combo_since = 0;
		combo_replay = COMBO_TICKS - 1;
		*on |= COMBO;
	}
}

/* ---- Sticks as the pointer or the wheel (relative mouse) ---- */

#define STICK_DEAD	14	/* of 128: a stick at rest reads a few off centre */

/* Movement not sent yet: the pointer in 1/256 pixel, the wheels (vertical,
 * horizontal) in 1/256 of WHEEL_UNIT. */
#define WHEEL_UNIT	120	/* per notch: the unit of wheel_fine */
static int rel_fx, rel_fy, rel_fw, rel_fp;
static int scroll_dir;		/* the wheel's direction last tick: -1, 0, 1 */
static int pan_dir;		/* the same, horizontal */

/* How far a stick axis is pushed past its dead zone, -1 to 1. */
static float stick_amount(unsigned char v)
{
	int d = (int)v - 128;
	float t;

	if (d > -STICK_DEAD && d < STICK_DEAD)
		return 0;
	t = (float)((d < 0 ? -d : d) - STICK_DEAD) / (127 - STICK_DEAD);
	if (t > 1)
		t = 1;
	return d < 0 ? -t : t;
}

/* The pointer's curve: part straight, part squared, so a half push already
 * moves (about 30 % of full speed) and small pushes stay fine. */
static float pointer_curve(float t)
{
	float a = t < 0 ? -t : t;

	return t * (0.35f + 0.65f * a);
}

/* One wheel: a the push (-1 to 1), *f its sum, *last_dir its direction
 * last tick. In whole notches (a PC without the resolution multiplier, or
 * an older plugin), the first notch comes as soon as the stick leaves the
 * centre, then they repeat at the stick's rate; in 1/120 notch the wheel
 * moves at once anyway. */
static void wheel(float a, int speed, int *f, int *last_dir)
{
	float per_tick = (float)TICK_US / 1000000;
	int dir = a > 0 ? 1 : a < 0 ? -1 : 0;

	if (dir != *last_dir) {
		*f = wheel_fine ? 0 : dir * WHEEL_UNIT * 256;
		*last_dir = dir;
	}
	*f += (int)(a * speed * 0.75f * WHEEL_UNIT * per_tick * 256);
}

/* code: speed 1-100. Full tilt moves the pointer code x 50 pixels a
 * second (default 20: 1000), or turns the wheel code x 3/4 notches a
 * second (default 15), in proportion to the push. Up and down turn the
 * wheel, left and right the horizontal one: only the axis pushed further,
 * unless the other is pushed at least half as far, so scrolling a page
 * doesn't drift sideways. 2026-12-07: with a squared curve and a dead
 * zone of 24, half a push did almost nothing. */
static void stick(const struct cast_map_entry *e, unsigned char x, unsigned char y)
{
	float per_tick = (float)TICK_US / 1000000;

	if (e->kind == CAST_T_POINTER) {
		rel_fx += (int)(pointer_curve(stick_amount(x)) * e->code * 50 * per_tick * 256);
		rel_fy += (int)(pointer_curve(stick_amount(y)) * e->code * 50 * per_tick * 256);
	} else if (e->kind == CAST_T_SCROLL) {
		/* Up on the stick (y < 128) scrolls up: a positive wheel;
		 * right scrolls right: a positive horizontal wheel. */
		float v = -stick_amount(y), h = stick_amount(x);
		float av = v < 0 ? -v : v, ah = h < 0 ? -h : h;

		if (ah < av / 2)
			h = 0;
		else if (av < ah / 2)
			v = 0;
		wheel(v, e->code, &rel_fw, &scroll_dir);
		wheel(h, e->code, &rel_fp, &pan_dir);
	}
}

/* Whole units out of a sum in 1/256 (of n units at a time), at most max
 * of them; the fractions stay. */
static int take_n(int *f, int n, int max)
{
	int whole = *f / (256 * n);

	if (whole > max)
		whole = max;
	if (whole < -max)
		whole = -max;
	*f -= whole * 256 * n;
	return whole;
}

/* Whole pixels out of the sums; the fractions stay. */
static int8_t take(int *f)
{
	return (int8_t)take_n(f, 1, 127);
}

/* The wheels' movement since the last call: in 1/120 notch when the PC
 * takes that (wheel_fine, pan_fine), else in whole notches (rel.wheel,
 * which an older plugin reads; the horizontal wheel as whole notches in
 * pan_fine, which only a plugin of protocol 7 reads). */
static void take_wheels(struct vsc_input *in)
{
	if (wheel_fine) {
		in->wheel_fine = (int16_t)take_n(&rel_fw, 1, 32767);
		in->pan_fine = (int16_t)take_n(&rel_fp, 1, 32767);
	} else {
		in->rel.wheel = (int8_t)take_n(&rel_fw, WHEEL_UNIT, 127);
		in->pan_fine = (int16_t)(take_n(&rel_fp, WHEEL_UNIT, 127) * WHEEL_UNIT);
	}
}

/* ---- The gyroscope as the pointer (relative mouse) ---- */

/* sceMotionGetState's angular velocity, in degrees per second per unit
 * (radians: checked on the Vita by turning it a known angle, see the
 * "gyro: turned" log line). */
#define GYRO_DEG_PER_UNIT	57.29578f
#define GYRO_DEAD_DPS		1.0f	/* slower than this: the hand's tremor */
#define GYRO_MAX_DT_US		(50 * 1000)	/* a longer gap (the keyboard): skipped */
#define GYRO_LOG_US		(10 * 1000 * 1000)

static int motion_ok;		/* sampling started */
static SceUInt64 gyro_last_us;	/* the last call */
static int gyro_was_active;
static float gyro_turned[3];	/* while active: the angle turned, in units */
static SceUInt64 gyro_since_us;

static float gyro_dead(float dps)
{
	return dps > -GYRO_DEAD_DPS && dps < GYRO_DEAD_DPS ? 0 : dps;
}

/* Logs the angle turned since the gyro became active, then starts again:
 * when it stops, and every GYRO_LOG_US while it runs. */
static void gyro_log(SceUInt64 now)
{
	log_line("gyro: turned x %.2f, y %.2f, z %.2f (units) in %.1f s",
		 gyro_turned[0], gyro_turned[1], gyro_turned[2],
		 (now - gyro_since_us) / 1e6);
	memset(gyro_turned, 0, sizeof(gyro_turned));
	gyro_since_us = now;
}

/* e: the GYRO entry; code: speed 1-100 across, in pixels per degree
 * turned; mods: up and down (0: the same as code).
 * Held in landscape (the Vita's axes: x to the right, y to the top of the
 * screen, z out of it), turning right (about y) moves the pointer right,
 * and tilting the top towards you (about x) moves it up, as a camera on
 * the back of the Vita would turn. */
static void gyro(const struct cast_map_entry *e)
{
	SceUInt64 now = now_us();
	SceUInt64 dt_us = gyro_last_us ? now - gyro_last_us : 0;
	int active = motion_ok && e->kind == CAST_T_POINTER &&
		     (!gyro_has_hold || gyro_hold_down) && !gyro_pause_down;
	SceMotionState st;
	float dt, wx, wy;
	int speed_y = e->mods ? e->mods : e->code;

	gyro_last_us = now;
	if (!active) {
		if (gyro_was_active)
			gyro_log(now);
		gyro_was_active = 0;
		return;
	}
	if (!gyro_was_active) {
		memset(gyro_turned, 0, sizeof(gyro_turned));
		gyro_since_us = now;
		gyro_was_active = 1;
		return;			/* dt starts here */
	}
	if (dt_us > GYRO_MAX_DT_US || sceMotionGetState(&st) < 0)
		return;
	dt = dt_us / 1e6f;
	gyro_turned[0] += st.angularVelocity.x * dt;
	gyro_turned[1] += st.angularVelocity.y * dt;
	gyro_turned[2] += st.angularVelocity.z * dt;
	wx = gyro_dead(st.angularVelocity.x * GYRO_DEG_PER_UNIT);
	wy = gyro_dead(st.angularVelocity.y * GYRO_DEG_PER_UNIT);
	/* Turning right is negative about y; the top towards you, positive
	 * about x; the pointer's y grows downwards. */
	rel_fx += (int)(-wy * dt * e->code * 256);
	rel_fy += (int)(-wx * dt * speed_y * 256);
	if (now - gyro_since_us >= GYRO_LOG_US)
		gyro_log(now);
}

/* ---- The gyroscope as itself, for the PC's virtual DualShock 4 ---- */

#define MOTION_GYRO_PER_DPS	16	/* struct cast_hid_motion's units */
#define MOTION_ACCEL_PER_G	8192

static unsigned int motion_gen = ~0u;	/* the map motion_off is about */
static int motion_off;		/* the plugin refused vsc_motion (older than protocol 8) */
static int motion_logged;
static int motion_deadband = 1;	/* as input_start sets it */
static SceULong64 motion_last_ts;	/* the last sample sent */

/* The system's dead band zeroes slow turns: right for the mouse (a Vita
 * at rest doesn't creep), wrong for a gamepad's gyro, whose games and
 * Steam have their own dead zone and need the slow turns to aim finely
 * (2026-12-11: about half the samples of a held Vita read 0). */
static void motion_set_deadband(int on)
{
	if (!motion_ok || on == motion_deadband)
		return;
	log_line("input: motion dead band %s (0x%08X)", on ? "on" : "off",
		 sceMotionSetDeadband(on));
	motion_deadband = on;
}

static int16_t motion_s16(float v)
{
	return (int16_t)(v > 32767 ? 32767 : v < -32767 ? -32767 : v);
}

/* GYRO = ON: the motion goes to the plugin every tick, before vsc_input
 * (which sends it). Held by GYRO_HOLD or GYRO_PAUSE, the gyro reads 0 and
 * the acceleration still goes. */
static void gyro_motion(int active)
{
	struct cast_hid_motion m;
	SceMotionState st;
	int ret;

	if (motion_gen != map_gen) {	/* a new map: try again */
		motion_gen = map_gen;
		motion_off = 0;
		motion_logged = 0;
	}
	if (!motion_ok || motion_off || !vsc_present(vsc_motion) ||
	    sceMotionGetState(&st) < 0)
		return;
	/* A new sample comes every 8 ms, two ticks: each is sent once. */
	if (st.hostTimestamp == motion_last_ts)
		return;
	motion_last_ts = st.hostTimestamp;
	memset(&m, 0, sizeof(m));
	m.id = CAST_HID_MOTION_ID;
	m.timestamp_us = (uint32_t)st.hostTimestamp;
	if (active) {
		m.gyro[0] = motion_s16(st.angularVelocity.x * GYRO_DEG_PER_UNIT * MOTION_GYRO_PER_DPS);
		m.gyro[1] = motion_s16(st.angularVelocity.y * GYRO_DEG_PER_UNIT * MOTION_GYRO_PER_DPS);
		m.gyro[2] = motion_s16(st.angularVelocity.z * GYRO_DEG_PER_UNIT * MOTION_GYRO_PER_DPS);
	}
	/* sceMotion gives gravity's direction (lying screen up: z -1); a
	 * gamepad gives the force holding it up (z +1, SDL's convention). */
	m.accel[0] = motion_s16(-st.acceleration.x * MOTION_ACCEL_PER_G);
	m.accel[1] = motion_s16(-st.acceleration.y * MOTION_ACCEL_PER_G);
	m.accel[2] = motion_s16(-st.acceleration.z * MOTION_ACCEL_PER_G);
	ret = link_motion(&m);
	if (!motion_logged) {
		log_line("input: motion to the PC 0x%08X (gyro %d %d %d, accel %d %d %d)",
			 ret, m.gyro[0], m.gyro[1], m.gyro[2], m.accel[0], m.accel[1], m.accel[2]);
		motion_logged = 1;
	}
	if (ret < 0)
		motion_off = 1;
}

/* ---- A panel as the virtual DualShock 4's touchpad ---- */

/* The panels' active areas (sceTouchGetPanelInfo), scaled to the DS4's
 * touchpad; the defaults are a Vita 1000's. */
static int front_area[4] = {0, 1919, 0, 1087};	/* min x, max x, min y, max y */
static int rear_area[4] = {0, 1919, 108, 889};
static unsigned int tp_gen = ~0u;	/* the map tp_off is about */
static int tp_off;		/* the plugin refused vsc_touchpad */
static int tp_logged;
static int tp_down;		/* the PC was last given fingers */

/* The panel that feeds the touchpad, CAST_TOUCHPAD_FRONT or _REAR, or -1:
 * TOUCHPAD on, GYRO = PAD (the DS4's switch), and a plugin that takes it
 * (protocol 10). Otherwise the panel keeps its usual role. */
static int touchpad_panel(const struct cast_input_map *m)
{
	if (tp_gen != map_gen) {	/* a new map: try again */
		tp_gen = map_gen;
		tp_off = 0;
		tp_logged = 0;
	}
	if (m->entry[CAST_SRC_GYRO].kind != CAST_T_ON ||
	    m->entry[CAST_SRC_TOUCHPAD].kind != CAST_T_ON ||
	    tp_off || !vsc_present(vsc_touchpad))
		return -1;
	return m->entry[CAST_SRC_TOUCHPAD].code == CAST_TOUCHPAD_REAR ?
	       CAST_TOUCHPAD_REAR : CAST_TOUCHPAD_FRONT;
}

static uint16_t tp_scale(int v, int lo, int hi, int size)
{
	if (hi <= lo)
		return 0;
	v = v < lo ? lo : v > hi ? hi : v;
	return (uint16_t)((v - lo) * (size - 1) / (hi - lo));
}

/* The fingers of d (NULL: none) to the plugin, every tick while the panel
 * is the touchpad: the plugin sends only changes, and a PC that got
 * "lifted" while the app was away gets the fingers again. */
static void touchpad_send(const SceTouchData *d, int panel)
{
	const int *a = panel == CAST_TOUCHPAD_REAR ? rear_area : front_area;
	struct cast_hid_touchpad t;
	unsigned int i;
	int ret;

	memset(&t, 0, sizeof(t));
	t.id = CAST_HID_TOUCHPAD_ID;
	for (i = 0; d && i < d->reportNum && i < SCE_TOUCH_MAX_REPORT &&
		    t.count < CAST_TOUCHPAD_FINGERS; i++) {
		struct cast_touchpad_finger *f = &t.finger[t.count++];

		f->id = d->report[i].id;
		f->x = tp_scale(d->report[i].x, a[0], a[1], CAST_TOUCHPAD_W);
		f->y = tp_scale(d->report[i].y, a[2], a[3], CAST_TOUCHPAD_H);
	}
	ret = link_touchpad(&t);
	if (!tp_logged) {
		log_line("input: touchpad (%s panel) to the PC 0x%08X",
			 panel == CAST_TOUCHPAD_REAR ? "rear" : "front", ret);
		tp_logged = 1;
	}
	if (ret < 0) {
		tp_off = 1;
		tp_down = 0;
		return;
	}
	tp_down = t.count > 0;
}

/* The PC's touchpad lifted, if it had fingers: the controls are held back,
 * the stream stopped, or the map no longer has the touchpad. */
static void touchpad_release(void)
{
	struct cast_hid_touchpad t;

	if (!tp_down)
		return;		/* also: vsc_touchpad worked, so it's there */
	memset(&t, 0, sizeof(t));
	t.id = CAST_HID_TOUCHPAD_ID;
	link_touchpad(&t);
	tp_down = 0;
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
	in->rel.id = CAST_HID_RELMOUSE_ID;
}

/* The rear panel's fingers, as one bit per corner: UL, UR, LL, LR (the
 * order of CAST_SRC_REAR_UL ..). */
static unsigned int rear_corners(void)
{
	SceTouchData rear;
	unsigned int i, corners = 0;

	memset(&rear, 0, sizeof(rear));
	if (sceTouchPeek(SCE_TOUCH_PORT_BACK, &rear, 1) < 0)
		return 0;
	for (i = 0; i < rear.reportNum && i < SCE_TOUCH_MAX_REPORT; i++) {
		int x = rear.report[i].x, y = rear.report[i].y;

		corners |= 1u << ((y < rear_mid_y ? 0 : 2) + (x < rear_mid_x ? 0 : 1));
	}
	return corners;
}

/* Controls down as the menu or the keyboard closed: each is kept from the
 * PC until it's let go (set_aside_held). */
static uint32_t set_aside;		/* buttons, rear corners, PS: bits of enum cast_src */
static struct zone_state front_fingers;	/* each finger on the front panel: its role */

/* The front panel's fingers, as zones.h takes them. */
static int front_points(const SceTouchData *d, struct zone_point p[ZONE_FINGERS])
{
	int i, n = d->reportNum < ZONE_FINGERS ? (int)d->reportNum : ZONE_FINGERS;

	for (i = 0; i < n; i++) {
		p[i].id = d->report[i].id;
		p[i].x = d->report[i].x;
		p[i].y = d->report[i].y;
	}
	return n;
}

/* Reads the front panel: the zones held, as bits of enum cast_src; d keeps
 * the other fingers. */
static uint32_t read_front(const struct cast_input_map *m, SceTouchData *d)
{
	struct zone_point p[ZONE_FINGERS];
	unsigned int zones, screen, i, n = 0;

	memset(d, 0, sizeof(*d));
	if (sceTouchPeek(SCE_TOUCH_PORT_FRONT, d, 1) < 0)
		d->reportNum = 0;
	zones = zones_track(&front_fingers, m, p, front_points(d, p), &screen);
	for (i = 0; i < ZONE_FINGERS; i++)
		if (screen & 1u << i)
			d->report[n++] = d->report[i];
	d->reportNum = n;
	return zones << CAST_SRC_FRONT_UL;
}

static void read_controls(struct vsc_input *in)
{
	const struct cast_input_map *m = &maps[map_cur];
	struct build b;
	SceCtrlData pad;
	SceTouchData front;
	unsigned int i;
	uint32_t on = 0;
	int longpress;
	uint8_t rel_buttons;
	int panel = touchpad_panel(m);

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
		stick(&m->entry[CAST_SRC_LSTICK], pad.lx, pad.ly);
		stick(&m->entry[CAST_SRC_RSTICK], pad.rx, pad.ry);
	}
	if (panel != CAST_TOUCHPAD_REAR)	/* else the rear is the touchpad */
		on |= rear_corners() << CAST_SRC_REAR_UL;
	if (ps_down)
		on |= 1u << CAST_SRC_PS;
	on |= read_front(m, &front);
	set_aside &= on;		/* let go: the next press is the PC's */
	on &= ~set_aside;
	combo_tick(&on);
	press_sources(&b, m, on);
	gyro(&m->entry[CAST_SRC_GYRO]);
	motion_set_deadband(m->entry[CAST_SRC_GYRO].kind != CAST_T_ON);
	if (m->entry[CAST_SRC_GYRO].kind == CAST_T_ON)
		gyro_motion((!gyro_has_hold || gyro_hold_down) && !gyro_pause_down);
	/* Buttons mapped to the mouse click where the pointer is: the
	 * relative mouse. The long press clicks where the finger is: the
	 * absolute one. */
	rel_buttons = b.mouse;
	b.mouse = 0;
	if (panel == CAST_TOUCHPAD_FRONT) {
		/* The screen is the touchpad: no touchscreen, no long press. */
		touchpad_send(&front, panel);
		front.reportNum = 0;
	} else if (panel == CAST_TOUCHPAD_REAR) {
		SceTouchData rear;

		memset(&rear, 0, sizeof(rear));
		if (sceTouchPeek(SCE_TOUCH_PORT_BACK, &rear, 1) < 0)
			rear.reportNum = 0;
		touchpad_send(&rear, panel);
	} else {
		touchpad_release();
	}
	front_touch(m, front.reportNum > 0, front.report[0].x, front.report[0].y, in, &longpress);
	if (longpress && !longpress_was && m->entry[CAST_SRC_LONGPRESS].kind == CAST_T_KEYBOARD)
		kbd_request_open(m->entry[CAST_SRC_LONGPRESS].code == CAST_KEYBOARD_LINES);
	longpress_was = longpress;
	if (longpress) {
		apply(&b, &m->entry[CAST_SRC_LONGPRESS]);
		if (b.mouse && !mouse_was) {
			mouse_x = (uint16_t)p0x;
			mouse_y = (uint16_t)p0y;
		}
	}
	mouse_was = b.mouse;

	in->pad.buttons = b.pad | timing_buttons();
	in->pad.hat = hat(b.hat_dirs);
	in->keyboard.mods = b.mods;
	memcpy(in->keyboard.keys, b.keys, sizeof(b.keys));
	in->mouse.buttons = b.mouse;
	in->mouse.x = mouse_x;
	in->mouse.y = mouse_y;
	in->rel.buttons = rel_buttons;
	in->rel.x = take(&rel_fx);
	in->rel.y = take(&rel_fy);
	take_wheels(in);
}

/* Forgets what the controls were doing: the next read starts afresh. */
static void reset_controls(void)
{
	t_state = T_IDLE;
	mouse_was = 0;
	longpress_was = 0;
	rel_fx = rel_fy = rel_fw = rel_fp = 0;
	scroll_dir = pan_dir = 0;
	memset(hold, 0, sizeof(hold));
	prev_on = 0;
	combo_since = 0;
	combo_replay = 0;
	set_aside = 0;
	memset(&front_fingers, 0, sizeof(front_fingers));
}

/* After the menu or the keyboard: the controls down as it closed (the
 * press that closed it, a button held through a profile switch) are set
 * aside, each until it's let go, and the rest go to the PC at once. Until
 * 2026-12-16 nothing went while any was down: a button held through a
 * profile switch held back every input (C28). START + SELECT held are set
 * aside too: they don't open the menu again. A control mapped to GYRO_HOLD
 * or GYRO_PAUSE isn't: it sends nothing, and a finger kept on the rear
 * corner that holds the gyro stopped it until lifted (2026-12-17, C22).
 * The fingers on the front panel are set aside one by one (zones.h).
 * PS is as the plugin saw it at the last send: a neutral report (what the
 * PC already has) refreshes it. */
static void set_aside_held(void)
{
	const struct cast_input_map *m = &maps[map_cur];
	struct vsc_input in;
	SceCtrlData pad;
	SceTouchData t;
	struct zone_point p[ZONE_FINGERS];
	unsigned int i;
	int fingers;

	neutral(&in);
	send_input(&in);
	set_aside = 0;
	memset(&pad, 0, sizeof(pad));
	if (sceCtrlPeekBufferPositive(0, &pad, 1) >= 0) {
		for (i = 0; i < sizeof(src_buttons) / sizeof(src_buttons[0]); i++)
			if (pad.buttons & src_buttons[i])
				set_aside |= 1u << i;
	}
	if (touchpad_panel(m) != CAST_TOUCHPAD_REAR)
		set_aside |= rear_corners() << CAST_SRC_REAR_UL;
	if (ps_down)
		set_aside |= 1u << CAST_SRC_PS;
	for (i = 0; i < CAST_SRC_COUNT; i++)
		if (m->entry[i].kind == CAST_T_GYRO_HOLD || m->entry[i].kind == CAST_T_GYRO_PAUSE)
			set_aside &= ~(1u << i);
	memset(&t, 0, sizeof(t));
	if (sceTouchPeek(SCE_TOUCH_PORT_FRONT, &t, 1) < 0)
		t.reportNum = 0;
	fingers = zones_set_aside(&front_fingers, m, p, front_points(&t, p));
	if (set_aside || fingers)
		log_line("input: set aside until let go: 0x%08X, %d finger(s)",
			 (unsigned int)set_aside, fingers);
}

static int input_thread(SceSize args, void *argp)
{
	struct vsc_input in;
	int sending = 0;
	int held_back = 0;	/* controls not sent: the keyboard, the menu, or typing */
	int wait_release = 0;	/* the keyboard or the menu was open: set aside what's down */

	(void)args;
	(void)argp;
	while (!quit) {
		ps_lock_check_resume();
		if (live_streaming()) {
			ps_lock(ps_known);
			if (kbd_is_open() || menu_is_open()) {
				/* The dialog or the menu takes the controls:
				 * the PC gets everything released, once. */
				if (!held_back) {
					reset_controls();
					touchpad_release();
					neutral(&in);
					send_input(&in);
					held_back = 1;
				}
				menu_tick();
				wait_release = 1;
			} else if (type_len) {
				touchpad_release();
				neutral(&in);
				type_tick(&in);
				send_input(&in);
				held_back = 1;
			} else {
				if (held_back) {
					reset_controls();
					held_back = 0;
				}
				if (wait_release) {
					set_aside_held();
					wait_release = 0;
				}
				read_controls(&in);
				send_input(&in);		/* the plugin sends what changed */
			}
			sending = 1;
		} else {
			ps_lock(0);
			menu_close();
			if (sending) {
				reset_controls();
				type_len = 0;
				touchpad_release();
				neutral(&in);
				send_input(&in);
				sending = 0;
			}
		}
		sceKernelDelayThread(TICK_US);
	}
	ps_lock(0);
	touchpad_release();
	neutral(&in);
	send_input(&in);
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
	if (sceTouchGetPanelInfo(SCE_TOUCH_PORT_BACK, &info) >= 0 && info.maxAaX > info.minAaX &&
	    info.maxAaY > info.minAaY) {
		rear_mid_x = (info.minAaX + info.maxAaX) / 2;
		rear_mid_y = (info.minAaY + info.maxAaY) / 2;
		rear_area[0] = info.minAaX;
		rear_area[1] = info.maxAaX;
		rear_area[2] = info.minAaY;
		rear_area[3] = info.maxAaY;
	}
	memset(&info, 0, sizeof(info));
	if (sceTouchGetPanelInfo(SCE_TOUCH_PORT_FRONT, &info) >= 0 && info.maxAaX > info.minAaX &&
	    info.maxAaY > info.minAaY) {
		front_area[0] = info.minAaX;
		front_area[1] = info.maxAaX;
		front_area[2] = info.minAaY;
		front_area[3] = info.maxAaY;
	}
	log_line("input: rear touch split at x %d, y %d; areas front %d-%d x %d-%d, rear %d-%d x %d-%d",
		 rear_mid_x, rear_mid_y, front_area[0], front_area[1], front_area[2], front_area[3],
		 rear_area[0], rear_area[1], rear_area[2], rear_area[3]);
	{
		/* The system's dead band and gyro drift correction: a Vita
		 * at rest reads no turn. */
		int ret = sceMotionStartSampling();

		motion_ok = ret >= 0;
		log_line("input: motion sampling 0x%08X, dead band 0x%08X, bias correction 0x%08X",
			 ret, sceMotionSetDeadband(1), sceMotionSetGyroBiasCorrection(1));
		motion_deadband = 1;	/* GYRO = PAD turns it off */
	}
	sceShellUtilInitEvents(0);	/* before sceShellUtilLock (as VitaShell) */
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
	if (motion_ok)
		sceMotionStopSampling();
	motion_ok = 0;
}
