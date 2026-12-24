// SPDX-License-Identifier: BSD-2-Clause
/* gestures.follow: a swipe to the side pulls the next workspace in. The windows of both slide by
 * the same way, on top of each other movement that they have. For all but the picture the workspace
 * changes at the end, as with a command: the stream, the focus and the bars. A row of columns that
 * goes on at that side moves first, and then the workspace stays. */
#include <math.h>

#include "shale.h"
#include "render/fx/scene.h"

/* The first one after or before the shown ones. After the last one comes one that is not open yet,
 * and then none: the fingers do not go around, as they go one way. */
static shale_id find_target(struct shale_server *server, bool forward) {
	shale_id d = shale_monitor_subspace(server, server->mon);
	do {
		d = shale_subspace_neighbour(server, d, forward);
	} while (d != 0 && shale_subspace_shown(server, d));
	return d;
}

/* shale shows all parts of a workspace at once, so also those on other monitors come in. */
static bool comes_in(const struct shale_server *server, shale_id d, shale_id target) {
	return target != 0 && shale_monitor_live(server, shale_subspace_monitor(server, d)) &&
	       !shale_subspace_shown(server, d) &&
	       shale_subspace_workspace(server, d) == shale_subspace_workspace(server, target);
}

/* NOLINTNEXTLINE(bugprone-easily-swappable-parameters) */
static bool leaves(struct shale_server *server, shale_id d, shale_id target) {
	bool replaced = shale_subspace_monitor(server, d) == server->workspace_swipe.monitor;
	shale_for_each_subspace(o, server, shale_subspace_monitor(server, d)) {
		replaced |= comes_in(server, o, target);
	}
	return replaced && shale_subspace_shown(server, d);
}

static bool is_drawn(struct shale_toplevel *top) {
	return shale_toplevel_subspace(top) != 0 && shale_toplevel_drawn(top);
}

/* `way`: to the side that the fingers go to. */
static void slide_by(struct shale_toplevel *top, bool active, bool comes, double way) {
	if (comes != top->slide.comes_in) {
		shale_toplevel_set_enabled(top, comes || is_drawn(top));
	}
	top->slide.comes_in = comes;
	top->slide.active = active;
	bool forward = top->server->workspace_swipe.forward;
	shale_toplevel_set_slide(top, active ? (int)lround(forward ? -way : way) : 0);
}

/* How far the row of a tile goes to that side until its column is in view. 0: it is, or it lies at
 * the other side. */
static int way_to(const struct shale_toplevel *top, bool forward) {
	const struct shale_model *model = &top->server->model;
	bool shows = shale_toplevel_is_tiled(top) && !shale_toplevel_is_hidden(top);
	shale_id column = shows ? shale_node_column(model, top->id) : 0;
	struct shale_box row, view;
	if (column == 0 ||
	    !shale_subspace_find_row(model, shale_toplevel_subspace(top), &row, &view)) {
		return 0;
	}
	const struct shale_box box = model->now.nodes[shale_id_row(column)].box;
	int way = forward ? box.x + box.width - view.x - view.width : view.x - box.x;
	return way > 0 ? way : 0;
}

/* How far the row goes to that side until its last column is in view. */
static int row_way(struct shale_server *server, shale_id d, bool forward) {
	int way = 0;
	struct shale_toplevel *top;
	wl_list_for_each(top, &server->capture_toplevels, capture_link) {
		if (shale_toplevel_subspace(top) == d) {
			way = max_int(way, way_to(top, forward));
		}
	}
	return way;
}

/* NOLINTNEXTLINE(bugprone-easily-swappable-parameters) */
static void slide_window(struct shale_toplevel *top, shale_id target, double progress) {
	struct shale_server *server = top->server;
	const struct shale_workspace_swipe *swipe = &server->workspace_swipe;
	shale_id d = shale_toplevel_subspace(top);
	if (swipe->row != 0) {
		bool moves = d == swipe->row && shale_subspace_scrolls(server, d) &&
			     shale_toplevel_is_tiled(top) && !shale_toplevel_is_hidden(top);
		slide_by(top, moves, moves && !is_drawn(top), progress * swipe->fingers.distance);
		return;
	}
	bool stays = d == 0 || shale_subspace_monitor(server, d) == 0 ||
		     (shale_toplevel_flags(top) & (NODE_FLAG_STICKY | NODE_FLAG_HIDDEN)) != 0;
	bool comes = !stays && comes_in(server, d, target);
	slide_by(top, comes || (!stays && leaves(server, d, target)), comes,
		 (comes ? progress - 1 : progress) *
		     shale_monitor_box(server, shale_subspace_monitor(server, d)).width);
}

static void slide(struct shale_server *server, double progress) {
	shale_id target = server->workspace_swipe.target;
	struct shale_toplevel *top;
	wl_list_for_each(top, &server->capture_toplevels, capture_link) {
		if (top->scene_tree != NULL) {
			slide_window(top, target, progress);
		}
	}
	shale_events_mark(server, 0); /* the popups follow at the end of the turn */
}

