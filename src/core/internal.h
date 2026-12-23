// SPDX-License-Identifier: BSD-2-Clause
#ifndef SHALE_CORE_INTERNAL_H
#define SHALE_CORE_INTERNAL_H

#include <string.h>

#include "model.h"

/* A zeroed row with a new id, or NULL when the table is full. Rows can move. */
void *shale_table_add(struct shale_table *table);
void shale_table_remove(struct shale_table *table, shale_id id);
bool shale_table_has_room(const struct shale_table *table, uint32_t rows);

/* False when the text is empty or too long; then nothing is copied. */
bool shale_text_copy(char *target, size_t size, const char *text);

/* A command that can move the focus calls this first and last. It stores the focus that the user
 * sees, so that later steps start from it. A plug or an unplug does not: the old focus returns. */
void shale_model_store_focus(struct shale_model *model);

/* Makes the sections that the config lines give for the screens so far, and drops the others. */
void shale_rules_apply(struct shale_model *model);

static inline bool shale_section_is_any(const struct shale_section *section) {
	return section->own_screen == 0 && strcmp(section->preferences[0], "any") == 0;
}

/* Nobody used it so far, so it is on no screen. */
static inline bool shale_section_is_unopened(const struct shale_section *section) {
	return section->last_screen == 0 && shale_section_is_any(section);
}

/* An unopened section opens on the focused screen. Each command that uses a section calls this. */
void shale_section_open(struct shale_model *model, shale_id id);
/* The screen with the focus. While all are away, the last one that had it. */
shale_id shale_screen_find_newest(const struct shale_model *model);

/* The window, or the parent of a parent of it. */
bool shale_window_is_in_family(const struct shale_model *model, const struct shale_window *window,
			       shale_id ancestor);

/* A line names the screen, or gives it a section with "each". */
bool shale_screen_is_listed(const struct shale_model *model, shale_id id);

/* The workspace becomes the newest one on each screen that has a section of it. */
void shale_workspace_touch(struct shale_model *model, shale_id workspace);

/* The screen showed the workspace at that time, or later. */
void shale_view_touch(struct shale_model *model, shale_id screen, shale_id workspace,
		      uint64_t shown);

/* The first part of a split box. */
struct split {
	bool stacked;
	double ratio;
	int minimum;
};
/* Each part has a pixel for each of its cells, also when there is no room for the minimum. */
void shale_box_split(struct shale_box box, struct split split, const int cells[2],
		     struct shale_box parts[2]);
/* Not larger than the area, and inside it. */
struct shale_box shale_box_pull_in(struct shale_box box, struct shale_box area);
int shale_section_min_size(const struct shale_model *model, struct shale_box area, bool stacked);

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

static inline bool shale_node_is_empty(const struct shale_node *node) {
	return node->window == 0 && node->child[0] == 0;
}

/* It has space in the tree, also while it is fullscreen. */
static inline bool shale_window_has_space(const struct shale_window *window) {
	return window->mode == SHALE_WINDOW_TILED || window->mode == SHALE_WINDOW_PSEUDO_TILED;
}

/* It is in its cell, so commands on tiles apply to it. */
static inline bool shale_window_is_tiled(const struct shale_window *window) {
	return shale_window_has_space(window) && window->fullscreen == 0;
}

/* Tree. The windows of a section that have no cell are not in it. */
/* A window that opens takes a waiting cell, and false means that no cell has room for two. */
bool shale_node_insert(struct shale_model *model, struct shale_window *window, bool opens);
bool shale_node_insert_beside(struct shale_model *model, struct shale_window *window,
			      shale_id target, enum shale_direction side);
/* The cell is open and has room for a new cell beside it. */
bool shale_node_takes_neighbor(const struct shale_model *model, const struct shale_section *section,
			       shale_id cell);
bool shale_node_insert_next_to(struct shale_model *model, struct shale_window *window,
			       shale_id cell);
bool shale_node_can_insert_beside(const struct shale_model *model,
				  const struct shale_window *window,
				  const struct shale_window *target, enum shale_direction side);
/* It can be split and swapped: it is empty, or its window is tiled. */
bool shale_node_is_open_cell(const struct shale_model *model, const struct shale_node *node);
struct shale_section *shale_node_find_section(const struct shale_model *model, shale_id id);
/* The whole tree of a section goes beside the tree of another one. False: the table is full. */
bool shale_node_merge(struct shale_model *model, struct shale_section *from,
		      struct shale_section *to);
void shale_node_unlink(struct shale_model *model, struct shale_window *window);
/* The next or previous cell with a tiled window. Node 0 gives the first or the last one. */
shale_id shale_node_next_cell(const struct shale_model *model, shale_id root, shale_id id,
			      bool forward);

#endif
