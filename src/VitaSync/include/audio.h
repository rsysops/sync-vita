#ifndef AUDIO_H
#define AUDIO_H

#include <psp2kern/udcd.h>

/* The USB audio stream (Vita sound to the PC), on its own thread. */

/* module_start: memory, event flag and thread. ep = the isochronous IN
 * endpoint. Returns < 0 on failure; the rest of the plugin works without. */
int audio_init(SceUdcdEndpoint *ep);

/* module_stop: stops the stream and frees everything. */
void audio_fini(void);

/* The PC selected alternate setting 1 (on = 1) or 0 of the streaming
 * interface, or the cable went away (on = 0). Safe in USB callbacks. */
void audio_set_streaming(int on);

/* No audio request is queued on USB (none sent, or the last one came
 * back). Safe from any thread. */
int audio_idle(void);

/* Heartbeat fields, counted since the last call (~500 ms):
 * state: 1 PC wants sound, 2 streaming, 4 ready, 8 capturing the Vita's
 *        mix, 16 route taken back after a reset, 32 monitor functions not
 *        found (silence sent), 64 capture failed (silence sent),
 * packets_div4: packets sent / 4 (max 255);
 *        128 a stream had to start with an old request queued (stays
 *        until reboot);
 * packets_div4 counts 1 ms packets; requests carry 8 of them;
 * errors: failed requests (max 255, counted only while streaming);
 * xruns: the ring ran dry, skipped ahead or overflowed (max 15);
 * last_error_low: low byte of the last failure code (0x8024xxxx). */
void audio_heartbeat(unsigned char *state, unsigned char *packets_div4,
		     unsigned char *errors, unsigned char *xruns,
		     unsigned char *last_error_low);

/* What the last capture found of the Vita's sound route (build 200+). */
#define AUDIO_ROUTE_NONE	0	/* no capture since boot */
#define AUDIO_ROUTE_FREE	1	/* both mixers local: taken */
#define AUDIO_ROUTE_UNCHECKED	2	/* SceAudio unknown: taken unchecked */
#define AUDIO_ROUTE_BUSY	3	/* a mixer in readback (Bluetooth, another
					 * capture): refused, silence */
#define AUDIO_ROUTE_HDMI	4	/* a mixer on HDMI: refused, silence */
#define AUDIO_ROUTE_TAKEN	5	/* the system took it during the capture:
					 * stopped, silence */

/* Heartbeat: route = AUDIO_ROUTE_* (low nibble); bits: 0x04 SceAVConfig
 * watched, 0x08 the capture failed on a 5th route reset within ~1 s of
 * capture, bits 4-5 path 0's mode now (SrcMix1), bits 6-7 path 1's
 * (SrcMix0): 0 local, 1 HDMI, 2 readback, 3 unknown. */
void audio_route_heartbeat(unsigned char *route, unsigned char *bits);

#endif
