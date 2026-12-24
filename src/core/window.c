// SPDX-License-Identifier: BSD-2-Clause
#include <limits.h>
#include <stdlib.h>
#include <string.h>

#include "internal.h"

static const struct shale_window_place *place_of(const struct shale_model *model, shale_id window) {
	return &model->now.windows[shale_id_row(window)];
}

static void enter_subspace(struct shale_model *model, struct shale_window *window,
			   shale_id subspace) {
	shale_core_subspace_open(model, subspace);
	shale_core_node_unlink(model, window);
	window->subspace = subspace;
}

/* After shale_model_store_focus. It counts as focused before the calculation, because monocle shows
 * the newest one. */
static void take_focus(struct shale_model *model, struct shale_window *window) {
	window->focused = ++model->clock;
	if (shale_window_is_tiled(window)) {
		struct shale_core_subspace *subspace =
		    shale_core_subspace_find(model, window->subspace);
		subspace->cell = window->node;
		subspace->chosen_space = 0;
	}
	model->focus = window->id;
	model->focus_covered = false;
	shale_model_update(model);
	shale_model_store_focus(model);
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
	if (opening->subspace != 0 || opening->mode == SHALE_WINDOW_SCRATCH) {
		return opening->subspace;
	}
	if (is_visible(model, parent) && parent->subspace != 0) {
		return parent->subspace;
	}
	shale_workspace_fill_blank(model);
	return model->now.focus_subspace;
}

shale_id shale_window_open(struct shale_model *model, struct shale_opening opening) {
	enum shale_window_mode mode = opening.mode;
	shale_id subspace = subspace_for(model, &opening);
	shale_id focused_subspace = model->now.focus_subspace;
	shale_core_subspace_open(model, subspace);
	if ((mode != SHALE_WINDOW_SCRATCH && shale_core_subspace_find(model, subspace) == NULL) ||
	    !shale_table_has_room(&model->nodes, 2)) {
		return 0;
	}
	shale_model_store_focus(model);
	struct shale_window *window = shale_table_add(&model->windows);
	if (window == NULL) {
		return 0;
	}
	shale_id id = window->id;
	window->mode = mode;
	window->opened = ++model->clock;
	window->hidden = opening.hidden;
	if (shale_window_find(model, opening.parent) != NULL) {
		window->parent = opening.parent;
	}
	if (mode == SHALE_WINDOW_SCRATCH) {
		shale_model_update(model);
		return id;
	}
	window->subspace = subspace;
	if (mode != SHALE_WINDOW_FLOATING && !shale_core_node_insert(model, window, true)) {
		window->mode = SHALE_WINDOW_FLOATING;
	}
	/* Below a fullscreen window nobody sees it, and what the user types would go to it. */
	const struct shale_core_monitor_place *monitor =
	    &model->now.monitors[shale_id_row(model->now.focus_monitor)];
	bool covered = model->now.focus_monitor != 0 && monitor->cover != 0 &&
		       !shale_window_is_in_family(model, window, monitor->cover);
	if (subspace == focused_subspace && !covered && !opening.hidden && !opening.leaves_focus) {
		take_focus(model, window);
		return id;
	}
	shale_model_update(model);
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
	shale_core_node_unlink(model, window);
	shale_table_remove(&model->windows, id);
	shale_model_update(model);
	if (focused) {
		shale_model_store_focus(model);
	}
	return true;
}

