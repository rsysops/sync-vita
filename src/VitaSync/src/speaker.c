/*
 * The Vita's speaker during sound capture.
 *
 * Readback (audio.c) sends the final mix to RAM instead of to the speaker or
 * headphones. To keep them playing, each captured block is copied to the
 * active local output ourselves: a DMA from our own buffer to that output's
 * I2S FIFO, which takes the data at the playback rate.
 *
 * The technique and the values below (I2S register addresses, DMA request
 * values, where SceAudio keeps the active output, SceAudio's module NIDs
 * for firmwares 3.60 to 3.74) come from vitastream by devnoname120
 * (github.com/devnoname120/vitastream, src/audio_relay.c, src/firmware.c,
 * include/firmware_profiles.h), which confirmed it on a retail 3.60 Vita.
 *
 * Nothing is touched unless SceAudio is one of those known builds and its
 * own copy of the I2S register table is where we expect it (sceaudio.c);
 * otherwise the capture works as before, with the speaker muted.
 */
#include <psp2kern/kernel/dmac.h>
#include <psp2kern/kernel/sysmem.h>
#include <taihen.h>
#include <stdint.h>
#include <string.h>
#include "speaker.h"
#include "sceaudio.h"

/* The firmware takes the timeout by value; vitasdk declares a pointer. Same
 * import, with the signature the firmware expects. */
int speaker_dma_sync(SceKernelDmaOpId op, int mode, SceUInt32 timeout_us,
		     SceKernelDmaOpTag **error_tag) __asm__("ksceKernelDmaOpSync");

#define BLOCK_BYTES	2048u	/* 512 stereo 16-bit frames */
#define TAIL_BYTES	128u	/* the last burst, sent with the end flag */
#define BUF_SIZE	4096u
#define DMA_CHANNEL	15u	/* DMAC4; SceAudio uses channels 0-8 */
#define WRITE_TIMEOUT_US 100000u

/* In SceAudio's data. */
#define AUDIO_SINK_ENABLED	0xBD21u	/* bitmask of usable outputs */
#define AUDIO_SINK_INDEX	0xBD22u	/* the output in use */

static SceUID buf_uid = -1;
static unsigned char *buf;
static SceKernelDmaOpId op = -1;
static int pending;		/* our chain may still be running */
static volatile int state;	/* SPEAKER_* */
static SceKernelDmaOpTag tags[2] __attribute__((aligned(64)));

/* The output SceAudio plays to right now (speaker or headphones). */
static int active_output(uint32_t *fifo, uint32_t *request)
{
	const volatile unsigned char *audio_data = sceaudio_data();
	unsigned int index, enabled;

	if (!audio_data)
		return -1;
	index = audio_data[AUDIO_SINK_INDEX];
	enabled = audio_data[AUDIO_SINK_ENABLED];
	if (index < 3 || index >= 8 || !sceaudio_i2s_phys[index] ||
	    !(enabled & (1u << index)))
		return -1;
	*fifo = sceaudio_i2s_phys[index] + 0x100u;
	*request = index == 4 ? 0x00900000u : 0x00A00000u;
	return 0;
}

static void release(void)
{
	if (op >= 0 && pending) {
		ksceKernelDmaOpDeQueue(op);
		if (ksceKernelDmaOpQuit(op) < 0)
			return;	/* still running: keep the op and the buffer */
		pending = 0;
	}
	if (op >= 0) {
		ksceKernelDmaOpFree(op);
		op = -1;
	}
	if (buf_uid >= 0) {
		ksceKernelFreeMemBlock(buf_uid);
		buf_uid = -1;
		buf = NULL;
	}
}

int speaker_start(void)
{
	SceKernelAllocMemBlockKernelOpt opt;
	int ret;

	release();
	if (pending)
		goto failed;
	if (!sceaudio_data()) {
		state = SPEAKER_UNSUPPORTED;
		return -1;
	}
	memset(&opt, 0, sizeof(opt));
	opt.size = sizeof(opt);
	opt.attr = SCE_KERNEL_ALLOC_MEMBLOCK_ATTR_PHYCONT |
		   SCE_KERNEL_ALLOC_MEMBLOCK_ATTR_HAS_ALIGNMENT;
	opt.alignment = BUF_SIZE;
	buf_uid = ksceKernelAllocMemBlock("vitasync_speaker",
					  SCE_KERNEL_MEMBLOCK_TYPE_KERNEL_ROOT_NC_RW,
					  BUF_SIZE, &opt);
	if (buf_uid < 0)
		goto failed;
	if (ksceKernelGetMemBlockBase(buf_uid, (void **)&buf) < 0)
		goto failed;
	op = ksceKernelDmaOpAlloc("vitasync_speaker");
	if (op < 0)
		goto failed;
	ret = ksceKernelDmaOpAssign(op, SCE_KERNEL_DMAC_ID_DMAC4, DMA_CHANNEL);
	if (ret < 0)
		goto failed;
	state = SPEAKER_PLAYING;
	return 0;

failed:
	release();
	state = SPEAKER_FAILED;
	return -1;
}

int speaker_write(const void *block)
{
	static const SceKernelDmaOpChainParam param = {
		.size = sizeof(SceKernelDmaOpChainParam),
		.coherencyMask = 0x0003FFFF,
		.setValue = 0
	};
	uint32_t fifo, request;
	int ret;

	if (!buf || op < 0 || pending)
		return -1;
	if (active_output(&fifo, &request) < 0)
		return 0;	/* no local output right now: nothing to play */
	/* Our own copy: the capture buffer is refilled while this plays. */
	memcpy(buf, block, BLOCK_BYTES);
	/* RAM (incrementing) to the I2S FIFO, paced by the output, in 128-byte
	 * bursts; the last burst carries the end flag. */
	tags[0] = (SceKernelDmaOpTag){
		.src = buf,
		.dst = (void *)fifo,
		.len = 0x50000000u | (BLOCK_BYTES - TAIL_BYTES),
		.cmd = request,
		.blockSize = 0x00800000u,
		.pNext = &tags[1]
	};
	tags[1] = (SceKernelDmaOpTag){
		.src = buf + BLOCK_BYTES - TAIL_BYTES,
		.dst = (void *)fifo,
		.len = 0x50000000u | TAIL_BYTES,
		.cmd = request | 0x2000u,
		.blockSize = 0x00800000u,
		.pNext = SCE_KERNEL_DMAC_CHAIN_END
	};
	ret = ksceKernelDmaOpSetupChain(op, tags, (SceKernelDmaOpChainParam *)&param,
					SCE_KERNEL_DMA_OP_VIRTUAL_SRC_ADDR);
	if (ret < 0)
		return ret;
	pending = 1;	/* from here, only release() may reuse the op */
	ret = ksceKernelDmaOpEnQueue(op);
	if (ret < 0)
		return ret;
	ret = speaker_dma_sync(op, SCE_KERNEL_DMA_OP_SYNC_TIMED_WAIT, WRITE_TIMEOUT_US, NULL);
	if (ret < 0)
		return ret;
	pending = 0;
	return 0;
}

void speaker_stop(void)
{
	release();
	if (state == SPEAKER_PLAYING)
		state = SPEAKER_OFF;
}

void speaker_fail(void)
{
	release();
	state = SPEAKER_FAILED;
}

int speaker_state(void)
{
	return state;
}
