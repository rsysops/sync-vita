/* Where the cast comes from: see link.h. */
#include <string.h>
#include "link.h"
#include "log.h"

#define USB_SLICE_US	(10 * 1000)	/* nobody holds: USB's turn, then Wi-Fi's */
#define USB_TRIP_US	1000
#define TOUCHPAD_ON_US	(100 * 1000)	/* the touchpad is the app's while it's fed */

static volatile int holder = LINK_NONE;
static SceUInt64 held_at;		/* the holder's last message (reader) */

/* For REPORT: written by the reader and the input thread, read by main. */
static volatile uint32_t last_seq[NET_LAST_COUNT] = {
	NET_SEQ_NONE, NET_SEQ_NONE, NET_SEQ_NONE, NET_SEQ_NONE
};
static volatile uint8_t choice_seq, choice_made;
static volatile unsigned int stream_gen;	/* a new Wi-Fi stream: totals start again */

/* The input thread's. */
static unsigned int input_gen;
static struct net_input last_in;
static SceUInt64 last_in_at;
static int32_t tot_x, tot_y, tot_wheel, tot_pan;
static struct cast_hid_motion motion;
static int motion_new;
static struct cast_hid_touchpad touchpad;
static SceUInt64 touchpad_at;

int link_holder(void)
{
	return holder;
}

unsigned int link_trip_us(void)
{
	unsigned int rtt = holder == LINK_WIFI ? net_best_rtt_us() : 0;

	return rtt ? rtt / 2 : USB_TRIP_US;
}

static void hold(int src)
{
	char who[16];
	unsigned int i;

	holder = src;
	if (src == LINK_USB) {
		net_set_busy(1);
		log_line("link: the stream comes over USB");
		return;
	}
	for (i = 0; i < NET_LAST_COUNT; i++)
		last_seq[i] = NET_SEQ_NONE;
	stream_gen++;
	net_peer(who, sizeof(who));
	log_line("link: the stream comes over Wi-Fi, from %s", who);
}

static void release(const char *why)
{
	if (holder == LINK_NONE)
		return;
	log_line("link: %s stream ended (%s)", holder == LINK_USB ? "USB" : "Wi-Fi", why);
	if (holder == LINK_USB)
		net_set_busy(0);
	holder = LINK_NONE;
}

/* A message from the holder. */
static void got(const struct vsc_info *info)
{
	held_at = now_us();
	if (holder == LINK_WIFI) {
		int i = info->type == CAST_MSG_CONFIG ? NET_LAST_CONFIG :
			info->type == CAST_MSG_INPUT_MAP ? NET_LAST_INPUT_MAP :
			info->type == CAST_MSG_KEYMAP ? NET_LAST_KEYMAP :
			info->type == CAST_MSG_PROFILES ? NET_LAST_PROFILES : -1;

		if (i >= 0)
			last_seq[i] = info->seq;
	}
	if (info->type == CAST_MSG_STOP)
		release("STOP");
}

int link_next(struct vsc_info *info, void *buf, unsigned int max, unsigned int timeout_us,
	      struct link_gap *gap)
{
	uint32_t before = info->type;	/* the reader's "nothing came" */
	SceUInt64 end;
	int n;

	memset(gap, 0, sizeof(*gap));
	if (!net_ready())
		return vsc_next(info, buf, max, timeout_us);	/* USB only, as before */
	if (holder != LINK_NONE && now_us() - held_at > LINK_HOLD_US)
		release("no message for 2 s");
	if (holder == LINK_WIFI && !net_session())
		release("the session ended");

	if (holder == LINK_USB) {
		n = vsc_next(info, buf, max, timeout_us);
		if (n >= 0 && info->type != before)
			got(info);
		return n;
	}
	if (holder == LINK_WIFI) {
		n = net_next(info, buf, max, timeout_us, gap);
		if (n < 0)
			return 0;
		if (gap->restart)
			stream_gen++;
		got(info);
		return n;
	}

	end = now_us() + timeout_us;
	do {
		SceUInt64 now;
		unsigned int slice;

		n = net_next(info, buf, max, 0, gap);
		if (n >= 0) {
			hold(LINK_WIFI);
			gap->restart = 1;
			got(info);
			return n;
		}
		now = now_us();
		slice = now >= end ? 0 : end - now < USB_SLICE_US ? (unsigned int)(end - now) :
		       USB_SLICE_US;
		n = vsc_next(info, buf, max, slice ? slice : 1);
		if (n < 0)
			return n;
		if (info->type != before) {
			hold(LINK_USB);
			gap->restart = 1;
			got(info);
			return n;
		}
	} while (now_us() < end);
	return 0;
}

