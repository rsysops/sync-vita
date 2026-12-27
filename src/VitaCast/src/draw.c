/* The idle screen's and the menu's pixels: see draw.h. */
#include <math.h>
#include <stddef.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "cast_proto.h"
#include "draw.h"
#include "font.h"
#include "meter.h"
#include "video.h"

#ifndef APP_VERSION
#define APP_VERSION	"?"
#endif

#define W		VIDEO_WIDTH
#define H		VIDEO_HEIGHT
#define MARGIN		40
#define CMD_X		200	/* the commands */
#define WHAT_X		620	/* what each does */

/* Colours as 0xRRGGBB. */
#define C_TITLE		0xF2F4F8
#define C_TEXT		0xC8CCD4
#define C_DIM		0x8C9099
#define C_DIM_YELLOW	0xCDBE8C	/* the same on yellow */
#define C_CMD		0xE8ECF2
#define C_RULE		0x50545C
#define C_SPIN		0xE8ECF4
#define C_GOOD		0x6CD08A	/* the status row's dots */
#define C_WARN		0xFFC050
#define C_OFF		0x70747C

/* Baselines of the bottom rows. */
#define RULE_Y		464
#define STATUS_Y	492
#define FOOTER_Y	524
#define FOOTER_GAP	24	/* least space between the footer's texts */

struct look {
	uint32_t top, bottom;	/* the background's gradient */
	uint32_t accent;	/* the state line */
	uint32_t dim;		/* the footer and the lesser texts */
	const char *state;
	const char *detail;	/* under the spinner, unless the caller gives one */
	int hints;		/* the commands to start a cast */
	int status;		/* the plugin's state above the footer */
};

/* Blue: ready for a cast; yellow: no cast with this plugin; red: the app
 * itself failed. */
static const struct look looks[] = {
	[SCREEN_WAITING] = {
		0x003060, 0x001228, 0x9CC8FF, C_DIM, "Waiting for the PC",
		"Start a cast on the PC to see its screen here.", 1, 1,
	},
	[SCREEN_STOPPED] = {
		0x003060, 0x001228, 0xD0D4DC, C_DIM, "The cast stopped",
		"Waiting for the next one.", 1, 1,
	},
	[SCREEN_LOST] = {
		0x003060, 0x001228, 0xFFC870, C_DIM, "No picture for 2 s",
		"Is vitactl.py cast still running on the PC?", 1, 1,
	},
	[SCREEN_NO_PLUGIN] = {
		0x8C6C00, 0x3A2C00, 0xFFEE9A, C_DIM_YELLOW, "The VitaSync plugin isn't loaded",
		NULL, 0, 0,
	},
	[SCREEN_OLD_PLUGIN] = {
		0x8C6C00, 0x3A2C00, 0xFFEE9A, C_DIM_YELLOW, "The VitaSync plugin is too old for this app",
		NULL, 0, 0,
	},
	[SCREEN_OLD_APP] = {
		0x8C6C00, 0x3A2C00, 0xFFEE9A, C_DIM_YELLOW, "This app is too old for the VitaSync plugin",
		NULL, 0, 0,
	},
	[SCREEN_FAILED] = {
		0x5C0808, 0x260000, 0xFF9C9C, C_DIM, "Setup failed",
		NULL, 0, 1,
	},
};

static uint32_t abgr(uint32_t rgb)
{
	return 0xFF000000u | (rgb & 0xFF) << 16 | (rgb & 0xFF00) | (rgb >> 16 & 0xFF);
}

/* d (A8B8G8R8) towards rgb (0xRRGGBB) by a/255. */
static uint32_t blend(uint32_t d, uint32_t rgb, unsigned int a)
{
	unsigned int dr = d & 0xFF, dg = d >> 8 & 0xFF, db = d >> 16 & 0xFF;
	unsigned int r = rgb >> 16 & 0xFF, g = rgb >> 8 & 0xFF, b = rgb & 0xFF;
	unsigned int na = 255 - a;

	r = (dr * na + r * a + 127) / 255;
	g = (dg * na + g * a + 127) / 255;
	b = (db * na + b * a + 127) / 255;
	return 0xFF000000u | b << 16 | g << 8 | r;
}

static const struct glyph *glyph(const struct font *f, char c)
{
	if ((unsigned char)c < FONT_FIRST || (unsigned char)c > FONT_LAST)
		c = '?';
	return &f->g[(unsigned char)c - FONT_FIRST];
}

