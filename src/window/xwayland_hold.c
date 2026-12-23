// SPDX-License-Identifier: BSD-2-Clause
#include <wlr/xwayland.h>
#include <xcb/xproto.h>

#include "shale.h"

/* X takes the moves and the order of the windows from the socket of the xwm, and the clicks from
 * the Wayland socket. A press that overtakes a move finds two windows at one place, or the wrong
 * one on top. So it waits in shale until X has done the last move, and what follows for the same
 * client queues behind it. X may hang: all of it goes out at once when the pointer or the keyboard
 * leaves the client, and after HOLD_LIMIT_MS. */
#define HOLD_LIMIT_MS 2000

struct held_event {
	enum { HELD_MOTION, HELD_BUTTON, HELD_AXIS, HELD_FRAME, HELD_KEY, HELD_MODIFIERS } type;
	uint32_t time;
	uint32_t code, state; /* a button or a key */
	double x, y;	      /* a motion */
	struct wlr_pointer_axis_event axis;
	struct wlr_keyboard_modifiers modifiers;
};

static void send_held(struct wlr_seat *seat, const struct held_event *held) {
	switch (held->type) {
	case HELD_MOTION:
		wlr_seat_pointer_send_motion(seat, held->time, held->x, held->y);
		break;
	case HELD_BUTTON:
		wlr_seat_pointer_send_button(seat, held->time, held->code, held->state);
		break;
	case HELD_AXIS:
		wlr_seat_pointer_send_axis(seat, held->time, held->axis.orientation,
					   held->axis.delta, held->axis.delta_discrete,
					   held->axis.source, held->axis.relative_direction);
		break;
	case HELD_FRAME:
		wlr_seat_pointer_send_frame(seat);
		break;
	case HELD_KEY:
		wlr_seat_keyboard_send_key(seat, held->time, held->code, held->state);
		break;
	case HELD_MODIFIERS:
		wlr_seat_keyboard_send_modifiers(seat, &held->modifiers);
		break;
	}
}

static void hold_event(struct shale_server *server, struct held_event event) {
	struct wl_array *events = &server->x11_hold.events;
	struct held_event *slot =
	    events->size < 4096 * sizeof(*slot) ? wl_array_add(events, sizeof(*slot)) : NULL;
	if (slot != NULL) {
		*slot = event;
	} else {
		shale_xwayland_end_hold(server);
		send_held(server->seat, &event);
	}
}

static void hold_pointer_enter(struct wlr_seat_pointer_grab *grab, struct wlr_surface *surface,
			       double sx, double sy) {
	if (surface != grab->seat->pointer_state.focused_surface) {
		shale_xwayland_end_hold(grab->data);
	}
	wlr_seat_pointer_enter(grab->seat, surface, sx, sy);
}

static void hold_pointer_clear_focus(struct wlr_seat_pointer_grab *grab) {
	shale_xwayland_end_hold(grab->data);
	wlr_seat_pointer_clear_focus(grab->seat);
}

static void hold_pointer_motion(struct wlr_seat_pointer_grab *grab, uint32_t time, double sx,
				double sy) {
	wlr_seat_pointer_warp(grab->seat, sx, sy); /* the next motion of a drag starts there */
	hold_event(grab->data,
		   (struct held_event){.type = HELD_MOTION, .time = time, .x = sx, .y = sy});
}

static uint32_t hold_pointer_button(struct wlr_seat_pointer_grab *grab, uint32_t time,
				    uint32_t button, enum wl_pointer_button_state state) {
	hold_event(
	    grab->data,
	    (struct held_event){.type = HELD_BUTTON, .time = time, .code = button, .state = state});
	return 0;
}

static void hold_pointer_axis(struct wlr_seat_pointer_grab *grab, uint32_t time,
			      enum wl_pointer_axis orientation, double value, int32_t discrete,
			      enum wl_pointer_axis_source source,
			      enum wl_pointer_axis_relative_direction direction) {
	hold_event(grab->data, (struct held_event){.type = HELD_AXIS,
						   .time = time,
						   .axis = {.orientation = orientation,
							    .delta = value,
							    .delta_discrete = discrete,
							    .source = source,
							    .relative_direction = direction}});
}

static void hold_pointer_frame(struct wlr_seat_pointer_grab *grab) {
	hold_event(grab->data, (struct held_event){.type = HELD_FRAME});
}

static const struct wlr_pointer_grab_interface hold_pointer = {
    .enter = hold_pointer_enter,
    .clear_focus = hold_pointer_clear_focus,
    .motion = hold_pointer_motion,
    .button = hold_pointer_button,
    .axis = hold_pointer_axis,
    .frame = hold_pointer_frame,
};

