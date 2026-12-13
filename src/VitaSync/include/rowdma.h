#ifndef ROWDMA_H
#define ROWDMA_H

/* Reads rows of a picture in video memory by DMA, into cached kernel memory,
 * the calling thread asleep meanwhile. One thread only (uvc_thread). */

#define ROWDMA_ROWS		32	/* rows a read takes at most */
#define ROWDMA_ROW_BYTES	3840	/* bytes a row has at most */

/* Takes the DMA and its memory (128 KB). < 0: none, read on the CPU. */
int rowdma_start(void);

/* Gives them back, unless a copy that never ended still uses them. */
void rowdma_stop(void);

/* Whether rowdma_read can be called: started, and no copy failed since. */
int rowdma_ready(void);

/* Reads the first row_bytes of n rows (their numbers in rows) of the picture
 * at physical address paddr. < 0: nothing read; after a failed copy
 * rowdma_ready() is 0. */
int rowdma_read(unsigned int paddr, unsigned int pitch_bytes,
		unsigned int row_bytes, const unsigned short *rows, unsigned int n);

/* The i-th row of the last read. Never written to: its cache lines must
 * stay clean. */
const unsigned int *rowdma_row(unsigned int i);

#ifdef TIMING_PROBE
/* The last read's setup, copy (the thread waits) and cache work, in us. */
extern unsigned int rowdma_us[3];
#endif

#endif
