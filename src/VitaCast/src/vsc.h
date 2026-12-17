#ifndef VSC_H
#define VSC_H

/* The VitaSync plugin's cast syscalls (library VitaSyncCast; kernel side in
 * src/VitaSync/include/cast.h). Linked weakly: without the plugin the app
 * still starts, but CALLING one the plugin doesn't have crashes it (it
 * jumps to address 0: error C2-12828-1, seen 2026-12-12), plugin missing
 * or only older. So check with vsc_present first. Protocol 5 has vsc_next,
 * vsc_report, vsc_close and vsc_input: no check once vsc_open returned it. */

#include "cast_proto.h"

/* Whether the plugin has this syscall: the Vita makes the stub of one it
 * found "mov r12, #number; svc 0; bx lr", and of one it didn't "sub r12,
 * pc, #8; mov pc, #0" (both read on the Vita, 2026-12-12). */
static inline int vsc_present(const void *stub)
{
	const volatile uint32_t *w = stub;

	return w[1] == 0xEF000000u || w[2] == 0xEF000000u;	/* svc 0 */
}

/* magic = VSC_OPEN_MAGIC, version = APP_VERSION: the PC reads it through
 * the plugin (build 200+; an older plugin ignores both). Returns
 * VSC_PROTOCOL when the plugin can stream to this app. */
int vsc_open(uint32_t magic, const char *version);
int vsc_next(struct vsc_info *info, void *buf, unsigned int max,
	     unsigned int timeout_us);
int vsc_report(const struct vsc_app_stats *stats);
int vsc_close(void);
int vsc_input(const struct vsc_input *in);
int vsc_motion(const struct cast_hid_motion *m);	/* protocol 8 */
int vsc_select(unsigned int choice);			/* protocol 9: the menu */
int vsc_touchpad(const struct cast_hid_touchpad *t);	/* protocol 10 */

/* The plugin's state: needs no vsc_open. Returns 0, or < 0. Plugins from
 * before 2.0.0 don't have it. */
int vsc_status(struct vsc_status *out);

#endif
