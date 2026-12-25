// SPDX-License-Identifier: BSD-2-Clause
#include <limits.h>
#include <stdlib.h>
#include <string.h>

#include "internal.h"

static const struct shale_window_place *place_of(const struct shale_model *model, shale_id window) {
	return &model->now.windows[shale_id_row(window)];
}

/* Also one row over several monitors. */
static bool is_in_same_row(const struct shale_model *model, shale_id a, shale_id b) {
	const struct shale_subspace_place *places = model->now.subspaces;
	return places[shale_id_row(a)].span.lead == places[shale_id_row(b)].span.lead;
}

void shale_window_enter_subspace(struct shale_model *model, struct shale_window *window,
				 shale_id subspace) {
	shale_subspace_open(model, subspace);
	shale_node_unlink(model, window);
	if (!is_in_same_row(model, window->subspace, subspace)) {
		window->width = 0;
	}
	if (window->subspace != subspace &&
	    !shale_canvas_is_shared(model, window->subspace, subspace)) {
		window->spot.width = 0;
	}
	window->filled_monitor = model->now.subspaces[shale_id_row(subspace)].monitor;
	window->subspace = subspace;
}

static bool is_in_layout(const struct shale_model *model, const struct shale_window *window,
			 enum shale_subspace_layout layout) {
	const struct shale_subspace *subspace = shale_subspace_find(model, window->subspace);
	return subspace != NULL && subspace->layout == layout;
}

static bool is_in_row(const struct shale_model *model, const struct shale_window *window) {
	return is_in_layout(model, window, SHALE_LAYOUT_COLUMNS);
}

static bool is_on_canvas(const struct shale_model *model, const struct shale_window *window) {
	return is_in_layout(model, window, SHALE_LAYOUT_CANVAS);
}

void shale_window_follow_monitor(struct shale_model *model, struct shale_window *window) {
	const struct shale_window_place *place = place_of(model, window->id);
	if (!is_on_canvas(model, window) || !shale_window_is_tiled(window) || !place->visible ||
	    shale_window_shares_cell(model, window)) {
		return;
	}
	const shale_id subspace =
	    shale_span_member_on(model, &model->now, window->subspace, place->monitor);
	if (subspace != window->subspace && shale_table_has_room(&model->nodes, 2)) {
		shale_window_enter_subspace(model, window, subspace);
		shale_node_insert(model, window, false);
		shale_model_update(model);
	}
}

static void end_scroll_rest(struct shale_model *model, const struct shale_window *window) {
	if (window->subspace != 0 && shale_window_has_space(window)) {
		shale_span_set_rest(model, window->subspace, NULL);
	}
}

void shale_window_end_maximized(struct shale_model *model, shale_id subspace) {
	const struct shale_subspace *own = shale_subspace_find(model, subspace);
	bool ended = false;
	shale_for_each(struct shale_window, window, &model->windows) {
		if (own != NULL && window->maximized != 0 && shale_window_has_space(window) &&
		    !window->minimized && !place_of(model, window->id)->maximized &&
		    shale_subspace_find(model, window->subspace)->workspace == own->workspace) {
			window->maximized = 0;
			ended = true;
		}
	}
	if (ended) { /* a minimized one or another tab can be the newest one now */
		shale_model_update(model);
	}
}

/* It counts as focused before the calculation, because monocle shows the newest one. covered: by a
 * fullscreen window. With the focus on that one first, a canvas would go to it, and come back. */
void shale_window_take_focus(struct shale_model *model, struct shale_window *window, bool in_place,
			     bool covered) {
	window->focused = ++model->clock;
	end_scroll_rest(model, window);
	if (in_place) {
		shale_span_set_rest(model, window->subspace, window);
	}
	if (shale_window_is_tiled(window)) {
		struct shale_subspace *subspace = shale_subspace_find(model, window->subspace);
		subspace->cell = window->node;
		subspace->chosen_space = 0;
	}
	model->focus = window->id;
	model->focus_covered = covered;
	shale_model_update(model);
	shale_model_store_focus(model);
	shale_window_end_maximized(model, window->subspace);
}

static bool is_visible(const struct shale_model *model, const struct shale_window *window) {
	return window != NULL && place_of(model, window->id)->visible;
}

/* The window with the focus goes: a dialog gives it to its parent. */
static void pass_focus(struct shale_model *model, const struct shale_window *window) {
	if (model->focus == window->id) {
		bool to_parent = is_visible(model, shale_window_find(model, window->parent));
		model->focus = to_parent ? window->parent : 0;
		model->focus_covered = false;
	}
}

static shale_id subspace_for(struct shale_model *model, const struct shale_opening *opening) {
	const struct shale_window *parent = shale_window_find(model, opening->parent);
	if (opening->subspace != 0 || opening->state == SHALE_WINDOW_SCRATCHPAD) {
		return opening->subspace;
	}
	if (is_visible(model, parent) && parent->subspace != 0) {
		return shale_span_member_on(model, &model->now, parent->subspace,
					    place_of(model, parent->id)->monitor);
	}
	shale_workspace_fill_blank(model);
	return model->now.focus_subspace;
}

