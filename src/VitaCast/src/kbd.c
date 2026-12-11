/* The Vita's system keyboard over the cast: see kbd.h. */
#include <psp2/apputil.h>
#include <psp2/common_dialog.h>
#include <psp2/display.h>
#include <psp2/gxm.h>
#include <psp2/ime_dialog.h>
#include <psp2/kernel/sysmem.h>
#include <psp2/kernel/threadmgr.h>
#include <psp2/system_param.h>
#include <string.h>
#include "input.h"
#include "kbd.h"
#include "log.h"
#include "video.h"

#define NUM_BUF		3
#define PITCH		VIDEO_WIDTH
#define BUF_BYTES	(PITCH * VIDEO_HEIGHT * 4)
#define ALIGN(x, a)	(((x) + (a) - 1) & ~((a) - 1))
#define TEXT_MAX	256		/* characters the dialog takes */
#define WAIT_US		(100 * 1000)
#define ABORT_FRAMES	120		/* frames the dialog gets to close when aborted */

static SceUID thread = -1, sema = -1;
static volatile int quit, is_open;
static volatile int want_lines;		/* the next dialog: several lines */

/* GXM, set up on first use and kept until kbd_stop. */
static int gxm_ready, gxm_inited;
static SceUID buf_uid[NUM_BUF] = {-1, -1, -1}, depth_uid = -1;
static void *buf[NUM_BUF], *depth;
static int buf_mapped[NUM_BUF], depth_mapped;
static SceGxmSyncObject *sync[NUM_BUF];
static int cur;			/* the buffer last queued */

static SceWChar16 text[TEXT_MAX + 1];

struct display_data {
	void *base;
};

/* GXM's display thread: shows a buffer once the dialog's drawing into it is
 * done, and returns once it is on screen (so only one waits at a time). */
static void display_cb(const void *data)
{
	const struct display_data *d = data;
	SceDisplayFrameBuf fb = {
		.size = sizeof(SceDisplayFrameBuf),
		.base = d->base,
		.pitch = PITCH,
		.pixelformat = SCE_DISPLAY_PIXELFORMAT_A8B8G8R8,
		.width = VIDEO_WIDTH,
		.height = VIDEO_HEIGHT,
	};

	sceDisplaySetFrameBuf(&fb, SCE_DISPLAY_SETBUF_NEXTFRAME);
	sceDisplayWaitSetFrameBuf();
}

static SceUID alloc(const char *name, SceKernelMemBlockType type, unsigned int size,
		    unsigned int align, void **base)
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

static void gxm_fini(void)
{
	int i;

	if (gxm_inited)
		sceGxmDisplayQueueFinish();
	for (i = 0; i < NUM_BUF; i++) {
		if (sync[i])
			sceGxmSyncObjectDestroy(sync[i]);
		sync[i] = NULL;
		if (buf_mapped[i])
			sceGxmUnmapMemory(buf[i]);
		buf_mapped[i] = 0;
		if (buf_uid[i] >= 0)
			sceKernelFreeMemBlock(buf_uid[i]);
		buf_uid[i] = -1;
	}
	if (depth_mapped)
		sceGxmUnmapMemory(depth);
	depth_mapped = 0;
	if (depth_uid >= 0)
		sceKernelFreeMemBlock(depth_uid);
	depth_uid = -1;
	if (gxm_inited)
		sceGxmTerminate();
	gxm_inited = 0;
	gxm_ready = 0;
}

