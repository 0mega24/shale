// SPDX-License-Identifier: BSD-2-Clause
/* Tabs: several windows in one cell. The cell knows the one that shows, and each window knows its
 * cell and its rank there. So for the tree and each layout a group is one cell with one window. */
#include "internal.h"

/* The model clock when the user wanted to see it last. */
static uint64_t wanted_since(const struct shale_window *window) {
	uint64_t since = window->focused;
	since = window->maximized > since ? window->maximized : since;
	return window->fullscreen > since ? window->fullscreen : since;
}

/* A floating window keeps its cell, and shows there only when no other one has space in it. */
static bool is_before(const struct shale_window *window, const struct shale_window *other) {
	const bool space = shale_window_has_space(window), shown = space && !window->minimized;
	const bool other_space = shale_window_has_space(other);
	if (space != other_space) {
		return space;
	}
	if (shown != (other_space && !other->minimized)) {
		return shown;
	}
	return wanted_since(window) > wanted_since(other);
}

/* The commands change the spot of the front one only. */
static void share_spot(struct shale_model *model, const struct shale_window *front) {
	shale_for_each(struct shale_window, window, &model->windows) {
		if (window->node == front->node) {
			window->spot = front->spot;
		}
	}
}

void shale_tabs_pick(struct shale_model *model) {
	shale_for_each(struct shale_window, window, &model->windows) {
		const struct shale_node *cell = shale_node_find(model, window->node);
		if (cell != NULL && cell->window != window->id) {
			window->spot = shale_window_find(model, cell->window)->spot;
		}
	}
	shale_for_each(struct shale_window, window, &model->windows) {
		struct shale_node *cell = shale_node_find(model, window->node);
		if (cell != NULL && cell->window != window->id &&
		    is_before(window, shale_window_find(model, cell->window))) {
			cell->window = window->id;
		}
	}
}

bool shale_window_shares_cell(const struct shale_model *model, const struct shale_window *window) {
	shale_for_each(struct shale_window, other, &model->windows) {
		if (window->node != 0 && other != window && other->node == window->node &&
		    shale_window_has_space(other)) {
			return true;
		}
	}
	return false;
}

const struct shale_window *shale_node_find_tile(const struct shale_model *model,
						const struct shale_node *cell) {
	const struct shale_window *tile = NULL;
	shale_for_each(struct shale_window, window, &model->windows) {
		if (window->node == cell->id && shale_window_is_tiled(window) &&
		    (tile == NULL || window->id == cell->window ||
		     (tile->id != cell->window && is_before(window, tile)))) {
			tile = window;
		}
	}
	return tile;
}

bool shale_tabs_leave(struct shale_model *model, struct shale_window *window) {
	struct shale_node *cell = shale_node_find(model, window->node);
	const bool shares = shale_window_shares_cell(model, window);
	const struct shale_window *front = NULL;
	if (cell->window == window->id) {
		share_spot(model, window);
	}
	shale_for_each(struct shale_window, other, &model->windows) {
		if (other != window && other->node == cell->id &&
		    (front == NULL || is_before(other, front))) {
			front = other;
		}
	}
	if (front == NULL) {
		return false;
	}
	cell->window = front->id;
	window->node = 0;
	window->rank = 0;
	if (shares) {
		window->spot.width = 0; /* the others have it */
	}
	return true;
}

shale_id shale_node_next_tab(const struct shale_model *model, shale_id cell, shale_id after,
			     bool forward) {
	const struct shale_window *from = shale_window_find(model, after), *next = NULL;
	shale_for_each(struct shale_window, window, &model->windows) {
		if (cell != 0 && window->node == cell && shale_window_has_space(window) &&
		    !window->minimized &&
		    (from == NULL ||
		     (forward ? window->rank > from->rank : window->rank < from->rank)) &&
		    (next == NULL ||
		     (forward ? window->rank < next->rank : window->rank > next->rank))) {
			next = window;
		}
	}
	return next != NULL ? next->id : 0;
}

