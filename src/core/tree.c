// SPDX-License-Identifier: BSD-2-Clause
/* The split tree of a subspace: insert, unlink, walk and turn. */
#include <stdlib.h>

#include "internal.h"

static int tiled_below(const struct shale_model *model, shale_id id) {
	const struct shale_core_node *node = shale_core_node_find(model, id);
	if (node == NULL) {
		return 0;
	}
	if (node->window != 0) {
		return shale_window_is_tiled(shale_window_find(model, node->window));
	}
	return tiled_below(model, node->child[0]) + tiled_below(model, node->child[1]);
}

/* `node` takes the place of `old` below its parent, or as the root. */
static void replace_node(struct shale_model *model, struct shale_core_subspace *subspace,
			 const struct shale_core_node *old, struct shale_core_node *node) {
	node->parent = old->parent;
	struct shale_core_node *parent = shale_core_node_find(model, old->parent);
	if (parent == NULL) {
		subspace->root = node->id;
	} else {
		parent->child[parent->child[1] == old->id] = node->id;
	}
}

/* The cell of the newest focused tiled window of the subspace, or 0. */
static shale_id newest_cell(const struct shale_model *model, shale_id subspace, shale_id except) {
	shale_id cell = 0;
	uint64_t newest = 0;
	shale_for_each(struct shale_window, window, &model->windows) {
		if (window->subspace == subspace && window->node != 0 && window->node != except &&
		    shale_window_is_tiled(window) && window->focused > newest) {
			cell = window->node;
			newest = window->focused;
		}
	}
	return cell;
}

static int open_cells(const struct shale_model *model, shale_id id) {
	const struct shale_core_node *node = shale_core_node_find(model, id);
	if (node == NULL || node->child[0] == 0) {
		return shale_core_node_is_open_cell(model, node);
	}
	return open_cells(model, node->child[0]) + open_cells(model, node->child[1]);
}

static shale_id first_open_cell(const struct shale_model *model, shale_id id) {
	const struct shale_core_node *node = shale_core_node_find(model, id);
	if (node == NULL || node->child[0] == 0) {
		return shale_core_node_is_open_cell(model, node) ? id : 0;
	}
	shale_id cell = first_open_cell(model, node->child[0]);
	return cell != 0 ? cell : first_open_cell(model, node->child[1]);
}

static void remove_cell(struct shale_model *model, struct shale_core_subspace *subspace,
			const struct shale_core_node *cell) {
	const struct shale_core_node *parent = shale_core_node_find(model, cell->parent);
	bool chosen = subspace->cell == cell->id;
	if (chosen) {
		subspace->cell = newest_cell(model, subspace->id, cell->id);
	}
	if (parent == NULL) {
		subspace->root = 0;
	} else {
		shale_id sibling = parent->child[parent->child[0] == cell->id];
		if (chosen && subspace->cell == 0) {
			subspace->cell = first_open_cell(model, sibling);
		}
		replace_node(model, subspace, parent, shale_core_node_find(model, sibling));
		shale_table_remove(&model->nodes, parent->id);
	}
	shale_table_remove(&model->nodes, cell->id);
}

bool shale_core_node_merge(struct shale_model *model, struct shale_core_subspace *from,
			   struct shale_core_subspace *to) {
	shale_id first = to->root, second = from->root;
	if (model->now.subspaces[shale_id_row(from->id)].visible ||
	    first_open_cell(model, first) == 0) {
		to->cell = from->cell;
	}
	if (first == 0 || second == 0) {
		to->root = first != 0 ? first : second;
		from->root = 0;
		return true;
	}
	struct shale_core_node *parent = shale_table_add(&model->nodes);
	if (parent == NULL) {
		return false;
	}
	struct shale_box area = model->now.subspaces[shale_id_row(to->id)].area;
	int cells = model->now.nodes[shale_id_row(first)].cells;
	int all = cells + model->now.nodes[shale_id_row(second)].cells;
	parent->stacked = area.height > area.width;
	parent->ratio = all > 0 ? (double)cells / all : 0.5; /* each cell gets the same share */
	parent->child[0] = first;
	parent->child[1] = second;
	shale_core_node_find(model, first)->parent = parent->id;
	shale_core_node_find(model, second)->parent = parent->id;
	to->root = parent->id;
	from->root = 0;
	return true;
}

