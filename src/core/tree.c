// SPDX-License-Identifier: BSD-2-Clause
/* The split tree of a subspace: insert, unlink, walk and turn. */
#include <math.h>
#include <stdlib.h>

#include "internal.h"

/* A share is never 0, so that the others can always grow in proportion. */
static double positive_share(double share) {
	const double least = 1e-12;
	return share > least ? share : least;
}

struct shale_node *shale_node_end(const struct shale_model *model, const struct shale_node *split,
				  bool forward) {
	struct shale_node *end = NULL;
	shale_for_each_child(child, model, split) {
		end = child;
		if (forward) {
			break;
		}
	}
	return end;
}

struct shale_node *shale_node_neighbor(const struct shale_model *model,
				       const struct shale_node *node, bool forward) {
	const struct shale_node *parent = shale_node_find(model, node->parent);
	if (forward || parent == NULL) {
		return forward ? shale_node_find(model, node->next) : NULL;
	}
	struct shale_node *before = NULL;
	shale_for_each_child(child, model, parent) {
		if (child->id == node->id) {
			break;
		}
		before = child;
	}
	return before;
}

static bool has_space(const struct shale_model *model, const struct shale_node *node) {
	return model->now.nodes[shale_id_row(node->id)].cells > 0;
}

struct shale_node *shale_node_shown_neighbor(const struct shale_model *model,
					     const struct shale_node *node, bool forward) {
	struct shale_node *neighbor = shale_node_neighbor(model, node, forward);
	while (neighbor != NULL && !has_space(model, neighbor)) {
		neighbor = shale_node_neighbor(model, neighbor, forward);
	}
	return neighbor;
}

const struct shale_node *shale_node_sharing(const struct shale_model *model,
					    const struct shale_node *node) {
	while (node != NULL && shale_node_shown_neighbor(model, node, true) == NULL &&
	       shale_node_shown_neighbor(model, node, false) == NULL) {
		node = shale_node_find(model, node->parent);
	}
	return node;
}

/* Of all children that have space. */
static double shown_shares(const struct shale_model *model, const struct shale_node *split) {
	double shares = 0;
	shale_for_each_child(child, model, split) {
		shares += has_space(model, child) ? child->share : 0;
	}
	return shares;
}

static int tiled_below(const struct shale_model *model, shale_id id) {
	const struct shale_node *node = shale_node_find(model, id);
	if (node == NULL) {
		return 0;
	}
	if (node->window != 0) {
		return shale_node_find_tile(model, node) != NULL;
	}
	int count = 0;
	shale_for_each_child(child, model, node) { count += tiled_below(model, child->id); }
	return count;
}

/* The field that names the node: of the child before it, its split or its subspace. */
static shale_id *link_to(struct shale_model *model, struct shale_subspace *subspace,
			 const struct shale_node *node) {
	struct shale_node *parent = shale_node_find(model, node->parent);
	struct shale_node *before = shale_node_neighbor(model, node, false);
	return parent == NULL ? &subspace->root : before == NULL ? &parent->first : &before->next;
}

/* `node` takes the place of `old` and its share. */
static void replace_node(struct shale_model *model, struct shale_subspace *subspace,
			 const struct shale_node *old, struct shale_node *node) {
	*link_to(model, subspace, old) = node->id;
	node->parent = old->parent;
	node->next = old->next;
	node->share = old->share;
	node->width = old->width;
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
	const struct shale_node *node = shale_node_find(model, id);
	if (node == NULL || node->first == 0) {
		return shale_node_is_open_cell(model, node);
	}
	int count = 0;
	shale_for_each_child(child, model, node) { count += open_cells(model, child->id); }
	return count;
}

static shale_id first_open_cell(const struct shale_model *model, shale_id id) {
	const struct shale_node *node = shale_node_find(model, id);
	if (node == NULL || node->first == 0) {
		return shale_node_is_open_cell(model, node) ? id : 0;
	}
	shale_for_each_child(child, model, node) {
		shale_id cell = first_open_cell(model, child->id);
		if (cell != 0) {
			return cell;
		}
	}
	return 0;
}

/* The preselected space shows as a cell of its own. */
static bool shows_space(const struct shale_model *model, const struct shale_node *node) {
	return node->preselected && shale_node_is_open_cell(model, node);
}

shale_id shale_node_ref_node(const struct shale_model *model, shale_id id) {
	const struct shale_window *window = shale_window_find(model, id);
	if (window != NULL) {
		return window->node;
	}
	shale_id kind = id & SHALE_KIND_MASK;
	const struct shale_node *node =
	    shale_node_find(model, (id & ~SHALE_KIND_MASK) | SHALE_KIND_NODE);
	if (kind == 0 || node == NULL || (kind != SHALE_KIND_NODE && !shows_space(model, node))) {
		return 0;
	}
	return node->id;
}

static struct shale_node_ref tab_part(const struct shale_window *tab) {
	return (struct shale_node_ref){tab->id, tab->node, tab->id, SHALE_NODE_REF_WINDOW};
}

static struct shale_node_ref cell_part(const struct shale_model *model,
				       const struct shale_node *cell) {
	const struct shale_window *tile = shale_node_find_tile(model, cell);
	return tile != NULL ? tab_part(tile)
			    : (struct shale_node_ref){cell->id, cell->id, 0, SHALE_NODE_REF_EMPTY};
}

/* A tile of the cell with a higher rank than the window, also a minimized one. NULL: the first
 * one. */
