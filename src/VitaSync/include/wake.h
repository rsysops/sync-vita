#ifndef WAKE_H
#define WAKE_H

#include <psp2kern/kernel/suspend.h>

/* ScePowerForDriver export (NID 0x3EA75C88), in the SDK's stub library but
 * missing from psp2kern/power.h. */
int kscePowerRequestDisplayOn(void);

/* Lights a screen that has gone dim or dark, when a capture starts, so the
 * PC doesn't record a frozen picture. The activity tick undoes the dimming
 * and restarts the power-save timers, but alone it doesn't relight an OLED
 * already off (seen with the VitaSync Cast app on 2026-12-08): the
 * display-on request does. Call from a thread, not a USB callback. */
static inline void screen_wake(void)
{
	ksceKernelPowerTick(SCE_KERNEL_POWER_TICK_DEFAULT);
	kscePowerRequestDisplayOn();
}

#endif
