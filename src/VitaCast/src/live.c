/* The live stream: see live.h. */
#include <psp2/kernel/sysmem.h>
#include <psp2/kernel/threadmgr.h>
#include <string.h>
#include "audio.h"
#include "input.h"
#include "link.h"
#include "live.h"
#include "log.h"
#include "menu.h"
#include "meter.h"
#include "screen.h"
#include "timing.h"
#include "video.h"

#define AU_SLOTS	8
#define AU_SLOT_MAX	(512 * 1024)	/* larger access units are dropped */
#define IDLE_US		(2 * 1000 * 1000)	/* then the "no picture" screen */
#define WAIT_US		(100 * 1000)
#define NO_MSG		0xFFFFFFFFu	/* info.type until vsc_next fills it in */
/* Access units waiting after the one being decoded before it is decoded
 * but not shown. The PC's frame clock runs a little faster than the Vita's
 * display (the plugin's queue grew by one frame every 8-10 s, 2026-12-07);
 * showing is what holds the decoder to the display rate, so skipping one
 * catches up by a frame in ~6 ms. */
#define LAG_MAX		1

/* Queue of access units, reader -> decoder. Free-running counters, one
 * writer each; au_sema counts the entries ready. An entry of length 0
 * means "the stream stopped": the decoder shows the idle screen. */
static SceUID au_uid = -1;
static unsigned char *au_mem;
static unsigned int au_len[AU_SLOTS];
static volatile uint32_t au_head, au_tail;
static SceUID au_sema = -1;

static SceUID reader_thread = -1, decoder_thread = -1;
static volatile int quit;
static volatile SceUInt64 last_msg;	/* when the reader last got a message */
static volatile int stream_on;		/* since the last message other than STOP */
static volatile int need_key;		/* the decoder failed: wait for a keyframe */

static unsigned char msg_buf[CAST_PAYLOAD_MAX];

/* Reader's counters. */
static volatile uint32_t st_dropped, st_audio_msgs;

/* Signalled when the reader starts and stops skipping pictures for want of
 * a keyframe (live_wait_drop). */
static SceUID drop_sema = -1;
#define KEY_WAIT_AGAIN_US	(100 * 1000)	/* the PC reads the count as often */
static volatile int key_wait;		/* skipping now (written by the reader) */
static SceUInt64 key_wait_start;	/* reader only, as below */
static uint32_t key_wait_dropped;	/* st_dropped before the first skip */

static unsigned char *au_slot(uint32_t n)
{
	return au_mem + (n % AU_SLOTS) * AU_SLOT_MAX;
}

static void au_commit(unsigned int len)
{
	au_len[au_tail % AU_SLOTS] = len;
	__sync_synchronize();
	au_tail++;
	sceKernelSignalSema(au_sema, 1);
}

/* Counts something skipped. The first one tells the main thread, so that the
 * PC knows at once and makes a keyframe. */
static void count_drop(void)
{
	st_dropped++;
	if (key_wait)
		return;
	key_wait = 1;
	key_wait_start = now_us();
	key_wait_dropped = st_dropped - 1;
	sceKernelSignalSema(drop_sema, 1);
}

/* The keyframe came: told too, so that the PC sees the count stop growing. */
static void end_key_wait(void)
{
	if (!key_wait)
		return;
	key_wait = 0;
	log_line("picture back after %u ms, %u skipped",
		 (unsigned int)((now_us() - key_wait_start) / 1000),
		 (unsigned int)(st_dropped - key_wait_dropped));
	sceKernelSignalSema(drop_sema, 1);
}

/* Returns whether the sound can be played (as audio.c takes it). */
static int on_config(const struct cast_config *c, int n)
{
	int ok;

	if (n < (int)sizeof(*c))
		return 0;
	log_line("config: %ux%u, %u fps, sound %u Hz x %u, offset %u ms",
		 c->width, c->height, c->fps, c->audio_rate, c->audio_channels,
		 c->av_offset_ms);
	ok = c->audio_rate == AUDIO_RATE && c->audio_channels == AUDIO_CHANNELS;
	if (c->audio_channels && !ok)
		log_line("sound format not supported: ignored");
	audio_set_target(c->av_offset_ms);
	return ok;
}

static void log_stop(void)
{
	struct audio_stats as;

	audio_get_stats(&as);
	log_line("stop; sound since the app started: %u underruns, %u ms made up, %u ms silent",
		 as.underruns, as.bridged_ms, as.silent_ms);
}