shale_id shale_window_open(struct shale_model *model, struct shale_opening opening) {
	enum shale_window_state state = opening.state;
	shale_id subspace = subspace_for(model, &opening);
	shale_id focused_subspace = model->now.focus_subspace;
	shale_subspace_open(model, subspace);
	if ((state != SHALE_WINDOW_SCRATCHPAD && shale_subspace_find(model, subspace) == NULL) ||
	    !shale_table_has_room(&model->nodes, 2)) {
		return 0;
	}
	shale_model_store_focus(model);
	struct shale_window *window = shale_table_add(&model->windows);
	if (window == NULL) {
		return 0;
	}
	shale_id id = window->id;
	window->state = state;
	window->opened = ++model->clock;
	window->minimized = opening.minimized;
	if (shale_window_find(model, opening.parent) != NULL) {
		window->parent = opening.parent;
	}
	if (state == SHALE_WINDOW_SCRATCHPAD) {
		shale_model_update(model);
		return id;
	}
	window->subspace = state != SHALE_WINDOW_FLOATING
			       ? shale_span_find_entry(model, subspace, window)
			       : subspace;
	if (state != SHALE_WINDOW_FLOATING && !shale_node_insert(model, window, true)) {
		window->state = SHALE_WINDOW_FLOATING;
	}
	/* Below a fullscreen window nobody sees it, and what the user types would go to it. */
	const struct shale_monitor_place *monitor =
	    &model->now.monitors[shale_id_row(model->now.focus_monitor)];
	bool covered = model->now.focus_monitor != 0 && monitor->cover != 0 &&
		       !shale_window_is_in_family(model, window, monitor->cover);
	if (subspace == focused_subspace && !covered && !opening.minimized &&
	    !opening.leaves_focus) {
		shale_window_take_focus(model, window, false, false);
	} else {
		shale_model_update(model);
	}
	shale_window_follow_monitor(model, window);
	return id;
}

bool shale_window_close(struct shale_model *model, shale_id id) {
	struct shale_window *window = shale_window_find(model, id);
	if (window == NULL) {
		return false;
	}
	bool focused = model->now.focus == id;
	if (focused) {
		shale_model_store_focus(model);
	}
	pass_focus(model, window);
	shale_id parent = window->parent;
	shale_for_each(struct shale_window, child, &model->windows) {
		if (child->parent == id) {
			child->parent = parent;
		}
	}
	shale_node_unlink(model, window);
	shale_table_remove(&model->windows, id);
	shale_model_update(model);
	if (focused) {
		shale_model_store_focus(model);
	}
	return true;
}

static bool give_focus(struct shale_model *model, shale_id id, bool in_place) {
	struct shale_window *window = shale_window_find(model, id);
	shale_subspace_open(model, window != NULL ? window->subspace : 0);
	if (window == NULL || place_of(model, id)->monitor == 0) {
		return false;
	}
	shale_model_store_focus(model);
	if (window->minimized) {
		window->minimized = false;
		shale_model_update(model);
	}
	if (window->maximized != 0 && !place_of(model, id)->maximized) {
		/* It waits in its cell, and as the newest one it can fill another monitor. */
		window->focused = ++model->clock;
		shale_model_update(model);
	}
	const struct shale_subspace *subspace = shale_subspace_find(model, window->subspace);
	bool covered = window->fullscreen == 0 && place_of(model, id)->covered;
	/* Behind another one in monocle it is not visible, but its workspace shows already. */
	const struct shale_monitor_place *monitor =
	    &model->now.monitors[shale_id_row(place_of(model, id)->monitor)];
	if (subspace != NULL && !place_of(model, id)->visible &&
	    monitor->workspace != subspace->workspace) {
		shale_workspace_touch(model, subspace->workspace);
		shale_model_update(model); /* then its row can move to it */
	}
	shale_window_take_focus(model, window, in_place, covered);
	if (model->now.focus != id) {
		/* The user chose it, so a fullscreen window in front does not get the focus. */
		window->focused = ++model->clock; /* also for its row, which shows the newest one */
		model->focus = id;
		model->focus_covered = true;
		shale_model_update(model);
		shale_model_store_focus(model);
		shale_window_end_maximized(model, window->subspace);
	}
	return true;
}

bool shale_window_focus(struct shale_model *model, shale_id id) {
	return give_focus(model, id, false);
}

bool shale_window_focus_in_place(struct shale_model *model, shale_id id) {
	const struct shale_window *window = shale_window_find(model, id);
	return give_focus(model, id,
			  window != NULL && window->subspace != 0 &&
			      shale_window_has_space(window) && place_of(model, id)->visible);
}

const struct shale_window *shale_window_find_before(const struct shale_model *model,
						    uint64_t clock) {
	const struct shale_window *newest = NULL;
	shale_for_each(struct shale_window, window, &model->windows) {
		if (window->state != SHALE_WINDOW_SCRATCHPAD && window->focused != 0 &&
		    (clock == 0 || window->focused < clock) &&
		    (newest == NULL || window->focused > newest->focused)) {
			newest = window;
		}
	}
	return newest;
}

bool shale_window_set_parent(struct shale_model *model, shale_id id, shale_id parent) {
	struct shale_window *window = shale_window_find(model, id);
	const struct shale_window *other = shale_window_find(model, parent);
	if (window == NULL || window->parent == parent || (parent != 0 && other == NULL) ||
	    shale_window_is_in_family(model, other, id)) {
		return false;
	}
	window->parent = parent;
	shale_model_update(model);
	return true;
}

