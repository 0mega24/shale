// SPDX-License-Identifier: BSD-2-Clause
/* The layout "scroll": the children of the top split are columns side by side, and the row of them
 * can be wider than the subspace. A top split with its children one above the other is one column,
 * and inside a column the tree tiles as always. The other layouts keep the widths, and read none of
 * this. */
#include <math.h>

#include "internal.h"

bool shale_node_is_row(const struct shale_node *node) {
	return node != NULL && node->parent == 0 && node->first != 0 && !node->stacked;
}

struct shale_node *shale_node_find_column(const struct shale_model *model, shale_id id) {
	struct shale_node *node = shale_node_find(model, id), *parent = NULL;
	while (node != NULL && (parent = shale_node_find(model, node->parent)) != NULL &&
	       !shale_node_is_row(parent)) {
		node = parent;
	}
	return node;
}

static const struct shale_node *first_column(const struct shale_model *model,
					     const struct shale_subspace *subspace) {
	const struct shale_node *root = shale_node_find(model, subspace->root);
	return shale_node_is_row(root) ? shale_node_find(model, root->first) : root;
}

struct shale_box shale_subspace_view(const struct shale_subspace *subspace, struct shale_box area) {
	int inset = subspace->settings.row_inset;
	bool canvas = subspace->layout == SHALE_LAYOUT_CANVAS;
	if ((canvas || subspace->layout == SHALE_LAYOUT_SCROLL) && area.width > 2 * inset) {
		area.x += inset;
		area.width -= 2 * inset;
	}
	if (canvas && area.height > 2 * inset) {
		area.y += inset;
		area.height -= 2 * inset;
	}
	return area;
}

const struct shale_window *shale_row_newest(const struct shale_model *model,
					    const struct shale_subspace *subspace) {
	const struct shale_window *newest = NULL;
	shale_for_each(struct shale_window, window, &model->windows) {
		if (window->subspace == subspace->id && window->node != 0 &&
		    shale_window_has_space(window) && !window->hidden &&
		    (newest == NULL || window->focused > newest->focused ||
		     (window->focused == newest->focused &&
		      window->node == subspace->scroll.cell))) {
			newest = window;
		}
	}
	return newest;
}

/* The pixels are those of a sum, so that three thirds fill the subspace. */
static double column_width(const struct shale_subspace *subspace, const struct shale_node *column,
			   struct shale_box view, int cells) {
	double width = column->width != 0 ? column->width : subspace->settings.column_width;
	int least = shale_least_size(shale_subspace_min_size(subspace, view, false), cells);
	return fmin(fmax((width != 0 ? width : 0.5) * view.width, least), view.width);
}

static int follow_side(int all, int from, int size, int view, int view_size) {
	int past = all + from + size - view - view_size;
	all -= past > 0 ? past : 0;
	return all + from < view ? view - from : all;
}

void shale_scroll_follow(struct shale_box *all, struct shale_box box, struct shale_box view,
			 bool rests) {
	int x = all->x + box.x, y = all->y + box.y;
	bool seen = x < view.x + view.width && x + box.width > view.x && y < view.y + view.height &&
		    y + box.height > view.y;
	if (!rests || !seen) {
		all->x = follow_side(all->x, box.x, box.width, view.x, view.width);
		all->y = follow_side(all->y, box.y, box.height, view.y, view.height);
	}
}

bool shale_scroll_is_rounded(double share, double now, int size, int exact_size) {
	return size != exact_size && fabs(share - now) * size < 2;
}

static int round_edge(double edge) { return (int)lround(edge + 1e-6); }

