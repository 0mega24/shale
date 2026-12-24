// SPDX-License-Identifier: BSD-2-Clause
#include <math.h>
#include <wlr/types/wlr_cursor.h>

#include "shale.h"

void shale_cursor_set_xcursor(struct shale_server *server, const char *name) {
	wlr_cursor_set_xcursor(server->cursor, server->cursor_mgr, name);
	server->cursor_hidden = false;
}

void shale_cursor_hide(struct shale_server *server) {
	wlr_cursor_unset_image(server->cursor);
	server->cursor_hidden = true;
}

void shale_reset_cursor_mode(struct shale_server *server) {
	bool reset_drag_cursor = server->cursor_mode == SHALE_CURSOR_MOVE_TILED;
	bool grabbed = server->cursor_mode != SHALE_CURSOR_PASSTHROUGH;
	server->cursor_mode = SHALE_CURSOR_PASSTHROUGH;
	server->grabbed_toplevel = NULL;
	server->tiled_resize = (struct shale_tiled_resize){0};
	shale_tiled_move_preview_end(server);
	if (reset_drag_cursor) {
		shale_cursor_set_xcursor(server, "default");
	}
	if (grabbed) {
		shale_refocus(server); /* another monitor can have the focus now */
	}
}

static void process_cursor_move(struct shale_server *server, uint32_t time) {
	(void)time;
	struct shale_toplevel *toplevel = server->grabbed_toplevel;
	if (toplevel == NULL || shale_toplevel_subspace(toplevel) == 0 ||
	    toplevel->scene_tree == NULL) {
		shale_reset_cursor_mode(server);
		return;
	}
	int x = (int)(server->cursor->x - server->grab_x);
	int y = (int)(server->cursor->y - server->grab_y);
	if (shale_toplevel_subspace(toplevel) != 0) {
		toplevel->box.x = x;
		toplevel->box.y = y;
		shale_toplevel_apply_outer_box_immediate(toplevel, toplevel->box);
		shale_floating_update_subspace(toplevel);
		shale_border_update(toplevel, shale_toplevel_is_focused(server, toplevel));
	}
}

static void process_cursor_resize(struct shale_server *server, uint32_t time) {
	(void)time;
	struct shale_toplevel *toplevel = server->grabbed_toplevel;
	double border_x = server->cursor->x - server->grab_x;
	double border_y = server->cursor->y - server->grab_y;
	int new_left = server->grab_geobox.x;
	int new_right = server->grab_geobox.x + server->grab_geobox.width;
	int new_top = server->grab_geobox.y;
	int new_bottom = server->grab_geobox.y + server->grab_geobox.height;

	if (server->resize_edges & WLR_EDGE_TOP) {
		new_top = (int)border_y;
		if (new_top >= new_bottom) {
			new_top = new_bottom - 1;
		}
	} else if (server->resize_edges & WLR_EDGE_BOTTOM) {
		new_bottom = (int)border_y;
		if (new_bottom <= new_top) {
			new_bottom = new_top + 1;
		}
	}
	if (server->resize_edges & WLR_EDGE_LEFT) {
		new_left = (int)border_x;
		if (new_left >= new_right) {
			new_left = new_right - 1;
		}
	} else if (server->resize_edges & WLR_EDGE_RIGHT) {
		new_right = (int)border_x;
		if (new_right <= new_left) {
			new_right = new_left + 1;
		}
	}

	int new_width = new_right - new_left;
	int new_height = new_bottom - new_top;

	if (shale_toplevel_subspace(toplevel) != 0) {
		toplevel->box = (struct wlr_box){new_left, new_top, new_width, new_height};
		shale_toplevel_apply_outer_box_immediate(toplevel, toplevel->box);
		shale_floating_update_subspace(toplevel);
		shale_border_update(toplevel, shale_toplevel_is_focused(server, toplevel));
	}
}

/* Where the edge after a node is, on the x axis (0) or the y axis (1). */
static int edge_position(int axis, const struct shale_model *model, shale_id node) {
	struct shale_box box = model->now.nodes[shale_id_row(node)].box;
	return axis == 0 ? box.x + box.width : box.y + box.height;
}

static shale_id window_monitor(const struct shale_server *server, shale_id window) {
	return server->model.now.windows[shale_id_row(window)].monitor;
}

static void process_tiled_resize(struct shale_server *server) {
	const struct shale_tiled_resize *resize = &server->tiled_resize;
	const struct shale_window *window = shale_window_find(&server->model, resize->window);
	if (window == NULL || window->mode == SHALE_WINDOW_FLOATING || window->fullscreen != 0) {
		return; /* it left the tree during the resize */
	}
	if (window_monitor(server, resize->window) != resize->monitor) {
		/* An unplug put the pointer somewhere else too. */
		server->tiled_resize = (struct shale_tiled_resize){0};
		return;
	}
	for (int i = 0; i < 2; i++) {
		shale_id edge = resize->splits[i] != 0
				    ? shale_core_node_find_edge(&server->model, window->node,
								resize->sides[i], resize->splits[i])
				    : 0;
		if (edge != 0) {
			double pointer = i == 0 ? server->cursor->x : server->cursor->y;
			int target = (int)lround(pointer + resize->offsets[i]);
			shale_core_node_move_edge(&server->model, edge,
						  target - edge_position(i, &server->model, edge));
		}
	}
	struct shale_toplevel *toplevel = shale_placement_window(server, resize->window);
	shale_tree_relayout_monitor(
	    server, shale_subspace_monitor(server, shale_toplevel_subspace(toplevel)));
}

