// SPDX-License-Identifier: BSD-2-Clause
/* LD_PRELOAD shim: a touch panel, a pen, a tablet pad and a touchpad for a headless shale. They do
 * what each line in the pipe $FAKE_INPUT says. X and Y go from 0 to 1 over the monitor.
 *
 * - touch down|motion ID X Y, touch up|cancel ID, touch frame
 * - panel OUTPUT: the monitor that the touch panel belongs to; without a name: not known
 * - size WIDTH HEIGHT: of the panel and of the tablet in mm, which do not know it at first
 * - pen plug|unplug, pen in|out|down|up|move X Y, pen button CODE STATE, pen axes: one value for
 * each axis
 * - pad attach, pad ring, pad button NUMBER STATE
 * - swipe|pinch|hold begin FINGERS, swipe update DX DY TIME, pinch update DX DY SCALE,
 *   swipe|pinch|hold end|cancel TIME; each number has a default, and a time is in ms
 * - keys plug|unplug, keys layout NUMBER [LOCKS]: a keyboard, a layout that the user chose on it,
 *   and the modifiers that are locked as bits
 * - board plug|unplug|type NUMBER: a keyboard of the list in fake_libinput.c, and its key A
 * - mouse plug|unplug, mouse|touchpad scroll|hscroll DISTANCE STEPS (120 is one step of a wheel)
 * - wheel plug|unplug: the media keys of a keyboard, which the kernel gives a wheel
 * - lid|tablet_mode on|off
 * - power changed: udev tells of the files in $SHALE_POWER_SUPPLY_DIR
 * - session on|off: back from a text console, or to one. Only with $FAKE_SESSION
 * - $FAKE_GLASS WIDTHxHEIGHT is the size of each monitor in mm
 * - unplug: the panel, the pen, the pad and the lid go away
 * - clock SECONDS [MS]: so much later for shale, not for the libraries: their timers stay right.
 * And MS more at each look at the clock, as on a machine where each step takes long */
#define _GNU_SOURCE
#include <dlfcn.h>
#include <fcntl.h>
#include <libudev.h>
#include <linux/input-event-codes.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/auxv.h>
#include <time.h>
#include <unistd.h>

#include <wayland-server-core.h>
#include <wlr/backend.h>
#include <wlr/backend/session.h>
#include <wlr/interfaces/wlr_keyboard.h>
#include <wlr/interfaces/wlr_pointer.h>
#include <wlr/interfaces/wlr_switch.h>
#include <wlr/interfaces/wlr_tablet_pad.h>
#include <wlr/interfaces/wlr_tablet_tool.h>
#include <wlr/interfaces/wlr_touch.h>
#include <wlr/types/wlr_output.h>

static struct wl_event_loop *loop;
static struct wlr_touch panel;
static struct wlr_tablet tablet;
static struct wlr_tablet_pad pad;
static struct wlr_pointer touchpad, mouse, wheel;
static struct wlr_keyboard keys;
static struct wlr_switch lid;
static struct wlr_backend *first_backend;
static struct wlr_tablet_tool pen = {
    .type = WLR_TABLET_TOOL_TYPE_PEN, .pressure = true, .slider = true, .wheel = true};

static time_t later;	 /* seconds */
static long tick, ticks; /* ms */
static struct wlr_session console;

int clock_gettime(clockid_t id, struct timespec *t) {
	static int (*real)(clockid_t, struct timespec *);
	if (real == NULL) {
		*(void **)&real = dlsym(RTLD_NEXT, "clock_gettime");
	}
	Dl_info caller, shale;
	int result = real(id, t);
	if (id == CLOCK_MONOTONIC && (later != 0 || tick != 0) &&
	    dladdr(__builtin_return_address(0), &caller) &&
	    dladdr((void *)getauxval(AT_ENTRY), &shale) && caller.dli_fbase == shale.dli_fbase) {
		ticks += tick;
		long ms = t->tv_nsec / 1000000 + ticks;
		t->tv_sec += later + ms / 1000;
		t->tv_nsec = ms % 1000 * 1000000 + t->tv_nsec % 1000000;
	}
	return result;
}

/* The monitor of udev: nothing plugs a battery in here. */
static int power_pipe[2] = {-1, -1};

int udev_monitor_get_fd(struct udev_monitor *monitor) {
	(void)monitor;
	return power_pipe[0] >= 0 || pipe2(power_pipe, O_CLOEXEC | O_NONBLOCK) == 0 ? power_pipe[0]
										    : -1;
}