void shale_row_place(const struct shale_model *model, const struct shale_subspace *subspace,
		     struct shale_box area, struct shale_node_place *places) {
	const struct shale_box view = shale_subspace_view(subspace, area);
	const struct shale_window *newest = shale_row_newest(model, subspace);
	const struct shale_node *front =
	    shale_node_find_column(model, newest != NULL ? newest->node : 0);
	const struct shale_node *kept = shale_node_find_column(model, subspace->scroll.cell);
	double end = 0;
	int kept_from = 0;
	for (const struct shale_node *column = first_column(model, subspace); column != NULL;
	     column = shale_node_find(model, column->next)) {
		struct shale_node_place *place = &places[shale_id_row(column->id)];
		int from = round_edge(end);
		kept_from = column == kept ? from : kept_from;
		if (place->cells > 0) {
			end += column_width(subspace, column, view, place->cells);
			place->box =
			    (struct shale_box){from, 0, round_edge(end) - from, view.height};
		}
	}
	struct shale_box row = {view.x, view.y, round_edge(end), view.height};
	if (kept != NULL) {
		row.x += (int)lround(subspace->scroll.x * view.width) - kept_from;
	}
	if (newest != NULL && front != NULL) {
		shale_scroll_follow(&row, places[shale_id_row(front->id)].box, view,
				    subspace->scroll.rests == newest->id);
	}
	/* The row ends at the edges, and a short one is at the left. */
	int last = view.x + view.width - row.width;
	row.x = row.x < last ? last : row.x;
	row.x = row.x > view.x ? view.x : row.x;
	for (const struct shale_node *column = first_column(model, subspace); column != NULL;
	     column = shale_node_find(model, column->next)) {
		places[shale_id_row(column->id)].box.x += row.x;
		places[shale_id_row(column->id)].box.y += row.y;
	}
	const struct shale_node *root = shale_node_find(model, subspace->root);
	if (shale_node_is_row(root)) {
		places[shale_id_row(root->id)].box = row;
	}
}

bool shale_row_shows(const struct shale_model *model, const struct shale_subspace *subspace,
		     struct shale_box area, const struct shale_node_place *places, shale_id cell) {
	const struct shale_box view = shale_subspace_view(subspace, area);
	const struct shale_node *column = shale_node_find_column(model, cell);
	const struct shale_box box = places[shale_id_row(column->id)].box;
	return box.x < view.x + view.width && box.x + box.width > view.x;
}

/* Where the column is now, from the left side of the view. */
static double now_at(const struct shale_model *model, const struct shale_subspace *subspace,
		     const struct shale_node *column) {
	const struct shale_box view =
	    shale_subspace_view(subspace, model->now.subspaces[shale_id_row(subspace->id)].area);
	return (double)(model->now.nodes[shale_id_row(column->id)].box.x - view.x) / view.width;
}

void shale_rows_store(struct shale_model *model) {
	shale_for_each(struct shale_subspace, subspace, &model->subspaces) {
		if (subspace->layout != SHALE_LAYOUT_SCROLL) {
			continue;
		}
		const struct shale_window *newest = shale_row_newest(model, subspace);
		if (newest == NULL) {
			continue;
		}
		struct shale_scroll *scroll = &subspace->scroll;
		const int width =
		    shale_subspace_view(subspace,
					model->now.subspaces[shale_id_row(subspace->id)].area)
			.width;
		double x = now_at(model, subspace, shale_node_find_column(model, newest->node));
		if (scroll->cell != newest->node ||
		    !shale_scroll_is_rounded(scroll->x, x, width, scroll->view_width)) {
			scroll->cell = newest->node;
			scroll->x = x;
			scroll->view_width = width;
		}
	}
}

static shale_id other_cell(const struct shale_model *model, shale_id id, shale_id except) {
	const struct shale_node *node = shale_node_find(model, id);
	if (node->first == 0) {
		return id != except ? id : 0;
	}
	shale_id found = 0;
	shale_for_each_child(child, model, node) {
		found = found != 0 ? found : other_cell(model, child->id, except);
	}
	return found;
}

void shale_row_leave_cell(struct shale_model *model, struct shale_subspace *subspace,
			  shale_id cell) {
	if (subspace->scroll.cell != cell) {
		return;
	}
	const struct shale_node *column = shale_node_find_column(model, cell);
	subspace->scroll.cell = other_cell(model, column->id, cell);
	if (subspace->scroll.cell != 0 || subspace->layout != SHALE_LAYOUT_SCROLL) {
		return;
	}
	const struct shale_node *next = shale_node_shown_neighbor(model, column, true);
	if (next == NULL) { /* else the next one comes to its place */
		next = shale_node_shown_neighbor(model, column, false);
		subspace->scroll.x = next != NULL ? now_at(model, subspace, next) : 0;
	}
	subspace->scroll.cell = next != NULL ? other_cell(model, next->id, 0) : 0;
}

shale_id shale_row_find_side(const struct shale_model *model, shale_id cell, bool forward) {
	const struct shale_node *column = shale_node_find_column(model, cell);
	if (model->now.nodes[shale_id_row(column->id)].cells <= 1) {
		column = shale_node_shown_neighbor(model, column, forward);
	}
	return column != NULL ? other_cell(model, column->id, cell) : 0;
}

