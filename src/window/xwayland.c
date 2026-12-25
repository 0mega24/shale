// SPDX-License-Identifier: BSD-2-Clause
#include <poll.h>
#include <stdlib.h>
#include <string.h>
#include <wlr/types/wlr_xcursor_manager.h>
#include <wlr/xwayland.h>
#include <xcb/xproto.h>

#include "shale.h"

/* Xwayland's root window covers only non-negative layout space, so an X11 window on an output
 * left of or above 0,0 gets no input. Xwayland gets the layout moved to start
 * at 0,0, and X coordinates carry the same offset. */
static void update_xwayland_layout(struct shale_server *server) {
	struct wlr_box box;
	wlr_output_layout_get_box(server->output_layout, NULL, &box);
	int dx = box.x < 0 ? -box.x : 0;
	int dy = box.y < 0 ? -box.y : 0;
	struct wlr_output_layout_output *layout_output, *tmp;
	wl_list_for_each_safe(layout_output, tmp, &server->xwayland_layout->outputs, link) {
		if (wlr_output_layout_get(server->output_layout, layout_output->output) == NULL) {
			wlr_output_layout_remove(server->xwayland_layout, layout_output->output);
		}
	}
	wl_list_for_each(layout_output, &server->output_layout->outputs, link) {
		wlr_output_layout_add(server->xwayland_layout, layout_output->output,
				      layout_output->x + dx, layout_output->y + dy);
	}
	if (dx == server->xwayland_dx && dy == server->xwayland_dy) {
		return;
	}
	int move_x = dx - server->xwayland_dx, move_y = dy - server->xwayland_dy;
	server->xwayland_dx = dx;
	server->xwayland_dy = dy;
	/* Windows stay where they are on screen; only their X coordinates change. */
	struct shale_toplevel *top;
	wl_list_for_each(top, &server->capture_toplevels, capture_link) {
		struct wlr_xwayland_surface *x = top->xwayland_surface;
		if (x == NULL) {
			continue;
		}
		/* An open menu or tooltip keeps its place on screen until its client moves it. */
		if (x->override_redirect) {
			continue;
		}
		shale_xwayland_configure_surface(server, x, x->x + move_x, x->y + move_y, x->width,
						 x->height);
	}
}

static void handle_xwayland_layout_change(struct wl_listener *listener, void *data) {
	(void)data;
	struct shale_server *server = wl_container_of(listener, server, xwayland_layout_change);
	update_xwayland_layout(server);
}

/* Put the default arrow on the X root window. Without it, an X11 window that sets no cursor of its
 * own has none to inherit, and Xwayland hides the pointer over it. */
void shale_xwayland_set_root_cursor(struct shale_server *server) {
	if (server->xwayland == NULL || wlr_xwayland_get_xwm_connection(server->xwayland) == NULL ||
	    !wlr_xcursor_manager_load(server->cursor_mgr, 1)) {
		return;
	}
	struct wlr_xcursor *cursor =
	    wlr_xcursor_manager_get_xcursor(server->cursor_mgr, "default", 1);
	if (cursor == NULL) {
		return;
	}
	struct wlr_xcursor_image *image = cursor->images[0];
	struct wlr_buffer *buffer = wlr_xcursor_image_get_buffer(image);
	if (buffer != NULL) {
		wlr_xwayland_set_cursor(server->xwayland, buffer, (int32_t)image->hotspot_x,
					(int32_t)image->hotspot_y);
	}
}

/* wlroots reads X events only when the socket of the xwm is readable, but each reply and each flush
 * can move events from the socket to the queue of xcb. They then wait there until other X traffic
 * comes, and a window that maps in that time is lost. So when xcb read bytes, send the
 * xwm an event for no window: that makes the socket readable. A flush can move this event to the
 * queue too, so only its arrival in the xwm proves that the xwm read the queue: until then, more
 * bytes mean one more event. Its arrival also proves that X has done all that the xwm sent before
 * it, so one goes out after each move and restack too. */
union wake_event {
	xcb_map_notify_event_t map; /* event: its number, window: none */
	char bytes[32];
};

