/* Pictures a second and lag: see meter.h. */
#include <stdio.h>
#include <string.h>
#include "draw.h"
#include "meter.h"
#include "video.h"

#define SLOTS		8	/* at least live.c's AU_SLOTS */
#define UNITS		32	/* units remembered: more than the decoder holds */
/* The reference gives way by 100 us a second, more than two clocks drift
 * apart: else a PC's clock that runs slow would make the transfer grow for
 * ever. The next fast arrival puts it back. */
#define DRIFT		10000
#define EDGE		8	/* from the label to the screen's edges */

/* Reader -> decoder: written before the slot is handed over. */
static struct {
	uint64_t sent, arrived;
	unsigned int trip;
	int fresh;
} slots[SLOTS];

/* 32 bits each, so written at once. */
static volatile uint32_t pc_tenths, pc_count;

/* Decoder thread only, from here. */
static struct {
	uint64_t pts, arrived;
	unsigned int transfer;
} units[UNITS];

static int have_ref;
static int64_t ref;		/* the Vita's clock less the PC's, and the shortest trip */
static uint64_t ref_at;		/* until when it gave way */

static uint64_t period_at;	/* 0: no picture yet */
static struct period {
	uint64_t us;		/* 0: not over */
	unsigned int pictures, timed;
	uint64_t transfer, vita;	/* sums over the timed ones */
} cur, before;			/* this one, and the one before it */
static struct {			/* the last one set: counted once it's seen */
	int set, timed;
	unsigned int transfer, vita;
} last;

static uint32_t pc_seen;	/* pc_count when it last changed */
static uint64_t pc_at;

static struct {			/* the last two periods', for the label */
	int valid, pc_known;
	unsigned int fps, pc, transfer, vita;
} out;

void meter_arrived(unsigned int slot, uint64_t sent_us, uint64_t now_us,
		   unsigned int trip_us, int fresh)
{
	slot %= SLOTS;
	slots[slot].sent = sent_us;
	slots[slot].arrived = now_us;
	slots[slot].trip = trip_us;
	slots[slot].fresh = fresh;
}

void meter_pc_delay(unsigned int tenth_ms)
{
	pc_tenths = tenth_ms;
	__sync_synchronize();
	pc_count++;
}

static void restart(void)
{
	have_ref = 0;
	period_at = 0;
	memset(&cur, 0, sizeof(cur));
	memset(&before, 0, sizeof(before));
	last.set = 0;
	pc_at = 0;
	pc_seen = pc_count;	/* the PC's part before this is another cast's */
	out.valid = 0;
}

void meter_taken(unsigned int slot, uint64_t pts)
{
	uint64_t arrived, gone;
	int64_t offset;

	slot %= SLOTS;
	if (slots[slot].fresh)
		restart();
	arrived = slots[slot].arrived;
	offset = (int64_t)(arrived - slots[slot].sent);
	if (!have_ref) {
		have_ref = 1;
		ref = offset;
		ref_at = arrived;
	}
	gone = arrived > ref_at ? (arrived - ref_at) / DRIFT : 0;
	ref += (int64_t)gone;
	ref_at += gone * DRIFT;
	if (offset < ref)
		ref = offset;

	units[pts % UNITS].pts = pts;
	units[pts % UNITS].arrived = arrived;
	units[pts % UNITS].transfer = (unsigned int)(offset - ref) + slots[slot].trip;
}

static unsigned int ms(uint64_t us)
{
	return (unsigned int)((us + 500) / 1000);
}

static void end_period(uint64_t now)
{
	unsigned int timed = cur.timed + before.timed;
	uint64_t us;

	cur.us = now - period_at;
	us = cur.us + before.us;
	out.valid = before.us && timed;
	out.fps = (unsigned int)(((cur.pictures + before.pictures) * 1000000ull + us / 2) / us);
	if (timed) {
		out.transfer = ms((cur.transfer + before.transfer) / timed);
		out.vita = ms((cur.vita + before.vita) / timed);
	}
	out.pc_known = pc_at && now - pc_at < METER_PC_US;
	out.pc = (pc_tenths + 5) / 10;
	period_at = now;
	before = cur;
	memset(&cur, 0, sizeof(cur));
}

void meter_shown(uint64_t pts, uint64_t now_us, uint64_t shown_us, int replaced)
{
	if (pc_count != pc_seen) {
		pc_seen = pc_count;
		pc_at = now_us;
	}
	if (!period_at)
		period_at = now_us;
	if (last.set && !replaced) {
		cur.pictures++;
		if (last.timed) {
			cur.timed++;
			cur.transfer += last.transfer;
			cur.vita += last.vita;
		}
	}
	if (now_us - period_at >= METER_PERIOD_US)
		end_period(now_us);
	last.set = 1;
	last.timed = units[pts % UNITS].pts == pts && shown_us > units[pts % UNITS].arrived;
	if (last.timed) {
		last.transfer = units[pts % UNITS].transfer;
		last.vita = (unsigned int)(shown_us - units[pts % UNITS].arrived);
	}
}

void meter_text(enum meter_mode mode, char *s, size_t size)
{
	s[0] = 0;
	if (mode == METER_OFF || !out.valid)
		return;
	if (mode == METER_SHORT && out.pc_known)
		snprintf(s, size, "%u|%u", out.fps, out.pc + out.transfer + out.vita);
	else if (mode == METER_SHORT)
		snprintf(s, size, "%u|>%u", out.fps, out.transfer + out.vita);
	else if (out.pc_known)
		snprintf(s, size, "%u|%u:%u:%u", out.fps, out.pc, out.transfer, out.vita);
	else
		snprintf(s, size, "%u|?:%u:%u", out.fps, out.transfer, out.vita);
}

void meter_paint(uint32_t *fb, int pitch, enum meter_mode mode)
{
	static uint32_t tag[ZONE_TAG_W * ZONE_TAG_H];
	static char drawn[METER_TEXT];
	static int w;
	char now[METER_TEXT];
	int y;

	meter_text(mode, now, sizeof(now));
	if (!now[0])
		return;
	if (strcmp(now, drawn)) {
		strcpy(drawn, now);
		w = draw_zone_tag(tag, now, ZONE_TAG_W);
	}
	for (y = 0; y < ZONE_TAG_H; y++)
		memcpy(fb + (EDGE + y) * pitch + VIDEO_WIDTH - EDGE - w, tag + y * ZONE_TAG_W,
		       w * 4);
}
