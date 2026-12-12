#include <psp2/display.h>
#include <psp2/kernel/sysmem.h>
#include <psp2/kernel/processmgr.h>
#include <psp2/kernel/threadmgr.h>
#include <psp2/sysmodule.h>
#include <psp2/videodec.h>
#include <string.h>
#include "timing.h"
#include "video.h"

#define NUM_FB		3
#define FB_PITCH	VIDEO_WIDTH
#define FB_BYTES	(FB_PITCH * VIDEO_HEIGHT * 4)
#define ALIGN(x, a)	(((x) + (a) - 1) & ~((a) - 1))

static SceUID fb_uid[NUM_FB] = {-1, -1, -1};
static void *fb[NUM_FB];
static int fb_next;		/* the buffer the next picture goes to */
static int show_pending;	/* a buffer was set and may not be on screen yet */
static int show_vcount;		/* vblank count when it was set */
static int shown_idx;		/* the buffer last set */

/* While frozen (the keyboard owns the screen), pictures are decoded but not
 * shown, and draws do nothing. lock: one decode or draw at a time against
 * video_freeze. */
static SceUID lock = -1;
static int frozen;

static SceUID es_uid = -1;	/* the access unit, physically contiguous */
static void *es;
static SceUID dec_uid = -1;	/* the decoder's own frame memory */
static SceAvcdecCtrl dec;
static int lib_ready, dec_ready, module_loaded;
int module_load_result;

static struct video_stats stats;
static unsigned int since_drain;	/* pictures out since the last try */

static SceUID alloc(const char *name, SceKernelMemBlockType type,
		    unsigned int size, unsigned int align, void **base)
{
	SceUID uid = sceKernelAllocMemBlock(name, type, ALIGN(size, align), NULL);

	if (uid < 0)
		return uid;
	if (sceKernelGetMemBlockBase(uid, base) < 0) {
		sceKernelFreeMemBlock(uid);
		return -1;
	}
	return uid;
}

static void show(int i)
{
	SceDisplayFrameBuf param = {
		.size = sizeof(SceDisplayFrameBuf),
		.base = fb[i],
		.pitch = FB_PITCH,
		.pixelformat = SCE_DISPLAY_PIXELFORMAT_A8B8G8R8,
		.width = VIDEO_WIDTH,
		.height = VIDEO_HEIGHT,
	};

	sceDisplaySetFrameBuf(&param, SCE_DISPLAY_SETBUF_NEXTFRAME);
	shown_idx = i;
	show_pending = 1;
	show_vcount = sceDisplayGetVcount();
}

/* With three buffers, the one fb_next points at is free unless two were
 * set within one vblank: then it may be the one on screen. Wait for the
 * vblank that takes the pending one before writing to it. */
static void wait_buffer_free(void)
{
	if (show_pending && sceDisplayGetVcount() == show_vcount)
		sceDisplayWaitSetFrameBuf();
	show_pending = 0;
}

