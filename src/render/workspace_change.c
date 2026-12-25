// SPDX-License-Identifier: BSD-2-Clause
/* gestures.follow_fingers: a swipe to the side pulls the next workspace in. The windows of both
 * slide by the same way, on top of each other movement that they have. For all but the picture the
 * workspace changes at the end, as with a command: the stream, the focus and the bars. A row of
 * columns that goes on at that side moves first, and then the workspace stays. On a canvas the
 * fingers move the view in each direction, and it stays where they let go.
 *
 * animation.workspace_change = slide: after a command the same code moves the same picture by the
 * clock. There the workspace has changed before, so the windows that leave are the hidden ones. */
#include <math.h>
#include <stdlib.h>
#include <string.h>

#include "shale.h"
#include "render/fx/scene.h"

/* The first one after or before the shown ones. After the last one comes one that is not open yet,
 * and then none: the fingers do not go around, as they go one way. */
static shale_id find_target(struct shale_server *server, bool forward) {
	shale_id d = shale_monitor_subspace(server, server->focused_monitor);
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

/* The workspace of the target is on this monitor at the end, and is not now. */
/* NOLINTNEXTLINE(bugprone-easily-swappable-parameters) */
static bool gets_next(struct shale_server *server, shale_id m, shale_id target) {
	shale_for_each_subspace(d, server, m) {
		if (comes_in(server, d, target)) {
			return true;
		}
	}
	return false;
}

/* Where the window slides. A row that is on another monitor goes on here once its workspace comes:
 * then its columns beside that one are here. */
static shale_id monitor_of(const struct shale_toplevel *top, shale_id target) {
	const struct shale_server *server = top->server;
	const struct wlr_box here = shale_monitor_box(server, server->workspace_change.monitor);
	struct wlr_box part;
	bool joins = target != 0 && shale_toplevel_out_of_view(top) &&
		     shale_subspace_workspace(server, shale_toplevel_subspace(top)) ==
			 shale_subspace_workspace(server, target) &&
		     wlr_box_intersection(&part, &top->box, &here);
	return joins ? server->workspace_change.monitor : shale_toplevel_monitor(server, top);
}

static bool is_drawn(struct shale_toplevel *top) {
	return shale_toplevel_subspace(top) != 0 && shale_toplevel_drawn(top);
}

static void slide_by(struct shale_toplevel *top, bool active, bool comes, struct shale_ipoint by) {
	if (comes != top->slide.comes_in) {
		shale_toplevel_set_enabled(top, comes || is_drawn(top));
	}
	top->slide.comes_in = comes;
	top->slide.active = active;
	shale_toplevel_set_slide(top, active ? by.x : 0, active ? by.y : 0);
}

/* `way`: to the side that the fingers go to. */
static struct shale_ipoint sideways(const struct shale_server *server, double way) {
	return (struct shale_ipoint){
	    .x = (int)lround(server->workspace_change.forward ? -way : way)};
}

static struct shale_ipoint panned(const struct shale_workspace_change *swipe) {
	return (struct shale_ipoint){(int)lround(swipe->x), (int)lround(swipe->y)};
}

/* A window that is out of view shows once the fingers bring it in. */
static bool is_reached(const struct shale_toplevel *top, struct shale_ipoint by) {
	struct wlr_box box = top->box;
	const struct wlr_box area = shale_subspace_layout_rect(
	    top->server,
	    shale_subspace_find_beside(&top->server->model, shale_toplevel_subspace(top),
				       top->slide.monitor));
	box.x += by.x;
	box.y += by.y;
	return wlr_box_intersection(&box, &box, &area);
}

/* How far the row of a tile goes to that side until its column is in view. 0: it is, or it lies at
 * the other side. */
static int way_to(const struct shale_toplevel *top, bool forward) {
	const struct shale_model *model = &top->server->model;
	bool shows = shale_toplevel_is_tiled(top) && !shale_toplevel_is_minimized(top);
	shale_id column = shows ? shale_node_column(model, top->id) : 0;
	struct shale_box row, view;
	if (column == 0 ||
	    !shale_subspace_find_pan(model, shale_toplevel_subspace(top), &row, &view)) {
		return 0;
	}
	const struct shale_node_place *place = &model->now.nodes[shale_id_row(column)];
	int way = forward ? place->along + place->box.width - view.width : -place->along;
	return way > 0 ? way : 0;
}

/* How far the row goes to that side until its last column is in view. */
static int row_way(struct shale_server *server, shale_id d, bool forward) {
	int way = 0;
	struct shale_toplevel *top;
	wl_list_for_each(top, &server->capture_toplevels, capture_link) {
		if (shale_subspace_shares_row(&server->model, d, shale_toplevel_subspace(top))) {
			way = max_int(way, way_to(top, forward));
		}
	}
	return way;
}

/* It goes along the row or the canvas, from one monitor to the next one. */
static int along_span(struct shale_toplevel *top, int by) {
	const struct shale_model *model = &top->server->model;
	const int from = shale_span_find_place(model, top->id, 0, &top->slide.monitor);
	return shale_span_find_place(model, top->id, by, &top->slide.monitor) - from;
}

/* NOLINTNEXTLINE(bugprone-easily-swappable-parameters) */
static void slide_window(struct shale_toplevel *top, shale_id target, double progress) {
	struct shale_server *server = top->server;
	const struct shale_workspace_change *swipe = &server->workspace_change;
	shale_id d = shale_toplevel_subspace(top);
	top->slide.monitor = shale_toplevel_monitor(server, top);
	if (swipe->row != 0) {
		bool moves = shale_subspace_shares_row(&server->model, d, swipe->row) &&
			     shale_subspace_pans(server, d) && shale_toplevel_is_tiled(top) &&
			     !shale_toplevel_is_minimized(top);
		struct shale_ipoint by = panned(swipe);
		if (moves) {
			by.x = along_span(
			    top, swipe->pans
				     ? by.x
				     : sideways(server, progress * swipe->fingers.distance).x);
		}
		bool comes = moves && !is_drawn(top) && (!swipe->pans || is_reached(top, by));
		slide_by(top, moves, comes, by);
		return;
	}
	const shale_id m = top->slide.monitor = monitor_of(top, target);
	bool stays = d == 0 || m == 0 ||
		     (shale_toplevel_flags(top) &
		      (SHALE_WINDOW_FLAG_STICKY | SHALE_WINDOW_FLAG_MINIMIZED)) != 0;
	bool changes = !stays && (m == swipe->monitor || gets_next(server, m, target));
	bool comes =
	    !stays && gets_next(server, m, target) &&
	    shale_subspace_workspace(server, d) == shale_subspace_workspace(server, target);
	bool leaves = changes && shale_toplevel_workspace_shown(top);
	double way = (comes ? progress - 1 : progress) * shale_monitor_box(server, m).width;
	slide_by(top, comes || leaves, comes, sideways(server, way));
}

static void slide(struct shale_server *server, double progress) {
	shale_id target = server->workspace_change.target;
	bool by_command = server->workspace_change.by_command;
	struct shale_toplevel *top;
	wl_list_for_each(top, &server->capture_toplevels, capture_link) {
		if (by_command && top->slide.active) {
			int x = top->slide.from + (int)lround(top->slide.way * progress);
			shale_toplevel_set_slide(top, x, 0);
		} else if (!by_command && top->scene_tree != NULL) {
			slide_window(top, target, progress);
		}
	}
	shale_events_changed(server, 0); /* the popups follow at the end of the turn */
}

static void end(struct shale_server *server, bool goes) {
	struct shale_workspace_change *swipe = &server->workspace_change;
	swipe->active = false;
	if (goes && !swipe->by_command) {
		swipe->lands = true;
		shale_focus_subspace(server, swipe->target);
		swipe->lands = false;
	}
	struct shale_toplevel *top;
	wl_list_for_each(top, &server->capture_toplevels, capture_link) {
		if (top->scene_tree != NULL && top->slide.active) {
			shale_toplevel_set_enabled(top, is_drawn(top));
		}
	}
	shale_scene_restack(server);
	shale_pointer_schedule_lookup(server);
}

/* The window stays where the fingers let go of it. The caller says what place that is. */
static struct shale_ipoint end_slide(struct shale_toplevel *top) {
	const struct shale_ipoint slide = {top->slide.x, top->slide.y};
	top->slide.x = top->slide.y = 0;
	top->slide.active = top->slide.comes_in = false;
	shale_events_changed_window(top);
	return slide;
}

static void end_pan(struct shale_server *server) {
	struct shale_workspace_change *swipe = &server->workspace_change;
	const struct shale_ipoint by = panned(swipe);
	swipe->active = false;
	struct shale_toplevel *top;
	wl_list_for_each(top, &server->capture_toplevels, capture_link) {
		if (top->scene_tree != NULL && top->slide.active) {
			end_slide(top);
		}
	}
	if (!shale_tree_move_view(server, swipe->row, (struct shale_ipoint){-by.x, -by.y}, true)) {
		shale_tree_relayout_monitor(server, swipe->monitor);
	}
	shale_pointer_schedule_lookup(server);
}

/* The column that is nearest to where the row would come to rest gets the focus. The row goes there
 * from where the fingers let go, as after a command. */
static void end_row(struct shale_server *server, uint32_t time) {
	struct shale_workspace_change *swipe = &server->workspace_change;
	double rest = shale_swipe_heading(&swipe->fingers, time) * swipe->fingers.distance;
	double nearest = fabs(rest); /* it stays */
	swipe->active = false;
	struct shale_toplevel *top, *chosen = NULL;
	wl_list_for_each(top, &server->capture_toplevels, capture_link) {
		if (top->scene_tree == NULL ||
		    !shale_subspace_shares_row(&server->model, swipe->row,
					       shale_toplevel_subspace(top))) {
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
			shale_toplevel_shift(top, end_slide(top));
		}
	}
	if (chosen != NULL && shale_toplevel_show_for_focus(chosen)) {
		shale_focus_toplevel_by_swipe(chosen);
	}
	shale_tree_relayout_monitor(server, swipe->monitor);
	shale_pointer_schedule_lookup(server);
}

void shale_workspace_change_stop(struct shale_server *server) {
	if (server->workspace_change.active) {
		end(server, false);
	}
}

void shale_workspace_change_finish(struct shale_server *server) {
	const struct shale_workspace_change *swipe = &server->workspace_change;
	if (swipe->active && !swipe->by_command && swipe->fingers.settle.active) {
		end(server, swipe->fingers.goes);
	}
}

void shale_workspace_change_land(struct shale_server *server) {
	if (server->workspace_change.by_command) {
		shale_workspace_change_stop(server);
	}
}

static enum shale_workspace_effect find_effect(struct shale_server *server) {
	const char *effect = shale_config_get(server, "animation.workspace_change");
	if (server->workspace_change.lands || server->session_locked ||
	    server->overview.phase != SHALE_OVERVIEW_HIDDEN ||
	    server->model.now.focus_monitor == 0 ||
	    shale_workspace_show_spec(server)->duration_ms == 0) {
		return SHALE_WORKSPACE_PLAIN;
	}
	return strcmp(effect, "slide") == 0  ? SHALE_WORKSPACE_SLIDE
	       : strcmp(effect, "fade") == 0 ? SHALE_WORKSPACE_FADE
					     : SHALE_WORKSPACE_PLAIN;
}

void shale_workspace_change_before(struct shale_server *server, bool animates) {
	struct shale_workspace_change *swipe = &server->workspace_change;
	swipe->changes = animates ? find_effect(server) : SHALE_WORKSPACE_PLAIN;
	if (swipe->changes != SHALE_WORKSPACE_SLIDE || !swipe->by_command) {
		shale_workspace_change_stop(server);
	}
	if (swipe->changes != SHALE_WORKSPACE_SLIDE) {
		return;
	}
	/* The new slide goes on from the picture of the one before. */
	swipe->fingers.speed =
	    swipe->active ? shale_swipe_settle_speed(&swipe->fingers, shale_now_msec()) : 0;
	swipe->active = false;
	struct shale_toplevel *top;
	wl_list_for_each(top, &server->capture_toplevels, capture_link) {
		top->slide.seen = top->scene_tree != NULL && top->scene_tree->node.enabled;
		top->slide.moved = top->slide.active;
		top->slide.from = top->slide.x;
		top->slide.active = false;
	}
}

/* Whether the monitor with the focus, or else the first that changed, goes to a later workspace. */
static bool goes_forward(struct shale_server *server) {
	struct shale_output *output, *leads = NULL;
	wl_list_for_each(output, &server->outputs, link) {
		if (output->monitor != 0 &&
		    shale_monitor_subspace(server, output->monitor) != output->showed &&
		    (leads == NULL || output->monitor == server->model.now.focus_monitor)) {
			leads = output;
		}
	}
	shale_id d = leads != NULL ? shale_monitor_subspace(server, leads->monitor) : 0;
	while (d != 0) {
		d = shale_subspace_neighbour(server, d, true);
		if (d != 0 && d == leads->showed) {
			return false;
		}
	}
	return true;
}

static bool slides_on(const struct shale_toplevel *top, shale_id m) {
	return top->scene_tree != NULL && shale_toplevel_subspace(top) != 0 &&
	       top->slide.monitor == m &&
	       (shale_toplevel_flags(top) & SHALE_WINDOW_FLAG_STICKY) == 0;
}

/* Where the workspace that the monitor shows now begins its slide: where it is in the picture, or
 * else beside all that is. */
static int find_start(struct shale_server *server, shale_id m, bool forward) {
	int width = shale_monitor_box(server, m).width, edge = 0;
	bool changed = false;
	struct shale_toplevel *top;
	wl_list_for_each(top, &server->capture_toplevels, capture_link) {
		if (!slides_on(top, m)) {
			continue;
		}
		if (is_drawn(top) && top->slide.moved) {
			return top->slide.from;
		}
		changed |= is_drawn(top) ? !top->slide.seen : top->slide.comes_in;
		if (top->slide.seen && abs(top->slide.from) < width) {
			edge = forward ? max_int(edge, top->slide.from)
				       : min_int(edge, top->slide.from);
		}
	}
	return changed ? edge + (forward ? width : -width) : 0;
}

/* A window that is there already, as one that the user takes along, stays. */
static void plan_window(struct shale_toplevel *top, int start) {
	bool drawn = is_drawn(top);
	const int width = shale_monitor_box(top->server, top->slide.monitor).width;
	if (drawn && !top->slide.seen) {
		top->slide.from = start;
	}
	top->slide.way = drawn ? -top->slide.from : -start;
	top->slide.comes_in = !drawn && top->slide.comes_in;
	bool seen = abs(top->slide.from) < width;
	top->slide.active = drawn ? top->slide.way != 0 : top->slide.comes_in && seen;
}

/* The speed of the monitor before, as a part of its new way in a ms. */
static double plan_monitor(struct shale_server *server, shale_id m, bool forward) {
	int start = find_start(server, m, forward), before = 0;
	struct shale_toplevel *top;
	wl_list_for_each(top, &server->capture_toplevels, capture_link) {
		if (slides_on(top, m)) {
			before = top->slide.moved ? top->slide.way : before;
			plan_window(top, start);
		}
	}
	return start != 0 ? server->workspace_change.fingers.speed * before / -start : 0;
}

/* The windows that do not slide are at their places, or hidden. True: some do. */
static bool settle_others(struct shale_server *server) {
	bool slides = false;
	struct shale_toplevel *top;
	wl_list_for_each(top, &server->capture_toplevels, capture_link) {
		slides |= top->slide.active;
		if (!top->slide.active && (top->slide.moved || top->slide.comes_in)) {
			top->slide.active = true; /* this takes its slide back */
			shale_toplevel_set_enabled(top, is_drawn(top));
		}
	}
	return slides;
}

static void start_slide(struct shale_server *server) {
	struct shale_workspace_change *swipe = &server->workspace_change;
	bool forward = goes_forward(server);
	shale_id focused =
	    server->model.now.focus_monitor; /* server->focused_monitor follows later */
	double speed = 0;
	struct shale_toplevel *top;
	wl_list_for_each(top, &server->capture_toplevels, capture_link) {
		top->slide.monitor = top->slide.leaves != 0 ? top->slide.leaves
							    : shale_toplevel_monitor(server, top);
	}
	struct shale_output *output;
	wl_list_for_each(output, &server->outputs, link) {
		if (output->monitor != 0) {
			double was = plan_monitor(server, output->monitor, forward);
			speed = output->monitor == focused || speed == 0 ? was : speed;
		}
	}
	if (!settle_others(server)) {
		return;
	}
	*swipe = (struct shale_workspace_change){
	    .active = true,
	    .by_command = true,
	    .cuts = wl_list_length(&server->outputs) > 1,
	    .fingers = {.distance = 1, .open = true, .goes = true},
	};
	shale_swipe_settle(&swipe->fingers, speed, shale_workspace_show_spec(server)->duration_ms,
			   shale_now_msec());
	slide(server, 0);
	shale_scene_restack(server);
	shale_animation_schedule(server);
}

void shale_workspace_change_after(struct shale_server *server) {
	bool slides = server->workspace_change.changes == SHALE_WORKSPACE_SLIDE;
	server->workspace_change.changes = SHALE_WORKSPACE_PLAIN;
	if (slides) {
		start_slide(server);
	}
	struct shale_output *output;
	wl_list_for_each(output, &server->outputs, link) {
		output->showed =
		    output->monitor != 0 ? shale_monitor_subspace(server, output->monitor) : 0;
	}
}

/* A fullscreen or maximized window is in front of the row. */
static bool is_filled(const struct shale_server *server, shale_id m) {
	const struct shale_monitor_place *place = &server->model.now.monitors[shale_id_row(m)];
	return place->cover != 0 || place->filled;
}

bool shale_workspace_change_pans(const struct shale_server *server) {
	struct shale_box all, view;
	shale_id d = shale_monitor_subspace(server, server->focused_monitor);
	return shale_subspace_is_canvas(server, d) && !is_filled(server, server->focused_monitor) &&
	       shale_subspace_find_pan(&server->model, d, &all, &view);
}

void shale_workspace_change_start(struct shale_server *server, bool forward) {
	struct shale_workspace_change *swipe = &server->workspace_change;
	if (swipe->active) { /* the one before is almost at its end */
		end(server, swipe->fingers.goes);
	}
	shale_id m = server->focused_monitor;
	if (!shale_monitor_live(server, m)) {
		return;
	}
	shale_id here = shale_monitor_subspace(server, m);
	bool covered = is_filled(server, m);
	bool pans = shale_workspace_change_pans(server);
	int way = covered ? 0 : row_way(server, here, forward);
	shale_id target = way > 0 || pans ? 0 : find_target(server, forward);
	*swipe = (struct shale_workspace_change){
	    .active = true,
	    .forward = forward,
	    .cuts = wl_list_length(&server->outputs) > 1,
	    .monitor = m,
	    .target = target,
	    .row = way > 0 || pans ? here : 0,
	    .pans = pans,
	    .fingers = {.distance = way > 0 ? way : shale_monitor_box(server, m).width,
			.open = way > 0 || target != 0},
	};
	slide(server, 0);
	shale_scene_restack(server);
}

/* What the fingers do past the end is not kept: on the way back the view moves at once. */
static void pan(struct shale_server *server, struct shale_dpoint by) {
	struct shale_workspace_change *swipe = &server->workspace_change;
	const double x = swipe->x + by.x, y = swipe->y + by.y;
	const int asked_right = -(int)lround(x), asked_down = -(int)lround(y);
	int right = asked_right, down = asked_down;
	shale_subspace_limit_view(&server->model, swipe->row, &right, &down);
	swipe->x = right == asked_right ? x : -right;
	swipe->y = down == asked_down ? y : -down;
}

void shale_workspace_change_move(struct shale_server *server, struct shale_dpoint by,
				 uint32_t time) {
	struct shale_workspace_change *swipe = &server->workspace_change;
	if (swipe->active && swipe->pans) {
		pan(server, by);
		shale_animation_schedule(server);
	} else if (swipe->active && !swipe->fingers.settle.active) {
		shale_swipe_move(&swipe->fingers, swipe->forward ? -by.x : by.x, time);
		shale_animation_schedule(server);
	}
}

void shale_workspace_change_release(struct shale_server *server, uint32_t time) {
	struct shale_workspace_change *swipe = &server->workspace_change;
	if (!swipe->active || swipe->fingers.settle.active) {
		return;
	}
	if (swipe->pans) {
		end_pan(server);
		return;
	}
	if (swipe->row != 0) {
		end_row(server, time);
		return;
	}
	shale_swipe_release(&swipe->fingers, time, shale_now_msec());
	if (shale_workspace_show_spec(server)->duration_ms == 0) {
		shale_workspace_change_finish(server);
	}
	shale_animation_schedule(server);
}

bool shale_workspace_change_tick(struct shale_server *server, uint32_t now) {
	struct shale_workspace_change *swipe = &server->workspace_change;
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
