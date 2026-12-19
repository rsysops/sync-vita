/* What the Vita plays of the PC's sound: see soundbuf.h. */
#include <string.h>
#include "soundbuf.h"

#define DEAD_BAND	SB_MS(15)	/* level within target +- this: as is */
#define FAR_BELOW	SB_MS(30)	/* target - this: catch up faster */
#define FAR_STEP	3		/* frames a grain then (1.2 %) */
#define JUMP		SB_MS(150)	/* over target + this: drop at once */

/* Running dry. Times as in phone calls (ITU-T G.711, appendix I). */
#define RESUME		SB_MS(20)	/* go on with this much */
#define FADE_FROM	SB_MS(10)	/* the repeated sound: whole until then, */
#define FADE_TO		SB_MS(60)	/* gone by then */
#define LONG_DRY	SB_MS(500)	/* then as at the start: the target first */
#define STEP_FRAMES	SB_MS(2)	/* loop's start eased in */
#define DECIM		6		/* the pitch is looked for at 8 kHz */
#define LAG_MIN		SB_MS(5)
#define HISTORY		(2 * SB_LAG_MAX)

void soundbuf_init(struct soundbuf *sb, unsigned int target_frames)
{
	memset(sb, 0, sizeof(*sb));
	sb->target = target_frames;
}

unsigned int soundbuf_level(const struct soundbuf *sb)
{
	return sb->tail - sb->head;
}

void soundbuf_flush(struct soundbuf *sb)
{
	sb->flush_req = 1;
}

void soundbuf_push(struct soundbuf *sb, const void *pcm, unsigned int frames)
{
	const int16_t *in = pcm;
	uint32_t tail = sb->tail;
	unsigned int i;

	if (soundbuf_level(sb) + frames > SB_RING) {
		sb->st.overflows++;
		return;
	}
	for (i = 0; i < frames; i++, tail++)
		memcpy(&sb->ring[(tail % SB_RING) * SB_CHANNELS], &in[i * SB_CHANNELS],
		       2 * SB_CHANNELS);
	__sync_synchronize();
	sb->tail = tail;
}

static const int16_t *at(const struct soundbuf *sb, uint32_t frame)
{
	return &sb->ring[(frame % SB_RING) * SB_CHANNELS];
}

/* Squeezes or stretches take frames from the ring head into SB_GRAIN frames. */
static void resample(const struct soundbuf *sb, int16_t *out, unsigned int take)
{
	uint32_t head = sb->head;
	unsigned int i, c;

	if (take == SB_GRAIN) {
		for (i = 0; i < SB_GRAIN; i++)
			for (c = 0; c < SB_CHANNELS; c++)
				out[i * SB_CHANNELS + c] = at(sb, head + i)[c];
		return;
	}
	for (i = 0; i < SB_GRAIN; i++) {
		/* Position in 16.16 fixed point: 0 .. take - 1. */
		uint32_t pos = (uint32_t)(((uint64_t)i * (take - 1) << 16) / (SB_GRAIN - 1));
		const int16_t *a = at(sb, head + (pos >> 16));
		const int16_t *b = at(sb, head + (pos >> 16) + 1);
		int64_t frac = pos & 0xFFFF;

		for (c = 0; c < SB_CHANNELS; c++) {
			int32_t sa = a[c], sb_ = b[c];

			/* 64-bit: (sb_ - sa) * frac can pass 2^31. */
			out[i * SB_CHANNELS + c] =
				(int16_t)(sa + (int32_t)(((sb_ - sa) * frac) >> 16));
		}
	}
}

/* How alike x and the same lag earlier are, over n: 0 when opposed. */
static float likeness(const float *x, int lag, int n)
{
	float both = 0, e = 1;
	int i;

	for (i = 0; i < n; i++) {
		both += x[i] * x[i - lag];
		e += x[i - lag] * x[i - lag];
	}
	return both > 0 ? both * both / e : 0;
}

/* After how many frames the last sound looks most like itself, so that
 * repeating it keeps its pitch: LAG_MIN to SB_LAG_MAX. */
static unsigned int find_lag(const struct soundbuf *sb)
{
	static float x[HISTORY];
	uint32_t from = sb->head - HISTORY;
	int n = HISTORY / DECIM, w = SB_LAG_MAX / DECIM, i, k, best, lag;
	float top = -1;

	for (i = 0; i < n; i++) {
		x[i] = 0;
		for (k = 0; k < DECIM; k++) {
			const int16_t *s = at(sb, from + i * DECIM + k);

			x[i] += s[0] + s[1];
		}
	}
	for (best = lag = LAG_MIN / DECIM; lag <= w; lag++) {
		float l = likeness(&x[n - w], lag, w);

		if (l > top) {
			top = l;
			best = lag;
		}
	}
	/* To the frame, around it. */
	for (i = 0; i < HISTORY; i++)
		x[i] = at(sb, from + i)[0] + at(sb, from + i)[1];
	k = best * DECIM;
	top = -1;
	best = k;
	for (lag = k - DECIM; lag <= k + DECIM; lag++) {
		float l;

		if (lag < LAG_MIN || lag > SB_LAG_MAX)
			continue;
		l = likeness(&x[HISTORY - SB_MS(10)], lag, SB_MS(10));
		if (l > top) {
			top = l;
			best = lag;
		}
	}
	return (unsigned int)best;
}

