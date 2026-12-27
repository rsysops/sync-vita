/*
 * VitaSync Cast: shows a PC's screen, sent over USB through the VitaSync
 * plugin, or over Wi-Fi (vitactl.py cast). Protocol: cast_proto.h, and for
 * the Wi-Fi net_proto.h (src/VitaSync/include).
 *
 * Live mode (live.c): messages come from the plugin (vsc_next) or the
 * network (net.c), whichever brings a stream first (link.c); each H.264
 * access unit is decoded and shown at the next vblank, and the sound
 * played (audio.c). After a gap in the messages, nothing is decoded until
 * the next keyframe. With no stream coming, the idle screen (screen.c) says
 * so and how to start a cast.
 *
 * Without the plugin (no vsc_open), the app plays TEST_FILE in a loop
 * instead, as in phase 2; with no such file, a screen says why there's no
 * cast (show_no_cast).
 *
 * A control mapped to KEYBOARD opens the Vita's own keyboard (kbd.c): its
 * text is typed on the PC. KEYBOARD_LINES opens it over several lines.
 *
 * While pictures come, PS goes to the PC (input.c), not to LiveArea, and
 * START + SELECT held for 1 s opens a menu (menu.c): the controls profile,
 * and quitting the app. Without a cast, the same two buttons quit.
 *
 * Over Wi-Fi the PC pairs once with the app (a code shown on the idle
 * screen, typed on the PC, then cross on the Vita) and every datagram is
 * signed; the plugin is still needed (PS, the controls' syscalls).
 *
 * In a test build (log.h), events and counters go to LOG_FILE.
 */
#include <psp2/ctrl.h>
#include <psp2/io/fcntl.h>
#include <psp2/io/stat.h>
#include <psp2/kernel/processmgr.h>
#include <psp2/kernel/sysmem.h>
#include <psp2/kernel/threadmgr.h>
#include <psp2/power.h>
#include <stdarg.h>
#include <stdio.h>
#include <string.h>
#include "audio.h"
#include "input.h"
#include "kbd.h"
#include "link.h"
#include "live.h"
#include "log.h"
#include "menu.h"
#include "meter.h"
#include "net.h"
#include "netprobe.h"
#include "screen.h"
#include "video.h"
#include "vsc.h"

#define DATA_DIR	"ux0:data/VitaSyncCast"
#define TEST_FILE	DATA_DIR "/test.h264"
#define LOG_FILE	DATA_DIR "/log.txt"
#define METER_FILE	DATA_DIR "/overlay.bin"
#define REF_FRAMES	1
#define QUIT_HOLD_US	(1000 * 1000)
#define REPORT_US	(500 * 1000)

#ifdef APP_LOG
/* The log. log_line only queues the line in memory, under a lock held for
 * the copy; a thread of the lowest priority writes it to the memory card.
 * The card can keep a write waiting for 100 ms and more: written by the
 * caller, the lines the reader logs when the app comes back from the
 * background ("gap", the map, keymap and profiles sent again) stopped it
 * for up to 176 ms, the plugin's queue (16 messages, about 150 ms) filled,
 * and messages were dropped as "queue full" (2026-12-17, docs/TESTING.md
 * C12). Lines that don't fit are counted, and the count logged. */
#define LOG_RING	(32 * 1024)
#define LOG_CHUNK	2048

static SceUID log_fd = -1;
static SceUID log_lock = -1;
static SceUID log_sema = -1;
static SceUID log_thread = -1;
static char log_ring[LOG_RING];
static unsigned int log_head, log_tail;	/* bytes written / queued; log_lock held */
static unsigned int log_lost;		/* lines that didn't fit; log_lock held */
static volatile int log_stop;

/* Writes to the file: the log thread only (or log_line, without it). Once
 * the app has been in the background, writes to the file opened before
 * fail: it is opened again, at its end. If that fails too, the next write
 * tries again. */
static void log_write(const char *buf, int n)
{
	char note[64];
	SceUID fd;
	int ret, len;

	if (log_fd < 0)
		return;
	ret = sceIoWrite(log_fd, buf, n);
	if (ret >= 0)
		return;
	fd = sceIoOpen(LOG_FILE, SCE_O_WRONLY | SCE_O_CREAT | SCE_O_APPEND, 0777);
	if (fd < 0)
		return;
	sceIoClose(log_fd);
	log_fd = fd;
	len = snprintf(note, sizeof(note), "log opened again (write = 0x%08X)\n", ret);
	sceIoWrite(log_fd, note, len);
	sceIoWrite(log_fd, buf, n);
}

/* Takes what's queued, up to LOG_CHUNK bytes, into buf; and the count of
 * lines lost since the last call. */
