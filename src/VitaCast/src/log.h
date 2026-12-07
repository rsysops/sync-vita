#ifndef LOG_H
#define LOG_H

#include <psp2/kernel/processmgr.h>

/* One line to ux0:data/VitaSyncCast/log.txt (main.c). Any thread. */
void log_line(const char *fmt, ...) __attribute__((format(printf, 1, 2)));

static inline SceUInt64 now_us(void)
{
	return sceKernelGetProcessTimeWide();
}

#endif