bool shale_node_has_tabs(const struct shale_model *model, shale_id cell) {
	const shale_id first = shale_node_next_tab(model, cell, 0, true);
	return first != 0 && shale_node_next_tab(model, cell, first, true) != 0;
}

/* Makes room in the row before the tab that is at this place without the window, or at the end. */
static int take_rank(struct shale_model *model, const struct shale_window *window, shale_id cell,
		     int place) {
	shale_id at = shale_node_next_tab(model, cell, 0, true);
	for (; at != 0; at = shale_node_next_tab(model, cell, at, true)) {
		if (at != window->id && place-- == 0) {
			break;
		}
	}
	const struct shale_window *before = shale_window_find(model, at);
	int rank = before != NULL ? before->rank : 0;
	shale_for_each(struct shale_window, other, &model->windows) {
		if (other == window || other->node != cell) {
			continue;
		}
		if (before == NULL) {
			rank = other->rank >= rank ? other->rank + 1 : rank;
		} else if (other->rank >= rank) {
			other->rank++;
		}
	}
	return rank;
}

/* The place of a window in its row without the other one, from 0. */
static int find_place(const struct shale_model *model, const struct shale_window *window,
		      const struct shale_window *except) {
	int place = 0;
	shale_id tab = shale_node_next_tab(model, window->node, 0, true);
	for (; tab != 0 && tab != window->id;
	     tab = shale_node_next_tab(model, window->node, tab, true)) {
		place += tab != except->id;
	}
	return place;
}

void shale_tabs_join(struct shale_model *model, struct shale_window *window,
		     const struct shale_window *target, int place) {
	place = place < 0 ? find_place(model, target, window) + 1 : place;
	window->rank = take_rank(model, window, target->node, place);
	window->node = target->node;
	window->spot = target->spot;
	shale_subspace_find(model, window->subspace)->cell = window->node;
}

bool shale_window_move_to_tabs(struct shale_model *model, shale_id id, shale_id target, int place) {
	struct shale_window *window = shale_window_find(model, id);
	const struct shale_window *other = shale_window_find(model, target);
	if (window == NULL || other == NULL || !shale_window_is_tiled(window) ||
	    !shale_window_has_space(other) ||
	    !shale_subspace_find(model, other->subspace)->settings.tabs) {
		return false;
	}
	if (window->node == other->node) {
		const int was = find_place(model, window, window);
		const struct shale_window nobody = {.node = window->node};
		const int last = find_place(model, &nobody, window);
		place = place < 0 && window != other ? find_place(model, other, window) + 1 : place;
		place = place > last ? last : place;
		if (place < 0 || place == was || window->minimized) {
			return false;
		}
		window->rank = take_rank(model, window, window->node, place);
		shale_model_update(model);
		return true;
	}
	shale_model_store_focus(model);
	shale_window_enter_subspace(model, window, other->subspace);
	shale_tabs_join(model, window, other, place);
	shale_span_set_rest(model, window->subspace, NULL);
	shale_model_update(model);
	shale_model_store_focus(model);
	shale_window_end_maximized(model, window->subspace);
	return true;
}

void shale_tabs_end(struct shale_model *model) {
	bool ended = false;
	while (shale_table_has_room(&model->nodes, 2)) {
		struct shale_window *last = NULL; /* each goes right after the front one */
		shale_for_each(struct shale_window, window, &model->windows) {
			if (!shale_window_is_front(model, window) &&
			    !shale_subspace_find(model, window->subspace)->settings.tabs &&
			    (last == NULL || window->rank > last->rank)) {
				last = window;
			}
		}
		if (last == NULL) {
			break;
		}
		struct shale_subspace *subspace = shale_subspace_find(model, last->subspace);
		const shale_id cell = last->node, chosen = subspace->cell;
		shale_node_unlink(model, last);
		shale_node_insert_next_to(model, last, cell);
		subspace->cell = chosen;
		shale_model_resolve(model); /* the next one needs the boxes */
		ended = true;
	}
	if (ended) {
		shale_model_update(model);
	}
}
