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

enum { QUEUE, BUFFER, DECODE, HELD, VBLANK, TOTAL, STEPS };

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
	uint64_t sum[STEPS];
	unsigned int max[STEPS];
} st;
static uint64_t period_start;

/* When the display last started a vblank, low 32 bits of the process time:
 * a 64-bit value isn't written at once. */
static volatile uint32_t vblank_at;
static SceUID vblank_thread = -1;
/* A report, for that thread to write. */
static char lines[3][256];
static volatile int lines_ready;

static int vblank_main(SceSize args, void *argp)
{
	(void)args;
	(void)argp;
	for (;;) {		/* the app's exit ends it */
		sceDisplayWaitVblankStart();
		vblank_at = (uint32_t)now_us();
		if (lines_ready) {
			/* Not from the decoder: the memory card can keep a
			 * write waiting for longer than its queue lasts. */
			log_line("%s", lines[0]);
			log_line("%s", lines[1]);
			log_line("%s", lines[2]);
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
		period_start = now_us();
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
		 "timing: %.1f pictures/s; ms avg/max: queue %.1f/%.1f, buffer %.1f/%.1f, "
		 "decode %.1f/%.1f, held %.1f/%.1f, vblank %.1f/%.1f, total %.1f/%.1f",
		 st.pictures * 1e6 / (double)(now - period_start),
		 avg[QUEUE], max[QUEUE], avg[BUFFER], max[BUFFER], avg[DECODE], max[DECODE],
		 avg[HELD], max[HELD], avg[VBLANK], max[VBLANK], avg[TOTAL], max[TOTAL]);
	snprintf(lines[1], sizeof(lines[1]),
		 "timing: %u units, waiting behind each %.2f (max %u), in the plugin %.2f",
		 st.taken, st.waiting / t, st.waiting_max, st.queued / t);
	video_get_stats(&vs);
	snprintf(lines[2], sizeof(lines[2]), "timing: the decoder holds %d pictures, %u taken out",
		 vs.delay_last, vs.drained - was.drained);
	was = vs;
	__sync_synchronize();
	lines_ready = 1;
	memset(&st, 0, sizeof(st));
	period_start = now;
}

void timing_shown(uint64_t pts)
{
	uint64_t now = now_us(), shown_at;
	uint32_t since = (uint32_t)now - vblank_at;

	if (units[pts % UNITS].pts != pts)
		return;
	shown_at = now + VBLANK_US - since % VBLANK_US;
	st.pictures++;
	add(QUEUE, (int64_t)(units[pts % UNITS].taken - units[pts % UNITS].arrived));
	add(BUFFER, (int64_t)(units[pts % UNITS].t0 - units[pts % UNITS].taken));
	add(DECODE, (int64_t)(units[pts % UNITS].t1 - units[pts % UNITS].t0));
	add(HELD, (int64_t)(now - units[pts % UNITS].t1));
	add(VBLANK, (int64_t)(shown_at - now));
	add(TOTAL, (int64_t)(shown_at - units[pts % UNITS].arrived));
	if (now - period_start >= PERIOD_US)
		report(now);
}

#endif
