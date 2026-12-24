// SPDX-License-Identifier: BSD-2-Clause
#include <wlr/types/wlr_cursor.h>
#include <wlr/xwayland.h>
#include <xcb/xproto.h>

#include "base/geometry.h"
#include "shale.h"
#include "render/fx/scene.h"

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
	/* A column of a long row can be further away than X can count. */
	x = clamp_int(x + server->xwayland_dx, INT16_MIN, INT16_MAX - width);
	shale_xwayland_configure_surface(server, top->xwayland_surface, x, y + server->xwayland_dy,
					 width, height);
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

/* The edge of a monitor can cut a window off, and X has all of it, over what another monitor shows
 * there. X can have only one order for all points, so the one for the pointer counts: a window that
 * is cut off there goes below the others. */
static void lower_cut_windows(struct shale_server *server, struct wl_array *order) {
	struct wlr_xwayland_surface **windows = (struct wlr_xwayland_surface **)order->data;
	size_t count = order->size / sizeof(*windows), cut = 0;
	for (size_t i = 0; i < count; i++) {
		struct wlr_xwayland_surface *window = windows[i];
		if (shale_toplevel_is_cut_at(window->data, server->cursor->x, server->cursor->y)) {
			for (size_t k = i; k > cut; k--) {
				windows[k] = windows[k - 1];
			}
			windows[cut++] = window;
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
	lower_cut_windows(server, &order);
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

void shale_xwayland_order_for_pointer(struct shale_server *server) {
	const struct shale_toplevel *toplevel;
	wl_list_for_each(toplevel, &server->capture_toplevels, capture_link) {
		if (toplevel->xwayland_surface != NULL &&
		    wlr_box_contains_point(&toplevel->box, server->cursor->x, server->cursor->y) &&
		    shale_toplevel_is_cut_at(toplevel, server->cursor->x, server->cursor->y)) {
			shale_xwayland_restack(server);
			return;
		}
	}
}

void shale_xwayland_restack(struct shale_server *server) {
	if (server->xwayland != NULL && server->xwayland_restack_idle == NULL) {
		server->xwayland_restack_idle =
		    wl_event_loop_add_idle(wl_display_get_event_loop(server->wl_display),
					   shale_xwayland_restack_now, server);
	}
}
