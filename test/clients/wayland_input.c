// SPDX-License-Identifier: BSD-2-Clause
/* The input devices of the Wayland test client. Each event names the window that gets it.
 *
 * The hand, a client of its own in a test:
 * - pointer X Y W H: to a place in the layout of the size W H; pointer-by DX DY: a relative motion.
 * - button CODE STATE, key CODE STATE, modifiers MASK: of the virtual pointer and keyboard.
 *
 * The windows:
 * - listen pointer|keyboard|touch|pen|relative|gestures|drag|selection|states|sizes: says each
 * event from then on; sizes: size NAME WIDTH HEIGHT for each new size that shale gives a window.
 * - move, resize, maximize, restore NAME: asks for it, with the last press.
 * - drag NAME [WINDOW|bad|own|icon]: starts a drag of a text, or of a window; bad: without a press;
 * own: without a source, so only for this client; icon: with a picture of 40x40 at the pointer.
 * - drop-source: the source of the drag goes away.
 * - no-cursor: hides the pointer in each window that it enters from then on.
 * - lock-pointer, confine NAME [X Y W H] [once]: inside that part of the window; free ends it. */
#define _GNU_SOURCE
#include <linux/input-event-codes.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>
#include <unistd.h>
#include <xkbcommon/xkbcommon.h>

#include "client_loop.h"
#include "pointer-constraints-unstable-v1-client-protocol.h"
#include "pointer-gestures-unstable-v1-client-protocol.h"
#include "relative-pointer-unstable-v1-client-protocol.h"
#include "tablet-v2-client-protocol.h"
#include "virtual-keyboard-unstable-v1-client-protocol.h"
#include "wayland_client.h"
#include "wlr-virtual-pointer-unstable-v1-client-protocol.h"
#include "xdg-shell-client-protocol.h"
#include "xdg-toplevel-drag-v1-client-protocol.h"

#define FINGERS 10

static struct wl_seat *seat;
static struct wl_pointer *pointer;
static uint32_t last_serial;
static struct wl_surface *pointed, *typed, *penned, *dragged;
static struct wl_surface *fingers[FINGERS];
static bool says_selection;

static struct zwlr_virtual_pointer_manager_v1 *virtual_pointers;
static struct zwp_virtual_keyboard_manager_v1 *virtual_keyboards;
static struct zwp_tablet_manager_v2 *tablets;
static struct zwp_relative_pointer_manager_v1 *relatives;
static struct zwp_pointer_gestures_v1 *gestures;
static struct zwp_pointer_constraints_v1 *constraints;
static struct wl_data_device_manager *data_manager;
static struct xdg_toplevel_drag_manager_v1 *toplevel_drags;

static struct wl_data_device *data_device;
static struct wl_data_source *source;
static struct wl_data_offer *offer;
static struct zwp_locked_pointer_v1 *locked;
static struct zwp_confined_pointer_v1 *confined;

struct wl_seat *input_seat(void) { return must(seat); }
uint32_t input_serial(void) { return last_serial; }

void input_forget(struct wl_surface *surface) {
	struct wl_surface **known[] = {&pointed, &typed, &penned, &dragged};
	for (size_t i = 0; i < sizeof(known) / sizeof(known[0]); i++) {
		*known[i] = *known[i] == surface ? NULL : *known[i];
	}
	for (size_t i = 0; i < FINGERS; i++) {
		fingers[i] = fingers[i] == surface ? NULL : fingers[i];
	}
	if (locked != NULL && zwp_locked_pointer_v1_get_user_data(locked) == surface) {
		zwp_locked_pointer_v1_set_user_data(locked, NULL);
	}
	if (confined != NULL && zwp_confined_pointer_v1_get_user_data(confined) == surface) {
		zwp_confined_pointer_v1_set_user_data(confined, NULL);
	}
}

/* wayland-scanner sets the parameters of the listeners. */
/* NOLINTBEGIN(bugprone-easily-swappable-parameters) */
static void say_at(const char *event, struct wl_surface *surface, wl_fixed_t x, wl_fixed_t y) {
	if (surface != NULL) { /* the client destroyed it, and the server did not know yet */
		say("%s %s %g %g", event, surface_name(surface), wl_fixed_to_double(x),
		    wl_fixed_to_double(y));
	}
}

/* --- pointer */
static bool no_cursor;

static void pointer_enter(UNUSED void *data, struct wl_pointer *p, uint32_t serial,
			  struct wl_surface *surface, wl_fixed_t x, wl_fixed_t y) {
	pointed = surface;
	if (no_cursor) {
		wl_pointer_set_cursor(p, serial, NULL, 0, 0);
	}
	say_at("enter", surface, x, y);
}

static void pointer_leave(UNUSED void *data, UNUSED struct wl_pointer *p, UNUSED uint32_t serial,
			  struct wl_surface *surface) {
	if (surface != NULL) {
		say("leave %s", surface_name(surface));
	}
	pointed = NULL;
}

