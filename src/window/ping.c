// SPDX-License-Identifier: BSD-2-Clause
/* Whether the program of a window still answers. Shale asks it when the user turns to the window:
 * the focus, a press or a key. At rest nothing asks. */
#include <string.h>
#include <wlr/xwayland.h>

#include "shale.h"

static void set_unresponsive(struct shale_toplevel *toplevel, bool unresponsive) {
	if (toplevel->unresponsive != unresponsive) {
		toplevel->unresponsive = unresponsive;
		shale_events_changed_window(toplevel);
		shale_events_changed(toplevel->server, 0); /* also before it opens */
	}
}

static void handle_request(void *data, enum wl_protocol_logger_type type,
			   const struct wl_protocol_logger_message *message) {
	struct shale_server *server = data;
	if (type != WL_PROTOCOL_LOGGER_REQUEST || strcmp(message->message->name, "pong") != 0 ||
	    strcmp(wl_resource_get_class(message->resource), "xdg_wm_base") != 0) {
		return;
	}
	struct shale_toplevel *toplevel;
	wl_list_for_each(toplevel, &server->capture_toplevels, capture_link) {
		if (toplevel->xdg_toplevel != NULL &&
		    toplevel->xdg_toplevel->base->client->client ==
			wl_resource_get_client(message->resource)) {
			set_unresponsive(toplevel, false);
		}
	}
}

/* wlroots says when no answer came in 10 s, and then drops the one that comes later. Libwayland
 * shows it to a logger. That gets each request of each client, so it is there only while a window
 * of Wayland is unresponsive. It cannot remove itself: this is called at the end of a turn. */
void shale_ping_update_logger(struct shale_server *server) {
	bool wanted = false;
	const struct shale_toplevel *toplevel;
	wl_list_for_each(toplevel, &server->capture_toplevels, capture_link) {
		wanted |= toplevel->unresponsive && toplevel->xdg_toplevel != NULL;
	}
	if (wanted && server->pong_logger == NULL) {
		server->pong_logger =
		    wl_display_add_protocol_logger(server->wl_display, handle_request, server);
		shale_log_debug("ping: waits for a late answer");
	} else if (!wanted) {
		shale_ping_finish(server);
	}
}

void shale_ping_finish(struct shale_server *server) {
	if (server->pong_logger != NULL) {
		wl_protocol_logger_destroy(server->pong_logger);
		server->pong_logger = NULL;
		shale_log_debug("ping: waits for no answer");
	}
}

static void handle_timeout(struct wl_listener *listener, void *data) {
	(void)data;
	struct shale_toplevel *toplevel = wl_container_of(listener, toplevel, ping_timeout);
	set_unresponsive(toplevel, true);
	shale_ping_update_logger(toplevel->server); /* the answer can be the next thing to read */
}

void shale_toplevel_ping_init(struct shale_toplevel *toplevel) {
	toplevel->ping_timeout.notify = handle_timeout;
	wl_signal_add(toplevel->xdg_toplevel != NULL
			  ? &toplevel->xdg_toplevel->base->events.ping_timeout
			  : &toplevel->xwayland_surface->events.ping_timeout,
		      &toplevel->ping_timeout);
}

void shale_toplevel_ping_finish(struct shale_toplevel *toplevel) {
	wl_list_remove(&toplevel->ping_timeout.link);
	set_unresponsive(toplevel, false);
}

/* An old program does not know the question, and is not asked. */
static bool x11_answers(const struct shale_toplevel *toplevel) {
	const struct wlr_xwayland_surface *surface = toplevel->xwayland_surface;
	for (size_t i = 0; i < surface->protocols_len; i++) {
		if (surface->protocols[i] == toplevel->server->xwayland_ping_atom) {
			return true;
		}
	}
	return false;
}

void shale_ping_surface(struct shale_server *server, struct wlr_surface *surface) {
	struct wlr_surface *root = surface != NULL ? wlr_surface_get_root_surface(surface) : NULL;
	struct shale_toplevel *toplevel;
	wl_list_for_each(toplevel, &server->capture_toplevels, capture_link) {
		if (root == NULL || shale_toplevel_surface(toplevel) != root) {
			continue;
		}
		if (toplevel->unresponsive) {
			return; /* the first question is still open */
		}
		if (toplevel->xdg_toplevel != NULL) {
			wlr_xdg_surface_ping(toplevel->xdg_toplevel->base);
		} else if (!toplevel->xwayland_surface->pinging && x11_answers(toplevel)) {
			wlr_xwayland_surface_ping(toplevel->xwayland_surface);
		}
		return;
	}
}

void shale_ping_x11_answered(struct shale_server *server, uint32_t window) {
	struct shale_toplevel *toplevel;
	wl_list_for_each(toplevel, &server->capture_toplevels, capture_link) {
		if (toplevel->xwayland_surface != NULL &&
		    toplevel->xwayland_surface->window_id == window) {
			set_unresponsive(toplevel, false);
		}
	}
}