static int text_width(const struct font *f, const char *s)
{
	int w = 0;

	for (; *s; s++)
		w += glyph(f, *s)->adv;
	return w;
}

/* s with its pen starting at x on baseline y. */
static void text(uint32_t *fb, int pitch, const struct font *f, int x, int y,
		 uint32_t rgb, const char *s)
{
	for (; *s; s++) {
		const struct glyph *g = glyph(f, *s);
		const uint8_t *src = f->bits + g->off;
		int gx = x + g->x, gy = y + g->y, i, j;

		for (j = 0; j < g->h; j++) {
			uint32_t *row;

			if (gy + j < 0 || gy + j >= H)
				continue;
			row = fb + (gy + j) * pitch;
			for (i = 0; i < g->w; i++) {
				unsigned int a = src[j * g->w + i];

				if (a && gx + i >= 0 && gx + i < W)
					row[gx + i] = blend(row[gx + i], rgb, a);
			}
		}
		x += g->adv;
	}
}

static void text_centred(uint32_t *fb, int pitch, const struct font *f, int y,
			 uint32_t rgb, const char *s)
{
	text(fb, pitch, f, (W - text_width(f, s)) / 2, y, rgb, s);
}

static void gradient(uint32_t *fb, int pitch, uint32_t top, uint32_t bottom)
{
	int x, y;

	for (y = 0; y < H; y++) {
		uint32_t c = blend(abgr(top), bottom, y * 255 / (H - 1));
		uint32_t *row = fb + y * pitch;

		for (x = 0; x < W; x++)
			row[x] = c;
	}
}

static void rule(uint32_t *fb, int pitch, int y)
{
	int x;

	for (x = MARGIN; x < W - MARGIN; x++)
		fb[y * pitch + x] = blend(fb[y * pitch + x], C_RULE, 255);
}

/* A disc of radius r centred on (cx, cy), anti-aliased; a: 0 to 255. */
static void disc(uint32_t *fb, int pitch, float cx, float cy, float r, uint32_t rgb,
		 float a)
{
	int x, y;

	for (y = (int)(cy - r - 1); y <= (int)(cy + r + 1); y++) {
		for (x = (int)(cx - r - 1); x <= (int)(cx + r + 1); x++) {
			float dx = x + 0.5f - cx, dy = y + 0.5f - cy;
			float cover = r + 0.5f - sqrtf(dx * dx + dy * dy);

			if (cover <= 0)
				continue;
			if (cover > 1)
				cover = 1;
			fb[y * pitch + x] = blend(fb[y * pitch + x], rgb,
						  (unsigned int)(cover * a));
		}
	}
}

/* The app's release, but for a test flavour of the plugin ("+probe"). */
static int same_release(const char *plugin)
{
	size_t n = strcspn(plugin, "+");

	return n == strcspn(APP_VERSION, "+") && !strncmp(plugin, APP_VERSION, n);
}

#define STATUS_DOT_R	5.0f
#define STATUS_TEXT_X	18	/* from the item's left */
#define STATUS_GAP_MIN	12

/* The items side by side, from margin to margin. Too long for the row, they
 * say less: the Wi-Fi address, the last one, went off the screen when the
 * plugin wasn't the app's version (2026-12-19). */