static int reader(SceSize args, void *argp)
{
	unsigned int last_seq = 0, au_fill = 0;
	int have_seq = 0, waiting_key = 1, skipping = 0, audio_ok = 1;
	int fresh = 1;		/* the next picture is a stream's first */

	(void)args;
	(void)argp;
	while (!quit) {
		struct vsc_info info;
		struct link_gap gap;
		int n;

		/* vsc_next returns the payload's length, so 0 both on a timeout
		 * and for a message without one (STOP): only a message fills
		 * in info. Before 01.03, STOP was taken for a timeout and the
		 * app noticed the end of a cast only 2 s later. link_next is
		 * vsc_next, or the same from the Wi-Fi (link.h). */
		info.type = NO_MSG;
		n = link_next(&info, msg_buf, sizeof(msg_buf), WAIT_US, &gap);
		if (n == 0 && info.type == NO_MSG)
			continue;
		if (n < 0) {
			log_line("vsc_next = 0x%08X", n);
			sceKernelDelayThread(WAIT_US);
			continue;
		}
		last_msg = now_us();
		stream_on = info.type != CAST_MSG_STOP;
		/* Another source, or a new Wi-Fi session: its seq starts
		 * afresh, and its first picture is a keyframe. */
		if (gap.restart) {
			have_seq = 0;
			waiting_key = 1;
			au_fill = 0;
			skipping = 0;
			fresh = 1;
		}
		/* Over Wi-Fi the link knows what the missing messages were: a
		 * lost sound or map doesn't make the pictures wait for a
		 * keyframe (the PC sends a lost map again). */
		if (have_seq && info.seq != last_seq + 1 && gap.known && !gap.video_lost) {
			log_line("gap: seq %u after %u, %u message(s) lost, no picture among them",
				 info.seq, last_seq, gap.lost);
		} else if (have_seq && info.seq != last_seq + 1) {
			log_line("gap: seq %u after %u", info.seq, last_seq);
			count_drop();
			waiting_key = 1;
			au_fill = 0;
			skipping = 0;
		}
		have_seq = 1;
		last_seq = info.seq;

		switch (info.type) {
		case CAST_MSG_CONFIG:
			audio_ok = on_config((const void *)msg_buf, n);
			break;
		case CAST_MSG_STOP:
			log_stop();
			au_fill = 0;
			waiting_key = 1;
			skipping = 0;
			have_seq = 0;
			key_wait = 0;	/* the next cast starts with a keyframe */
			fresh = 1;
			audio_flush();
			if (au_tail - au_head < AU_SLOTS)
				au_commit(0);
			break;
		case CAST_MSG_AUDIO:
			st_audio_msgs++;
			if (audio_ok)
				audio_push(msg_buf, (unsigned int)n & ~3u);
			break;
		case CAST_MSG_VIDEO:
			if (need_key) {
				need_key = 0;
				waiting_key = 1;
			}
			if (au_fill == 0) {
				/* First piece of an access unit. */
				skipping = (waiting_key && !(info.flags & CAST_F_KEYFRAME)) ||
					   au_tail - au_head >= AU_SLOTS;
				if (skipping) {
					count_drop();
					waiting_key = 1;
				} else {
					timing_arrived(au_tail % AU_SLOTS, info.queued);
				}
			}
			if (!skipping) {
				if (au_fill + (unsigned int)n > AU_SLOT_MAX) {
					log_line("access unit over %u bytes: dropped", AU_SLOT_MAX);
					skipping = 1;
					waiting_key = 1;
					count_drop();
				} else {
					memcpy(au_slot(au_tail) + au_fill, msg_buf, n);
				}
			}
			au_fill += n;
			if (info.flags & CAST_F_CONTINUED)
				break;
			if (!skipping) {
				waiting_key = 0;
				end_key_wait();
				meter_arrived(au_tail % AU_SLOTS, info.pts_us, now_us(),
					      link_trip_us(), fresh);
				fresh = 0;
				au_commit(au_fill);
			}
			au_fill = 0;
			skipping = 0;
			break;
		case CAST_MSG_INPUT_MAP:
			input_set_map((const void *)msg_buf, (unsigned int)n);
			break;
		case CAST_MSG_KEYMAP:
			input_set_keymap((const void *)msg_buf, (unsigned int)n);
			break;
		case CAST_MSG_PROFILES:
			menu_set_profiles((const void *)msg_buf, (unsigned int)n);
			break;
		case CAST_MSG_PC_DELAY:
			if (n >= (int)sizeof(struct cast_pc_delay))
				meter_pc_delay(((const struct cast_pc_delay *)msg_buf)->tenth_ms);
			break;
		default:
			break;
		}
	}
	return sceKernelExitDeleteThread(0);
}