bool shale_cursor_mode_motion(struct shale_server *server, uint32_t time) {
	switch (server->cursor_mode) {
	case SHALE_CURSOR_PASSTHROUGH:
		return false;
	case SHALE_CURSOR_MOVE:
		process_cursor_move(server, time);
		break;
	case SHALE_CURSOR_RESIZE:
		process_cursor_resize(server, time);
		break;
	case SHALE_CURSOR_RESIZE_TILED:
		process_tiled_resize(server);
		break;
	case SHALE_CURSOR_MOVE_TILED:
		shale_tiled_move_handle_motion(server);
		break;
	}
	/* The window goes along: its point under the pointer stays. */
	shale_pointer_hold_here(server);
	return true;
}

static void begin_interactive(enum shale_cursor_mode mode, struct shale_toplevel *toplevel,
			      uint32_t edges) {
	struct shale_server *server = toplevel->server;
	if (server->session_locked) {
		return;
	}
	server->grabbed_toplevel = toplevel;
	server->cursor_mode = mode;
	shale_gestures_cancel(server);
	shale_constraints_release(server);

	if (mode == SHALE_CURSOR_MOVE) {
		server->grab_x = server->cursor->x - toplevel->box.x;
		server->grab_y = server->cursor->y - toplevel->box.y;
	} else {
		struct wlr_box box = toplevel->box;

		double border_x = box.x;
		double border_y = box.y;
		if (edges & WLR_EDGE_RIGHT) {
			border_x += box.width;
		}
		if (edges & WLR_EDGE_BOTTOM) {
			border_y += box.height;
		}
		server->grab_x = server->cursor->x - border_x;
		server->grab_y = server->cursor->y - border_y;

		server->grab_geobox = box;

		server->resize_edges = edges;
	}
}

void shale_begin_interactive(enum shale_cursor_mode mode, struct shale_toplevel *toplevel,
			     uint32_t edges) {
	struct wlr_surface *focused = toplevel->server->seat->pointer_state.focused_surface;
	if (focused != NULL &&
	    shale_toplevel_surface(toplevel) == wlr_surface_get_root_surface(focused)) {
		begin_interactive(mode, toplevel, edges);
	}
}

void shale_client_interactive(enum shale_cursor_mode mode, struct shale_toplevel *toplevel,
			      uint32_t edges, struct wlr_seat_client *client, uint32_t serial) {
	struct shale_server *server = toplevel->server;
	if (client->seat == server->seat && shale_toplevel_subspace(toplevel) != 0 &&
	    toplevel->state == NODE_FLOATING &&
	    shale_input_claim_press(server, shale_toplevel_surface(toplevel), serial)) {
		begin_interactive(mode, toplevel, edges);
	}
}

void shale_begin_tiled_resize(struct shale_toplevel *toplevel, uint32_t edges) {
	struct shale_server *server = toplevel->server;
	shale_id cell = shale_toplevel_part(toplevel).node;
	const struct {
		uint32_t edge;
		int axis;
		enum shale_direction side;
	} sides[] = {{WLR_EDGE_LEFT, 0, SHALE_WEST},
		     {WLR_EDGE_RIGHT, 0, SHALE_EAST},
		     {WLR_EDGE_TOP, 1, SHALE_NORTH},
		     {WLR_EDGE_BOTTOM, 1, SHALE_SOUTH}};
	struct shale_tiled_resize resize = {.window = toplevel->id,
					    .monitor = window_monitor(server, toplevel->id)};
	for (size_t i = 0; i < sizeof(sides) / sizeof(sides[0]); i++) {
		shale_id id =
		    edges & sides[i].edge
			? shale_core_node_find_edge(&server->model, cell, sides[i].side, 0)
			: 0;
		if (id != 0) {
			int axis = sides[i].axis;
			resize.splits[axis] = shale_core_node_find(&server->model, id)->parent;
			resize.sides[axis] = sides[i].side;
			resize.offsets[axis] = edge_position(axis, &server->model, id) -
					       (axis == 0 ? server->cursor->x : server->cursor->y);
		}
	}
	server->tiled_resize = resize;
	if (resize.splits[0] == 0 && resize.splits[1] == 0) {
		return;
	}
	server->cursor_mode = SHALE_CURSOR_RESIZE_TILED;
	shale_gestures_cancel(server);
	shale_constraints_release(server);
}