static void status_row(uint32_t *fb, int pitch, const struct draw_status *st)
{
	struct { uint32_t dot; const char *s, *less; } item[4];
	char plugin[80], plugin_less[48], wifi[32];
	int n = 0, i, x = MARGIN, used, gap = 0, less = 0;

	memset(item, 0, sizeof(item));

	if (!st->known) {
		item[n].dot = C_WARN;
		item[n++].s = "Plugin older than the app: install both from the same release";
	} else {
		int same = same_release(st->plugin);

		/* Without the flavour ("+probe") when it needs the room. */
		if (same)
			snprintf(plugin, sizeof(plugin), "Plugin %.27s", st->plugin);
		else
			snprintf(plugin, sizeof(plugin), "Plugin %.*s: not the app's version",
				 (int)strcspn(st->plugin, "+"), st->plugin);
		snprintf(plugin_less, sizeof(plugin_less), "Plugin %.*s: not the app's",
			 (int)strcspn(st->plugin, "+"), st->plugin);
		item[n].dot = same ? C_GOOD : C_WARN;
		item[n].less = same ? NULL : plugin_less;
		item[n++].s = plugin;
		item[n].dot = !st->usb ? C_WARN : st->pc ? C_GOOD : C_OFF;
		item[n].less = !st->usb ? "USB in use" : st->pc ? NULL : "No PC on USB";
		item[n++].s = !st->usb ? "USB used by the system" :
			      st->pc ? "PC connected" : "No PC on the USB cable";
		item[n].dot = st->video ? C_WARN : C_OFF;
		item[n].less = st->video ? "Video capture on" : NULL;
		item[n++].s = st->video ? "Video capture on: it can slow a cast" :
					  "Video capture off";
	}
	snprintf(wifi, sizeof(wifi), st->wifi ? "Wi-Fi %s" : "Wi-Fi off", st->ip);
	item[n].dot = st->wifi ? C_GOOD : C_OFF;
	item[n++].s = wifi;
	for (;;) {
		used = (n - 1) * STATUS_GAP_MIN;
		for (i = 0; i < n; i++)
			used += STATUS_TEXT_X + text_width(&font_small, item[i].s);
		if (used <= W - 2 * MARGIN || less == n)
			break;
		i = n - 1 - less++;		/* from the right: the plugin's last */
		if (item[i].less)
			item[i].s = item[i].less;
	}
	used -= (n - 1) * STATUS_GAP_MIN;
	if (n > 1)
		gap = (W - 2 * MARGIN - used) / (n - 1);
	if (gap < STATUS_GAP_MIN)
		gap = STATUS_GAP_MIN;
	for (i = 0; i < n; i++) {
		disc(fb, pitch, x + STATUS_DOT_R, STATUS_Y - 6, STATUS_DOT_R, item[i].dot, 255);
		text(fb, pitch, &font_small, x + STATUS_TEXT_X, STATUS_Y, C_TEXT, item[i].s);
		x += STATUS_TEXT_X + text_width(&font_small, item[i].s) + gap;
	}
}

/* The footer's three texts. The middle one is centred on the screen, unless
 * a longer version ("2.0.0-dev+timing": over "menu)" on 2026-12-17) comes
 * within FOOTER_GAP of it: then it is centred between its neighbours, and
 * the version loses "VitaSync Cast " if that's still too close. */
static void footer(uint32_t *fb, int pitch, uint32_t rgb)
{
	static const char ps[] = "PS: LiveArea";
	static const char quit[] = "START + SELECT for 1 s: quit (in a cast: menu)";
	int left = MARGIN + text_width(&font_small, ps);
	int w = text_width(&font_small, quit);
	const char *version = "VitaSync Cast " APP_VERSION;
	int x = (W - w) / 2, right;

	right = W - MARGIN - text_width(&font_small, version);
	if (right - left - w < 2 * FOOTER_GAP) {
		version = APP_VERSION;
		right = W - MARGIN - text_width(&font_small, version);
	}
	if (x < left + FOOTER_GAP || x + w > right - FOOTER_GAP)
		x = (left + right - w) / 2;
	text(fb, pitch, &font_small, MARGIN, FOOTER_Y, rgb, ps);
	text(fb, pitch, &font_small, x, FOOTER_Y, rgb, quit);
	text(fb, pitch, &font_small, right, FOOTER_Y, rgb, version);
}

int draw_has_status(enum screen_kind kind)
{
	return looks[kind].status;
}