bool shale_window_set_minimized(struct shale_model *model, shale_id id, bool minimized) {
	struct shale_window *window = shale_window_find(model, id);
	if (window == NULL || window->minimized == minimized) {
		return false;
	}
	shale_model_store_focus(model);
	window->minimized = minimized;
	if (minimized) {
		pass_focus(model, window);
	}
	shale_model_update(model);
	shale_model_store_focus(model);
	return true;
}

bool shale_window_hide_scratchpad(struct shale_model *model, shale_id id) {
	const struct shale_window *window = shale_window_find(model, id);
	if (window == NULL || window->state != SHALE_WINDOW_SCRATCHPAD) {
		return false;
	}
	shale_model_store_focus(model);
	/* While no monitor is here it does not show, but it can have the focus. */
	if (!shale_window_is_in_family(model, shale_window_find(model, model->focus), id)) {
		return false;
	}
	model->focus = 0;
	shale_model_update(model);
	shale_model_store_focus(model);
	return true;
}

/* 0: they are beside each other. Two that only touch at a corner have 1. */
static long gap_across(struct shale_box a, struct shale_box b, bool top_bottom) {
	long a_start = top_bottom ? a.x : a.y, a_end = a_start + (top_bottom ? a.width : a.height);
	long b_start = top_bottom ? b.x : b.y, b_end = b_start + (top_bottom ? b.width : b.height);
	return a_end <= b_start ? b_start - a_end + 1 : b_end <= a_start ? a_start - b_end + 1 : 0;
}

/* From the middle of one box to that of the other one. */
struct distance {
	long along, across;
};

static struct distance distance_to(struct shale_box from, struct shale_box to,
				   enum shale_direction direction) {
	long dx = ((long)to.x + to.width / 2) - ((long)from.x + from.width / 2);
	long dy = ((long)to.y + to.height / 2) - ((long)from.y + from.height / 2);
	bool top_bottom = shale_direction_is_top_bottom(direction);
	long along = top_bottom ? dy : dx;
	return (struct distance){shale_direction_is_first(direction) ? -along : along,
				 labs(top_bottom ? dx : dy)};
}

bool shale_box_is_toward(struct shale_box from, enum shale_direction direction,
			 struct shale_box to) {
	return distance_to(from, to, direction).along > 0;
}

bool shale_box_is_nearer(struct shale_box from, enum shale_direction direction, struct shale_box a,
			 struct shale_box b) {
	bool top_bottom = shale_direction_is_top_bottom(direction);
	long gap_a = gap_across(from, a, top_bottom), gap_b = gap_across(from, b, top_bottom);
	struct distance to_a = distance_to(from, a, direction);
	struct distance to_b = distance_to(from, b, direction);
	long along_a = labs(to_a.along), along_b = labs(to_b.along);
	if (gap_a != gap_b) {
		return gap_a < gap_b;
	}
	return along_a != along_b ? along_a < along_b : to_a.across < to_b.across;
}

/* The search for a tiled window from a box in a direction. */
struct search {
	struct shale_box from;
	enum shale_direction direction;
	shale_id monitor; /* 0 = all */
	shale_id
	    subspace; /* 0 = all visible windows, else its own, also when no monitor shows it */
	shale_id exclude;
	shale_id column; /* 0 = all, else only windows in this one */
	bool any_side;	 /* also windows that are not in that direction */
};

static shale_id find_window(const struct shale_model *model, const struct search *search) {
	const struct shale_window *best = NULL;
	shale_for_each(struct shale_window, window, &model->windows) {
		const struct shale_window_place *place = place_of(model, window->id);
		bool found_here = place->visible;
		if (search->subspace != 0) {
			found_here = is_in_same_row(model, window->subspace, search->subspace) &&
				     !window->minimized;
		}
		if (window->id == search->exclude || !found_here ||
		    !shale_window_is_front(model, window) ||
		    (search->monitor != 0 && place->monitor != search->monitor) ||
		    !shale_window_is_tiled(window) ||
		    (search->column != 0 &&
		     shale_node_find_column(model, window->node)->id != search->column) ||
		    (!search->any_side &&
		     !shale_box_is_toward(search->from, search->direction, place->box))) {
			continue;
		}
		if (best == NULL || shale_box_is_nearer(search->from, search->direction, place->box,
							place_of(model, best->id)->box)) {
			best = window;
		}
	}
	return best != NULL ? best->id : 0;
}

shale_id shale_window_find_subspace(const struct shale_model *model, shale_id id) {
	const struct shale_window *window = shale_window_find(model, id);
	if (window == NULL || !shale_window_follows(window)) {
		return window != NULL ? window->subspace : 0;
	}
	const struct shale_subspace_place *place =
	    &model->now.subspaces[shale_id_row(window->subspace)];
	shale_id shown = model->now.monitors[shale_id_row(place->monitor)].workspace;
	return place->visible || place->monitor == 0 || shown == 0
		   ? window->subspace
		   : shale_subspace_find_for(model, &model->now, shown, place->monitor);
}

/* A sticky window that is seen on another workspace stays there when it stops following. */
static void settle_sticky(struct shale_model *model, struct shale_window *window) {
	shale_id subspace = shale_window_find_subspace(model, window->id);
	if (subspace != window->subspace) {
		shale_window_enter_subspace(model, window, subspace);
	}
}

static void enter_scratchpad(struct shale_model *model, struct shale_window *window) {
	shale_model_store_focus(model);
	if (model->focus == window->id) {
		model->focus = 0;
	}
	shale_window_enter_subspace(model, window, 0);
	window->state = SHALE_WINDOW_SCRATCHPAD;
	shale_model_update(model);
	shale_model_store_focus(model);
}