struct udev_device *udev_monitor_receive_device(struct udev_monitor *monitor) {
	(void)monitor;
	char byte;
	while (read(power_pipe[0], &byte, 1) == 1) {
	}
	return NULL;
}

/* The shims are for shale alone. A command that it starts takes the /bin/sh of the host, and that
 * can have an older libc than the shims need. */
__attribute__((constructor)) static void keep_from_children(void) { unsetenv("LD_PRELOAD"); }

static void touch(const char *what, int id, double x, double y) {
	if (strcmp(what, "down") == 0) {
		struct wlr_touch_down_event e = {.touch = &panel, .touch_id = id, .x = x, .y = y};
		wl_signal_emit_mutable(&panel.events.down, &e);
	} else if (strcmp(what, "motion") == 0) {
		struct wlr_touch_motion_event e = {.touch = &panel, .touch_id = id, .x = x, .y = y};
		wl_signal_emit_mutable(&panel.events.motion, &e);
	} else if (strcmp(what, "up") == 0) {
		struct wlr_touch_up_event e = {.touch = &panel, .touch_id = id};
		wl_signal_emit_mutable(&panel.events.up, &e);
	} else if (strcmp(what, "cancel") == 0) {
		struct wlr_touch_cancel_event e = {.touch = &panel, .touch_id = id};
		wl_signal_emit_mutable(&panel.events.cancel, &e);
	} else {
		wl_signal_emit_mutable(&panel.events.frame, NULL);
	}
}

static const struct wlr_tablet_impl tablet_impl = {.name = "fake"};

static void pen_do(const char *what, double x, double y) {
	if (strcmp(what, "unplug") == 0) {
		wlr_tablet_finish(&tablet);
		return;
	}
	if (strcmp(what, "plug") == 0) {
		double width = tablet.width_mm, height = tablet.height_mm;
		wlr_tablet_init(&tablet, &tablet_impl, "fake tablet");
		tablet.width_mm = width;
		tablet.height_mm = height;
		wl_signal_emit_mutable(&first_backend->events.new_input, &tablet.base);
		return;
	}
	if (strcmp(what, "in") == 0 || strcmp(what, "out") == 0) {
		struct wlr_tablet_tool_proximity_event e = {
		    .tablet = &tablet, .tool = &pen, .x = x, .y = y, .state = *what == 'i'};
		wl_signal_emit_mutable(&tablet.events.proximity, &e);
	} else if (strcmp(what, "down") == 0 || strcmp(what, "up") == 0) {
		struct wlr_tablet_tool_tip_event e = {
		    .tablet = &tablet, .tool = &pen, .x = x, .y = y, .state = *what == 'd'};
		wl_signal_emit_mutable(&tablet.events.tip, &e);
	} else if (strcmp(what, "button") == 0) {
		struct wlr_tablet_tool_button_event e = {.tablet = &tablet,
							 .tool = &pen,
							 .button = (uint32_t)x,
							 .state = (enum wlr_button_state)y};
		wl_signal_emit_mutable(&tablet.events.button, &e);
	} else {
		bool moves = strcmp(what, "move") == 0;
		struct wlr_tablet_tool_axis_event e = {
		    .tablet = &tablet,
		    .tool = &pen,
		    .updated_axes =
			moves ? WLR_TABLET_TOOL_AXIS_X | WLR_TABLET_TOOL_AXIS_Y
			      : WLR_TABLET_TOOL_AXIS_PRESSURE | WLR_TABLET_TOOL_AXIS_DISTANCE |
				    WLR_TABLET_TOOL_AXIS_TILT_X | WLR_TABLET_TOOL_AXIS_ROTATION |
				    WLR_TABLET_TOOL_AXIS_SLIDER | WLR_TABLET_TOOL_AXIS_WHEEL,
		    .x = x,
		    .y = y,
		    .pressure = .75,
		    .distance = .25,
		    .tilt_x = 12,
		    .tilt_y = -3,
		    .rotation = 45,
		    .slider = .5,
		    .wheel_delta = 15};
		wl_signal_emit_mutable(&tablet.events.axis, &e);
	}
}