int video_init(unsigned int ref_frames, const char **what)
{
	SceVideodecQueryInitInfoHwAvcdec init;
	SceAvcdecQueryDecoderInfo query;
	SceAvcdecDecoderInfo info;
	int i, ret;

	lock = sceKernelCreateMutex("vsc_video", 0, 0, NULL);
	if (lock < 0) {
		*what = "mutex";
		return lock;
	}
	/* CDRAM: the framebuffers (256 KiB granularity). */
	for (i = 0; i < NUM_FB; i++) {
		fb_uid[i] = alloc("vsc_fb", SCE_KERNEL_MEMBLOCK_TYPE_USER_CDRAM_RW,
				  FB_BYTES, 256 * 1024, &fb[i]);
		if (fb_uid[i] < 0) {
			*what = "framebuffer";
			return fb_uid[i];
		}
		memset(fb[i], 0, FB_BYTES);
	}
	show(0);
	fb_next = 1;

	es_uid = alloc("vsc_es", SCE_KERNEL_MEMBLOCK_TYPE_USER_MAIN_PHYCONT_NC_RW,
		       VIDEO_MAX_AU, 1024 * 1024, &es);
	if (es_uid < 0) {
		*what = "AU buffer";
		return es_uid;
	}

	/* Refused from an app (0x805A1000, invalid value, 2026-12-06): the
	 * decoder library is there anyway (the app wouldn't start without
	 * its imports), so a failure here is only logged. */
	ret = sceSysmoduleLoadModule(SCE_SYSMODULE_AVCDEC);
	if (ret >= 0)
		module_loaded = 1;
	module_load_result = ret;

	memset(&init, 0, sizeof(init));
	init.size = sizeof(init);
	init.horizontal = VIDEO_WIDTH;
	init.vertical = VIDEO_HEIGHT;
	init.numOfRefFrames = ref_frames;
	init.numOfStreams = 1;
	ret = sceVideodecInitLibrary(SCE_VIDEODEC_TYPE_HW_AVCDEC, &init);
	if (ret < 0) {
		*what = "sceVideodecInitLibrary";
		return ret;
	}
	lib_ready = 1;

	memset(&query, 0, sizeof(query));
	query.horizontal = VIDEO_WIDTH;
	query.vertical = VIDEO_HEIGHT;
	query.numOfRefFrames = ref_frames;
	memset(&info, 0, sizeof(info));
	ret = sceAvcdecQueryDecoderMemSize(SCE_VIDEODEC_TYPE_HW_AVCDEC, &query, &info);
	if (ret < 0) {
		*what = "sceAvcdecQueryDecoderMemSize";
		return ret;
	}

	memset(&dec, 0, sizeof(dec));
	dec_uid = alloc("vsc_dec", SCE_KERNEL_MEMBLOCK_TYPE_USER_MAIN_PHYCONT_NC_RW,
			info.frameMemSize, 1024 * 1024, &dec.frameBuf.pBuf);
	if (dec_uid < 0) {
		*what = "decoder memory";
		return dec_uid;
	}
	dec.frameBuf.size = ALIGN(info.frameMemSize, 1024 * 1024);

	ret = sceAvcdecCreateDecoder(SCE_VIDEODEC_TYPE_HW_AVCDEC, &dec, &query);
	if (ret < 0) {
		*what = "sceAvcdecCreateDecoder";
		return ret;
	}
	dec_ready = 1;
	return 0;
}

void video_fini(void)
{
	int i;

	if (dec_ready)
		sceAvcdecDeleteDecoder(&dec);
	dec_ready = 0;
	if (lib_ready)
		sceVideodecTermLibrary(SCE_VIDEODEC_TYPE_HW_AVCDEC);
	lib_ready = 0;
	if (module_loaded)
		sceSysmoduleUnloadModule(SCE_SYSMODULE_AVCDEC);
	module_loaded = 0;
	if (dec_uid >= 0)
		sceKernelFreeMemBlock(dec_uid);
	dec_uid = -1;
	if (es_uid >= 0)
		sceKernelFreeMemBlock(es_uid);
	es_uid = -1;
	for (i = 0; i < NUM_FB; i++) {
		if (fb_uid[i] >= 0)
			sceKernelFreeMemBlock(fb_uid[i]);
		fb_uid[i] = -1;
	}
	if (lock >= 0)
		sceKernelDeleteMutex(lock);
	lock = -1;
}

static void lock_video(void)
{
	if (lock >= 0)
		sceKernelLockMutex(lock, 1, NULL);
}

static void unlock_video(void)
{
	if (lock >= 0)
		sceKernelUnlockMutex(lock, 1);
}

const void *video_freeze(int on)
{
	const void *p;

	lock_video();
	frozen = on;
	/* Unfrozen, the keyboard's own buffers were on screen: none of ours
	 * is, so the next one can be written at once. */
	if (!on)
		show_pending = 0;
	p = fb[shown_idx];
	unlock_video();
	return p;
}

#define HELD_MIN	2	/* pictures the decoder is left holding */
#define DRAIN_EVERY	60	/* pictures between two tries */

/* Takes one of the pictures the decoder holds out of it, with an empty
 * access unit: 1 if one came out, into the array's buffer. */
static int drain(SceAvcdecArrayPicture *array)
{
	SceAvcdecAu au;

	memset(&au, 0, sizeof(au));
	au.pts.upper = au.pts.lower = 0xFFFFFFFF;	/* none */
	au.dts.upper = au.dts.lower = 0xFFFFFFFF;
	array->numOfOutput = 0;
	return sceAvcdecDecode(&dec, &au, array) >= 0 && array->numOfOutput > 0;
}

static uint64_t picture_pts(const SceAvcdecPicture *p)
{
	return ((uint64_t)p->info.pts.upper << 32) | p->info.pts.lower;
}