void shale_core_node_unlink(struct shale_model *model, struct shale_window *window) {
	const struct shale_core_node *cell = shale_core_node_find(model, window->node);
	if (cell != NULL) {
		remove_cell(model, shale_core_subspace_find(model, window->subspace), cell);
		window->node = 0;
	}
}

static void fill_cell(struct shale_model *model, struct shale_window *window, shale_id cell) {
	struct shale_core_node *node = shale_core_node_find(model, cell);
	node->waits = false;
	node->window = window->id;
	window->node = cell;
	shale_core_subspace_find(model, window->subspace)->cell = cell;
}

/* Where a new cell goes: on one side of the target. Target 0: the tree is empty. */
struct spot {
	shale_id target;
	struct split split;
	bool first;
};

/* Adds an empty cell. Returns 0 when the table is full. */
static shale_id add_cell(struct shale_model *model, struct shale_core_subspace *subspace,
			 struct spot spot) {
	if (!shale_table_has_room(&model->nodes, 2)) {
		return 0;
	}
	shale_id id = ((struct shale_core_node *)shale_table_add(&model->nodes))->id;
	if (spot.target == 0) {
		subspace->root = id;
		return id;
	}
	struct shale_core_node *parent = shale_table_add(&model->nodes);
	struct shale_core_node *beside = shale_core_node_find(model, spot.target);
	replace_node(model, subspace, beside, parent);
	parent->stacked = spot.split.stacked;
	parent->ratio = spot.split.ratio;
	parent->child[spot.first ? 0 : 1] = id;
	parent->child[spot.first ? 1 : 0] = beside->id;
	beside->parent = shale_core_node_find(model, id)->parent = parent->id;
	return id;
}

static bool insert_cell(struct shale_model *model, struct shale_window *window, struct spot spot) {
	shale_id cell = add_cell(model, shale_core_subspace_find(model, window->subspace), spot);
	if (cell == 0) {
		return false;
	}
	fill_cell(model, window, cell);
	return true;
}

shale_id shale_core_node_next_cell(const struct shale_model *model, shale_id root, shale_id id,
				   bool forward) {
	int near = forward ? 0 : 1;
	shale_id next = root;
	while (id != 0) {
		const struct shale_core_node *node = shale_core_node_find(model, id);
		const struct shale_core_node *parent = shale_core_node_find(model, node->parent);
		if (id == root || parent == NULL) {
			return 0;
		}
		if (parent->child[near] == id && tiled_below(model, parent->child[!near]) > 0) {
			next = parent->child[!near];
			break;
		}
		id = parent->id;
	}
	if (tiled_below(model, next) == 0) {
		return 0;
	}
	const struct shale_core_node *node = shale_core_node_find(model, next);
	while (node->window == 0) {
		int side = tiled_below(model, node->child[near]) > 0 ? near : !near;
		node = shale_core_node_find(model, node->child[side]);
	}
	return node->id;
}

bool shale_core_node_has_room(const struct shale_model *model, shale_id subspace, shale_id cell,
			      bool stacked) {
	struct shale_box area = model->now.subspaces[shale_id_row(subspace)].area;
	struct shale_box box = model->now.nodes[shale_id_row(cell)].box;
	const struct shale_core_subspace *owner = shale_core_subspace_find(model, subspace);
	return shale_box_extent(box, stacked) >=
	       shale_core_subspace_min_size(owner, area, stacked) * 2;
}

static bool splits_stacked(const struct shale_model *model, shale_id cell) {
	struct shale_box box = model->now.nodes[shale_id_row(cell)].box;
	return box.height > box.width;
}