static bool leave_scratchpad(struct shale_model *model, struct shale_window *window,
			     enum shale_window_state state) {
	if (shale_subspace_find(model, model->now.focus_subspace) == NULL) {
		return false;
	}
	shale_model_store_focus(model);
	shale_id subspace = model->now.focus_subspace;
	if (state != SHALE_WINDOW_FLOATING) {
		subspace = shale_span_find_entry(model, subspace, window);
	}
	shale_window_enter_subspace(model, window, subspace);
	window->state = state;
	if (state != SHALE_WINDOW_FLOATING && !shale_node_insert(model, window, true)) {
		window->state = SHALE_WINDOW_FLOATING;
	}
	shale_window_take_focus(model, window, false, false);
	shale_window_follow_monitor(model, window);
	return true;
}

bool shale_window_leave_scratchpad(struct shale_model *model, shale_id id, shale_id subspace) {
	struct shale_window *window = shale_window_find(model, id);
	shale_subspace_open(model, subspace);
	if (window == NULL || window->state != SHALE_WINDOW_SCRATCHPAD ||
	    shale_subspace_find(model, subspace) == NULL ||
	    !shale_table_has_room(&model->nodes, 2)) {
		return false;
	}
	shale_model_store_focus(model);
	if (model->focus == id) {
		model->focus = 0;
	}
	window->state = SHALE_WINDOW_TILED;
	shale_window_enter_subspace(model, window, shale_span_find_entry(model, subspace, window));
	if (!shale_node_insert(model, window, true)) {
		window->state = SHALE_WINDOW_FLOATING;
	}
	shale_model_update(model);
	shale_model_store_focus(model);
	shale_window_follow_monitor(model, window);
	return true;
}

/* A column can be on another monitor than its subspace, and a floating window cannot. */
static void float_where_shown(struct shale_model *model, struct shale_window *window) {
	shale_id subspace = shale_span_member_on(model, &model->now, window->subspace,
						 place_of(model, window->id)->monitor);
	if (subspace != window->subspace) {
		shale_window_enter_subspace(model, window, subspace);
	}
}

bool shale_window_set_state(struct shale_model *model, shale_id id, enum shale_window_state state) {
	struct shale_window *window = shale_window_find(model, id);
	if (window == NULL ||
	    (window->state == state && window->fullscreen == 0 && window->maximized == 0 &&
	     !window->snapped) ||
	    !shale_table_has_room(&model->nodes, 2)) {
		return false;
	}
	const bool comes_back = window->fullscreen != 0 && shale_window_has_space(window) &&
				state != SHALE_WINDOW_FLOATING && model->now.focus == id;
	window->fullscreen = window->maximized = 0;
	window->snapped = false;
	if (state == SHALE_WINDOW_SCRATCHPAD) {
		enter_scratchpad(model, window);
		return true;
	}
	if (window->state == SHALE_WINDOW_SCRATCHPAD) {
		return leave_scratchpad(model, window, state);
	}
	struct shale_node *node = shale_node_find(model, window->node);
	if (state == SHALE_WINDOW_FLOATING) {
		if (node != NULL) {
			node->preselected = false;
		}
		float_where_shown(model, window);
	} else {
		settle_sticky(model, window);
		window->sticky = false;
		if (!shale_window_has_space(window)) {
			shale_canvas_free_spot(model, window);
		}
		if (window->node == 0) {
			window->subspace = shale_span_find_entry(model, window->subspace, window);
			shale_node_insert(model, window, false);
		}
		shale_subspace_find(model, window->subspace)->cell = window->node;
	}
	window->state = state;
	shale_model_update(model);
	if (comes_back) {
		shale_span_uncover(model, window, window->filled_monitor);
	}
	shale_window_end_maximized(model, window->subspace);
	return true;
}

bool shale_window_set_fullscreen(struct shale_model *model, shale_id id, bool fullscreen) {
	struct shale_window *window = shale_window_find(model, id);
	if (window == NULL || window->state == SHALE_WINDOW_SCRATCHPAD ||
	    (window->fullscreen != 0) == fullscreen) {
		return false;
	}
	if (!fullscreen) {
		const bool had_focus = model->now.focus == id;
		window->fullscreen = 0;
		if (shale_window_is_tiled(window)) {
			shale_subspace_find(model, window->subspace)->cell = window->node;
		}
		shale_model_update(model);
		if (had_focus && shale_window_is_tiled(window)) {
			shale_span_uncover(model, window, window->filled_monitor);
		}
		shale_window_end_maximized(model, window->subspace);
		return true;
	}
	struct shale_node *node = shale_node_find(model, window->node);
	if (node != NULL) {
		node->preselected = false;
	}
	shale_model_store_focus(model);
	settle_sticky(model, window);
	window->fullscreen = ++model->clock;
	window->filled_monitor = place_of(model, id)->monitor;
	model->focus_covered = false;
	shale_model_update(model);
	shale_model_store_focus(model);
	return true;
}

bool shale_window_set_maximized(struct shale_model *model, shale_id id, bool maximized) {
	struct shale_window *window = shale_window_find(model, id);
	if (window == NULL || window->state == SHALE_WINDOW_SCRATCHPAD ||
	    (maximized ? place_of(model, id)->maximized : window->maximized == 0)) {
		return false;
	}
	shale_model_store_focus(model);
	window->maximized = maximized ? ++model->clock : 0;
	window->snapped = false;
	window->filled_monitor = place_of(model, id)->monitor;
	shale_model_update(model);
	shale_model_store_focus(model);
	shale_window_end_maximized(model, window->subspace);
	return true;
}

