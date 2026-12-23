// SPDX-License-Identifier: BSD-2-Clause
#include <stdlib.h>
#include <string.h>
#include <wlr/types/wlr_foreign_toplevel_management_v1.h>
#include "shale.h"

struct shale_desktop *shale_toplevel_desktop(struct shale_toplevel *top) {
	return top->floating_entry ? top->floating_entry->desktop
				   : shale_node_owning_desktop(top->server, top->node);
}
void shale_toplevel_set_minimized(struct shale_toplevel *top, bool minimized) {
	if (!top || !top->node || top->minimized == minimized) {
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
		shale_focus_fallback(s, top);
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
bool shale_toplevel_update_window_state(struct shale_toplevel *top) {
	if (!top->node) {
		return false;
	}
	struct shale_desktop *d = shale_toplevel_desktop(top);
	if (!d || !d->monitor) {
		return false;
	}
	bool changed = false;
	struct wlr_box box = shale_desktop_layout_rect(d);
	if (top->maximized && top->node->state != NODE_FULLSCREEN) {
		if (!top->floating_entry) {
			shale_tree_float_toplevel(top->server, top);
			changed = true;
		}
		if (memcmp(&top->node->rectangle, &box, sizeof(box)) != 0) {
			shale_toplevel_apply_outer_box_immediate(top, box);
			shale_border_update(top, shale_toplevel_is_focused(top->server, top));
			changed = true;
		}
	}
	if (top->xdg_toplevel) {
		if (top->last_bounds_width != box.width || top->last_bounds_height != box.height) {
			top->last_bounds_width = box.width;
			top->last_bounds_height = box.height;
			wlr_xdg_toplevel_set_bounds(top->xdg_toplevel, box.width, box.height);
			changed = true;
		}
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
	if (!top->node) {
		top->maximized = maximized;
		return;
	}
	struct shale_node *node = top->node;
	struct shale_desktop *d = shale_toplevel_desktop(top);
	if (top->maximized != maximized) {
		if (maximized) {
			top->maximize_restore_state =
			    node->state == NODE_FULLSCREEN
				? (node->fullscreen_from_tiled ? NODE_TILED : NODE_FLOATING)
				: node->state;
			top->maximize_restore_box =
			    node->state == NODE_FULLSCREEN ? node->saved_geometry : node->rectangle;
		} else if (node->state == NODE_FULLSCREEN) {
			node->saved_geometry = top->maximize_restore_box;
			node->fullscreen_from_tiled =
			    top->maximize_restore_state == NODE_TILED ||
			    top->maximize_restore_state == NODE_PSEUDO_TILED;
			if (d) { /* its place has space again */
				shale_tree_relayout_monitor(top->server, d->monitor);
			}
		} else if (d && (top->maximize_restore_state == NODE_TILED ||
				 top->maximize_restore_state == NODE_PSEUDO_TILED)) {
			if (top->floating_entry) {
				wl_list_remove(&top->floating_entry->link);
				free(top->floating_entry);
				top->floating_entry = NULL;
			}
			node->state = top->maximize_restore_state;
			shale_tree_reattach_toplevel_on_desktop(top->server, top, d);
			shale_tree_relayout_monitor(top->server, d->monitor);
		} else {
			shale_toplevel_apply_outer_box_immediate(top, top->maximize_restore_box);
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
	struct shale_node *n = top->node;
	if (n == NULL) { /* asked again at the map */
		return;
	}
	bool floats =
	    n->state == NODE_FLOATING || (n->state == NODE_FULLSCREEN && !n->fullscreen_from_tiled);
	shale_toplevel_set_maximized(top, maximized && floats);
}
void shale_toplevel_request_fullscreen(struct shale_toplevel *top, bool enabled,
				       struct wlr_output *output) {
	if (!top || !top->node) {
		return;
	}
	struct shale_server *s = top->server;
	if (enabled && output) {
		for (struct shale_monitor *m = s->mon_head; m; m = m->next) {
			if (!m->output || m->output->wlr_output != output || !m->desk) {
				continue;
			}
			if (top->floating_entry) {
				struct shale_desktop *old = top->floating_entry->desktop;
				int dx = old && old->monitor
					     ? m->rectangle.x - old->monitor->rectangle.x
					     : 0;
				int dy = old && old->monitor
					     ? m->rectangle.y - old->monitor->rectangle.y
					     : 0;
				top->floating_entry->desktop = m->desk;
				shale_events_mark_window(top);
				shale_tree_drop_places(s, NULL);
				if (top->node->state == NODE_FULLSCREEN) {
					top->node->saved_geometry.x += dx;
					top->node->saved_geometry.y += dy;
				} else {
					struct wlr_box box = top->node->rectangle;
					box.x += dx;
					box.y += dy;
					shale_toplevel_apply_outer_box_immediate(top, box);
				}
			} else {
				shale_tree_move_toplevel_to_desktop(s, top, m->desk);
			}
			if (top->node->state == NODE_FULLSCREEN) {
				shale_toplevel_apply_outer_box_immediate(
				    top, shale_desktop_full_rect(m->desk));
			}
			break;
		}
	}
	shale_tree_set_fullscreen(s, top, enabled);
	shale_toplevel_update_window_state(top);
	shale_foreign_toplevel_update(top);
}