void draw_screen(uint32_t *fb, int pitch, enum screen_kind kind, const char *detail,
		 const struct draw_status *st)
{
	static const char *const cmds[][2] = {
		{"vitactl.py cast start", "USB if plugged in, or Wi-Fi"},
		{"vitactl.py cast start --usb", "over the USB cable"},
		{"vitactl.py cast start --wifi", "over Wi-Fi"},
		{"vitactl.py cast stop", "end the cast"},
	};
	const struct look *l = &looks[kind];
	int i, y;

	gradient(fb, pitch, l->top, l->bottom);
	text_centred(fb, pitch, &font_title, 92, C_TITLE, "VitaSync Cast");
	text_centred(fb, pitch, &font_body, 148, l->accent, l->state);
	/* Setup may have failed without the plugin: nothing to say then. */
	if (!l->status || (kind == SCREEN_FAILED && st && !st->known))
		st = NULL;
	if (!detail && l->hints && st && st->known && st->usb && !st->pc && !st->wifi)
		detail = "Connect the Vita to the PC with its USB cable.";
	if (!detail)
		detail = l->detail;
	if (detail)
		text_centred(fb, pitch, &font_small, 268, C_TEXT, detail);

	y = 316;
	if (l->hints) {
		text(fb, pitch, &font_small, CMD_X - 20, y, l->dim, "On the PC:");
		for (i = 0; i < (int)(sizeof(cmds) / sizeof(cmds[0])); i++) {
			y += 32;
			text(fb, pitch, &font_mono, CMD_X, y, C_CMD, cmds[i][0]);
			text(fb, pitch, &font_small, WHAT_X, y, l->dim, cmds[i][1]);
		}
	} else if (kind == SCREEN_NO_PLUGIN) {
		text(fb, pitch, &font_small, CMD_X - 20, y, C_TEXT,
		     "Run henlo without holding L. ur0:tai/config.txt must have, under *KERNEL:");
		text(fb, pitch, &font_mono, CMD_X, y + 30, C_CMD, "ur0:tai/VitaSync.skprx");
		text(fb, pitch, &font_small, CMD_X - 20, y + 74, l->dim,
		     "Without it, the app plays a test file, if there is one:");
		text(fb, pitch, &font_mono, CMD_X, y + 104, C_CMD,
		     "ux0:data/VitaSyncCast/test.h264");
	} else if (kind == SCREEN_OLD_PLUGIN || kind == SCREEN_OLD_APP) {
		text(fb, pitch, &font_small, CMD_X - 20, y, C_TEXT,
		     "Install the plugin and the app from the same release, then restart the Vita.");
		text(fb, pitch, &font_small, CMD_X - 20, y + 30, C_TEXT,
		     "On the PC, this shows both versions:");
		text(fb, pitch, &font_mono, CMD_X, y + 60, C_CMD, "vitactl.py version");
	}
#ifdef APP_LOG
	else if (kind == SCREEN_FAILED) {
		text(fb, pitch, &font_small, CMD_X - 20, y, C_TEXT, "More in the app's log:");
		text(fb, pitch, &font_mono, CMD_X, y + 30, C_CMD,
		     "ux0:data/VitaSyncCast/log.txt");
	}
#endif

	rule(fb, pitch, RULE_Y);
	if (st)
		status_row(fb, pitch, st);
	footer(fb, pitch, l->dim);
}

/* 12 dots round a ring; the bright one goes round once a period, the
 * others fade behind it. */
#define DOTS		12
#define RING_R		19.0f
#define DOT_R		3.6f
#define PERIOD_MS	1200

void draw_spinner(uint32_t *fb, int pitch, unsigned int ms)
{
	const float cx = SPIN_X + SPIN_SIZE / 2.0f, cy = SPIN_Y + SPIN_SIZE / 2.0f;
	float head = (ms % PERIOD_MS) * (float)DOTS / PERIOD_MS;
	int i;

	for (i = 0; i < DOTS; i++) {
		float angle = 2.0f * (float)M_PI * i / DOTS - (float)M_PI / 2;
		float dx0 = cx + RING_R * cosf(angle), dy0 = cy + RING_R * sinf(angle);
		float behind = fmodf(head - i + DOTS, DOTS) / DOTS;	/* 0: the head */
		float level = 1.0f - behind;

		level = 0.15f + 0.85f * level * level * level;
		disc(fb, pitch, dx0, dy0, DOT_R, C_SPIN, level * 255);
	}
}

/* ---- The menu over a cast ---- */

#define M_TOP		0x10305C	/* the panel: the idle screen's blue */
#define M_BOTTOM	0x081A34
#define M_EDGE		0x5C84B8
#define M_BAR		0x2C62A8
#define M_PAD		20		/* from the panel's edge to its text */
#define M_HEAD		74		/* above the rows: the title and "Controls" */
#define M_ROW		32
#define M_GAP		13		/* the rule between the profiles and the rest */
#define M_SHOWN		6		/* profiles on screen at once */
#define M_NOTE_LINE	22
#define M_NOTE_LINES	3
#define M_FOOT		38
#define M_LARGER	(MENU_W - M_PAD - 18)	/* a row's arrows: their middles */
#define M_SMALLER	(M_LARGER - 110)

