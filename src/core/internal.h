// SPDX-License-Identifier: BSD-2-Clause
#ifndef SHALE_CORE_INTERNAL_H
#define SHALE_CORE_INTERNAL_H

#include <string.h>

#include "model.h"

/* Reads the model, writes the arrangement and changes nothing else. The arrangement starts zeroed
 * and can be used again. */
void shale_arrangement_resolve(const struct shale_model *model, struct shale_arrangement *result);
void shale_arrangement_finish(struct shale_arrangement *arrangement);
/* Resolves model->now, at the end of each change. */
void shale_model_update(struct shale_model *model);

/* A zeroed row with a new id, or NULL when the table is full. Rows can move. */
void *shale_table_add(struct shale_table *table);
void shale_table_remove(struct shale_table *table, shale_id id);
bool shale_table_has_room(const struct shale_table *table, uint32_t rows);

/* False when the text is empty or too long; then nothing is copied. */
bool shale_text_copy(char *target, size_t size, const char *text);

/* Makes the subspaces that the config lines give for the monitors so far, and drops the others. */
void shale_rules_apply(struct shale_model *model);

/* The monitor with the focus. While all are away, the last one that had it. */
shale_id shale_monitor_find_newest(const struct shale_model *model);

/* The window, or the parent of a parent of it. */
bool shale_window_is_in_family(const struct shale_model *model, const struct shale_window *window,
			       shale_id ancestor);

/* It is seen on each workspace of its monitor. */
static inline bool shale_window_follows(const struct shale_window *window) {
	return window->sticky && window->mode == SHALE_WINDOW_FLOATING && window->fullscreen == 0;
}

/* It is sticky, and seen on another workspace than its own. */
bool shale_window_is_guest(const struct shale_window *window,
			   const struct shale_arrangement *arrangement);

/* A line names the monitor, or gives it a subspace with "each". */
bool shale_monitor_is_listed(const struct shale_model *model, shale_id id);

/* The workspace becomes the newest one on each monitor that has a subspace of it. */
void shale_workspace_touch(struct shale_model *model, shale_id workspace);

/* The user is on this visible subspace now, for shale_subspace_find_last. */
void shale_subspace_touch(struct shale_model *model, shale_id id);

/* The monitor showed the workspace at that time, or later. */
void shale_view_touch(struct shale_model *model, shale_id monitor, shale_id workspace,
		      uint64_t shown);

/* Not larger than the area, and inside it. */
struct shale_box shale_box_pull_in(struct shale_box box, struct shale_box area);
int shale_subspace_min_size(const struct shale_subspace *subspace, struct shale_box area,
			    bool stacked);

static inline bool shale_direction_is_stacked(enum shale_direction direction) {
	return direction == SHALE_NORTH || direction == SHALE_SOUTH;
}

/* North and west come first in a split. */
static inline bool shale_direction_is_first(enum shale_direction direction) {
	return direction == SHALE_NORTH || direction == SHALE_WEST;
}

static inline int shale_box_extent(struct shale_box box, bool stacked) {
	return stacked ? box.height : box.width;
}

/* The body adds and removes no node. */
/* NOLINTBEGIN(bugprone-macro-parentheses): a name that it declares cannot have parentheses. */
#define shale_for_each_child(child, model, split)                                                  \
	for (struct shale_node *child = shale_node_find(model, (split)->first); (child) != NULL;   \
	     (child) = shale_node_find(model, (child)->next))
/* NOLINTEND(bugprone-macro-parentheses) */

/* The first child of the split, or the last one for the way back. */
struct shale_node *shale_node_end(const struct shale_model *model, const struct shale_node *split,
				  bool forward);
/* The child of the same split after the node, or before it. */
struct shale_node *shale_node_neighbor(const struct shale_model *model,
				       const struct shale_node *node, bool forward);
/* The next one of them that has space. */
struct shale_node *shale_node_shown_neighbor(const struct shale_model *model,
					     const struct shale_node *node, bool forward);
/* The node, or the first one above it, that shares its split with one that has space. NULL: it has
 * all the space of the subspace. */
const struct shale_node *shale_node_sharing(const struct shale_model *model,
					    const struct shale_node *node);
bool shale_node_has_room(const struct shale_model *model, shale_id subspace, shale_id cell,
			 bool stacked);

static inline bool shale_node_is_empty(const struct shale_node *node) {
	return node->window == 0 && node->first == 0;
}

/* Each part has a pixel for each of its cells, also when there is no room for the minimum. */
static inline int shale_least_size(int minimum, int cells) {
	return minimum > cells ? minimum : cells;
}

/* It has space in the tree, also while it is fullscreen. */
static inline bool shale_window_has_space(const struct shale_window *window) {
	return window->mode == SHALE_WINDOW_TILED || window->mode == SHALE_WINDOW_PSEUDO_TILED;
}

/* It is in its cell, so commands on tiles apply to it. */
static inline bool shale_window_is_tiled(const struct shale_window *window) {
	return shale_window_has_space(window) && window->fullscreen == 0;
}

/* Tree. The windows of a subspace that have no cell are not in it. */
/* A window that opens takes a waiting cell, and false means that no cell has room for two. */
bool shale_node_insert(struct shale_model *model, struct shale_window *window, bool opens);
bool shale_node_insert_beside(struct shale_model *model, struct shale_window *window,
			      shale_id target, enum shale_direction side);
/* The cell is open and has room for a new cell beside it. */
bool shale_node_takes_neighbor(const struct shale_model *model,
			       const struct shale_subspace *subspace, shale_id cell);
bool shale_node_insert_next_to(struct shale_model *model, struct shale_window *window,
			       shale_id cell);
/* It can be split and swapped: it is empty, or its window is tiled. */
bool shale_node_is_open_cell(const struct shale_model *model, const struct shale_node *node);
struct shale_subspace *shale_node_find_subspace(const struct shale_model *model, shale_id id);
/* The whole tree of a subspace goes beside the tree of another one. False: the table is full. */
bool shale_node_merge(struct shale_model *model, struct shale_subspace *from,
		      struct shale_subspace *to);
/* The cell of a part: the one with the window, or that keeps the space. A node is its own. 0 = the
 * id finds nothing. */
shale_id shale_part_node(const struct shale_model *model, shale_id id);
void shale_node_unlink(struct shale_model *model, struct shale_window *window);
/* The next or previous cell with a tiled window. Node 0 gives the first or the last one. */
shale_id shale_node_next_cell(const struct shale_model *model, shale_id root, shale_id id,
			      bool forward);

#endif
