/* The idle screen's pixels: see draw.h. */
#include <math.h>
#include <stddef.h>
#include <string.h>
#include "draw.h"
#include "font.h"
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
#define C_CMD		0xE8ECF2
#define C_RULE		0x50545C
#define C_SPIN		0xE8ECF4

struct look {
	uint32_t top, bottom;	/* the background's gradient */
	uint32_t accent;	/* the state line */
	const char *state;
	const char *detail;	/* under the spinner, unless the caller gives one */
	int hints;		/* the commands to start a cast */
};

static const struct look looks[] = {
	[SCREEN_WAITING] = {
		0x3A3B40, 0x1C1D21, 0x9CC8FF, "Waiting for the PC",
		"Start a cast on the PC to see its screen here.", 1,
	},
	[SCREEN_STOPPED] = {
		0x3A3B40, 0x1C1D21, 0xD0D4DC, "The cast stopped",
		"Waiting for the next one.", 1,
	},
	[SCREEN_LOST] = {
		0x3A3B40, 0x1C1D21, 0xFFC870, "No picture for 2 s",
		"Is vitactl.py cast still running on the PC?", 1,
	},
	/* Dark blue and dark red, as these screens were before (README). */
	[SCREEN_NO_PLUGIN] = {
		0x003060, 0x001228, 0xFFD080, "No cast in the VitaSync plugin",
		NULL, 0,
	},
	[SCREEN_FAILED] = {
		0x5C0808, 0x260000, 0xFF9C9C, "Setup failed",
		NULL, 0,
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

void draw_screen(uint32_t *fb, int pitch, enum screen_kind kind, const char *detail)
{
	static const char *const cmds[][2] = {
		{"vitactl.py cast start", "the whole screen"},
		{"vitactl.py cast start 1280x720+0+0", "an area"},
		{"vitactl.py cast start movie.mkv", "a video file"},
		{"vitactl.py cast stop", "end the cast"},
	};
	const struct look *l = &looks[kind];
	const char *version = "VitaSync Cast " APP_VERSION;
	int i, y;

	gradient(fb, pitch, l->top, l->bottom);
	text_centred(fb, pitch, &font_title, 92, C_TITLE, "VitaSync Cast");
	text_centred(fb, pitch, &font_body, 148, l->accent, l->state);
	if (!detail)
		detail = l->detail;
	if (detail)
		text_centred(fb, pitch, &font_small, 268, C_TEXT, detail);

	y = 316;
	if (l->hints) {
		text(fb, pitch, &font_small, CMD_X - 20, y, C_DIM, "On the PC:");
		for (i = 0; i < (int)(sizeof(cmds) / sizeof(cmds[0])); i++) {
			y += 34;
			text(fb, pitch, &font_mono, CMD_X, y, C_CMD, cmds[i][0]);
			text(fb, pitch, &font_small, WHAT_X, y, C_DIM, cmds[i][1]);
		}
	} else if (kind == SCREEN_NO_PLUGIN) {
		text(fb, pitch, &font_small, CMD_X - 20, y, C_TEXT,
		     "The VitaSync plugin must be build 153 or newer, loaded at boot:");
		text(fb, pitch, &font_small, CMD_X - 20, y + 30, C_TEXT,
		     "on the PC, vitactl.py status shows its build.");
		text(fb, pitch, &font_small, CMD_X - 20, y + 74, C_DIM,
		     "Without it, the app plays a test file, if there is one:");
		text(fb, pitch, &font_mono, CMD_X, y + 104, C_CMD,
		     "ux0:data/VitaSyncCast/test.h264");
	} else if (kind == SCREEN_FAILED) {
		text(fb, pitch, &font_small, CMD_X - 20, y, C_TEXT, "More in the app's log:");
		text(fb, pitch, &font_mono, CMD_X, y + 30, C_CMD,
		     "ux0:data/VitaSyncCast/log.txt");
	}

	rule(fb, pitch, 480);
	text(fb, pitch, &font_small, MARGIN, 516, C_DIM, "PS: LiveArea");
	text_centred(fb, pitch, &font_small, 516, C_DIM, "Hold START + SELECT for 1 s to quit");
	text(fb, pitch, &font_small, W - MARGIN - text_width(&font_small, version), 516,
	     C_DIM, version);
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
		int x, y;

		level = 0.15f + 0.85f * level * level * level;
		for (y = (int)(dy0 - DOT_R - 1); y <= (int)(dy0 + DOT_R + 1); y++) {
			for (x = (int)(dx0 - DOT_R - 1); x <= (int)(dx0 + DOT_R + 1); x++) {
				float ddx = x + 0.5f - dx0, ddy = y + 0.5f - dy0;
				float cover = DOT_R + 0.5f - sqrtf(ddx * ddx + ddy * ddy);

				if (cover <= 0)
					continue;
				if (cover > 1)
					cover = 1;
				fb[y * pitch + x] = blend(fb[y * pitch + x], C_SPIN,
							  (unsigned int)(cover * level * 255));
			}
		}
	}
}