static void end(struct shale_server *server, bool goes) {
	struct shale_workspace_swipe *swipe = &server->workspace_swipe;
	swipe->active = false;
	if (goes) {
		shale_focus_subspace(server, swipe->target);
	}
	struct shale_toplevel *top;
	wl_list_for_each(top, &server->capture_toplevels, capture_link) {
		if (top->scene_tree != NULL && top->slide.active) {
			shale_toplevel_set_enabled(top, is_drawn(top));
		}
	}
	shale_scene_restack(server);
	shale_pointer_rebase(server);
}

/* The column that is nearest to where the row would come to rest gets the focus. The row goes there
 * from where the fingers let go, as after a command. */
static void end_row(struct shale_server *server, uint32_t time) {
	struct shale_workspace_swipe *swipe = &server->workspace_swipe;
	double rest = shale_swipe_heading(&swipe->fingers, time) * swipe->fingers.distance;
	double nearest = fabs(rest); /* it stays */
	swipe->active = false;
	struct shale_toplevel *top, *chosen = NULL;
	wl_list_for_each(top, &server->capture_toplevels, capture_link) {
		if (top->scene_tree == NULL || shale_toplevel_subspace(top) != swipe->row) {
			continue;
		}
		int way = way_to(top, swipe->forward);
		double off = fabs(way - rest);
		if (way > 0 && (off < nearest || (off == nearest && chosen != NULL &&
						  shale_toplevel_window(top)->focused >
						      shale_toplevel_window(chosen)->focused))) {
			chosen = top;
			nearest = off;
		}
		if (top->slide.active) {
			top->last_outer_box.x += top->slide.x;
			top->anim.box_from.x += top->slide.x;
			top->anim.box_to.x += top->slide.x;
			top->slide.x = 0;
			top->slide.active = top->slide.comes_in = false;
			shale_events_mark_window(top);
		}
	}
	if (chosen != NULL && shale_toplevel_show_for_focus(chosen)) {
		shale_focus_toplevel(chosen, shale_toplevel_surface(chosen));
	}
	shale_tree_relayout_monitor(server, swipe->monitor);
	shale_pointer_rebase(server);
}

void shale_workspace_swipe_stop(struct shale_server *server) {
	if (server->workspace_swipe.active) {
		end(server, false);
	}
}

void shale_workspace_swipe_finish(struct shale_server *server) {
	if (server->workspace_swipe.active && server->workspace_swipe.fingers.settle.active) {
		end(server, server->workspace_swipe.fingers.goes);
	}
}

void shale_workspace_swipe_start(struct shale_server *server, bool forward) {
	struct shale_workspace_swipe *swipe = &server->workspace_swipe;
	if (swipe->active) { /* the one before is almost at its end */
		end(server, swipe->fingers.goes);
	}
	shale_id m = server->mon;
	if (!shale_monitor_live(server, m)) {
		return;
	}
	shale_id here = shale_monitor_subspace(server, m);
	bool covered = server->model.now.monitors[shale_id_row(m)].cover != 0;
	int way = covered ? 0 : row_way(server, here, forward);
	shale_id target = way > 0 ? 0 : find_target(server, forward);
	*swipe = (struct shale_workspace_swipe){
	    .active = true,
	    .forward = forward,
	    .cuts = wl_list_length(&server->outputs) > 1,
	    .monitor = m,
	    .target = target,
	    .row = way > 0 ? here : 0,
	    .fingers = {.distance = way > 0 ? way : shale_monitor_box(server, m).width,
			.open = way > 0 || target != 0},
	};
	slide(server, 0);
	shale_scene_restack(server);
}

void shale_workspace_swipe_move(struct shale_server *server, double dx, uint32_t time) {
	struct shale_workspace_swipe *swipe = &server->workspace_swipe;
	if (swipe->active && !swipe->fingers.settle.active) {
		shale_swipe_move(&swipe->fingers, swipe->forward ? -dx : dx, time);
		shale_animation_kick(server);
	}
}

void shale_workspace_swipe_release(struct shale_server *server, uint32_t time) {
	struct shale_workspace_swipe *swipe = &server->workspace_swipe;
	if (!swipe->active || swipe->fingers.settle.active) {
		return;
	}
	if (swipe->row != 0) {
		end_row(server, time);
		return;
	}
	const char *profile = shale_config_get(server, "animation.profile");
	const struct shale_anim_kind_spec *show =
	    shale_anim_profile_resolve_kind(server, profile, SHALE_ANIM_KIND_SHOW);
	shale_swipe_release(&swipe->fingers, time, shale_now_msec());
	if (show->duration_ms == 0) {
		shale_workspace_swipe_finish(server);
	}
	shale_animation_kick(server);
}

bool shale_workspace_swipe_tick(struct shale_server *server, uint32_t now) {
	struct shale_workspace_swipe *swipe = &server->workspace_swipe;
	if (!swipe->active) {
		return false;
	}
	bool settles = shale_swipe_settles(&swipe->fingers, now);
	if (swipe->fingers.settle.active && !settles) {
		end(server, swipe->fingers.goes);
	} else {
		slide(server, shale_swipe_progress(&swipe->fingers, now));
	}
	return settles;
}
