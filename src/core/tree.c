// SPDX-License-Identifier: BSD-2-Clause
/* The split tree of a section: insert, unlink, walk and turn. */
#include <stdlib.h>

#include "internal.h"

static int tiled_below(const struct shale_model *model, shale_id id) {
	const struct shale_node *node = shale_node_find(model, id);
	if (node == NULL) {
		return 0;
	}
	if (node->window != 0) {
		return shale_window_is_tiled(shale_window_find(model, node->window));
	}
	return tiled_below(model, node->child[0]) + tiled_below(model, node->child[1]);
}

/* `node` takes the place of `old` below its parent, or as the root. */
static void replace_node(struct shale_model *model, struct shale_section *section,
			 const struct shale_node *old, struct shale_node *node) {
	node->parent = old->parent;
	struct shale_node *parent = shale_node_find(model, old->parent);
	if (parent == NULL) {
		section->root = node->id;
	} else {
		parent->child[parent->child[1] == old->id] = node->id;
	}
}

void shale_node_unlink(struct shale_model *model, struct shale_window *window) {
	struct shale_node *cell = shale_node_find(model, window->node);
	if (cell == NULL) {
		return;
	}
	struct shale_section *section = shale_section_find(model, window->section);
	struct shale_node *parent = shale_node_find(model, cell->parent);
	if (parent == NULL) {
		section->root = 0;
	} else {
		shale_id sibling = parent->child[parent->child[0] == cell->id];
		replace_node(model, section, parent, shale_node_find(model, sibling));
		shale_table_remove(&model->nodes, parent->id);
	}
	shale_table_remove(&model->nodes, cell->id);
	window->node = 0;
}

/* Puts the window in a new cell on that side of the target. Target 0: the tree is empty. */
static bool insert_cell(struct shale_model *model, struct shale_window *window, shale_id target,
			struct split split, bool first) {
	if (!shale_table_has_room(&model->nodes, 2)) {
		return false;
	}
	struct shale_section *section = shale_section_find(model, window->section);
	struct shale_node *cell = shale_table_add(&model->nodes);
	cell->window = window->id;
	window->node = cell->id;
	if (target == 0) {
		section->root = cell->id;
		return true;
	}
	shale_id parent_id = ((struct shale_node *)shale_table_add(&model->nodes))->id;
	struct shale_node *parent = shale_node_find(model, parent_id);
	struct shale_node *beside = shale_node_find(model, target);
	cell = shale_node_find(model, window->node);
	replace_node(model, section, beside, parent);
	parent->stacked = split.stacked;
	parent->ratio = split.ratio;
	parent->child[first ? 0 : 1] = cell->id;
	parent->child[first ? 1 : 0] = beside->id;
	cell->parent = beside->parent = parent_id;
	return true;
}

