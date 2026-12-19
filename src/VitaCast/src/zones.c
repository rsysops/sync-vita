/* The front screen's corner zones: see zones.h. */
#include <stdio.h>
#include <string.h>
#include "draw.h"
#include "video.h"
#include "zones.h"

static const struct cast_map_entry *entry(const struct cast_input_map *m, int zone)
{
	return &m->entry[CAST_SRC_FRONT_UL + zone];
}

int zones_size(const struct cast_input_map *m)
{
	int size = entry(m, 0)->size;	/* the same in the four */

	if (!size)
		return CAST_ZONE_SIZE;
	return size < CAST_ZONE_MIN ? CAST_ZONE_MIN : size > CAST_ZONE_MAX ? CAST_ZONE_MAX : size;
}

int zone_at(const struct cast_input_map *m, int x, int y)
{
	int w = ZONE_W * zones_size(m) / 100, h = ZONE_H * zones_size(m) / 100;
	int left = x < w, right = x >= ZONE_W - w, top = y < h, bottom = y >= ZONE_H - h;
	int zone;

	if (!(left || right) || !(top || bottom))
		return ZONE_SCREEN;
	zone = (top ? 0 : 2) + (left ? 0 : 1);
	return entry(m, zone)->kind == CAST_T_NONE ? ZONE_SCREEN : zone;
}

static int known(const struct zone_state *s, uint8_t id, int8_t *role)
{
	int i;

	for (i = 0; i < s->n; i++) {
		if (s->f[i].id == id) {
			*role = s->f[i].role;
			return 1;
		}
	}
	return 0;
}

unsigned int zones_track(struct zone_state *s, const struct cast_input_map *m,
			 const struct zone_point *p, int n, unsigned int *screen)
{
	struct zone_state now;
	unsigned int on = 0;
	int i;

	*screen = 0;
	now.n = n < ZONE_FINGERS ? n : ZONE_FINGERS;
	for (i = 0; i < now.n; i++) {
		int8_t role;

		if (!known(s, p[i].id, &role))
			role = (int8_t)zone_at(m, p[i].x, p[i].y);
		now.f[i].id = p[i].id;
		now.f[i].role = role;
		if (role >= 0)
			on |= 1u << role;
		else if (role == ZONE_SCREEN)
			*screen |= 1u << i;
	}
	*s = now;
	return on;
}

int zones_set_aside(struct zone_state *s, const struct cast_input_map *m,
		    const struct zone_point *p, int n)
{
	int i, aside = 0;

	s->n = n < ZONE_FINGERS ? n : ZONE_FINGERS;
	for (i = 0; i < s->n; i++) {
		int zone = zone_at(m, p[i].x, p[i].y);
		int gyro = zone >= 0 && (entry(m, zone)->kind == CAST_T_GYRO_HOLD ||
					 entry(m, zone)->kind == CAST_T_GYRO_PAUSE);

		s->f[i].id = p[i].id;
		s->f[i].role = (int8_t)(gyro ? zone : ZONE_ASIDE);
		aside += !gyro;
	}
	return aside;
}

/* ---- Labels ---- */

/* A key by its place on a US keyboard (HID usage), as in the PC's map. */
static void key_label(uint8_t usage, char *s, size_t size)
{
	static const struct { uint8_t usage; const char *name; } names[] = {
		{0x27, "0"}, {0x28, "Enter"}, {0x29, "Esc"}, {0x2A, "Backspace"},
		{0x2B, "Tab"}, {0x2C, "Space"}, {0x2D, "-"}, {0x2E, "="}, {0x2F, "["},
		{0x30, "]"}, {0x31, "\\"}, {0x33, ";"}, {0x34, "'"}, {0x35, "`"},
		{0x36, ","}, {0x37, "."}, {0x38, "/"}, {0x39, "Caps Lock"},
		{0x46, "Print"}, {0x47, "Scroll Lock"}, {0x48, "Pause"}, {0x49, "Insert"},
		{0x4A, "Home"}, {0x4B, "Page Up"}, {0x4C, "Delete"}, {0x4D, "End"},
		{0x4E, "Page Down"}, {0x4F, "Right"}, {0x50, "Left"}, {0x51, "Down"},
		{0x52, "Up"}, {0x53, "Num Lock"}, {0x64, "<"}, {0x65, "Menu"},
		{0x7F, "Mute"}, {0x80, "Volume +"}, {0x81, "Volume -"},
	};
	static const char keypad[] = "/*-+\n1234567890.";	/* 0x54 ..; \n: Enter */
	unsigned int i;

	if (usage >= 0x04 && usage <= 0x1D) {
		snprintf(s, size, "%c", 'A' + usage - 0x04);
	} else if (usage >= 0x1E && usage <= 0x26) {
		snprintf(s, size, "%c", '1' + usage - 0x1E);
	} else if (usage >= 0x3A && usage <= 0x45) {
		snprintf(s, size, "F%d", usage - 0x39);
	} else if (usage == 0x58) {
		snprintf(s, size, "Num Enter");
	} else if (usage >= 0x54 && usage <= 0x63) {
		snprintf(s, size, "Num %c", keypad[usage - 0x54]);
	} else {
		for (i = 0; i < sizeof(names) / sizeof(names[0]); i++)
			if (names[i].usage == usage)
				break;
		snprintf(s, size, "%s", i < sizeof(names) / sizeof(names[0]) ? names[i].name : "Key");
	}
}

