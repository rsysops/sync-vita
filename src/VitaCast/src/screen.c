/* The idle screen on the Vita: see screen.h.
 *
 * The screen is drawn once per screen_set, and again when its status row
 * changes, into a cache. Each tick then
 * writes the next framebuffer: in full from the cache if that buffer
 * doesn't hold this screen yet (it may hold a picture or an older screen),
 * else only the spinner's square; then the spinner for the time now. */
#include <psp2/kernel/sysmem.h>
#include <string.h>
#include "log.h"
#include "screen.h"
#include "video.h"

#define CACHE_BYTES	(VIDEO_WIDTH * VIDEO_HEIGHT * 4)
#define MAX_FB		4	/* video.c has 3 */

#define COLOUR_BLUE	0xFF402000u	/* no cache: the screens' colours, plain */
#define COLOUR_YELLOW	0xFF004C64u
#define COLOUR_RED	0xFF000040u

static SceUID cache_uid = -1;
static uint32_t *cache;
static unsigned int generation;		/* of the screen last set; 0: none */

/* The screen last set, to draw it again when the plugin's state changes. */
#define STATUS_US	(500 * 1000)
static enum screen_kind cur_kind;
static char cur_detail[96];		/* empty: none */
static struct draw_status cur_status;
static SceUInt64 status_at;		/* when it was last read */

/* Which screen each framebuffer holds. */
static struct {
	const uint32_t *fb;
	unsigned int generation;
} held[MAX_FB];

int screen_init(void)
{
	cache_uid = sceKernelAllocMemBlock("vsc_screen", SCE_KERNEL_MEMBLOCK_TYPE_USER_RW,
					   (CACHE_BYTES + 0xFFF) & ~0xFFF, NULL);
	if (cache_uid < 0)
		return cache_uid;
	if (sceKernelGetMemBlockBase(cache_uid, (void **)&cache) < 0) {
		sceKernelFreeMemBlock(cache_uid);
		cache_uid = -1;
		cache = NULL;
		return -1;
	}
	return 0;
}

void screen_fini(void)
{
	if (cache_uid >= 0)
		sceKernelFreeMemBlock(cache_uid);
	cache_uid = -1;
	cache = NULL;
	generation = 0;
}

static void paint(uint32_t *fb, int pitch, void *arg)
{
	int i, slot = -1;

	(void)arg;
	for (i = 0; i < MAX_FB; i++) {
		if (held[i].fb == fb) {
			slot = i;
			break;
		}
		if (slot < 0 && !held[i].fb)
			slot = i;
	}
	if (slot >= 0 && held[slot].fb == fb && held[slot].generation == generation) {
		for (i = 0; i < SPIN_SIZE; i++)
			memcpy(fb + (SPIN_Y + i) * pitch + SPIN_X,
			       cache + (SPIN_Y + i) * VIDEO_WIDTH + SPIN_X,
			       SPIN_SIZE * 4);
	} else {
		for (i = 0; i < VIDEO_HEIGHT; i++)
			memcpy(fb + i * pitch, cache + i * VIDEO_WIDTH, VIDEO_WIDTH * 4);
		if (slot >= 0) {
			held[slot].fb = fb;
			held[slot].generation = generation;
		}
	}
	draw_spinner(fb, pitch, (unsigned int)(now_us() / 1000));
}

int screen_plugin_status(struct vsc_status *out)
{
	int ret;

	memset(out, 0, sizeof(*out));
	if (!vsc_present(vsc_status))
		return -1;
	ret = vsc_status(out);
	out->plugin[sizeof(out->plugin) - 1] = 0;
	/* 0 without a version: not the plugin's answer. */
	return ret < 0 ? ret : ret > 0 || !out->plugin[0] ? -1 : 0;
}

/* Reads the plugin's state; 1 if what the row shows changed. */
static int status_read(void)
{
	struct draw_status now;
	struct vsc_status s;

	status_at = now_us();
	memset(&now, 0, sizeof(now));	/* compared whole */
	if (screen_plugin_status(&s) == 0) {
		now.known = 1;
		now.usb = !!(s.flags & VSC_ST_USB);
		now.pc = !!(s.flags & VSC_ST_PC);
		now.video = !!(s.flags & VSC_ST_VIDEO);
		memcpy(now.plugin, s.plugin, strlen(s.plugin));
	}
	if (!memcmp(&now, &cur_status, sizeof(now)))
		return 0;
	cur_status = now;
	return 1;
}

static void redraw(void)
{
	draw_screen(cache, VIDEO_WIDTH, cur_kind, cur_detail[0] ? cur_detail : NULL,
		    &cur_status);
	if (++generation == 0)
		generation = 1;
}

void screen_set(enum screen_kind kind, const char *detail)
{
	if (!cache) {
		video_fill(kind == SCREEN_NO_PLUGIN || kind == SCREEN_OLD_PLUGIN ||
			   kind == SCREEN_OLD_APP ? COLOUR_YELLOW :
			   kind == SCREEN_FAILED ? COLOUR_RED : COLOUR_BLUE);
		return;
	}
	cur_kind = kind;
	cur_detail[0] = 0;
	if (detail)
		strncpy(cur_detail, detail, sizeof(cur_detail) - 1);
	if (draw_has_status(kind))
		status_read();
	redraw();
	screen_tick();
}

void screen_tick(void)
{
	if (!cache || !generation)
		return;
	if (draw_has_status(cur_kind) && now_us() - status_at >= STATUS_US &&
	    status_read())
		redraw();
	video_draw(paint, NULL);
}