/* Ran dry: what to repeat, copied (push may soon write over it). */
static void make_loop(struct soundbuf *sb)
{
	unsigned int i, c, seam;

	sb->lag = 0;
	if (sb->head - sb->first < HISTORY)
		return;		/* too little was played */
	sb->lag = find_lag(sb);
	/* Its end turns into what comes before its start, for the next turn. */
	seam = sb->lag / 4;
	for (i = 0; i < sb->lag; i++) {
		const int16_t *s = at(sb, sb->head - sb->lag + i);
		const int16_t *p = at(sb, sb->head - 2 * sb->lag + i);
		int w = i < sb->lag - seam ? 0 : (int)(i + 1 - (sb->lag - seam));

		for (c = 0; c < SB_CHANNELS; c++)
			sb->loop[i * SB_CHANNELS + c] =
				(int16_t)((s[c] * ((int)seam - w) + p[c] * w) / (int)seam);
	}
	for (c = 0; c < SB_CHANNELS; c++)
		sb->step[c] = at(sb, sb->head - 1)[c] - at(sb, sb->head - sb->lag - 1)[c];
}

/* The made-up sound, frame n since it ran dry. */
static int made_up(const struct soundbuf *sb, unsigned int n, unsigned int c)
{
	int s;

	if (!sb->lag || n >= FADE_TO)
		return 0;
	s = sb->loop[n % sb->lag * SB_CHANNELS + c];
	if (n < STEP_FRAMES)
		s += sb->step[c] * (int)(STEP_FRAMES - n) / STEP_FRAMES;
	if (n > FADE_FROM)
		s = s * (int)(FADE_TO - n) / (FADE_TO - FADE_FROM);
	return s > 32767 ? 32767 : s < -32768 ? -32768 : s;
}

void soundbuf_pull(struct soundbuf *sb, int16_t *out)
{
	unsigned int i, c, lv, avg, t = sb->target, take = SB_GRAIN;
	int back = 0;		/* from the made-up sound */

	if (sb->flush_req) {
		sb->head = sb->tail;
		sb->flush_req = 0;
		sb->playing = sb->started = 0;
	}
	lv = soundbuf_level(sb);
	if (!sb->playing) {
		if (sb->started && sb->dry >= LONG_DRY)
			sb->started = 0;
		if (lv >= SB_GRAIN && lv >= (sb->started && t > RESUME ? RESUME : t)) {
			back = sb->started;
			if (!sb->started)
				sb->first = sb->head;
			sb->playing = sb->started = 1;
			sb->avg64 = (int32_t)lv * 64;
		}
	} else if (lv < SB_GRAIN) {
		sb->st.underruns++;
		sb->playing = 0;
		sb->dry = 0;
		make_loop(sb);
	}
	if (!sb->playing) {
		if (!sb->started) {
			memset(out, 0, SB_GRAIN * SB_CHANNELS * sizeof(*out));
			return;
		}
		for (i = 0; i < SB_GRAIN; i++)
			for (c = 0; c < SB_CHANNELS; c++)
				out[i * SB_CHANNELS + c] = (int16_t)made_up(sb, sb->dry + i, c);
		if (sb->lag && sb->dry < FADE_TO)
			sb->st.bridged += SB_GRAIN;
		else
			sb->st.silent += SB_GRAIN;
		sb->dry += SB_GRAIN;
		return;
	}

	if (lv > t + JUMP) {
		/* Far too much (the PC sent a burst): drop down to the target at
		 * once. */
		sb->st.trimmed += lv - t;
		sb->head += lv - t;
		lv = t;
		sb->avg64 = (int32_t)lv * 64;
	}
	sb->avg64 += (int32_t)lv - sb->avg64 / 64;
	avg = (unsigned int)(sb->avg64 / 64);
	if (avg > t + DEAD_BAND && lv >= SB_GRAIN + 1) {
		take = SB_GRAIN + 1;
		sb->st.trimmed++;
	} else if (avg + FAR_BELOW < t) {
		take = SB_GRAIN - FAR_STEP;
		sb->st.padded += FAR_STEP;
	} else if (avg + DEAD_BAND < t) {
		take = SB_GRAIN - 1;
		sb->st.padded++;
	}
	resample(sb, out, take);
	if (back)
		for (i = 0; i < SB_GRAIN; i++)
			for (c = 0; c < SB_CHANNELS; c++) {
				int m = made_up(sb, sb->dry + i, c);
				int16_t *o = &out[i * SB_CHANNELS + c];

				*o = (int16_t)(m + (*o - m) * (int)i / SB_GRAIN);
			}
	__sync_synchronize();
	sb->head += take;
}