static const struct shale_window *next_tile(const struct shale_model *model, shale_id cell,
					    const struct shale_window *after) {
	const struct shale_window *next = NULL;
	shale_for_each(struct shale_window, window, &model->windows) {
		if (window->node == cell && shale_window_is_tiled(window) &&
		    (after == NULL || window->rank > after->rank) &&
		    (next == NULL || window->rank < next->rank)) {
			next = window;
		}
	}
	return next;
}

static struct shale_node_ref first_part(const struct shale_model *model,
					const struct shale_node *cell) {
	const struct shale_window *first = next_tile(model, cell->id, NULL);
	return first != NULL ? tab_part(first) : cell_part(model, cell);
}

static struct shale_node_ref space_part(const struct shale_node *cell) {
	return (struct shale_node_ref){cell->id | SHALE_KIND_SPACE, cell->id, 0,
				       SHALE_NODE_REF_PRESELECTION};
}

struct shale_node_ref shale_node_ref_find(const struct shale_model *model, shale_id id) {
	const struct shale_window *window = shale_window_find(model, id);
	if (window != NULL) {
		bool tiled = shale_window_is_tiled(window);
		return (struct shale_node_ref){id, tiled ? window->node : 0, id,
					       SHALE_NODE_REF_WINDOW};
	}
	const struct shale_node *node = shale_node_find(model, shale_node_ref_node(model, id));
	if (node == NULL) {
		return (struct shale_node_ref){0};
	}
	if ((id & SHALE_KIND_MASK) == SHALE_KIND_SPACE) {
		return space_part(node);
	}
	if (node->first != 0 || (id & SHALE_KIND_MASK) == SHALE_KIND_SPACE_SPLIT) {
		return (struct shale_node_ref){id, node->id, 0, SHALE_NODE_REF_SPLIT};
	}
	return shale_node_is_empty(node) ? cell_part(model, node) : (struct shale_node_ref){0};
}

static shale_id next_open_cell(const struct shale_model *model, shale_id id) {
	const struct shale_node *node = shale_node_find(model, id);
	shale_id found = 0;
	while (node != NULL && found == 0) {
		const struct shale_node *next = shale_node_find(model, node->next);
		found = next != NULL ? first_open_cell(model, next->id) : 0;
		node = next != NULL ? next : shale_node_find(model, node->parent);
	}
	return found;
}

struct shale_node_ref shale_subspace_next_part(const struct shale_model *model, shale_id subspace,
					       shale_id after) {
	const struct shale_node *cell = shale_node_find(model, shale_node_ref_node(model, after));
	const struct shale_window *window = shale_window_find(model, after);
	const struct shale_window *tab =
	    cell != NULL && window != NULL ? next_tile(model, cell->id, window) : NULL;
	if (tab != NULL) {
		return tab_part(tab);
	}
	if (cell != NULL && shows_space(model, cell)) {
		bool space_first = shale_direction_is_first(cell->preselect_direction);
		bool at_space = (after & SHALE_KIND_MASK) == SHALE_KIND_SPACE;
		if (at_space == space_first) {
			return at_space ? first_part(model, cell) : space_part(cell);
		}
	}
	const struct shale_subspace *owner = shale_subspace_find(model, subspace);
	shale_id next = 0;
	if (cell != NULL) {
		next = next_open_cell(model, cell->id);
	} else if (after == 0 && owner != NULL) {
		next = first_open_cell(model, owner->root);
	}
	cell = shale_node_find(model, next);
	if (cell == NULL) {
		return (struct shale_node_ref){0};
	}
	bool space_first =
	    shows_space(model, cell) && shale_direction_is_first(cell->preselect_direction);
	return space_first ? space_part(cell) : first_part(model, cell);
}

static struct shale_node_ref shown_below(const struct shale_model *model, shale_id id) {
	const struct shale_node *node = shale_node_find(model, id);
	if (node == NULL) {
		return (struct shale_node_ref){0};
	}
	if (node->first != 0) {
		struct shale_node_ref only = {0};
		shale_for_each_child(child, model, node) {
			struct shale_node_ref part = shown_below(model, child->id);
			if (part.id != 0 && only.id != 0) {
				return (struct shale_node_ref){id, id, 0, SHALE_NODE_REF_SPLIT};
			}
			only = part.id != 0 ? part : only;
		}
		return only;
	}
	if (shows_space(model, node)) {
		shale_id split = (id & ~SHALE_KIND_MASK) | SHALE_KIND_SPACE_SPLIT;
		return (struct shale_node_ref){split, id, 0, SHALE_NODE_REF_SPLIT};
	}
	return shale_node_is_open_cell(model, node) ? cell_part(model, node)
						    : (struct shale_node_ref){0};
}

struct shale_node_ref shale_subspace_find_root(const struct shale_model *model, shale_id subspace) {
	const struct shale_subspace *owner = shale_subspace_find(model, subspace);
	return shown_below(model, owner != NULL ? owner->root : 0);
}

struct shale_node_ref shale_node_ref_find_child(const struct shale_model *model,
						struct shale_node_ref split, int index,
						double *share) {
	const struct shale_node *node = shale_node_find(model, split.node);
	if (node->first == 0) {
		bool space_first = shale_direction_is_first(node->preselect_direction);
		*share = index == 0 ? node->preselect_ratio : 1 - node->preselect_ratio;
		return index > 1		     ? (struct shale_node_ref){0}
		       : (index == 0) == space_first ? space_part(node)
						     : cell_part(model, node);
	}
	shale_for_each_child(child, model, node) {
		struct shale_node_ref part = shown_below(model, child->id);
		if (part.id != 0 && index-- == 0) {
			*share = child->share / shown_shares(model, node);
			return part;
		}
	}
	return (struct shale_node_ref){0};
}

