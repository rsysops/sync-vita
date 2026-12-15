/* Where a cast picture's time goes: see timing.h. */
#include "timing.h"

#ifdef TIMING_PROBE
#include <psp2/display.h>
#include <psp2/kernel/threadmgr.h>
#include <stdio.h>
#include <string.h>
#include "log.h"
#include "video.h"

#define SLOTS		8	/* at least live.c's AU_SLOTS */
#define UNITS		32	/* units remembered: more than the decoder holds */
#define PERIOD_US	(10 * 1000 * 1000)
#define VBLANK_US	16683	/* 59.94 Hz */
/* From a vblank to the scan of the middle row: half a refresh, the panel's
 * own timing being unknown. */
#define MID_US		(VBLANK_US / 2)

/* VBLANK and TOTAL: to the vblank that shows the picture. MID and
 * TOTAL_MID: half a refresh more, to the scan of the middle row. */
enum { QUEUE, COPY, DECODE, HELD, EARLY, VBLANK, TOTAL, MID, TOTAL_MID, STEPS };

static struct {
	uint64_t arrived;
	unsigned int queued;
} slots[SLOTS];

static struct {
	uint64_t pts, arrived, taken, t0, t1;
} units[UNITS];

/* Decoder thread only. */
static struct {
	unsigned int pictures, taken, queued, waiting, waiting_max;
	unsigned int gaps[5], gap_max;	/* between two arrivals */
	uint64_t sum[STEPS];
	unsigned int max[STEPS];
} st;
static uint64_t period_start;

/* When the display last started a vblank, low 32 bits of the process time:
 * a 64-bit value isn't written at once. */
static volatile uint32_t vblank_at;
static SceUID vblank_thread = -1, log_thread = -1;
/* A report, for log_thread to write. */
static char lines[4][384];
static volatile int lines_ready;

/* testing/loop_latency.py's marker: a square in the picture's top left
 * corner, one half white and the other black, then the other way round.
 * Two opposite halves, so that no ordinary picture is taken for it. With
 * --middle, at the left of the middle row instead: seen there half a refresh
 * after the vblank. What changes when a picture becomes ready within a
 * refresh shows there, not in the top rows, which are scanned first. */
#define MARKER_Y	32
#define MARKER_MID_Y	(VIDEO_HEIGHT / 2)
#define MARKER_LEFT_X	16
#define MARKER_RIGHT_X	48
#define MARKER_WHITE	180
#define MARKER_BLACK	75
#define MARKER_BUTTON	(1u << 2)	/* BTN_C */
/* Flips at each vblank, so that testing/loop_latency.py --sync can time its
 * pictures on the Vita's refresh. No default control gives it. */
#define VBLANK_BUTTON	(1u << 5)	/* BTN_Z */

static volatile uint16_t marker_set;	/* for the picture set last */
static volatile uint16_t marker_seen;	/* for the one on screen */
static volatile int marker_mid;		/* the marker is in the middle row */
static volatile uint16_t vblank_flip;	/* VBLANK_BUTTON, flipped at each vblank */

static int marker_at(const uint32_t *pixels, unsigned int pitch, unsigned int y,
		     int *found)
{
	const uint32_t *line = pixels + y * pitch;
	unsigned int left = (line[MARKER_LEFT_X] >> 8) & 0xFF;	/* green */
	unsigned int right = (line[MARKER_RIGHT_X] >> 8) & 0xFF;

	*found = (left > MARKER_WHITE && right < MARKER_BLACK) ||
		 (right > MARKER_WHITE && left < MARKER_BLACK);
	return left > MARKER_WHITE && right < MARKER_BLACK;
}

static uint16_t marker_read(const uint32_t *pixels, unsigned int pitch)
{
	int found, on = marker_at(pixels, pitch, MARKER_Y, &found);

	if (found) {
		marker_mid = 0;
	} else {
		on = marker_at(pixels, pitch, MARKER_MID_Y, &found);
		if (found)
			marker_mid = 1;
	}
	return on ? MARKER_BUTTON : 0;
}

uint16_t timing_buttons(void)
{
	return marker_seen | vblank_flip;
}

static int vblank_main(SceSize args, void *argp)
{
	(void)args;
	(void)argp;
	for (;;) {		/* the app's exit ends it */
		uint16_t latched;

		sceDisplayWaitVblankStart();
		vblank_at = (uint32_t)now_us();
		vblank_flip ^= VBLANK_BUTTON;
		latched = marker_set;	/* it has just reached the screen */
		if (!marker_mid) {
			marker_seen = latched;
			continue;
		}
		sceKernelDelayThread(MID_US);
		marker_seen = latched;
	}
	return 0;
}

static int log_main(SceSize args, void *argp)
{
	(void)args;
	(void)argp;
	for (;;) {
		sceKernelDelayThread(100 * 1000);
		if (lines_ready) {
			/* Not from the decoder: the memory card can keep a
			 * write waiting for longer than its queue lasts. */
			log_line("%s", lines[0]);
			log_line("%s", lines[1]);
			log_line("%s", lines[2]);
			log_line("%s", lines[3]);
			lines_ready = 0;
		}
	}
	return 0;
}

void timing_arrived(unsigned int slot, unsigned int queued)
{
	slots[slot % SLOTS].arrived = now_us();
	slots[slot % SLOTS].queued = queued;
}