static void hold_keyboard_enter(struct wlr_seat_keyboard_grab *grab, struct wlr_surface *surface,
				const uint32_t keys[], size_t count,
				const struct wlr_keyboard_modifiers *modifiers) {
	if (surface != grab->seat->keyboard_state.focused_surface) {
		shale_xwayland_end_hold(grab->data);
	}
	wlr_seat_keyboard_enter(grab->seat, surface, keys, count, modifiers);
}

static void hold_keyboard_clear_focus(struct wlr_seat_keyboard_grab *grab) {
	shale_xwayland_end_hold(grab->data);
	wlr_seat_keyboard_clear_focus(grab->seat);
}

static void hold_keyboard_key(struct wlr_seat_keyboard_grab *grab, uint32_t time, uint32_t key,
			      uint32_t state) {
	hold_event(grab->data, (struct held_event){
				   .type = HELD_KEY, .time = time, .code = key, .state = state});
}

static void hold_keyboard_modifiers(struct wlr_seat_keyboard_grab *grab,
				    const struct wlr_keyboard_modifiers *modifiers) {
	hold_event(grab->data,
		   (struct held_event){.type = HELD_MODIFIERS,
				       .modifiers = modifiers != NULL
							? *modifiers
							: (struct wlr_keyboard_modifiers){0}});
}

static const struct wlr_keyboard_grab_interface hold_keyboard = {
    .enter = hold_keyboard_enter,
    .clear_focus = hold_keyboard_clear_focus,
    .key = hold_keyboard_key,
    .modifiers = hold_keyboard_modifiers,
};

static int hold_limit(void *data) {
	shale_xwayland_end_hold(data);
	return 0;
}

/* Before a press goes to the surface under the pointer. */
void shale_xwayland_hold_press(struct shale_server *server) {
	struct wlr_seat *seat = server->seat;
	struct shale_x11_hold *hold = &server->x11_hold;
	struct wlr_surface *surface = seat->pointer_state.focused_surface;
	xcb_connection_t *connection =
	    server->xwayland != NULL ? wlr_xwayland_get_xwm_connection(server->xwayland) : NULL;
	if (connection == NULL || surface == NULL || wlr_seat_pointer_has_grab(seat) ||
	    wlr_xwayland_surface_try_from_wlr_surface(surface) == NULL) {
		return;
	}
	shale_xwayland_end_hold(server); /* a session lock took its grab */
	if (server->xwayland_restack_idle != NULL) {
		wl_event_source_remove(server->xwayland_restack_idle);
		shale_xwayland_restack_now(server);
	}
	if (!shale_xwayland_behind(server) || (server->wake_sent < server->x11_change &&
					       !shale_xwayland_send_wake(server, connection))) {
		return;
	}
	struct wl_event_source *limit = wl_event_loop_add_timer(
	    wl_display_get_event_loop(server->wl_display), hold_limit, server);
	if (limit == NULL) {
		return;
	}
	wl_event_source_timer_update(limit, HOLD_LIMIT_MS);
	*hold = (struct shale_x11_hold){
	    .limit = limit,
	    .surface = surface,
	    .x = seat->pointer_state.sx,
	    .y = seat->pointer_state.sy,
	    .wake = server->x11_change,
	    .pointer = {.interface = &hold_pointer, .data = server},
	    .keyboard = {.interface = &hold_keyboard, .data = server},
	};
	wl_array_init(&hold->events);
	wlr_seat_pointer_start_grab(seat, &hold->pointer);
	if (!wlr_seat_keyboard_has_grab(seat) &&
	    seat->keyboard_state.focused_client == seat->pointer_state.focused_client) {
		wlr_seat_keyboard_start_grab(seat, &hold->keyboard);
	}
}

/* Sends what waits, or drops it when its window is gone: wlroots has cleared the focus then. */
void shale_xwayland_end_hold(struct shale_server *server) {
	struct wlr_seat *seat = server->seat;
	struct shale_x11_hold hold = server->x11_hold;
	if (hold.wake == 0) {
		return;
	}
	server->x11_hold.wake = 0;
	wl_event_source_remove(hold.limit);
	if (seat->pointer_state.grab == &server->x11_hold.pointer) {
		wlr_seat_pointer_end_grab(seat);
	}
	if (seat->keyboard_state.grab == &server->x11_hold.keyboard) {
		wlr_seat_keyboard_end_grab(seat);
	}
	if (seat->pointer_state.focused_surface == hold.surface && hold.surface->mapped) {
		shale_pointer_send_point(server, hold.x, hold.y);
		struct held_event *held;
		bool keyboard =
		    seat->keyboard_state.focused_client == seat->pointer_state.focused_client;
		wl_array_for_each(held, &hold.events) {
			if (keyboard || (held->type != HELD_KEY && held->type != HELD_MODIFIERS)) {
				send_held(seat, held);
			}
		}
	}
	wl_array_release(&hold.events);
}
