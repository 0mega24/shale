// SPDX-License-Identifier: BSD-2-Clause
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <wlr/types/wlr_cursor.h>
#include <wlr/types/wlr_cursor_shape_v1.h>
#include <wlr/types/wlr_data_device.h>
#include <wlr/types/wlr_tablet_v2.h>
#include <wlr/types/wlr_xcursor_manager.h>

#include "shale.h"

static void seat_request_cursor(struct wl_listener *listener, void *data) {
	struct shale_server *server = wl_container_of(listener, server, request_cursor);
	struct wlr_seat_pointer_request_set_cursor_event *event = data;
	struct wlr_seat_client *focused_client = server->seat->pointer_state.focused_client;
	if (focused_client == event->seat_client &&
	    server->cursor_mode == SHALE_CURSOR_PASSTHROUGH) {
		wlr_cursor_set_surface(server->cursor, event->surface, event->hotspot_x,
				       event->hotspot_y);
		server->cursor_hidden = event->surface == NULL;
	}
}

static void seat_request_set_selection(struct wl_listener *listener, void *data) {
	struct shale_server *server = wl_container_of(listener, server, request_set_selection);
	struct wlr_seat_request_set_selection_event *event = data;
	if (!server->session_locked &&
	    shale_toplevel_drag_selection_allowed(server, event->source)) {
		wlr_seat_set_selection(server->seat, event->source, event->serial);
	}
}

static void seat_request_set_shape(struct wl_listener *listener, void *data) {
	struct shale_server *server = wl_container_of(listener, server, request_set_shape);
	struct wlr_cursor_shape_manager_v1_request_set_shape_event *event = data;
	if (server->cursor_mode != SHALE_CURSOR_PASSTHROUGH ||
	    event->seat_client->seat != server->seat) {
		return;
	}
	bool focused = false;
	if (event->device_type == WLR_CURSOR_SHAPE_MANAGER_V1_DEVICE_TYPE_POINTER) {
		focused = server->seat->pointer_state.focused_client == event->seat_client &&
			  wlr_seat_client_validate_event_serial(event->seat_client, event->serial);
	} else if (event->device_type == WLR_CURSOR_SHAPE_MANAGER_V1_DEVICE_TYPE_TABLET_TOOL) {
		struct wlr_tablet_v2_tablet_tool *tool = event->tablet_tool;
		focused = tool && tool->focused_surface &&
			  tool->proximity_serial == event->serial &&
			  wl_resource_get_client(tool->focused_surface->resource) ==
			      event->seat_client->client;
	}
	if (focused) {
		shale_cursor_set_xcursor(server, wlr_cursor_shape_v1_name(event->shape));
	}
}

/* Recreate the xcursor manager when cursor.theme or cursor.size changed, and export both so
 * clients started later draw the same cursor. An empty theme is the libxcursor default. */
void shale_seat_cursor_configure(struct shale_server *server) {
	if (server->cursor == NULL) {
		return;
	}
	const char *theme = shale_config_get(server, "cursor.theme");
	if (theme != NULL && theme[0] == '\0') {
		theme = NULL;
	}
	uint32_t size = (uint32_t)shale_config_get_int(server, "cursor.size", 24);
	struct wlr_xcursor_manager *old = server->cursor_mgr;
	if (old != NULL && old->size == size &&
	    (old->name == NULL ? theme == NULL : theme != NULL && strcmp(old->name, theme) == 0)) {
		return;
	}
	server->cursor_mgr = wlr_xcursor_manager_create(theme, size);
	if (theme != NULL) {
		setenv("XCURSOR_THEME", theme, true);
	} else if (old != NULL && old->name != NULL) {
		/* Only drop a theme shale exported; keep one inherited from the session. */
		unsetenv("XCURSOR_THEME");
	}
	char size_text[16];
	snprintf(size_text, sizeof(size_text), "%u", size);
	setenv("XCURSOR_SIZE", size_text, true);
	if (old != NULL) {
		/* wlr_cursor keeps a pointer to its xcursor manager: move it before the free. */
		bool hidden = server->cursor_hidden;
		shale_cursor_set_xcursor(server, "default");
		if (hidden) {
			shale_cursor_hide(server);
		}
		shale_transient_seats_cursor_configure(server);
		wlr_xcursor_manager_destroy(old);
	}
	shale_xwayland_set_root_cursor(server);
}

void shale_seat_init(struct shale_server *server) {
	server->cursor = wlr_cursor_create();
	wlr_cursor_attach_output_layout(server->cursor, server->output_layout);

	shale_seat_cursor_configure(server);

	server->cursor_mode = SHALE_CURSOR_PASSTHROUGH;
	server->cursor_motion.notify = shale_cursor_handle_motion;
	wl_signal_add(&server->cursor->events.motion, &server->cursor_motion);
	server->cursor_motion_absolute.notify = shale_cursor_handle_motion_absolute;
	wl_signal_add(&server->cursor->events.motion_absolute, &server->cursor_motion_absolute);
	server->cursor_button.notify = shale_cursor_handle_button;
	wl_signal_add(&server->cursor->events.button, &server->cursor_button);
	server->cursor_axis.notify = shale_cursor_handle_axis;
	wl_signal_add(&server->cursor->events.axis, &server->cursor_axis);
	server->cursor_frame.notify = shale_cursor_handle_frame;
	wl_signal_add(&server->cursor->events.frame, &server->cursor_frame);

	server->seat = wlr_seat_create(server->wl_display, "seat0");
	server->request_cursor.notify = seat_request_cursor;
	wl_signal_add(&server->seat->events.request_set_cursor, &server->request_cursor);
	server->request_set_selection.notify = seat_request_set_selection;
	wl_signal_add(&server->seat->events.request_set_selection, &server->request_set_selection);

	if (server->cursor_shape_manager != NULL) {
		server->request_set_shape.notify = seat_request_set_shape;
		wl_signal_add(&server->cursor_shape_manager->events.request_set_shape,
			      &server->request_set_shape);
	}

	shale_touch_init(server);
	shale_tablet_init(server);
}

void shale_seat_finish(struct shale_server *server) {
	if (server->pointer_follow_idle != NULL) {
		wl_event_source_remove(server->pointer_follow_idle);
		server->pointer_follow_idle = NULL;
	}
	if (server->pointer_lookup_idle != NULL) {
		wl_event_source_remove(server->pointer_lookup_idle);
		server->pointer_lookup_idle = NULL;
	}
	shale_tablet_finish(server);
	shale_touch_finish(server);

	wl_list_remove(&server->cursor_motion.link);
	wl_list_remove(&server->cursor_motion_absolute.link);
	wl_list_remove(&server->cursor_button.link);
	wl_list_remove(&server->cursor_axis.link);
	wl_list_remove(&server->cursor_frame.link);
	wl_list_remove(&server->request_cursor.link);
	wl_list_remove(&server->request_set_selection.link);
	if (server->cursor_shape_manager != NULL) {
		wl_list_remove(&server->request_set_shape.link);
	}
}