int menu_rows(const struct menu_view *v)
{
	return v->count > 0 ? v->count + 3 + !!v->zone_size : 2;
}

enum menu_kind menu_row_kind(const struct menu_view *v, int row)
{
	if (row >= menu_rows(v) - 1)
		return MENU_QUIT;
	if (row == menu_rows(v) - 2)
		return MENU_METER;
	if (row < v->count)
		return MENU_PROFILE;
	return v->zone_size && row == v->count ? MENU_SIZE : MENU_REMEMBER;
}

/* first, kept to what the list can scroll to. */
static int menu_clamp(const struct menu_view *v, int first)
{
	if (first > v->count - M_SHOWN)
		first = v->count - M_SHOWN;
	return first < 0 ? 0 : first;
}

/* The first profile on screen. */
static int menu_first(const struct menu_view *v)
{
	return menu_clamp(v, v->first);
}

void menu_show_bar(struct menu_view *v)
{
	v->first = menu_clamp(v, v->sel - M_SHOWN / 2);
}

int menu_drag(struct menu_view *v, int first, int dy)
{
	int rows = (abs(dy) + M_ROW / 2) / M_ROW;

	v->first = menu_clamp(v, dy > 0 ? first - rows : first + rows);
	if (v->count <= M_SHOWN)
		return 0;
	if (v->sel < v->first)
		v->sel = v->first;
	else if (v->sel < v->count && v->sel >= v->first + M_SHOWN)
		v->sel = v->first + M_SHOWN - 1;
	return rows > 0;
}

static int menu_shown(const struct menu_view *v)
{
	return v->count < M_SHOWN ? v->count : M_SHOWN;
}

/* The top of a row in the panel, or -1 if it is scrolled out. */
static int menu_row_y(const struct menu_view *v, int row)
{
	int first = menu_first(v);

	if (!v->count)
		return M_HEAD + row * M_ROW;
	if (row >= v->count)
		return M_HEAD + menu_shown(v) * M_ROW + M_GAP + (row - v->count) * M_ROW;
	if (row < first || row >= first + menu_shown(v))
		return -1;
	return M_HEAD + (row - first) * M_ROW;
}

/* The next line of s, at most max pixels wide, broken at a space if it can
 * be: its length; *next: where the one after starts. */
static int wrap(const char *s, int max, const char **next)
{
	int w = 0, n = 0, space = 0;

	for (; s[n]; n++) {
		w += glyph(&font_small, s[n])->adv;
		if (w > max)
			break;
		if (s[n] == ' ')
			space = n;
	}
	if (s[n] && space)
		n = space;
	else if (s[n] && !n)
		n = 1;
	for (*next = s + n; **next == ' '; ++*next)
		;
	return n;
}

static int menu_note_lines(const struct menu_view *v)
{
	const char *s = v->note;
	int lines = 0;

	for (; *s && lines < M_NOTE_LINES; lines++)
		wrap(s, MENU_W - 2 * M_PAD, &s);
	return lines;
}

static int menu_height(const struct menu_view *v)
{
	int lines = menu_note_lines(v);

	return menu_row_y(v, menu_rows(v) - 1) + M_ROW +
	       (lines ? 8 + lines * M_NOTE_LINE : 0) + M_FOOT;
}

int menu_top(int height)
{
	return (H - height) / 2;
}

static void fill(uint32_t *p, int pitch, int x0, int y0, int w, int h, uint32_t rgb)
{
	int x, y;

	for (y = y0; y < y0 + h; y++)
		for (x = x0; x < x0 + w; x++)
			p[y * pitch + x] = abgr(rgb);
}

static void box(uint32_t *p, int x0, int y0, int w, int h, uint32_t rgb)
{
	fill(p, MENU_W, x0, y0, w, h, rgb);
}

/* s, cut with "..." if it is wider than max. */
static void text_cut(uint32_t *p, int pitch, const struct font *f, int x, int y,
		     uint32_t rgb, const char *s, int max)
{
	char cut[64];
	size_t n = strlen(s);

	if (text_width(f, s) <= max) {
		text(p, pitch, f, x, y, rgb, s);
		return;
	}
	if (n > sizeof(cut) - 4)
		n = sizeof(cut) - 4;
	do {
		memcpy(cut, s, n);
		memcpy(cut + n, "...", 4);
	} while (n-- && text_width(f, cut) > max);
	text(p, pitch, f, x, y, rgb, cut);
}