void shale_window_restore_maximized(struct shale_model *model, const struct shale_window *before) {
	struct shale_window *window = shale_window_find(model, before->id);
	if (window == NULL) {
		return;
	}
	window->maximized = before->maximized;
	window->filled_monitor = before->filled_monitor;
	shale_model_update(model);
}

bool shale_window_set_snapped(struct shale_model *model, shale_id id, bool snapped,
			      enum shale_direction side) {
	struct shale_window *window = shale_window_find(model, id);
	if (window == NULL || window->state != SHALE_WINDOW_FLOATING || window->fullscreen != 0 ||
	    window->maximized != 0 || (!snapped && !window->snapped)) {
		return false;
	}
	window->snapped = snapped;
	window->snapped_side = side;
	shale_model_update(model);
	return true;
}

bool shale_window_set_sticky(struct shale_model *model, shale_id id, bool sticky) {
	struct shale_window *window = shale_window_find(model, id);
	if (window == NULL || window->sticky == sticky) {
		return false;
	}
	if (window->state == SHALE_WINDOW_SCRATCHPAD) {
		window->sticky = sticky;
		return true;
	}
	if (!sticky) {
		settle_sticky(model, window);
	}
	if (sticky) {
		struct shale_node *node = shale_node_find(model, window->node);
		if (node != NULL) {
			node->preselected = false;
		}
		float_where_shown(model, window);
		window->state = SHALE_WINDOW_FLOATING;
	}
	window->sticky = sticky;
	shale_model_update(model);
	return true;
}

bool shale_window_set_box(struct shale_model *model, shale_id id, struct shale_box box) {
	struct shale_window *window = shale_window_find(model, id);
	if (window == NULL || box.width <= 0 || box.height <= 0 ||
	    (window->state != SHALE_WINDOW_FLOATING &&
	     window->state != SHALE_WINDOW_PSEUDO_TILED)) {
		return false;
	}
	const struct shale_monitor *monitor =
	    shale_monitor_find(model, place_of(model, id)->monitor);
	if (monitor == NULL) {
		monitor =
		    shale_monitor_find(model, shale_subspace_find_home(model, window->subspace));
	}
	if (monitor == NULL) {
		return false;
	}
	long x = (long)box.x - monitor->box.x, y = (long)box.y - monitor->box.y;
	if (x < INT_MIN || x > INT_MAX || y < INT_MIN || y > INT_MAX) {
		return false;
	}
	window->box = (struct shale_box){(int)x, (int)y, box.width, box.height};
	window->box_monitor_width = monitor->box.width;
	window->box_monitor_height = monitor->box.height;
	window->snapped = false;
	shale_model_update(model);
	return true;
}

bool shale_window_restore_box(struct shale_model *model, const struct shale_window *was) {
	struct shale_window *window = shale_window_find(model, was->id);
	if (window == NULL) {
		return false;
	}
	window->box = was->box;
	window->box_monitor_width = was->box_monitor_width;
	window->box_monitor_height = was->box_monitor_height;
	window->snapped = was->snapped;
	window->snapped_side = was->snapped_side;
	shale_model_update(model);
	return true;
}

bool shale_window_set_size(struct shale_model *model, shale_id id, int width, int height) {
	struct shale_window *window = shale_window_find(model, id);
	if (window == NULL || window->box.width == 0 || width <= 0 || height <= 0) {
		return false;
	}
	window->box.x += window->box.width / 2 - width / 2;
	window->box.y += window->box.height / 2 - height / 2;
	window->box.width = width;
	window->box.height = height;
	window->snapped = false;
	shale_model_update(model);
	return true;
}

bool shale_window_move_to_subspace(struct shale_model *model, shale_id id, shale_id subspace) {
	struct shale_window *window = shale_window_find(model, id);
	if (window == NULL || shale_subspace_find(model, subspace) == NULL ||
	    window->subspace == 0 || !shale_table_has_room(&model->nodes, 2) ||
	    (is_in_same_row(model, window->subspace, subspace) &&
	     (window->subspace == subspace || shale_window_is_tiled(window)) &&
	     place_of(model, id)->monitor ==
		 model->now.subspaces[shale_id_row(subspace)].monitor)) {
		return false;
	}
	shale_model_store_focus(model);
	shale_id entry = shale_window_has_space(window)
			     ? shale_span_find_entry(model, subspace, window)
			     : subspace;
	const shale_id monitor = model->now.subspaces[shale_id_row(subspace)].monitor;
	shale_window_enter_subspace(model, window, entry);
	window->filled_monitor = monitor;
	window->maximized = window->maximized != 0 ? ++model->clock : 0;
	if (shale_window_has_space(window)) {
		shale_node_insert(model, window, false);
		if (shale_subspace_is_joined(model, &model->now, entry) &&
		    is_on_canvas(model, window)) { /* it is at that monitor, and not only near */
			const struct shale_window *beside =
			    shale_canvas_newest_on(model, window, monitor);
			window->spot = shale_canvas_find_spot(model, window, beside, monitor, true);
		}
	}
	shale_model_update(model);
	shale_model_store_focus(model);
	shale_window_end_maximized(model, window->subspace);
	return true;
}

