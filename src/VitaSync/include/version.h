#ifndef VERSION_H
#define VERSION_H

/*
 * The plugin's versions.
 *
 * VITASYNC_VERSION: the release version, from the VERSION file at the top
 * of the repository (make VERSION=...: build-vita.sh passes it, with
 * "-dev" unless release.sh builds). The PC reads it with CAST_REQ_VERSION.
 *
 * VITASYNC_BUILD: the build number. Up to 173 it was bumped by hand for
 * every plugin change, test-only flavours included; from 1.0 it follows
 * the version: MAJOR*100 + MINOR (make BUILD=...: version.sh --build), so
 * 1.0 is build 100. Test-only flavours keep the number and
 * add "+probe", "+planes", "+timing" or "+boot" to the version. The PC reads it with
 * CAST_REQ_VERSION, and in the heartbeat's byte 63 (VITASYNC_HB_BUILD, at
 * most 255: past 2.55, only CAST_REQ_VERSION has it).
 *
 * The numbers restarted at 1.0: "build 90" to "build 200" in the comments
 * are the old ones, listed here. 2.0.0-dev (build 200) is what 1.0 was called
 * during its development, never released; docs/ calls it 1.0, build 100. Old
 * ids:
 * 90 PS, 91 all inputs, 95 debug breadcrumbs, 96 USB audio (silence), 97 Vita
 * sound, 101 one audio request in flight, 105 = 101 + awake during sound
 * capture (102-104 withdrawn: video hangs), 106 no 1280x720, 107 speaker
 * plays during sound capture, 108 system event probe (test only), 109 = probe
 * + 110's fix (test only), 110 no video frame pending at sleep/reboot, 111
 * steps aside for VitaShell's USB transfer (StopCurrentInternal hook), frame
 * released at video stop, 112 USB probe (test only), 113 retake 5 s after MTP
 * restarts, 114 = 113 + USB probe (test only), 115 video stop detected (frame
 * unread 1 s), 116 = 115 + USB probe (test only), 117 no 2 ms wait after
 * IFTU, 118 = 117 + USB probe (test only), 119 file transfer over USB
 * (interface 5), 120 = 119 + USB probe (test only), 121 = 119 with 5 s file
 * timeouts, 122 = 121 + USB probe (test only), 123 = 121 + button input
 * leaves the sticks alone, stick input exact, 124 = 123 + USB probe (test
 * only), 125 = 123 + display planes probe (test only), 126 system overlay
 * (keyboard, volume, notifications) blended over the app, 127 = 126 + USB
 * probe (test only), 128 = 126 + display planes probe (test only), 129 no
 * quit-the-game (report byte 18 ignored: ksceAppMgrKillProcess crashed the
 * Vita), 130 = 129 + USB probe (test only), 131 = 129 + display planes probe
 * (test only), 132 pushed files readable by apps (created 0777, was 6: system
 * only), 133 = 132 + USB probe (test only), 134 = 132 + display planes probe
 * (test only), 135 file thread state in the heartbeat (bytes 5, 6, 58), 136 =
 * 135 + USB probe (test only), 137 = 135 + display planes probe (test only),
 * 138 cast interface 6 (bulk OUT, counted only), 139 = 138 + USB probe (test
 * only), 140 = 138 + display planes probe (test only), 141 cast messages
 * queued for the VitaSync Cast app (syscalls), 142 = 141 + USB probe (test
 * only), 143 = 141 + display planes probe (test only), 144 = 141 with the
 * queue taken at the app's first vsc_open, 64 KiB messages (141 stopped
 * taiHEN from starting), 145 = 144 + USB probe (test only), 146 = 144 +
 * display planes probe (test only), 147 cast protocol 2 (64-byte app
 * counters, for sound), 148 = 147 + USB probe (test only), 149 = 147 +
 * display planes probe (test only), 150 cast gamepad and touchscreen (HID
 * report IDs 3 and 4, vsc_input), 151 = 150 + USB probe (test only), 152 =
 * 150 + display planes probe (test only), 153 = 150 with the touch released
 * where it was (not at 0,0: the PC pointer jumped to the corner), 154 = 153 +
 * USB probe (test only), 155 = 153 + display planes probe (test only), 156
 * cast mouse and keyboard (HID report IDs 5 and 6, protocol 4), 157 = 156 +
 * USB probe (test only), 158 = 156 + display planes probe (test only), 159
 * relative mouse for the sticks (HID report ID 7, protocol 5), 160 = 159 +
 * USB probe (test only), 161 = 159 + display planes probe (test only), 162 =
 * 159 with the absolute mouse's application usage Pointer (159: Linux merged
 * both mice into one device), 163 = 162 + USB probe (test only), 164 = 162 +
 * display planes probe (test only), 165 the PS button to the cast app
 * (vsc_input returns it; withdrawn: read in the app's process, it never saw
 * PS), 166 = 165 + USB probe (test only), 167 = 165 + display planes probe
 * (test only), 168 = 165 with PS read in uvc_thread, 169 = 168 + USB probe
 * (test only), 170 = 168 + display planes probe (test only), 171 the screen
 * lit when the video or sound starts (display-on request), 172 = 171 + USB
 * probe (test only), 173 = 171 + display planes probe (test only), 200
 * versions (VERSION file, the app's, CAST_REQ_VERSION, cast protocol 6): 1.0
 * under its development name, 2.0.0-dev.
 */

#ifndef VITASYNC_VERSION
#define VITASYNC_VERSION	"unknown"
#endif

#ifndef VITASYNC_BUILD
#define VITASYNC_BUILD		0
#endif
#define VITASYNC_HB_BUILD	(VITASYNC_BUILD > 255 ? 255 : VITASYNC_BUILD)

#endif
