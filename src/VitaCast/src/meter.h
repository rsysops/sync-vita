#ifndef METER_H
#define METER_H

#include <stddef.h>
#include <stdint.h>

/* Pictures a second and how late they are, for the label at the top right
 * of a cast (the menu's "FPS and latency" row). Plain C, no Vita calls:
 * testing/meter_test.py runs it on the PC.
 *
 * Each picture's lag has three parts:
 *   the PC's      from the grab of its screen to the send; vitactl.py times
 *                 it and sends it each second (CAST_MSG_PC_DELAY);
 *   the transfer  from the send to the whole picture in the app. The two
 *                 clocks don't know each other: the fastest arrival is the
 *                 reference, and counts as the link's shortest trip;
 *   the Vita's    from there to the vblank that shows it.
 * What happens on the PC before the grab isn't in it. */

enum meter_mode { METER_OFF, METER_SHORT, METER_DETAIL, METER_MODES };

#define METER_PERIOD_US	(1000 * 1000)	/* the label changes this often */
#define METER_PC_US	(3 * 1000 * 1000)	/* the PC's part is too old after this */
#define METER_TEXT	24

/* Reader thread: the access unit in queue slot slot is whole. sent_us: the
 * PC's clock when it left; trip_us: the link's shortest trip; fresh: the
 * first of a stream. Before the decoder can take the slot. */
void meter_arrived(unsigned int slot, uint64_t sent_us, uint64_t now_us,
		   unsigned int trip_us, int fresh);

/* The same thread: CAST_MSG_PC_DELAY. */
void meter_pc_delay(unsigned int tenth_ms);

/* Decoder thread: the unit in slot is taken, and gets this pts. */
void meter_taken(unsigned int slot, uint64_t pts);

/* The same thread: the picture of the unit pts was set at now_us, to be on
 * screen at shown_us. replaced: the one set before it never got there. */
void meter_shown(uint64_t pts, uint64_t now_us, uint64_t shown_us, int replaced);

/* The same thread: the label, "60|105" or "60|40:5:60" (PC, transfer, Vita,
 * in ms); without the PC's part "60|>65" or "60|?:5:60". Empty when off,
 * and in a stream's first second. */
void meter_text(enum meter_mode mode, char *s, size_t size);

/* The same thread: draws it over a picture (VIDEO_WIDTH x VIDEO_HEIGHT,
 * A8B8G8R8). It only writes to fb. */
void meter_paint(uint32_t *fb, int pitch, enum meter_mode mode);

#endif