bool shale_window_focus(struct shale_model *model, shale_id id) {
	struct shale_window *window = shale_window_find(model, id);
	shale_core_subspace_open(model, window != NULL ? window->subspace : 0);
	if (window == NULL || place_of(model, id)->monitor == 0) {
		return false;
	}
	shale_model_store_focus(model);
	if (window->hidden) {
		window->hidden = false;
		shale_model_update(model);
	}
	const struct shale_core_subspace *subspace =
	    shale_core_subspace_find(model, window->subspace);
	bool covered = window->fullscreen == 0 && place_of(model, id)->covered;
	/* Behind another one in monocle it is not visible, but its workspace shows already. */
	if (subspace != NULL && !place_of(model, id)->visible &&
	    !model->now.subspaces[shale_id_row(subspace->id)].visible) {
		shale_workspace_touch(model, subspace->workspace);
	}
	take_focus(model, window);
	if (covered || model->now.focus != id) {
		/* The user chose it, so a fullscreen window in front does not get the focus. */
		model->focus = id;
		model->focus_covered = true;
		shale_model_update(model);
		shale_model_store_focus(model);
	}
	return true;
}

const struct shale_window *shale_window_find_before(const struct shale_model *model,
						    uint64_t clock) {
	const struct shale_window *newest = NULL;
	shale_for_each(struct shale_window, window, &model->windows) {
		if (window->mode != SHALE_WINDOW_SCRATCH && window->focused != 0 &&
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

bool shale_window_set_hidden(struct shale_model *model, shale_id id, bool hidden) {
	struct shale_window *window = shale_window_find(model, id);
	if (window == NULL || window->hidden == hidden) {
		return false;
	}
	shale_model_store_focus(model);
	window->hidden = hidden;
	if (hidden) {
		pass_focus(model, window);
	}
	shale_model_update(model);
	shale_model_store_focus(model);
	return true;
}

bool shale_window_hide_scratch(struct shale_model *model, shale_id id) {
	const struct shale_window *window = shale_window_find(model, id);
	if (window == NULL || window->mode != SHALE_WINDOW_SCRATCH) {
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

/* Smaller is nearer: first windows that share an edge span, then the closest centre. */
struct distance {
	long gap, along, across;
};

static bool is_nearer(struct distance a, struct distance b) {
	if (a.gap != b.gap) {
		return a.gap < b.gap;
	}
	if (a.along != b.along) {
		return a.along < b.along;
	}
	return a.across < b.across;
}

static long span_gap(struct shale_box a, struct shale_box b, bool stacked) {
	long gap = stacked ? (long)b.y - a.y - a.height : (long)b.x - a.x - a.width;
	long other = stacked ? (long)a.y - b.y - b.height : (long)a.x - b.x - b.width;
	gap = gap > other ? gap : other;
	return gap > 0 ? gap : 0;
}

/* The search for a window from a box in a direction. */
struct search {
	struct shale_box from;
	enum shale_direction direction;
	shale_id monitor; /* 0 = all */
	shale_id
	    subspace; /* 0 = all visible windows, else its own, also when no monitor shows it */
	shale_id exclude;
	bool tiled_only;
	bool any_side; /* also windows that are not in that direction */
};

static shale_id find_window(const struct shale_model *model, const struct search *search) {
	bool stacked = shale_direction_is_stacked(search->direction);
	bool backward = shale_direction_is_first(search->direction);
	struct shale_box a = search->from;
	struct distance best = {0};
	shale_id found = 0;
	shale_for_each(struct shale_window, window, &model->windows) {
		const struct shale_window_place *place = place_of(model, window->id);
		bool found_here = place->visible;
		if (search->subspace != 0) {
			found_here = window->subspace == search->subspace && !window->hidden;
		}
		if (window->id == search->exclude || !found_here ||
		    (search->monitor != 0 && place->monitor != search->monitor) ||
		    (search->tiled_only && !shale_window_is_tiled(window))) {
			continue;
		}
		struct shale_box b = place->box;
		long dx = ((long)b.x + b.width / 2) - ((long)a.x + a.width / 2);
		long dy = ((long)b.y + b.height / 2) - ((long)a.y + a.height / 2);
		long along = stacked ? dy : dx;
		if (!search->any_side && (along == 0 || (along < 0) != backward)) {
			continue;
		}
		struct distance distance = {span_gap(a, b, !stacked), labs(along),
					    labs(stacked ? dx : dy)};
		if (found == 0 || is_nearer(distance, best)) {
			found = window->id;
			best = distance;
		}
	}
	return found;
}

bool shale_window_focus_toward(struct shale_model *model, enum shale_direction direction,
			       bool cross_monitors) {
	shale_id focus = model->now.focus;
	if (focus == 0) {
		return false;
	}
	struct search search = {
	    .from = place_of(model, focus)->box, .direction = direction, .exclude = focus};
	if (!cross_monitors) {
		search.monitor = model->now.focus_monitor;
	}
	return shale_window_focus(model, find_window(model, &search));
}

bool shale_window_focus_next(struct shale_model *model, bool forward) {
	const struct shale_window *window = shale_window_find(model, model->now.focus);
	if (window == NULL || window->subspace == 0) {
		return false;
	}
	shale_id root = shale_core_subspace_find(model, window->subspace)->root;
	shale_id cell = 0;
	if (shale_window_is_tiled(window)) {
		cell = shale_core_node_next_cell(model, root, window->node, forward);
	}
	if (cell == 0) {
		cell = shale_core_node_next_cell(model, root, 0, forward);
	}
	const struct shale_core_node *node = shale_core_node_find(model, cell);
	return node != NULL && node->window != window->id &&
	       shale_window_focus(model, node->window);
}

shale_id shale_window_find_subspace(const struct shale_model *model, shale_id id) {
	const struct shale_window *window = shale_window_find(model, id);
	if (window == NULL || window->subspace == 0 || !window->sticky) {
		return window != NULL ? window->subspace : 0;
	}
	const struct shale_core_subspace_place *place =
	    &model->now.subspaces[shale_id_row(window->subspace)];
	shale_id shown = model->now.monitors[shale_id_row(place->monitor)].workspace;
	return place->visible || place->monitor == 0 || shown == 0
		   ? window->subspace
		   : shale_core_subspace_find_for(model, &model->now, shown, place->monitor);
}

/* A sticky window that is seen on another workspace stays there when it stops following. */
static void settle_sticky(struct shale_model *model, struct shale_window *window) {
	shale_id subspace = shale_window_find_subspace(model, window->id);
	if (subspace != window->subspace) {
		enter_subspace(model, window, subspace);
	}
}

static void enter_scratch(struct shale_model *model, struct shale_window *window) {
	shale_model_store_focus(model);
	if (model->focus == window->id) {
		model->focus = 0;
	}
	enter_subspace(model, window, 0);
	window->mode = SHALE_WINDOW_SCRATCH;
	window->sticky = false;
	shale_model_update(model);
	shale_model_store_focus(model);
}

static bool leave_scratch(struct shale_model *model, struct shale_window *window,
			  enum shale_window_mode mode) {
	if (shale_core_subspace_find(model, model->now.focus_subspace) == NULL) {
		return false;
	}
	shale_model_store_focus(model);
	enter_subspace(model, window, model->now.focus_subspace);
	window->mode = mode;
	if (mode != SHALE_WINDOW_FLOATING && !shale_core_node_insert(model, window, true)) {
		window->mode = SHALE_WINDOW_FLOATING;
	}
	take_focus(model, window);
	return true;
}

bool shale_window_set_mode(struct shale_model *model, shale_id id, enum shale_window_mode mode) {
	struct shale_window *window = shale_window_find(model, id);
	if (window == NULL || (window->mode == mode && window->fullscreen == 0) ||
	    !shale_table_has_room(&model->nodes, 2)) {
		return false;
	}
	window->fullscreen = 0;
	if (mode == SHALE_WINDOW_SCRATCH) {
		enter_scratch(model, window);
		return true;
	}
	if (window->mode == SHALE_WINDOW_SCRATCH) {
		return leave_scratch(model, window, mode);
	}
	struct shale_core_node *node = shale_core_node_find(model, window->node);
	if (mode == SHALE_WINDOW_FLOATING && node != NULL) {
		node->preselected = false;
	}
	if (mode != SHALE_WINDOW_FLOATING) {
		settle_sticky(model, window);
		window->sticky = false;
		if (window->node == 0) {
			shale_core_node_insert(model, window, false);
		}
		shale_core_subspace_find(model, window->subspace)->cell = window->node;
	}
	window->mode = mode;
	shale_model_update(model);
	return true;
}

bool shale_window_set_fullscreen(struct shale_model *model, shale_id id, bool fullscreen) {
	struct shale_window *window = shale_window_find(model, id);
	if (window == NULL || window->mode == SHALE_WINDOW_SCRATCH ||
	    (window->fullscreen != 0) == fullscreen) {
		return false;
	}
	if (!fullscreen) {
		window->fullscreen = 0;
		if (shale_window_is_tiled(window)) {
			shale_core_subspace_find(model, window->subspace)->cell = window->node;
		}
		shale_model_update(model);
		return true;
	}
	struct shale_core_node *node = shale_core_node_find(model, window->node);
	if (node != NULL) {
		node->preselected = false;
	}
	shale_model_store_focus(model);
	settle_sticky(model, window);
	window->fullscreen = ++model->clock;
	model->focus_covered = false;
	shale_model_update(model);
	shale_model_store_focus(model);
	return true;
}

bool shale_window_set_sticky(struct shale_model *model, shale_id id, bool sticky) {
	struct shale_window *window = shale_window_find(model, id);
	if (window == NULL || window->mode == SHALE_WINDOW_SCRATCH || window->sticky == sticky) {
		return false;
	}
	if (!sticky) {
		settle_sticky(model, window);
	}
	struct shale_core_node *node = shale_core_node_find(model, window->node);
	if (node != NULL) {
		node->preselected = false;
	}
	window->mode = SHALE_WINDOW_FLOATING;
	window->sticky = sticky;
	shale_model_update(model);
	return true;
}

bool shale_window_set_box(struct shale_model *model, shale_id id, struct shale_box box) {
	struct shale_window *window = shale_window_find(model, id);
	if (window == NULL || window->fullscreen != 0 || box.width <= 0 || box.height <= 0 ||
	    (window->mode != SHALE_WINDOW_FLOATING && window->mode != SHALE_WINDOW_PSEUDO_TILED)) {
		return false;
	}
	const struct shale_core_monitor *monitor =
	    shale_core_monitor_find(model, place_of(model, id)->monitor);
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
	shale_model_update(model);
	return true;
}

bool shale_window_center(struct shale_model *model, shale_id id, int width, int height) {
	const struct shale_window *window = shale_window_find(model, id);
	if (window == NULL || width <= 0 || height <= 0) {
		return false;
	}
	const struct shale_core_monitor *monitor =
	    shale_core_monitor_find(model, place_of(model, id)->monitor);
	if (monitor == NULL) {
		return false;
	}
	struct shale_box over = monitor->area;
	if (is_visible(model, shale_window_find(model, window->parent)) &&
	    place_of(model, window->parent)->monitor == monitor->id) {
		over = place_of(model, window->parent)->box;
	}
	struct shale_box box = {over.x + (over.width - width) / 2,
				over.y + (over.height - height) / 2, width, height};
	return shale_window_set_box(model, id, shale_box_pull_in(box, monitor->area));
}

bool shale_window_move_to_subspace(struct shale_model *model, shale_id id, shale_id subspace) {
	struct shale_window *window = shale_window_find(model, id);
	if (window == NULL || shale_core_subspace_find(model, subspace) == NULL ||
	    window->subspace == 0 || window->subspace == subspace ||
	    !shale_table_has_room(&model->nodes, 2)) {
		return false;
	}
	shale_model_store_focus(model);
	enter_subspace(model, window, subspace);
	if (shale_window_has_space(window)) {
		shale_core_node_insert(model, window, false);
	}
	shale_model_update(model);
	shale_model_store_focus(model);
	return true;
}

bool shale_window_can_move_beside(const struct shale_model *model, shale_id id, shale_id target,
				  enum shale_direction side) {
	const struct shale_window *window = shale_window_find(model, id);
	const struct shale_window *other = shale_window_find(model, target);
	bool stacked = shale_direction_is_stacked(side);
	if (window == NULL || other == NULL || other == window || !shale_window_is_tiled(other) ||
	    shale_core_subspace_find(model, other->subspace)->layout != SHALE_LAYOUT_TREE) {
		return false;
	}
	const struct shale_core_node *moving = shale_core_node_find(model, window->node);
	const struct shale_core_node *beside = shale_core_node_find(model, other->node);
	if (moving != NULL && !moving->preselected && !beside->preselected) {
		/* It is already on that side. A preselected space between them would go. */
		const struct shale_core_node *near = shale_core_node_sharing(model, beside);
		const struct shale_core_node *there =
		    near != NULL ? shale_core_node_shown_neighbor(model, near,
								  !shale_direction_is_first(side))
				 : NULL;
		const struct shale_core_node_place *nodes = model->now.nodes;
		if (there != NULL && there == shale_core_node_sharing(model, moving) &&
		    shale_core_node_find(model, there->parent)->stacked == stacked &&
		    nodes[shale_id_row(near->id)].cells == 1 &&
		    nodes[shale_id_row(there->id)].cells == 1) {
			return false;
		}
	}
	return shale_core_node_has_room(model, other->subspace, other->node, stacked);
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
	shale_model_store_focus(model);
	enter_subspace(model, window, other->subspace);
	shale_core_node_insert_beside(model, window, other->node, side);
	shale_model_update(model);
	shale_model_store_focus(model);
	return true;
}

bool shale_window_move_next_to(struct shale_model *model, shale_id id, shale_id cell) {
	cell = shale_part_node(model, cell);
	struct shale_window *window = shale_window_find(model, id);
	const struct shale_core_subspace *subspace = shale_core_node_find_subspace(model, cell);
	if (window == NULL || subspace == NULL || !shale_window_is_tiled(window) ||
	    window->node == cell || !shale_core_node_takes_neighbor(model, subspace, cell) ||
	    !shale_table_has_room(&model->nodes, 2)) {
		return false;
	}
	shale_model_store_focus(model);
	enter_subspace(model, window, subspace->id);
	shale_model_update(model); /* its old cell is gone, which can change the longer side */
	shale_core_node_insert_next_to(model, window, cell);
	shale_model_update(model);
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
	struct search search = {.from = place->box,
				.direction = direction,
				.monitor = place->monitor,
				.exclude = id,
				.tiled_only = true};
	if (!model->now.subspaces[shale_id_row(window->subspace)].visible) {
		search.subspace = window->subspace;
	}
	target.monitor = place->monitor;
	target.window = find_window(model, &search);
	if (target.window == 0) {
		target.monitor = shale_core_monitor_find_toward(model, place->monitor, direction);
		search.monitor = target.monitor;
		search.subspace = 0;
		search.any_side = true;
		target.window = target.monitor != 0 ? find_window(model, &search) : 0;
	}
	return target;
}

bool shale_window_move_toward(struct shale_model *model, shale_id id,
			      enum shale_direction direction) {
	struct shale_target target = shale_window_find_target(model, id, direction);
	const struct shale_window *other = shale_window_find(model, target.window);
	if (target.monitor == 0) {
		return false;
	}
	if (other == NULL) {
		shale_id workspace = model->now.monitors[shale_id_row(target.monitor)].workspace;
		return workspace != 0 && shale_window_move_to_subspace(
					     model, id,
					     shale_core_subspace_find_for(
						 model, &model->now, workspace, target.monitor));
	}
	/* As a short drag: the edge that faces the window. When it is there already, they swap. */
	enum shale_direction facing = (enum shale_direction)((direction + 2) % 4);
	if (shale_window_move_beside(model, id, target.window, facing)) {
		return true;
	}
	if (target.monitor != place_of(model, id)->monitor) {
		return shale_window_move_to_subspace(model, id, other->subspace);
	}
	return shale_window_swap(model, id, target.window);
}

static void put_in_cell(struct shale_model *model, shale_id window_id, shale_id cell,
			shale_id subspace) {
	struct shale_window *window = shale_window_find(model, window_id);
	shale_core_node_find(model, cell)->window = window_id;
	if (window != NULL) {
		window->node = cell;
		window->subspace = subspace;
	}
}

static void swap_cells(struct shale_model *model, struct shale_core_node *a,
		       struct shale_core_node *b) {
	shale_id subspace_a = shale_core_node_find_subspace(model, a->id)->id;
	shale_id subspace_b = shale_core_node_find_subspace(model, b->id)->id;
	shale_id window = a->window;
	bool waits = a->waits;
	a->waits = b->waits;
	b->waits = waits;
	put_in_cell(model, b->window, a->id, subspace_a);
	put_in_cell(model, window, b->id, subspace_b);
}

bool shale_core_node_swap(struct shale_model *model, shale_id first, shale_id second) {
	bool to_first = (first & SHALE_KIND_MASK) == SHALE_KIND_SPACE;
	bool to_second = (second & SHALE_KIND_MASK) == SHALE_KIND_SPACE;
	struct shale_core_node *a = shale_core_node_find(model, shale_part_node(model, first));
	struct shale_core_node *b = shale_core_node_find(model, shale_part_node(model, second));
	if (a != NULL && b != NULL && (to_first || to_second)) {
		const struct shale_core_node *space = to_first ? a : b, *other = to_first ? b : a;
		return space == other ? shale_core_node_cancel_preselect(model, other->id)
				      : shale_window_move_next_to(model, other->window, space->id);
	}
	if (a == NULL || b == NULL || a == b || !shale_core_node_is_open_cell(model, a) ||
	    !shale_core_node_is_open_cell(model, b)) {
		return false;
	}
	shale_model_store_focus(model);
	if (shale_core_node_is_empty(a) || shale_core_node_is_empty(b)) {
		a->preselected = b->preselected = false;
	}
	swap_cells(model, a, b);
	shale_model_update(model);
	shale_model_store_focus(model);
	return true;
}

bool shale_window_swap(struct shale_model *model, shale_id first, shale_id second) {
	const struct shale_window *a = shale_window_find(model, first);
	const struct shale_window *b = shale_window_find(model, second);
	return a != NULL && b != NULL && shale_core_node_swap(model, a->node, b->node);
}

/* Carries the contents of the last cell along: each one moves one cell on. */
static bool rotate_cells(struct shale_model *model, shale_id id, bool forward, shale_id *last) {
	struct shale_core_node *node = shale_core_node_find(model, id);
	if (node == NULL) {
		return false;
	}
	if (node->first != 0) {
		bool moved = false;
		const struct shale_core_node *child = shale_core_node_end(model, node, !forward);
		for (; child != NULL; child = shale_core_node_neighbor(model, child, !forward)) {
			moved |= rotate_cells(model, child->id, forward, last);
		}
		return moved;
	}
	if (!shale_core_node_is_open_cell(model, node)) {
		return false;
	}
	node->preselected = false;
	bool moved = *last != 0;
	if (moved) {
		swap_cells(model, shale_core_node_find(model, *last), node);
	}
	*last = id;
	return moved;
}

bool shale_core_subspace_rotate_windows(struct shale_model *model, shale_id id, bool forward) {
	const struct shale_core_subspace *subspace = shale_core_subspace_find(model, id);
	shale_id last = 0;
	if (subspace == NULL) {
		return false;
	}
	bool moved = rotate_cells(model, subspace->root, forward, &last);
	shale_model_update(model); /* a preselection can end without a move */
	return moved;
}
