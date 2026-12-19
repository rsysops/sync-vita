#ifndef ZONES_H
#define ZONES_H

#include <stdint.h>
#include "cast_proto.h"

/* The front screen's corner zones (CAST_SRC_FRONT_UL ..): a finger that
 * comes down in one presses that control; the rest of the screen stays the
 * PC's touchscreen. A zone mapped to nothing isn't there. Plain C, no Vita
 * calls: testing/zones_test.py runs it on the PC. The input thread tracks
 * the fingers, the decoder thread draws. */

#define ZONES		4	/* UL, UR, LL, LR: the order of CAST_SRC_FRONT_UL .. */
#define ZONE_FINGERS	8	/* as SCE_TOUCH_MAX_REPORT */
#define ZONE_W		1920	/* the front panel's units */
#define ZONE_H		1088

/* A finger's role, or the zone (0 to 3) it came down in. */
#define ZONE_SCREEN	-1
#define ZONE_ASIDE	-2	/* it does nothing until it's lifted */

struct zone_point {
	uint8_t id;		/* the panel's: the same while the finger is down */
	int16_t x, y;
};

struct zone_state {
	int n;
	struct { uint8_t id; int8_t role; } f[ZONE_FINGERS];
};

/* The zones' size, in % of the screen's width and height. */
int zones_size(const struct cast_input_map *m);

/* The zone at a point of the panel, or ZONE_SCREEN. */
int zone_at(const struct cast_input_map *m, int x, int y);

/* The fingers now down. Each keeps the role it had when it came down,
 * wherever it goes. Returns the zones held, bit 0 UL; *screen: which of p
 * are the screen's, bit 0 the first. */
unsigned int zones_track(struct zone_state *s, const struct cast_input_map *m,
			 const struct zone_point *p, int n, unsigned int *screen);

/* The menu or the keyboard closed: the fingers down now do nothing until
 * they're lifted, but for one that holds or pauses the gyro. Returns how
 * many are set aside. */
int zones_set_aside(struct zone_state *s, const struct cast_input_map *m,
		    const struct zone_point *p, int n);

/* What a map's entry does, in a few letters ("L2", "Ctrl+C"). */
#define ZONE_LABEL	32
void zone_label(const struct cast_map_entry *e, char label[ZONE_LABEL]);

/* Draws the zones over a picture (VIDEO_WIDTH x VIDEO_HEIGHT, A8B8G8R8) for
 * ZONES_SHOW_US after each new map, or as long as keep is set: gen changes
 * with the map, now_us is the time. It only writes to fb: reading video memory back is slow. Returns
 * whether they show. */
#define ZONES_SHOW_US	(3 * 1000 * 1000)
int zones_paint(uint32_t *fb, int pitch, const struct cast_input_map *m,
		unsigned int gen, uint64_t now_us, int keep);

#endif
