/*
 * VitaSync Cast: shows a PC's screen, sent over USB through the VitaSync
 * plugin (vitactl.py cast). Protocol: src/VitaSync/include/cast_proto.h.
 *
 * Live mode: messages come from the plugin (vsc_next); each H.264 access
 * unit is decoded and shown at the next vblank. After a gap in the
 * messages, nothing is decoded until the next keyframe. A grey screen
 * means no stream is coming.
 *
 * Without the plugin (vsc_open fails), the app plays TEST_FILE in a loop
 * instead, as in phase 2.
 *
 * Events and counters go to LOG_FILE. Hold START + SELECT for 1 s to quit.
 */
#include <psp2/ctrl.h>
#include <psp2/io/fcntl.h>
#include <psp2/io/stat.h>
#include <psp2/kernel/processmgr.h>
#include <psp2/kernel/sysmem.h>
#include <psp2/power.h>
#include <stdarg.h>
#include <stdio.h>
#include <string.h>
#include "video.h"
#include "vsc.h"

#define DATA_DIR	"ux0:data/VitaSyncCast"
#define TEST_FILE	DATA_DIR "/test.h264"
#define LOG_FILE	DATA_DIR "/log.txt"
#define REF_FRAMES	1
#define QUIT_HOLD_US	(1000 * 1000)
#define REPORT_US	(500 * 1000)
#define IDLE_GREY_US	(2 * 1000 * 1000)
#define LAG_MAX		2	/* messages waiting before a picture is not shown */

#define COLOUR_NO_FILE	0xFF402000u	/* dark blue: no test file */
#define COLOUR_FAILED	0xFF000040u	/* dark red: setup failed */
#define COLOUR_WAITING	0xFF303030u	/* grey: no stream */

static SceUID log_fd = -1;

static void log_line(const char *fmt, ...)
{
	char buf[256];
	va_list ap;
	int n;

	va_start(ap, fmt);
	n = vsnprintf(buf, sizeof(buf) - 1, fmt, ap);
	va_end(ap);
	if (n < 0)
		return;
	if (n > (int)sizeof(buf) - 2)
		n = sizeof(buf) - 2;
	buf[n++] = '\n';
	if (log_fd >= 0)
		sceIoWrite(log_fd, buf, n);
}

static SceUInt64 now_us(void)
{
	return sceKernelGetProcessTimeWide();
}

/* START + SELECT held for QUIT_HOLD_US. */
static int quit_requested(void)
{
	static SceUInt64 held_since;
	SceCtrlData pad;

	memset(&pad, 0, sizeof(pad));
	sceCtrlPeekBufferPositive(0, &pad, 1);
	if ((pad.buttons & (SCE_CTRL_START | SCE_CTRL_SELECT)) !=
	    (SCE_CTRL_START | SCE_CTRL_SELECT)) {
		held_since = 0;
		return 0;
	}
	if (!held_since)
		held_since = now_us();
	return now_us() - held_since >= QUIT_HOLD_US;
}

/* ---- Live mode ---- */

static unsigned char msg_buf[CAST_PAYLOAD_MAX];
static unsigned char au_buf[VIDEO_MAX_AU];

static void report(unsigned int dropped)
{
	static struct video_stats last;
	struct vsc_app_stats rep;
	struct video_stats vs;

	video_get_stats(&vs);
	memset(&rep, 0, sizeof(rep));
	rep.decoded = vs.decoded;
	rep.shown = vs.shown;
	rep.errors = vs.errors;
	rep.dropped = dropped;
	rep.last_error = vs.last_error;
	if (vs.decoded > last.decoded)
		rep.decode_avg_us = (uint32_t)((vs.decode_us - last.decode_us) /
					       (vs.decoded - last.decoded));
	rep.decode_max_us = vs.max_us;
	vsc_report(&rep);
	last = vs;
	video_reset_max();
}