/* Also after the window of the chosen cell floated away from it. */
static shale_id insertion_cell(const struct shale_model *model,
			       const struct shale_core_subspace *subspace) {
	if (shale_core_node_is_open_cell(model, shale_core_node_find(model, subspace->cell))) {
		return subspace->cell;
	}
	shale_id cell = newest_cell(model, subspace->id, 0);
	return cell != 0 ? cell : first_open_cell(model, subspace->root);
}

shale_id shale_core_subspace_find_cell(const struct shale_model *model, shale_id id) {
	const struct shale_core_subspace *subspace = shale_core_subspace_find(model, id);
	return subspace != NULL ? insertion_cell(model, subspace) : 0;
}

bool shale_core_node_choose(struct shale_model *model, shale_id id) {
	if (!shale_core_node_is_open_cell(model, shale_core_node_find(model, id))) {
		return false;
	}
	shale_core_node_find_subspace(model, id)->cell = id;
	return true;
}

/* In monocle each window has the whole subspace, and a preselected space is there already. */
static bool needs_room(const struct shale_core_subspace *subspace,
		       const struct shale_core_node *cell) {
	return subspace->layout == SHALE_LAYOUT_TREE && !cell->preselected;
}

/* The spot beside a cell: its preselected space, which this ends, or its longer side. */
static struct spot take_spot(struct shale_model *model, shale_id target) {
	struct shale_core_node *node = shale_core_node_find(model, target);
	if (!node->preselected) {
		return (struct spot){
		    target, {splits_stacked(model, target), model->layout.split_ratio, 0}, false};
	}
	node->preselected = false;
	return (struct spot){
	    target,
	    {shale_direction_is_stacked(node->preselect_direction), node->preselect_ratio, 0},
	    shale_direction_is_first(node->preselect_direction)};
}

static shale_id waiting_cell(const struct shale_model *model, shale_id id) {
	const struct shale_core_node *node = shale_core_node_find(model, id);
	if (node == NULL || node->waits) {
		return id;
	}
	shale_id found = waiting_cell(model, node->child[0]);
	return found != 0 ? found : waiting_cell(model, node->child[1]);
}

/* The spot beside all that is in a subspace without an open cell. */
static struct spot root_spot(const struct shale_model *model,
			     const struct shale_core_subspace *subspace) {
	struct shale_box area = model->now.subspaces[shale_id_row(subspace->id)].area;
	return (struct spot){
	    subspace->root, {area.height > area.width, model->layout.split_ratio, 0}, false};
}

bool shale_core_node_insert(struct shale_model *model, struct shale_window *window, bool opens) {
	const struct shale_core_subspace *subspace =
	    shale_core_subspace_find(model, window->subspace);
	shale_id target = insertion_cell(model, subspace);
	const struct shale_core_node *node = shale_core_node_find(model, target);
	if (opens && node != NULL && !node->preselected) {
		shale_id empty = waiting_cell(model, subspace->root);
		if (empty == 0 && node->window == 0 && open_cells(model, subspace->root) == 1) {
			empty = target;
		}
		if (empty != 0) {
			fill_cell(model, window, empty);
			return true;
		}
	}
	if (target == 0) {
		return insert_cell(model, window, root_spot(model, subspace));
	}
	if (opens && needs_room(subspace, shale_core_node_find(model, target)) &&
	    !shale_core_node_has_room(model, subspace->id, target, splits_stacked(model, target))) {
		target = 0;
		do {
			target = shale_core_node_next_cell(model, subspace->root, target, true);
		} while (target != 0 && !shale_core_node_has_room(model, subspace->id, target,
								  splits_stacked(model, target)));
		if (target == 0) {
			return false;
		}
	}
	return insert_cell(model, window, take_spot(model, target));
}

struct shale_core_subspace *shale_core_node_find_subspace(const struct shale_model *model,
							  shale_id id) {
	const struct shale_core_node *node = shale_core_node_find(model, id);
	while (node != NULL && node->parent != 0) {
		node = shale_core_node_find(model, node->parent);
	}
	shale_for_each(struct shale_core_subspace, subspace, &model->subspaces) {
		if (node != NULL && subspace->root == node->id) {
			return subspace;
		}
	}
	return NULL;
}

