#ifndef FONT_H
#define FONT_H

#include <stdint.h>

/* Anti-aliased fonts for the idle screen (draw.c): printable ASCII only,
 * glyphs as 8-bit alpha. Data in font_data.c, made by tools/make_font.py. */

#define FONT_FIRST	0x20
#define FONT_LAST	0x7E

struct glyph {
	uint32_t off;		/* into the font's bits */
	uint8_t w, h;		/* the bitmap; 0 for a space */
	int8_t x, y;		/* its top left, from the pen on the baseline */
	uint8_t adv;		/* how far the pen moves */
};

struct font {
	const struct glyph *g;	/* FONT_FIRST..FONT_LAST */
	const uint8_t *bits;
	int ascent;		/* baseline below the top of a line */
	int height;		/* ascent + descent */
};

extern const struct font font_title, font_body, font_mono, font_small;

#endif