/* GXM and the buffers the dialog draws into. 0 or < 0 (logged). */
static int gxm_setup(void)
{
	SceGxmInitializeParams params;
	SceAppUtilInitParam ainit;
	SceAppUtilBootParam aboot;
	SceCommonDialogConfigParam cfg;
	const char *what;
	int i, ret;

	if (gxm_ready)
		return 0;

	/* The dialog's language and which of cross or circle is OK: the
	 * system's. */
	memset(&ainit, 0, sizeof(ainit));
	memset(&aboot, 0, sizeof(aboot));
	ret = sceAppUtilInit(&ainit, &aboot);
	sceCommonDialogConfigParamInit(&cfg);
	if (ret >= 0) {
		sceAppUtilSystemParamGetInt(SCE_SYSTEM_PARAM_ID_LANG, (int *)&cfg.language);
		sceAppUtilSystemParamGetInt(SCE_SYSTEM_PARAM_ID_ENTER_BUTTON,
					    (int *)&cfg.enterButtonAssign);
	} else {
		log_line("keyboard: sceAppUtilInit = 0x%08X (dialog in its default language)", ret);
	}
	sceCommonDialogSetConfigParam(&cfg);

	memset(&params, 0, sizeof(params));
	params.flags = 0;
	params.displayQueueMaxPendingCount = 1;
	params.displayQueueCallback = display_cb;
	params.displayQueueCallbackDataSize = sizeof(struct display_data);
	params.parameterBufferSize = SCE_GXM_DEFAULT_PARAMETER_BUFFER_SIZE;
	ret = sceGxmInitialize(&params);
	if (ret < 0) {
		what = "sceGxmInitialize";
		goto fail;
	}
	gxm_inited = 1;

	for (i = 0; i < NUM_BUF; i++) {
		buf_uid[i] = alloc("vsc_kbd_fb", SCE_KERNEL_MEMBLOCK_TYPE_USER_CDRAM_RW,
				   BUF_BYTES, 256 * 1024, &buf[i]);
		if ((ret = buf_uid[i]) < 0) {
			what = "display buffer";
			goto fail;
		}
		ret = sceGxmMapMemory(buf[i], ALIGN(BUF_BYTES, 256 * 1024),
				      SCE_GXM_MEMORY_ATTRIB_RW);
		if (ret < 0) {
			what = "sceGxmMapMemory (display)";
			goto fail;
		}
		buf_mapped[i] = 1;
		ret = sceGxmSyncObjectCreate(&sync[i]);
		if (ret < 0) {
			sync[i] = NULL;
			what = "sceGxmSyncObjectCreate";
			goto fail;
		}
	}

	/* 960 and 544 are already multiples of the 32-pixel tile. */
	depth_uid = alloc("vsc_kbd_depth", SCE_KERNEL_MEMBLOCK_TYPE_USER_RW_UNCACHE,
			  VIDEO_WIDTH * VIDEO_HEIGHT * 4, 4096, &depth);
	if ((ret = depth_uid) < 0) {
		what = "depth buffer";
		goto fail;
	}
	ret = sceGxmMapMemory(depth, ALIGN(VIDEO_WIDTH * VIDEO_HEIGHT * 4, 4096),
			      SCE_GXM_MEMORY_ATTRIB_RW);
	if (ret < 0) {
		what = "sceGxmMapMemory (depth)";
		goto fail;
	}
	depth_mapped = 1;

	cur = 0;
	gxm_ready = 1;
	log_line("keyboard: GXM ready");
	return 0;

fail:
	log_line("keyboard: %s = 0x%08X", what, ret);
	gxm_fini();
	return ret < 0 ? ret : -1;
}

/* The dialog drawn into the next buffer, which is then queued for display.
 * The dialog covers the whole screen: the buffers hold the frozen picture
 * from the start (one copy each), and nothing is written into them by the
 * CPU while the dialog shows. A copy at each frame (2026-12-08) tore: a
 * buffer was written while still on screen. */
static void frame(void)
{
	SceCommonDialogUpdateParam up;
	struct display_data dd;
	int next = (cur + 1) % NUM_BUF, ret;

	memset(&up, 0, sizeof(up));
	up.renderTarget.colorFormat = SCE_GXM_COLOR_FORMAT_A8B8G8R8;
	up.renderTarget.surfaceType = SCE_GXM_COLOR_SURFACE_LINEAR;
	up.renderTarget.width = VIDEO_WIDTH;
	up.renderTarget.height = VIDEO_HEIGHT;
	up.renderTarget.strideInPixels = PITCH;
	up.renderTarget.colorSurfaceData = buf[next];
	up.renderTarget.depthSurfaceData = depth;
	up.displaySyncObject = sync[next];
	ret = sceCommonDialogUpdate(&up);
	if (ret < 0) {
		static int logged;

		if (!logged++)
			log_line("keyboard: sceCommonDialogUpdate = 0x%08X", ret);
	}
	dd.base = buf[next];
	sceGxmDisplayQueueAddEntry(sync[cur], sync[next], &dd);
	cur = next;
}

/* The frozen picture alone on screen, through the queue, once nothing else
 * is queued: no part of the dialog stays if no new picture comes. */
static void show_picture(const void *picture)
{
	struct display_data dd;
	int next = (cur + 1) % NUM_BUF;

	sceGxmDisplayQueueFinish();
	memcpy(buf[next], picture, BUF_BYTES);
	dd.base = buf[next];
	sceGxmDisplayQueueAddEntry(sync[cur], sync[next], &dd);
	cur = next;
	sceGxmDisplayQueueFinish();
}

static unsigned int utf16_len(const SceWChar16 *s)
{
	unsigned int n = 0;

	while (n < TEXT_MAX && s[n])
		n++;
	return n;
}

/* Line breaks as \n, which the keymap types as Enter: \r\n and a lone \r
 * become \n. Counts what came in (*cr, *lf), for the log. Returns the new
 * length. */
static unsigned int newlines(SceWChar16 *s, unsigned int len, unsigned int *cr,
			     unsigned int *lf)
{
	unsigned int i, n = 0;

	*cr = *lf = 0;
	for (i = 0; i < len; i++) {
		if (s[i] == u'\n')
			++*lf;
		if (s[i] != u'\r') {
			s[n++] = s[i];
			continue;
		}
		++*cr;
		if (i + 1 < len && s[i + 1] == u'\n')
			continue;	/* the \n that follows stays */
		s[n++] = u'\n';
	}
	s[n] = 0;
	return n;
}