bool shale_core_node_is_open_cell(const struct shale_model *model,
				  const struct shale_core_node *node) {
	if (node == NULL || node->window == 0) {
		return node != NULL && shale_core_node_is_empty(node);
	}
	return shale_window_is_tiled(shale_window_find(model, node->window));
}

bool shale_core_node_takes_neighbor(const struct shale_model *model,
				    const struct shale_core_subspace *subspace, shale_id cell) {
	const struct shale_core_node *node = shale_core_node_find(model, cell);
	return shale_core_node_is_open_cell(model, node) &&
	       (!needs_room(subspace, node) ||
		shale_core_node_has_room(model, subspace->id, cell, splits_stacked(model, cell)));
}

bool shale_core_node_insert_next_to(struct shale_model *model, struct shale_window *window,
				    shale_id cell) {
	return insert_cell(model, window, take_spot(model, cell));
}

shale_id shale_core_subspace_insert_empty_cell(struct shale_model *model, shale_id subspace_id,
					       shale_id beside, bool waits) {
	shale_core_subspace_open(model, subspace_id);
	struct shale_core_subspace *subspace = shale_core_subspace_find(model, subspace_id);
	if (subspace == NULL ||
	    (beside != 0 && shale_core_node_find_subspace(model, beside) != subspace) ||
	    !shale_table_has_room(&model->nodes, 2)) {
		return 0;
	}
	if (beside == 0) {
		beside = insertion_cell(model, subspace);
	}
	struct spot spot = root_spot(model, subspace);
	if (beside != 0) {
		if (!shale_core_node_takes_neighbor(model, subspace, beside)) {
			return 0;
		}
		spot = take_spot(model, beside);
	} else if (subspace->root != 0 &&
		   model->now.nodes[shale_id_row(subspace->root)].cells > 0 &&
		   !shale_core_node_has_room(model, subspace->id, subspace->root,
					     spot.split.stacked)) {
		return 0;
	}
	/* The user looks at a waiting cell next. A void only takes space. */
	shale_id chosen = insertion_cell(model, subspace);
	shale_id id = add_cell(model, subspace, spot);
	shale_core_node_find(model, id)->waits = waits;
	subspace->cell = waits || chosen == 0 ? id : chosen;
	shale_model_update(model);
	return id;
}

bool shale_core_node_split_even(struct shale_model *model, shale_id id, enum shale_direction side,
				int count) {
	struct shale_core_node *node = shale_core_node_find(model, id);
	struct shale_core_subspace *subspace = shale_core_node_find_subspace(model, id);
	if (subspace == NULL || !shale_core_node_is_open_cell(model, node) || count < 2) {
		return false;
	}
	bool stacked = shale_direction_is_stacked(side);
	bool first = shale_direction_is_first(side);
	int minimum = shale_core_subspace_min_size(
	    subspace, model->now.subspaces[shale_id_row(subspace->id)].area, stacked);
	int extent = shale_box_extent(model->now.nodes[shale_id_row(id)].box, stacked);
	if (extent / count < (minimum > 1 ? minimum : 1) ||
	    !shale_table_has_room(&model->nodes, 2 * (uint32_t)(count - 1))) {
		return false;
	}
	node->preselected = false;
	subspace->cell = id;
	for (int left = count; left > 1; left--) {
		shale_id cell =
		    add_cell(model, subspace, (struct spot){id, {stacked, 1.0 / left, 0}, first});
		shale_core_node_find(model, cell)->waits = true;
		if (!first) {
			id = cell;
		}
	}
	shale_model_update(model);
	return true;
}

bool shale_core_node_preselect(struct shale_model *model, shale_id id, enum shale_direction side,
			       double ratio) {
	struct shale_core_node *node = shale_core_node_find(model, id);
	if (!shale_core_node_is_open_cell(model, node) || !(ratio >= 0 && ratio <= 1)) {
		return false;
	}
	node->preselected = true;
	node->preselect_direction = side;
	node->preselect_ratio = ratio;
	shale_model_update(model);
	return true;
}