/* NULL: it is not in a row, or it has no space there. */
static struct shale_node *shown_column(const struct shale_model *model, shale_id id) {
	const struct shale_subspace *subspace =
	    shale_node_find_subspace(model, shale_part_node(model, id));
	struct shale_node *column = shale_node_find_column(model, shale_part_node(model, id));
	bool shown = subspace != NULL && subspace->layout == SHALE_LAYOUT_SCROLL &&
		     !shale_node_is_row(column) &&
		     model->now.nodes[shale_id_row(column->id)].cells > 0;
	return shown ? column : NULL;
}

shale_id shale_node_column(const struct shale_model *model, shale_id id) {
	const struct shale_node *column = shown_column(model, id);
	return column != NULL ? column->id : 0;
}

/* The window of a cell on a canvas. */
static struct shale_window *canvas_window(const struct shale_model *model, shale_id id) {
	const struct shale_node *cell = shale_node_find(model, shale_part_node(model, id));
	struct shale_window *window = shale_window_find(model, cell != NULL ? cell->window : 0);
	const struct shale_subspace *subspace =
	    shale_subspace_find(model, window != NULL ? window->subspace : 0);
	bool found = subspace != NULL && subspace->layout == SHALE_LAYOUT_CANVAS &&
		     shale_window_is_tiled(window);
	return found ? window : NULL;
}

double shale_node_column_width(const struct shale_model *model, shale_id id) {
	const struct shale_window *window = canvas_window(model, id);
	if (window != NULL) {
		return window->spot.width;
	}
	const struct shale_node *column = shown_column(model, id);
	if (column == NULL) {
		return 0;
	}
	const struct shale_subspace *subspace = shale_node_find_subspace(model, column->id);
	const struct shale_box view =
	    shale_subspace_view(subspace, model->now.subspaces[shale_id_row(subspace->id)].area);
	return (double)model->now.nodes[shale_id_row(column->id)].box.width / view.width;
}

bool shale_subspace_find_scroll(const struct shale_model *model, shale_id id, struct shale_box *all,
				struct shale_box *view) {
	const struct shale_subspace *subspace = shale_subspace_find(model, id);
	if (subspace != NULL && subspace->layout == SHALE_LAYOUT_CANVAS) {
		return shale_canvas_find_extent(model, subspace, all, view);
	}
	if (subspace == NULL || subspace->layout != SHALE_LAYOUT_SCROLL || subspace->root == 0) {
		return false;
	}
	*all = model->now.nodes[shale_id_row(subspace->root)].box;
	*view = shale_subspace_view(subspace, model->now.subspaces[shale_id_row(id)].area);
	return true;
}

bool shale_node_set_column_width(struct shale_model *model, shale_id id, double width) {
	struct shale_node *column = shown_column(model, id);
	struct shale_window *window = canvas_window(model, id);
	if (window != NULL && width > 0 && width <= 1) {
		return shale_canvas_set_width(model, window, width);
	}
	if (column == NULL || !(width > 0 && width <= 1)) {
		return false;
	}
	column->width = width;
	shale_node_find_subspace(model, column->id)->scroll.rests = 0;
	shale_model_update(model);
	return true;
}

bool shale_row_move_edge(struct shale_model *model, struct shale_node *column, int delta) {
	struct shale_subspace *subspace = shale_node_find_subspace(model, column->id);
	const struct shale_box view =
	    shale_subspace_view(subspace, model->now.subspaces[shale_id_row(subspace->id)].area);
	const struct shale_node_place *place = &model->now.nodes[shale_id_row(column->id)];
	int least = shale_least_size(shale_subspace_min_size(subspace, view, false), place->cells);
	double width = fmin(fmax((double)place->box.width + delta, least), view.width);
	if ((int)width == place->box.width) {
		return false;
	}
	/* Its left side stays, also when the window with the focus is in the one beside it. */
	subspace->scroll.cell = other_cell(model, column->id, 0);
	subspace->scroll.x = now_at(model, subspace, column);
	const struct shale_window *newest = shale_row_newest(model, subspace);
	subspace->scroll.rests = newest != NULL ? newest->id : 0;
	column->width = width / view.width;
	shale_model_update(model);
	return true;
}