void timing_taken(unsigned int slot, uint64_t pts, unsigned int waiting)
{
	if (vblank_thread < 0) {
		/* Above every other thread: it only notes the time. */
		vblank_thread = sceKernelCreateThread("vsc_vblank", vblank_main, 64,
						      0x1000, 0, 0, NULL);
		if (vblank_thread >= 0)
			sceKernelStartThread(vblank_thread, 0, NULL);
		log_thread = sceKernelCreateThread("vsc_timing_log", log_main, 100,
						   0x1000, 0, 0, NULL);
		if (log_thread >= 0)
			sceKernelStartThread(log_thread, 0, NULL);
		period_start = now_us();
	}
	{
		static uint64_t before;
		unsigned int us = (unsigned int)(slots[slot % SLOTS].arrived - before);

		before = slots[slot % SLOTS].arrived;
		st.gaps[us < 8000 ? 0 : us < 14000 ? 1 : us < 20000 ? 2 : us < 26000 ? 3 : 4]++;
		if (us > st.gap_max)
			st.gap_max = us;
	}
	units[pts % UNITS].pts = pts;
	units[pts % UNITS].arrived = slots[slot % SLOTS].arrived;
	units[pts % UNITS].taken = now_us();
	st.taken++;
	st.queued += slots[slot % SLOTS].queued;
	st.waiting += waiting;
	if (waiting > st.waiting_max)
		st.waiting_max = waiting;
}

void timing_decoded(uint64_t pts, uint64_t t0)
{
	units[pts % UNITS].t0 = t0;
	units[pts % UNITS].t1 = now_us();
}

static void add(int step, int64_t us)
{
	if (us < 0)
		us = 0;
	st.sum[step] += (uint64_t)us;
	if ((unsigned int)us > st.max[step])
		st.max[step] = (unsigned int)us;
}

static void report(uint64_t now)
{
	double n = st.pictures ? st.pictures : 1, t = st.taken ? st.taken : 1;
	double avg[STEPS], max[STEPS];
	static struct video_stats was;
	struct video_stats vs;
	int i;

	for (i = 0; i < STEPS; i++) {
		avg[i] = st.sum[i] / n / 1000.0;
		max[i] = st.max[i] / 1000.0;
	}
	if (lines_ready)
		return;		/* the last one is still being written */
	snprintf(lines[0], sizeof(lines[0]),
		 "timing: %.1f pictures/s; ms avg/max: queue %.1f/%.1f, copy %.1f/%.1f, "
		 "decode %.1f/%.1f, held %.1f/%.1f, early %.1f/%.1f, vblank %.1f/%.1f, total %.1f/%.1f; "
		 "to the middle row %.1f/%.1f, total %.1f/%.1f",
		 st.pictures * 1e6 / (double)(now - period_start),
		 avg[QUEUE], max[QUEUE], avg[COPY], max[COPY], avg[DECODE], max[DECODE],
		 avg[HELD], max[HELD], avg[EARLY], max[EARLY], avg[VBLANK], max[VBLANK], avg[TOTAL], max[TOTAL],
		 avg[MID], max[MID], avg[TOTAL_MID], max[TOTAL_MID]);
	snprintf(lines[1], sizeof(lines[1]),
		 "timing: %u units, waiting behind each %.2f (max %u), in the plugin %.2f",
		 st.taken, st.waiting / t, st.waiting_max, st.queued / t);
	video_get_stats(&vs);
	snprintf(lines[2], sizeof(lines[2]), "timing: the decoder holds %d pictures, %u taken out; "
		 "%u hidden (%u to catch up), %u vblanks without a new one",
		 vs.delay_last, vs.drained - was.drained,
		 vs.hidden - was.hidden, vs.caught_up - was.caught_up, vs.repeated - was.repeated);
	snprintf(lines[3], sizeof(lines[3]),
		 "timing: ms between arrivals: <8 %u, <14 %u, <20 %u, <26 %u, more %u, max %.1f",
		 st.gaps[0], st.gaps[1], st.gaps[2], st.gaps[3], st.gaps[4], st.gap_max / 1000.0);
	was = vs;
	__sync_synchronize();
	lines_ready = 1;
	memset(&st, 0, sizeof(st));
	period_start = now;
}

/* The last picture set: counted once it is known to have been seen. */
static struct {
	int valid;
	int64_t us[STEPS];
} last;

void timing_shown(uint64_t pts, int replaced, unsigned int waited,
		  const void *pixels, unsigned int pitch)
{
	uint64_t now = now_us(), shown_at, mid_at;
	uint32_t since = ((uint32_t)now - vblank_at) % VBLANK_US;
	int i;

	marker_set = marker_read(pixels, pitch);
	if (last.valid && !replaced) {
		st.pictures++;
		for (i = 0; i < STEPS; i++)
			add(i, last.us[i]);
	}
	last.valid = 0;
	if (now - period_start >= PERIOD_US)
		report(now);
	if (units[pts % UNITS].pts != pts)
		return;
	shown_at = now + VBLANK_US - since;
	mid_at = shown_at + MID_US;
	last.us[QUEUE] = (int64_t)(units[pts % UNITS].taken - units[pts % UNITS].arrived);
	last.us[COPY] = (int64_t)(units[pts % UNITS].t0 - units[pts % UNITS].taken);
	last.us[DECODE] = (int64_t)(units[pts % UNITS].t1 - units[pts % UNITS].t0);
	last.us[HELD] = (int64_t)(now - units[pts % UNITS].t1) - waited;
	last.us[EARLY] = waited;
	last.us[VBLANK] = (int64_t)(shown_at - now);
	last.us[TOTAL] = (int64_t)(shown_at - units[pts % UNITS].arrived);
	last.us[MID] = (int64_t)(mid_at - now);
	last.us[TOTAL_MID] = (int64_t)(mid_at - units[pts % UNITS].arrived);
	last.valid = 1;
}

#endif