bool shale_window_can_move_beside(const struct shale_model *model, shale_id id, shale_id target,
				  enum shale_direction side) {
	const struct shale_window *window = shale_window_find(model, id);
	const struct shale_window *other = shale_window_find(model, target);
	bool top_bottom = shale_direction_is_top_bottom(side);
	const bool leaves = window != NULL && shale_window_shares_cell(model, window);
	if (window == NULL || other == NULL || (other == window && !leaves) ||
	    !shale_window_is_tiled(other) ||
	    shale_subspace_find(model, other->subspace)->layout == SHALE_LAYOUT_MONOCLE ||
	    model->now.subspaces[shale_id_row(other->subspace)].arranged) {
		return false;
	}
	if (is_on_canvas(model, other)) {
		return leaves || !is_in_same_row(model, window->subspace, other->subspace) ||
		       window->spot.width == 0 ||
		       !shale_canvas_is_at(shale_canvas_find_spot_at(model, window, other, side),
					   window->spot);
	}
	const struct shale_node *moving = shale_node_find(model, window->node);
	const struct shale_node *beside = shale_node_find(model, other->node);
	bool to_column = is_in_row(model, other) && !top_bottom;
	if (to_column) { /* it gets a column of its own, and the old one goes when it was alone */
		const struct shale_node *column = shale_node_find_column(model, beside->id);
		return leaves || moving == NULL || moving->preselected || beside->preselected ||
		       shale_node_find_column(model, moving->id) != moving ||
		       shale_columns_neighbor(model, column, !shale_direction_is_first(side)) !=
			   moving;
	}
	if (!leaves && moving != NULL && !moving->preselected && !beside->preselected) {
		/* It is already on that side. A preselected space between them would go. */
		const struct shale_node *near = shale_node_sharing(model, beside);
		const struct shale_node *there =
		    near != NULL
			? shale_node_shown_neighbor(model, near, !shale_direction_is_first(side))
			: NULL;
		const struct shale_node_place *nodes = model->now.nodes;
		if (there != NULL && there == shale_node_sharing(model, moving) &&
		    shale_node_find(model, there->parent)->top_bottom == top_bottom &&
		    nodes[shale_id_row(near->id)].cells == 1 &&
		    nodes[shale_id_row(there->id)].cells == 1) {
			return false;
		}
	}
	return shale_node_has_room(model, other->subspace, other->node, top_bottom);
}

static void put_beside(struct shale_model *model, struct shale_window *window, shale_id cell,
		       enum shale_direction side) {
	shale_model_store_focus(model);
	shale_window_enter_subspace(model, window, shale_node_find_subspace(model, cell)->id);
	shale_node_insert_beside(model, window, cell, side);
	end_scroll_rest(model, window);
	shale_model_update(model);
	shale_model_store_focus(model);
}

bool shale_window_move_beside(struct shale_model *model, shale_id id, shale_id target,
			      enum shale_direction side) {
	struct shale_window *window = shale_window_find(model, id);
	const struct shale_window *other = shale_window_find(model, target);
	if (window == NULL || other == NULL || !shale_window_is_tiled(window) ||
	    !shale_window_can_move_beside(model, id, target, side) ||
	    !shale_table_has_room(&model->nodes, 2)) {
		return false;
	}
	const shale_id cell = other->node;
	put_beside(model, window, cell, side);
	other = shale_window_find(model, shale_node_find(model, cell)->window);
	if (is_on_canvas(model, other)) {
		/* After it, because it can join two canvases, and that moves the other window. */
		window->spot = shale_canvas_find_spot_at(model, window, other, side);
		shale_model_update(model);
		shale_window_follow_monitor(model, window);
	}
	return true;
}

bool shale_window_move_next_to(struct shale_model *model, shale_id id, shale_id cell) {
	cell = shale_node_ref_node(model, cell);
	struct shale_window *window = shale_window_find(model, id);
	const struct shale_subspace *subspace = shale_node_find_subspace(model, cell);
	if (window == NULL || subspace == NULL || !shale_window_is_tiled(window) ||
	    (window->node == cell && !shale_window_shares_cell(model, window)) ||
	    !shale_node_takes_neighbor(model, subspace, cell) ||
	    !shale_table_has_room(&model->nodes, 2)) {
		return false;
	}
	shale_model_store_focus(model);
	shale_window_enter_subspace(model, window, subspace->id);
	shale_model_resolve(model); /* its old cell is gone, which can change the longer side */
	const struct shale_window *other =
	    shale_window_find(model, shale_node_find(model, cell)->window);
	shale_node_insert_next_to(model, window, cell);
	if (other != NULL && is_on_canvas(model, other)) {
		window->spot = shale_canvas_find_spot(model, window, other,
						      place_of(model, other->id)->monitor, false);
		end_scroll_rest(model, window);
	}
	shale_model_update(model);
	shale_window_follow_monitor(model, window);
	shale_model_store_focus(model);
	return true;
}

