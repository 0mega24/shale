// SPDX-License-Identifier: BSD-2-Clause
/* The layout "scroll": the children of the top split are columns side by side, and the row of them
 * can be wider than the subspace. A top split with its children one above the other is one column,
 * and inside a column the tree tiles as always. The other layouts keep the widths, and read none of
 * this. */
#include <math.h>
#include <stdlib.h>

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

/* Of windows that never had the focus the first one counts, so that a later one does not move the
 * row.
 */
static bool is_newer_in_row(const struct shale_window *window, const struct shale_window *than) {
	return window->focused != than->focused ? window->focused > than->focused
						: window->opened < than->opened;
}

const struct shale_window *shale_row_newest(const struct shale_model *model,
					    const struct shale_subspace *subspace) {
	const struct shale_window *newest = NULL;
	shale_for_each(struct shale_window, window, &model->windows) {
		if (window->subspace == subspace->id && window->node != 0 &&
		    shale_window_has_space(window) && !window->hidden &&
		    (newest == NULL || is_newer_in_row(window, newest))) {
			newest = window;
		}
	}
	return newest;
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

const struct shale_window *shale_span_newest(const struct shale_model *model,
					     const struct shale_arrangement *result,
					     shale_id lead) {
	const struct shale_window *newest = NULL;
	shale_for_each(struct shale_subspace, subspace, &model->subspaces) {
		if (result->subspaces[shale_id_row(subspace->id)].span.lead != lead) {
			continue;
		}
		const struct shale_window *window = shale_row_newest(model, subspace);
		if (window != NULL && (newest == NULL || is_newer_in_row(window, newest))) {
			newest = window;
		}
	}
	return newest;
}

/* The pixels are those of a sum, so that three thirds fill the subspace. */
static double column_width(const struct shale_subspace *subspace, const struct shale_node *column,
			   struct shale_box unit, int cells) {
	double width = column->width != 0 ? column->width : subspace->settings.column_width;
	int least = shale_least_size(shale_subspace_min_size(subspace, unit, false), cells);
	return fmin(fmax((width != 0 ? width : 0.5) * unit.width, least), unit.width);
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
	return size != exact_size && fabs(share - now) * size < 1.5;
}

static int round_edge(double edge) { return (int)lround(edge + 1e-6); }

/* Of the member and the next ones, from the column on. */
static const struct shale_node *shown_from(const struct shale_model *model,
					   const struct shale_span *span,
					   const struct shale_arrangement *result, int *member,
					   const struct shale_node *column) {
	for (;;) {
		for (; column != NULL; column = shale_node_find(model, column->next)) {
			if (result->nodes[shale_id_row(column->id)].cells > 0) {
				return column;
			}
		}
		if (++*member >= span->member_count) {
			return NULL;
		}
		column = first_column(model, shale_subspace_find(model, span->members[*member]));
	}
}

/* The columns that have space, from left to right, with `member` as the index of their subspace. */
/* NOLINTBEGIN(bugprone-macro-parentheses): a name that it declares cannot have parentheses. */
#define for_each_column(column, member, model, span, result)                                       \
	for (int member = -1, *member##_at = &member; member##_at != NULL; member##_at = NULL)     \
		for (const struct shale_node *column =                                             \
			 shown_from(model, span, result, member##_at, NULL);                       \
		     (column) != NULL;                                                             \
		     (column) = shown_from(model, span, result, member##_at,                       \
					   shale_node_find(model, (column)->next)))
/* NOLINTEND(bugprone-macro-parentheses) */

/* One after the other from 0 on. Returns the width of all. */
static int line_up(const struct shale_model *model, const struct shale_span *span,
		   struct shale_arrangement *result) {
	const struct shale_box unit = {0, 0, span->unit, span->height};
	double end = 0;
	for_each_column(column, member, model, span, result) {
		struct shale_node_place *place = &result->nodes[shale_id_row(column->id)];
		place->along = round_edge(end);
		end += column_width(shale_subspace_find(model, span->members[member]), column, unit,
				    place->cells);
		place->box.width = round_edge(end) - place->along;
	}
	return round_edge(end);
}

/* The place of a row, as one of its members knows it. */
struct kept_row {
	int start;
	enum shale_kept kept;
	bool other_parts; /* a monitor shows the row now and did not before, or does not any more */
};

/* The columns are lined up from 0 on. */
static struct kept_row find_kept(const struct shale_model *model, const struct shale_span *span,
				 const struct shale_arrangement *result,
				 const struct shale_window *newest) {
	struct kept_row best = {0};
	bool found = false;
	for (int i = 0; i < span->member_count; i++) {
		const struct shale_subspace *subspace =
		    shale_subspace_find(model, span->members[i]);
		const struct shale_scroll scroll = subspace->scroll;
		const struct shale_node *column = shale_node_find_column(model, scroll.cell);
		const struct shale_span_part *part = shale_span_find_part(
		    span, result->subspaces[shale_id_row(subspace->id)].span.monitor);
		best.other_parts |= scroll.monitor != (part != NULL ? part->monitor : 0);
		enum shale_kept holds =
		    part != NULL && part->monitor == scroll.monitor ? scroll.kept : SHALE_KEPT_OLD;
		if (holds == SHALE_KEPT_NEWEST && (newest == NULL || newest->node != scroll.cell)) {
			holds = SHALE_KEPT_SHOWN; /* it was the newest one of fewer monitors */
		}
		if (part != NULL && column != NULL && (!found || holds > best.kept)) {
			best.start = part->from + (int)lround(scroll.x * span->unit) -
				     result->nodes[shale_id_row(column->id)].along;
			best.kept = holds;
			found = true;
		}
	}
	return best;
}

/* When a monitor comes or goes, nothing moves on the other ones. */
static bool row_stays(const struct shale_span *span, struct kept_row kept) {
	return span->member_count > 1 && kept.other_parts && kept.kept > SHALE_KEPT_OLD;
}

/* A long row reaches both ends of the view, and a short one is at the left. */
static int keep_ends(const struct shale_span *span, int start, int width) {
	const int last = span->width - width;
	start = start < last ? last : start;
	return start > 0 ? 0 : start;
}

/* Pixels: the gaps of two places that are alike can differ by so much. */
enum { SHALE_ROUNDED_GAP = 2 };

/* The column is whole on one monitor. Of the places for that it is the one with the smallest gap at
 * an end of the row, and of those the nearest: a row that is there stays. */
static int follow_column(const struct shale_span *span, int start, int width,
			 const struct shale_node_place *column) {
	const int from[] = {start, keep_ends(span, start, width)};
	int best = 0, least = 0;
	for (int i = 0; i < 4 * span->part_count; i++) { /* first the gap, then the place */
		const struct shale_span_part *part = &span->parts[i / 2 % span->part_count];
		const int moved = follow_side(from[i % 2], column->along, column->box.width,
					      part->from, part->view.width);
		const int gap = abs(moved - keep_ends(span, moved, width));
		if (i == 0 || (i < 2 * span->part_count && gap < least)) {
			least = gap;
			best = moved;
		} else if (i >= 2 * span->part_count &&
			   gap <= least + (least > 0 ? SHALE_ROUNDED_GAP : 0) &&
			   abs(moved - start) < abs(best - start)) {
			best = moved;
		}
	}
	return best;
}

/* Where the row begins, along. */
static int find_start(const struct shale_model *model, const struct shale_span *span,
		      const struct shale_arrangement *result, int width) {
	const struct shale_window *newest = shale_span_newest(
	    model, result, result->subspaces[shale_id_row(span->members[0])].span.lead);
	const struct shale_node *front =
	    shale_node_find_column(model, newest != NULL ? newest->node : 0);
	const struct kept_row kept = find_kept(model, span, result, newest);
	bool rests = newest != NULL && row_stays(span, kept);
	for (int i = 0; i < span->member_count; i++) {
		rests |= shale_scroll_rests(shale_subspace_find(model, span->members[i]), newest);
	}
	if (span->member_count > 1 && rests && kept.start < span->width && kept.start + width > 0) {
		return kept.start;
	}
	const int start = keep_ends(span, kept.start, width);
	if (front == NULL) {
		return start;
	}
	const struct shale_node_place *place = &result->nodes[shale_id_row(front->id)];
	bool seen =
	    start + place->along < span->width && start + place->along + place->box.width > 0;
	return rests && seen ? start : follow_column(span, kept.start, width, place);
}

void shale_row_place(const struct shale_model *model, const struct shale_span *span,
		     struct shale_arrangement *result) {
	const int width = line_up(model, span, result);
	const int start = width > 0 ? find_start(model, span, result, width) : 0;
	const struct shale_box view = {span->parts[0].view.x, span->y, span->width, span->height};
	for (int i = 0; i < span->member_count; i++) {
		struct shale_subspace_place *place =
		    &result->subspaces[shale_id_row(span->members[i])];
		place->span.visible = span->visible;
		place->span.unit = span->unit;
		place->span.view = view;
		place->span.all = (struct shale_box){view.x + start, view.y, width, view.height};
		const struct shale_span_part *part =
		    shale_span_find_part(span, place->span.monitor);
		place->span.from = part != NULL ? part->from : 0;
	}
	for_each_column(column, member, model, span, result) {
		struct shale_node_place *place = &result->nodes[shale_id_row(column->id)];
		int size = place->box.width, along = place->along + start;
		const struct shale_span_part *part = shale_span_part_at(span, along, size);
		place->along = along;
		place->monitor = part->monitor;
		place->in_view = along < span->width && along + size > 0;
		place->box = (struct shale_box){part->view.x + along - part->from, span->y, size,
						span->height};
		const struct shale_node *root = shale_node_find(model, column->parent);
		if (root != NULL) { /* it grows to its last column */
			struct shale_box *row = &result->nodes[shale_id_row(root->id)].box;
			row->x = row->height == 0 ? place->box.x : row->x;
			row->y = span->y;
			row->width = place->box.x + size - row->x;
			row->height = span->height;
		}
	}
}

struct shale_node *shale_row_neighbor(const struct shale_model *model,
				      const struct shale_node *column, bool forward) {
	struct shale_node *next = shale_node_shown_neighbor(model, column, forward);
	const struct shale_subspace *subspace = shale_node_find_subspace(model, column->id);
	if (next != NULL || subspace == NULL || subspace->layout != SHALE_LAYOUT_SCROLL) {
		return next;
	}
	const struct shale_arrangement *now = &model->now;
	struct shale_span span =
	    shale_span_find(model, now, now->subspaces[shale_id_row(subspace->id)].span.lead);
	const struct shale_node *before = NULL, *found = NULL;
	for_each_column(other, member, model, &span, now) {
		if (forward ? before == column : other == column) {
			found = forward ? other : before;
			break;
		}
		before = other;
	}
	shale_span_finish(&span);
	return found != NULL ? shale_node_find(model, found->id) : NULL;
}

shale_id shale_row_last_monitor(const struct shale_model *model, const struct shale_window *window,
				enum shale_direction direction) {
	const struct shale_arrangement *now = &model->now;
	if (shale_direction_is_stacked(direction)) {
		return now->windows[shale_id_row(window->id)].monitor;
	}
	struct shale_span span =
	    shale_span_find(model, now, now->subspaces[shale_id_row(window->subspace)].span.lead);
	int last = shale_direction_is_first(direction) ? 0 : span.part_count - 1;
	shale_id monitor = span.parts[last].monitor;
	shale_span_finish(&span);
	return monitor;
}

/* Where the column is now, from the left side of the monitor of the subspace. */
static double now_at(const struct shale_model *model, const struct shale_subspace *subspace,
		     const struct shale_node *column) {
	const struct shale_span_place *span =
	    &model->now.subspaces[shale_id_row(subspace->id)].span;
	return (double)(model->now.nodes[shale_id_row(column->id)].along - span->from) / span->unit;
}

static void keep_column(const struct shale_model *model, struct shale_subspace *subspace,
			const struct shale_node *column, shale_id cell, enum shale_kept kept) {
	struct shale_scroll *scroll = &subspace->scroll;
	const int unit = model->now.subspaces[shale_id_row(subspace->id)].span.unit;
	const double x = now_at(model, subspace, column);
	/* Of a row over several monitors each member must give the same place. */
	bool same = !shale_subspace_is_joined(model, &model->now, subspace->id) ||
		    lround(scroll->x * unit) == lround(x * unit);
	if (scroll->cell != cell || scroll->kept != kept || !same ||
	    !shale_scroll_is_rounded(scroll->x, x, unit, scroll->view_width)) {
		scroll->cell = cell;
		scroll->x = x;
		scroll->view_width = unit;
	}
	scroll->kept = kept;
}

/* Each monitor that shows the row keeps the first column there, and the one with the newest window
 * keeps that. */
static void store_row(struct shale_model *model, struct shale_span *span) {
	const struct shale_arrangement *now = &model->now;
	const struct shale_window *newest =
	    shale_span_newest(model, now, now->subspaces[shale_id_row(span->members[0])].span.lead);
	const struct shale_node *front =
	    newest != NULL ? shale_node_find_column(model, newest->node) : NULL;
	bool joined = span->member_count > 1;
	if (row_stays(span, find_kept(model, span, now, newest))) {
		shale_span_set_rest(model, span->members[0], newest);
	}
	for (int i = 0; i < span->member_count; i++) {
		struct shale_subspace *subspace = shale_subspace_find(model, span->members[i]);
		const struct shale_subspace_place *place =
		    &now->subspaces[shale_id_row(subspace->id)];
		bool keeps = false;
		shale_id monitor = shale_span_find_part(span, place->span.monitor) != NULL
				       ? place->span.monitor
				       : 0;
		/* Alone it can be a guest, and has the same share when it is at home again. */
		if (joined && subspace->scroll.monitor != monitor) {
			subspace->scroll.kept = SHALE_KEPT_OLD;
		}
		subspace->scroll.monitor = monitor;
		if (!span->one_away) {
			subspace->scroll.rank = i;
		}
		if (front != NULL && (!joined || now->nodes[shale_id_row(front->id)].in_view) &&
		    now->nodes[shale_id_row(front->id)].monitor == place->span.monitor) {
			keep_column(model, subspace, front, newest->node, SHALE_KEPT_NEWEST);
			continue;
		}
		for_each_column(column, member, model, span, now) {
			const struct shale_node_place *at = &now->nodes[shale_id_row(column->id)];
			if (joined && at->in_view && at->monitor == place->span.monitor && !keeps) {
				keeps = true;
				keep_column(model, subspace, column,
					    other_cell(model, column->id, 0), SHALE_KEPT_SHOWN);
			}
		}
		subspace->scroll.kept = keeps ? SHALE_KEPT_SHOWN : SHALE_KEPT_OLD;
	}
}

void shale_rows_store(struct shale_model *model) {
	shale_for_each(struct shale_subspace, subspace, &model->subspaces) {
		if (subspace->layout == SHALE_LAYOUT_SCROLL &&
		    model->now.subspaces[shale_id_row(subspace->id)].span.lead == subspace->id) {
			struct shale_span span = shale_span_find(model, &model->now, subspace->id);
			store_row(model, &span);
			shale_span_finish(&span);
		}
	}
}

void shale_row_leave_cell(struct shale_model *model, struct shale_subspace *subspace,
			  shale_id cell) {
	bool scrolls = subspace->layout == SHALE_LAYOUT_SCROLL;
	const struct shale_node *column = shale_node_find_column(model, cell);
	const struct shale_node *next = NULL;
	shale_for_each(struct shale_subspace, other, &model->subspaces) {
		if (other->scroll.cell != cell) {
			continue;
		}
		other->scroll.cell = other_cell(model, column->id, cell);
		other->scroll.kept = SHALE_KEPT_OLD; /* the share was for the cell that goes */
		if (other->scroll.cell != 0 || !scrolls) {
			continue;
		}
		next = shale_row_neighbor(model, column, true);
		if (next == NULL) { /* else the next one comes to its place */
			next = shale_row_neighbor(model, column, false);
			other->scroll.x = next != NULL ? now_at(model, other, next) : 0;
		}
		other->scroll.cell = next != NULL ? other_cell(model, next->id, 0) : 0;
	}
}

shale_id shale_row_find_side(const struct shale_model *model, shale_id cell, bool forward) {
	const struct shale_node *column = shale_node_find_column(model, cell);
	if (model->now.nodes[shale_id_row(column->id)].cells <= 1) {
		column = shale_row_neighbor(model, column, forward);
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
	return (double)model->now.nodes[shale_id_row(column->id)].box.width /
	       model->now.subspaces[shale_id_row(subspace->id)].span.unit;
}

bool shale_subspace_find_scroll(const struct shale_model *model, shale_id id, struct shale_box *all,
				struct shale_box *view) {
	const struct shale_subspace *subspace = shale_subspace_find(model, id);
	if (subspace != NULL && subspace->layout == SHALE_LAYOUT_CANVAS) {
		return shale_canvas_find_extent(model, subspace, all, view);
	}
	if (subspace == NULL || subspace->layout != SHALE_LAYOUT_SCROLL) {
		return false;
	}
	const struct shale_span_place *span = &model->now.subspaces[shale_id_row(id)].span;
	*all = span->all;
	*view = span->view;
	return all->width > 0;
}

bool shale_subspace_find_part(const struct shale_model *model, shale_id id, shale_id monitor,
			      struct shale_box *all, struct shale_box *view) {
	const struct shale_subspace *subspace = shale_subspace_find(model, id);
	if (subspace != NULL && subspace->layout == SHALE_LAYOUT_CANVAS) {
		return shale_canvas_find_part(model, subspace, monitor, all, view);
	}
	if (subspace == NULL || subspace->layout != SHALE_LAYOUT_SCROLL) {
		return false;
	}
	const struct shale_arrangement *now = &model->now;
	struct shale_span span =
	    shale_span_find(model, now, now->subspaces[shale_id_row(id)].span.lead);
	const struct shale_span_part *part = shale_span_find_part(&span, monitor);
	*all = (struct shale_box){0};
	*view = part != NULL
		    ? (struct shale_box){part->view.x, span.y, part->view.width, span.height}
		    : (struct shale_box){0};
	for_each_column(column, member, model, &span, now) {
		const struct shale_node_place *place = &now->nodes[shale_id_row(column->id)];
		if (part != NULL && place->monitor == monitor) {
			int left = all->width == 0 ? place->box.x : all->x;
			*all = (struct shale_box){
			    left, span.y, place->box.x + place->box.width - left, span.height};
		}
	}
	shale_span_finish(&span);
	return all->width > 0;
}

int shale_span_find_place(const struct shale_model *model, shale_id window, int by,
			  shale_id *monitor) {
	const struct shale_arrangement *now = &model->now;
	const shale_id cell = shale_window_find(model, window)->node;
	const struct shale_subspace *subspace = shale_node_find_subspace(model, cell);
	const bool canvas = subspace->layout == SHALE_LAYOUT_CANVAS;
	const struct shale_node_place *place =
	    &now->nodes[shale_id_row(canvas ? cell : shale_node_find_column(model, cell)->id)];
	struct shale_span span =
	    shale_span_find(model, now, now->subspaces[shale_id_row(subspace->id)].span.lead);
	const struct shale_span_part *part = shale_span_part_at(
	    &span, place->along + by, canvas ? place->content.width : place->box.width);
	const int x = part->view.x + place->along + by - part->from;
	*monitor = part->monitor;
	shale_span_finish(&span);
	return x;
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
	shale_span_set_rest(model, shale_node_find_subspace(model, column->id)->id, NULL);
	shale_model_update(model);
	return true;
}

bool shale_row_move_edge(struct shale_model *model, struct shale_node *column, int delta) {
	const struct shale_arrangement *now = &model->now;
	struct shale_subspace *subspace = shale_node_find_subspace(model, column->id);
	const struct shale_span_place *span = &now->subspaces[shale_id_row(subspace->id)].span;
	const struct shale_box unit = {0, 0, span->unit, span->view.height};
	const struct shale_node_place *place = &now->nodes[shale_id_row(column->id)];
	int least = shale_least_size(shale_subspace_min_size(subspace, unit, false), place->cells);
	double width = fmin(fmax((double)place->box.width + delta, least), unit.width);
	if ((int)width == place->box.width) {
		return false;
	}
	/* Its left side stays, also when the window with the focus is in the one beside it. */
	struct shale_subspace *holds = shale_subspace_find(
	    model, shale_span_member_on(model, now, subspace->id, place->monitor));
	holds->scroll.cell = other_cell(model, column->id, 0);
	holds->scroll.x = now_at(model, holds, column);
	holds->scroll.kept = SHALE_KEPT_HELD;
	shale_span_set_rest(model, subspace->id, shale_span_newest(model, now, span->lead));
	column->width = width / unit.width;
	shale_model_update(model);
	return true;
}

void shale_span_uncover(struct shale_model *model, const struct shale_window *window,
			shale_id monitor) {
	const struct shale_arrangement *now = &model->now;
	struct shale_subspace *holds =
	    shale_subspace_find(model, shale_span_member_on(model, now, window->subspace, monitor));
	const struct shale_subspace_place *to = &now->subspaces[shale_id_row(holds->id)];
	const struct shale_span_place *span = &to->span;
	if (!now->windows[shale_id_row(window->id)].covered || !to->visible ||
	    span->monitor != monitor || now->monitors[shale_id_row(monitor)].cover != 0) {
		return;
	}
	const int view = shale_subspace_view(holds, to->area).width;
	if (holds->layout == SHALE_LAYOUT_CANVAS) {
		const struct shale_node_place *place = &now->nodes[shale_id_row(window->node)];
		shale_canvas_move_plane(
		    model, holds->id,
		    -follow_side(0, place->along, place->content.width, span->from, view), 0);
	} else {
		const struct shale_node *column = shale_node_find_column(model, window->node);
		const struct shale_node_place *place = &now->nodes[shale_id_row(column->id)];
		const int by = follow_side(0, place->along, place->box.width, span->from, view);
		const int start = span->all.x - span->view.x + by;
		if (start > 0 || (start < 0 && start + span->all.width < span->view.width)) {
			return;
		}
		holds->scroll.cell = window->node;
		holds->scroll.x = now_at(model, holds, column) + (double)by / span->unit;
		holds->scroll.kept = SHALE_KEPT_HELD;
	}
	shale_span_set_rest(model, holds->id, window);
	shale_model_update(model);
}