static void run_dialog(void)
{
	static const SceWChar16 title[] = u"Text for the PC";
	static SceWChar16 empty[1];
	SceImeDialogParam param;
	SceImeDialogResult result;
	SceCommonDialogStatus status;
	unsigned int frames = 0, abort_frames = 0, i, len, cr, lf;
	SceUInt64 t0;
	const void *shown;
	int ret, lines = want_lines;

	if (gxm_setup() < 0)
		return;
	/* The picture on screen stays as it is while frozen (the decoder
	 * only writes the buffers that aren't): none of ours is on screen
	 * yet, so all three can take it now. */
	shown = video_freeze(1);
	for (i = 0; i < NUM_BUF; i++)
		memcpy(buf[i], shown, BUF_BYTES);

	memset(text, 0, sizeof(text));
	sceImeDialogParamInit(&param);
	param.supportedLanguages = 0;		/* the system's */
	param.languagesForced = SCE_FALSE;
	param.type = SCE_IME_TYPE_DEFAULT;
	/* Several lines: ↵ is a new line (the text comes back with it). */
	param.option = lines ? SCE_IME_OPTION_MULTILINE : 0;
	param.dialogMode = SCE_IME_DIALOG_DIALOG_MODE_WITH_CANCEL;
	/* The clear button only on one line: with several, sceImeDialogInit
	 * refuses it (0x80102004, INVALID_TEXT_BOX_MODE; seen 2026-12-11). */
	param.textBoxMode = lines ? SCE_IME_DIALOG_TEXTBOX_MODE_DEFAULT :
				    SCE_IME_DIALOG_TEXTBOX_MODE_WITH_CLEAR;
	param.title = title;
	param.maxTextLength = TEXT_MAX;
	param.initialText = empty;
	param.inputTextBuffer = text;
	ret = sceImeDialogInit(&param);
	if (ret < 0) {
		log_line("keyboard: sceImeDialogInit = 0x%08X", ret);
		video_freeze(0);
		return;
	}
	log_line("keyboard: open%s", lines ? " (several lines)" : "");

	t0 = now_us();
	for (;;) {
		frame();
		frames++;
		status = sceImeDialogGetStatus();
		if (status == SCE_COMMON_DIALOG_STATUS_FINISHED ||
		    status == SCE_COMMON_DIALOG_STATUS_NONE)
			break;
		if (quit) {
			if (!abort_frames)
				sceImeDialogAbort();
			if (++abort_frames > ABORT_FRAMES)
				break;
		}
	}

	memset(&result, 0, sizeof(result));
	ret = sceImeDialogGetResult(&result);
	sceImeDialogTerm();
	show_picture(shown);
	video_freeze(0);
	len = newlines(text, utf16_len(text), &cr, &lf);
	log_line("keyboard: closed (result 0x%08X, button %d, %u characters, %u CR, %u LF; "
		 "%u frames in %.1f s)", ret < 0 ? ret : result.result, result.button,
		 len, cr, lf, frames, (now_us() - t0) / 1e6);
	/* What the system calls OK types the text: ↵ or START on one line
	 * (button ENTER), and ○ or the collapse button in both modes (button
	 * CLOSE; on several lines they are the only way). The ✕ at the top
	 * left cancels (result USER_CANCELED); quitting the app aborts.
	 * Seen 2026-12-11. */
	if (ret >= 0 && !quit && result.result == SCE_COMMON_DIALOG_RESULT_OK &&
	    (result.button == SCE_IME_DIALOG_BUTTON_ENTER ||
	     result.button == SCE_IME_DIALOG_BUTTON_CLOSE))
		input_type_text(text, len);
}

static int kbd_thread(SceSize args, void *argp)
{
	(void)args;
	(void)argp;
	while (!quit) {
		SceUInt timeout = WAIT_US;

		if (sceKernelWaitSema(sema, 1, &timeout) < 0 || !is_open)
			continue;
		if (!quit)
			run_dialog();
		__sync_synchronize();
		is_open = 0;
	}
	return sceKernelExitDeleteThread(0);
}

int kbd_start(void)
{
	quit = 0;
	is_open = 0;
	sema = sceKernelCreateSema("vsc_kbd", 0, 0, 1, NULL);
	if (sema < 0)
		return sema;
	/* Below the decoder (80): the dialog can wait a frame. */
	thread = sceKernelCreateThread("vsc_kbd", kbd_thread, 90, 0x4000, 0, 0, NULL);
	if (thread < 0)
		return thread;
	return sceKernelStartThread(thread, 0, NULL);
}

void kbd_stop(void)
{
	if (thread >= 0) {
		quit = 1;
		sceKernelSignalSema(sema, 1);
		sceKernelWaitThreadEnd(thread, NULL, NULL);
		thread = -1;
	}
	if (sema >= 0)
		sceKernelDeleteSema(sema);
	sema = -1;
	gxm_fini();
	is_open = 0;
}

void kbd_request_open(int lines)
{
	if (thread < 0 || is_open)
		return;
	want_lines = lines;
	is_open = 1;
	__sync_synchronize();
	sceKernelSignalSema(sema, 1);
}

int kbd_is_open(void)
{
	return is_open;
}
