// SPDX-License-Identifier: BSD-2-Clause
#include <stdio.h>
#include <stdlib.h>
#include <wlr/types/wlr_cursor.h>
#include <wlr/types/wlr_cursor_shape_v1.h>
#include <wlr/types/wlr_data_device.h>
#include <wlr/types/wlr_idle_notify_v1.h>
#include <wlr/types/wlr_input_device.h>
#include <wlr/types/wlr_keyboard.h>
#include <wlr/types/wlr_pointer.h>
#include <wlr/types/wlr_primary_selection.h>
#include <wlr/types/wlr_transient_seat_v1.h>
#include "shale.h"

struct transient_device {
	struct transient_seat *owner;
	struct wlr_input_device *device;
	struct wl_listener destroy, key, modifiers;
	struct wl_list link;
};
struct transient_seat {
	struct shale_transient_seats *owner;
	struct wlr_seat *seat;
	struct wlr_cursor *cursor;
	const char *cursor_name;    /* NULL: the cursor is a client surface, or hidden */
	struct shale_dpoint origin; /* of the surface with the pointer: a press keeps it */
	shale_id typing; /* the window that the lock or the Overview took the keys from */
	struct wl_list devices, link;
	struct wl_listener destroy, motion, absolute, button, axis, frame;
	struct wl_listener cursor_request, shape, selection, primary, focus;
};
struct shale_transient_seats {
	struct shale_server *server;
	struct wlr_transient_seat_manager_v1 *manager;
	struct wl_list seats;
	struct wl_listener create;
	uint32_t next_id;
};
static bool allowed(struct transient_seat *seat) {
	struct shale_server *s = seat->owner->server;
	return !shale_input_is_modal(s);
}
static void set_cursor(struct transient_seat *seat, const char *name) {
	seat->cursor_name = name;
	wlr_cursor_set_xcursor(seat->cursor, seat->owner->server->cursor_mgr, name);
}
static void hide_cursor(struct transient_seat *seat) {
	seat->cursor_name = NULL;
	wlr_cursor_unset_image(seat->cursor);
}
static struct shale_toplevel *toplevel(struct shale_server *s, struct wlr_surface *surface) {
	if (!surface) {
		return NULL;
	}
	struct wlr_surface *root = wlr_surface_get_root_surface(surface);
	struct shale_toplevel *top;
	wl_list_for_each(top, &s->capture_toplevels, capture_link) {
		if (shale_toplevel_surface(top) == root) {
			return top;
		}
	}
	return NULL;
}
bool shale_transient_seats_focuses(struct shale_server *s, struct shale_toplevel *top) {
	if (!s->transient_seats) {
		return false;
	}
	struct transient_seat *seat;
	wl_list_for_each(seat, &s->transient_seats->seats, link) {
		if (toplevel(s, seat->seat->keyboard_state.focused_surface) == top) {
			return true;
		}
	}
	return false;
}
static void focus_changed(struct wl_listener *listener, void *data) {
	struct transient_seat *seat = wl_container_of(listener, seat, focus);
	struct shale_server *s = seat->owner->server;
	struct wlr_seat_keyboard_focus_change_event *event = data;
	struct shale_toplevel *old = toplevel(s, event->old_surface),
			      *next = toplevel(s, event->new_surface);
	if (old) {
		shale_toplevel_set_activated(old, s->focused_toplevel == old ||
						      shale_transient_seats_focuses(s, old));
	}
	if (next) {
		shale_toplevel_set_activated(next, true);
	}
	shale_text_input_refresh(s);
}
static void activity(struct transient_seat *seat) {
	struct shale_server *s = seat->owner->server;
	shale_input_activity(s, seat->seat);
}
static void pointer_motion(struct transient_seat *seat, uint32_t time) {
	if (!allowed(seat)) {
		wlr_seat_pointer_clear_focus(seat->seat);
		return;
	}
	struct shale_server *s = seat->owner->server;
	shale_dnd_update(s);
	const struct wlr_seat_pointer_state *pointer = &seat->seat->pointer_state;
	if (pointer->button_count > 0 && pointer->focused_surface != NULL &&
	    !wlr_seat_pointer_has_grab(seat->seat)) {
		wlr_seat_pointer_notify_motion(seat->seat, time, seat->cursor->x - seat->origin.x,
					       seat->cursor->y - seat->origin.y);
		activity(seat);
		return;
	}
	double sx, sy;
	struct wlr_surface *surface = NULL;
	shale_subspace_toplevel_at_for_seat(s, seat->seat, seat->cursor->x, seat->cursor->y,
					    &surface, &sx, &sy);
	if (surface) {
		wlr_seat_pointer_notify_enter(seat->seat, surface, sx, sy);
		wlr_seat_pointer_notify_motion(seat->seat, time, sx, sy);
		seat->origin = (struct shale_dpoint){seat->cursor->x - sx, seat->cursor->y - sy};
	} else {
		wlr_seat_pointer_notify_clear_focus(seat->seat);
	}
	activity(seat);
}
static void motion(struct wl_listener *listener, void *data) {
	struct transient_seat *seat = wl_container_of(listener, seat, motion);
	struct wlr_pointer_motion_event *event = data;
	if (!allowed(seat)) {
		return;
	}
	shale_protocols_relative_motion_for_seat(seat->owner->server, seat->seat, event->time_msec,
						 event->delta_x, event->delta_y, event->unaccel_dx,
						 event->unaccel_dy);
	wlr_cursor_move(seat->cursor, &event->pointer->base, event->delta_x, event->delta_y);
	pointer_motion(seat, event->time_msec);
}
static void absolute(struct wl_listener *listener, void *data) {
	struct transient_seat *seat = wl_container_of(listener, seat, absolute);
	struct wlr_pointer_motion_absolute_event *event = data;
	if (!allowed(seat)) {
		return;
	}
	double x, y;
	wlr_cursor_absolute_to_layout_coords(seat->cursor, &event->pointer->base, event->x,
					     event->y, &x, &y);
	double dx = x - seat->cursor->x, dy = y - seat->cursor->y;
	const struct wlr_surface *surface = seat->seat->pointer_state.focused_surface;
	wlr_cursor_warp_absolute(seat->cursor, &event->pointer->base, event->x, event->y);
	pointer_motion(seat, event->time_msec);
	/* As for the pointer of the user: a jump to another window is no motion in one. */
	if ((dx != 0 || dy != 0) && seat->seat->pointer_state.focused_surface == surface) {
		shale_protocols_relative_motion_for_seat(seat->owner->server, seat->seat,
							 event->time_msec, dx, dy, dx, dy);
	}
}
static void type_into(struct transient_seat *seat, struct wlr_surface *surface) {
	struct wlr_keyboard *keyboard = wlr_seat_get_keyboard(seat->seat);
	struct wlr_keyboard_modifiers empty = {0};
	wlr_seat_keyboard_notify_enter(seat->seat, surface, keyboard ? keyboard->keycodes : NULL,
				       keyboard ? keyboard->num_keycodes : 0,
				       keyboard ? &keyboard->modifiers : &empty);
}
static void button(struct wl_listener *listener, void *data) {
	struct transient_seat *seat = wl_container_of(listener, seat, button);
	struct wlr_pointer_button_event *event = data;
	if (!allowed(seat)) {
		return;
	}
	pointer_motion(seat, event->time_msec);
	if (event->state == WL_POINTER_BUTTON_STATE_PRESSED && !seat->seat->drag) {
		struct wlr_surface *surface = seat->seat->pointer_state.focused_surface;
		if (surface) {
			type_into(seat, surface);
		}
	}
	wlr_seat_pointer_notify_button(seat->seat, event->time_msec, event->button, event->state);
	if (event->state == WL_POINTER_BUTTON_STATE_RELEASED &&
	    seat->seat->pointer_state.button_count == 0) {
		wlr_seat_pointer_notify_frame(seat->seat);
		pointer_motion(seat, event->time_msec); /* what is under the pointer gets it */
	}
	activity(seat);
}
static void axis(struct wl_listener *listener, void *data) {
	struct transient_seat *seat = wl_container_of(listener, seat, axis);
	struct wlr_pointer_axis_event *event = data;
	if (!allowed(seat)) {
		return;
	}
	wlr_seat_pointer_notify_axis(seat->seat, event->time_msec, event->orientation, event->delta,
				     event->delta_discrete, event->source,
				     event->relative_direction);
	activity(seat);
}
static void frame(struct wl_listener *listener, void *data) {
	(void)data;
	struct transient_seat *seat = wl_container_of(listener, seat, frame);
	if (allowed(seat)) {
		wlr_seat_pointer_notify_frame(seat->seat);
	}
}
static void cursor_requested(struct wl_listener *listener, void *data) {
	struct transient_seat *seat = wl_container_of(listener, seat, cursor_request);
	struct wlr_seat_pointer_request_set_cursor_event *event = data;
	if (allowed(seat) && event->seat_client == seat->seat->pointer_state.focused_client) {
		seat->cursor_name = NULL;
		wlr_cursor_set_surface(seat->cursor, event->surface, event->hotspot_x,
				       event->hotspot_y);
	}
}
static void shape_requested(struct wl_listener *listener, void *data) {
	struct transient_seat *seat = wl_container_of(listener, seat, shape);
	struct wlr_cursor_shape_manager_v1_request_set_shape_event *event = data;
	if (allowed(seat) &&
	    event->device_type == WLR_CURSOR_SHAPE_MANAGER_V1_DEVICE_TYPE_POINTER &&
	    event->seat_client == seat->seat->pointer_state.focused_client) {
		set_cursor(seat, wlr_cursor_shape_v1_name(event->shape));
	}
}
static void selection_requested(struct wl_listener *listener, void *data) {
	struct transient_seat *seat = wl_container_of(listener, seat, selection);
	struct wlr_seat_request_set_selection_event *event = data;
	if (allowed(seat) &&
	    shale_toplevel_drag_selection_allowed(seat->owner->server, event->source)) {
		wlr_seat_set_selection(seat->seat, event->source, event->serial);
	}
}
static void primary_requested(struct wl_listener *listener, void *data) {
	struct transient_seat *seat = wl_container_of(listener, seat, primary);
	struct wlr_seat_request_set_primary_selection_event *event = data;
	if (allowed(seat)) {
		wlr_seat_set_primary_selection(seat->seat, event->source, event->serial);
	}
}
static void capabilities(struct transient_seat *seat) {
	uint32_t caps = 0;
	struct wlr_keyboard *keyboard = NULL;
	struct transient_device *device;
	wl_list_for_each(device, &seat->devices, link) {
		if (device->device->type == WLR_INPUT_DEVICE_KEYBOARD) {
			caps |= WL_SEAT_CAPABILITY_KEYBOARD;
			if (!keyboard) {
				keyboard = wlr_keyboard_from_input_device(device->device);
			}
		} else if (device->device->type == WLR_INPUT_DEVICE_POINTER) {
			caps |= WL_SEAT_CAPABILITY_POINTER;
		}
	}
	wlr_seat_set_keyboard(seat->seat, keyboard);
	wlr_seat_set_capabilities(seat->seat, caps);
	if (!(caps & WL_SEAT_CAPABILITY_POINTER)) {
		wlr_seat_pointer_notify_clear_focus(seat->seat);
		hide_cursor(seat);
	}
}
static void remove_device(struct transient_device *device) {
	wl_list_remove(&device->destroy.link);
	if (device->device->type == WLR_INPUT_DEVICE_KEYBOARD) {
		wl_list_remove(&device->key.link);
		wl_list_remove(&device->modifiers.link);
	}
	wl_list_remove(&device->link);
	free(device);
}
static void device_destroyed(struct wl_listener *listener, void *data) {
	(void)data;
	struct transient_device *device = wl_container_of(listener, device, destroy);
	struct transient_seat *seat = device->owner;
	remove_device(device);
	capabilities(seat);
}
static void key(struct wl_listener *listener, void *data) {
	struct transient_device *device = wl_container_of(listener, device, key);
	struct transient_seat *seat = device->owner;
	struct wlr_keyboard_key_event *event = data;
	if (!allowed(seat)) {
		return;
	}
	wlr_seat_set_keyboard(seat->seat, wlr_keyboard_from_input_device(device->device));
	wlr_seat_keyboard_notify_key(seat->seat, event->time_msec, event->keycode, event->state);
	activity(seat);
}
static void modifiers(struct wl_listener *listener, void *data) {
	(void)data;
	struct transient_device *device = wl_container_of(listener, device, modifiers);
	struct transient_seat *seat = device->owner;
	if (!allowed(seat)) {
		return;
	}
	struct wlr_keyboard *keyboard = wlr_keyboard_from_input_device(device->device);
	wlr_seat_set_keyboard(seat->seat, keyboard);
	wlr_seat_keyboard_notify_modifiers(seat->seat, &keyboard->modifiers);
}
bool shale_transient_seats_add_device(struct shale_server *s, struct wlr_seat *target,
				      struct wlr_input_device *input, struct wlr_output *output) {
	if (!s->transient_seats) {
		return false;
	}
	struct transient_seat *seat;
	wl_list_for_each(seat, &s->transient_seats->seats, link) {
		if (seat->seat != target) {
			continue;
		}
		if (input->type != WLR_INPUT_DEVICE_KEYBOARD &&
		    input->type != WLR_INPUT_DEVICE_POINTER) {
			return false;
		}
		struct transient_device *device = shale_xcalloc(1, sizeof(*device));
		device->owner = seat;
		device->device = input;
		device->destroy.notify = device_destroyed;
		wl_signal_add(&input->events.destroy, &device->destroy);
		wl_list_insert(&seat->devices, &device->link);
		if (input->type == WLR_INPUT_DEVICE_KEYBOARD) {
			struct wlr_keyboard *keyboard = wlr_keyboard_from_input_device(input);
			device->key.notify = key;
			device->modifiers.notify = modifiers;
			wl_signal_add(&keyboard->events.key, &device->key);
			wl_signal_add(&keyboard->events.modifiers, &device->modifiers);
			wlr_keyboard_set_repeat_info(
			    keyboard, shale_config_get_int(s, "keyboard.repeat_rate", 25),
			    shale_config_get_int(s, "keyboard.repeat_delay_ms", 600));
		} else {
			wlr_cursor_attach_input_device(seat->cursor, input);
			if (output) {
				wlr_cursor_map_input_to_output(seat->cursor, input, output);
			}
			set_cursor(seat, "default");
		}
		capabilities(seat);
		return true;
	}
	return false;
}
void shale_transient_seats_reconfigure(struct shale_server *s) {
	if (!s->transient_seats) {
		return;
	}
	struct transient_seat *seat;
	wl_list_for_each(seat, &s->transient_seats->seats, link) {
		struct transient_device *device;
		wl_list_for_each(device, &seat->devices, link) {
			if (device->device->type == WLR_INPUT_DEVICE_KEYBOARD) {
				wlr_keyboard_set_repeat_info(
				    wlr_keyboard_from_input_device(device->device),
				    shale_config_get_int(s, "keyboard.repeat_rate", 25),
				    shale_config_get_int(s, "keyboard.repeat_delay_ms", 600));
			}
		}
	}
}
void shale_transient_seats_cursor_configure(struct shale_server *s) {
	if (!s->transient_seats) {
		return;
	}
	struct transient_seat *seat;
	wl_list_for_each(seat, &s->transient_seats->seats, link) {
		if (seat->cursor_name != NULL) {
			set_cursor(seat, seat->cursor_name);
		}
	}
}
void shale_transient_seats_cursor_reload(struct shale_server *s) {
	if (!s->transient_seats) {
		return;
	}
	struct transient_seat *seat;
	wl_list_for_each(seat, &s->transient_seats->seats, link) {
		wlr_cursor_attach_output_layout(seat->cursor, s->output_layout);
	}
}
bool shale_transient_seats_update(struct shale_server *s) {
	if (!s->transient_seats) {
		return false;
	}
	bool changed = false;
	struct transient_seat *seat;
	wl_list_for_each(seat, &s->transient_seats->seats, link) {
		struct wlr_surface *focus = seat->seat->keyboard_state.focused_surface;
		struct shale_toplevel *top = toplevel(s, focus);
		if (!allowed(seat) ||
		    (focus && (!focus->mapped ||
			       (top && top->scene_tree && !top->scene_tree->node.enabled)))) {
			changed |=
			    focus || seat->seat->pointer_state.focused_surface || seat->cursor_name;
			wlr_seat_pointer_notify_clear_focus(seat->seat);
			wlr_seat_keyboard_clear_focus(seat->seat);
			hide_cursor(seat);
			if (!allowed(seat) && top) {
				seat->typing = top->id;
			}
		} else if (seat->typing != 0) {
			top = focus ? NULL : shale_placement_window(s, seat->typing);
			seat->typing = 0;
			if (top && top->scene_tree && top->scene_tree->node.enabled) {
				type_into(seat, shale_toplevel_surface(top));
				changed = true;
			}
		}
	}
	return changed;
}
static void seat_destroyed(struct wl_listener *listener, void *data) {
	(void)data;
	struct transient_seat *seat = wl_container_of(listener, seat, destroy);
	struct shale_server *s = seat->owner->server;
	/* Cancel DND before removing listeners or destroying the cursor. */
	shale_dnd_detach_seat(s, seat->seat);
	struct transient_device *device, *tmp;
	wl_list_for_each_safe(device, tmp, &seat->devices, link) {
		remove_device(device);
	}
	wl_list_remove(&seat->motion.link);
	wl_list_remove(&seat->absolute.link);
	wl_list_remove(&seat->button.link);
	wl_list_remove(&seat->axis.link);
	wl_list_remove(&seat->frame.link);
	wl_list_remove(&seat->cursor_request.link);
	wl_list_remove(&seat->selection.link);
	wl_list_remove(&seat->primary.link);
	wl_list_remove(&seat->focus.link);
	wl_list_remove(&seat->destroy.link);
	if (s->cursor_shape_manager) {
		wl_list_remove(&seat->shape.link);
	}
	wl_list_remove(&seat->link);
	wlr_cursor_destroy(seat->cursor);
	free(seat);
	shale_text_input_refresh(s);
}
static void create(struct wl_listener *listener, void *data) {
	struct shale_transient_seats *owner = wl_container_of(listener, owner, create);
	struct shale_server *s = owner->server;
	struct wlr_transient_seat_v1 *request = data;
	if (s->session_locked || !s->output_layout || wl_list_length(&owner->seats) >= 16) {
		wlr_transient_seat_v1_deny(request);
		return;
	}
	struct transient_seat *seat = shale_xcalloc(1, sizeof(*seat));
	seat->owner = owner;
	wl_list_init(&seat->devices);
	char name[64];
	snprintf(name, sizeof(name), "transient-%u", ++owner->next_id);
	seat->seat = wlr_seat_create(s->wl_display, name);
	seat->cursor = wlr_cursor_create();
	if (!seat->seat || !seat->cursor) {
		if (seat->seat) {
			wlr_seat_destroy(seat->seat);
		}
		if (seat->cursor) {
			wlr_cursor_destroy(seat->cursor);
		}
		free(seat);
		wlr_transient_seat_v1_deny(request);
		return;
	}
	wlr_cursor_attach_output_layout(seat->cursor, s->output_layout);
#define LISTEN(signal, field, callback)                                                            \
	do {                                                                                       \
		seat->field.notify = callback;                                                     \
		wl_signal_add(signal, &seat->field);                                               \
	} while (0)
	LISTEN(&seat->seat->events.destroy, destroy, seat_destroyed);
	LISTEN(&seat->cursor->events.motion, motion, motion);
	LISTEN(&seat->cursor->events.motion_absolute, absolute, absolute);
	LISTEN(&seat->cursor->events.button, button, button);
	LISTEN(&seat->cursor->events.axis, axis, axis);
	LISTEN(&seat->cursor->events.frame, frame, frame);
	LISTEN(&seat->seat->events.request_set_cursor, cursor_request, cursor_requested);
	LISTEN(&seat->seat->events.request_set_selection, selection, selection_requested);
	LISTEN(&seat->seat->events.request_set_primary_selection, primary, primary_requested);
	LISTEN(&seat->seat->keyboard_state.events.focus_change, focus, focus_changed);
	if (s->cursor_shape_manager) {
		LISTEN(&s->cursor_shape_manager->events.request_set_shape, shape, shape_requested);
	}
#undef LISTEN
	wl_list_insert(&owner->seats, &seat->link);
	shale_dnd_attach_seat(s, seat->seat, seat->cursor);
	wlr_transient_seat_v1_ready(request, seat->seat);
}
bool shale_transient_seats_init(struct shale_server *s) {
	struct shale_transient_seats *owner = shale_xcalloc(1, sizeof(*owner));
	owner->server = s;
	wl_list_init(&owner->seats);
	owner->manager = wlr_transient_seat_manager_v1_create(s->wl_display);
	if (!owner->manager) {
		free(owner);
		return false;
	}
	s->transient_seats = owner;
	owner->create.notify = create;
	wl_signal_add(&owner->manager->events.create_seat, &owner->create);
	return true;
}
void shale_transient_seats_finish(struct shale_server *s) {
	struct shale_transient_seats *owner = s->transient_seats;
	if (!owner) {
		return;
	}
	struct transient_seat *seat, *tmp;
	wl_list_for_each_safe(seat, tmp, &owner->seats, link) {
		wlr_seat_destroy(seat->seat);
	}
	wl_list_remove(&owner->create.link);
	free(owner);
	s->transient_seats = NULL;
}
