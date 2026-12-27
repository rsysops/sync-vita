#ifndef LOG_H
#define LOG_H

#include <psp2/kernel/processmgr.h>

/* One line to ux0:data/VitaSyncCast/log.txt (main.c). Any thread. Only in a
 * test build (APP_LOG: build-cast.sh LOG=1, TIMING=1 or NETPROBE=1): the
 * normal app has none. */
#ifdef APP_LOG
void log_line(const char *fmt, ...) __attribute__((format(printf, 1, 2)));
#else
static inline __attribute__((format(printf, 1, 2))) void log_line(const char *fmt, ...)
{
	(void)fmt;
}
#endif

static inline SceUInt64 now_us(void)
{
	return sceKernelGetProcessTimeWide();
}

#endif
