#ifndef DRAW_H
#define DRAW_H

#include <stdint.h>

/* The idle screen's pixels: what the app shows when no picture comes (the
 * state, hints) and its spinner; and the menu over a cast (menu.c). Plain C on an A8B8G8R8 buffer of
 * VIDEO_WIDTH x VIDEO_HEIGHT, no Vita calls: it also builds on the PC for
 * a preview. screen.c puts it on the Vita's screen. */

enum screen_kind {
	SCREEN_WAITING,		/* no cast yet */
	SCREEN_STOPPED,		/* the PC sent STOP */
	SCREEN_LOST,		/* no message for 2 s, without STOP */
	SCREEN_NO_PLUGIN,	/* the plugin isn't loaded, no test file */
	SCREEN_OLD_PLUGIN,	/* the plugin is older than the app's protocol */
	SCREEN_OLD_APP,		/* the app's protocol is older than the plugin's */
	SCREEN_FAILED,		/* setup failed: detail says which step */
};

/* The status row above the footer: what the plugin says of itself. */
struct draw_status {
	int known;		/* 0: the plugin can't tell (older than the app) */
	int usb;		/* the Vita's USB is the plugin's */
	int pc;			/* a PC is connected to it */
	int video;		/* the PC captures the Vita's screen */
	char plugin[28];	/* its version */
	int wifi;		/* the Vita is on a Wi-Fi network (net.h) */
	char ip[16];		/* its address there */
};

/* The spinner's square, which draw_spinner changes and nothing else does. */
#define SPIN_X		452
#define SPIN_Y		177
#define SPIN_SIZE	56

/* Whether a screen has the status row. */
int draw_has_status(enum screen_kind kind);

/* Draws a whole screen but the spinner. detail: a line under the state
 * (SCREEN_FAILED: the step and its error), or NULL. st: for the status
 * row, on the screens that have one; NULL: no row. */
void draw_screen(uint32_t *fb, int pitch, enum screen_kind kind, const char *detail,
		 const struct draw_status *st);

/* Pairing with a PC over Wi-Fi (net.h), drawn instead of the idle screen
 * while it lasts; no spinner. */
enum draw_pair_kind {
	DRAW_PAIR_CODE,		/* the code to type on the PC */
	DRAW_PAIR_ASK,		/* it matched: cross pairs, circle doesn't */
	DRAW_PAIR_DONE,
	DRAW_PAIR_FAILED,
};

struct draw_pair {
	int kind;		/* enum draw_pair_kind */
	char code[8];		/* "123 456" */
	char name[32];		/* the PC's */
	const char *why;	/* DRAW_PAIR_FAILED */
};

void draw_pair_screen(uint32_t *fb, int pitch, const struct draw_pair *p,
		      const struct draw_status *st);

/* Draws the spinner at time ms over what is in its square. */
void draw_spinner(uint32_t *fb, int pitch, unsigned int ms);

/* ---- The menu over a cast ---- */

#define MENU_PROFILES	32	/* names it can list (CAST_PROFILES_MAX) */
#define MENU_W		480
#define MENU_H_MAX	520
#define MENU_X		((960 - MENU_W) / 2)

/* Rows: the profiles; then, if there is any, the corner zones' size (if it
 * can change) and "remember"; then "quit". */
struct menu_view {
	int count;			/* profiles; 0: they can't be changed */
	char name[MENU_PROFILES][32];
	int current;			/* the one in use, -1: none of them */
	int remember;			/* the next casts start with it */
	int zone_size;			/* the corner zones', in %; 0: no such row */
	int sel;			/* the row the bar is on */
	int waiting;			/* its choice is on its way to the PC */
	char note[124];			/* under the rows; empty: none */
	int note_bad;			/* it's a problem */
};

enum menu_kind { MENU_PROFILE, MENU_SIZE, MENU_REMEMBER, MENU_QUIT };

/* How many rows it has, and what a row is. */
int menu_rows(const struct menu_view *v);
enum menu_kind menu_row_kind(const struct menu_view *v, int row);

/* Draws the whole panel, opaque, MENU_W pixels a line; returns its height
 * (MENU_H_MAX at most). On screen it goes to MENU_X, menu_top(height). */
int draw_menu(uint32_t *panel, const struct menu_view *v);
int menu_top(int height);

/* The row at (x, y) on the screen, MENU_BLANK elsewhere in the panel, or
 * MENU_OUTSIDE. */
#define MENU_BLANK	-1
#define MENU_OUTSIDE	-2
int menu_row_at(const struct menu_view *v, int x, int y);

/* The size row's arrow at x on the screen: -1 smaller, 1 larger, 0 none. */
int menu_arrow_at(int x);

/* ---- The front screen's zones (zones.c) ---- */

/* A label in a box, ZONE_TAG_H high and ZONE_TAG_W pixels a line, the label
 * cut if the box would be wider than max; returns the box's width. */
#define ZONE_TAG_W	240
#define ZONE_TAG_H	30
int draw_zone_tag(uint32_t *p, const char *label, int max);

/* The zone's outline; it reads nothing back from fb. */
void draw_zone_frame(uint32_t *fb, int pitch, int x, int y, int w, int h);

#endif