struct shale_target shale_window_find_target(const struct shale_model *model, shale_id id,
					     enum shale_direction direction) {
	const struct shale_window *window = shale_window_find(model, id);
	struct shale_target target = {0};
	if (window == NULL || !shale_window_is_tiled(window)) {
		return target;
	}
	const struct shale_window_place *place = place_of(model, id);
	struct search search = {
	    .from = place->box, .direction = direction, .monitor = place->monitor, .exclude = id};
	/* A row or a canvas goes on where no monitor shows it. */
	if (is_in_row(model, window) || is_on_canvas(model, window) ||
	    !model->now.subspaces[shale_id_row(window->subspace)].visible) {
		search.subspace = window->subspace;
		search.monitor = 0;
	}
	/* In a row up and down is inside a column. */
	if (is_in_row(model, window) && shale_direction_is_top_bottom(direction)) {
		search.column = shale_node_find_column(model, window->node)->id;
	}
	target.monitor = place->monitor;
	target.window = find_window(model, &search);
	if (target.window == 0) {
		target.monitor = shale_monitor_find_toward(
		    model,
		    is_in_row(model, window) || is_on_canvas(model, window)
			? shale_columns_last_monitor(model, window, direction)
			: place->monitor,
		    direction);
		search.monitor = target.monitor;
		search.subspace = search.column = 0;
		search.any_side = true;
		target.window = target.monitor != 0 ? find_window(model, &search) : 0;
	}
	return target;
}

bool shale_window_move_toward(struct shale_model *model, shale_id id,
			      enum shale_direction direction) {
	struct shale_window *window = shale_window_find(model, id);
	const bool leaves = window != NULL && shale_window_shares_cell(model, window);
	if (leaves && shale_window_move_beside(model, id, id, direction)) {
		return true;
	}
	if (window != NULL && shale_window_is_tiled(window) && is_in_row(model, window) &&
	    !shale_direction_is_top_bottom(direction)) {
		shale_id cell = shale_columns_find_side(model, window->node,
							!shale_direction_is_first(direction));
		if (cell != 0 && shale_table_has_room(&model->nodes, 2)) {
			put_beside(model, window, cell, direction);
			return true;
		}
	}
	if (window != NULL && shale_window_is_tiled(window) && is_on_canvas(model, window)) {
		return !leaves && shale_canvas_move_toward(model, window, direction);
	}
	struct shale_target target = shale_window_find_target(model, id, direction);
	const struct shale_window *other = shale_window_find(model, target.window);
	if (target.monitor == 0) {
		return false;
	}
	if (other == NULL) {
		shale_id workspace = model->now.monitors[shale_id_row(target.monitor)].workspace;
		return workspace != 0 &&
		       shale_window_move_to_subspace(
			   model, id,
			   shale_subspace_find_for(model, &model->now, workspace, target.monitor));
	}
	/* As a short drag: the edge that faces the window. When it is there already, they swap. */
	enum shale_direction facing = (enum shale_direction)((direction + 2) % 4);
	if (shale_window_move_beside(model, id, target.window, facing)) {
		return true;
	}
	if (target.monitor != place_of(model, id)->monitor) {
		return shale_window_move_to_subspace(
		    model, id,
		    shale_span_member_on(model, &model->now, other->subspace, target.monitor));
	}
	return shale_node_swap(model, window->node, other->node); /* with all their tabs */
}

/* On a canvas each one takes the place and the size of the other. One that leaves its canvas has no
 * spot when it met none. */
static bool trades_spots(const struct shale_model *model, const struct shale_node *a,
			 const struct shale_node *b, bool with_tabs) {
	const struct shale_subspace *of_a = shale_node_find_subspace(model, a->id);
	const struct shale_subspace *of_b = shale_node_find_subspace(model, b->id);
	if (of_a == of_b && of_a->layout != SHALE_LAYOUT_CANVAS) {
		return with_tabs; /* the spot stays with the tabs that stay */
	}
	return !shale_canvas_is_shared(model, of_a->id, of_b->id) ||
	       (a->window != 0 && b->window != 0);
}

static bool cell_is_chosen(const struct shale_model *model, shale_id subspace, shale_id cell) {
	struct shale_node_ref part = shale_subspace_find_chosen(model, subspace);
	return part.kind != SHALE_NODE_REF_PRESELECTION && part.node == cell;
}

/* The next window still goes to the same one, also in its other cell. Of tabs only the one of `a`
 * and the one of `b` move; 0 = all of the cell. */
static void swap_cells(struct shale_model *model, struct shale_node *a, struct shale_node *b,
		       shale_id only_a, shale_id only_b) {
	const shale_id subspace_a = shale_node_find_subspace(model, a->id)->id;
	const shale_id subspace_b = shale_node_find_subspace(model, b->id)->id;
	const struct shale_window *front_a = shale_window_find(model, a->window);
	const struct shale_window *front_b = shale_window_find(model, b->window);
	const struct shale_spot none = {0};
	const struct shale_spot spot_a = front_a != NULL ? front_a->spot : none;
	const struct shale_spot spot_b = front_b != NULL ? front_b->spot : none;
	const bool spots = trades_spots(model, a, b, only_a != 0);
	const bool moves_a = only_a == 0 || only_a == a->window;
	const bool moves_b = only_b == 0 || only_b == b->window;
	const bool chosen_a = moves_a && cell_is_chosen(model, subspace_a, a->id);
	const bool chosen_b = moves_b && cell_is_chosen(model, subspace_b, b->id);
	const shale_id to_a = only_b != 0 ? only_b : b->window;
	const shale_id to_b = only_a != 0 ? only_a : a->window;
	shale_for_each(struct shale_window, window, &model->windows) {
		if (window->node == a->id && (only_a == 0 || window->id == only_a)) {
			window->node = b->id;
			window->subspace = subspace_b;
			window->spot = spots ? spot_b : window->spot;
		} else if (window->node == b->id && (only_b == 0 || window->id == only_b)) {
			window->node = a->id;
			window->subspace = subspace_a;
			window->spot = spots ? spot_a : window->spot;
		}
	}
	const bool waits = a->waits;
	a->waits = b->waits;
	b->waits = waits;
	a->window = moves_a ? to_a : a->window;
	b->window = moves_b ? to_b : b->window;
	if (chosen_a) {
		shale_subspace_find(model, subspace_b)->cell = b->id;
	}
	if (chosen_b) {
		shale_subspace_find(model, subspace_a)->cell = a->id;
	}
	if (spots && shale_subspace_find(model, subspace_a)->layout == SHALE_LAYOUT_CANVAS) {
		shale_span_set_rest(model, subspace_a, NULL);
	}
	if (spots && shale_subspace_find(model, subspace_b)->layout == SHALE_LAYOUT_CANVAS) {
		shale_span_set_rest(model, subspace_b, NULL);
	}
}

