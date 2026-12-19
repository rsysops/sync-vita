#ifndef VIDEO_H
#define VIDEO_H

#include <stdint.h>

/* H.264 to the screen: the Vita's hardware decoder writes each picture as
 * RGBA8888 straight into one of four framebuffers, which is then shown at
 * the next vblank. 960x544 only (the decoder wants multiples of 16). */

#define VIDEO_WIDTH	960
#define VIDEO_HEIGHT	544
#define VIDEO_MAX_AU	(1024 * 1024)	/* largest access unit taken */

struct video_stats {
	unsigned int decoded;	/* access units given to the decoder */
	unsigned int shown;	/* pictures that came out and were shown */
	unsigned int hidden;	/* pictures that came out and were not shown */
	unsigned int errors;	/* decodes that failed */
	int last_error;
	uint64_t decode_us;	/* total time in sceAvcdecDecode */
	unsigned int max_us;	/* longest single decode */
	unsigned int first_out;	/* decodes until the first picture came out */
	int delay_min, delay_max; /* AUs between a picture's own and the one
				   * just decoded when it came out (by pts) */
	int delay_last;		/* the same for the last picture out */
	unsigned int caught_up;	/* of the hidden, those skipped because every
				 * picture was ready a vblank early */
	unsigned int repeated;	/* vblanks with no new picture */
	unsigned int drained;	/* held pictures taken out early (drain) */
};

/* Loads the decoder module, creates the decoder (ref_frames reference
 * frames), allocates the framebuffers and shows a black screen.
 * Returns 0, or < 0 with *what set to the step that failed. */
int video_init(unsigned int ref_frames, const char **what);

void video_fini(void);

/* Decodes one access unit (Annex B, start codes included) and, if a
 * picture comes out and display is set, shows it at the next vblank.
 * One that is ready before the last was seen waits for it, which holds the
 * caller to the display rate. With display 0 the picture is dropped, which
 * is how a reader that fell behind catches up (every access unit must still
 * be decoded). 0 or < 0. */
int video_decode(const void *au, unsigned int size, uint64_t pts, int display);

/* Waits until the last picture shown has reached the screen. */
void video_wait_shown(void);

/* paint(fb, pitch, arg) writes a whole picture (A8B8G8R8, pitch in pixels)
 * into the next framebuffer, which is then shown at the next vblank. The
 * buffer holds whatever it last had: one of the last pictures or draws.
 * Not counted as a picture shown (main.c reads those as "a cast runs"). */
void video_draw(void (*paint)(uint32_t *fb, int pitch, void *arg), void *arg);

/* paint(fb, pitch) draws over each decoded picture just before it is shown
 * (the menu: menu.c); it must be quick, and not read fb back (video
 * memory). NULL: nothing does. Set before the first picture. */
void video_set_overlay(void (*paint)(uint32_t *fb, int pitch));

/* Times the vblanks from now on, for meter.h: before, a picture is taken to
 * wait half a refresh. */
void video_time_vblanks(void);

/* Fills the screen with one colour (0xAABBGGRR). */
void video_fill(uint32_t abgr);

/* on: from now on pictures are decoded but not shown, and draws do nothing
 * (the keyboard shows its own buffers). Waits for a decode under way.
 * Returns the picture last shown, which stays as it is while frozen.
 * off: the next picture is shown again. */
const void *video_freeze(int on);

/* What sceSysmoduleLoadModule(AVCDEC) returned in video_init (logged). */
extern int module_load_result;

void video_get_stats(struct video_stats *out);
void video_reset_stats(void);

/* Starts a new period for max_us. */
void video_reset_max(void);

#endif
