// SPDX-License-Identifier: BSD-2-Clause
#include <linux/input-event-codes.h>
#include <stdlib.h>
#include <wlr/types/wlr_cursor.h>
#include <wlr/types/wlr_data_device.h>
#include <wlr/types/wlr_layer_shell_v1.h>
#include <wlr/types/wlr_xdg_shell.h>
#include "shale.h"

struct shale_dnd {
	struct shale_server *server;
	struct wlr_seat *seat;
	struct wlr_cursor *cursor;
	struct shale_dnd *next;
	bool hit_enabled;
	struct wlr_drag *drag;
	struct wlr_scene_tree *icon;
	struct wl_listener request, destroy, icon_destroy, started, touch_grab;
	double x, y;
	struct shale_private_mark private_mark;
};
static struct shale_dnd *for_seat(struct shale_server *s, struct wlr_seat *seat) {
	for (struct shale_dnd *d = s->dnd_seats; d; d = d->next) {
		if (d->seat == seat) {
			return d;
		}
	}
	return NULL;
}
struct wlr_scene_node *shale_dnd_scene_at_for_seat(struct shale_server *s, struct wlr_seat *seat,
						   double lx, double ly, double *sx, double *sy) {
	struct wlr_scene_tree *window = shale_toplevel_drag_tree(s, seat);
	bool window_enabled = window && window->node.enabled;
	/* Exclude drag visuals from hit testing, then restore their state. */
	if (window) {
		window->node.enabled = false;
	}
	for (struct shale_dnd *d = s->dnd_seats; d; d = d->next) {
		d->hit_enabled = d->icon && d->icon->node.enabled;
		if (d->icon) {
			d->icon->node.enabled = false;
		}
	}
	struct wlr_scene_node *node = wlr_scene_node_at(&s->scene->tree.node, lx, ly, sx, sy);
	for (struct shale_dnd *d = s->dnd_seats; d; d = d->next) {
		if (d->icon) {
			d->icon->node.enabled = d->hit_enabled;
		}
	}
	if (window) {
		window->node.enabled = window_enabled;
	}
	return node;
}
void shale_dnd_position_for_seat(struct shale_server *s, struct wlr_seat *seat, double *x,
				 double *y) {
	struct shale_dnd *d = for_seat(s, seat);
	if (d && d->drag && d->drag->grab_type == WLR_DRAG_GRAB_KEYBOARD_TOUCH) {
		*x = d->x;
		*y = d->y;
	} else if (d && d->cursor) {
		*x = d->cursor->x;
		*y = d->cursor->y;
	} else {
		*x = *y = 0;
	}
}
void shale_drag_cancel(struct wlr_drag *drag) {
	if (!drag) {
		return;
	}
	if (drag->source) {
		wlr_data_source_destroy(drag->source);
	} else {
		drag->keyboard_grab.interface->cancel(&drag->keyboard_grab);
	}
}
void shale_dnd_cancel(struct shale_server *s) {
	for (struct shale_dnd *d = s->dnd_seats; d; d = d->next) {
		shale_drag_cancel(d->drag);
	}
}
void shale_dnd_update(struct shale_server *s) {
	if (shale_input_is_modal(s)) {
		shale_dnd_cancel(s);
		return;
	}
	shale_toplevel_drag_update(s);
	for (struct shale_dnd *d = s->dnd_seats; d; d = d->next) {
		double x, y;
		shale_dnd_position_for_seat(s, d->seat, &x, &y);
		if (d->icon) {
			wlr_scene_node_set_position(&d->icon->node, (int)x, (int)y);
		}
	}
}
bool shale_dnd_touch_motion(struct shale_server *s, uint32_t time, struct shale_dpoint pos,
			    int32_t id) {
	double lx = pos.x, ly = pos.y;
	if (!s->dnd || !s->dnd->drag) {
		return false;
	}
	struct wlr_drag *drag = s->dnd->drag;
	double sx = 0, sy = 0;
	struct wlr_surface *surface = NULL;
	shale_subspace_toplevel_at(s, lx, ly, &surface, &sx, &sy);
	if (drag->grab_type == WLR_DRAG_GRAB_KEYBOARD_TOUCH && drag->grab_touch_id == id) {
		s->dnd->x = lx;
		s->dnd->y = ly;
		if (surface) {
			wlr_seat_touch_point_focus(s->seat, surface, time, id, sx, sy);
		} else {
			wlr_seat_touch_point_clear_focus(s->seat, time, id);
		}
		wlr_seat_touch_notify_motion(s->seat, time, id, sx, sy);
	} else if (drag->grab_type == WLR_DRAG_GRAB_KEYBOARD_POINTER) {
		wlr_cursor_warp_closest(s->cursor, NULL, lx, ly);
		if (surface) {
			wlr_seat_pointer_notify_enter(s->seat, surface, sx, sy);
		} else {
			wlr_seat_pointer_notify_clear_focus(s->seat);
		}
		wlr_seat_pointer_notify_motion(s->seat, time, sx, sy);
	} else {
		return false;
	}
	shale_dnd_update(s);
	return true;
}
static void icon_destroyed(struct wl_listener *listener, void *data) {
	(void)data;
	struct shale_dnd *dnd = wl_container_of(listener, dnd, icon_destroy);
	wl_list_remove(&dnd->icon_destroy.link);
	dnd->icon = NULL;
}
/* The seat ignores each focus change in a drag: give the keyboard to the window with the focus. */
static void restore_keyboard(struct shale_server *s) {
	struct wlr_surface *kept = s->seat->keyboard_state.focused_surface;
	struct shale_toplevel *top = s->focused_toplevel;
	if (top != NULL) {
		if (kept == NULL ||
		    wlr_surface_get_root_surface(kept) != shale_toplevel_surface(top)) {
			shale_focus_toplevel(top, shale_toplevel_surface(top));
		}
	} else if (kept != NULL && wlr_layer_surface_v1_try_from_wlr_surface(kept) == NULL) {
		shale_focus_give(s);
	}
}
/* A drag took the grabs of an open menu, and wlroots does not give them back: the menu would get no
 * keys, and no click elsewhere would close it. */
