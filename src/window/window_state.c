// SPDX-License-Identifier: BSD-2-Clause
#include <stdlib.h>
#include <string.h>
#include <wlr/types/wlr_foreign_toplevel_management_v1.h>
#include <wlr/xwayland.h>
#include "shale.h"

void shale_toplevel_set_minimized(struct shale_toplevel *top, bool minimized) {
	if (!shale_toplevel_subspace(top) || top->minimized == minimized) {
		return;
	}
	top->minimized = minimized;
	if (top->xwayland_surface) {
		wlr_xwayland_surface_set_minimized(top->xwayland_surface, minimized);
	}
	shale_tree_set_flag(top, SHALE_WINDOW_FLAG_MINIMIZED, minimized);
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
	shale_events_changed_window(top);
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
	bool changed = shale_toplevel_tell_maximized(top);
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
/* Each call gets an answer from wlroots, also with the same state. */
static void answer_maximized(struct shale_toplevel *top) {
	bool maximized = shale_toplevel_is_maximized(top);
	top->told_maximized = maximized;
	if (top->xdg_toplevel) {
		wlr_xdg_toplevel_set_maximized(top->xdg_toplevel, maximized);
	}
	if (top->xwayland_surface) {
		wlr_xwayland_surface_set_maximized(top->xwayland_surface, maximized, maximized);
	}
}
bool shale_toplevel_tell_maximized(struct shale_toplevel *top) {
	if (top->told_maximized == shale_toplevel_is_maximized(top)) {
		return false;
	}
	answer_maximized(top);
	return true;
}
void shale_toplevel_set_maximized(struct shale_toplevel *top, bool maximized) {
	if (!shale_toplevel_subspace(top)) {
		return;
	}
	shale_events_changed_window(top);
	if (shale_window_set_maximized(&top->server->model, top->id, maximized)) {
		shale_placement_relayout(top->server);
	}
	answer_maximized(top);
}
struct shale_window shale_toplevel_end_maximized(struct shale_toplevel *top) {
	struct shale_toplevel *other;
	wl_list_for_each(other, &top->server->capture_toplevels, capture_link) {
		bool hides = shale_toplevel_is_behind(top) && shale_toplevel_is_tiled(other) &&
			     shale_toplevel_place(other) == shale_toplevel_place(top);
		if ((other == top || hides) && shale_toplevel_is_maximized(other)) {
			const struct shale_window before =
			    *shale_window_find(&top->server->model, other->id);
			shale_toplevel_set_maximized(other, false);
			return before;
		}
	}
	return (struct shale_window){0};
}
void shale_toplevel_restore_maximized(struct shale_server *server,
				      const struct shale_window *before) {
	struct shale_toplevel *top = shale_placement_window(server, before->id);
	if (top == NULL) {
		return;
	}
	shale_events_changed_window(top);
	shale_window_restore_maximized(&server->model, before);
	shale_placement_relayout(server);
	answer_maximized(top);
}
/* Firefox asks for it before it opens, as it closed. A refused request is answered too. */
void shale_toplevel_request_maximized(struct shale_toplevel *top, bool maximized) {
	if (shale_toplevel_subspace(top) == 0) { /* asked again at the map */
		return;
	}
	struct shale_server *server = top->server;
	bool pressed = shale_input_user_acted(server) && shale_toplevel_is_focused(server, top) &&
		       server->user_actions != top->opened.actions;
	if (maximized && !pressed && shale_toplevel_window(top)->state != SHALE_WINDOW_FLOATING) {
		answer_maximized(top);
	} else {
		shale_toplevel_set_maximized(top, maximized);
	}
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
