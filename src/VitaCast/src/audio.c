/* The PC's sound to the Vita's speaker or headphones: see audio.h. */
#include <psp2/audioout.h>
#include <psp2/kernel/threadmgr.h>
#include "audio.h"
#include "log.h"
#include "soundbuf.h"

static struct soundbuf sb;
static volatile int quit;

static int port = -1;
static SceUID thread = -1;

static int audio_thread(SceSize args, void *argp)
{
	/* Two buffers in turn: sceAudioOutOutput returns as soon as a grain is
	 * queued, and the port reads it while it plays. Refilling the same
	 * buffer overwrote the grain playing (noise and clicks with the PC's
	 * sound, 2026-12-07). */
	static int16_t bufs[2][SB_GRAIN * SB_CHANNELS];
	int which = 0;

	(void)args;
	(void)argp;
	while (!quit) {
		int16_t *out = bufs[which];

		which ^= 1;
		soundbuf_pull(&sb, out);
		sceAudioOutOutput(port, out);	/* waits for the port */
	}
	return sceKernelExitDeleteThread(0);
}

int audio_init(void)
{
	int vol[2] = {SCE_AUDIO_OUT_MAX_VOL, SCE_AUDIO_OUT_MAX_VOL};
	int ret;

	port = sceAudioOutOpenPort(SCE_AUDIO_OUT_PORT_TYPE_MAIN, SB_GRAIN, SB_RATE,
				   SCE_AUDIO_OUT_MODE_STEREO);
	if (port < 0)
		return port;
	sceAudioOutSetVolume(port, SCE_AUDIO_VOLUME_FLAG_L_CH | SCE_AUDIO_VOLUME_FLAG_R_CH, vol);
	soundbuf_init(&sb, SB_MS(100));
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
	sb.target = SB_MS(ms);
}

void audio_push(const void *pcm, unsigned int bytes)
{
	soundbuf_push(&sb, pcm, bytes / (2 * SB_CHANNELS));
}

void audio_flush(void)
{
	soundbuf_flush(&sb);
}

void audio_get_stats(struct audio_stats *out)
{
	out->level_ms = soundbuf_level(&sb) / SB_MS(1);
	out->target_ms = sb.target / SB_MS(1);
	out->underruns = sb.st.underruns;
	out->bridged_ms = sb.st.bridged / SB_MS(1);
	out->silent_ms = sb.st.silent / SB_MS(1);
	out->trimmed = sb.st.trimmed;
	out->padded = sb.st.padded;
	out->overflows = sb.st.overflows;
}