static void play_live(void)
{
	SceUInt64 last_msg = 0, next_report = 0;
	unsigned int last_seq = 0, au_len = 0, dropped = 0;
	int have_seq = 0, waiting_key = 1, skipping = 0, streaming = 0;
	uint64_t pts = 0;

	video_fill(COLOUR_WAITING);

	while (!quit_requested()) {
		struct vsc_info info;
		SceUInt64 t = now_us();
		int n;

		if (t >= next_report) {
			next_report = t + REPORT_US;
			report(dropped);
			sceKernelPowerTick(SCE_KERNEL_POWER_TICK_DISABLE_AUTO_SUSPEND);
		}
		if (streaming && t - last_msg > IDLE_GREY_US) {
			log_line("no stream for %d s", IDLE_GREY_US / 1000000);
			video_fill(COLOUR_WAITING);
			streaming = 0;
		}

		n = vsc_next(&info, msg_buf, sizeof(msg_buf), 100 * 1000);
		if (n == 0)
			continue;
		if (n < 0) {
			log_line("vsc_next = 0x%08X", n);
			sceKernelDelayThread(100 * 1000);
			continue;
		}
		last_msg = now_us();
		if (have_seq && info.seq != last_seq + 1) {
			log_line("gap: seq %u after %u", info.seq, last_seq);
			dropped++;
			waiting_key = 1;
			au_len = 0;
			skipping = 0;
		}
		have_seq = 1;
		last_seq = info.seq;

		switch (info.type) {
		case CAST_MSG_CONFIG:
			if (n >= (int)sizeof(struct cast_config)) {
				const struct cast_config *c = (const void *)msg_buf;

				log_line("config: %ux%u, %u fps, sound %u Hz x %u, offset %u ms",
					 c->width, c->height, c->fps, c->audio_rate,
					 c->audio_channels, c->av_offset_ms);
			}
			streaming = 1;
			break;
		case CAST_MSG_STOP:
			log_line("stop");
			au_len = 0;
			waiting_key = 1;
			skipping = 0;
			have_seq = 0;
			streaming = 0;
			video_fill(COLOUR_WAITING);
			break;
		case CAST_MSG_VIDEO:
			streaming = 1;
			if (au_len == 0) {
				/* First piece of an access unit. */
				skipping = waiting_key && !(info.flags & CAST_F_KEYFRAME);
				if (skipping)
					dropped++;
			}
			if (!skipping) {
				if (au_len + (unsigned int)n > sizeof(au_buf)) {
					log_line("access unit over %u bytes: dropped",
						 (unsigned int)sizeof(au_buf));
					skipping = 1;
					waiting_key = 1;
					dropped++;
				} else {
					memcpy(au_buf + au_len, msg_buf, n);
				}
			}
			au_len += n;
			if (info.flags & CAST_F_CONTINUED)
				break;
			if (!skipping) {
				/* The PC's frame clock runs a little faster than the
				 * Vita's display (the queue grew by one frame every
				 * 8-10 s, 2026-12-07): when frames wait, one isn't
				 * shown, so the delay stays under LAG_MAX frames. */
				int r = video_decode(au_buf, au_len, pts++,
						     info.queued <= LAG_MAX);

				if (r == 0) {
					waiting_key = 0;
				} else {
					log_line("decode = 0x%08X (%u bytes)", r, au_len);
					waiting_key = 1;
				}
			}
			au_len = 0;
			skipping = 0;
			break;
		default:
			break;	/* AUDIO: phase 4 */
		}
	}
	report(dropped);
}

/* ---- Test file (no plugin) ---- */

/* Reads the whole file into a memory block. Returns its size, or < 0. */
static int load_file(const char *path, SceUID *uid, unsigned char **data)
{
	SceIoStat st;
	SceUID fd;
	int size, got;

	if (sceIoGetstat(path, &st) < 0)
		return -1;
	size = (int)st.st_size;
	*uid = sceKernelAllocMemBlock("vsc_file", SCE_KERNEL_MEMBLOCK_TYPE_USER_RW,
				      (size + 0xFFF) & ~0xFFF, NULL);
	if (*uid < 0)
		return *uid;
	sceKernelGetMemBlockBase(*uid, (void **)data);
	fd = sceIoOpen(path, SCE_O_RDONLY, 0);
	if (fd < 0)
		return fd;
	got = sceIoRead(fd, *data, size);
	sceIoClose(fd);
	return got == size ? size : -1;
}

