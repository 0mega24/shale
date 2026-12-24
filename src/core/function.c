// SPDX-License-Identifier: BSD-2-Clause
/* A layout that a function of the config makes. The tree has the order of the windows, and the
 * function gives them their boxes. */
#include <stdlib.h>

#include "internal.h"
#include "base/log.h"

/* The windows of one subspace, as the function gets them. */
struct tiles {
	struct shale_tile *rows;
	struct shale_box *boxes; /* what it answers, on the monitors */
	int count;
};

static double share_at(const struct shale_subspace *subspace, int place, bool stacked) {
	double share = place < SHALE_SHARES_MAX ? subspace->shares[stacked][place] : 0;
	return share != 0 ? share : 1;
}

static void add_tile(const struct shale_subspace *subspace, struct tiles *tiles, shale_id window) {
	int place = tiles->count++;
	tiles->rows[place] = (struct shale_tile){
	    window, {share_at(subspace, place, false), share_at(subspace, place, true)}};
}

/* Down from a node. `opens` is a window that has no cell so far, and comes after `beside`. */
static void add_tiles(const struct shale_model *model, const struct shale_subspace *subspace,
		      struct tiles *tiles, shale_id id, shale_id beside, shale_id opens) {
	const struct shale_node *node = shale_node_find(model, id);
	const struct shale_window *window = shale_window_find(model, node->window);
	if (window != NULL && shale_window_has_space(window)) {
		add_tile(subspace, tiles, window->id);
	}
	shale_for_each_child(child, model, node) {
		add_tiles(model, subspace, tiles, child->id, beside, opens);
	}
	if (id == beside) {
		add_tile(subspace, tiles, opens);
	}
}

static struct tiles find_tiles(const struct shale_model *model,
			       const struct shale_subspace *subspace, shale_id beside,
			       shale_id opens) {
	struct tiles tiles = {
	    .rows = shale_xcalloc(model->windows.count, sizeof(struct shale_tile)),
	    .boxes = shale_xcalloc(model->windows.count, sizeof(struct shale_box))};
	add_tiles(model, subspace, &tiles, subspace->root, beside, opens);
	return tiles;
}

static void free_tiles(struct tiles *tiles) {
	free(tiles->rows);
	free(tiles->boxes);
}

static enum shale_room ask_function(const struct shale_model *model,
				    const struct shale_subspace *subspace,
				    const struct shale_subspace_place *place, struct tiles *tiles) {
	struct shale_box area = place->area;
	const struct shale_layout_question question = {.subspace = subspace->id,
						       .function = subspace->function,
						       .width = area.width,
						       .height = area.height,
						       .count = tiles->count,
						       .tiles = tiles->rows};
	if (model->arrange == NULL || place->monitor == 0 || tiles->count == 0 ||
	    !model->arrange(model->arrange_data, &question, tiles->boxes)) {
		return SHALE_ROOM_AS_TREE;
	}
	int min_width = shale_subspace_min_size(subspace, area, false);
	int min_height = shale_subspace_min_size(subspace, area, true);
	for (int i = 0; i < tiles->count; i++) {
		struct shale_box *box = &tiles->boxes[i];
		if (box->width < min_width || box->height < min_height) {
			return SHALE_ROOM_NO;
		}
		box->x += area.x;
		box->y += area.y;
	}
	return SHALE_ROOM_YES;
}

bool shale_function_place(const struct shale_model *model, const struct shale_subspace *subspace,
			  struct shale_arrangement *result) {
	struct tiles tiles = find_tiles(model, subspace, 0, 0);
	bool good = ask_function(model, subspace, &result->subspaces[shale_id_row(subspace->id)],
				 &tiles) == SHALE_ROOM_YES;
	for (int i = 0; good && i < tiles.count; i++) {
		shale_id window = tiles.rows[i].window;
		shale_id cell = shale_window_find(model, window)->node;
		result->windows[shale_id_row(window)].box = tiles.boxes[i];
		result->nodes[shale_id_row(cell)].content = tiles.boxes[i];
	}
	free_tiles(&tiles);
	return good;
}

enum shale_room shale_function_find_room(const struct shale_model *model,
					 const struct shale_subspace *subspace, shale_id window,
					 shale_id beside) {
	struct tiles tiles = find_tiles(model, subspace, beside, window);
	enum shale_room room = ask_function(
	    model, subspace, &model->now.subspaces[shale_id_row(subspace->id)], &tiles);
	free_tiles(&tiles);
	return room;
}