shale_id shale_node_next_cell(const struct shale_model *model, shale_id root, shale_id id,
			      bool forward) {
	int near = forward ? 0 : 1;
	shale_id next = root;
	while (id != 0) {
		const struct shale_node *node = shale_node_find(model, id);
		const struct shale_node *parent = shale_node_find(model, node->parent);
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
	const struct shale_node *node = shale_node_find(model, next);
	while (node->window == 0) {
		int side = tiled_below(model, node->child[near]) > 0 ? near : !near;
		node = shale_node_find(model, node->child[side]);
	}
	return node->id;
}

static bool has_room(const struct shale_model *model, shale_id section, shale_id cell,
		     bool stacked) {
	struct shale_box area = model->now.sections[shale_id_row(section)].area;
	struct shale_box box = model->now.nodes[shale_id_row(cell)].box;
	return shale_box_extent(box, stacked) >= shale_section_min_size(model, area, stacked) * 2;
}

static bool splits_stacked(const struct shale_model *model, shale_id cell) {
	struct shale_box box = model->now.nodes[shale_id_row(cell)].box;
	return box.height > box.width;
}

/* The newest focused tiled window of the section, else the first one. */
static shale_id insertion_cell(const struct shale_model *model,
			       const struct shale_section *section) {
	shale_id cell = 0;
	uint64_t newest = 0;
	shale_for_each(struct shale_window, window, &model->windows) {
		if (window->section == section->id && window->node != 0 &&
		    shale_window_is_tiled(window) && window->focused > newest) {
			cell = window->node;
			newest = window->focused;
		}
	}
	return cell != 0 ? cell : shale_node_next_cell(model, section->root, 0, true);
}

bool shale_node_insert(struct shale_model *model, struct shale_window *window, bool needs_room) {
	const struct shale_section *section = shale_section_find(model, window->section);
	shale_id target = insertion_cell(model, section);
	if (target == 0) {
		/* Only cells of floating and fullscreen windows, or nothing. */
		struct shale_box area = model->now.sections[shale_id_row(section->id)].area;
		return insert_cell(
		    model, window, section->root,
		    (struct split){area.height > area.width, model->layout.split_ratio, 0}, false);
	}
	struct shale_node *node = shale_node_find(model, target);
	if (node->preselected) {
		node->preselected = false;
		return insert_cell(
		    model, window, target,
		    (struct split){shale_direction_is_stacked(node->preselect_direction),
				   node->preselect_ratio, 0},
		    shale_direction_is_first(node->preselect_direction));
	}
	/* In monocle each window has the whole section. */
	needs_room = needs_room && section->layout == SHALE_LAYOUT_TREE;
	if (needs_room && !has_room(model, section->id, target, splits_stacked(model, target))) {
		target = 0;
		do {
			target = shale_node_next_cell(model, section->root, target, true);
		} while (target != 0 &&
			 !has_room(model, section->id, target, splits_stacked(model, target)));
		if (target == 0) {
			return false;
		}
	}
	return insert_cell(
	    model, window, target,
	    (struct split){splits_stacked(model, target), model->layout.split_ratio, 0}, false);
}

/* The next split up that has tiled windows on both sides. *index: the side where the node is. */
static struct shale_node *split_above(const struct shale_model *model,
				      const struct shale_node *node, int *index) {
	struct shale_node *parent = shale_node_find(model, node->parent);
	while (parent != NULL) {
		*index = parent->child[1] == node->id;
		if (model->now.nodes[shale_id_row(parent->child[!*index])].tiled > 0) {
			return parent;
		}
		node = parent;
		parent = shale_node_find(model, node->parent);
	}
	return NULL;
}

bool shale_node_can_insert_beside(const struct shale_model *model,
				  const struct shale_window *window,
				  const struct shale_window *target, enum shale_direction side) {
	const struct shale_node *moving = shale_node_find(model, window->node);
	const struct shale_node *beside = shale_node_find(model, target->node);
	bool stacked = shale_direction_is_stacked(side);
	if (target == window || beside == NULL || !shale_window_is_tiled(target) ||
	    shale_section_find(model, target->section)->layout != SHALE_LAYOUT_TREE) {
		return false;
	}
	if (moving != NULL) {
		/* It is already on that side. */
		int moving_index = 0, target_index = 0;
		const struct shale_node *parent = split_above(model, moving, &moving_index);
		if (parent != NULL && parent == split_above(model, beside, &target_index) &&
		    model->now.nodes[shale_id_row(parent->id)].tiled == 2 &&
		    parent->stacked == stacked &&
		    (moving_index == 0) == shale_direction_is_first(side)) {
			return false;
		}
	}
	return has_room(model, target->section, target->node, stacked);
}

bool shale_node_insert_beside(struct shale_model *model, struct shale_window *window,
			      shale_id target, enum shale_direction side) {
	shale_node_find(model, target)->preselected = false;
	return insert_cell(model, window, target,
			   (struct split){shale_direction_is_stacked(side), 0.5, 0},
			   shale_direction_is_first(side));
}

bool shale_window_resize(struct shale_model *model, shale_id id, enum shale_direction side,
			 int delta) {
	const struct shale_window *window = shale_window_find(model, id);
	if (window == NULL || !shale_window_is_tiled(window) ||
	    shale_section_find(model, window->section)->layout != SHALE_LAYOUT_TREE) {
		return false;
	}
	bool stacked = shale_direction_is_stacked(side);
	int index = 0;
	struct shale_node *split = split_above(model, shale_node_find(model, window->node), &index);
	while (split != NULL &&
	       (split->stacked != stacked || (index == 1) != shale_direction_is_first(side))) {
		split = split_above(model, split, &index);
	}
	if (split == NULL) {
		return false;
	}
	const struct shale_node_place *nodes = model->now.nodes;
	struct shale_box area = model->now.sections[shale_id_row(window->section)].area;
	int extent = shale_box_extent(nodes[shale_id_row(split->id)].box, stacked);
	int minimum = shale_section_min_size(model, area, stacked);
	int first = shale_box_extent(nodes[shale_id_row(split->child[0])].box, stacked);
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

static void swap_children(struct shale_node *node) {
	shale_id first = node->child[0];
	node->child[0] = node->child[1];
	node->child[1] = first;
	node->ratio = 1 - node->ratio;
}

static void turn_preselection(struct shale_node *node, enum shale_direction direction) {
	if (shale_direction_is_first(direction) !=
	    shale_direction_is_first(node->preselect_direction)) {
		node->preselect_ratio = 1 - node->preselect_ratio;
	}
	node->preselect_direction = direction;
}

static void rotate_node(struct shale_model *model, shale_id id, int quarters) {
	struct shale_node *node = shale_node_find(model, id);
	if (node == NULL) {
		return;
	}
	if (node->window != 0) {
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

bool shale_node_rotate(struct shale_model *model, shale_id id, int degrees) {
	if (shale_node_find(model, id) == NULL ||
	    (degrees != 90 && degrees != 180 && degrees != 270)) {
		return false;
	}
	rotate_node(model, id, degrees / 90);
	shale_model_update(model);
	return true;
}

static void flip_node(struct shale_model *model, shale_id id, bool stacked) {
	struct shale_node *node = shale_node_find(model, id);
	if (node == NULL) {
		return;
	}
	if (node->window != 0) {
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

bool shale_node_flip(struct shale_model *model, shale_id id, enum shale_axis axis) {
	if (shale_node_find(model, id) == NULL) {
		return false;
	}
	flip_node(model, id, axis == SHALE_HORIZONTAL);
	shale_model_update(model);
	return true;
}

static void set_ratios(struct shale_model *model, shale_id id, bool balance) {
	struct shale_node *node = shale_node_find(model, id);
	if (node == NULL || node->window != 0) {
		return;
	}
	node->ratio = 0.5;
	int first = model->now.nodes[shale_id_row(node->child[0])].tiled;
	int second = model->now.nodes[shale_id_row(node->child[1])].tiled;
	if (balance && first > 0 && second > 0) {
		node->ratio = (double)first / (first + second);
	}
	set_ratios(model, node->child[0], balance);
	set_ratios(model, node->child[1], balance);
}

bool shale_node_equalize(struct shale_model *model, shale_id id) {
	if (shale_node_find(model, id) == NULL) {
		return false;
	}
	set_ratios(model, id, false);
	shale_model_update(model);
	return true;
}

bool shale_node_balance(struct shale_model *model, shale_id id) {
	if (shale_node_find(model, id) == NULL) {
		return false;
	}
	set_ratios(model, id, true);
	shale_model_update(model);
	return true;
}
