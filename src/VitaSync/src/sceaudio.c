/*
 * SceAudio's own data: which build it is, the output in use (speaker.c) and
 * the mixers' monitor modes (audio.c).
 *
 * The values below (SceAudio's module NIDs for firmwares 3.60 to 3.74, its
 * copy of the I2S register table, where it keeps the active output and the
 * mixers' modes) come from vitastream by devnoname120
 * (github.com/devnoname120/vitastream, src/firmware.c, src/audio.c,
 * src/audio_route.c, include/firmware_profiles.h), which confirmed them on a
 * retail 3.60 Vita.
 *
 * Nothing is read unless SceAudio is one of those known builds and its own
 * copy of the I2S register table is where we expect it.
 */
#include <psp2kern/kernel/sysmem.h>
#include <taihen.h>
#include <stdint.h>
#include <string.h>
#include "sceaudio.h"

/* taiHEN's module utilities (libtaihenModuleUtils_stub); not declared in
 * vitasdk's headers. */
int module_get_offset(SceUID pid, SceUID modid, int segidx, size_t offset,
		      uintptr_t *addr);

/* SceAudio, the same on every known firmware. */
#define AUDIO_TEXT_SIZE		0xD1D4u
#define AUDIO_DATA_SIZE		0xBD24u
#define AUDIO_I2S_TABLE		0x7FD8u	/* in text: SceAudio's copy of the table */
#define AUDIO_SRCMIX0_MODE	0xB9BCu	/* in data: path 1's mode (signed) */
#define AUDIO_SRCMIX1_MODE	0xBB28u	/* in data: path 0's mode (signed) */

const uint32_t sceaudio_i2s_phys[8] = {
	0xE0420000u, 0xE0430000u, 0xE0440000u, 0xE0450000u,
	0xE0470000u, 0xE0460000u, 0, 0xE0490000u
};

static const uint32_t audio_nids[] = {
	0x0DA7714Au,	/* 3.60 */
	0x5FA65AB0u,	/* 3.61 */
	0xB18B03DEu,	/* 3.63 */
	0xBA583E43u,	/* 3.65 */
	0x0086EFADu,	/* 3.65, internal build */
	0xFE1A2BC1u,	/* 3.67 */
	0x596C0CAAu,	/* 3.68 */
	0xCDD1D342u,	/* 3.69 */
	0x914AA642u,	/* 3.70 */
	0x9439ED79u,	/* 3.71 */
	0xDEFAF2FBu,	/* 3.72 */
	0x0802F6F9u,	/* 3.73 */
	0x0BF11C75u,	/* 3.74 */
};

/* Called from the capture and heartbeat threads: audio_data is published
 * before checked, so a thread that sees checked sees the result. */
static int checked;
static const volatile unsigned char *audio_data;

static const volatile unsigned char *find_data(void)
{
	tai_module_info_t info;
	uintptr_t text, data, end;
	unsigned int i;

	memset(&info, 0, sizeof(info));
	info.size = sizeof(info);
	if (taiGetModuleInfoForKernel(KERNEL_PID, "SceAudio", &info) < 0)
		return (const volatile unsigned char *)-1;	/* not loaded yet */
	for (i = 0; i < sizeof(audio_nids) / sizeof(audio_nids[0]); i++)
		if (info.module_nid == audio_nids[i])
			break;
	if (i == sizeof(audio_nids) / sizeof(audio_nids[0]))
		return NULL;
	/* Both segments must be at least as long as on the known builds. */
	if (module_get_offset(KERNEL_PID, info.modid, 0, 0, &text) < 0 ||
	    module_get_offset(KERNEL_PID, info.modid, 0, AUDIO_TEXT_SIZE, &end) < 0 ||
	    module_get_offset(KERNEL_PID, info.modid, 1, 0, &data) < 0 ||
	    module_get_offset(KERNEL_PID, info.modid, 1, AUDIO_DATA_SIZE, &end) < 0 ||
	    !text || !data)
		return NULL;
	if (memcmp((const void *)(text + AUDIO_I2S_TABLE), sceaudio_i2s_phys,
		   sizeof(sceaudio_i2s_phys)) != 0)
		return NULL;
	return (const volatile unsigned char *)data;
}

const volatile unsigned char *sceaudio_data(void)
{
	const volatile unsigned char *data;

	if (__atomic_load_n(&checked, __ATOMIC_ACQUIRE))
		return audio_data;
	data = find_data();
	if (data == (const volatile unsigned char *)-1)
		return NULL;	/* ask again next time */
	audio_data = data;
	__atomic_store_n(&checked, 1, __ATOMIC_RELEASE);
	return data;
}

int sceaudio_mix_mode(int path)
{
	const volatile unsigned char *data = sceaudio_data();

	if (!data || (path != 0 && path != 1))
		return -1;
	return (signed char)data[path == 0 ? AUDIO_SRCMIX1_MODE : AUDIO_SRCMIX0_MODE];
}