static void text_right(uint32_t *p, int y, uint32_t rgb, const char *s)
{
	text(p, MENU_W, &font_small, MENU_W - M_PAD - 12 - text_width(&font_small, s), y, rgb, s);
}

/* The cross (circle = 0) or circle button's shape, 12 pixels wide, centred
 * on (cx, cy): the fonts have neither. */
static void button_sized(uint32_t *p, int pitch, float cx, float cy, int circle,
			 uint32_t rgb, float size)
{
	float r = 5.2f * size, line = 1.4f * size;
	int x, y, reach = (int)(8 * size);

	for (y = (int)cy - reach; y <= (int)cy + reach; y++) {
		for (x = (int)cx - reach; x <= (int)cx + reach; x++) {
			float dx = fabsf(x + 0.5f - cx), dy = fabsf(y + 0.5f - cy);
			float d = circle ? fabsf(sqrtf(dx * dx + dy * dy) - r) :
				  dx > r || dy > r ? 9 * size : fabsf(dx - dy) * 0.7071f;
			float cover = line - d;

			if (cover <= 0)
				continue;
			p[y * pitch + x] = blend(p[y * pitch + x], rgb,
						 (unsigned int)(cover > 1 ? 255 : cover * 255));
		}
	}
}

static void button(uint32_t *p, float cx, float cy, int circle, uint32_t rgb)
{
	button_sized(p, MENU_W, cx, cy, circle, rgb, 1);
}

static void text_mid(uint32_t *p, const struct font *f, int x, int y, uint32_t rgb, const char *s)
{
	text(p, MENU_W, f, x - text_width(f, s) / 2, y, rgb, s);
}

/* A row's value between two arrows, dim at an end. */
static void menu_choice(uint32_t *p, int base, uint32_t rgb, const char *s, int first, int last)
{
	text_mid(p, &font_small, (M_SMALLER + M_LARGER) / 2, base - 1, rgb, s);
	text_mid(p, &font_body, M_SMALLER, base, first ? C_DIM : rgb, "<");
	text_mid(p, &font_body, M_LARGER, base, last ? C_DIM : rgb, ">");
}

static void menu_row(uint32_t *p, const struct menu_view *v, int row)
{
	int y = menu_row_y(v, row), base = y + 23;
	enum menu_kind kind = menu_row_kind(v, row);
	const char *what = kind == MENU_QUIT ? "Quit the app" :
			   kind == MENU_REMEMBER ? "Remember last profile" :
			   kind == MENU_SIZE ? "Corner size" :
			   kind == MENU_METER ? "FPS and latency" : v->name[row];
	const char *state = "";
	uint32_t state_rgb = C_DIM, rgb = row == v->sel ? C_TITLE : C_TEXT;

	if (y < 0)
		return;
	if (row == v->sel)
		box(p, M_PAD - 8, y, MENU_W - 2 * (M_PAD - 8), M_ROW, M_BAR);
	if (kind == MENU_SIZE) {
		char size[8];

		snprintf(size, sizeof(size), "%d %%", v->zone_size);
		menu_choice(p, base, rgb, size, v->zone_size <= CAST_ZONE_MIN,
			    v->zone_size >= CAST_ZONE_MAX);
	} else if (kind == MENU_METER) {
		static const char *const modes[METER_MODES] = {"Off", "Short", "Detail"};

		menu_choice(p, base, rgb, modes[v->meter], v->meter == METER_OFF,
			    v->meter == METER_MODES - 1);
	} else if (row == v->sel && v->waiting) {
		state = "...";
		state_rgb = C_TITLE;
	} else if (kind == MENU_REMEMBER) {
		state = v->remember ? "on" : "off";
		state_rgb = v->remember ? C_GOOD : row == v->sel ? C_TITLE : C_DIM;
	} else if (kind == MENU_PROFILE && row == v->current) {
		state = "in use";
		state_rgb = C_GOOD;
	}
	text_cut(p, MENU_W, &font_body, M_PAD + 4, base, rgb, what,
		 MENU_W - 2 * M_PAD - 80);
	text_right(p, base - 1, state_rgb, state);
}

