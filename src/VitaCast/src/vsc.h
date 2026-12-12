#ifndef VSC_H
#define VSC_H

/* The VitaSync plugin's cast syscalls (library VitaSyncCast; kernel side in
 * src/VitaSync/include/cast.h). Linked weakly: without the plugin they
 * return an error instead of the app failing to start. */

#include "cast_proto.h"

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

#endif