static int log_take(char *buf, unsigned int *lost)
{
	unsigned int n, first;

	sceKernelLockMutex(log_lock, 1, NULL);
	n = log_tail - log_head;
	if (n > LOG_CHUNK)
		n = LOG_CHUNK;
	first = LOG_RING - log_head % LOG_RING;
	if (first > n)
		first = n;
	memcpy(buf, log_ring + log_head % LOG_RING, first);
	memcpy(buf + first, log_ring, n - first);
	log_head += n;
	*lost = log_lost;
	log_lost = 0;
	sceKernelUnlockMutex(log_lock, 1);
	return (int)n;
}

static int log_main(SceSize args, void *argp)
{
	static char buf[LOG_CHUNK];
	unsigned int lost;
	int n, stopping;

	(void)args;
	(void)argp;
	do {
		sceKernelWaitSema(log_sema, 1, NULL);
		stopping = log_stop;
		while ((n = log_take(buf, &lost)) > 0 || lost) {
			if (lost) {
				char note[64];
				int len = snprintf(note, sizeof(note),
						   "(%u lines lost: the log fell behind)\n", lost);

				log_write(note, len);
			}
			log_write(buf, n);
		}
	} while (!stopping);
	return sceKernelExitDeleteThread(0);
}

/* Starts the log thread: until then, and if it can't start, log_line
 * writes the lines itself. */
static void log_start(void)
{
	log_sema = sceKernelCreateSema("vsc_log", 0, 0, 1 << 30, NULL);
	if (log_sema < 0)
		return;
	log_thread = sceKernelCreateThread("vsc_log", log_main, 120, 0x2000, 0, 0, NULL);
	if (log_thread >= 0 && sceKernelStartThread(log_thread, 0, NULL) < 0) {
		sceKernelDeleteThread(log_thread);
		log_thread = -1;
	}
}

/* Writes what's queued, and closes the file: a line after this is dropped. */
static void log_end(void)
{
	if (log_thread >= 0) {
		log_stop = 1;
		sceKernelSignalSema(log_sema, 1);
		sceKernelWaitThreadEnd(log_thread, NULL, NULL);
	}
	sceKernelLockMutex(log_lock, 1, NULL);
	log_thread = -1;
	if (log_fd >= 0)
		sceIoClose(log_fd);
	log_fd = -1;
	sceKernelUnlockMutex(log_lock, 1);
}

void log_line(const char *fmt, ...)
{
	char buf[256];
	unsigned int first;
	va_list ap;
	int n;

	va_start(ap, fmt);
	n = vsnprintf(buf, sizeof(buf) - 1, fmt, ap);
	va_end(ap);
	if (n < 0 || log_lock < 0)
		return;
	if (n > (int)sizeof(buf) - 2)
		n = sizeof(buf) - 2;
	buf[n++] = '\n';
	sceKernelLockMutex(log_lock, 1, NULL);
	if (log_thread < 0) {
		log_write(buf, n);
	} else if (log_tail - log_head + n > LOG_RING) {
		log_lost++;
	} else {
		first = LOG_RING - log_tail % LOG_RING;
		if (first > (unsigned int)n)
			first = n;
		memcpy(log_ring + log_tail % LOG_RING, buf, first);
		memcpy(log_ring, buf + first, n - first);
		log_tail += n;
	}
	sceKernelUnlockMutex(log_lock, 1);
	if (log_thread >= 0)
		sceKernelSignalSema(log_sema, 1);
}
#endif /* APP_LOG */

static SceUInt64 held_since;