shale_id shale_node_ref_find_subspace(const struct shale_model *model, struct shale_node_ref part) {
	const struct shale_window *window = shale_window_find(model, part.window);
	const struct shale_subspace *subspace = shale_node_find_subspace(model, part.node);
	return window != NULL ? window->subspace : subspace != NULL ? subspace->id : 0;
}

struct shale_box shale_node_ref_box(const struct shale_model *model, struct shale_node_ref part) {
	if (part.node == 0) {
		const struct shale_window_place *place =
		    &model->now.windows[shale_id_row(part.window)];
		return part.window != 0 ? place->box : (struct shale_box){0};
	}
	const struct shale_node_place *place = &model->now.nodes[shale_id_row(part.node)];
	return part.kind == SHALE_NODE_REF_SPLIT	  ? place->box
	       : part.kind == SHALE_NODE_REF_PRESELECTION ? place->preselection
							  : place->content;
}

static void remove_cell(struct shale_model *model, struct shale_subspace *subspace,
			const struct shale_node *cell) {
	struct shale_node *parent = shale_node_find(model, cell->parent);
	bool chosen = subspace->cell == cell->id;
	shale_columns_leave_cell(model, subspace, cell->id);
	if (chosen) {
		subspace->cell = newest_cell(model, subspace->id, cell->id);
	}
	*link_to(model, subspace, cell) = cell->next;
	shale_table_remove(&model->nodes, cell->id);
	if (parent == NULL) {
		return;
	}
	if (chosen && subspace->cell == 0) {
		subspace->cell = first_open_cell(model, parent->id);
	}
	double shares = 0;
	shale_for_each_child(child, model, parent) { shares += child->share; }
	shale_for_each_child(child, model, parent) {
		child->share = positive_share(child->share / shares);
	}
	struct shale_node *first = shale_node_find(model, parent->first);
	if (first->next == 0) { /* a split of one is no split */
		double width = shale_node_is_row(parent) ? first->width : parent->width;
		replace_node(model, subspace, parent, first);
		first->width = width;
		shale_table_remove(&model->nodes, parent->id);
	}
}

/* The children of a split take its place in the split above it, when both have one direction. */
static void join_row(struct shale_model *model, struct shale_node *split) {
	struct shale_node *parent = shale_node_find(model, split->parent);
	struct shale_node *before = shale_node_neighbor(model, split, false);
	if (split->first == 0 || split->top_bottom != parent->top_bottom) {
		return;
	}
	*(before == NULL ? &parent->first : &before->next) = split->first;
	shale_for_each_child(child, model, split) {
		child->parent = parent->id;
		child->share = positive_share(child->share * split->share);
		if (child->next == 0) {
			child->next = split->next;
			break;
		}
	}
	shale_table_remove(&model->nodes, split->id);
}

bool shale_node_merge(struct shale_model *model, struct shale_subspace *from,
		      struct shale_subspace *to) {
	shale_id first = to->root, second = from->root;
	if (model->now.subspaces[shale_id_row(from->id)].visible ||
	    first_open_cell(model, first) == 0) {
		to->cell = from->cell;
		to->chosen_space = from->chosen_space;
	}
	if (first == 0 || second == 0) {
		to->root = first != 0 ? first : second;
		from->root = 0;
		return true;
	}
	bool scrolls = to->layout == SHALE_LAYOUT_COLUMNS;
	struct shale_node *parent = shale_table_add(&model->nodes);
	if (parent == NULL) {
		return false;
	}
	struct shale_box area = model->now.subspaces[shale_id_row(to->id)].area;
	int cells = model->now.nodes[shale_id_row(first)].cells;
	int all = cells + model->now.nodes[shale_id_row(second)].cells;
	parent->top_bottom = !scrolls && area.height > area.width;
	double share = all > 0 ? (double)cells / all : 0.5; /* each cell gets the same */
	struct shale_node *before = shale_node_find(model, first);
	struct shale_node *after = shale_node_find(model, second);
	before->parent = after->parent = parent->id;
	before->next = second;
	before->share = positive_share(share);
	after->share = positive_share(1 - share);
	parent->first = first;
	parent->share = 1;
	to->root = parent->id;
	from->root = 0;
	if (scrolls) { /* the columns of both are in one row */
		join_row(model, after);
		join_row(model, before);
	}
	return true;
}

void shale_node_unlink(struct shale_model *model, struct shale_window *window) {
	const struct shale_node *cell = shale_node_find(model, window->node);
	window->width = 0;
	if (cell != NULL) {
		window->width = shale_node_find_column(model, cell->id) == cell ? cell->width : 0;
	}
	if (cell != NULL && !shale_tabs_leave(model, window)) {
		remove_cell(model, shale_subspace_find(model, window->subspace), cell);
		window->node = 0;
	}
}

void shale_node_fill(struct shale_model *model, struct shale_window *window, shale_id cell) {
	struct shale_node *node = shale_node_find(model, cell);
	node->waits = false;
	node->window = window->id;
	window->node = cell;
	window->rank = 0;
	shale_subspace_find(model, window->subspace)->cell = cell;
}

/* Where a new cell goes: on one side of the target. Target 0: the tree is empty. */
struct spot {
	shale_id target;
	bool top_bottom;
	double ratio; /* share of the first one of both */
	bool first;
};

/* The node becomes the only child of a new split in its place. */
static void put_in_split(struct shale_model *model, struct shale_subspace *subspace, shale_id id,
			 bool top_bottom) {
	struct shale_node *split = shale_table_add(&model->nodes);
	struct shale_node *node = shale_node_find(model, id);
	replace_node(model, subspace, node, split);
	split->top_bottom = top_bottom;
	split->first = id;
	node->parent = split->id;
	node->next = 0;
	node->share = 1;
}

