/* The PC's sound to the Vita's speaker or headphones: see audio.h. */
#include <psp2/audioout.h>
#include <psp2/kernel/threadmgr.h>
#include <string.h>
#include "audio.h"
#include "log.h"

#define GRAIN		256			/* sample frames per output, 5.3 ms */
#define RING_FRAMES	AUDIO_RATE		/* 1 s */
#define MS_FRAMES(ms)	((ms) * (AUDIO_RATE / 1000))
#define DEAD_BAND	MS_FRAMES(15)		/* level within target +- this: as is */
#define JUMP		MS_FRAMES(150)		/* over target + this: drop at once */

static int16_t ring[RING_FRAMES * AUDIO_CHANNELS];
/* Free-running frame counters: the reader thread moves tail, the audio
 * thread head (one writer each). */
static volatile uint32_t r_head, r_tail;
static volatile int flush_req;
static volatile unsigned int target = MS_FRAMES(100);
static volatile int quit;

static int port = -1;
static SceUID thread = -1;
static struct audio_stats st;

static unsigned int level(void)
{
	return r_tail - r_head;
}

/* Squeezes or stretches take frames from the ring head into GRAIN frames. */
static void resample(int16_t *out, uint32_t head, unsigned int take)
{
	unsigned int i, c;

	if (take == GRAIN) {
		for (i = 0; i < GRAIN; i++)
			for (c = 0; c < AUDIO_CHANNELS; c++)
				out[i * AUDIO_CHANNELS + c] =
					ring[((head + i) % RING_FRAMES) * AUDIO_CHANNELS + c];
		return;
	}
	for (i = 0; i < GRAIN; i++) {
		/* Position in 16.16 fixed point: 0 .. take - 1. */
		uint32_t pos = (uint32_t)(((uint64_t)i * (take - 1) << 16) / (GRAIN - 1));
		uint32_t a = (head + (pos >> 16)) % RING_FRAMES;
		uint32_t b = (a + 1) % RING_FRAMES;
		int64_t frac = pos & 0xFFFF;

		for (c = 0; c < AUDIO_CHANNELS; c++) {
			int32_t sa = ring[a * AUDIO_CHANNELS + c];
			int32_t sb = ring[b * AUDIO_CHANNELS + c];

			/* 64-bit: (sb - sa) * frac can pass 2^31. */
			out[i * AUDIO_CHANNELS + c] = (int16_t)(sa + (int32_t)(((sb - sa) * frac) >> 16));
		}
	}
}

static int audio_thread(SceSize args, void *argp)
{
	/* Two buffers in turn: sceAudioOutOutput returns as soon as a grain is
	 * queued, and the port reads it while it plays. Refilling the same
	 * buffer overwrote the grain playing (noise and clicks with the PC's
	 * sound, 2026-12-07). */
	static int16_t bufs[2][GRAIN * AUDIO_CHANNELS];
	int playing = 0, which = 0;
	/* The level, smoothed over ~0.35 s (64 grains): it steps by 20 ms
	 * with each message, which alone isn't drift. Kept as 64 x frames. */
	int32_t avg64 = 0;

	(void)args;
	(void)argp;
	while (!quit) {
		int16_t *out = bufs[which];
		unsigned int lv, avg, t = target;

		which ^= 1;
		if (flush_req) {
			r_head = r_tail;
			flush_req = 0;
			playing = 0;
		}
		lv = level();
		if (!playing && lv >= t && lv >= GRAIN) {
			playing = 1;
			avg64 = (int32_t)lv * 64;
		}
		if (playing && lv < GRAIN) {
			st.underruns++;
			playing = 0;
		}
		if (!playing) {
			memset(out, 0, sizeof(bufs[0]));
		} else {
			unsigned int take = GRAIN;

			if (lv > t + JUMP) {
				/* Far too much (the PC sent a burst): drop down to
				 * the target at once. */
				st.trimmed += lv - t;
				r_head += lv - t;
				lv = t;
				avg64 = (int32_t)lv * 64;
			}
			avg64 += (int32_t)lv - avg64 / 64;
			avg = (unsigned int)(avg64 / 64);
			if (avg > t + DEAD_BAND && lv >= GRAIN + 1) {
				take = GRAIN + 1;
				st.trimmed++;
			} else if (avg + DEAD_BAND < t) {
				take = GRAIN - 1;
				st.padded++;
			}
			resample(out, r_head, take);
			__sync_synchronize();
			r_head += take;
		}
		sceAudioOutOutput(port, out);	/* waits for the port */
	}
	return sceKernelExitDeleteThread(0);
}

int audio_init(void)
{
	int vol[2] = {SCE_AUDIO_OUT_MAX_VOL, SCE_AUDIO_OUT_MAX_VOL};
	int ret;

	port = sceAudioOutOpenPort(SCE_AUDIO_OUT_PORT_TYPE_MAIN, GRAIN, AUDIO_RATE,
				   SCE_AUDIO_OUT_MODE_STEREO);
	if (port < 0)
		return port;
	sceAudioOutSetVolume(port, SCE_AUDIO_VOLUME_FLAG_L_CH | SCE_AUDIO_VOLUME_FLAG_R_CH, vol);
	quit = 0;
	/* Above the reader and the decoder: a late grain is a click. */
	thread = sceKernelCreateThread("vsc_audio", audio_thread, 64, 0x4000, 0, 0, NULL);
	if (thread < 0) {
		ret = thread;
		sceAudioOutReleasePort(port);
		port = -1;
		return ret;
	}
	sceKernelStartThread(thread, 0, NULL);
	return 0;
}

void audio_fini(void)
{
	if (thread >= 0) {
		quit = 1;
		sceKernelWaitThreadEnd(thread, NULL, NULL);
		thread = -1;
	}
	if (port >= 0)
		sceAudioOutReleasePort(port);
	port = -1;
}

void audio_set_target(unsigned int ms)
{
	if (ms < 20)
		ms = 20;
	if (ms > 500)
		ms = 500;
	target = MS_FRAMES(ms);
}

void audio_push(const void *pcm, unsigned int bytes)
{
	const int16_t *in = pcm;
	unsigned int frames = bytes / (2 * AUDIO_CHANNELS), i;
	uint32_t tail = r_tail;

	if (level() + frames > RING_FRAMES) {
		st.overflows++;
		return;
	}
	for (i = 0; i < frames; i++, tail++)
		memcpy(&ring[(tail % RING_FRAMES) * AUDIO_CHANNELS],
		       &in[i * AUDIO_CHANNELS], 2 * AUDIO_CHANNELS);
	__sync_synchronize();
	r_tail = tail;
}

void audio_flush(void)
{
	flush_req = 1;
}

void audio_get_stats(struct audio_stats *out)
{
	*out = st;
	out->level_ms = level() / (AUDIO_RATE / 1000);
	out->target_ms = target / (AUDIO_RATE / 1000);
}
