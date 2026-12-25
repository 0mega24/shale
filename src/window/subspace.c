// SPDX-License-Identifier: BSD-2-Clause
/* Questions about a subspace, and the commands on one: show, focus, swap. */
#include <stdio.h>

#include "shale.h"

shale_id shale_subspace_next(const struct shale_server *server, shale_id m, shale_id after,
			     bool forward) {
	return shale_subspace_next_on(&server->model, m, after, forward);
}

shale_id shale_focused_subspace(struct shale_server *server) {
	const struct shale_arrangement *now = &server->model.now;
	return now->focus_monitor != 0 ? shale_monitor_subspace(server, server->mon)
				       : now->focus_subspace;
}

bool shale_subspace_shown(const struct shale_server *server, shale_id d) {
	return shale_subspace_find(&server->model, d) != NULL &&
	       server->model.now.subspaces[shale_id_row(d)].visible;
}

bool shale_toplevel_workspace_shown(const struct shale_toplevel *toplevel) {
	const struct shale_model *model = &toplevel->server->model;
	const struct shale_subspace *subspace =
	    shale_subspace_find(model, shale_toplevel_subspace(toplevel));
	if (subspace == NULL) {
		return false;
	}
	shale_id m = model->now.windows[shale_id_row(toplevel->id)].monitor;
	return m != 0 && model->now.monitors[shale_id_row(m)].workspace == subspace->workspace;
}

shale_id shale_subspace_neighbour(struct shale_server *server, shale_id d, bool forward) {
	shale_id m = shale_subspace_monitor(server, d);
	shale_id next = d != 0 ? shale_subspace_next(server, m, d, forward) : 0;
	if (next != 0 || !forward || (d != 0 && m == 0)) {
		return next;
	}
	shale_for_each_subspace(other, server, 0) {
		if (shale_placement_is_unopened(server, other)) {
			return other;
		}
	}
	return 0;
}

shale_id shale_subspace_at(struct shale_server *server, double lx, double ly) {
	shale_id m = shale_monitor_at(server, lx, ly);
	shale_id best = shale_monitor_subspace(server, m);
	if (best == 0) {
		return 0;
	}
	struct wlr_box best_area = shale_subspace_layout_rect(server, best);
	/* The area of one without a tiled window is the whole monitor, below the other ones. */
	shale_for_each_subspace(d, server, m) {
		struct wlr_box area = shale_subspace_layout_rect(server, d);
		if (shale_subspace_shown(server, d) && wlr_box_contains_point(&area, lx, ly) &&
		    (!wlr_box_contains_point(&best_area, lx, ly) ||
		     area.width * area.height < best_area.width * best_area.height)) {
			best = d;
			best_area = area;
		}
	}
	return best;
}

/* That of core. Without a monitor it is the one that a window gets until there is one. */
static struct wlr_box area_of(const struct shale_server *server, shale_id d) {
	return shale_box_from_core(server->model.now.subspaces[shale_id_row(d)].area);
}

struct wlr_box shale_subspace_layout_rect(const struct shale_server *server, shale_id d) {
	if (shale_subspace_find(&server->model, d) == NULL) {
		return (struct wlr_box){0};
	}
	shale_id m = shale_subspace_monitor(server, d);
	bool waits = server->model.now.subspaces[shale_id_row(d)].monitor == 0;
	return waits && m != 0 ? shale_monitor_free_rect(server, m) : area_of(server, d);
}

struct wlr_box shale_subspace_full_rect(const struct shale_server *server, shale_id d) {
	if (shale_subspace_find(&server->model, d) == NULL) {
		return (struct wlr_box){0};
	}
	shale_id m = shale_subspace_monitor(server, d);
	return m != 0 ? shale_monitor_content_rect(server, m) : area_of(server, d);
}

void shale_subspace_set_visible(struct shale_server *server, shale_id d, bool visible) {
	shale_workspace_swipe_stop(server);
	shale_feedback_update(server);
	shale_for_each_part(part, server, d) {
		struct shale_toplevel *toplevel = shale_placement_window(server, part.window);
		if (toplevel != NULL) {
			shale_toplevel_set_visible(toplevel,
						   visible && !shale_toplevel_is_hidden(toplevel));
		}
	}
	struct shale_toplevel *toplevel;
	wl_list_for_each(toplevel, &server->capture_toplevels, capture_link) {
		if (shale_toplevel_subspace(toplevel) == d && !shale_toplevel_is_tiled(toplevel)) {
			shale_toplevel_set_visible(toplevel,
						   visible && !shale_toplevel_is_hidden(toplevel));
		}
	}
}

bool shale_subspace_show(struct shale_server *server, shale_id d) {
	if (d == 0) {
		return false;
	}
	bool can_open =
	    shale_monitor_live(server, server->mon) && shale_placement_is_unopened(server, d);
	/* With no monitor nobody sees the subspace: the focus stays where it is. */
	if (!shale_monitor_live(server, shale_subspace_monitor(server, d)) && !can_open) {
		return false;
	}
	/* Showing the workspace opens one part of it at most, and that can be another one. */
	shale_placement_open(server, d);
	shale_layer_forget_focus(server);
	shale_pointer_follow(server, false);
	shale_placement_focus_subspace(server, d);
	return true;
}

bool shale_focus_subspace(struct shale_server *server, shale_id d) {
	shale_workspace_swipe_finish(server); /* its end would undo this */
	bool focused = shale_subspace_shown(server, d) &&
		       server->mon == shale_subspace_monitor(server, d) &&
		       shale_focused_subspace(server) == d;
	if (!shale_subspace_show(server, d)) {
		return false;
	}
	if (focused) {
		shale_refocus(server); /* a scratchpad window can have had it; a layer keeps it */
	} else {
		shale_focus_give(server);
	}
	return true;
}

bool shale_workspace_show_all(struct shale_server *server, const char *name) {
	shale_id before = shale_focused_subspace(server);
	if (!shale_placement_show_workspace(server, name)) {
		return false;
	}
	/* The focus stays on its monitor, also when that has no part of the workspace. */
	shale_refocus_monitor(server);
	if (shale_focused_subspace(server) != before) {
		shale_layer_forget_focus(server);
		shale_focus_give(server);
	}
	return true;
}

static void redraw(struct shale_server *server, shale_id d) {
	shale_subspace_set_visible(server, d, shale_subspace_shown(server, d));
	shale_for_each_part(part, server, d) {
		shale_events_mark_window(shale_placement_window(server, part.window));
	}
	shale_tree_relayout_subspace(server, d);
}

bool shale_swap_subspaces(struct shale_server *server, shale_id a, shale_id b, char *err,
			  size_t errlen) {
	if (a == 0 || b == 0) {
		snprintf(err, errlen, "no such subspace");
		return false;
	}
	if (a == b) {
		return true;
	}
	shale_placement_open(server, a);
	shale_placement_open(server, b);
	if (!shale_subspace_swap(&server->model, a, b)) {
		snprintf(err, errlen, "both show one %s, and this would move no window in it",
			 shale_subspace_is_canvas(server, a) ? "canvas" : "row");
		return false;
	}
	struct shale_toplevel *toplevel;
	wl_list_for_each(toplevel, &server->capture_toplevels, capture_link) {
		shale_events_mark_window(toplevel);
		shale_placement_place(toplevel);
	}
	redraw(server, a);
	redraw(server, b);
	shale_refocus(server);
	return true;
}