bool shale_core_node_cancel_preselect(struct shale_model *model, shale_id id) {
	struct shale_core_node *node = shale_core_node_find(model, id);
	if (node == NULL || !node->preselected) {
		return false;
	}
	node->preselected = false;
	shale_model_update(model);
	return true;
}

bool shale_core_node_set_waiting(struct shale_model *model, shale_id id, bool waits) {
	struct shale_core_node *node = shale_core_node_find(model, id);
	if (node == NULL || !shale_core_node_is_empty(node) || node->waits == waits) {
		return false;
	}
	node->waits = waits;
	shale_model_update(model);
	return true;
}

bool shale_core_node_remove_empty(struct shale_model *model, shale_id id) {
	const struct shale_core_node *node = shale_core_node_find(model, id);
	if (node == NULL || !shale_core_node_is_empty(node)) {
		return false;
	}
	remove_cell(model, shale_core_node_find_subspace(model, id), node);
	shale_model_update(model);
	return true;
}

struct shale_core_node *shale_core_node_split_above(const struct shale_model *model,
						    const struct shale_core_node *node,
						    int *index) {
	struct shale_core_node *parent = shale_core_node_find(model, node->parent);
	while (parent != NULL) {
		*index = parent->child[1] == node->id;
		if (model->now.nodes[shale_id_row(parent->child[!*index])].cells > 0) {
			return parent;
		}
		node = parent;
		parent = shale_core_node_find(model, node->parent);
	}
	return NULL;
}

bool shale_core_node_insert_beside(struct shale_model *model, struct shale_window *window,
				   shale_id target, enum shale_direction side) {
	shale_core_node_find(model, target)->preselected = false;
	return insert_cell(model, window,
			   (struct spot){target,
					 {shale_direction_is_stacked(side), 0.5, 0},
					 shale_direction_is_first(side)});
}

shale_id shale_core_node_find_split(const struct shale_model *model, shale_id cell,
				    enum shale_direction side) {
	const struct shale_core_node *node = shale_core_node_find(model, cell);
	const struct shale_core_subspace *subspace = shale_core_node_find_subspace(model, cell);
	int index = 0;
	if (subspace == NULL || subspace->layout != SHALE_LAYOUT_TREE ||
	    !shale_core_node_is_open_cell(model, node)) {
		return 0;
	}
	do {
		node = shale_core_node_split_above(model, node, &index);
	} while (node != NULL && (node->stacked != shale_direction_is_stacked(side) ||
				  (index == 1) != shale_direction_is_first(side)));
	return node != NULL ? node->id : 0;
}

bool shale_core_node_move_split(struct shale_model *model, shale_id id, int delta) {
	struct shale_core_node *split = shale_core_node_find(model, id);
	const struct shale_core_node_place *nodes = model->now.nodes;
	if (split == NULL || split->child[0] == 0 ||
	    nodes[shale_id_row(split->child[0])].cells == 0 ||
	    nodes[shale_id_row(split->child[1])].cells == 0) {
		return false;
	}
	const struct shale_core_subspace *subspace = shale_core_node_find_subspace(model, id);
	struct shale_box area = model->now.subspaces[shale_id_row(subspace->id)].area;
	int extent = shale_box_extent(nodes[shale_id_row(id)].box, split->stacked);
	int minimum = shale_core_subspace_min_size(subspace, area, split->stacked);
	int first = shale_box_extent(nodes[shale_id_row(split->child[0])].box, split->stacked);
	long moved = (long)first + delta;
	if (moved > extent - minimum) {
		moved = extent - minimum;
	}
	if (moved < minimum) {
		moved = minimum;
	}
	if (extent < minimum * 2 || moved == first) {
		return false;
	}
	split->ratio = (double)moved / extent;
	shale_model_update(model);
	return true;
}

