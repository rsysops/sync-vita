/* The menu over a cast: see menu.h. */
#include <psp2/ctrl.h>
#include <psp2/kernel/threadmgr.h>
#include <psp2/touch.h>
#include <stddef.h>
#include <stdio.h>
#include <string.h>
#include "draw.h"
#include "link.h"
#include "log.h"
#include "menu.h"
#include "meter.h"

#define QUIT_HOLD_US	(1000 * 1000)
#define REPEAT_FIRST_US	(400 * 1000)	/* an arrow held: the first repeat */
#define REPEAT_US	(100 * 1000)
#define ANSWER_US	(3 * 1000 * 1000)	/* the PC has this long to answer a choice */
#define COMBO		(SCE_CTRL_START | SCE_CTRL_SELECT)
#define ARROWS		(SCE_CTRL_UP | SCE_CTRL_DOWN | SCE_CTRL_LEFT | SCE_CTRL_RIGHT)
#define SIZE_STEP	5	/* %: the corner zones' size goes by this much */

static SceUID lock = -1;
static volatile int is_open, quit;

/* What the menu shows (lock): the reader writes the profiles, the input
 * thread the rest; the decoder copies it whole. */
static struct menu_view view;
static unsigned int view_gen;		/* counts its changes */
static int have_profiles;		/* the PC sent some */
static int pending_seq;			/* the choice the PC hasn't answered, 0: none */
static enum menu_kind pending_kind;	/* a profile: the menu closes on the answer */
static int pc_size;			/* the zones' size the PC last gave */
static SceUInt64 pending_since;

/* The panel as drawn, in ordinary memory: blending reads it back, which is
 * slow in video memory. Decoder thread only. */
static uint32_t panel[MENU_W * MENU_H_MAX];
static unsigned int panel_gen;
static int panel_h;

/* Input thread only. */
static unsigned int prev_buttons;
static SceUInt64 repeat_at, combo_since;
static int combo_armed;			/* START + SELECT were let go since it opened */
static int touch_was, touch_first, touch_last;	/* the rows under the finger */
static int touch_x;			/* where it was last, on the screen */
static int touch_y0, first0;		/* where it came down, and the list then */
static int dragging;			/* it moved the list: no tap */

static void take(void)
{
	if (lock >= 0)
		sceKernelLockMutex(lock, 1, NULL);
}

static void give(void)
{
	if (lock >= 0)
		sceKernelUnlockMutex(lock, 1);
}

/* With the lock. */
static void set_note(const char *s, int bad)
{
	snprintf(view.note, sizeof(view.note), "%s", s);
	view.note_bad = bad;
	view_gen++;
}

int menu_start(void)
{
	memset(&view, 0, sizeof(view));
	view.current = -1;
	is_open = quit = have_profiles = pending_seq = pc_size = 0;
	lock = sceKernelCreateMutex("vsc_menu", 0, 0, NULL);
	return lock < 0 ? lock : 0;
}

void menu_stop(void)
{
	is_open = 0;
	if (lock >= 0)
		sceKernelDeleteMutex(lock);
	lock = -1;
}

int menu_is_open(void)
{
	return is_open;
}

int menu_on_size(void)
{
	int on;

	if (!is_open)
		return 0;
	take();
	on = menu_row_kind(&view, view.sel) == MENU_SIZE;
	give();
	return on;
}

void menu_set_meter(int mode)
{
	take();
	view.meter = mode > METER_OFF && mode < METER_MODES ? mode : METER_OFF;
	view_gen++;
	give();
}

int menu_meter(void)
{
	return view.meter;
}

int menu_quit_chosen(void)
{
	return quit;
}

/* Why the profiles can't be changed, or a word of help (with the lock). */
static void default_note(void)
{
	if (!vsc_present(vsc_select))
		set_note("Changing the controls here needs a newer VitaSync plugin.", 1);
	else if (!have_profiles)
		set_note("Changing the controls here needs a newer vitactl.py on the PC.", 1);
	else if (view.count < 2)
		set_note("To add profiles, run on the PC: vitactl.py map edit", 0);
	else
		set_note("", 0);
}

