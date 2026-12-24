// SPDX-License-Identifier: BSD-2-Clause
#include <stdlib.h>
#include <string.h>
#include <wlr/types/wlr_foreign_toplevel_management_v1.h>
#include <wlr/xwayland.h>
#include "shale.h"

void shale_toplevel_set_minimized(struct shale_toplevel *top, bool minimized) {
	if (!top || !shale_toplevel_subspace(top) || top->minimized == minimized) {
		return;
	}
	top->minimized = minimized;
	if (top->xwayland_surface) {
		wlr_xwayland_surface_set_minimized(top->xwayland_surface, minimized);
	}
	shale_tree_set_flag(top, NODE_FLAG_HIDDEN, minimized);
	if (top->foreign_handle) {
		wlr_foreign_toplevel_handle_v1_set_minimized(top->foreign_handle, minimized);
	}
	struct shale_server *s = top->server;
	if (minimized) {
		shale_refocus(s);
	}
	shale_overview_request_rebuild(s);
	shale_output_schedule_all_frames(s);
}
/* A hidden window draws while somebody asks for it. Each asker adds 1, and takes it back at its
 * end. */
void shale_toplevel_demand(struct shale_toplevel *top, int change) {
	top->demand += change;
	shale_events_mark_window(top);
	shale_output_schedule_all_frames(top->server);
}
/* The largest size that a window of its own choice should take. */
bool shale_toplevel_update_bounds(struct shale_toplevel *top, shale_id d) {
	struct wlr_box box = shale_subspace_layout_rect(top->server, d);
	if (top->last_bounds_width == box.width && top->last_bounds_height == box.height) {
		return false;
	}
	top->last_bounds_width = box.width;
	top->last_bounds_height = box.height;
	wlr_xdg_toplevel_set_bounds(top->xdg_toplevel, box.width, box.height);
	return true;
}
bool shale_toplevel_update_window_state(struct shale_toplevel *top) {
	shale_id d = shale_toplevel_place(top);
	if (!d) {
		return false;
	}
	bool changed = false;
	struct wlr_box box = shale_subspace_layout_rect(top->server, d);
	if (top->maximized && !shale_toplevel_is_fullscreen(top)) {
		if (!shale_toplevel_is_floating(top)) {
			shale_tree_float_toplevel(top->server, top);
			changed = true;
		}
		if (memcmp(&top->box, &box, sizeof(box)) != 0) {
			shale_toplevel_apply_outer_box_immediate(top, box);
			shale_border_update(top, shale_toplevel_is_focused(top->server, top));
			changed = true;
		}
	}
	if (top->xdg_toplevel) {
		changed = shale_toplevel_update_bounds(top, d) || changed;
		bool hidden = top->minimized || !top->scene_tree->node.enabled;
		bool suspended = top->server->session_locked || (hidden && top->demand == 0);
		if (suspended != top->last_suspended) {
			top->last_suspended = suspended;
			wlr_xdg_toplevel_set_suspended(top->xdg_toplevel, suspended);
			changed = true;
		}
	}
	return changed;
}
void shale_toplevel_set_maximized(struct shale_toplevel *top, bool maximized) {
	if (!top) {
		return;
	}
	shale_events_mark_window(top);
	if (!shale_toplevel_subspace(top)) {
		top->maximized = maximized;
		return;
	}
	shale_id d = shale_toplevel_subspace(top);
	if (top->maximized != maximized) {
		if (maximized) {
			top->maximize_restore_mode = shale_toplevel_window(top)->mode;
		} else if (shale_toplevel_is_fullscreen(top)) {
			struct shale_model *model = &top->server->model;
			if (top->maximize_restore_mode != SHALE_WINDOW_FLOATING) {
				/* Its place in the tree has space again, below fullscreen. */
				shale_window_set_mode(model, top->id, top->maximize_restore_mode);
				shale_window_set_fullscreen(model, top->id, true);
			}
			shale_tree_relayout_subspace(top->server, d);
		} else if (top->maximize_restore_mode != SHALE_WINDOW_FLOATING) {
			shale_tree_tile_toplevel(top->server, top, top->maximize_restore_mode);
		} else {
			top->maximized = false; /* its client may draw less than its box again */
			shale_toplevel_apply_outer_box_immediate(top, shale_placement_box(top));
			shale_border_update(top, shale_toplevel_is_focused(top->server, top));
		}
		top->maximized = maximized;
	}
	if (top->xdg_toplevel) {
		wlr_xdg_toplevel_set_maximized(top->xdg_toplevel, maximized);
	}
	if (top->xwayland_surface) {
		wlr_xwayland_surface_set_maximized(top->xwayland_surface, maximized, maximized);
	}
	if (top->foreign_handle) {
		wlr_foreign_toplevel_handle_v1_set_maximized(top->foreign_handle, maximized);
	}
	shale_toplevel_update_window_state(top);
	shale_scene_restack(top->server);
}
/* A client maximizes only a floating window: a tiled one would leave its tile and cover the others.
 * A refused request is answered too. */
void shale_toplevel_request_maximized(struct shale_toplevel *top, bool maximized) {
	if (shale_toplevel_subspace(top) == 0) { /* asked again at the map */
		return;
	}
	bool floats = shale_toplevel_window(top)->mode == SHALE_WINDOW_FLOATING;
	shale_toplevel_set_maximized(top, maximized && floats);
}
void shale_toplevel_request_fullscreen(struct shale_toplevel *top, bool enabled,
				       struct wlr_output *output) {
	if (!top || !shale_toplevel_subspace(top)) {
		return;
	}
	struct shale_server *s = top->server;
	if (enabled && output) {
		shale_for_each_monitor(m, s) {
			const struct shale_output *shown = shale_monitor_output(s, m);
			if (!shown || shown->wlr_output != output) {
				continue;
			}
			shale_tree_move_toplevel_to_subspace(s, top,
							     shale_placement_open_blank(s, m));
			break;
		}
	}
	shale_tree_set_fullscreen(s, top, enabled);
	shale_refocus(s); /* the keyboard goes along with the focused window */
	shale_toplevel_update_window_state(top);
	shale_foreign_toplevel_update(top);
}