/* A flush blocks when Xwayland hangs and its socket is full: false, and nothing is sent. */
bool shale_xwayland_send_wake(struct shale_server *server, xcb_connection_t *connection) {
	struct pollfd socket = {.fd = xcb_get_file_descriptor(connection), .events = POLLOUT};
	if (poll(&socket, 1, 0) < 0 || !(socket.revents & POLLOUT)) {
		return false;
	}
	union wake_event wake = {
	    .map = {.response_type = XCB_MAP_NOTIFY, .event = ++server->wake_sent}};
	xcb_window_t root = xcb_setup_roots_iterator(xcb_get_setup(connection)).data->root;
	xcb_send_event(connection, false, root, XCB_EVENT_MASK_SUBSTRUCTURE_REDIRECT, wake.bytes);
	xcb_flush(connection);
	return true;
}

/* Xwayland has the pixels of a window, also when it freed the buffer. A copy of them onto
 * themselves is a change, so it makes a buffer. */
void shale_xwayland_new_buffer(struct shale_server *server, struct wlr_xwayland_surface *surface) {
	xcb_connection_t *connection = wlr_xwayland_get_xwm_connection(server->xwayland);
	if (connection == NULL) {
		return;
	}
	xcb_gcontext_t gc = xcb_generate_id(connection);
	xcb_create_gc(connection, gc, surface->window_id,
		      XCB_GC_SUBWINDOW_MODE | XCB_GC_GRAPHICS_EXPOSURES,
		      (const uint32_t[]){XCB_SUBWINDOW_MODE_INCLUDE_INFERIORS, 0});
	xcb_copy_area(connection, surface->window_id, surface->window_id, gc, 0, 0, 0, 0,
		      surface->width, surface->height);
	xcb_free_gc(connection, gc);
	xcb_flush(connection);
}

static bool handle_x11_event(struct wlr_xwayland *xwayland, xcb_generic_event_t *event) {
	struct shale_server *server = xwayland->data;
	const xcb_map_notify_event_t *map = (const xcb_map_notify_event_t *)event;
	const xcb_client_message_event_t *message = (const xcb_client_message_event_t *)event;
	if ((event->response_type & 0x7f) == XCB_CLIENT_MESSAGE && message->format == 32 &&
	    message->data.data32[0] == server->xwayland_ping_atom) {
		shale_ping_x11_answered(server, message->data.data32[2]); /* also a late answer */
	}
	if ((event->response_type & 0x7f) != XCB_MAP_NOTIFY) {
		return false;
	}
	if (map->window != XCB_WINDOW_NONE) {
		shale_xwayland_restack(server); /* the xwm puts a new window at the bottom */
		return false;
	}
	server->xwm_read = xcb_total_read(wlr_xwayland_get_xwm_connection(xwayland));
	if (server->wake_read < server->x11_change && map->event >= server->x11_change) {
		/* X keeps the pointer where the window was before the move. */
		server->pointer_lookup_due = true;
	}
	server->wake_read = map->event;
	if (server->wake_read == server->x11_hold.wake) {
		shale_xwayland_end_hold(server);
	}
	if (!shale_xwayland_behind(server)) {
		shale_pointer_schedule_lookup_if_due(server);
	}
	return true;
}

static int wake_xwm(void *data) {
	struct shale_server *server = data;
	xcb_connection_t *connection = wlr_xwayland_get_xwm_connection(server->xwayland);
	if (connection == NULL) {
		return 0;
	}
	uint64_t total = xcb_total_read(connection);
	if (total == server->xwm_read && server->wake_sent >= server->x11_change) {
		return 0;
	}
	if (shale_xwayland_send_wake(server, connection)) {
		server->xwm_read = total;
	} else {
		wl_event_source_timer_update(server->xwm_wake, 100);
	}
	return 0;
}

/* Each lazy start is a new X server. wlroots drops the seat when an idle
 * server exits (no clipboard sync after a restart), and atoms from the old
 * server are invalid. */
