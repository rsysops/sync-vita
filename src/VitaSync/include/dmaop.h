#ifndef DMAOP_H
#define DMAOP_H

#include <psp2kern/kernel/dmac.h>

/* ksceKernelDmaOpSync: the firmware takes the timeout by value; vitasdk
 * declares a pointer. Same import, with the signature the firmware expects. */
int dma_op_sync(SceKernelDmaOpId op, int mode, SceUInt32 timeout_us,
		SceKernelDmaOpTag **error_tag) __asm__("ksceKernelDmaOpSync");

#endif
