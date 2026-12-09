/* The idle screen on the Vita: see screen.h.
 *
 * The screen is drawn once per screen_set into a cache. Each tick then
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

#define COLOUR_GREY	0xFF303030u	/* no cache: the colours of before */
#define COLOUR_BLUE	0xFF402000u
#define COLOUR_RED	0xFF000040u

static SceUID cache_uid = -1;
static uint32_t *cache;
static unsigned int generation;		/* of the screen last set; 0: none */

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

void screen_set(enum screen_kind kind, const char *detail)
{
	if (!cache) {
		video_fill(kind == SCREEN_NO_PLUGIN ? COLOUR_BLUE :
			   kind == SCREEN_FAILED ? COLOUR_RED : COLOUR_GREY);
		return;
	}
	draw_screen(cache, VIDEO_WIDTH, kind, detail);
	if (++generation == 0)
		generation = 1;
	screen_tick();
}

void screen_tick(void)
{
	if (cache && generation)
		video_draw(paint, NULL);
}
