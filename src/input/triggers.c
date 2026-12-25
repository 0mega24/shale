// SPDX-License-Identifier: BSD-2-Clause
/* What bind() takes besides keys: the buttons and the scroll of a pointer, the lid and tablet mode,
 * and what gesture() takes. A binding keeps each as a keysym that no keyboard has. */
#include <linux/input-event-codes.h>
#include <math.h>
#include <stdlib.h>
#include <string.h>
#include <wlr/types/wlr_input_device.h>
#include <wlr/types/wlr_keyboard.h>
#include <wlr/types/wlr_pointer.h>
#include <wlr/types/wlr_switch.h>

#include "shale.h"

/* Buttons follow BTN_LEFT, and a scroll is its axis times two, plus one for right and down. */
enum trigger {
	TRIGGER_BUTTON = 0x20000000, /* above the last keysym */
	TRIGGER_SCROLL = TRIGGER_BUTTON + 8,
	TRIGGER_LID_OPEN = TRIGGER_SCROLL + 4,
	TRIGGER_LID_CLOSE,
	TRIGGER_TABLET_OFF,
	TRIGGER_TABLET_ON,
	TRIGGER_GESTURE, /* plus the fingers times SHALE_GESTURES, plus the gesture */
};

static const struct {
	const char *name;
	xkb_keysym_t sym;
} triggers[] = {
    {"button_left", TRIGGER_BUTTON},
    {"button_right", TRIGGER_BUTTON + BTN_RIGHT - BTN_LEFT},
    {"button_middle", TRIGGER_BUTTON + BTN_MIDDLE - BTN_LEFT},
    {"button_side", TRIGGER_BUTTON + BTN_SIDE - BTN_LEFT},
    {"button_extra", TRIGGER_BUTTON + BTN_EXTRA - BTN_LEFT},
    {"button_forward", TRIGGER_BUTTON + BTN_FORWARD - BTN_LEFT},
    {"button_back", TRIGGER_BUTTON + BTN_BACK - BTN_LEFT},
    {"button_task", TRIGGER_BUTTON + BTN_TASK - BTN_LEFT},
    {"scroll_up", TRIGGER_SCROLL + (2 * WL_POINTER_AXIS_VERTICAL_SCROLL)},
    {"scroll_down", TRIGGER_SCROLL + (2 * WL_POINTER_AXIS_VERTICAL_SCROLL) + 1},
    {"scroll_left", TRIGGER_SCROLL + (2 * WL_POINTER_AXIS_HORIZONTAL_SCROLL)},
    {"scroll_right", TRIGGER_SCROLL + (2 * WL_POINTER_AXIS_HORIZONTAL_SCROLL) + 1},
    {"lid_open", TRIGGER_LID_OPEN},
    {"lid_close", TRIGGER_LID_CLOSE},
    {"tablet_mode_off", TRIGGER_TABLET_OFF},
    {"tablet_mode_on", TRIGGER_TABLET_ON},
};

#define MAX_FINGERS 5 /* a touchpad knows no more; less than two or three is no gesture */

static const struct {
	const char *before, *after; /* the number of fingers */
	unsigned min_fingers;
} gestures[SHALE_GESTURES] = {
    [SHALE_SWIPE_LEFT] = {"swipe:", ":left", 3}, [SHALE_SWIPE_RIGHT] = {"swipe:", ":right", 3},
    [SHALE_SWIPE_UP] = {"swipe:", ":up", 3},	 [SHALE_SWIPE_DOWN] = {"swipe:", ":down", 3},
    [SHALE_PINCH_IN] = {"pinch:", ":in", 2},	 [SHALE_PINCH_OUT] = {"pinch:", ":out", 2},
};

#define WHEEL_STEP 120
/* shortcut: a guess for a touchpad, in the units of a scroll. A setting if it does not fit a real
 * one. */
#define FINGER_STEP 40
#define MAX_STEPS 10 /* of one event: a client with a virtual pointer can send any distance */

xkb_keysym_t shale_trigger_from_name(const char *name) {
	for (size_t i = 0; i < sizeof(triggers) / sizeof(triggers[0]); i++) {
		if (strcmp(triggers[i].name, name) == 0) {
			return triggers[i].sym;
		}
	}
	return XKB_KEY_NoSymbol;
}

xkb_keysym_t shale_gesture_sym(enum shale_gesture gesture, unsigned fingers) {
	return TRIGGER_GESTURE + (fingers * SHALE_GESTURES) + gesture;
}

xkb_keysym_t shale_gesture_from_name(const char *name) {
	for (unsigned i = 0; i < SHALE_GESTURES; i++) {
		size_t len = strlen(gestures[i].before);
		if (strncmp(name, gestures[i].before, len) != 0 || name[len] == '\0' ||
		    strcmp(name + len + 1, gestures[i].after) != 0) {
			continue;
		}
		unsigned fingers = (unsigned)(name[len] - '0');
		if (fingers >= gestures[i].min_fingers && fingers <= MAX_FINGERS) {
			return shale_gesture_sym((enum shale_gesture)i, fingers);
		}
	}
	return XKB_KEY_NoSymbol;
}

bool shale_trigger_has_release(xkb_keysym_t sym) { return sym < TRIGGER_SCROLL; }

bool shale_trigger_is_other(xkb_keysym_t sym) { return sym >= TRIGGER_BUTTON; }

bool shale_trigger_is_switch(xkb_keysym_t sym) {
	return sym >= TRIGGER_LID_OPEN && sym <= TRIGGER_TABLET_ON;
}