static void pointer_motion(UNUSED void *data, UNUSED struct wl_pointer *p, UNUSED uint32_t time,
			   wl_fixed_t x, wl_fixed_t y) {
	say_at("motion", pointed, x, y);
}

static void pointer_button(UNUSED void *data, UNUSED struct wl_pointer *p, uint32_t serial,
			   UNUSED uint32_t time, uint32_t button, uint32_t state) {
	const char *event = state == WL_POINTER_BUTTON_STATE_PRESSED ? "press" : "release";
	if (state == WL_POINTER_BUTTON_STATE_PRESSED) {
		last_serial = serial;
	}
	if (pointed == NULL) {
		return;
	}
	if (button == BTN_LEFT) {
		say("%s %s", event, surface_name(pointed));
	} else {
		say("%s %s %u", event, surface_name(pointed), button);
	}
}

static void pointer_axis(UNUSED void *data, UNUSED struct wl_pointer *p, UNUSED uint32_t time,
			 UNUSED uint32_t axis, wl_fixed_t value) {
	if (pointed != NULL) {
		say("scroll %s %g", surface_name(pointed), wl_fixed_to_double(value));
	}
}

static void pointer_axis_stop(UNUSED void *data, UNUSED struct wl_pointer *p, UNUSED uint32_t time,
			      UNUSED uint32_t axis) {
	if (pointed != NULL) {
		say("scroll-stop %s", surface_name(pointed));
	}
}

static void pointer_frame(UNUSED void *data, UNUSED struct wl_pointer *p) {}
static void pointer_axis_source(UNUSED void *data, UNUSED struct wl_pointer *p,
				UNUSED uint32_t from) {}
static void pointer_axis_discrete(UNUSED void *data, UNUSED struct wl_pointer *p,
				  UNUSED uint32_t axis, UNUSED int32_t steps) {}

static const struct wl_pointer_listener pointer_listener = {
    .enter = pointer_enter,
    .leave = pointer_leave,
    .motion = pointer_motion,
    .button = pointer_button,
    .axis = pointer_axis,
    .frame = pointer_frame,
    .axis_source = pointer_axis_source,
    .axis_stop = pointer_axis_stop,
    .axis_discrete = pointer_axis_discrete,
};

static void relative_motion(UNUSED void *data, UNUSED struct zwp_relative_pointer_v1 *relative,
			    UNUSED uint32_t high, UNUSED uint32_t low, wl_fixed_t dx, wl_fixed_t dy,
			    UNUSED wl_fixed_t raw_dx, UNUSED wl_fixed_t raw_dy) {
	say_at("relative", pointed, dx, dy);
}

static const struct zwp_relative_pointer_v1_listener relative_listener = {.relative_motion =
									      relative_motion};

/* --- keyboard */
static void keyboard_keymap(UNUSED void *data, UNUSED struct wl_keyboard *k, UNUSED uint32_t format,
			    int fd, UNUSED uint32_t size) {
	close(fd);
}

static void keyboard_enter(UNUSED void *data, UNUSED struct wl_keyboard *k, UNUSED uint32_t serial,
			   struct wl_surface *surface, struct wl_array *keys) {
	typed = surface;
	say(keys->size == 0 ? "focus %s" : "focus %s with a key", surface_name(surface));
}

static void keyboard_leave(UNUSED void *data, UNUSED struct wl_keyboard *k, UNUSED uint32_t serial,
			   struct wl_surface *surface) {
	if (surface != NULL) { /* the client destroyed it: no news */
		say("unfocus %s", surface_name(surface));
	}
	typed = NULL;
}

static void keyboard_key(UNUSED void *data, UNUSED struct wl_keyboard *k, UNUSED uint32_t serial,
			 UNUSED uint32_t time, uint32_t key, uint32_t state) {
	say("key %s %u %u", surface_name(typed), key, state);
}

static void keyboard_modifiers(UNUSED void *data, UNUSED struct wl_keyboard *k,
			       UNUSED uint32_t serial, UNUSED uint32_t down,
			       UNUSED uint32_t latched, UNUSED uint32_t locks,
			       UNUSED uint32_t group) {}

static void keyboard_repeat_info(UNUSED void *data, UNUSED struct wl_keyboard *k,
				 UNUSED int32_t rate, UNUSED int32_t delay) {}

static const struct wl_keyboard_listener keyboard_listener = {
    .keymap = keyboard_keymap,
    .enter = keyboard_enter,
    .leave = keyboard_leave,
    .key = keyboard_key,
    .modifiers = keyboard_modifiers,
    .repeat_info = keyboard_repeat_info,
};

