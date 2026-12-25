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
		shale_floating_set_box(
		    toplevel, shale_placement_move(toplevel, (struct wlr_box){.x = x, .y = y}));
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
		shale_floating_set_box(toplevel,
				       (struct wlr_box){new_left, new_top, new_width, new_height});
		shale_floating_update_subspace(toplevel);
		shale_border_update(toplevel, shale_toplevel_is_focused(server, toplevel));
	}
}

static shale_id window_monitor(const struct shale_server *server, shale_id window) {
	return server->model.now.windows[shale_id_row(window)].monitor;
}

/* Where that side of a window on a canvas is, without its gap. */
static int canvas_side(const struct shale_toplevel *toplevel, enum shale_direction side) {
	const struct shale_box box =
	    shale_part_box(&toplevel->server->model, shale_toplevel_part(toplevel));
	return side == SHALE_WEST    ? box.x
	       : side == SHALE_NORTH ? box.y
	       : side == SHALE_EAST  ? box.x + box.width
				     : box.y + box.height;
}

static void process_tiled_resize(struct shale_server *server) {
	const struct shale_tiled_resize *resize = &server->tiled_resize;
	const struct shale_window *window = shale_window_find(&server->model, resize->window);
	if (window == NULL || window->mode == SHALE_WINDOW_FLOATING || window->fullscreen != 0 ||
	    window->maximized != 0) {
		return; /* it left the tree during the resize */
	}
	if (window_monitor(server, resize->window) != resize->monitor) {
		/* An unplug put the pointer somewhere else too. */
		server->tiled_resize = (struct shale_tiled_resize){0};
		return;
	}
	const struct shale_toplevel *toplevel = shale_placement_window(server, resize->window);
	bool canvas = shale_subspace_is_canvas(server, window->subspace);
	for (int i = 0; i < 2 && canvas; i++) {
		enum shale_direction side = resize->sides[i];
		if (resize->holds[i]) {
			double pointer = i == 0 ? server->cursor->x : server->cursor->y;
			int by =
			    (int)lround(pointer + resize->offsets[i]) - canvas_side(toplevel, side);
			shale_window_move_side(&server->model, resize->window, side,
					       side == SHALE_WEST || side == SHALE_NORTH ? -by
											 : by);
		}
	}
	for (int i = 0; i < 2 && !canvas; i++) {
		shale_id edge = resize->holds[i]
				    ? shale_node_find_edge(&server->model, window->node,
							   resize->sides[i], resize->splits[i])
				    : 0;
		if (edge != 0) {
			double pointer = i == 0 ? server->cursor->x : server->cursor->y;
			int target = (int)lround(pointer + resize->offsets[i]);
			shale_node_move_edge(&server->model, edge, i == 1,
					     target -
						 shale_node_edge(&server->model, edge, i == 1));
		}
	}
	shale_tree_relayout_subspace(server, shale_toplevel_subspace(toplevel));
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

/* Its own box is smaller, and one that moves comes to the pointer. */
static void take_from_maximized(struct shale_toplevel *toplevel, bool moves) {
	const struct wlr_box was = toplevel->box;
	if (!shale_toplevel_is_maximized(toplevel)) {
		return;
	}
	shale_toplevel_set_maximized(toplevel, false);
	if (moves) {
		const struct wlr_cursor *cursor = toplevel->server->cursor;
		struct wlr_box box = toplevel->given;
		box.x = (int)(cursor->x - (cursor->x - was.x) * box.width / was.width);
		box.y = (int)(cursor->y - (cursor->y - was.y) * box.height / was.height);
		shale_floating_set_box(toplevel, box);
	}
}

static void begin_interactive(enum shale_cursor_mode mode, struct shale_toplevel *toplevel,
			      uint32_t edges) {
	struct shale_server *server = toplevel->server;
	if (server->session_locked) {
		return;
	}
	take_from_maximized(toplevel, mode == SHALE_CURSOR_MOVE);
	server->grabbed_toplevel = toplevel;
	server->cursor_mode = mode;
	shale_gestures_cancel(server);
	shale_constraints_release(server);

	if (mode == SHALE_CURSOR_MOVE) {
		server->grab_x = server->cursor->x - toplevel->box.x;
		server->grab_y = server->cursor->y - toplevel->box.y;
	} else {
		struct wlr_box box = shale_placement_start_resize(toplevel, edges, true);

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
	if (client->seat == server->seat && shale_toplevel_is_floating(toplevel) &&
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
	bool canvas = shale_subspace_is_canvas(server, shale_toplevel_subspace(toplevel));
	for (size_t i = 0; i < sizeof(sides) / sizeof(sides[0]); i++) {
		int axis = sides[i].axis;
		if (canvas && (edges & sides[i].edge)) {
			resize.holds[axis] = true;
			resize.sides[axis] = sides[i].side;
			resize.offsets[axis] = canvas_side(toplevel, sides[i].side) -
					       (axis == 0 ? server->cursor->x : server->cursor->y);
			continue;
		}
		shale_id id = edges & sides[i].edge
				  ? shale_node_find_edge(&server->model, cell, sides[i].side, 0)
				  : 0;
		if (id != 0) {
			resize.holds[axis] = true;
			resize.splits[axis] = shale_node_find(&server->model, id)->parent;
			resize.sides[axis] = sides[i].side;
			resize.offsets[axis] = shale_node_edge(&server->model, id, axis == 1) -
					       (axis == 0 ? server->cursor->x : server->cursor->y);
		}
	}
	server->tiled_resize = resize;
	if (!resize.holds[0] && !resize.holds[1]) {
		return;
	}
	server->cursor_mode = SHALE_CURSOR_RESIZE_TILED;
	shale_gestures_cancel(server);
	shale_constraints_release(server);
}
