// SPDX-License-Identifier: BSD-2-Clause
#include <linux/input-event-codes.h>
#include <string.h>
#include <wayland-server-core.h>
#include <wlr/types/wlr_compositor.h>
#include <wlr/types/wlr_cursor.h>
#include <wlr/types/wlr_data_device.h>
#include <wlr/types/wlr_idle_notify_v1.h>
#include <wlr/types/wlr_input_device.h>
#include <wlr/types/wlr_output.h>
#include <wlr/types/wlr_output_layout.h>
#include <wlr/types/wlr_seat.h>
#include <wlr/types/wlr_touch.h>
#include <wlr/util/box.h>
#include <wlr/xwayland.h>

#include "input_devices.h"

/* One contact from touch-down through touch-up/cancel. Its initial surface
 * remains the target while the finger moves. */
struct shale_touch_point {
	struct wl_list link; /* server->touch_points */
	struct shale_server *server;
	int32_t touch_id;
	struct wlr_surface *surface; /* NULL when contact began off-surface */
	double origin_lx, origin_ly; /* surface origin in layout coordinates */
	double down_lx, down_ly;     /* initial layout coordinates */
	double last_lx, last_ly;     /* latest layout coordinates */
	enum shale_touch_contact_mode mode;
	struct wl_listener surface_destroy;
};

/* Layout-pixel displacement a still-pending single-finger contact must cross
 * before it's treated as a drag instead of a tap. Keeps small finger jitter
 * during a tap from being delivered as an accidental drag. */
#define SHALE_TOUCH_DRAG_THRESHOLD_PX 8.0

static struct wlr_seat_client *seat_client_for_surface(struct shale_server *server,
						       struct wlr_surface *surface) {
	struct wl_client *client = wl_resource_get_client(surface->resource);
	return wlr_seat_client_for_wl_client(server->seat, client);
}

/* A client that bound wl_touch handles touch itself, toolkit pointer
 * emulation included, exactly like an XI2 client selecting touch events. */
static bool client_wants_touch(struct shale_server *server, struct wlr_surface *surface) {
	struct wlr_seat_client *client = seat_client_for_surface(server, surface);
	return client != NULL && !wl_list_empty(&client->touches);
}

static bool other_contact_active(struct shale_server *server, struct shale_touch_point *self) {
	struct shale_touch_point *point;
	wl_list_for_each(point, &server->touch_points, link) {
		if (point != self && point->mode != SHALE_TOUCH_CONTACT_IGNORED) {
			return true;
		}
	}
	return false;
}

static bool emulating_contact_active(struct shale_server *server, struct shale_touch_point *self) {
	struct shale_touch_point *point;
	wl_list_for_each(point, &server->touch_points, link) {
		if (point != self && (point->mode == SHALE_TOUCH_CONTACT_PENDING ||
				      point->mode == SHALE_TOUCH_CONTACT_DRAGGING ||
				      point->mode == SHALE_TOUCH_CONTACT_OVERVIEW)) {
			return true;
		}
	}
	return false;
}

static struct shale_touch_point *touch_point_find(struct shale_server *server, int32_t touch_id) {
	struct shale_touch_point *point;
	wl_list_for_each(point, &server->touch_points, link) {
		if (point->touch_id == touch_id) {
			return point;
		}
	}
	return NULL;
}

struct shale_dpoint shale_touch_place(struct shale_server *server, int32_t touch_id) {
	const struct shale_touch_point *point = touch_point_find(server, touch_id);
	return point != NULL ? (struct shale_dpoint){point->last_lx, point->last_ly}
			     : (struct shale_dpoint){0};
}

/* A drag holds the pointer button, so each end of the contact releases it. */
static void touch_point_destroy(struct shale_touch_point *point) {
	struct shale_server *server = point->server;
	wl_list_remove(&point->link);
	if (point->mode == SHALE_TOUCH_CONTACT_DRAGGING) {
		wlr_seat_pointer_notify_button(server->seat, shale_now_msec(), BTN_LEFT,
					       WL_POINTER_BUTTON_STATE_RELEASED);
		wlr_seat_pointer_notify_frame(server->seat);
		shale_pointer_enter(server, NULL, 0, 0);
		shale_input_press_ended(server);
	}
	wl_list_remove(&point->surface_destroy.link);
	free(point);
}