/* The rows changed: the bar stays on the same one, or the nearest (with
 * the lock). */
static void keep_bar(enum menu_kind was)
{
	int last = menu_rows(&view) - 1;

	if (was == MENU_QUIT)
		view.sel = last;
	else if (was == MENU_METER || (was != MENU_PROFILE && !view.count))
		view.sel = last - 1;
	else if (was != MENU_PROFILE)	/* above those: "remember", then the size */
		view.sel = was == MENU_SIZE && view.zone_size ? last - 3 : last - 2;
	else if (view.sel > view.count - 1)
		view.sel = view.count ? view.count - 1 : 0;
}

void menu_set_profiles(const struct cast_profiles *p, unsigned int len)
{
	unsigned int i, n;
	int answered;

	if (len < sizeof(*p) || p->version != CAST_PROFILES_VERSION) {
		log_line("profiles: version %u, %u bytes: ignored", len >= 2 ? p->version : 0, len);
		return;
	}
	n = p->count;
	if (n > (len - sizeof(*p)) / CAST_PROFILE_NAME)
		n = (len - sizeof(*p)) / CAST_PROFILE_NAME;
	if (n > CAST_PROFILES_MAX)
		n = CAST_PROFILES_MAX;

	take();
	/* An older plugin can't pass a choice on: no rows for them. */
	if (vsc_present(vsc_select)) {
		enum menu_kind was = menu_row_kind(&view, view.sel);

		for (i = 0; i < n; i++)
			snprintf(view.name[i], sizeof(view.name[i]), "%.*s",
				 CAST_PROFILE_NAME - 1, p->name[i]);
		pc_size = p->zone_size;
		/* A size on its way stays on screen until the PC's answer to it. */
		if (!pc_size || !pending_seq || pending_kind != MENU_SIZE ||
		    p->answer == pending_seq)
			view.zone_size = pc_size;
		view.count = (int)n;
		if (is_open)
			keep_bar(was);
		menu_drag(&view, view.first, 0);	/* a shorter list: not past its end */
		view.current = p->current < n ? p->current : -1;
		view.remember = !!(p->flags & CAST_PROFILES_REMEMBER);
	}
	have_profiles = 1;
	answered = pending_seq && p->answer == pending_seq;
	if (answered) {
		pending_seq = 0;
		view.waiting = 0;
		if (p->refused) {
			char error[sizeof(p->error) + 1];

			snprintf(error, sizeof(error), "%.*s", (int)sizeof(p->error), p->error);
			log_line("menu: refused by the PC: %s", error);
			set_note(error, 1);
		} else {
			default_note();
			if (pending_kind == MENU_PROFILE)
				is_open = 0;
		}
	}
	view_gen++;
	give();
	log_line("profiles: %u, in use %d, remember %d%s", n, p->current < n ? p->current : -1,
		 !!(p->flags & CAST_PROFILES_REMEMBER), answered ? " (the menu's choice)" : "");
}

static unsigned int buttons_now(void)
{
	SceCtrlData pad;

	memset(&pad, 0, sizeof(pad));
	return sceCtrlPeekBufferPositive(0, &pad, 1) < 0 ? 0 : pad.buttons;
}

void menu_open(void)
{
	if (is_open || lock < 0)
		return;
	take();
	pending_seq = 0;
	view.waiting = 0;
	view.zone_size = pc_size;
	view.sel = view.current >= 0 ? view.current : 0;
	menu_show_bar(&view);
	default_note();
	give();
	prev_buttons = buttons_now();	/* what opened it is no press in it */
	combo_armed = 0;
	combo_since = repeat_at = 0;
	touch_was = -1;			/* a finger already there: not a tap */
	is_open = 1;
	log_line("menu: open");
}