int link_report(const struct vsc_app_stats *rep)
{
	int ret = vsc_report(rep);

	if (net_session()) {
		struct net_report r;
		unsigned int i;

		memset(&r, 0, sizeof(r));
		r.app = *rep;
		r.choice_seq = choice_seq;
		r.choice = choice_made;
		for (i = 0; i < NET_LAST_COUNT; i++)
			r.last_seq[i] = last_seq[i];
		net_report(&r);
	}
	return ret;
}

static void neutral(struct vsc_input *in)
{
	memset(in, 0, sizeof(*in));
	in->pad.id = CAST_HID_GAMEPAD_ID;
	in->pad.hat = CAST_HAT_NONE;
	in->pad.lx = in->pad.ly = in->pad.rx = in->pad.ry = 128;
	in->touch.id = CAST_HID_TOUCH_ID;
	in->mouse.id = CAST_HID_MOUSE_ID;
	in->keyboard.id = CAST_HID_KEYBOARD_ID;
	in->rel.id = CAST_HID_RELMOUSE_ID;
}

/* To the plugin. The absolute pointer is there for the long press: a
 * position without a press would move the PC's cursor there (to the middle at
 * the first cast, to the corner with neutral's). So it stays at the last
 * press's, 0,0 at first, as the plugin's does. */
static int usb_input(const struct vsc_input *in)
{
	static uint16_t x, y;
	static int pressed;
	struct vsc_input out = *in;

	if (in->mouse.buttons || pressed) {
		x = in->mouse.x;
		y = in->mouse.y;
	}
	pressed = !!in->mouse.buttons;
	out.mouse.x = x;
	out.mouse.y = y;
	return vsc_input(&out);
}

int link_input(const struct vsc_input *in)
{
	struct vsc_input none;
	struct net_input ni;
	SceUInt64 now;
	int ret, flags, changed;

	if (holder != LINK_WIFI)
		return usb_input(in);

	/* The plugin still tells PS; it gets nothing to send. */
	neutral(&none);
	ret = usb_input(&none);
	flags = (ret < 0 ? 0 : ret & ~VSC_IN_WHEEL_FINE) |
		(net_wheel_fine() ? VSC_IN_WHEEL_FINE : 0);

	if (input_gen != stream_gen) {		/* a new stream: from 0 */
		input_gen = stream_gen;
		tot_x = tot_y = tot_wheel = tot_pan = 0;
		memset(&last_in, 0, sizeof(last_in));
		last_in_at = 0;
		motion_new = 0;
		touchpad_at = 0;
	}
	tot_x += in->rel.x;
	tot_y += in->rel.y;
	tot_wheel += in->rel.wheel * 120 + in->wheel_fine;
	tot_pan += in->pan_fine;

	now = now_us();
	memset(&ni, 0, sizeof(ni));
	ni.in = *in;
	ni.in.rel.x = ni.in.rel.y = ni.in.rel.wheel = 0;
	ni.in.wheel_fine = ni.in.pan_fine = 0;
	ni.rel_x = tot_x;
	ni.rel_y = tot_y;
	ni.wheel = tot_wheel;
	ni.pan = tot_pan;
	if (motion_new) {
		ni.flags |= NET_IN_MOTION;
		ni.motion = motion;
	}
	if (touchpad_at && now - touchpad_at < TOUCHPAD_ON_US) {
		ni.flags |= NET_IN_TOUCHPAD;
		ni.touchpad = touchpad;
	}
	changed = memcmp(&ni.in, &last_in.in, sizeof(ni.in)) || ni.rel_x != last_in.rel_x ||
		  ni.rel_y != last_in.rel_y || ni.wheel != last_in.wheel || ni.pan != last_in.pan ||
		  motion_new || (ni.flags & NET_IN_TOUCHPAD) != (last_in.flags & NET_IN_TOUCHPAD) ||
		  memcmp(&ni.touchpad, &last_in.touchpad, sizeof(ni.touchpad));
	if (changed || now - last_in_at >= NET_INPUT_KEEP_US) {
		net_input(&ni);
		last_in = ni;
		last_in_at = now;
		motion_new = 0;
	}
	return flags;
}

int link_motion(const struct cast_hid_motion *m)
{
	if (holder != LINK_WIFI)
		return vsc_motion(m);
	motion = *m;
	motion.id = CAST_HID_MOTION_ID;
	motion_new = 1;
	return 0;
}

int link_touchpad(const struct cast_hid_touchpad *t)
{
	if (holder != LINK_WIFI)
		return vsc_touchpad(t);
	touchpad = *t;
	touchpad.id = CAST_HID_TOUCHPAD_ID;
	if (touchpad.count > CAST_TOUCHPAD_FINGERS)
		touchpad.count = CAST_TOUCHPAD_FINGERS;
	touchpad_at = now_us();
	return 0;
}

int link_select(unsigned int choice)
{
	int seq = vsc_select(choice);

	if (seq > 0) {
		choice_made = (uint8_t)choice;
		choice_seq = (uint8_t)seq;
	}
	return seq;
}
