/*
 * Rows of the shell's overlay, read by DMA.
 *
 * The CPU reads the shell's framebuffer (CDRAM, through
 * ksceKernelCopyFromUserProc) at 49 MB/s, 78 us a row, busy all along. Here
 * a chain of DMA copies, one per row, brings them into cached kernel memory
 * while the thread sleeps: 32 rows in 0.2 to 0.3 ms (2026-12-13).
 *
 * What costs then is the cache, about as much as reading on the CPU if it's
 * cleaned and invalidated around each copy (1.5 ms before, 0.6 to 1.5
 * after). So the copy goes through the L2 cache (COHERENT_DST), nothing but
 * the DMA ever writes to the rows, and only L1 is invalidated, after it.
 *
 * The source is a physical address the display gave us: if the shell moves
 * its framebuffer meanwhile, the rows are wrong for one picture, no more. It
 * must be in CDRAM. A copy that fails or doesn't end in time turns this off
 * (rowdma_ready) until it's started again, and the CPU reads instead.
 *
 * Of the controllers tried, DMAC2/3 was the fastest, DMAC0/1 close behind,
 * DMAC4 (the speaker's) the slowest; all copied right.
 */
#include <psp2kern/kernel/cpu.h>
#include <psp2kern/kernel/sysmem.h>
#include <psp2kern/kernel/threadmgr.h>
#include <stdint.h>
#include <string.h>
#include "dmaop.h"
#include "rowdma.h"

#define CDRAM_START	0x20000000u
#define CDRAM_SIZE	0x08000000u
#define TIMEOUT_US	5000u
#define CACHE_LINE	32u

#define ROWS_BYTES	(ROWDMA_ROWS * ROWDMA_ROW_BYTES)
#define TAGS_BYTES	(ROWDMA_ROWS * sizeof(SceKernelDmaOpTag))
#define MEM_BYTES	((ROWS_BYTES + TAGS_BYTES + 0xFFF) & ~0xFFFu)

static SceUID mem_uid = -1;
static unsigned char *mem;	/* the rows, then the tags */
static uintptr_t mem_paddr;
static SceKernelDmaOpId op = -1;
static int pending;		/* our chain may still be running */
static int failed;

#ifdef TIMING_PROBE
unsigned int rowdma_us[3];
#define US_START(i)	(rowdma_us[i] = (unsigned int)ksceKernelGetSystemTimeWide())
#define US_END(i)	(rowdma_us[i] = (unsigned int)ksceKernelGetSystemTimeWide() - rowdma_us[i])
#else
#define US_START(i)
#define US_END(i)
#endif

static void release(void)
{
	if (op >= 0 && pending) {
		ksceKernelDmaOpDeQueue(op);
		if (ksceKernelDmaOpQuit(op) < 0)
			return;	/* still running: keep the op and the memory */
		pending = 0;
	}
	if (op >= 0) {
		ksceKernelDmaOpFree(op);
		op = -1;
	}
	if (mem_uid >= 0) {
		ksceKernelFreeMemBlock(mem_uid);
		mem_uid = -1;
		mem = NULL;
	}
}

int rowdma_start(void)
{
	SceKernelAllocMemBlockKernelOpt opt;
	int ret;

	release();
	if (pending)
		return -1;
	failed = 0;

	memset(&opt, 0, sizeof(opt));
	opt.size = sizeof(opt);
	opt.attr = SCE_KERNEL_ALLOC_MEMBLOCK_ATTR_PHYCONT |
		   SCE_KERNEL_ALLOC_MEMBLOCK_ATTR_HAS_ALIGNMENT;
	opt.alignment = 4 * 1024;
	mem_uid = ksceKernelAllocMemBlock("vitasync_rowdma",
					  SCE_KERNEL_MEMBLOCK_TYPE_KERNEL_RW,
					  MEM_BYTES, &opt);
	if (mem_uid < 0)
		return mem_uid;
	ret = ksceKernelGetMemBlockBase(mem_uid, (void **)&mem);
	if (ret >= 0)
		ret = ksceKernelGetPaddr(mem, &mem_paddr);
	if (ret >= 0)
		ret = op = ksceKernelDmaOpAlloc("vitasync_rowdma");
	if (ret >= 0)
		ret = ksceKernelDmaOpAssign(op, SCE_KERNEL_DMAC_ID_DMAC23, 0);
	if (ret < 0) {
		release();
		return ret;
	}
	/* Whatever the allocation left in the caches must not be written back
	 * over a copy. */
	ksceKernelDcacheCleanInvalidateRange(mem, MEM_BYTES);
	return 0;
}

void rowdma_stop(void)
{
	release();
}

int rowdma_ready(void)
{
	return op >= 0 && mem && !pending && !failed;
}

const unsigned int *rowdma_row(unsigned int i)
{
	return (const unsigned int *)(mem + i * ROWDMA_ROW_BYTES);
}

int rowdma_read(unsigned int paddr, unsigned int pitch_bytes,
		unsigned int row_bytes, const unsigned short *rows, unsigned int n)
{
	static const SceKernelDmaOpChainParam param = {
		.size = sizeof(SceKernelDmaOpChainParam),
		.coherencyMask = 0x0003E7F3,	/* as SceDmacMemcpy's */
		.setValue = 0
	};
	SceKernelDmaOpTag *tags;
	unsigned int i, off;
	int ret;

	if (!rowdma_ready() || !n || n > ROWDMA_ROWS || !row_bytes ||
	    row_bytes > ROWDMA_ROW_BYTES || pitch_bytes > 0x10000 ||
	    paddr < CDRAM_START || paddr - CDRAM_START >= CDRAM_SIZE)
		return -1;
	US_START(0);
	tags = (SceKernelDmaOpTag *)(mem + ROWS_BYTES);
	for (i = 0; i < n; i++) {
		off = paddr - CDRAM_START;
		if (rows[i] > (CDRAM_SIZE - off) / pitch_bytes)
			return -1;
		off += rows[i] * pitch_bytes;
		if (row_bytes > CDRAM_SIZE - off)
			return -1;
		tags[i] = (SceKernelDmaOpTag){
			.src = (const void *)(CDRAM_START + off),
			.dst = (void *)(mem_paddr + i * ROWDMA_ROW_BYTES),
			.len = row_bytes,
			.cmd = SCE_KERNEL_DMAC_CMD_OP_COPY |
			       SCE_KERNEL_DMAC_CMD_COHERENT_DST,
			.blockSize = 0,
			.pNext = i + 1 < n ? &tags[i + 1] : SCE_KERNEL_DMAC_CHAIN_END
		};
	}
	ret = ksceKernelDmaOpSetupChain(op, tags, (SceKernelDmaOpChainParam *)&param,
					SCE_KERNEL_DMA_OP_PHYSICAL_ADDR);
	if (ret < 0)
		goto err;
	pending = 1;	/* from here, only release() may reuse the op */
	ret = ksceKernelDmaOpEnQueue(op);
	if (ret < 0)
		goto err;
	US_END(0);
	US_START(1);
	ret = dma_op_sync(op, SCE_KERNEL_DMA_OP_SYNC_TIMED_WAIT, TIMEOUT_US, NULL);
	if (ret < 0)
		goto err;
	pending = 0;
	US_END(1);
	US_START(2);
	row_bytes = (row_bytes + CACHE_LINE - 1) & ~(CACHE_LINE - 1);
	for (i = 0; i < n; i++)
		ksceKernelDcacheInvalidateRangeForL1WBWA(mem + i * ROWDMA_ROW_BYTES,
							 row_bytes);
	US_END(2);
	return 0;

err:
	failed = 1;
	return ret;
}