static void touch_point_handle_surface_destroy(struct wl_listener *listener, void *data) {
	(void)data;
	struct shale_touch_point *point = wl_container_of(listener, point, surface_destroy);
	if (point->mode == SHALE_TOUCH_CONTACT_REAL) {
		/* The seat keeps the contact, and a drag that it holds, until the finger goes up.
		 */
		wl_list_remove(&point->surface_destroy.link);
		wl_list_init(&point->surface_destroy.link);
		point->surface = NULL;
		return;
	}
	touch_point_destroy(point);
}

bool shale_touch_press_held(struct shale_server *server) {
	struct shale_touch_point *point;
	wl_list_for_each(point, &server->touch_points, link) {
		if (point->mode == SHALE_TOUCH_CONTACT_DRAGGING) {
			return true;
		}
	}
	return false;
}

/* The client loses all its contacts. wlroots does not end the drag that one of them holds. */
static void cancel_client(struct shale_server *server, struct wlr_seat_client *client) {
	struct wlr_drag *drag = server->seat->drag;
	if (drag != NULL && drag->grab_type == WLR_DRAG_GRAB_KEYBOARD_TOUCH) {
		struct wlr_touch_point *finger =
		    wlr_seat_touch_get_point(server->seat, drag->grab_touch_id);
		if (finger != NULL && finger->client == client) {
			shale_drag_cancel(drag);
		}
	}
	wlr_seat_touch_notify_cancel(server->seat, client);
}

/* The seat has no contact for a finger that came in a drag, and no surface when the window closed.
 */
static void cancel_contact(struct shale_touch_point *point) {
	struct wlr_touch_point *contact =
	    wlr_seat_touch_get_point(point->server->seat, point->touch_id);
	struct wlr_seat_client *client =
	    point->surface != NULL ? seat_client_for_surface(point->server, point->surface)
	    : contact != NULL	   ? contact->client
				   : NULL;
	if (client != NULL) {
		cancel_client(point->server, client);
	}
}

bool shale_touch_claim_press(struct shale_server *server, struct wlr_surface *surface,
			     uint32_t serial) {
	struct wlr_touch_point *contact;
	if (!wlr_seat_validate_touch_grab_serial(server->seat, surface, serial, &contact)) {
		return false;
	}
	struct shale_touch_point *point = touch_point_find(server, contact->touch_id);
	if (point == NULL) {
		return false;
	}
	cancel_client(server, contact->client);
	wlr_seat_pointer_notify_clear_focus(server->seat);
	wlr_cursor_warp_closest(server->cursor, NULL, point->last_lx, point->last_ly);
	point->mode = SHALE_TOUCH_CONTACT_DRAGGING;
	return true;
}

/* Convert a pending contact to a pointer press and refresh focus at the
 * current hit-test location. */
static void touch_point_press(struct shale_server *server, struct shale_touch_point *point,
			      uint32_t time_msec, double sx, double sy) {
	double lx = point->origin_lx + sx;
	double ly = point->origin_ly + sy;
	shale_pointer_follow(server, true);
	double hit_sx, hit_sy;
	struct wlr_surface *hit_surface = NULL;
	struct shale_toplevel *toplevel =
	    shale_window_at(server, lx, ly, &hit_surface, &hit_sx, &hit_sy);
	wlr_seat_pointer_notify_enter(server->seat, point->surface, sx, sy);
	wlr_seat_pointer_notify_motion(server->seat, time_msec, sx, sy);
	shale_press_focus(server, (struct shale_dpoint){lx, ly}, toplevel,
			  hit_surface != NULL ? hit_surface : point->surface);
	shale_xwayland_hold_press(server);
	shale_pointer_hold_here(server);
	wlr_seat_pointer_notify_button(server->seat, time_msec, BTN_LEFT,
				       WL_POINTER_BUTTON_STATE_PRESSED);
	wlr_seat_pointer_notify_frame(server->seat);
}

/* Resolve on every event so hotplug, position, scale and transform changes
 * take effect together. The user's choice wins, then what the device says. */