/* The window with that id, or the one that shows in the cell. NULL: the cell is empty. */
static struct shale_window *window_of(const struct shale_model *model, shale_id id,
				      const struct shale_node *cell) {
	struct shale_window *window = shale_window_find(model, id);
	return window != NULL ? window : shale_window_find(model, cell->window);
}

/* Two windows, or one and an empty cell. Their tabs stay where they are. */
static void swap_contents(struct shale_model *model, struct shale_node *a,
			  struct shale_window *of_a, struct shale_node *b,
			  struct shale_window *of_b) {
	const bool tabs = (of_a != NULL && shale_window_shares_cell(model, of_a)) ||
			  (of_b != NULL && shale_window_shares_cell(model, of_b));
	if (!tabs) {
		swap_cells(model, a, b, 0, 0);
	} else if (of_a != NULL && of_b != NULL) {
		const int rank = of_a->rank;
		of_a->rank = of_b->rank;
		of_b->rank = rank;
		if (a != b) {
			swap_cells(model, a, b, of_a->id, of_b->id);
		}
	} else {
		struct shale_window *moves = of_a != NULL ? of_a : of_b;
		const shale_id empty = of_a != NULL ? b->id : a->id;
		shale_window_enter_subspace(model, moves,
					    shale_node_find_subspace(model, empty)->id);
		shale_node_fill(model, moves, empty);
	}
}

bool shale_node_swap(struct shale_model *model, shale_id first, shale_id second) {
	const bool to_first = (first & SHALE_KIND_MASK) == SHALE_KIND_SPACE;
	const bool to_second = (second & SHALE_KIND_MASK) == SHALE_KIND_SPACE;
	struct shale_node *a = shale_node_find(model, shale_node_ref_node(model, first));
	struct shale_node *b = shale_node_find(model, shale_node_ref_node(model, second));
	if (a == NULL || b == NULL || !shale_node_is_open_cell(model, a) ||
	    !shale_node_is_open_cell(model, b)) {
		return false;
	}
	struct shale_window *of_a = window_of(model, first, a), *of_b = window_of(model, second, b);
	if (to_first || to_second) {
		const struct shale_node *space = to_first ? a : b;
		const struct shale_window *moves = to_first ? of_b : of_a;
		return a == b && (moves == NULL || !shale_window_shares_cell(model, moves))
			   ? shale_node_cancel_preselect(model, a->id)
			   : moves != NULL &&
				 shale_window_move_next_to(model, moves->id, space->id);
	}
	if ((a == b && of_a == of_b) || (of_a != NULL && !shale_window_is_tiled(of_a)) ||
	    (of_b != NULL && !shale_window_is_tiled(of_b))) {
		return false;
	}
	shale_model_store_focus(model);
	if (of_a == NULL || of_b == NULL) {
		a->preselected = b->preselected = false;
	}
	if (shale_window_find(model, first) == NULL && shale_window_find(model, second) == NULL) {
		swap_cells(model, a, b, 0, 0);
	} else {
		swap_contents(model, a, of_a, b, of_b);
	}
	shale_model_update(model);
	shale_model_store_focus(model);
	shale_tabs_end(model);
	return true;
}

/* Carries the contents of the last cell along: each one moves one cell on. */
static bool rotate_cells(struct shale_model *model, shale_id id, bool forward, shale_id *last) {
	struct shale_node *node = shale_node_find(model, id);
	if (node == NULL) {
		return false;
	}
	if (node->first != 0) {
		bool moved = false;
		const struct shale_node *child = shale_node_end(model, node, !forward);
		for (; child != NULL; child = shale_node_neighbor(model, child, !forward)) {
			moved |= rotate_cells(model, child->id, forward, last);
		}
		return moved;
	}
	if (!shale_node_is_open_cell(model, node)) {
		return false;
	}
	node->preselected = false;
	bool moved = *last != 0;
	if (moved) {
		swap_cells(model, shale_node_find(model, *last), node, 0, 0);
	}
	*last = id;
	return moved;
}

bool shale_subspace_rotate_windows(struct shale_model *model, shale_id id, bool forward) {
	const struct shale_subspace *subspace = shale_subspace_find(model, id);
	shale_id last = 0;
	if (subspace == NULL) {
		return false;
	}
	bool moved = rotate_cells(model, subspace->root, forward, &last);
	shale_model_update(model); /* a preselection can end without a move */
	return moved;
}
