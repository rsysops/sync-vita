/*
 * VitaSync Cast: shows a PC's screen and plays its sound, sent over USB
 * through the VitaSync plugin (see the plan in the repository's docs).
 *
 * This first version (phase 2) proves the decoder on its own: it plays
 * TEST_FILE, an Annex B H.264 stream (960x544, access unit delimiters on),
 * in a loop at the display's rate, and writes the decode timings to
 * LOG_FILE after each pass. Hold START + SELECT for 1 s to quit.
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

#define DATA_DIR	"ux0:data/VitaSyncCast"
#define TEST_FILE	DATA_DIR "/test.h264"
#define LOG_FILE	DATA_DIR "/log.txt"
#define REF_FRAMES	1
#define QUIT_HOLD_US	(1000 * 1000)

#define COLOUR_NO_FILE	0xFF402000u	/* dark blue: no test file */
#define COLOUR_FAILED	0xFF000040u	/* dark red: setup failed */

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
		held_since = sceKernelGetProcessTimeWide();
	return sceKernelGetProcessTimeWide() - held_since >= QUIT_HOLD_US;
}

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
		SceUInt64 t0 = sceKernelGetProcessTimeWide();
		unsigned int frames = 0;
		int pos = next_au(data, size, 0);

		video_reset_stats();
		while (pos < size) {
			int end = next_au(data, size, pos + 5);

			if (quit_requested())
				return;
			video_decode(data + pos, end - pos, pts++);
			video_wait_shown();
			sceKernelPowerTick(SCE_KERNEL_POWER_TICK_DISABLE_AUTO_SUSPEND);
			frames++;
			pos = end;
		}
		video_get_stats(&s);
		{
			double secs = (sceKernelGetProcessTimeWide() - t0) / 1e6;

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

int main(void)
{
	const char *what = "";
	unsigned char *data = NULL;
	SceUID file_uid = -1;
	int ret, size;

	sceIoMkdir(DATA_DIR, 0777);
	log_fd = sceIoOpen(LOG_FILE, SCE_O_WRONLY | SCE_O_CREAT | SCE_O_TRUNC, 0777);
	log_line("VitaSync Cast (phase 2: decoder test)");

	ret = video_init(REF_FRAMES, &what);
	if (ret < 0) {
		log_line("setup failed: %s = 0x%08X (sceSysmoduleLoadModule(AVCDEC) = 0x%08X)",
			 what, ret, module_load_result);
		video_fill(COLOUR_FAILED);
		goto wait_quit;
	}
	log_line("decoder ready: %dx%d, %d reference frame(s); "
		 "sceSysmoduleLoadModule(AVCDEC) = 0x%08X",
		 VIDEO_WIDTH, VIDEO_HEIGHT, REF_FRAMES, module_load_result);

	size = load_file(TEST_FILE, &file_uid, &data);
	if (size <= 0) {
		log_line("no test file: %s (0x%08X)", TEST_FILE, size);
		video_fill(COLOUR_NO_FILE);
		goto wait_quit;
	}
	log_line("playing %s (%d bytes)", TEST_FILE, size);
	play_file(data, size);
	goto done;

wait_quit:
	while (!quit_requested())
		sceKernelDelayThread(50 * 1000);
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