struct wlr_output *shale_touch_output(struct shale_server *server, struct wlr_touch *touch) {
	struct wlr_output *single = NULL, *internal = NULL;
	unsigned count = 0, internal_count = 0;
	const char *chosen = shale_input_monitor(server, &touch->base);
	shale_for_each_monitor(m, server) {
		const struct shale_output *shown = shale_monitor_output(server, m);
		struct wlr_output *output = shown ? shown->wlr_output : NULL;
		if (!output || !output->enabled) {
			continue;
		}
		if (chosen[0] != '\0') {
			if (shale_monitor_matches_name(server, m, chosen)) {
				return output;
			}
			continue;
		}
		if (touch->output_name && touch->output_name[0]) {
			if (strcmp(output->name, touch->output_name) == 0) {
				return output;
			}
			continue;
		}
		single = output;
		count++;
		if (strncmp(output->name, "eDP-", 4) == 0 ||
		    strncmp(output->name, "LVDS-", 5) == 0 ||
		    strncmp(output->name, "DSI-", 4) == 0) {
			internal = output;
			internal_count++;
		}
	}
	if (chosen[0] != '\0' || (touch->output_name && touch->output_name[0])) {
		return NULL;
	}
	if (count != 1) {
		single = internal_count == 1 ? internal : NULL;
	}
	return single;
}

static bool touch_layout_coords(struct shale_server *server, struct wlr_touch *touch, double x,
				double y, double *lx, double *ly) {
	const struct shale_input_map map = shale_input_map_of(server, &touch->base);
	struct wlr_output *output = map.output;
	if (output == NULL || wlr_box_empty(&map.all)) {
		bool is_named = shale_input_monitor(server, &touch->base)[0] != '\0' ||
				(touch->output_name != NULL && touch->output_name[0] != '\0');
		if (!is_named && wl_list_length(&server->output_layout->outputs) > 1) {
			shale_input_touch_is_lost(server, &touch->base);
		}
		return false;
	}
	/* Native panel coordinates are output-buffer coordinates. Scene
	 * rendering uses the inverse output transform to get from logical to
	 * buffer space; touch takes the forward transform to get back to
	 * logical space. */
	struct wlr_fbox point = {.x = x, .y = y};
	wlr_fbox_transform(&point, &point, output->transform, 1, 1);
	struct shale_dpoint at =
	    shale_input_map_point(&map, (struct shale_dpoint){point.x, point.y});
	at.x -= map.all.x;
	at.y -= map.all.y;
	struct shale_output *shown;
	wl_list_for_each(shown, &server->outputs, link) {
		if (shown->wlr_output == output) {
			if (!shale_tilt_point(shown, &at)) {
				return false;
			}
			at = shale_zoom_point(shown, at);
		}
	}
	*lx = map.all.x + at.x;
	*ly = map.all.y + at.y;
	return true;
}

static void cursor_touch_down(struct wl_listener *listener, void *data) {
	struct shale_server *server = wl_container_of(listener, server, cursor_touch_down);
	struct wlr_touch_down_event *event = data;
	shale_input_count_action(server);
	shale_workspace_change_land(server);
	shale_input_activity(server, server->seat);
	shale_input_map_hide(server);
	if (wl_list_empty(&server->touch_points)) {
		shale_input_map_renew(server, &event->touch->base);
	}

	double lx, ly;
	if (!touch_layout_coords(server, event->touch, event->x, event->y, &lx, &ly)) {
		return;
	}

	double sx, sy;
	struct wlr_surface *surface = NULL;
	struct shale_toplevel *toplevel = shale_window_at(server, lx, ly, &surface, &sx, &sy);

	struct shale_touch_point *point = shale_xcalloc(1, sizeof(*point));
	point->server = server;
	point->touch_id = event->touch_id;
	point->surface = surface;
	point->origin_lx = lx - sx;
	point->origin_ly = ly - sy;
	point->down_lx = lx;
	point->down_ly = ly;
	point->last_lx = lx;
	point->last_ly = ly;
	wl_list_insert(&server->touch_points, &point->link);

	if (surface == NULL) {
		point->mode = SHALE_TOUCH_CONTACT_IGNORED;
		wl_list_init(&point->surface_destroy.link);
		if (server->overview.active && !emulating_contact_active(server, point)) {
			wlr_cursor_warp_closest(server->cursor, NULL, lx, ly);
			shale_overview_handle_button(server, BTN_LEFT, true);
			point->mode = SHALE_TOUCH_CONTACT_OVERVIEW;
		} else if (!server->overview.active && !server->session_locked) {
			shale_press_tab(server, (struct shale_dpoint){lx, ly});
		}
		return;
	}

	point->surface_destroy.notify = touch_point_handle_surface_destroy;
	wl_signal_add(&surface->events.destroy, &point->surface_destroy);

	if (client_wants_touch(server, surface)) {
		point->mode = SHALE_TOUCH_CONTACT_REAL;
		if (!other_contact_active(server, point)) {
			shale_pointer_follow(server, true);
			shale_press_focus(server, (struct shale_dpoint){lx, ly}, toplevel, surface);
		}
		wlr_seat_touch_notify_down(server->seat, surface, event->time_msec, event->touch_id,
					   sx, sy);
	} else if (emulating_contact_active(server, point)) {
		/* X11 emulates the pointer from one touch sequence only. */
		point->mode = SHALE_TOUCH_CONTACT_IGNORED;
	} else {
		wlr_cursor_warp_closest(server->cursor, NULL, lx, ly);
		point->mode = SHALE_TOUCH_CONTACT_PENDING;
		wlr_seat_pointer_notify_enter(server->seat, surface, sx, sy);
		wlr_seat_pointer_notify_motion(server->seat, event->time_msec, sx, sy);
		wlr_seat_pointer_notify_frame(server->seat);
	}
}