static void restore_menu(struct shale_server *s, struct wlr_seat *seat) {
	struct wlr_xdg_popup_grab *menu;
	wl_list_for_each(menu, &s->xdg_shell->popup_grabs, link) {
		if (menu->seat == seat && !wl_list_empty(&menu->popups)) {
			wlr_seat_pointer_start_grab(seat, &menu->pointer_grab);
			wlr_seat_keyboard_start_grab(seat, &menu->keyboard_grab);
			wlr_seat_touch_start_grab(seat, &menu->touch_grab);
		}
	}
}
static void destroyed(struct wl_listener *listener, void *data) {
	(void)data;
	struct shale_dnd *dnd = wl_container_of(listener, dnd, destroy);
	wl_list_remove(&dnd->destroy.link);
	dnd->drag = NULL;
	if (dnd->icon) {
		wlr_scene_node_destroy(&dnd->icon->node);
	}
	restore_menu(dnd->server, dnd->seat);
	if (dnd->seat == dnd->server->seat) {
		restore_keyboard(dnd->server);
		shale_pointer_schedule_lookup(
		    dnd->server); /* the drag took the pointer from all windows */
	}
}
static void requested(struct wl_listener *listener, void *data) {
	struct shale_dnd *dnd = wl_container_of(listener, dnd, request);
	struct shale_server *s = dnd->server;
	struct wlr_seat_request_start_drag_event *event = data;
	struct wlr_touch_point *point = NULL;
	bool allowed = !shale_input_is_modal(s) && s->cursor_mode == SHALE_CURSOR_PASSTHROUGH;
	bool pointer = allowed && wlr_seat_validate_pointer_grab_serial(dnd->seat, event->origin,
									event->serial);
	/* The finger of the serial can be up when the request comes, and a later one down. */
	bool touch =
	    !pointer && allowed &&
	    wlr_seat_validate_touch_grab_serial(dnd->seat, event->origin, event->serial, &point) &&
	    point->touch_id == (int32_t)dnd->seat->touch_state.grab_id;
	/* wlroots has no drag by pen: the pen goes on as the pointer. */
	bool pen = !pointer && !touch && allowed && dnd->seat == s->seat &&
		   !shale_input_press_held(s) &&
		   shale_tablet_claim_press(s, event->origin, event->serial);
	if (!pointer && !touch && !pen) {
		if (event->drag->source) {
			wlr_data_source_destroy(event->drag->source);
		} else {
			event->drag->keyboard_grab.interface->cancel(&event->drag->keyboard_grab);
		}
		return;
	}
	if (dnd->seat == s->seat) {
		shale_constraints_release(s);
		shale_gestures_cancel(s);
	}
	shale_drag_cancel(dnd->drag);
	dnd->drag = event->drag;
	dnd->destroy.notify = destroyed;
	wl_signal_add(&dnd->drag->events.destroy, &dnd->destroy);
	if (dnd->drag->icon && s->scene) {
		dnd->icon =
		    wlr_scene_drag_icon_create(shale_fx_layer(s, SHALE_FX_UI), dnd->drag->icon);
		if (dnd->icon) {
			dnd->icon_destroy.notify = icon_destroyed;
			wl_signal_add(&dnd->icon->node.events.destroy, &dnd->icon_destroy);
			shale_private_mark(&dnd->private_mark, &dnd->icon->node,
					   shale_private_surface(s, event->origin));
		}
	}
	if (pointer || pen) {
		wlr_seat_start_pointer_drag(dnd->seat, dnd->drag, event->serial);
		if (pen) {
			/* Only the drag gets this press: its release is the pen that goes up. */
			wlr_seat_pointer_notify_button(dnd->seat, shale_now_msec(), BTN_LEFT,
						       WL_POINTER_BUTTON_STATE_PRESSED);
		}
	} else {
		struct shale_dpoint at = shale_touch_place(s, point->touch_id);
		dnd->x = at.x;
		dnd->y = at.y;
		wlr_seat_start_touch_drag(dnd->seat, dnd->drag, event->serial, point);
	}
	shale_dnd_update(s);
}
static void started(struct wl_listener *listener, void *data) {
	struct shale_dnd *d = wl_container_of(listener, d, started);
	shale_toplevel_drag_started(d->server, data);
}
/* A menu takes the grabs of the seat, touch as the last one. A drag then never gets its release, so
 * it ends here, and the menu with it. */