/* The start, a step or the end of a gesture; each kind has its own events of the same shape. */
#define GESTURE(kind, ...)                                                                         \
	do {                                                                                       \
		struct wlr_pointer_##kind##_begin_event begin = {                                  \
		    .pointer = &touchpad, .time_msec = 10, .fingers = fingers};                    \
		struct wlr_pointer_##kind##_end_event end = {                                      \
		    .pointer = &touchpad, .time_msec = time, .cancelled = what[0] == 'c'};         \
		if (strcmp(what, "begin") == 0) {                                                  \
			wl_signal_emit_mutable(&touchpad.events.kind##_begin, &begin);             \
		} else if (strcmp(what, "end") == 0 || strcmp(what, "cancel") == 0) {              \
			wl_signal_emit_mutable(&touchpad.events.kind##_end, &end);                 \
		}                                                                                  \
	} while (0)

struct gesture_numbers {
	double dx, dy, scale;
};

static void gesture(char kind, const char *what, struct gesture_numbers by) {
	bool step = strcmp(what, "update") == 0;
	uint32_t fingers = 3;
	if (!step && by.dx > 0) {
		fingers = (uint32_t)by.dx;
	}
	uint32_t time = 11;
	if (kind == 's' && step && by.scale > 0) {
		time = (uint32_t)by.scale;
	} else if (!step) {
		time = by.dx > 0 ? (uint32_t)by.dx : 12;
	}
	if (by.dx == 0 && by.dy == 0 && by.scale == 0) {
		by = (struct gesture_numbers){2.5, -1, 1.5};
	}
	if (kind == 's') {
		GESTURE(swipe);
	} else if (kind == 'p') {
		GESTURE(pinch);
	} else {
		GESTURE(hold);
	}
	struct wlr_pointer_swipe_update_event swipe = {
	    .pointer = &touchpad, .time_msec = time, .fingers = 3, .dx = by.dx, .dy = by.dy};
	struct wlr_pointer_pinch_update_event pinch = {.pointer = &touchpad,
						       .time_msec = 11,
						       .fingers = 3,
						       .dx = by.dx,
						       .dy = by.dy,
						       .scale = by.scale,
						       .rotation = 30};
	if (step && kind == 's') {
		wl_signal_emit_mutable(&touchpad.events.swipe_update, &swipe);
	} else if (step && kind == 'p') {
		wl_signal_emit_mutable(&touchpad.events.pinch_update, &pinch);
	}
}

static const struct wlr_pointer_impl pointer_impl = {.name = "fake"};
void fake_libinput_plug(const struct wlr_input_device *input); /* fake_libinput.c */
bool fake_libinput_sends(const struct wlr_input_device *input);
const char *fake_board_name(int number);
extern struct wlr_keyboard fake_board_keys[];

static void pointer_do(struct wlr_pointer *pointer, const char *what, double distance,
		       double steps) {
	struct wlr_pointer_axis_event scroll = {.pointer = pointer,
						.time_msec = 10,
						.delta = distance,
						.delta_discrete = (int32_t)steps};
	if (pointer == &touchpad) {
		scroll.source = WL_POINTER_AXIS_SOURCE_FINGER;
	}
	if (strcmp(what, "hscroll") == 0) {
		scroll.orientation = WL_POINTER_AXIS_HORIZONTAL_SCROLL;
	}
	if (strcmp(what, "plug") == 0) {
		wlr_pointer_init(pointer, &pointer_impl,
				 pointer == &wheel ? "fake wheel" : "fake mouse");
		fake_libinput_plug(&pointer->base);
		wl_signal_emit_mutable(&first_backend->events.new_input, &pointer->base);
	} else if (strcmp(what, "unplug") == 0) {
		wlr_pointer_finish(pointer);
	} else if (fake_libinput_sends(&pointer->base)) {
		wl_signal_emit_mutable(&pointer->events.axis, &scroll);
		wl_signal_emit_mutable(&pointer->events.frame, pointer);
	}
}

/* NOLINTNEXTLINE(bugprone-easily-swappable-parameters): the order of the line */
static void keys_do(const char *what, uint32_t layout, uint32_t locked) {
	static const struct wlr_keyboard_impl keyboard_impl = {.name = "fake"};
	if (strcmp(what, "plug") == 0) {
		wlr_keyboard_init(&keys, &keyboard_impl, "fake keys");
		wl_signal_emit_mutable(&first_backend->events.new_input, &keys.base);
	} else if (strcmp(what, "unplug") == 0) {
		wlr_keyboard_finish(&keys);
	} else {
		wlr_keyboard_notify_modifiers(&keys, 0, 0, locked, layout);
	}
}

/* A press and a release of the key A, or a board that comes or goes. */
static void board_do(const char *what, int number) {
	static const struct wlr_keyboard_impl keyboard_impl = {.name = "fake"};
	struct wlr_keyboard *board = &fake_board_keys[number];
	if (strcmp(what, "plug") == 0) {
		wlr_keyboard_init(board, &keyboard_impl, fake_board_name(number));
		wl_signal_emit_mutable(&first_backend->events.new_input, &board->base);
	} else if (strcmp(what, "unplug") == 0) {
		wlr_keyboard_finish(board);
	} else {
		struct wlr_keyboard_key_event press = {
		    .time_msec = 10, .keycode = KEY_A, .state = WL_KEYBOARD_KEY_STATE_PRESSED};
		wlr_keyboard_notify_key(board, &press);
		press.state = WL_KEYBOARD_KEY_STATE_RELEASED;
		wlr_keyboard_notify_key(board, &press);
	}
}

static void run_line(const char *line) {
	char device[16] = "", what[32] = "";
	double a = 0, b = 0, c = 0;
	sscanf(line, "%15s %31s %lf %lf %lf", device, what, &a, &b, &c);
	if (strcmp(device, "touch") == 0) {
		touch(what, (int)a, b, c);
	} else if (strcmp(device, "pen") == 0) {
		pen_do(what, a, b);
	} else if (strcmp(device, "panel") == 0) {
		free(panel.output_name);
		panel.output_name = what[0] != '\0' ? strdup(what) : NULL;
	} else if (strcmp(device, "size") == 0) {
		panel.width_mm = tablet.width_mm = strtod(what, NULL);
		panel.height_mm = tablet.height_mm = a;
	} else if (strcmp(device, "pad") == 0) {
		struct wlr_tablet_pad_ring_event ring = {
		    .position = 45, .source = WLR_TABLET_PAD_RING_SOURCE_FINGER};
		if (strcmp(what, "attach") == 0) {
			wl_signal_emit_mutable(&pad.events.attach_tablet, &pen);
		} else if (strcmp(what, "button") == 0) {
			struct wlr_tablet_pad_button_event button = {
			    .button = (uint32_t)a, .state = (enum wlr_button_state)b};
			wl_signal_emit_mutable(&pad.events.button, &button);
		} else if (strcmp(what, "strip") == 0) {
			struct wlr_tablet_pad_strip_event strip = {
			    .position = .25, .source = WLR_TABLET_PAD_STRIP_SOURCE_FINGER};
			wl_signal_emit_mutable(&pad.events.strip, &strip);
		} else {
			wl_signal_emit_mutable(&pad.events.ring, &ring);
		}
	} else if (strcmp(device, "keys") == 0) {
		keys_do(what, (uint32_t)a, (uint32_t)b);
	} else if (strcmp(device, "board") == 0) {
		board_do(what, (int)a);
	} else if (strcmp(device, "mouse") == 0) {
		pointer_do(&mouse, what, a, b);
	} else if (strcmp(device, "wheel") == 0) {
		pointer_do(&wheel, what, a, b);
	} else if (strcmp(device, "touchpad") == 0) {
		pointer_do(&touchpad, what, a, b);
	} else if (strcmp(device, "lid") == 0 || strcmp(device, "tablet_mode") == 0) {
		struct wlr_switch_toggle_event toggle = {.time_msec = 10};
		if (device[0] == 't') {
			toggle.switch_type = WLR_SWITCH_TYPE_TABLET_MODE;
		}
		if (strcmp(what, "on") == 0) {
			toggle.switch_state = WLR_SWITCH_STATE_ON;
		}
		wl_signal_emit_mutable(&lid.events.toggle, &toggle);
	} else if (strcmp(device, "power") == 0) {
		if (write(power_pipe[1], "", 1) != 1) {
			abort();
		}
	} else if (strcmp(device, "session") == 0) {
		console.active = strcmp(what, "on") == 0;
		wl_signal_emit_mutable(&console.events.active, NULL);
	} else if (strcmp(device, "unplug") == 0) {
		wlr_tablet_finish(&tablet);
		wl_signal_emit_mutable(&pen.events.destroy, &pen);
		wlr_tablet_pad_finish(&pad);
		wlr_touch_finish(&panel);
		wlr_switch_finish(&lid);
	} else if (strcmp(device, "clock") == 0) {
		later += strtol(what, NULL, 10);
		tick = (long)a;
	} else {
		gesture(device[0], what, (struct gesture_numbers){a, b, c});
	}
}

/* NOLINTNEXTLINE(bugprone-easily-swappable-parameters): fixed by libwayland */
static int pipe_ready(int fd, uint32_t mask, void *data) {
	(void)mask, (void)data;
	char text[4096];
	ssize_t n = read(fd, text, sizeof(text) - 1);
	if (n > 0) {
		text[n] = '\0';
		for (char *next, *line = strtok_r(text, "\n", &next); line != NULL;
		     line = strtok_r(NULL, "\n", &next)) {
			run_line(line);
		}
	}
	return 0;
}

static void output_comes(struct wl_listener *listener, void *data) {
	(void)listener;
	struct wlr_output *output = data;
	const char *glass = getenv("FAKE_GLASS");
	if (glass != NULL) {
		sscanf(glass, "%dx%d", &output->phys_width, &output->phys_height);
	}
}

static struct wl_listener new_output = {.notify = output_comes};

static void backend_goes(struct wl_listener *listener, void *data) {
	(void)data;
	wl_list_remove(&new_output.link);
	wl_list_remove(&listener->link);
}

static struct wl_listener backend_destroy = {.notify = backend_goes};

struct wlr_backend *wlr_backend_autocreate(struct wl_event_loop *l, struct wlr_session **session) {
	struct wlr_backend *(*real)(struct wl_event_loop *, struct wlr_session **);
	*(void **)&real = dlsym(RTLD_NEXT, "wlr_backend_autocreate");
	loop = l;
	struct wlr_backend *backend = real(l, session);
	if (backend != NULL) {
		wl_signal_add(&backend->events.new_output, &new_output);
		wl_signal_add(&backend->events.destroy, &backend_destroy);
	}
	if (backend != NULL && getenv("FAKE_SESSION") != NULL) {
		console.active = true;
		console.event_loop = l;
		wl_list_init(&console.devices);
		wl_signal_init(&console.events.active);
		wl_signal_init(&console.events.add_drm_card);
		wl_signal_init(&console.events.destroy);
		*session = &console;
	}
	return backend;
}

bool wlr_backend_start(struct wlr_backend *backend) {
	bool (*real)(struct wlr_backend *);
	*(void **)&real = dlsym(RTLD_NEXT, "wlr_backend_start");
	static bool inside; /* the backend starts the ones that it is made of with this function */
	if (inside) {
		return real(backend);
	}
	inside = true;
	const char *path = getenv("FAKE_INPUT");
	int fd = path != NULL ? open(path, O_RDWR | O_NONBLOCK | O_CLOEXEC) : -1;
	if (!real(backend) || loop == NULL || fd < 0) {
		return false;
	}
	static const struct wlr_touch_impl touch_impl = {.name = "fake"};
	static const struct wlr_tablet_pad_impl pad_impl = {.name = "fake"};
	first_backend = backend;
	wlr_touch_init(&panel, &touch_impl, "fake panel");
	wlr_tablet_init(&tablet, &tablet_impl, "fake tablet");
	wlr_tablet_pad_init(&pad, &pad_impl, "fake pad");
	static unsigned int number; /* of the only button and of the only ring */
	struct wlr_tablet_pad_group *group = calloc(1, sizeof(*group));
	if (group == NULL) {
		return false;
	}
	*group = (struct wlr_tablet_pad_group){.button_count = 1,
					       .buttons = &number,
					       .ring_count = 1,
					       .strip_count = 1,
					       .strips = &number,
					       .rings = &number,
					       .mode_count = 1};
	pad.button_count = pad.ring_count = pad.strip_count = 1;
	wl_list_insert(&pad.groups, &group->link);
	wlr_pointer_init(&touchpad, &pointer_impl, "fake touchpad");
	fake_libinput_plug(&touchpad.base);
	static const struct wlr_switch_impl switch_impl = {.name = "fake"};
	wlr_switch_init(&lid, &switch_impl, "fake lid");
	wl_signal_init(&pen.events.destroy);
	struct wlr_input_device *devices[] = {&panel.base, &tablet.base, &pad.base, &touchpad.base,
					      &lid.base};
	for (size_t i = 0; i < sizeof(devices) / sizeof(devices[0]); i++) {
		wl_signal_emit_mutable(&backend->events.new_input, devices[i]);
	}
	wl_event_loop_add_fd(loop, fd, WL_EVENT_READABLE, pipe_ready, NULL);
	return true;
}