/* Adds an empty cell to the split of the target, right before or after it. It takes that part of
 * the share of the target. */
static shale_id add_child(struct shale_model *model, struct shale_subspace *subspace,
			  shale_id target, bool before, double part) {
	struct shale_node *cell = shale_table_add(&model->nodes);
	struct shale_node *beside = shale_node_find(model, target);
	cell->made = ++model->clock;
	cell->parent = beside->parent;
	cell->share = positive_share(beside->share * part);
	beside->share = positive_share(beside->share * (1 - part));
	if (before) {
		*link_to(model, subspace, beside) = cell->id;
		cell->next = target;
	} else {
		cell->next = beside->next;
		beside->next = cell->id;
	}
	return cell->id;
}

/* Adds an empty cell. Returns 0 when the table is full. */
static shale_id add_cell(struct shale_model *model, struct shale_subspace *subspace,
			 struct spot spot) {
	if (!shale_table_has_room(&model->nodes, 2)) {
		return 0;
	}
	if (spot.target == 0) {
		struct shale_node *cell = shale_table_add(&model->nodes);
		cell->made = ++model->clock;
		cell->share = 1;
		return subspace->root = cell->id;
	}
	if (subspace->layout == SHALE_LAYOUT_COLUMNS && !spot.top_bottom) { /* it is a column */
		const struct shale_node *column = shale_node_find_column(model, spot.target);
		if (shale_node_is_row(column)) {
			column = shale_node_end(model, column, false);
		}
		spot.target = column->id;
		if (column->parent != 0) {
			return add_child(model, subspace, spot.target, spot.first,
					 spot.first ? spot.ratio : 1 - spot.ratio);
		}
	}
	put_in_split(model, subspace, spot.target, spot.top_bottom);
	return add_child(model, subspace, spot.target, spot.first,
			 spot.first ? spot.ratio : 1 - spot.ratio);
}

static bool insert_cell(struct shale_model *model, struct shale_window *window, struct spot spot) {
	shale_id cell = add_cell(model, shale_subspace_find(model, window->subspace), spot);
	if (cell == 0) {
		return false;
	}
	shale_node_fill(model, window, cell);
	if (shale_node_find_column(model, cell)->id == cell) {
		shale_node_find(model, cell)->width = window->width;
	}
	return true;
}

/* The node, or the next one in its split that has a tiled window. */
static const struct shale_node *find_tiled(const struct shale_model *model,
					   const struct shale_node *node, bool forward) {
	while (node != NULL && tiled_below(model, node->id) == 0) {
		node = shale_node_neighbor(model, node, forward);
	}
	return node;
}

shale_id shale_node_next_cell(const struct shale_model *model, shale_id root, shale_id id,
			      bool forward) {
	const struct shale_node *next = NULL;
	if (id == 0) {
		next = find_tiled(model, shale_node_find(model, root), forward);
	}
	const struct shale_node *node = shale_node_find(model, id);
	while (next == NULL && node != NULL && node->id != root) {
		next = find_tiled(model, shale_node_neighbor(model, node, forward), forward);
		node = shale_node_find(model, node->parent);
	}
	while (next != NULL && next->window == 0) {
		next = find_tiled(model, shale_node_end(model, next, forward), forward);
	}
	return next != NULL ? next->id : 0;
}

bool shale_node_has_room(const struct shale_model *model, shale_id subspace, shale_id cell,
			 bool top_bottom) {
	struct shale_box area =
	    shale_subspace_measure(&model->now.subspaces[shale_id_row(subspace)]);
	struct shale_box box = model->now.nodes[shale_id_row(cell)].box;
	const struct shale_subspace *owner = shale_subspace_find(model, subspace);
	return shale_box_extent(box, top_bottom) >=
	       shale_subspace_min_size(owner, area, top_bottom) * 2;
}

static bool splits_stacked(const struct shale_model *model, const struct shale_subspace *subspace,
			   shale_id cell) {
	struct shale_box box = model->now.nodes[shale_id_row(cell)].box;
	return subspace->layout != SHALE_LAYOUT_COLUMNS && box.height > box.width;
}

/* Also after the window of the chosen cell floated away from it. */
static shale_id insertion_cell(const struct shale_model *model,
			       const struct shale_subspace *subspace) {
	if (shale_node_is_open_cell(model, shale_node_find(model, subspace->cell))) {
		return subspace->cell;
	}
	shale_id cell = newest_cell(model, subspace->id, 0);
	return cell != 0 ? cell : first_open_cell(model, subspace->root);
}

static bool space_is_chosen(const struct shale_model *model, const struct shale_subspace *subspace,
			    shale_id cell) {
	return cell != 0 && subspace->chosen_space == cell &&
	       shows_space(model, shale_node_find(model, cell));
}

struct shale_node_ref shale_subspace_find_chosen(const struct shale_model *model,
						 shale_id subspace_id) {
	const struct shale_subspace *subspace = shale_subspace_find(model, subspace_id);
	const struct shale_node *cell =
	    shale_node_find(model, subspace != NULL ? insertion_cell(model, subspace) : 0);
	if (cell == NULL) {
		return (struct shale_node_ref){0};
	}
	return space_is_chosen(model, subspace, cell->id) ? space_part(cell)
							  : cell_part(model, cell);
}