static void cursor_touch_motion(struct wl_listener *listener, void *data) {
	struct shale_server *server = wl_container_of(listener, server, cursor_touch_motion);
	struct wlr_touch_motion_event *event = data;

	struct shale_touch_point *point = touch_point_find(server, event->touch_id);
	if (point == NULL || (point->surface == NULL && point->mode != SHALE_TOUCH_CONTACT_REAL &&
			      point->mode != SHALE_TOUCH_CONTACT_OVERVIEW)) {
		return;
	}

	double lx, ly;
	if (!touch_layout_coords(server, event->touch, event->x, event->y, &lx, &ly)) {
		return;
	}
	if (shale_dnd_touch_motion(server, event->time_msec, (struct shale_dpoint){lx, ly},
				   event->touch_id)) {
		return;
	}
	double sx = lx - point->origin_lx;
	double sy = ly - point->origin_ly;

	point->last_lx = lx;
	point->last_ly = ly;

	switch (point->mode) {
	case SHALE_TOUCH_CONTACT_IGNORED:
		return;
	case SHALE_TOUCH_CONTACT_OVERVIEW:
		if (server->overview.active) {
			wlr_cursor_warp_closest(server->cursor, NULL, lx, ly);
			shale_overview_handle_motion(server);
		}
		return;
	case SHALE_TOUCH_CONTACT_REAL:
		wlr_seat_touch_notify_motion(server->seat, event->time_msec, event->touch_id, sx,
					     sy);
		return;
	case SHALE_TOUCH_CONTACT_DRAGGING:
		wlr_cursor_warp_closest(server->cursor, NULL, lx, ly);
		if (shale_cursor_mode_motion(server, event->time_msec)) {
			return;
		}
		shale_pointer_hold_here(server);
		wlr_seat_pointer_notify_motion(server->seat, event->time_msec, sx, sy);
		wlr_seat_pointer_notify_frame(server->seat);
		return;
	case SHALE_TOUCH_CONTACT_PENDING:
		break;
	}

	wlr_cursor_warp_closest(server->cursor, NULL, lx, ly);
	wlr_seat_pointer_notify_motion(server->seat, event->time_msec, sx, sy);
	wlr_seat_pointer_notify_frame(server->seat);

	double dx = lx - point->down_lx;
	double dy = ly - point->down_ly;
	if (dx * dx + dy * dy >= SHALE_TOUCH_DRAG_THRESHOLD_PX * SHALE_TOUCH_DRAG_THRESHOLD_PX) {
		point->mode = SHALE_TOUCH_CONTACT_DRAGGING;
		touch_point_press(server, point, event->time_msec, sx, sy);
	}
}