/* START + SELECT held for QUIT_HOLD_US. */
static int quit_requested(void)
{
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

/* Keeps the Vita out of standby; with screen != 0 also keeps the screen lit
 * (no dimming, no OLED off), as the plugin does while it captures. */
static void keep_awake(int screen)
{
	sceKernelPowerTick(SCE_KERNEL_POWER_TICK_DISABLE_AUTO_SUSPEND);
	if (screen) {
		sceKernelPowerTick(SCE_KERNEL_POWER_TICK_DISABLE_OLED_OFF);
		sceKernelPowerTick(SCE_KERNEL_POWER_TICK_DISABLE_OLED_DIMMING);
	}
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
			keep_awake(1);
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

static void log_decoder(void)
{
	struct video_stats vs;

	video_get_stats(&vs);
	log_line("live decoder: picture delay %d AUs now, %d to %d since the start; "
		 "%u drained",
		 vs.delay_last, vs.delay_min, vs.delay_max, vs.drained);
}

/* Until the next report, passing on at once what the PC should know sooner.
 * Only the drop count: the rest (averages, pictures shown) is per period. */
static void wait_report(struct vsc_app_stats *rep)
{
	SceUInt64 until = now_us() + REPORT_US, now;
	uint32_t dropped;

	while ((now = now_us()) < until) {
		if (live_wait_drop((unsigned int)(until - now), &dropped)) {
			rep->dropped = dropped;
			link_report(rep);
		}
	}
}

/* While a stream plays, START + SELECT opens the menu, which can quit;
 * otherwise, or without the input thread, they quit. */
static int live_quit(int menu)
{
	if (menu_quit_chosen())
		return 1;
	if (menu && live_streaming()) {
		held_since = 0;
		return 0;
	}
	return quit_requested();
}

/* The menu's "FPS and latency", kept from one start to the next: one byte.
 * Main thread: the memory card can keep a write waiting. */
static int meter_kept;

static void meter_load(void)
{
	uint8_t mode = METER_OFF;
	SceUID fd = sceIoOpen(METER_FILE, SCE_O_RDONLY, 0);

	if (fd >= 0) {
		if (sceIoRead(fd, &mode, 1) != 1)
			mode = METER_OFF;
		sceIoClose(fd);
	}
	menu_set_meter(mode);
	meter_kept = menu_meter();
	if (meter_kept)
		video_time_vblanks();
}

static void meter_keep(void)
{
	uint8_t mode = (uint8_t)menu_meter();
	SceUID fd;
	int ret;

	if (mode == meter_kept)
		return;
	meter_kept = mode;
	if (mode)
		video_time_vblanks();
	fd = sceIoOpen(METER_FILE, SCE_O_WRONLY | SCE_O_CREAT | SCE_O_TRUNC, 0666);
	ret = fd < 0 ? fd : sceIoWrite(fd, &mode, 1);
	if (fd >= 0)
		sceIoClose(fd);
	if (ret != 1)
		log_line("label: not kept for the next start: 0x%08X", ret);
}

/* Over each picture: the front screen's zones, the label, then the menu. */
static void paint_over(uint32_t *fb, int pitch)
{
	input_paint_zones(fb, pitch);
	meter_paint(fb, pitch, menu_meter());
	menu_paint(fb, pitch);
}

static void play_live(void)
{
	struct vsc_app_stats rep;
	struct audio_stats as;
	uint32_t last_shown = 0;
	int live = 0, ticking = 0, menu = 1;
	int ret = audio_init();

	if (ret < 0)
		log_line("no sound: audio_init = 0x%08X", ret);
	ret = menu_start();		/* before the threads that use it */
	if (ret < 0) {
		log_line("no menu: menu_start = 0x%08X", ret);
		menu = 0;
	}
	meter_load();
	video_set_overlay(paint_over);
	/* Before the reader, which takes from both (link.h). Without it,
	 * the cast comes over USB only. */
	net_start();
	ret = live_start();
	if (ret < 0) {
		char detail[64];

		log_line("live_start = 0x%08X", ret);
		snprintf(detail, sizeof(detail), "live_start = 0x%08X", ret);
		screen_set(SCREEN_FAILED, detail);
		ticking = 1;	/* no decoder thread to do it */
	}
	ret = input_start();
	if (ret < 0) {
		log_line("no controls to the PC: input_start = 0x%08X", ret);
		menu = 0;
	}
	ret = kbd_start();
	if (ret < 0)
		log_line("no keyboard: kbd_start = 0x%08X", ret);
	while (!live_quit(menu)) {
		meter_keep();
		live_get_stats(&rep);
		link_report(&rep);
		/* Pictures shown since the last report, or the keyboard open
		 * (no pictures shown then): a cast is running, keep the screen
		 * lit. Without one (idle screen) let it dim and turn off, but
		 * stay out of standby as before. */
		if (rep.shown != last_shown || kbd_is_open()) {
			if (!live) {
				/* Lights a screen that dimmed or went dark
				 * while nothing came: the tick undoes the
				 * dimming, but an OLED already off stays off
				 * without the display-on request (seen
				 * 2026-12-08). */
				sceKernelPowerTick(SCE_KERNEL_POWER_TICK_DEFAULT);
				ret = scePowerRequestDisplayOn();
				log_line("stream: screen kept on (display on = 0x%08X)", ret);
				live = 1;
			}
		} else if (live) {
			log_line("stream stopped: screen may dim");
			log_decoder();
			live = 0;
		}
		last_shown = rep.shown;
		keep_awake(live);
		if (ticking) {
			SceUInt64 until = now_us() + REPORT_US;

			while (now_us() < until && !live_quit(menu)) {
				screen_tick();
				sceKernelDelayThread(SCREEN_TICK_US);
			}
		} else {
			wait_report(&rep);
		}
	}
	kbd_stop();
	input_stop();
	live_stop();
	net_stop();
	meter_keep();
	menu_stop();
	audio_fini();
	live_get_stats(&rep);
	audio_get_stats(&as);
	link_report(&rep);
	log_line("live: %u decoded, %u shown, %u hidden, %u dropped, %u errors; sound: "
		 "%u messages, %u underruns (%u ms made up, %u ms silent), %u trimmed, "
		 "%u padded, %u overflows",
		 rep.decoded, rep.shown, rep.hidden, rep.dropped, rep.errors,
		 rep.audio_msgs, rep.audio_underruns, as.bridged_ms, as.silent_ms, rep.audio_trimmed,
		 rep.audio_padded, rep.audio_overflows);
	log_decoder();
}

/* Why there's no cast: ret is what vsc_open returned, loaded whether the
 * plugin has it. */
static void show_no_cast(int ret, int loaded)
{
	char detail[64];

	if (ret >= 0) {		/* another protocol */
		screen_set(ret < VSC_PROTOCOL ? SCREEN_OLD_PLUGIN : SCREEN_OLD_APP, NULL);
	} else if (loaded) {	/* it has the call, but couldn't start (memory) */
		snprintf(detail, sizeof(detail), "vsc_open = 0x%08X", ret);
		screen_set(SCREEN_FAILED, detail);
	} else {
		screen_set(SCREEN_NO_PLUGIN, NULL);
	}
}

/* With the idle screen's spinner turning. */
static void wait_quit(void)
{
	while (!quit_requested()) {
		screen_tick();
		sceKernelDelayThread(SCREEN_TICK_US);
	}
}

int main(void)
{
	const char *what = "";
	unsigned char *data = NULL;
	SceUID file_uid = -1;
	struct vsc_status st;
	int ret, size, loaded;

	sceIoMkdir(DATA_DIR, 0777);	/* paired.bin and overlay.bin too */
#ifdef APP_LOG
	log_lock = sceKernelCreateMutex("vsc_log", 0, 0, NULL);
	log_fd = sceIoOpen(LOG_FILE, SCE_O_WRONLY | SCE_O_CREAT | SCE_O_TRUNC, 0777);
	if (log_lock >= 0)
		log_start();
#endif
	log_line("VitaSync Cast " APP_VERSION " (video, sound, controls, keyboard and PS to the PC)");
	ret = screen_init();
	if (ret < 0)
		log_line("no idle screen, plain colours: screen_init = 0x%08X", ret);

	ret = video_init(REF_FRAMES, &what);
	if (ret < 0) {
		char detail[96];

		log_line("setup failed: %s = 0x%08X (sceSysmoduleLoadModule(AVCDEC) = 0x%08X)",
			 what, ret, module_load_result);
		snprintf(detail, sizeof(detail), "%s = 0x%08X", what, ret);
		screen_set(SCREEN_FAILED, detail);
		wait_quit();
		goto done;
	}
	log_line("decoder ready: %dx%d, %d reference frame(s)",
		 VIDEO_WIDTH, VIDEO_HEIGHT, REF_FRAMES);
#ifdef NETPROBE
	netprobe_run();
	goto done;
#endif

	ret = screen_plugin_status(&st);
	if (ret == 0)
		log_line("plugin %s (build %u), state 0x%X", st.plugin,
			 (unsigned int)st.plugin_build, (unsigned int)st.flags);
	else
		log_line("no plugin state: vsc_status = 0x%08X", ret);

	/* Without the plugin, vsc_open must not be called (vsc.h). Its stub is
	 * logged: the app takes the plugin for missing if it looks unusual. */
	loaded = vsc_present(vsc_open);
	{
		const volatile uint32_t *o = (const void *)vsc_open;
		const volatile uint32_t *s = (const void *)vsc_status;

		log_line("stubs: vsc_open %08X %08X %08X, vsc_status %08X %08X %08X",
			 (unsigned int)o[0], (unsigned int)o[1], (unsigned int)o[2],
			 (unsigned int)s[0], (unsigned int)s[1], (unsigned int)s[2]);
	}
	ret = loaded ? vsc_open(VSC_OPEN_MAGIC, APP_VERSION) : -1;
	if (ret == VSC_PROTOCOL) {
		log_line("live: plugin protocol %d", ret);
		play_live();
		vsc_close();
		goto done;
	}
	log_line("no plugin cast (vsc_open = 0x%08X): test file", ret);

	size = load_file(TEST_FILE, &file_uid, &data);
	if (size <= 0) {
		log_line("no test file: %s (0x%08X)", TEST_FILE, size);
		show_no_cast(ret, loaded);
		wait_quit();
		goto done;
	}
	log_line("playing %s (%d bytes)", TEST_FILE, size);
	play_file(data, size);

done:
	log_line("quit");
#ifdef APP_LOG
	if (log_lock >= 0)
		log_end();
#endif
	video_fini();
	screen_fini();
	if (file_uid >= 0)
		sceKernelFreeMemBlock(file_uid);
	sceKernelExitProcess(0);
	return 0;
}
