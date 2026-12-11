#ifndef KBD_H
#define KBD_H

/* The Vita's system keyboard (sceImeDialog) over the cast. A control mapped
 * to KEYBOARD opens it; the PC's picture stays frozen behind it while the
 * sound goes on, and the controls stop going to the PC. Closing it with
 * what the system calls OK (↵ or START on one line, ○ or the collapse
 * button in both modes) hands the text to the input thread, which types it
 * on the PC through the HID keyboard (input_type_text); the ✕ at the top
 * left cancels. KEYBOARD_LINES (the same kind, code CAST_KEYBOARD_LINES)
 * opens it over several lines: its ↵ is a new line, typed as Enter.
 *
 * The dialog needs GXM: on first use the keyboard's thread initialises it
 * with three display buffers of its own. When the dialog opens, each gets a
 * copy of the frozen picture; then the dialog (which covers the whole
 * screen) is drawn into them in turn, shown through GXM's display queue.
 * When it closes, the frozen picture is shown alone, then video.c shows the
 * decoded pictures again. */

int kbd_start(void);
void kbd_stop(void);	/* closes an open keyboard (nothing typed) */

/* Opens the keyboard (input thread): one line (its ↵ is OK), or several
 * (lines, its ↵ is a new line, typed as Enter). Does nothing if it is open
 * already. */
void kbd_request_open(int lines);

/* From the request until the dialog is gone and the picture is back. */
int kbd_is_open(void);

#endif