bool shale_node_choose(struct shale_model *model, shale_id id) {
	bool space = (id & SHALE_KIND_MASK) == SHALE_KIND_SPACE;
	id = shale_node_ref_node(model, id);
	if (!shale_node_is_open_cell(model, shale_node_find(model, id))) {
		return false;
	}
	struct shale_subspace *subspace = shale_node_find_subspace(model, id);
	subspace->cell = id;
	subspace->chosen_space = space ? id : 0;
	shale_model_update(model); /* monocle can show another window */
	return true;
}

/* In monocle each window has the whole subspace, in columns it gets one, and a preselected
 * space is there already. */
static bool needs_room(const struct shale_model *model, const struct shale_subspace *subspace,
		       const struct shale_node *cell) {
	bool in_tree = subspace->layout == SHALE_LAYOUT_TREE ||
		       (subspace->layout == SHALE_LAYOUT_CUSTOM &&
			!model->now.subspaces[shale_id_row(subspace->id)].arranged);
	return in_tree && !cell->preselected;
}

/* The spot beside a cell: its preselected space, which this ends, or its longer side. */
static struct spot take_spot(struct shale_model *model, const struct shale_subspace *subspace,
			     shale_id target) {
	struct shale_node *node = shale_node_find(model, target);
	if (!node->preselected) {
		return (struct spot){target, splits_stacked(model, subspace, target),
				     model->split_ratio, false};
	}
	node->preselected = false;
	return (struct spot){target, shale_direction_is_top_bottom(node->preselect_direction),
			     node->preselect_ratio,
			     shale_direction_is_first(node->preselect_direction)};
}

shale_id shale_node_find_waiting(const struct shale_model *model, shale_id id) {
	const struct shale_node *node = shale_node_find(model, id);
	if (node == NULL || node->waits) {
		return id;
	}
	shale_id found = 0;
	shale_for_each_child(child, model, node) {
		found = found != 0 ? found : shale_node_find_waiting(model, child->id);
	}
	return found;
}

/* The spot beside all that is in a subspace without an open cell. */
static struct spot root_spot(const struct shale_model *model,
			     const struct shale_subspace *subspace) {
	struct shale_box area = model->now.subspaces[shale_id_row(subspace->id)].area;
	bool top_bottom = subspace->layout != SHALE_LAYOUT_COLUMNS && area.height > area.width;
	return (struct spot){subspace->root, top_bottom, model->split_ratio, false};
}

bool shale_node_insert(struct shale_model *model, struct shale_window *window, bool opens) {
	const struct shale_subspace *subspace = shale_subspace_find(model, window->subspace);
	shale_id target = insertion_cell(model, subspace);
	const struct shale_node *node = shale_node_find(model, target);
	if (opens && node != NULL && !node->preselected) {
		shale_id empty = shale_node_find_waiting(model, subspace->root);
		if (empty == 0 && node->window == 0 && open_cells(model, subspace->root) == 1) {
			empty = target;
		}
		if (empty != 0) {
			shale_node_fill(model, window, empty);
			return true;
		}
		if (subspace->settings.tabs && !subspace->settings.opens_beside_tabs &&
		    shale_node_has_tabs(model, target)) {
			shale_tabs_join(model, window, shale_window_find(model, node->window), -1);
			return true;
		}
	}
	if (target == 0) {
		return insert_cell(model, window, root_spot(model, subspace));
	}
	enum shale_room room = SHALE_ROOM_AS_TREE;
	if (opens && subspace->layout == SHALE_LAYOUT_CUSTOM) {
		room = shale_custom_layout_find_room(model, subspace, window->id, target);
	}
	if (room == SHALE_ROOM_NO) {
		return false;
	}
	if (opens && room == SHALE_ROOM_AS_TREE && needs_room(model, subspace, node) &&
	    !shale_node_has_room(model, subspace->id, target,
				 splits_stacked(model, subspace, target))) {
		target = 0;
		do {
			target = shale_node_next_cell(model, subspace->root, target, true);
		} while (target != 0 &&
			 !shale_node_has_room(model, subspace->id, target,
					      splits_stacked(model, subspace, target)));
		if (target == 0) {
			return false;
		}
	}
	return insert_cell(model, window, take_spot(model, subspace, target));
}

struct shale_subspace *shale_node_find_subspace(const struct shale_model *model, shale_id id) {
	const struct shale_node *node = shale_node_find(model, id);
	while (node != NULL && node->parent != 0) {
		node = shale_node_find(model, node->parent);
	}
	shale_for_each(struct shale_subspace, subspace, &model->subspaces) {
		if (node != NULL && subspace->root == node->id) {
			return subspace;
		}
	}
	return NULL;
}

bool shale_node_is_open_cell(const struct shale_model *model, const struct shale_node *node) {
	if (node == NULL || node->window == 0) {
		return node != NULL && shale_node_is_empty(node);
	}
	return shale_node_find_tile(model, node) != NULL;
}

bool shale_node_takes_neighbor(const struct shale_model *model,
			       const struct shale_subspace *subspace, shale_id cell) {
	const struct shale_node *node = shale_node_find(model, cell);
	return shale_node_is_open_cell(model, node) &&
	       (!needs_room(model, subspace, node) ||
		shale_node_has_room(model, subspace->id, cell,
				    splits_stacked(model, subspace, cell)));
}

bool shale_node_insert_next_to(struct shale_model *model, struct shale_window *window,
			       shale_id cell) {
	const struct shale_subspace *subspace = shale_subspace_find(model, window->subspace);
	return insert_cell(model, window, take_spot(model, subspace, cell));
}