static void touch_grab_begin(struct wl_listener *listener, void *data) {
	struct shale_dnd *d = wl_container_of(listener, d, touch_grab);
	if (d->seat->drag != NULL && data != &d->seat->drag->touch_grab) {
		shale_drag_cancel(d->seat->drag);
	}
}
bool shale_dnd_attach_seat(struct shale_server *s, struct wlr_seat *seat,
			   struct wlr_cursor *cursor) {
	struct shale_dnd *d = shale_xcalloc(1, sizeof(*d));
	d->server = s;
	d->seat = seat;
	d->cursor = cursor;
	d->request.notify = requested;
	d->started.notify = started;
	d->touch_grab.notify = touch_grab_begin;
	wl_signal_add(&seat->events.request_start_drag, &d->request);
	wl_signal_add(&seat->events.start_drag, &d->started);
	wl_signal_add(&seat->events.touch_grab_begin, &d->touch_grab);
	d->next = s->dnd_seats;
	s->dnd_seats = d;
	if (seat == s->seat) {
		s->dnd = d;
	}
	return true;
}
void shale_dnd_detach_seat(struct shale_server *s, struct wlr_seat *seat) {
	struct shale_dnd **link = &s->dnd_seats;
	while (*link && (*link)->seat != seat) {
		link = &(*link)->next;
	}
	if (!*link) {
		return;
	}
	struct shale_dnd *d = *link;
	/* Cancel while callbacks can still access this record. */
	shale_drag_cancel(d->drag);
	*link = d->next;
	wl_list_remove(&d->request.link);
	wl_list_remove(&d->started.link);
	wl_list_remove(&d->touch_grab.link);
	if (s->dnd == d) {
		s->dnd = NULL;
	}
	free(d);
}
bool shale_dnd_init(struct shale_server *s) { return shale_dnd_attach_seat(s, s->seat, s->cursor); }
void shale_dnd_finish(struct shale_server *s) {
	while (s->dnd_seats) {
		shale_dnd_detach_seat(s, s->dnd_seats->seat);
	}
}
