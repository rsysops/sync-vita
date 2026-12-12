#ifndef BOOTLOG_H
#define BOOTLOG_H

/*
 * Start-up log (make BOOT=1, test only): what the plugin does from its load
 * until 10 s after it took USB, to ur0:data/VitaSync_boot.txt. Made to find
 * why USB sometimes leaves 1 to 2 s after the plugin came up (TODO.md).
 *
 * BOOT_EV stores one event (a name that stays valid, a number) in RAM: it
 * can be used anywhere, USB callbacks included. bootlog.c's thread writes the
 * file. Without BOOT_LOG it is nothing, and value isn't evaluated.
 */
#ifdef BOOT_LOG
void boot_ev(const char *name, int value);
void bootlog_start(void);	/* module_start, first */
void bootlog_usb_taken(void);	/* the takeover is over, whatever it gave */
void bootlog_going_down(int eventid);	/* from the system event handler */
void bootlog_stop(void);	/* module_stop, before anything is freed */
#define BOOT_EV(name, value)	boot_ev(name, (int)(value))
#else
#define BOOT_EV(name, value)	((void)0)
#define bootlog_start()		((void)0)
#define bootlog_usb_taken()	((void)0)
#define bootlog_going_down(id)	((void)0)
#define bootlog_stop()		((void)0)
#endif

#endif