static int decoder(SceSize args, void *argp)
{
	uint64_t pts = 0;
	int streaming = 0;

	(void)args;
	(void)argp;
	screen_set(SCREEN_WAITING, NULL);
	while (!quit) {
		/* Idle, the wait is the spinner's tick. */
		SceUInt timeout = streaming ? WAIT_US : SCREEN_TICK_US;
		unsigned int len, waiting;
		int r;

		if (sceKernelWaitSema(au_sema, 1, &timeout) < 0) {
			if (streaming && now_us() - last_msg > IDLE_US) {
				log_line("no stream for %d s", IDLE_US / 1000000);
				screen_set(SCREEN_LOST, NULL);
				streaming = 0;
			} else if (!streaming) {
				screen_tick();
			}
			continue;
		}
		__sync_synchronize();
		len = au_len[au_head % AU_SLOTS];
		if (len == 0) {
			screen_set(SCREEN_STOPPED, NULL);
			streaming = 0;
			au_head++;
			continue;
		}
		streaming = 1;
		waiting = au_tail - au_head - 1;
		timing_taken(au_head % AU_SLOTS, pts, waiting);
		meter_taken(au_head % AU_SLOTS, pts);
		r = video_decode(au_slot(au_head), len, pts++, waiting <= LAG_MAX);
		__sync_synchronize();
		au_head++;	/* the slot is free once decoded */
		if (r < 0) {
			log_line("decode = 0x%08X (%u bytes)", r, len);
			need_key = 1;
		}
	}
	return sceKernelExitDeleteThread(0);
}

int live_start(void)
{
	int ret;

	au_uid = sceKernelAllocMemBlock("vsc_aus", SCE_KERNEL_MEMBLOCK_TYPE_USER_RW,
					AU_SLOTS * AU_SLOT_MAX, NULL);
	if (au_uid < 0)
		return au_uid;
	sceKernelGetMemBlockBase(au_uid, (void **)&au_mem);
	au_sema = sceKernelCreateSema("vsc_aus", 0, 0, AU_SLOTS, NULL);
	if (au_sema < 0)
		return au_sema;
	drop_sema = sceKernelCreateSema("vsc_drop", 0, 0, 16, NULL);
	if (drop_sema < 0)
		return drop_sema;
	quit = 0;
	/* Priorities: sound (audio.c) 64, reader 70, decoder 80. */
	reader_thread = sceKernelCreateThread("vsc_reader", reader, 70, 0x4000, 0, 0, NULL);
	decoder_thread = sceKernelCreateThread("vsc_decoder", decoder, 80, 0x4000, 0, 0, NULL);
	if (reader_thread < 0 || decoder_thread < 0) {
		ret = reader_thread < 0 ? reader_thread : decoder_thread;
		live_stop();
		return ret;
	}
	sceKernelStartThread(decoder_thread, 0, NULL);
	sceKernelStartThread(reader_thread, 0, NULL);
	return 0;
}

void live_stop(void)
{
	quit = 1;
	if (reader_thread >= 0)
		sceKernelWaitThreadEnd(reader_thread, NULL, NULL);
	if (decoder_thread >= 0)
		sceKernelWaitThreadEnd(decoder_thread, NULL, NULL);
	reader_thread = decoder_thread = -1;
	if (au_sema >= 0)
		sceKernelDeleteSema(au_sema);
	au_sema = -1;
	if (drop_sema >= 0)
		sceKernelDeleteSema(drop_sema);
	drop_sema = -1;
	if (au_uid >= 0)
		sceKernelFreeMemBlock(au_uid);
	au_uid = -1;
}

int live_streaming(void)
{
	return stream_on && now_us() - last_msg < 1000 * 1000;
}

int live_wait_drop(unsigned int timeout_us, uint32_t *dropped)
{
	SceUInt timeout = timeout_us;

	if (drop_sema < 0) {
		sceKernelDelayThread(timeout_us);
		return 0;
	}
	/* Losses over Wi-Fi come in bursts: the keyframe asked for can be lost
	 * too, or the report that asks. So as long as pictures are skipped, the
	 * PC is told again, not only once. */
	if (key_wait && timeout > KEY_WAIT_AGAIN_US)
		timeout = KEY_WAIT_AGAIN_US;
	if (sceKernelWaitSema(drop_sema, 1, &timeout) < 0 && !key_wait)
		return 0;
	*dropped = st_dropped;
	return 1;
}

void live_get_stats(struct vsc_app_stats *rep)
{
	static struct video_stats last;
	struct video_stats vs;
	struct audio_stats as;

	video_get_stats(&vs);
	audio_get_stats(&as);
	memset(rep, 0, sizeof(*rep));
	rep->decoded = vs.decoded;
	rep->shown = vs.shown;
	rep->hidden = vs.hidden;
	rep->errors = vs.errors;
	rep->dropped = st_dropped;
	rep->last_error = vs.last_error;
	if (vs.decoded > last.decoded)
		rep->decode_avg_us = (uint32_t)((vs.decode_us - last.decode_us) /
						(vs.decoded - last.decoded));
	rep->decode_max_us = vs.max_us;
	rep->au_queued = au_tail - au_head;
	rep->audio_msgs = st_audio_msgs;
	rep->audio_level_ms = as.level_ms;
	rep->audio_target_ms = as.target_ms;
	rep->audio_underruns = as.underruns;
	rep->audio_trimmed = as.trimmed;
	rep->audio_padded = as.padded;
	rep->audio_overflows = as.overflows;
	last = vs;
	video_reset_max();
}