shale_id shale_subspace_insert_empty_cell(struct shale_model *model, shale_id subspace_id,
					  shale_id beside, bool waits) {
	beside = shale_node_ref_node(model, beside);
	shale_subspace_open(model, subspace_id);
	struct shale_subspace *subspace = shale_subspace_find(model, subspace_id);
	if (subspace == NULL ||
	    (beside != 0 && shale_node_find_subspace(model, beside) != subspace) ||
	    !shale_table_has_room(&model->nodes, 2)) {
		return 0;
	}
	if (beside == 0) {
		beside = insertion_cell(model, subspace);
	}
	struct spot spot = root_spot(model, subspace);
	bool space_was_chosen =
	    beside == insertion_cell(model, subspace) && space_is_chosen(model, subspace, beside);
	if (beside != 0) {
		if (!shale_node_takes_neighbor(model, subspace, beside)) {
			return 0;
		}
		spot = take_spot(model, subspace, beside);
	} else if (subspace->root != 0 &&
		   model->now.nodes[shale_id_row(subspace->root)].cells > 0 &&
		   !shale_node_has_room(model, subspace->id, subspace->root, spot.top_bottom)) {
		return 0;
	}
	/* The user looks at a waiting cell next. A void only takes space, but one in the space that
	 * the user chose is chosen too. */
	shale_id chosen = insertion_cell(model, subspace);
	if (space_was_chosen) {
		chosen = 0;
	}
	shale_id id = add_cell(model, subspace, spot);
	shale_node_find(model, id)->waits = waits;
	subspace->cell = waits || chosen == 0 ? id : chosen;
	shale_model_update(model);
	return id;
}

bool shale_node_split_even(struct shale_model *model, shale_id id, enum shale_direction side,
			   int count) {
	bool space = (id & SHALE_KIND_MASK) == SHALE_KIND_SPACE;
	id = shale_node_ref_node(model, id);
	struct shale_subspace *subspace = shale_node_find_subspace(model, id);
	struct shale_node *node = shale_node_find(model, id);
	if (subspace == NULL || !shale_node_is_open_cell(model, node) || count < 2) {
		return false;
	}
	bool top_bottom = shale_direction_is_top_bottom(side);
	bool first = shale_direction_is_first(side);
	int minimum = shale_subspace_min_size(
	    subspace, shale_subspace_measure(&model->now.subspaces[shale_id_row(subspace->id)]),
	    top_bottom);
	const struct shale_node_place *place = &model->now.nodes[shale_id_row(id)];
	int extent = shale_box_extent(space ? place->preselection : place->box, top_bottom);
	if (extent / count < (minimum > 1 ? minimum : 1) ||
	    !shale_table_has_room(&model->nodes, (uint32_t)(space ? count + 2 : count))) {
		return false;
	}
	if (space) { /* it becomes a cell of its own */
		id = shale_subspace_insert_empty_cell(model, subspace->id, id, false);
		node = shale_node_find(model, id);
		if (node == NULL) {
			return false;
		}
	}
	const struct shale_node *parent = shale_node_find(model, node->parent);
	bool joins = parent != NULL && parent->top_bottom == top_bottom;
	node->preselected = false;
	subspace->cell = id;
	if (!joins) {
		put_in_split(model, subspace, id, top_bottom);
	}
	for (int left = count; left > 1; left--) {
		shale_id cell =
		    add_child(model, subspace, id, first, first ? 1.0 / left : 1 - 1.0 / left);
		shale_node_find(model, cell)->waits = true;
		if (!first) {
			id = cell;
		}
	}
	shale_model_update(model);
	return true;
}

bool shale_node_preselect(struct shale_model *model, shale_id id, enum shale_direction side,
			  double ratio) {
	struct shale_node *node = shale_node_find(model, shale_node_ref_node(model, id));
	if (!shale_node_is_open_cell(model, node) || !(ratio >= 0 && ratio <= 1)) {
		return false;
	}
	struct shale_subspace *subspace = shale_node_find_subspace(model, node->id);
	if (!node->preselected && subspace->chosen_space == node->id) {
		subspace->chosen_space = 0; /* that was an older space of this cell */
	}
	node->preselected = true;
	node->preselect_direction = side;
	node->preselect_ratio = ratio;
	shale_model_update(model);
	return true;
}

bool shale_node_cancel_preselect(struct shale_model *model, shale_id id) {
	struct shale_node *node = shale_node_find(model, shale_node_ref_node(model, id));
	if (node == NULL || !node->preselected) {
		return false;
	}
	node->preselected = false;
	shale_model_update(model);
	return true;
}

bool shale_node_set_waiting(struct shale_model *model, shale_id id, bool waits) {
	struct shale_node *node = shale_node_find(model, id);
	if (node == NULL || !shale_node_is_empty(node) || node->waits == waits) {
		return false;
	}
	node->waits = waits;
	shale_model_update(model);
	return true;
}

bool shale_node_insert_beside(struct shale_model *model, struct shale_window *window,
			      shale_id target, enum shale_direction side) {
	shale_node_find(model, target)->preselected = false;
	return insert_cell(model, window,
			   (struct spot){target, shale_direction_is_top_bottom(side), 0.5,
					 shale_direction_is_first(side)});
}