int draw_menu(uint32_t *p, const struct menu_view *v)
{
	int h = menu_height(v), x, y, i, first = menu_first(v), shown = menu_shown(v);
	const char *s = v->note, *next;
	char line[sizeof(v->note)];

	for (y = 0; y < h; y++) {
		uint32_t c = blend(abgr(M_TOP), M_BOTTOM, y * 255 / (h - 1));

		for (x = 0; x < MENU_W; x++)
			p[y * MENU_W + x] = c;
	}
	box(p, 0, 0, MENU_W, 2, M_EDGE);
	box(p, 0, h - 2, MENU_W, 2, M_EDGE);
	box(p, 0, 0, 2, h, M_EDGE);
	box(p, MENU_W - 2, 0, 2, h, M_EDGE);

	text(p, MENU_W, &font_body, M_PAD, 34, C_TITLE, "VitaSync Cast");
	text(p, MENU_W, &font_small, M_PAD, 63, 0x9CC8FF, v->count ? "Controls" : "Menu");
	if (v->count > shown) {		/* where in the list this is */
		int track = shown * M_ROW, bar = track * shown / v->count;

		box(p, MENU_W - 9, M_HEAD, 3, track, M_BOTTOM);
		box(p, MENU_W - 9, M_HEAD + (track - bar) * first / (v->count - shown), 3, bar,
		    M_EDGE);
	}
	for (i = 0; i < menu_rows(v); i++)
		menu_row(p, v, i);
	if (v->count)
		box(p, M_PAD, M_HEAD + shown * M_ROW + M_GAP / 2, MENU_W - 2 * M_PAD, 1, M_EDGE);

	y = menu_row_y(v, menu_rows(v) - 1) + M_ROW + 8;
	for (i = 0; *s && i < M_NOTE_LINES; i++, s = next) {
		int n = wrap(s, MENU_W - 2 * M_PAD, &next);

		memcpy(line, s, n);
		line[n] = 0;
		text(p, MENU_W, &font_small, M_PAD, y + 16, v->note_bad ? C_WARN : C_TEXT, line);
		y += M_NOTE_LINE;
	}

	y = h - 15;
	if (menu_row_kind(v, v->sel) == MENU_SIZE ||
	    menu_row_kind(v, v->sel) == MENU_METER) {
		text(p, MENU_W, &font_small, M_PAD + 4, y, 0x9CB8F0, "< >");
		text(p, MENU_W, &font_small, M_PAD + 14 + text_width(&font_small, "< >"), y, C_DIM,
		     "change");
	} else {
		button(p, M_PAD + 8, y - 5, 0, 0x9CB8F0);
		text(p, MENU_W, &font_small, M_PAD + 24, y, C_DIM, "choose");
	}
	x = MENU_W - M_PAD - text_width(&font_small, "close");
	text(p, MENU_W, &font_small, x, y, C_DIM, "close");
	button(p, x - 16, y - 5, 1, 0xF08C84);
	return h;
}

int menu_row_at(const struct menu_view *v, int x, int y)
{
	int h = menu_height(v), i;

	x -= MENU_X;
	y -= menu_top(h);
	if (x < 0 || x >= MENU_W || y < 0 || y >= h)
		return MENU_OUTSIDE;
	for (i = 0; i < menu_rows(v); i++) {
		int top = menu_row_y(v, i);

		if (top >= 0 && y >= top && y < top + M_ROW)
			return i;
	}
	return MENU_BLANK;
}

int menu_arrow_at(int x)
{
	x -= MENU_X;
	return abs(x - M_SMALLER) <= 30 ? -1 : abs(x - M_LARGER) <= 30;
}

/* ---- The front screen's zones ---- */

#define Z_PAD		10	/* from the tag's side to its text */

int draw_zone_tag(uint32_t *p, const char *label, int max)
{
	int w = text_width(&font_small, label) + 2 * Z_PAD;

	if (max > ZONE_TAG_W)
		max = ZONE_TAG_W;
	if (w > max)
		w = max;
	fill(p, ZONE_TAG_W, 0, 0, w, ZONE_TAG_H, M_EDGE);
	fill(p, ZONE_TAG_W, 2, 2, w - 4, ZONE_TAG_H - 4, M_BOTTOM);
	text_cut(p, ZONE_TAG_W, &font_small, Z_PAD, 21, C_TITLE, label, w - 2 * Z_PAD);
	return w;
}