static void cursor_touch_up(struct wl_listener *listener, void *data) {
	struct shale_server *server = wl_container_of(listener, server, cursor_touch_up);
	struct wlr_touch_up_event *event = data;

	struct shale_touch_point *point = touch_point_find(server, event->touch_id);
	if (point == NULL) {
		return;
	}
	struct wlr_drag *drag = server->seat->drag;
	if (drag != NULL && (drag->grab_type == WLR_DRAG_GRAB_KEYBOARD_TOUCH
				 ? drag->grab_touch_id == event->touch_id
				 : point->mode == SHALE_TOUCH_CONTACT_DRAGGING)) {
		shale_toplevel_drag_drop(server, drag);
	}
	switch (point->mode) {
	case SHALE_TOUCH_CONTACT_REAL:
		/* A drag inside one client has no source, and wlroots reads it at the up. */
		drag = server->seat->drag;
		if (drag != NULL && drag->source == NULL &&
		    drag->grab_type == WLR_DRAG_GRAB_KEYBOARD_TOUCH &&
		    drag->grab_touch_id == event->touch_id) {
			shale_drag_cancel(drag);
		}
		wlr_seat_touch_notify_up(server->seat, event->time_msec, event->touch_id);
		break;
	case SHALE_TOUCH_CONTACT_PENDING:
		if (point->surface != NULL) {
			double sx = point->last_lx - point->origin_lx;
			double sy = point->last_ly - point->origin_ly;
			touch_point_press(server, point, event->time_msec, sx, sy);
			point->mode = SHALE_TOUCH_CONTACT_DRAGGING;
		}
		break;
	case SHALE_TOUCH_CONTACT_OVERVIEW:
		shale_overview_handle_button(server, BTN_LEFT, false);
		break;
	case SHALE_TOUCH_CONTACT_DRAGGING:
	case SHALE_TOUCH_CONTACT_IGNORED:
		break;
	}
	touch_point_destroy(point);
}

static void cursor_touch_cancel(struct wl_listener *listener, void *data) {
	struct shale_server *server = wl_container_of(listener, server, cursor_touch_cancel);
	struct wlr_touch_cancel_event *event = data;

	struct shale_touch_point *point = touch_point_find(server, event->touch_id);
	if (point == NULL) {
		return;
	}
	switch (point->mode) {
	case SHALE_TOUCH_CONTACT_REAL:
		cancel_contact(point);
		break;
	case SHALE_TOUCH_CONTACT_OVERVIEW:
		shale_overview_cancel_press(server);
		break;
	case SHALE_TOUCH_CONTACT_DRAGGING:
	case SHALE_TOUCH_CONTACT_PENDING:
	case SHALE_TOUCH_CONTACT_IGNORED:
		break;
	}
	touch_point_destroy(point);
}

static void cursor_touch_frame(struct wl_listener *listener, void *data) {
	(void)data;
	struct shale_server *server = wl_container_of(listener, server, cursor_touch_frame);
	wlr_seat_touch_notify_frame(server->seat);
}

void shale_touch_init(struct shale_server *server) {
	wl_list_init(&server->touch_points);

	server->cursor_touch_down.notify = cursor_touch_down;
	wl_signal_add(&server->cursor->events.touch_down, &server->cursor_touch_down);
	server->cursor_touch_motion.notify = cursor_touch_motion;
	wl_signal_add(&server->cursor->events.touch_motion, &server->cursor_touch_motion);
	server->cursor_touch_up.notify = cursor_touch_up;
	wl_signal_add(&server->cursor->events.touch_up, &server->cursor_touch_up);
	server->cursor_touch_cancel.notify = cursor_touch_cancel;
	wl_signal_add(&server->cursor->events.touch_cancel, &server->cursor_touch_cancel);
	server->cursor_touch_frame.notify = cursor_touch_frame;
	wl_signal_add(&server->cursor->events.touch_frame, &server->cursor_touch_frame);
}

void shale_touch_cancel_all(struct shale_server *server) {
	struct shale_touch_point *point, *tmp;
	wl_list_for_each_safe(point, tmp, &server->touch_points, link) {
		if (point->mode == SHALE_TOUCH_CONTACT_REAL) {
			cancel_contact(point);
		}
		touch_point_destroy(point);
	}
	wlr_seat_touch_end_grab(server->seat);
}

void shale_touch_finish(struct shale_server *server) {
	wl_list_remove(&server->cursor_touch_down.link);
	wl_list_remove(&server->cursor_touch_motion.link);
	wl_list_remove(&server->cursor_touch_up.link);
	wl_list_remove(&server->cursor_touch_cancel.link);
	wl_list_remove(&server->cursor_touch_frame.link);
}