/* --- touch */
static void touch_down(UNUSED void *data, UNUSED struct wl_touch *t, uint32_t serial,
		       UNUSED uint32_t time, struct wl_surface *surface, int32_t id, wl_fixed_t x,
		       wl_fixed_t y) {
	bool first = true;
	for (size_t i = 0; i < FINGERS; i++) {
		first = first && (fingers[i] == NULL || i == (size_t)id % FINGERS);
	}
	last_serial = first ? serial : last_serial; /* of the finger that began it */
	fingers[id % FINGERS] = surface;
	say("down %s %d %g %g", surface_name(surface), id, wl_fixed_to_double(x),
	    wl_fixed_to_double(y));
}

static void touch_up(UNUSED void *data, UNUSED struct wl_touch *t, UNUSED uint32_t serial,
		     UNUSED uint32_t time, int32_t id) {
	if (fingers[id % FINGERS] != NULL) {
		say("up %s %d", surface_name(fingers[id % FINGERS]), id);
	}
	fingers[id % FINGERS] = NULL;
}

static void touch_motion(UNUSED void *data, UNUSED struct wl_touch *t, UNUSED uint32_t time,
			 int32_t id, wl_fixed_t x, wl_fixed_t y) {
	if (fingers[id % FINGERS] != NULL) {
		say("slide %s %d %g %g", surface_name(fingers[id % FINGERS]), id,
		    wl_fixed_to_double(x), wl_fixed_to_double(y));
	}
}

static void touch_frame(UNUSED void *data, UNUSED struct wl_touch *t) {}
static void touch_cancel(UNUSED void *data, UNUSED struct wl_touch *t) {
	memset((void *)fingers, 0, sizeof(fingers));
	say("touch-cancel");
}

static const struct wl_touch_listener touch_listener = {
    .down = touch_down,
    .up = touch_up,
    .motion = touch_motion,
    .frame = touch_frame,
    .cancel = touch_cancel,
};

/* --- pen */
static void pen_in(UNUSED void *data, UNUSED struct zwp_tablet_tool_v2 *t, UNUSED uint32_t serial,
		   UNUSED struct zwp_tablet_v2 *tablet, struct wl_surface *surface) {
	penned = surface;
	say("pen-in %s", surface_name(surface));
}

static void pen_out(UNUSED void *data, UNUSED struct zwp_tablet_tool_v2 *t) {
	say("pen-out %s", surface_name(penned));
	penned = NULL;
}

static void pen_down(UNUSED void *data, UNUSED struct zwp_tablet_tool_v2 *t, uint32_t serial) {
	last_serial = serial;
	say("pen-down %s", surface_name(penned));
}

static void pen_up(UNUSED void *data, UNUSED struct zwp_tablet_tool_v2 *t) {
	say("pen-up %s", surface_name(penned));
}

static void pen_motion(UNUSED void *data, UNUSED struct zwp_tablet_tool_v2 *t, wl_fixed_t x,
		       wl_fixed_t y) {
	say_at("pen-motion", penned, x, y);
}

static void pen_pressure(UNUSED void *data, UNUSED struct zwp_tablet_tool_v2 *t, uint32_t value) {
	say("pressure %u", value);
}

static void pen_distance(UNUSED void *data, UNUSED struct zwp_tablet_tool_v2 *t, uint32_t value) {
	say("distance %u", value);
}

static void pen_tilt(UNUSED void *data, UNUSED struct zwp_tablet_tool_v2 *t, wl_fixed_t x,
		     wl_fixed_t y) {
	say("tilt %g %g", wl_fixed_to_double(x), wl_fixed_to_double(y));
}

static void pen_rotation(UNUSED void *data, UNUSED struct zwp_tablet_tool_v2 *t, wl_fixed_t value) {
	say("rotation %g", wl_fixed_to_double(value));
}

static void pen_slider(UNUSED void *data, UNUSED struct zwp_tablet_tool_v2 *t, int32_t value) {
	say("slider %d", value);
}

static void pen_wheel(UNUSED void *data, UNUSED struct zwp_tablet_tool_v2 *t, wl_fixed_t degrees,
		      int32_t clicks) {
	say("wheel %g %d", wl_fixed_to_double(degrees), clicks);
}

static void pen_button(UNUSED void *data, UNUSED struct zwp_tablet_tool_v2 *t,
		       UNUSED uint32_t serial, uint32_t button, uint32_t state) {
	say("pen-button %s %u %u", surface_name(penned), button, state);
}

static void pen_value(UNUSED void *data, UNUSED struct zwp_tablet_tool_v2 *t,
		      UNUSED uint32_t value) {}
static void pen_id(UNUSED void *data, UNUSED struct zwp_tablet_tool_v2 *t, UNUSED uint32_t high,
		   UNUSED uint32_t low) {}
static void pen_nothing(UNUSED void *data, UNUSED struct zwp_tablet_tool_v2 *t) {}

