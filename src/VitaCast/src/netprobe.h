#ifndef NETPROBE_H
#define NETPROBE_H

/* Test only (./build-cast.sh NETPROBE=1): measures the Vita's Wi-Fi with
 * testing/wifi_probe.py instead of casting (netprobe.c). Returns when
 * START + SELECT are held for 1 s. */
#ifdef NETPROBE
void netprobe_run(void);
#endif

#endif