void menu_close(void)
{
	if (!is_open)
		return;
	is_open = 0;
	log_line("menu: closed");
}

static void do_quit(const char *how)
{
	if (quit)
		return;
	log_line("menu: quit (%s)", how);
	take();
	set_note("Quitting...", 0);
	give();
	quit = 1;
}

/* Hands a choice to the PC, with the lock: the answer waits for it. */
static void send_choice(unsigned int choice, enum menu_kind kind)
{
	int seq = link_select(choice);

	if (seq > 0) {
		pending_seq = seq;
		pending_kind = kind;
		pending_since = now_us();
		view.waiting = kind != MENU_SIZE;	/* the size shows at once */
		set_note("", 0);
	} else {
		view.zone_size = pc_size;
		set_note("The plugin didn't take the choice.", 1);
	}
	log_line("menu: choice 0x%02X, number %d", choice, seq);
}

/* The label's mode: the next one, or the one before. Around the end only if
 * wrap. */
static void step_meter(int by, int wrap)
{
	int mode;

	take();
	mode = view.meter + by;
	if (wrap)
		mode = (mode + METER_MODES) % METER_MODES;
	if (mode >= METER_OFF && mode < METER_MODES) {
		view.meter = mode;
		view_gen++;
	}
	give();
	log_line("menu: label %d", view.meter);
}

/* The row's action: profiles, remember, the label, quit (draw.h). */
static void choose(int row)
{
	enum menu_kind kind;

	take();
	view.sel = row;
	view_gen++;
	kind = menu_row_kind(&view, row);
	if (kind == MENU_QUIT) {
		give();
		do_quit("chosen");
		return;
	}
	if (kind == MENU_METER) {
		give();
		step_meter(1, 1);
		return;
	}
	if (!pending_seq && row >= 0 && kind != MENU_SIZE)
		send_choice(kind == MENU_PROFILE ? (unsigned int)row :
			    view.remember ? CAST_CHOICE_REMEMBER_OFF : CAST_CHOICE_REMEMBER_ON,
			    kind);
	give();
}

/* The size row: the next size up or down. It doesn't wait for the answer to
 * the one before: the PC only does the last. */
static void resize(int by)
{
	int size;

	take();
	size = view.zone_size;
	size = by > 0 ? (size / SIZE_STEP + 1) * SIZE_STEP : (size - 1) / SIZE_STEP * SIZE_STEP;
	if (size < CAST_ZONE_MIN)
		size = CAST_ZONE_MIN;
	if (size > CAST_ZONE_MAX)
		size = CAST_ZONE_MAX;
	if (menu_row_kind(&view, view.sel) == MENU_SIZE && size != view.zone_size &&
	    (!pending_seq || pending_kind == MENU_SIZE)) {
		view.zone_size = size;
		view_gen++;
		send_choice(CAST_CHOICE_ZONE_SIZE | (unsigned int)size, MENU_SIZE);
	}
	give();
}

static enum menu_kind row_kind(int row)
{
	enum menu_kind kind;

	take();
	kind = menu_row_kind(&view, row);
	give();
	return kind;
}

static void move(int by)
{
	int rows;

	take();
	rows = menu_rows(&view);
	view.sel = (view.sel + by + rows) % rows;
	menu_show_bar(&view);
	view_gen++;
	give();
}

/* An arrow pressed, or held long enough. */
static void arrow(unsigned int b)
{
	if (b & (SCE_CTRL_UP | SCE_CTRL_DOWN))
		move(b & SCE_CTRL_UP ? -1 : 1);
	else if (row_kind(view.sel) == MENU_METER)
		step_meter(b & SCE_CTRL_LEFT ? -1 : 1, 0);
	else
		resize(b & SCE_CTRL_LEFT ? -1 : 1);
}