shale_id shale_node_find_edge(const struct shale_model *model, shale_id cell,
			      enum shale_direction side, shale_id split) {
	cell = shale_node_ref_node(model, cell);
	const struct shale_node *node = shale_node_find(model, cell);
	const struct shale_subspace *subspace = shale_node_find_subspace(model, cell);
	bool forward = !shale_direction_is_first(side);
	if (subspace == NULL || subspace->layout == SHALE_LAYOUT_MONOCLE ||
	    subspace->layout == SHALE_LAYOUT_CANVAS || !shale_node_is_open_cell(model, node)) {
		return 0;
	}
	if (model->now.subspaces[shale_id_row(subspace->id)].arranged) {
		return shale_custom_layout_find_edge(model, cell, side);
	}
	bool ends_column =
	    subspace->layout == SHALE_LAYOUT_COLUMNS && forward && side == SHALE_EAST;
	const struct shale_node *parent;
	for (; (parent = shale_node_find(model, node->parent)) != NULL; node = parent) {
		const struct shale_node *other = shale_node_shown_neighbor(model, node, forward);
		if ((split == 0 || parent->id == split) &&
		    parent->top_bottom == shale_direction_is_top_bottom(side) && other != NULL) {
			return forward ? node->id : other->id;
		}
		if (shale_node_is_row(parent)) {
			break;
		}
	}
	return ends_column && (split == 0 || split == node->parent) ? node->id : 0;
}

int shale_node_edge(const struct shale_model *model, shale_id id, bool top_bottom) {
	const struct shale_node_place *place = &model->now.nodes[shale_id_row(id)];
	const struct shale_subspace *subspace = shale_node_find_subspace(model, id);
	bool arranged =
	    subspace != NULL && model->now.subspaces[shale_id_row(subspace->id)].arranged;
	struct shale_box box = arranged ? place->content : place->box;
	return top_bottom ? box.y + box.height : box.x + box.width;
}

bool shale_node_move_edge(struct shale_model *model, shale_id id, bool top_bottom, int delta) {
	struct shale_node *node = shale_node_find(model, id);
	struct shale_subspace *owner = shale_node_find_subspace(model, id);
	if (owner == NULL) {
		return false;
	}
	if (model->now.subspaces[shale_id_row(owner->id)].arranged) {
		return shale_custom_layout_move_edge(model, owner, id, top_bottom, delta);
	}
	if (!top_bottom && has_space(model, node) && !shale_node_is_row(node) &&
	    shale_node_find_column(model, id) == node && owner->layout == SHALE_LAYOUT_COLUMNS) {
		return shale_columns_move_edge(model, node, delta);
	}
	struct shale_node *next =
	    has_space(model, node) ? shale_node_shown_neighbor(model, node, true) : NULL;
	if (next == NULL || shale_node_find(model, node->parent)->top_bottom != top_bottom) {
		return false;
	}
	const struct shale_node_place *nodes = model->now.nodes;
	const struct shale_node *split = shale_node_find(model, node->parent);
	struct shale_box area =
	    shale_subspace_measure(&model->now.subspaces[shale_id_row(owner->id)]);
	int minimum = shale_subspace_min_size(owner, area, split->top_bottom);
	int size = shale_box_extent(nodes[shale_id_row(id)].box, split->top_bottom);
	int both = size + shale_box_extent(nodes[shale_id_row(next->id)].box, split->top_bottom);
	int least = shale_least_size(minimum, nodes[shale_id_row(id)].cells);
	int most = both - shale_least_size(minimum, nodes[shale_id_row(next->id)].cells);
	long moved = (long)size + delta;
	if (moved > most) {
		moved = most;
	}
	if (moved < least) {
		moved = least;
	}
	if (most < least || moved == size) {
		return false;
	}
	int extent = shale_box_extent(nodes[shale_id_row(split->id)].box, split->top_bottom);
	double share_of_pixel = shown_shares(model, split) / extent;
	/* All of them: one with a share below the minimum shows more than its share. */
	shale_for_each_child(child, model, split) {
		int shown = shale_box_extent(nodes[shale_id_row(child->id)].box, split->top_bottom);
		long pixels = child == node ? moved : child == next ? both - moved : shown;
		if (has_space(model, child)) {
			child->share = positive_share(share_of_pixel * (double)pixels);
		}
	}
	shale_model_update(model);
	return true;
}

/* NULL: it has no space in a tree. */
static struct shale_node *tree_node(const struct shale_model *model, shale_id id) {
	struct shale_node *node = shale_node_find(model, shale_node_ref_node(model, id));
	return node != NULL && has_space(model, node) ? node : NULL;
}

static struct shale_node *split_above(const struct shale_model *model,
				      const struct shale_node *node) {
	node = shale_node_sharing(model, node);
	return node != NULL ? shale_node_find(model, node->parent) : NULL;
}

/* The node when it is a split or has a preselected space, else the split above it. A window that
 * floats has none. */
static struct shale_node *split_for(const struct shale_model *model, shale_id id) {
	struct shale_node *node = tree_node(model, id);
	bool is_split = node != NULL && (node->first != 0 || shows_space(model, node));
	return is_split ? node : split_above(model, node);
}

/* It is a window or an empty cell with a preselected space, or that space. *first: it is the first
 * one of both. */
static bool shares_with_space(const struct shale_model *model, const struct shale_node *node,
			      shale_id id, bool *first) {
	*first = ((id & SHALE_KIND_MASK) == SHALE_KIND_SPACE) ==
		 shale_direction_is_first(node->preselect_direction);
	return shows_space(model, node) && (id & SHALE_KIND_MASK) != SHALE_KIND_SPACE_SPLIT;
}

struct shale_node_ref shale_node_ref_find_parent(const struct shale_model *model,
						 struct shale_node_ref part) {
	const struct shale_node *split = split_for(model, part.id);
	if (part.kind == SHALE_NODE_REF_SPLIT) {
		split = split_above(model, split);
	}
	if (split == NULL) {
		return (struct shale_node_ref){0};
	}
	shale_id id =
	    split->first != 0 ? split->id : (split->id & ~SHALE_KIND_MASK) | SHALE_KIND_SPACE_SPLIT;
	return (struct shale_node_ref){id, split->id, 0, SHALE_NODE_REF_SPLIT};
}