/* Start of the access unit at or after pos: a 4-byte start code followed by
 * an access unit delimiter (NAL type 9). Returns len if there is none. */
static int next_au(const unsigned char *d, int len, int pos)
{
	for (; pos + 4 < len; pos++)
		if (d[pos] == 0 && d[pos + 1] == 0 && d[pos + 2] == 0 &&
		    d[pos + 3] == 1 && (d[pos + 4] & 0x1F) == 9)
			return pos;
	return len;
}

static void play_file(const unsigned char *data, int size)
{
	unsigned int pass = 0;
	uint64_t pts = 0;

	for (;;) {
		struct video_stats s;
		SceUInt64 t0 = now_us();
		unsigned int frames = 0;
		int pos = next_au(data, size, 0);

		video_reset_stats();
		while (pos < size) {
			int end = next_au(data, size, pos + 5);

			if (quit_requested())
				return;
			video_decode(data + pos, end - pos, pts++, 1);
			video_wait_shown();
			sceKernelPowerTick(SCE_KERNEL_POWER_TICK_DISABLE_AUTO_SUSPEND);
			frames++;
			pos = end;
		}
		video_get_stats(&s);
		{
			double secs = (now_us() - t0) / 1e6;

			log_line("pass %u: %u AUs, %u shown, %u errors (last 0x%08X), "
				 "decode avg %.2f ms max %.2f ms, %.1f fps; first picture "
				 "after %u decodes, picture delay %d to %d AUs",
				 ++pass, s.decoded, s.shown, s.errors, s.last_error,
				 s.decoded ? s.decode_us / 1000.0 / s.decoded : 0.0,
				 s.max_us / 1000.0, secs > 0 ? frames / secs : 0.0,
				 s.first_out, s.delay_min, s.delay_max);
		}
		if (frames == 0)
			return;		/* no access unit delimiter in the file */
	}
}

static void wait_quit(void)
{
	while (!quit_requested())
		sceKernelDelayThread(50 * 1000);
}

int main(void)
{
	const char *what = "";
	unsigned char *data = NULL;
	SceUID file_uid = -1;
	int ret, size;

	sceIoMkdir(DATA_DIR, 0777);
	log_fd = sceIoOpen(LOG_FILE, SCE_O_WRONLY | SCE_O_CREAT | SCE_O_TRUNC, 0777);
	log_line("VitaSync Cast (phase 3: live video)");

	ret = video_init(REF_FRAMES, &what);
	if (ret < 0) {
		log_line("setup failed: %s = 0x%08X (sceSysmoduleLoadModule(AVCDEC) = 0x%08X)",
			 what, ret, module_load_result);
		video_fill(COLOUR_FAILED);
		wait_quit();
		goto done;
	}
	log_line("decoder ready: %dx%d, %d reference frame(s)",
		 VIDEO_WIDTH, VIDEO_HEIGHT, REF_FRAMES);

	ret = vsc_open();
	if (ret == CAST_PROTOCOL) {
		log_line("live: plugin protocol %d", ret);
		play_live();
		vsc_close();
		goto done;
	}
	log_line("no plugin cast (vsc_open = 0x%08X): test file", ret);

	size = load_file(TEST_FILE, &file_uid, &data);
	if (size <= 0) {
		log_line("no test file: %s (0x%08X)", TEST_FILE, size);
		video_fill(COLOUR_NO_FILE);
		wait_quit();
		goto done;
	}
	log_line("playing %s (%d bytes)", TEST_FILE, size);
	play_file(data, size);

done:
	log_line("quit");
	if (log_fd >= 0)
		sceIoClose(log_fd);
	video_fini();
	if (file_uid >= 0)
		sceKernelFreeMemBlock(file_uid);
	sceKernelExitProcess(0);
	return 0;
}
