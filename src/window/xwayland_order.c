// SPDX-License-Identifier: BSD-2-Clause
#include <scenefx/types/wlr_scene.h>
#include <wlr/xwayland.h>
#include <xcb/xproto.h>

#include "shale.h"

/* X takes moves and restacks from the socket of the xwm, and the pointer from the Wayland socket.
 * So after a change X is behind until the next wake event has come back. */
static void x11_changed(struct shale_server *server) { server->x11_change = server->wake_sent + 1; }

bool shale_xwayland_behind(struct shale_server *server) {
	return server->wake_read < server->x11_change || server->xwayland_restack_idle != NULL;
}

/* In X coordinates. */
void shale_xwayland_configure_surface(struct shale_server *server,
				      struct wlr_xwayland_surface *surface, int x, int y, int width,
				      int height) {
	if (surface->x != x || surface->y != y || surface->width != width ||
	    surface->height != height) {
		x11_changed(server);
	}
	wlr_xwayland_surface_configure(surface, (int16_t)x, (int16_t)y, (uint16_t)width,
				       (uint16_t)height);
}

void shale_xwayland_configure(struct shale_toplevel *top, int x, int y, int width, int height) {
	struct shale_server *server = top->server;
	shale_xwayland_configure_surface(server, top->xwayland_surface, x + server->xwayland_dx,
					 y + server->xwayland_dy, width, height);
}

static void collect_x11_window(struct wlr_scene_buffer *buffer, int sx, int sy, void *data) {
	(void)sx;
	(void)sy;
	struct wlr_scene_surface *scene_surface = wlr_scene_surface_try_from_buffer(buffer);
	struct wlr_xwayland_surface *surface =
	    scene_surface != NULL
		? wlr_xwayland_surface_try_from_wlr_surface(scene_surface->surface)
		: NULL;
	/* A window with no place in the stack yet gets a restack when X maps it. A window that
	 * fades out takes no input. */
	if (surface != NULL && !surface->override_redirect &&
	    !wl_list_empty(&surface->stack_link) && !shale_toplevel_hiding(surface->data)) {
		struct wlr_xwayland_surface **slot =
		    (struct wlr_xwayland_surface **)wl_array_add(data, sizeof(*slot));
		if (slot != NULL) {
			*slot = surface;
		}
	}
}

/* Xwayland sends a click to the top X window at that point, so X needs the order of the scene.
 * From the top down each window goes directly below the last one: hidden windows end up at the
 * bottom, and no step puts a window above one that must cover it. */
void shale_xwayland_restack_now(void *data) {
	struct shale_server *server = data;
	server->xwayland_restack_idle = NULL;
	struct wl_array order; /* the visible windows, bottom to top */
	wl_array_init(&order);
	wlr_scene_node_for_each_buffer(&server->scene->tree.node, collect_x11_window, &order);
	struct wlr_xwayland_surface **windows = (struct wlr_xwayland_surface **)order.data;
	struct wlr_xwayland_surface *above = NULL;
	for (size_t i = order.size / sizeof(*windows); i-- > 0; above = windows[i]) {
		struct wl_list *next = windows[i]->stack_link.next;
		if (above == NULL) {
			wlr_xwayland_surface_restack(windows[i], NULL, XCB_STACK_MODE_ABOVE);
		} else if (next != &above->stack_link) {
			wlr_xwayland_surface_restack(windows[i], above, XCB_STACK_MODE_BELOW);
		}
		if (windows[i]->stack_link.next != next) {
			x11_changed(server);
		}
	}
	wl_array_release(&order);
	if (!shale_xwayland_behind(server)) {
		shale_pointer_rebase_if_due(server); /* nothing sent, so no wake event comes */
	}
}

void shale_xwayland_restack(struct shale_server *server) {
	if (server->xwayland != NULL && server->xwayland_restack_idle == NULL) {
		server->xwayland_restack_idle =
		    wl_event_loop_add_idle(wl_display_get_event_loop(server->wl_display),
					   shale_xwayland_restack_now, server);
	}
}