static struct shale_box cell_box(const struct shale_model *model, shale_id cell) {
	return model->now.nodes[shale_id_row(cell)].content;
}

static int box_start(struct shale_box box, bool stacked) { return stacked ? box.y : box.x; }

static int box_end(struct shale_box box, bool stacked) {
	return box_start(box, stacked) + shale_box_extent(box, stacked);
}

/* A line across both boxes meets them. */
static bool are_level(struct shale_box a, struct shale_box b, bool stacked) {
	return box_start(a, !stacked) < box_end(b, !stacked) &&
	       box_start(b, !stacked) < box_end(a, !stacked);
}

shale_id shale_function_find_edge(const struct shale_model *model, shale_id cell,
				  enum shale_direction side) {
	bool stacked = shale_direction_is_stacked(side), first = shale_direction_is_first(side);
	struct shale_box box = cell_box(model, cell);
	shale_id subspace = shale_node_find_subspace(model, cell)->id;
	shale_for_each(struct shale_window, window, &model->windows) {
		if (window->subspace != subspace || !shale_window_has_space(window)) {
			continue;
		}
		struct shale_box other = cell_box(model, window->node);
		if (are_level(box, other, stacked) &&
		    (first ? box_end(other, stacked) == box_start(box, stacked)
			   : box_start(other, stacked) == box_end(box, stacked))) {
			return first ? window->node : cell;
		}
	}
	return 0;
}

/* Which windows the edge moves: from those at the edge, all that face one that it moves. -1: it is
 * their end, 1: it is their start. The boxes are those of now. */
static void find_sides(const struct tiles *tiles, int edge, bool stacked, int *sides) {
	for (bool more = true; more;) {
		more = false;
		for (int i = 0; i < tiles->count; i++) {
			int side = box_end(tiles->boxes[i], stacked) == edge	 ? -1
				   : box_start(tiles->boxes[i], stacked) == edge ? 1
										 : 0;
			for (int j = 0; j < tiles->count && side != 0 && sides[i] == 0; j++) {
				if (sides[j] == -side &&
				    are_level(tiles->boxes[i], tiles->boxes[j], stacked)) {
					sides[i] = side;
					more = true;
				}
			}
		}
	}
}

/* As far as the smallest window on each side can go. */
static int limit_move(const struct tiles *tiles, const int *sides, bool stacked, int least,
		      int delta) {
	for (int i = 0; i < tiles->count; i++) {
		int spare = shale_box_extent(tiles->boxes[i], stacked) - least;
		if (sides[i] < 0 && delta < -spare) {
			delta = -spare;
		} else if (sides[i] > 0 && delta > spare) {
			delta = spare;
		}
	}
	return delta;
}

/* Each window gets the share that its new size is of the old one. The function is asked first, so
 * that a resize which it does not make leaves no trace. */
bool shale_function_move_edge(struct shale_model *model, struct shale_subspace *subspace,
			      shale_id cell, bool stacked, int delta) {
	const struct shale_subspace_place *place =
	    &model->now.subspaces[shale_id_row(subspace->id)];
	int edge = box_end(cell_box(model, cell), stacked), moved = 0;
	int minimum = shale_subspace_min_size(subspace, place->area, stacked);
	struct tiles tiles = find_tiles(model, subspace, 0, 0);
	int *sides = shale_xcalloc((size_t)tiles.count, sizeof(*sides));
	int held = 0;
	for (int i = 0; i < tiles.count; i++) {
		shale_id node = shale_window_find(model, tiles.rows[i].window)->node;
		tiles.boxes[i] = cell_box(model, node);
		if (node == cell) {
			sides[i] = -1;
			held = i;
		}
	}
	find_sides(&tiles, edge, stacked, sides);
	delta = limit_move(&tiles, sides, stacked, minimum > 1 ? minimum : 1, delta);
	for (int i = 0; i < tiles.count && i < SHALE_SHARES_MAX; i++) {
		double size = shale_box_extent(tiles.boxes[i], stacked);
		tiles.rows[i].shares[stacked] *= (size - sides[i] * delta) / size;
	}
	if (delta != 0 && ask_function(model, subspace, place, &tiles) == SHALE_ROOM_YES) {
		moved = box_end(tiles.boxes[held], stacked) - edge;
	}
	for (int i = 0; moved != 0 && i < tiles.count && i < SHALE_SHARES_MAX; i++) {
		subspace->shares[stacked][i] = tiles.rows[i].shares[stacked];
	}
	free(sides);
	free_tiles(&tiles);
	if (moved != 0) {
		shale_model_update(model);
	}
	return moved != 0;
}