static const struct zwp_tablet_tool_v2_listener pen_listener = {
    .type = pen_value,
    .hardware_serial = pen_id,
    .hardware_id_wacom = pen_id,
    .capability = pen_value,
    .done = pen_nothing,
    .removed = pen_nothing,
    .proximity_in = pen_in,
    .proximity_out = pen_out,
    .down = pen_down,
    .up = pen_up,
    .motion = pen_motion,
    .pressure = pen_pressure,
    .distance = pen_distance,
    .tilt = pen_tilt,
    .rotation = pen_rotation,
    .slider = pen_slider,
    .wheel = pen_wheel,
    .button = pen_button,
    .frame = pen_value,
};

static void tablet_added(UNUSED void *data, UNUSED struct zwp_tablet_seat_v2 *s,
			 UNUSED struct zwp_tablet_v2 *tablet) {}

static void pen_added(UNUSED void *data, UNUSED struct zwp_tablet_seat_v2 *s,
		      struct zwp_tablet_tool_v2 *pen) {
	zwp_tablet_tool_v2_add_listener(pen, &pen_listener, NULL);
}

/* --- the pad: a group, a ring and a button */
static void ring_source(UNUSED void *data, UNUSED struct zwp_tablet_pad_ring_v2 *ring,
			UNUSED uint32_t kind) {}
static void ring_angle(UNUSED void *data, UNUSED struct zwp_tablet_pad_ring_v2 *ring,
		       wl_fixed_t degrees) {
	say("pad-ring %g", wl_fixed_to_double(degrees));
}
static void ring_stop(UNUSED void *data, UNUSED struct zwp_tablet_pad_ring_v2 *ring) {}
static void ring_frame(UNUSED void *data, UNUSED struct zwp_tablet_pad_ring_v2 *ring,
		       UNUSED uint32_t time) {}
static const struct zwp_tablet_pad_ring_v2_listener ring_listener = {
    .source = ring_source, .angle = ring_angle, .stop = ring_stop, .frame = ring_frame};

static void group_buttons(UNUSED void *data, UNUSED struct zwp_tablet_pad_group_v2 *group,
			  UNUSED struct wl_array *buttons) {}
static void group_ring(UNUSED void *data, UNUSED struct zwp_tablet_pad_group_v2 *group,
		       struct zwp_tablet_pad_ring_v2 *ring) {
	zwp_tablet_pad_ring_v2_add_listener(ring, &ring_listener, NULL);
}
static void group_strip(UNUSED void *data, UNUSED struct zwp_tablet_pad_group_v2 *group,
			UNUSED struct zwp_tablet_pad_strip_v2 *strip) {}
static void group_value(UNUSED void *data, UNUSED struct zwp_tablet_pad_group_v2 *group,
			UNUSED uint32_t value) {}
static void group_done(UNUSED void *data, UNUSED struct zwp_tablet_pad_group_v2 *group) {}
static void group_mode(UNUSED void *data, UNUSED struct zwp_tablet_pad_group_v2 *group,
		       UNUSED uint32_t time, UNUSED uint32_t serial, UNUSED uint32_t mode) {}
static const struct zwp_tablet_pad_group_v2_listener group_listener = {.buttons = group_buttons,
								       .ring = group_ring,
								       .strip = group_strip,
								       .modes = group_value,
								       .done = group_done,
								       .mode_switch = group_mode};

static void pad_group(UNUSED void *data, UNUSED struct zwp_tablet_pad_v2 *pad,
		      struct zwp_tablet_pad_group_v2 *group) {
	zwp_tablet_pad_group_v2_add_listener(group, &group_listener, NULL);
}
static void pad_path(UNUSED void *data, UNUSED struct zwp_tablet_pad_v2 *pad,
		     UNUSED const char *path) {}
static void pad_buttons(UNUSED void *data, UNUSED struct zwp_tablet_pad_v2 *pad,
			UNUSED uint32_t count) {}
static void pad_nothing(UNUSED void *data, UNUSED struct zwp_tablet_pad_v2 *pad) {}
static void pad_button(UNUSED void *data, UNUSED struct zwp_tablet_pad_v2 *pad,
		       UNUSED uint32_t time, uint32_t button, uint32_t state) {
	say("pad-button %u %u", button, state);
}
static void pad_enter(UNUSED void *data, UNUSED struct zwp_tablet_pad_v2 *pad,
		      UNUSED uint32_t serial, UNUSED struct zwp_tablet_v2 *tablet,
		      struct wl_surface *surface) {
	say("pad-in %s", surface_name(surface));
}
static void pad_leave(UNUSED void *data, UNUSED struct zwp_tablet_pad_v2 *pad,
		      UNUSED uint32_t serial, UNUSED struct wl_surface *surface) {
	say("pad-out");
}
static const struct zwp_tablet_pad_v2_listener pad_listener = {.group = pad_group,
							       .path = pad_path,
							       .buttons = pad_buttons,
							       .done = pad_nothing,
							       .button = pad_button,
							       .enter = pad_enter,
							       .leave = pad_leave,
							       .removed = pad_nothing};