static uint32_t modifiers_now(struct shale_server *server) {
	struct wlr_keyboard *keyboard = wlr_seat_get_keyboard(server->seat);
	if (keyboard == NULL) {
		return 0;
	}
	return wlr_keyboard_get_modifiers(keyboard);
}

/* Something else has the pointer: the lock, the overview, a drag or a moved window. */
static bool pointer_is_busy(struct shale_server *server) {
	return shale_input_is_modal(server) || server->seat->drag != NULL ||
	       server->cursor_mode != SHALE_CURSOR_PASSTHROUGH;
}

bool shale_trigger_button(struct shale_server *server,
			  const struct wlr_pointer_button_event *event) {
	if (event->button < BTN_LEFT || event->button > BTN_TASK) {
		return false;
	}
	uint32_t *taken = &server->triggers.buttons;
	uint32_t bit = 1U << (event->button - BTN_LEFT);
	xkb_keysym_t sym = TRIGGER_BUTTON + (event->button - BTN_LEFT);
	uint32_t modifiers = modifiers_now(server);
	bool wanted = !pointer_is_busy(server) && shale_bindings_want(server, modifiers, sym);
	bool replay = false;
	if (event->state == WL_POINTER_BUTTON_STATE_RELEASED) {
		bool was_taken = (*taken & bit) != 0;
		*taken &= ~bit;
		if (wanted) {
			shale_bindings_handle_key(server, modifiers, sym, true, &replay);
		} else if (was_taken) {
			shale_bindings_stop_repeat(server);
		}
		return was_taken; /* a release goes where its press went */
	}
	if (!wanted || shale_protocols_shortcuts_inhibited(server) ||
	    !shale_bindings_handle_key(server, modifiers, sym, false, &replay) || replay) {
		return false;
	}
	*taken |= bit;
	return true;
}

bool shale_trigger_axis(struct shale_server *server, const struct wlr_pointer_axis_event *event) {
	struct shale_trigger_scroll *scroll =
	    &server->triggers.scroll[event->orientation == WL_POINTER_AXIS_HORIZONTAL_SCROLL];
	bool fingers = event->source == WL_POINTER_AXIS_SOURCE_FINGER;
	bool was_taken = fingers && scroll->taken;
	/* The fingers stopped. The window hears it always: it can have the start of the movement.
	 */
	if (event->delta == 0) {
		*scroll = (struct shale_trigger_scroll){0};
		return false;
	}
	uint32_t modifiers = modifiers_now(server);
	xkb_keysym_t sym = TRIGGER_SCROLL + (2 * event->orientation) + (event->delta > 0);
	if (pointer_is_busy(server) || shale_protocols_shortcuts_inhibited(server) ||
	    !shale_bindings_want(server, modifiers, sym)) {
		return was_taken; /* no window gets the rest of a movement that a binding had */
	}
	double step = FINGER_STEP, moved = fabs(event->delta);
	if (event->delta_discrete != 0) {
		step = WHEEL_STEP;
		moved = fabs((double)event->delta_discrete);
	}
	if (scroll->sym != sym) {
		scroll->sum = 0;
	}
	scroll->sym = sym;
	scroll->taken = fingers;
	double sum = scroll->sum + moved;
	scroll->sum = fmod(sum, step);
	for (int i = 0; i < MAX_STEPS && sum >= step; i++) {
		bool replay;
		sum -= step;
		shale_bindings_handle_key(server, modifiers, sym, false, &replay);
		shale_bindings_stop_repeat(server); /* a scroll is not held */
	}
	return true;
}

struct switch_device {
	struct shale_server *server;
	bool lid, tablet_mode; /* what it told of: it can be both */
	struct wl_listener toggle, destroy;
};

static void switch_toggled(struct wl_listener *listener, void *data) {
	struct switch_device *device = wl_container_of(listener, device, toggle);
	const struct wlr_switch_toggle_event *event = data;
	bool on = event->switch_state == WLR_SWITCH_STATE_ON;
	if (event->switch_type == WLR_SWITCH_TYPE_LID) {
		device->lid = true;
		device->server->lid_closed = on;
		shale_bindings_run_alone(device->server, TRIGGER_LID_OPEN + on);
	} else if (event->switch_type == WLR_SWITCH_TYPE_TABLET_MODE) {
		device->tablet_mode = true;
		device->server->tablet_mode = on;
		shale_bindings_run_alone(device->server, TRIGGER_TABLET_OFF + on);
	}
	shale_events_changed(device->server, SHALE_EVENTS_SESSION);
}

static void switch_destroyed(struct wl_listener *listener, void *data) {
	(void)data;
	struct switch_device *device = wl_container_of(listener, device, destroy);
	struct shale_server *server = device->server;
	server->lid_closed = server->lid_closed && !device->lid;
	server->tablet_mode = server->tablet_mode && !device->tablet_mode;
	shale_events_changed(server, SHALE_EVENTS_SESSION);
	wl_list_remove(&device->toggle.link);
	wl_list_remove(&device->destroy.link);
	free(device);
}

void shale_trigger_new_switch(struct shale_server *server, struct wlr_input_device *input) {
	struct switch_device *device = shale_xcalloc(1, sizeof(*device));
	device->server = server;
	device->toggle.notify = switch_toggled;
	wl_signal_add(&wlr_switch_from_input_device(input)->events.toggle, &device->toggle);
	device->destroy.notify = switch_destroyed;
	wl_signal_add(&input->events.destroy, &device->destroy);
}