bool shale_core_node_set_ratio(struct shale_model *model, shale_id id, double ratio) {
	struct shale_core_node *node = shale_core_node_find(model, id);
	int index = 0;
	if (node == NULL || !(ratio >= 0 && ratio <= 1)) {
		return false;
	}
	struct shale_core_node *split = shale_core_node_split_above(model, node, &index);
	if (node->preselected &&
	    !shale_core_node_find_subspace(model, id)->settings.preselect_covers) {
		node->preselect_ratio = ratio;
	} else if (split != NULL) {
		split->ratio = ratio;
	} else {
		return false;
	}
	shale_model_update(model);
	return true;
}

static void swap_children(struct shale_core_node *node) {
	shale_id first = node->child[0];
	node->child[0] = node->child[1];
	node->child[1] = first;
	node->ratio = 1 - node->ratio;
}

static void turn_preselection(struct shale_core_node *node, enum shale_direction direction) {
	if (shale_direction_is_first(direction) !=
	    shale_direction_is_first(node->preselect_direction)) {
		node->preselect_ratio = 1 - node->preselect_ratio;
	}
	node->preselect_direction = direction;
}

static void rotate_node(struct shale_model *model, shale_id id, int quarters) {
	struct shale_core_node *node = shale_core_node_find(model, id);
	if (node == NULL) {
		return;
	}
	if (node->child[0] == 0) {
		turn_preselection(
		    node, (enum shale_direction)((node->preselect_direction + quarters) % 4));
		return;
	}
	if (quarters == 2 || (quarters == 1) == node->stacked) {
		swap_children(node);
	}
	node->stacked ^= quarters != 2;
	rotate_node(model, node->child[0], quarters);
	rotate_node(model, node->child[1], quarters);
}

bool shale_core_node_rotate(struct shale_model *model, shale_id id, int degrees) {
	if (shale_core_node_find(model, id) == NULL ||
	    (degrees != 90 && degrees != 180 && degrees != 270)) {
		return false;
	}
	rotate_node(model, id, degrees / 90);
	shale_model_update(model);
	return true;
}

static void flip_node(struct shale_model *model, shale_id id, bool stacked) {
	struct shale_core_node *node = shale_core_node_find(model, id);
	if (node == NULL) {
		return;
	}
	if (node->child[0] == 0) {
		if (shale_direction_is_stacked(node->preselect_direction) == stacked) {
			turn_preselection(
			    node, (enum shale_direction)((node->preselect_direction + 2) % 4));
		}
		return;
	}
	if (node->stacked == stacked) {
		swap_children(node);
	}
	flip_node(model, node->child[0], stacked);
	flip_node(model, node->child[1], stacked);
}

bool shale_core_node_flip(struct shale_model *model, shale_id id, enum shale_axis axis) {
	if (shale_core_node_find(model, id) == NULL) {
		return false;
	}
	flip_node(model, id, axis == SHALE_HORIZONTAL);
	shale_model_update(model);
	return true;
}

static void set_ratios(struct shale_model *model, shale_id id, bool balance) {
	struct shale_core_node *node = shale_core_node_find(model, id);
	if (node == NULL || node->child[0] == 0) {
		return;
	}
	int first = model->now.nodes[shale_id_row(node->child[0])].cells;
	int second = model->now.nodes[shale_id_row(node->child[1])].cells;
	if (!balance) {
		node->ratio = 0.5;
	} else if (first > 0 && second > 0) { /* else it does not show, and a window can return */
		node->ratio = (double)first / (first + second);
	}
	set_ratios(model, node->child[0], balance);
	set_ratios(model, node->child[1], balance);
}

bool shale_core_node_equalize(struct shale_model *model, shale_id id) {
	if (shale_core_node_find(model, id) == NULL) {
		return false;
	}
	set_ratios(model, id, false);
	shale_model_update(model);
	return true;
}

bool shale_core_node_balance(struct shale_model *model, shale_id id) {
	if (shale_core_node_find(model, id) == NULL) {
		return false;
	}
	set_ratios(model, id, true);
	shale_model_update(model);
	return true;
}