static void xwayland_ready(struct wl_listener *listener, void *data) {
	(void)data;
	struct shale_server *server = wl_container_of(listener, server, xwayland_ready);
	wlr_xwayland_set_seat(server->xwayland, server->seat);
	server->xwayland_frame_extents_atom = 0;
	server->xwayland_wm_state_atom = 0;
	server->xwayland_ping_atom = 0;
	server->xwm_read = 0;
	server->x11_focus = NULL;
	xcb_connection_t *connection = wlr_xwayland_get_xwm_connection(server->xwayland);
	shale_xwayland_intern_atom(connection, "_NET_WM_PING", &server->xwayland_ping_atom);
	server->x11_no_focus_id = xcb_generate_id(connection);
	xcb_create_window(connection, 0, server->x11_no_focus_id,
			  xcb_setup_roots_iterator(xcb_get_setup(connection)).data->root, -1, -1, 1,
			  1, 0, XCB_WINDOW_CLASS_INPUT_ONLY, XCB_COPY_FROM_PARENT,
			  XCB_CW_OVERRIDE_REDIRECT, (const uint32_t[]){1});
	xcb_map_window(connection, server->x11_no_focus_id);
	xcb_flush(connection);
	server->wake_read = server->x11_change = server->wake_sent;
	shale_xwayland_set_root_cursor(server);
	shale_xwayland_watch(server);
}

static void set_xwayland_display(struct shale_server *server) {
	if (server->xwayland->display_name != NULL) {
		setenv("DISPLAY", server->xwayland->display_name, true);
		shale_session_import_environment();
		shale_log_info("xwayland: DISPLAY=%s", server->xwayland->display_name);
	}
}

static bool start_xwayland(struct shale_server *server) {
	/* A disable keeps the server but unsets DISPLAY: export it again. */
	if (server->xwayland != NULL) {
		const char *display = getenv("DISPLAY");
		if (display == NULL || server->xwayland->display_name == NULL ||
		    strcmp(display, server->xwayland->display_name) != 0) {
			set_xwayland_display(server);
		}
		return true;
	}
	if (server->compositor == NULL || server->seat == NULL) {
		shale_log_error("xwayland: compositor/seat not ready");
		return false;
	}
	server->xwayland = wlr_xwayland_create(server->wl_display, server->compositor, true);
	if (server->xwayland == NULL) {
		shale_log_error("xwayland: failed to create lazy server");
		return true;
	}
	wlr_xwayland_set_seat(server->xwayland, server->seat);
	server->new_xwayland_surface.notify = shale_xwayland_new_surface;
	wl_signal_add(&server->xwayland->events.new_surface, &server->new_xwayland_surface);
	server->xwayland_ready.notify = xwayland_ready;
	wl_signal_add(&server->xwayland->events.ready, &server->xwayland_ready);
	server->xwayland_layout_change.notify = handle_xwayland_layout_change;
	wl_signal_add(&server->output_layout->events.change, &server->xwayland_layout_change);
	update_xwayland_layout(server);
	server->xwayland->data = server;
	server->xwayland->user_event_handler = handle_x11_event;
	/* The loop calls a check source after each dispatch; the timer is only for a new try. */
	server->xwm_wake = wl_event_loop_add_timer(wl_display_get_event_loop(server->wl_display),
						   wake_xwm, server);
	if (server->xwm_wake != NULL) {
		wl_event_source_check(server->xwm_wake);
	}
	set_xwayland_display(server);
	return true;
}

static void unset_xwayland_display(struct shale_server *server) {
	if (server->xwayland == NULL || server->xwayland->display_name == NULL) {
		return;
	}
	const char *display = getenv("DISPLAY");
	if (display != NULL && strcmp(display, server->xwayland->display_name) == 0) {
		unsetenv("DISPLAY");
	}
}

void shale_xwayland_finish(struct shale_server *server) {
	if (server->xwayland == NULL) {
		return;
	}
	unset_xwayland_display(server);
	shale_xwayland_end_hold(server);
	wl_list_remove(&server->new_xwayland_surface.link);
	wl_list_remove(&server->xwayland_ready.link);
	wl_list_remove(&server->xwayland_layout_change.link);
	if (server->xwm_wake != NULL) {
		wl_event_source_remove(server->xwm_wake);
		server->xwm_wake = NULL;
	}
	if (server->xwayland_restack_idle != NULL) {
		wl_event_source_remove(server->xwayland_restack_idle);
		server->xwayland_restack_idle = NULL;
	}
	wlr_xwayland_destroy(server->xwayland);
	server->xwayland = NULL;
}

bool shale_xwayland_update(struct shale_server *server) {
	if (shale_config_get_bool(server, "xwayland.enabled", true)) {
		return start_xwayland(server);
	}
	unset_xwayland_display(server);
	return true;
}