void draw_zone_frame(uint32_t *fb, int pitch, int x, int y, int w, int h)
{
	fill(fb, pitch, x, y, w, 2, M_EDGE);
	fill(fb, pitch, x, y + h - 2, w, 2, M_EDGE);
	fill(fb, pitch, x, y, 2, h, M_EDGE);
	fill(fb, pitch, x + w - 2, y, 2, h, M_EDGE);
}

/* ---- Pairing ---- */

/* s at twice the font's size (each pixel of the glyph made 2 x 2). */
static void text_double(uint32_t *fb, int pitch, const struct font *f, int x, int y,
			uint32_t rgb, const char *s)
{
	for (; *s; s++) {
		const struct glyph *g = glyph(f, *s);
		const uint8_t *src = f->bits + g->off;
		int gx = x + 2 * g->x, gy = y + 2 * g->y, i, j;

		for (j = 0; j < 2 * g->h; j++) {
			uint32_t *row;

			if (gy + j < 0 || gy + j >= H)
				continue;
			row = fb + (gy + j) * pitch;
			for (i = 0; i < 2 * g->w; i++) {
				unsigned int a = src[(j / 2) * g->w + i / 2];

				if (a && gx + i >= 0 && gx + i < W)
					row[gx + i] = blend(row[gx + i], rgb, a);
			}
		}
		x += 2 * g->adv;
	}
}

static int text_double_width(const struct font *f, const char *s)
{
	return 2 * text_width(f, s);
}

void draw_pair_screen(uint32_t *fb, int pitch, const struct draw_pair *p,
		      const struct draw_status *st)
{
	const struct look *l = &looks[SCREEN_WAITING];
	char line[96];

	gradient(fb, pitch, l->top, l->bottom);
	text_centred(fb, pitch, &font_title, 92, C_TITLE, "VitaSync Cast");
	switch (p->kind) {
	case DRAW_PAIR_CODE:
		text_centred(fb, pitch, &font_body, 148, l->accent, "Pairing with a PC over Wi-Fi");
		text_double(fb, pitch, &font_title, (W - text_double_width(&font_title, p->code)) / 2,
			    262, C_TITLE, p->code);
		text_centred(fb, pitch, &font_body, 330, C_TEXT, "Type this code on the PC.");
		snprintf(line, sizeof(line), "Asked by %.31s", p->name);
		text_centred(fb, pitch, &font_small, 370, l->dim, line);
		break;
	case DRAW_PAIR_ASK: {
		static const char yes[] = "Pair", no[] = "Don't pair";
		int wy = text_width(&font_body, yes), wn = text_width(&font_body, no);
		int gap = 80, x = (W - (34 + wy + gap + 34 + wn)) / 2;

		snprintf(line, sizeof(line), "Pair with %.31s?", p->name);
		text_centred(fb, pitch, &font_body, 148, l->accent, line);
		text_centred(fb, pitch, &font_small, 240, C_TEXT,
			     "The code typed on the PC matched. Once paired, it can cast to this");
		text_centred(fb, pitch, &font_small, 266, C_TEXT,
			     "Vita over Wi-Fi, and the Vita's controls work on it.");
		button_sized(fb, pitch, x + 12, 330 - 8, 0, 0x9CB8F0, 2);
		text(fb, pitch, &font_body, x + 34, 330, C_TITLE, yes);
		x += 34 + wy + gap;
		button_sized(fb, pitch, x + 12, 330 - 8, 1, 0xF08C84, 2);
		text(fb, pitch, &font_body, x + 34, 330, C_TITLE, no);
		break;
	}
	case DRAW_PAIR_DONE:
		snprintf(line, sizeof(line), "Paired with %.31s", p->name);
		text_centred(fb, pitch, &font_body, 148, 0x9CE8B0, line);
		text_centred(fb, pitch, &font_small, 268, C_TEXT,
			     "It can now cast to this Vita over Wi-Fi.");
		break;
	default:
		text_centred(fb, pitch, &font_body, 148, 0xFFC870, "Pairing failed");
		text_centred(fb, pitch, &font_small, 268, C_TEXT, p->why ? p->why : "");
		break;
	}
	rule(fb, pitch, RULE_Y);
	if (st)
		status_row(fb, pitch, st);
	footer(fb, pitch, l->dim);
}