void zone_label(const struct cast_map_entry *e, char label[ZONE_LABEL])
{
	static const char *const pad[16] = {
		"Cross", "Circle", "C", "Triangle", "Square", "Z", "L1", "R1", "L2", "R2",
		"SELECT", "START", "PS", "L3", "R3", "Touchpad",
	};
	static const char *const hat[4] = {"Up", "Right", "Down", "Left"};
	static const char *const mods[4] = {"Ctrl+", "Shift+", "Alt+", "Super+"};
	size_t n = 0;
	int i;

	label[0] = 0;
	switch (e->kind) {
	case CAST_T_PAD:
		snprintf(label, ZONE_LABEL, "%s", pad[e->code & 15]);
		break;
	case CAST_T_HAT:
		snprintf(label, ZONE_LABEL, "%s", hat[e->code & 3]);
		break;
	case CAST_T_MOUSE:
		snprintf(label, ZONE_LABEL, "%s", e->code & CAST_MOUSE_LEFT ? "Left click" :
			 e->code & CAST_MOUSE_RIGHT ? "Right click" : "Middle click");
		break;
	case CAST_T_KEY:
		for (i = 0; i < 4; i++)		/* left or right, the same name */
			if ((e->mods | e->mods >> 4) & 1u << i)
				n += (size_t)snprintf(label + n, ZONE_LABEL - n, "%s", mods[i]);
		if (e->code)
			key_label(e->code, label + n, ZONE_LABEL - n);
		else if (n)
			label[n - 1] = 0;	/* modifiers alone: no "+" after */
		break;
	case CAST_T_KEYBOARD:
		snprintf(label, ZONE_LABEL, "Keyboard");
		break;
	case CAST_T_GYRO_PAUSE:
		snprintf(label, ZONE_LABEL, "Gyro off");
		break;
	case CAST_T_GYRO_HOLD:
		snprintf(label, ZONE_LABEL, "Gyro");
		break;
	default:
		break;
	}
}

/* ---- Drawing (decoder thread) ---- */

int zones_paint(uint32_t *fb, int pitch, const struct cast_input_map *m,
		unsigned int gen, uint64_t now_us, int keep)
{
	static uint32_t tag[ZONES][ZONE_TAG_W * ZONE_TAG_H];
	static int tag_w[ZONES];	/* 0: no such zone */
	static int size;
	static unsigned int seen;
	static uint64_t until;
	int i, y;

	if (gen != seen) {
		seen = gen;
		until = now_us + ZONES_SHOW_US;
		size = zones_size(m);
		for (i = 0; i < ZONES; i++) {
			char label[ZONE_LABEL];

			zone_label(entry(m, i), label);
			tag_w[i] = label[0] ? draw_zone_tag(tag[i], label,
							     VIDEO_WIDTH * size / 100 - 8) : 0;
		}
	}
	if (now_us >= until)
		until = 0;
	if (!(until || keep) || !(tag_w[0] | tag_w[1] | tag_w[2] | tag_w[3]))
		return 0;
	for (i = 0; i < ZONES; i++) {
		int w = VIDEO_WIDTH * size / 100, h = VIDEO_HEIGHT * size / 100;
		int x0 = i & 1 ? VIDEO_WIDTH - w : 0, y0 = i & 2 ? VIDEO_HEIGHT - h : 0;

		if (!tag_w[i])
			continue;
		draw_zone_frame(fb, pitch, x0, y0, w, h);
		x0 += (w - tag_w[i]) / 2;
		y0 += (h - ZONE_TAG_H) / 2;
		for (y = 0; y < ZONE_TAG_H; y++)
			memcpy(fb + (y0 + y) * pitch + x0, tag[i] + y * ZONE_TAG_W, tag_w[i] * 4);
	}
	return 1;
}