/* The decoder hands each picture back some access units after its own,
 * whatever the stream says (no reordering, one frame buffered): 2 to 4 in a
 * live cast, 5 when playing the test file. The count is set when the app
 * starts, grows when a decode gives nothing, and never shrinks by itself;
 * each picture is 17 ms of lag. So past HELD_MIN, an empty access unit (es
 * NULL, size 0) follows a decode once a second. Its picture goes over the
 * one just decoded, which is never shown. Measured 2026-12-12: about half
 * of them give nothing (a try costs about 7 ms); one after every unit left
 * 4 to 8 pictures a second; taken down to 1, the decoder goes back to 2
 * every few seconds, a repeated picture each time.
 * Tried on 2026-12-10 without success: sceAvcdecSetDecodeMode(type, 0x80)
 * before sceVideodecInitLibrary took one off the file and nothing more;
 * sceAvcdecDecodeStop after each unit loses the P frames until the next
 * keyframe; sceAvcdecSetLowDelayModeNongameapp(type, 1) crashed the app. */
int video_decode(const void *au_data, unsigned int size, uint64_t pts, int display)
{
	SceAvcdecAu au;
	SceAvcdecPicture picture, *pictures[1];
	SceAvcdecArrayPicture array;
	SceUInt64 t0;
	unsigned int us;
	int ret;

	if (!dec_ready || size == 0 || size > VIDEO_MAX_AU)
		return -1;
	lock_video();
	if (frozen)
		display = 0;
	wait_buffer_free();
	memcpy(es, au_data, size);

	memset(&au, 0, sizeof(au));
	au.pts.upper = (uint32_t)(pts >> 32);
	au.pts.lower = (uint32_t)pts;
	au.dts.upper = 0xFFFFFFFF;	/* none */
	au.dts.lower = 0xFFFFFFFF;
	au.es.pBuf = es;
	au.es.size = size;

	memset(&picture, 0, sizeof(picture));
	picture.size = sizeof(picture);
	picture.frame.pixelType = SCE_AVCDEC_PIXELFORMAT_RGBA8888;
	picture.frame.framePitch = FB_PITCH;
	picture.frame.frameWidth = VIDEO_WIDTH;
	picture.frame.frameHeight = VIDEO_HEIGHT;
	picture.frame.pPicture[0] = fb[fb_next];
	pictures[0] = &picture;

	memset(&array, 0, sizeof(array));
	array.numOfElm = 1;
	array.pPicture = pictures;

	t0 = sceKernelGetProcessTimeWide();
	ret = sceAvcdecDecode(&dec, &au, &array);
	us = (unsigned int)(sceKernelGetProcessTimeWide() - t0);
	timing_decoded(pts, t0);

	stats.decoded++;
	stats.decode_us += us;
	if (us > stats.max_us)
		stats.max_us = us;
	if (ret < 0) {
		stats.errors++;
		stats.last_error = ret;
		unlock_video();
		return ret;
	}
	if (array.numOfOutput > 0) {
		uint64_t out_pts = picture_pts(&picture);
		int delay;

		since_drain++;
		if (pts - out_pts > HELD_MIN && since_drain >= DRAIN_EVERY) {
			since_drain = 0;
			if (drain(&array)) {
				out_pts = picture_pts(&picture);
				stats.drained++;
			}
		}
		delay = (int)(pts - out_pts);
		if (stats.shown == 0) {
			stats.first_out = stats.decoded;
			stats.delay_min = stats.delay_max = delay;
		}
		if (delay < stats.delay_min)
			stats.delay_min = delay;
		if (delay > stats.delay_max)
			stats.delay_max = delay;
		stats.delay_last = delay;
		if (display) {
			show(fb_next);
			timing_shown(out_pts);
			fb_next = (fb_next + 1) % NUM_FB;
			stats.shown++;
		} else {
			stats.hidden++;	/* fb_next is not on screen: reused next time */
		}
	}
	unlock_video();
	return 0;
}

void video_wait_shown(void)
{
	sceDisplayWaitSetFrameBuf();
}

void video_draw(void (*paint)(uint32_t *fb, int pitch, void *arg), void *arg)
{
	if (!fb[fb_next])
		return;
	lock_video();
	if (!frozen) {
		wait_buffer_free();
		paint(fb[fb_next], FB_PITCH, arg);
		show(fb_next);
		fb_next = (fb_next + 1) % NUM_FB;
	}
	unlock_video();
}

static void paint_fill(uint32_t *p, int pitch, void *arg)
{
	uint32_t abgr = *(const uint32_t *)arg;
	int i;

	for (i = 0; i < pitch * VIDEO_HEIGHT; i++)
		p[i] = abgr;
}

void video_fill(uint32_t abgr)
{
	video_draw(paint_fill, &abgr);
}

void video_get_stats(struct video_stats *out)
{
	*out = stats;
}

void video_reset_stats(void)
{
	memset(&stats, 0, sizeof(stats));
}

void video_reset_max(void)
{
	stats.max_us = 0;
}