static void pad_added(UNUSED void *data, UNUSED struct zwp_tablet_seat_v2 *s,
		      struct zwp_tablet_pad_v2 *pad) {
	zwp_tablet_pad_v2_add_listener(pad, &pad_listener, NULL);
}

static const struct zwp_tablet_seat_v2_listener tablet_seat_listener = {
    .tablet_added = tablet_added,
    .tool_added = pen_added,
    .pad_added = pad_added,
};

/* --- gestures */
#define GESTURE_LISTENER(kind)                                                                     \
	static void kind##_begin(UNUSED void *data,                                                \
				 UNUSED struct zwp_pointer_gesture_##kind##_v1 *gesture,           \
				 UNUSED uint32_t serial, UNUSED uint32_t time,                     \
				 struct wl_surface *surface, uint32_t count) {                     \
		say(#kind " %s %u", surface_name(surface), count);                                 \
	}                                                                                          \
	static void kind##_end(UNUSED void *data,                                                  \
			       UNUSED struct zwp_pointer_gesture_##kind##_v1 *gesture,             \
			       UNUSED uint32_t serial, UNUSED uint32_t time, int32_t cancelled) {  \
		say(#kind "-%s", cancelled ? "cancel" : "end");                                    \
	}
GESTURE_LISTENER(swipe)
GESTURE_LISTENER(pinch)
GESTURE_LISTENER(hold)

static void swipe_update(UNUSED void *data, UNUSED struct zwp_pointer_gesture_swipe_v1 *gesture,
			 UNUSED uint32_t time, wl_fixed_t dx, wl_fixed_t dy) {
	say("swipe-by %g %g", wl_fixed_to_double(dx), wl_fixed_to_double(dy));
}

static void pinch_update(UNUSED void *data, UNUSED struct zwp_pointer_gesture_pinch_v1 *gesture,
			 UNUSED uint32_t time, wl_fixed_t dx, wl_fixed_t dy, wl_fixed_t scale,
			 wl_fixed_t rotation) {
	say("pinch-by %g %g %g %g", wl_fixed_to_double(dx), wl_fixed_to_double(dy),
	    wl_fixed_to_double(scale), wl_fixed_to_double(rotation));
}

static const struct zwp_pointer_gesture_swipe_v1_listener swipe_listener = {
    .begin = swipe_begin, .update = swipe_update, .end = swipe_end};
static const struct zwp_pointer_gesture_pinch_v1_listener pinch_listener = {
    .begin = pinch_begin, .update = pinch_update, .end = pinch_end};
static const struct zwp_pointer_gesture_hold_v1_listener hold_listener = {.begin = hold_begin,
									  .end = hold_end};

/* --- drag and drop, and the selection */
static void source_target(UNUSED void *data, UNUSED struct wl_data_source *s,
			  UNUSED const char *type) {}

static void source_send(UNUSED void *data, UNUSED struct wl_data_source *s, const char *type,
			int fd) {
	if (dprintf(fd, "%s", type) < 0) {
		fail("no reader for the drag");
	}
	close(fd);
}

static void source_cancelled(UNUSED void *data, UNUSED struct wl_data_source *s) {
	say("drag-cancelled");
}

static void source_dropped(UNUSED void *data, UNUSED struct wl_data_source *s) {
	say("drag-dropped");
}

static void source_finished(UNUSED void *data, UNUSED struct wl_data_source *s) {
	say("drag-finished");
}

static void source_action(UNUSED void *data, UNUSED struct wl_data_source *s,
			  UNUSED uint32_t action) {}

static const struct wl_data_source_listener source_listener = {
    .target = source_target,
    .send = source_send,
    .cancelled = source_cancelled,
    .dnd_drop_performed = source_dropped,
    .dnd_finished = source_finished,
    .action = source_action,
};

static void data_offer(UNUSED void *data, UNUSED struct wl_data_device *device,
		       UNUSED struct wl_data_offer *o) {}

static void drag_enter(UNUSED void *data, UNUSED struct wl_data_device *device, uint32_t serial,
		       struct wl_surface *surface, wl_fixed_t x, wl_fixed_t y,
		       struct wl_data_offer *o) {
	dragged = surface;
	offer = o;
	if (o != NULL) { /* none: a drag inside one client */
		wl_data_offer_accept(o, serial, "text/plain");
		wl_data_offer_set_actions(o, WL_DATA_DEVICE_MANAGER_DND_ACTION_COPY,
					  WL_DATA_DEVICE_MANAGER_DND_ACTION_COPY);
	}
	say_at("drag-enter", surface, x, y);
}

static void drag_leave(UNUSED void *data, UNUSED struct wl_data_device *device) {
	say("drag-leave %s", surface_name(dragged));
	dragged = NULL;
}

static void drag_motion(UNUSED void *data, UNUSED struct wl_data_device *device,
			UNUSED uint32_t time, UNUSED wl_fixed_t x, UNUSED wl_fixed_t y) {}

/* Another client has the text: this one can wait for it. */
static void drag_drop(UNUSED void *data, UNUSED struct wl_data_device *device) {
	char text[32] = "";
	int fds[2];
	if (offer != NULL && source == NULL && pipe(fds) == 0) {
		wl_data_offer_receive(offer, "text/plain", fds[1]);
		close(fds[1]);
		wl_display_flush(display);
		if (read(fds[0], text, sizeof(text) - 1) < 0) {
			fail("no text in the drop");
		}
		close(fds[0]);
		wl_data_offer_finish(offer);
	}
	say("drop %s %s", surface_name(dragged), text);
}

static void selection(UNUSED void *data, UNUSED struct wl_data_device *device,
		      UNUSED struct wl_data_offer *o) {
	if (says_selection) {
		say("selection");
	}
}

static const struct wl_data_device_listener data_device_listener = {
    .data_offer = data_offer,
    .enter = drag_enter,
    .leave = drag_leave,
    .motion = drag_motion,
    .drop = drag_drop,
    .selection = selection,
};

/* --- pointer constraints */
static void pointer_locked(void *data, UNUSED struct zwp_locked_pointer_v1 *l) {
	say("locked-pointer %s", surface_name(data));
}
static void pointer_unlocked(void *data, UNUSED struct zwp_locked_pointer_v1 *l) {
	say("unlocked-pointer %s", surface_name(data));
}
static void pointer_confined(void *data, UNUSED struct zwp_confined_pointer_v1 *c) {
	say("confined %s", surface_name(data));
}
static void pointer_unconfined(void *data, UNUSED struct zwp_confined_pointer_v1 *c) {
	say("unconfined %s", surface_name(data));
}
/* NOLINTEND(bugprone-easily-swappable-parameters) */

static const struct zwp_locked_pointer_v1_listener locked_listener = {.locked = pointer_locked,
								      .unlocked = pointer_unlocked};
static const struct zwp_confined_pointer_v1_listener confined_listener = {
    .confined = pointer_confined, .unconfined = pointer_unconfined};

static bool cmd_constrain(int argc, char **argv) {
	struct window *w = must(find_window(argv[1]));
	bool once = strcmp(argv[argc - 1], "once") == 0;
	struct wl_region *region = NULL;
	if (argc >= 6) {
		region = wl_compositor_create_region(compositor);
		wl_region_add(region, atoi(argv[2]), atoi(argv[3]), atoi(argv[4]), atoi(argv[5]));
	}
	uint32_t life = once ? ZWP_POINTER_CONSTRAINTS_V1_LIFETIME_ONESHOT
			     : ZWP_POINTER_CONSTRAINTS_V1_LIFETIME_PERSISTENT;
	if (strcmp(argv[0], "lock-pointer") == 0) {
		locked = zwp_pointer_constraints_v1_lock_pointer(must(constraints), w->surface,
								 must(pointer), region, life);
		zwp_locked_pointer_v1_add_listener(locked, &locked_listener, w->surface);
	} else if (confined != NULL) { /* again: another part of the window */
		zwp_confined_pointer_v1_set_region(confined, region);
		wl_surface_commit(w->surface);
	} else {
		confined = zwp_pointer_constraints_v1_confine_pointer(must(constraints), w->surface,
								      must(pointer), region, life);
		zwp_confined_pointer_v1_add_listener(confined, &confined_listener, w->surface);
	}
	if (region != NULL) {
		wl_region_destroy(region);
	}
	return true;
}

/* Where the pointer is to be after the lock. */
static bool cmd_hint(UNUSED int argc, char **argv) {
	struct window *w = must(find_window(argv[1]));
	zwp_locked_pointer_v1_set_cursor_position_hint(
	    must(locked), wl_fixed_from_double(atof(argv[2])), wl_fixed_from_double(atof(argv[3])));
	wl_surface_commit(w->surface);
	return true;
}

static bool cmd_no_cursor(UNUSED int argc, UNUSED char **argv) {
	no_cursor = true;
	return true;
}

static bool cmd_free(UNUSED int argc, UNUSED char **argv) {
	if (locked != NULL) {
		zwp_locked_pointer_v1_destroy(locked);
	}
	if (confined != NULL) {
		zwp_confined_pointer_v1_destroy(confined);
	}
	locked = NULL;
	confined = NULL;
	return true;
}

/* --- what a window asks for */
static bool cmd_ask(UNUSED int argc, char **argv) {
	struct window *w = must(find_window(argv[1]));
	struct xdg_toplevel *toplevel = w->toplevel;
	if (strcmp(argv[0], "move") == 0) {
		xdg_toplevel_move(toplevel, seat, last_serial);
	} else if (strcmp(argv[0], "resize") == 0) {
		xdg_toplevel_resize(toplevel, seat, last_serial,
				    XDG_TOPLEVEL_RESIZE_EDGE_BOTTOM_RIGHT);
	} else if (strcmp(argv[0], "maximize") == 0) {
		xdg_toplevel_set_maximized(toplevel);
	} else {
		xdg_toplevel_unset_maximized(toplevel);
	}
	return true;
}

static bool cmd_drag(int argc, char **argv) {
	struct window *w = must(find_window(argv[1]));
	bool bad = argc > 2 && strcmp(argv[2], "bad") == 0;
	if (argc > 2 && strcmp(argv[2], "own") == 0) {
		wl_data_device_start_drag(must(data_device), NULL, w->surface, NULL, last_serial);
		return true;
	}
	source = wl_data_device_manager_create_data_source(must(data_manager));
	wl_data_source_add_listener(source, &source_listener, NULL);
	wl_data_source_offer(source, "text/plain");
	wl_data_source_set_actions(source, WL_DATA_DEVICE_MANAGER_DND_ACTION_COPY);
	bool with_icon = argc > 2 && strcmp(argv[2], "icon") == 0;
	if (argc > 2 && !bad && !with_icon) {
		struct window *window = must(find_window(argv[2]));
		struct xdg_toplevel_drag_v1 *drag =
		    xdg_toplevel_drag_manager_v1_get_xdg_toplevel_drag(must(toplevel_drags),
								       source);
		xdg_toplevel_drag_v1_attach(drag, window->toplevel, 8, 8);
	}
	struct wl_surface *icon = with_icon ? wl_compositor_create_surface(must(compositor)) : NULL;
	wl_data_device_start_drag(must(data_device), source, w->surface, icon,
				  bad ? 0 : last_serial);
	if (icon != NULL) {
		surface_draw(icon, 40, 40, 0x80);
	}
	return true;
}

static bool cmd_drop_source(UNUSED int argc, UNUSED char **argv) {
	wl_data_source_destroy(must(source));
	source = NULL;
	return true;
}

static bool cmd_listen(int argc, char **argv) {
	for (int i = 1; i < argc; i++) {
		const char *what = argv[i];
		if (strcmp(what, "states") == 0) {
			says_states = true;
		} else if (strcmp(what, "sizes") == 0) {
			says_sizes = true;
		} else if (strcmp(what, "keyboard") == 0) {
			wl_keyboard_add_listener(wl_seat_get_keyboard(must(seat)),
						 &keyboard_listener, NULL);
		} else if (strcmp(what, "touch") == 0) {
			wl_touch_add_listener(wl_seat_get_touch(must(seat)), &touch_listener, NULL);
		} else if (strcmp(what, "pen") == 0) {
			zwp_tablet_seat_v2_add_listener(
			    zwp_tablet_manager_v2_get_tablet_seat(must(tablets), seat),
			    &tablet_seat_listener, NULL);
		} else if (strcmp(what, "drag") == 0 || strcmp(what, "selection") == 0) {
			says_selection = says_selection || *what == 's';
			if (data_device == NULL) {
				data_device = wl_data_device_manager_get_data_device(
				    must(data_manager), seat);
				wl_data_device_add_listener(data_device, &data_device_listener,
							    NULL);
			}
		} else if (pointer == NULL) {
			pointer = wl_seat_get_pointer(must(seat));
			wl_pointer_add_listener(pointer, &pointer_listener, NULL);
		}
		if (strcmp(what, "relative") == 0) {
			zwp_relative_pointer_v1_add_listener(
			    zwp_relative_pointer_manager_v1_get_relative_pointer(must(relatives),
										 pointer),
			    &relative_listener, NULL);
		} else if (strcmp(what, "gestures") == 0) {
			zwp_pointer_gesture_swipe_v1_add_listener(
			    zwp_pointer_gestures_v1_get_swipe_gesture(must(gestures), pointer),
			    &swipe_listener, NULL);
			zwp_pointer_gesture_pinch_v1_add_listener(
			    zwp_pointer_gestures_v1_get_pinch_gesture(gestures, pointer),
			    &pinch_listener, NULL);
			zwp_pointer_gesture_hold_v1_add_listener(
			    zwp_pointer_gestures_v1_get_hold_gesture(gestures, pointer),
			    &hold_listener, NULL);
		}
	}
	return true;
}

/* --- the hand */
static bool cmd_pointer(UNUSED int argc, char **argv) {
	static struct zwlr_virtual_pointer_v1 *hand;
	static uint32_t time;
	if (hand == NULL) {
		hand = zwlr_virtual_pointer_manager_v1_create_virtual_pointer(
		    must(virtual_pointers), seat);
	}
	time++;
	if (strcmp(argv[0], "pointer") == 0) {
		if (argc < 5) {
			return false;
		}
		zwlr_virtual_pointer_v1_motion_absolute(
		    hand, time, (uint32_t)atoi(argv[1]), (uint32_t)atoi(argv[2]),
		    (uint32_t)atoi(argv[3]), (uint32_t)atoi(argv[4]));
	} else if (strcmp(argv[0], "pointer-by") == 0) {
		zwlr_virtual_pointer_v1_motion(hand, time, wl_fixed_from_double(atof(argv[1])),
					       wl_fixed_from_double(atof(argv[2])));
	} else {
		zwlr_virtual_pointer_v1_button(hand, time, (uint32_t)atoi(argv[1]),
					       (uint32_t)atoi(argv[2]));
	}
	zwlr_virtual_pointer_v1_frame(hand);
	return true;
}

static struct zwp_virtual_keyboard_v1 *keyboard_new(void) {
	struct zwp_virtual_keyboard_v1 *keyboard =
	    zwp_virtual_keyboard_manager_v1_create_virtual_keyboard(must(virtual_keyboards), seat);
	struct xkb_context *context = xkb_context_new(XKB_CONTEXT_NO_FLAGS);
	const char *layout = getenv("KEY_LAYOUT");
	if (layout == NULL) {
		layout = "us";
	}
	struct xkb_keymap *keymap = must(xkb_keymap_new_from_names(
	    context, &(struct xkb_rule_names){.layout = layout}, XKB_KEYMAP_COMPILE_NO_FLAGS));
	char *text = xkb_keymap_get_as_string(keymap, XKB_KEYMAP_FORMAT_TEXT_V1);
	size_t size = strlen(text) + 1;
	int fd = memfd_create("keymap", MFD_CLOEXEC);
	if (fd < 0 || write(fd, text, size) != (ssize_t)size) {
		fail("no keymap");
	}
	zwp_virtual_keyboard_v1_keymap(keyboard, WL_KEYBOARD_KEYMAP_FORMAT_XKB_V1, fd,
				       (uint32_t)size);
	close(fd);
	free(text);
	xkb_keymap_unref(keymap);
	xkb_context_unref(context);
	return keyboard;
}

static bool cmd_key(int argc, char **argv) {
	static struct zwp_virtual_keyboard_v1 *hand;
	static uint32_t time;
	if (hand == NULL) {
		hand = keyboard_new();
	}
	if (strcmp(argv[0], "modifiers") == 0) {
		zwp_virtual_keyboard_v1_modifiers(hand, (uint32_t)atoi(argv[1]), 0, 0, 0);
	} else if (argc > 2) {
		zwp_virtual_keyboard_v1_key(hand, ++time, (uint32_t)atoi(argv[1]),
					    (uint32_t)atoi(argv[2]));
	}
	return true;
}

const struct command input_commands[] = {
    {"listen", 2, cmd_listen},
    {"move", 2, cmd_ask},
    {"resize", 2, cmd_ask},
    {"maximize", 2, cmd_ask},
    {"restore", 2, cmd_ask},
    {"drag", 2, cmd_drag},
    {"drop-source", 1, cmd_drop_source},
    {"lock-pointer", 2, cmd_constrain},
    {"confine", 2, cmd_constrain},
    {"hint", 4, cmd_hint},
    {"free", 1, cmd_free},
    {"no-cursor", 1, cmd_no_cursor},
    {"pointer", 5, cmd_pointer},
    {"pointer-by", 3, cmd_pointer},
    {"button", 3, cmd_pointer},
    {"key", 2, cmd_key},
    {"modifiers", 2, cmd_key},
};
const size_t input_command_count = sizeof(input_commands) / sizeof(input_commands[0]);

void input_global(struct wl_registry *registry, uint32_t name, const char *interface) {
	const struct {
		const struct wl_interface *interface;
		uint32_t version;
		void **object;
	} globals[] = {
	    {&wl_seat_interface, 5, (void **)&seat},
	    {&zwlr_virtual_pointer_manager_v1_interface, 1, (void **)&virtual_pointers},
	    {&zwp_virtual_keyboard_manager_v1_interface, 1, (void **)&virtual_keyboards},
	    {&zwp_tablet_manager_v2_interface, 1, (void **)&tablets},
	    {&zwp_relative_pointer_manager_v1_interface, 1, (void **)&relatives},
	    {&zwp_pointer_gestures_v1_interface, 3, (void **)&gestures},
	    {&zwp_pointer_constraints_v1_interface, 1, (void **)&constraints},
	    {&wl_data_device_manager_interface, 3, (void **)&data_manager},
	    {&xdg_toplevel_drag_manager_v1_interface, 1, (void **)&toplevel_drags},
	};
	for (size_t i = 0; i < sizeof(globals) / sizeof(globals[0]); i++) {
		if (strcmp(interface, globals[i].interface->name) == 0) {
			*globals[i].object = wl_registry_bind(registry, name, globals[i].interface,
							      globals[i].version);
		}
	}
}