/* A function gave the windows their boxes, so the splits do not show. */
static struct shale_subspace *arranged_subspace(const struct shale_model *model, shale_id id) {
	struct shale_subspace *subspace =
	    shale_node_find_subspace(model, shale_node_ref_node(model, id));
	return subspace != NULL && model->now.subspaces[shale_id_row(subspace->id)].arranged
		   ? subspace
		   : NULL;
}

bool shale_node_set_ratio(struct shale_model *model, shale_id id, double ratio) {
	struct shale_node *node = tree_node(model, id);
	bool first = false;
	if (node == NULL || !(ratio >= 0 && ratio <= 1) || arranged_subspace(model, id) != NULL) {
		return false;
	}
	if (shares_with_space(model, node, id, &first)) {
		node->preselect_ratio = first ? ratio : 1 - ratio;
		shale_model_update(model);
		return true;
	}
	const struct shale_node *sharing = shale_node_sharing(model, node);
	if (shale_node_find_subspace(model, node->id)->layout == SHALE_LAYOUT_CANVAS) {
		return shale_node_set_column_width(model, id, ratio);
	}
	if (sharing == NULL || shale_node_is_row(shale_node_find(model, sharing->parent))) {
		if (shale_node_set_column_width(model, id, ratio)) {
			return true;
		}
	}
	if (sharing == NULL) {
		return false;
	}
	const struct shale_node *split = shale_node_find(model, sharing->parent);
	const double least = 1e-6; /* it leaves the others enough to keep their proportion */
	ratio = fmin(fmax(ratio, least), 1 - least);
	double shown = shown_shares(model, split);
	double others = 0;
	shale_for_each_child(child, model, split) {
		others += child != sharing && has_space(model, child) ? child->share : 0;
	}
	shale_for_each_child(child, model, split) {
		if (has_space(model, child)) {
			child->share = positive_share(
			    shown *
			    (child == sharing ? ratio : (1 - ratio) * child->share / others));
		}
	}
	shale_model_update(model);
	return true;
}

static void reverse_children(struct shale_model *model, struct shale_node *split) {
	shale_id reversed = 0;
	struct shale_node *child = shale_node_find(model, split->first);
	while (child != NULL) {
		struct shale_node *next = shale_node_find(model, child->next);
		child->next = reversed;
		reversed = child->id;
		child = next;
	}
	split->first = reversed;
}

static void turn_preselection(struct shale_node *node, enum shale_direction direction) {
	if (shale_direction_is_first(direction) !=
	    shale_direction_is_first(node->preselect_direction)) {
		node->preselect_ratio = 1 - node->preselect_ratio;
	}
	node->preselect_direction = direction;
}

static void flip_node(struct shale_model *model, shale_id id, bool top_bottom) {
	struct shale_node *node = shale_node_find(model, id);
	if (node == NULL) {
		return;
	}
	if (node->first == 0) {
		if (shale_direction_is_top_bottom(node->preselect_direction) == top_bottom) {
			turn_preselection(
			    node, (enum shale_direction)((node->preselect_direction + 2) % 4));
		}
		return;
	}
	if (node->top_bottom == top_bottom) {
		reverse_children(model, node);
	}
	shale_for_each_child(child, model, node) { flip_node(model, child->id, top_bottom); }
}

bool shale_node_flip(struct shale_model *model, shale_id id, enum shale_axis axis) {
	const struct shale_node *split = split_for(model, id);
	if (split == NULL || arranged_subspace(model, id) != NULL) {
		return false;
	}
	flip_node(model, split->id, axis == SHALE_TOP_BOTTOM);
	shale_model_update(model);
	return true;
}

/* Equal shares, or by the number of cells. */
static void set_shares(struct shale_model *model, shale_id id, bool balance) {
	struct shale_node *node = shale_node_find(model, id);
	if (node == NULL || node->first == 0) {
		if (node != NULL && shows_space(model, node)) {
			node->preselect_ratio = 0.5;
		}
		return;
	}
	const struct shale_node_place *places = model->now.nodes;
	int cells = places[shale_id_row(id)].cells, count = 0;
	double shown = shown_shares(model, node);
	bool columns = shale_node_is_row(node) &&
		       shale_node_find_subspace(model, id)->layout == SHALE_LAYOUT_COLUMNS;
	shale_for_each_child(child, model, node) { count++; }
	shale_for_each_child(child, model, node) {
		if (columns) {
			child->width = 0;
		} else if (!balance) {
			child->share = 1.0 / count;
		} else if (has_space(model, child)) { /* the others keep theirs for later */
			child->share =
			    positive_share(shown * places[shale_id_row(child->id)].cells / cells);
		}
		set_shares(model, child->id, balance);
	}
}

static bool set_shares_of(struct shale_model *model, shale_id id, bool balance) {
	const struct shale_node *split = split_for(model, id);
	struct shale_subspace *arranged = arranged_subspace(model, id);
	if (split == NULL) {
		return false;
	}
	if (arranged != NULL) {
		memset(arranged->shares, 0, sizeof(arranged->shares));
	} else {
		set_shares(model, split->id, balance);
	}
	shale_model_update(model);
	return true;
}

bool shale_node_equalize(struct shale_model *model, shale_id id) {
	return set_shares_of(model, id, false);
}

bool shale_node_balance(struct shale_model *model, shale_id id) {
	return set_shares_of(model, id, true);
}