/* A tap on a row: its arrows, or the row itself. */
static void tap(int row, int x)
{
	int by = menu_arrow_at(x);

	if (by && row_kind(row) == MENU_METER) {
		take();
		view.sel = row;
		view_gen++;
		give();
		step_meter(by, 0);
		return;
	}
	choose(row);		/* the size row: only the bar moves */
	if (by)
		resize(by);
}

/* The finger, now at y, came down on a profile: the list follows it (with
 * the lock). Not while a choice waits: its row is the bar's. */
static void drag(int y)
{
	int first = view.first, sel = view.sel;

	if (touch_first < 0 || touch_first >= view.count || view.waiting)
		return;
	if (menu_drag(&view, first0, y - touch_y0))
		dragging = 1;
	if (view.first != first || view.sel != sel)
		view_gen++;
}

/* A tap: the same row when the finger comes down and when it leaves, and
 * the list not dragged meanwhile (it follows the finger: same row too). */
static void touch_tick(void)
{
	SceTouchData t;
	int down, y, row = MENU_OUTSIDE;

	memset(&t, 0, sizeof(t));
	down = sceTouchPeek(SCE_TOUCH_PORT_FRONT, &t, 1) >= 0 && t.reportNum > 0;
	if (touch_was < 0) {
		if (!down)
			touch_was = 0;
		return;
	}
	if (down) {
		take();
		touch_x = t.report[0].x / 2;
		y = t.report[0].y / 2;
		row = menu_row_at(&view, touch_x, y);
		if (!touch_was) {
			touch_first = row;
			touch_y0 = y;
			first0 = view.first;
			dragging = 0;
		}
		touch_last = row;
		drag(y);
		give();
	} else if (touch_was && !dragging && touch_first == touch_last) {
		if (touch_first == MENU_OUTSIDE)
			menu_close();
		else if (touch_first >= 0)
			tap(touch_first, touch_x);
	}
	touch_was = down;
}

void menu_tick(void)
{
	unsigned int b, pressed, dir;
	SceUInt64 now = now_us();

	if (!is_open || quit)
		return;
	b = buttons_now();
	pressed = b & ~prev_buttons;
	prev_buttons = b;

	if ((b & COMBO) != COMBO) {
		combo_since = 0;
		if (!(b & COMBO))
			combo_armed = 1;
	} else if (combo_armed) {
		if (!combo_since)
			combo_since = now;
		if (now - combo_since >= QUIT_HOLD_US) {
			do_quit("START + SELECT held again");
			return;
		}
	}

	dir = b & ARROWS;
	if (pressed & ARROWS) {
		arrow(pressed);
		repeat_at = now + REPEAT_FIRST_US;
	} else if (dir && repeat_at && now >= repeat_at) {
		arrow(dir);
		repeat_at = now + REPEAT_US;
	} else if (!dir) {
		repeat_at = 0;
	}

	if (pressed & SCE_CTRL_CIRCLE) {
		menu_close();
		return;
	}
	if (pressed & SCE_CTRL_CROSS) {
		choose(view.sel);
		return;
	}
	touch_tick();

	take();
	now = now_us();		/* a tap may just have set pending_since */
	if (pending_seq && now - pending_since > ANSWER_US) {
		pending_seq = 0;
		view.waiting = 0;
		view.zone_size = pc_size;
		set_note("The PC didn't answer.", 1);
		log_line("menu: no answer from the PC");
	}
	give();
}

void menu_paint(uint32_t *fb, int pitch)
{
	static struct menu_view v;
	int x0, y0, y;

	if (!is_open)
		return;
	take();
	if (panel_gen != view_gen || !panel_h) {
		v = view;
		panel_gen = view_gen;
		give();
		panel_h = draw_menu(panel, &v);
	} else {
		give();
	}
	x0 = MENU_X;
	y0 = menu_top(panel_h);
	for (y = 0; y < panel_h; y++)
		memcpy(fb + (y0 + y) * pitch + x0, panel + y * MENU_W, MENU_W * 4);
}
