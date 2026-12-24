// SPDX-License-Identifier: BSD-2-Clause
/* The layout "canvas": the windows lie on a plane without an end, and the subspace shows a part of
 * it. Each one keeps its spot until the user moves it, and no two overlap. The tree stays beside
 * it for the other layouts, and nothing here reads its order. */
#include <math.h>
#include <stdlib.h>

#include "internal.h"
#include "base/log.h"

/* All in shares of the view. What is closer than TINY touches: a spot is a sum of others. */
static const double TINY = 1e-6;

static const double LEAST_SIZE = 0.05;
static const double FARTHEST = 1000;

static bool sides_overlap(double a, double a_size, double b, double b_size) {
	return a + TINY < b + b_size && b + TINY < a + a_size;
}

static bool spots_overlap(struct shale_spot a, struct shale_spot b) {
	return sides_overlap(a.x, a.width, b.x, b.width) &&
	       sides_overlap(a.y, a.height, b.y, b.height);
}

static bool is_whole_in(struct shale_spot spot, struct shale_spot view) {
	return spot.x + TINY > view.x && spot.x + spot.width < view.x + view.width + TINY &&
	       spot.y + TINY > view.y && spot.y + spot.height < view.y + view.height + TINY;
}

/* It has its spot also while it is hidden or fullscreen. One that floats left it free. */
static bool lies_on(const struct shale_window *window, shale_id subspace) {
	return window->subspace == subspace && window->spot.width != 0 &&
	       shale_window_has_space(window);
}

/* A window in the way, other than this one. */
static const struct shale_window *find_blocker(const struct shale_model *model, shale_id subspace,
					       shale_id except, struct shale_spot spot) {
	shale_for_each(struct shale_window, window, &model->windows) {
		if (window->id != except && lies_on(window, subspace) &&
		    spots_overlap(window->spot, spot)) {
			return window;
		}
	}
	return NULL;
}

/* The spot at that side of the other one, and touching it. */
static struct shale_spot put_past(struct shale_spot spot, struct shale_spot other,
				  enum shale_direction side) {
	switch (side) {
	case SHALE_EAST:
		spot.x = other.x + other.width;
		break;
	case SHALE_WEST:
		spot.x = other.x - spot.width;
		break;
	case SHALE_SOUTH:
		spot.y = other.y + other.height;
		break;
	default:
		spot.y = other.y - spot.height;
		break;
	}
	return spot;
}

/* The first free spot from there on in one direction. */
static struct shale_spot find_free(const struct shale_model *model, shale_id subspace,
				   shale_id except, struct shale_spot spot,
				   enum shale_direction direction) {
	const struct shale_window *blocker;
	while ((blocker = find_blocker(model, subspace, except, spot)) != NULL) {
		spot = put_past(spot, blocker->spot, direction);
	}
	return spot;
}

static struct shale_box view_now(const struct shale_model *model,
				 const struct shale_subspace *subspace) {
	return shale_subspace_view(subspace, model->now.subspaces[shale_id_row(subspace->id)].area);
}

/* What the user sees of the plane. */
static struct shale_spot shown_part(const struct shale_model *model,
				    const struct shale_subspace *subspace) {
	const struct shale_subspace_place *place =
	    &model->now.subspaces[shale_id_row(subspace->id)];
	const struct shale_box view = view_now(model, subspace);
	return (struct shale_spot){(double)(view.x - place->origin_x) / view.width,
				   (double)(view.y - place->origin_y) / view.height, 1, 1};
}

/* The least width or height of a window. */
static double least_share(const struct shale_model *model, const struct shale_subspace *subspace,
			  bool stacked) {
	const struct shale_box view = view_now(model, subspace);
	double least = (double)shale_subspace_min_size(subspace, view, stacked) /
		       shale_box_extent(view, stacked);
	return fmin(fmax(least, LEAST_SIZE), 1);
}

static double new_size(const struct shale_model *model, const struct shale_subspace *subspace,
		       bool stacked) {
	const struct shale_subspace_settings *settings = &subspace->settings;
	double size = stacked ? settings->canvas_height : settings->canvas_width;
	size = size != 0 ? size : stacked ? 1 : 0.5;
	return fmin(fmax(size, least_share(model, subspace, stacked)), 1);
}

/* The size that it has there already, or that of a new window. */
static struct shale_spot size_for(const struct shale_model *model,
				  const struct shale_subspace *subspace,
				  const struct shale_window *window) {
	if (window->subspace == subspace->id && window->spot.width != 0) {
		return window->spot;
	}
	return (struct shale_spot){0, 0, new_size(model, subspace, false),
				   new_size(model, subspace, true)};
}

struct shale_spot shale_canvas_find_spot(const struct shale_model *model,
					 const struct shale_window *window,
					 const struct shale_window *beside) {
	const struct shale_subspace *subspace = shale_subspace_find(model, window->subspace);
	const struct shale_spot view = shown_part(model, subspace);
	struct shale_spot spot = size_for(model, subspace, window);
	if (beside == NULL || !spots_overlap(beside->spot, view)) {
		spot.x = view.x;
		spot.y = view.y;
		return find_free(model, subspace->id, window->id, spot, SHALE_EAST);
	}
	spot.x = beside->spot.x;
	spot.y = beside->spot.y;
	static const enum shale_direction SIDES[] = {SHALE_EAST, SHALE_SOUTH, SHALE_WEST,
						     SHALE_NORTH};
	for (int out_of_view = 0; out_of_view < 2; out_of_view++) {
		for (size_t i = 0; i < sizeof(SIDES) / sizeof(SIDES[0]); i++) {
			const struct shale_spot at = put_past(spot, beside->spot, SIDES[i]);
			if ((out_of_view != 0 || is_whole_in(at, view)) &&
			    find_blocker(model, subspace->id, window->id, at) == NULL) {
				return at;
			}
		}
	}
	return find_free(model, subspace->id, window->id, spot, SHALE_EAST);
}

struct shale_spot shale_canvas_find_spot_at(const struct shale_model *model,
					    const struct shale_window *window,
					    const struct shale_window *other,
					    enum shale_direction side) {
	const struct shale_subspace *subspace = shale_subspace_find(model, other->subspace);
	struct shale_spot spot = size_for(model, subspace, window);
	spot.x = other->spot.x;
	spot.y = other->spot.y;
	return find_free(model, subspace->id, window->id, put_past(spot, other->spot, side), side);
}

bool shale_canvas_is_at(struct shale_spot a, struct shale_spot b) {
	return fabs(a.x - b.x) < TINY && fabs(a.y - b.y) < TINY;
}

/* Of those that have a spot. */
static const struct shale_window *newest_on(const struct shale_model *model, shale_id subspace) {
	const struct shale_window *newest = NULL;
	shale_for_each(struct shale_window, window, &model->windows) {
		if (lies_on(window, subspace) && !window->hidden &&
		    (newest == NULL || window->focused > newest->focused)) {
			newest = window;
		}
	}
	return newest;
}

bool shale_canvas_settle(struct shale_model *model) {
	bool settled = false;
	shale_for_each(struct shale_window, window, &model->windows) {
		const struct shale_subspace *subspace =
		    shale_subspace_find(model, window->subspace);
		if (subspace != NULL && subspace->layout == SHALE_LAYOUT_CANVAS &&
		    window->spot.width == 0 && shale_window_has_space(window)) {
			window->spot =
			    shale_canvas_find_spot(model, window, newest_on(model, subspace->id));
			settled = true;
		}
	}
	return settled;
}

/* A row over several monitors can have the cell on another one than that of its subspace. */
static struct shale_box view_of_cell(const struct shale_model *model,
				     const struct shale_subspace *subspace, shale_id cell) {
	const struct shale_span_place *span =
	    &model->now.subspaces[shale_id_row(subspace->id)].span;
	const struct shale_node_place *column =
	    &model->now.nodes[shale_id_row(shale_node_find_column(model, cell)->id)];
	if (span->unit == 0) {
		return view_now(model, subspace);
	}
	return (struct shale_box){column->box.x - column->along + span->from, column->box.y,
				  span->unit, span->view.height};
}

void shale_canvas_enter(struct shale_model *model, struct shale_subspace *subspace) {
	shale_for_each(struct shale_window, window, &model->windows) {
		if (lies_on(window, subspace->id)) { /* also a hidden one */
			return;
		}
	}
	/* The first time, so nothing moves. What has no box now, or a tiny one, is as a new one. */
	subspace->scroll.plane_x = subspace->scroll.plane_y = 0;
	shale_for_each(struct shale_window, window, &model->windows) {
		const struct shale_node_place *cell = &model->now.nodes[shale_id_row(window->node)];
		if (window->subspace != subspace->id || window->node == 0 || cell->cells == 0 ||
		    !shale_window_has_space(window)) {
			continue;
		}
		const struct shale_box view = view_of_cell(model, subspace, window->node);
		const struct shale_spot spot = {(double)(cell->content.x - view.x) / view.width,
						(double)(cell->content.y - view.y) / view.height,
						(double)cell->content.width / view.width,
						(double)cell->content.height / view.height};
		if (spot.width >= LEAST_SIZE && spot.height >= LEAST_SIZE) {
			window->spot = spot;
		}
	}
}

/* From the corner of the plane. Windows that touch share the edge. */
static struct shale_box box_on_plane(struct shale_spot spot, struct shale_box view) {
	int x = (int)lround(spot.x * view.width + TINY);
	int y = (int)lround(spot.y * view.height + TINY);
	int right = (int)lround((spot.x + spot.width) * view.width + TINY);
	int bottom = (int)lround((spot.y + spot.height) * view.height + TINY);
	return (struct shale_box){x, y, right > x ? right - x : 1, bottom > y ? bottom - y : 1};
}

/* Around all windows that show. False: there is none. */
static bool find_extent(const struct shale_model *model, shale_id subspace, struct shale_box view,
			struct shale_box *extent) {
	bool found = false;
	shale_for_each(struct shale_window, window, &model->windows) {
		if (!lies_on(window, subspace) || window->hidden) {
			continue;
		}
		const struct shale_box box = box_on_plane(window->spot, view);
		if (!found) {
			*extent = box;
			found = true;
			continue;
		}
		int right = extent->x + extent->width, bottom = extent->y + extent->height;
		right = box.x + box.width > right ? box.x + box.width : right;
		bottom = box.y + box.height > bottom ? box.y + box.height : bottom;
		extent->x = box.x < extent->x ? box.x : extent->x;
		extent->y = box.y < extent->y ? box.y : extent->y;
		extent->width = right - extent->x;
		extent->height = bottom - extent->y;
	}
	return found;
}

/* A strip of the plane that has windows stays in view, so nobody gets lost. */
static int keep_strip(int origin, int from, int size, int view, int view_size) {
	int strip = (int)(view_size * LEAST_SIZE);
	if (origin + from + size < view + strip) {
		return view + strip - from - size;
	}
	return origin + from > view + view_size - strip ? view + view_size - strip - from : origin;
}

/* Moves the corner of the plane until a part of it with windows is in view. */
static void keep_in_view(const struct shale_model *model, shale_id subspace, struct shale_box view,
			 struct shale_box *plane) {
	struct shale_box extent;
	if (find_extent(model, subspace, view, &extent)) {
		plane->x = keep_strip(plane->x, extent.x, extent.width, view.x, view.width);
		plane->y = keep_strip(plane->y, extent.y, extent.height, view.y, view.height);
	}
}

void shale_subspace_limit_view(const struct shale_model *model, shale_id id, int *right,
			       int *down) {
	const struct shale_subspace *subspace = shale_subspace_find(model, id);
	if (subspace == NULL || subspace->layout != SHALE_LAYOUT_CANVAS) {
		*right = *down = 0;
		return;
	}
	const struct shale_subspace_place *place = &model->now.subspaces[shale_id_row(id)];
	struct shale_box plane = {place->origin_x - *right, place->origin_y - *down, 0, 0};
	keep_in_view(model, id, view_now(model, subspace), &plane);
	*right = place->origin_x - plane.x;
	*down = place->origin_y - plane.y;
}

void shale_canvas_place(const struct shale_model *model, const struct shale_subspace *subspace,
			struct shale_subspace_place *place) {
	const struct shale_box view = shale_subspace_view(subspace, place->area);
	const struct shale_window *newest = shale_row_newest(model, subspace);
	struct shale_box plane = {view.x + (int)lround(subspace->scroll.plane_x * view.width),
				  view.y + (int)lround(subspace->scroll.plane_y * view.height), 0,
				  0};
	if (newest != NULL && newest->spot.width != 0 && !shale_scroll_rests(subspace, newest)) {
		shale_scroll_follow(&plane, box_on_plane(newest->spot, view), view, false);
	}
	keep_in_view(model, subspace->id, view, &plane);
	place->origin_x = plane.x;
	place->origin_y = plane.y;
}

struct shale_box shale_canvas_box(const struct shale_subspace *subspace,
				  const struct shale_subspace_place *place,
				  struct shale_spot spot) {
	struct shale_box box = box_on_plane(spot, shale_subspace_view(subspace, place->area));
	box.x += place->origin_x;
	box.y += place->origin_y;
	return box;
}

void shale_canvas_store(struct shale_model *model) {
	shale_for_each(struct shale_subspace, subspace, &model->subspaces) {
		if (subspace->layout == SHALE_LAYOUT_CANVAS) {
			const struct shale_spot part = shown_part(model, subspace);
			const struct shale_box view = view_now(model, subspace);
			struct shale_scroll *scroll = &subspace->scroll;
			if (!shale_scroll_is_rounded(scroll->plane_x, -part.x, view.width,
						     scroll->view_width) ||
			    !shale_scroll_is_rounded(scroll->plane_y, -part.y, view.height,
						     scroll->view_height)) {
				scroll->plane_x = -part.x;
				scroll->plane_y = -part.y;
				scroll->view_width = view.width;
				scroll->view_height = view.height;
			}
		}
	}
}

void shale_canvas_pass_rest(struct shale_model *model, const struct shale_window *window) {
	struct shale_subspace *subspace = shale_subspace_find(model, window->subspace);
	if (subspace == NULL || subspace->layout != SHALE_LAYOUT_CANVAS ||
	    !shale_window_has_space(window)) {
		return;
	}
	const struct shale_window *newest = shale_row_newest(model, subspace);
	if (shale_scroll_rests(subspace, newest) &&
	    model->now.windows[shale_id_row(window->id)].visible) {
		shale_scroll_set_rest(subspace, window);
	}
}

bool shale_canvas_find_extent(const struct shale_model *model,
			      const struct shale_subspace *subspace, struct shale_box *all,
			      struct shale_box *view) {
	const struct shale_subspace_place *place =
	    &model->now.subspaces[shale_id_row(subspace->id)];
	*view = view_now(model, subspace);
	if (!find_extent(model, subspace->id, *view, all)) {
		return false;
	}
	all->x += place->origin_x;
	all->y += place->origin_y;
	return true;
}

void shale_canvas_free_spot(struct shale_model *model, struct shale_window *window) {
	if (window->spot.width != 0 &&
	    find_blocker(model, window->subspace, window->id, window->spot) != NULL) {
		window->spot.width = 0;
	}
}

/* Along a direction the end of a spot is always the larger number. */
struct reach {
	double start, end;
};

static struct reach reach_of(struct shale_spot spot, enum shale_direction direction) {
	bool stacked = shale_direction_is_stacked(direction);
	double start = stacked ? spot.y : spot.x;
	double end = start + (stacked ? spot.height : spot.width);
	return shale_direction_is_first(direction) ? (struct reach){-end, -start}
						   : (struct reach){start, end};
}

static bool is_on_line(struct shale_spot a, struct shale_spot b, enum shale_direction direction) {
	return shale_direction_is_stacked(direction) ? sides_overlap(a.x, a.width, b.x, b.width)
						     : sides_overlap(a.y, a.height, b.y, b.height);
}

/* The nearest window at that side on the same line. */
static const struct shale_window *next_on_line(const struct shale_model *model,
					       const struct shale_window *window,
					       enum shale_direction direction) {
	const struct shale_window *next = NULL;
	double end = reach_of(window->spot, direction).end;
	shale_for_each(struct shale_window, other, &model->windows) {
		double start = reach_of(other->spot, direction).start;
		if (other != window && lies_on(other, window->subspace) &&
		    is_on_line(window->spot, other->spot, direction) && start + TINY > end &&
		    (next == NULL || start < reach_of(next->spot, direction).start)) {
			next = other;
		}
	}
	return next;
}

static bool is_too_far(struct shale_spot spot) {
	return fabs(spot.x) > FARTHEST || fabs(spot.y) > FARTHEST;
}

bool shale_canvas_move_toward(struct shale_model *model, struct shale_window *window,
			      enum shale_direction direction) {
	const struct shale_window *next = next_on_line(model, window, direction);
	struct shale_spot spot = put_past(window->spot, window->spot, direction);
	if (next != NULL) {
		enum shale_direction back = (enum shale_direction)((direction + 2) % 4);
		spot = put_past(window->spot, next->spot, back);
		if (shale_canvas_is_at(spot, window->spot)) {
			spot = find_free(model, window->subspace, window->id,
					 put_past(spot, next->spot, direction), direction);
		}
	}
	if (is_too_far(spot)) {
		return false;
	}
	window->spot = spot;
	shale_subspace_find(model, window->subspace)->scroll.rests = 0;
	shale_model_update(model);
	return true;
}

/* All at that side of the window, up to its new end, go on until it has room, and so do those
 * behind them. From the nearest one on, so each has its last place when the next one is looked at.
 */
static void push_others(struct shale_model *model, const struct shale_window *window,
			struct shale_spot was, enum shale_direction direction) {
	shale_id *order = shale_xcalloc(model->windows.count + 1, sizeof(*order));
	struct shale_spot *before = shale_xcalloc(model->windows.count + 1, sizeof(*before));
	uint32_t count = 0;
	order[count] = window->id;
	before[count++] = was;
	shale_for_each(struct shale_window, other, &model->windows) {
		if (other == window || !lies_on(other, window->subspace) ||
		    reach_of(other->spot, direction).start + TINY < reach_of(was, direction).end) {
			continue;
		}
		uint32_t at = count++;
		for (; at > 1 && reach_of(before[at - 1], direction).start >
				     reach_of(other->spot, direction).start;
		     at--) {
			order[at] = order[at - 1];
			before[at] = before[at - 1];
		}
		order[at] = other->id;
		before[at] = other->spot;
	}
	for (uint32_t i = 1; i < count; i++) {
		struct shale_window *other = shale_window_find(model, order[i]);
		for (uint32_t j = 0; j < i; j++) {
			const struct shale_spot nearer = shale_window_find(model, order[j])->spot;
			if (is_on_line(nearer, before[i], direction) &&
			    reach_of(before[j], direction).end <
				reach_of(before[i], direction).start + TINY &&
			    reach_of(nearer, direction).end >
				reach_of(other->spot, direction).start) {
				other->spot = put_past(other->spot, nearer, direction);
			}
		}
	}
	free(before);
	free(order);
}

/* The other side stays. */
static bool set_size(struct shale_model *model, struct shale_window *window,
		     enum shale_direction side, double wanted) {
	const struct shale_subspace *subspace = shale_subspace_find(model, window->subspace);
	bool stacked = shale_direction_is_stacked(side);
	const struct shale_spot was = window->spot;
	double before = stacked ? was.height : was.width;
	double least = fmin(least_share(model, subspace, stacked), before);
	double size = fmin(fmax(wanted, least), 1);
	if (fabs(size - before) < TINY) {
		return false;
	}
	*(stacked ? &window->spot.height : &window->spot.width) = size;
	if (side == SHALE_WEST) {
		window->spot.x += before - size;
	} else if (side == SHALE_NORTH) {
		window->spot.y += before - size;
	}
	push_others(model, window, was, side);
	return true;
}

bool shale_window_move_side(struct shale_model *model, shale_id id, enum shale_direction side,
			    int delta) {
	struct shale_window *window = shale_window_find(model, id);
	struct shale_subspace *subspace =
	    shale_subspace_find(model, window != NULL ? window->subspace : 0);
	if (subspace == NULL || subspace->layout != SHALE_LAYOUT_CANVAS ||
	    !shale_window_is_tiled(window)) {
		return false;
	}
	bool stacked = shale_direction_is_stacked(side);
	double size = stacked ? window->spot.height : window->spot.width;
	if (!set_size(model, window, side,
		      size +
			  (double)delta / shale_box_extent(view_now(model, subspace), stacked))) {
		return false;
	}
	/* The view stays, unless this pushed the window with the focus out of it. */
	const struct shale_window *newest = shale_row_newest(model, subspace);
	bool seen = newest != NULL && spots_overlap(newest->spot, shown_part(model, subspace));
	shale_scroll_set_rest(subspace, seen ? newest : NULL);
	shale_model_update(model);
	return true;
}

bool shale_canvas_set_width(struct shale_model *model, struct shale_window *window, double width) {
	if (!set_size(model, window, SHALE_EAST, width)) {
		return false;
	}
	shale_subspace_find(model, window->subspace)->scroll.rests = 0;
	shale_model_update(model);
	return true;
}

/* The free spot that is nearest to the box, at a side of another window. */
static struct shale_spot find_drop(const struct shale_model *model,
				   const struct shale_subspace *subspace,
				   const struct shale_window *window, struct shale_box box) {
	const struct shale_box view = view_now(model, subspace);
	const struct shale_spot part = shown_part(model, subspace);
	struct shale_spot spot = size_for(model, subspace, window);
	/* Around the same middle. */
	spot.x = part.x + (box.x + box.width / 2.0 - view.x) / view.width - spot.width / 2;
	spot.y = part.y + (box.y + box.height / 2.0 - view.y) / view.height - spot.height / 2;
	struct shale_spot best = spot;
	double nearest = INFINITY;
	shale_for_each(struct shale_window, other, &model->windows) {
		if (other == window || !lies_on(other, subspace->id)) {
			continue;
		}
		for (int i = 0; i < 8; i++) { /* at each side, with one edge of both on a line */
			enum shale_direction side = (enum shale_direction)(i / 2);
			struct shale_spot at = put_past(spot, other->spot, side);
			if (shale_direction_is_stacked(side)) {
				at.x = other->spot.x;
				at.x += i % 2 != 0 ? other->spot.width - at.width : 0;
			} else {
				at.y = other->spot.y;
				at.y += i % 2 != 0 ? other->spot.height - at.height : 0;
			}
			double off =
			    hypot((at.x - spot.x) * view.width, (at.y - spot.y) * view.height);
			if (off < nearest &&
			    find_blocker(model, subspace->id, window->id, at) == NULL) {
				best = at;
				nearest = off;
			}
		}
	}
	return best;
}

bool shale_window_find_drop(const struct shale_model *model, shale_id id, shale_id subspace_id,
			    struct shale_box box, struct shale_box *drop) {
	const struct shale_window *window = shale_window_find(model, id);
	const struct shale_subspace *subspace = shale_subspace_find(model, subspace_id);
	if (window == NULL || !shale_window_is_tiled(window) || subspace == NULL ||
	    subspace->layout != SHALE_LAYOUT_CANVAS || box.width <= 0 || box.height <= 0) {
		return false;
	}
	*drop = shale_canvas_box(subspace, &model->now.subspaces[shale_id_row(subspace_id)],
				 find_drop(model, subspace, window, box));
	return true;
}

bool shale_window_drop(struct shale_model *model, shale_id id, shale_id subspace_id,
		       struct shale_box box) {
	struct shale_window *window = shale_window_find(model, id);
	struct shale_box drop;
	if (!shale_window_find_drop(model, id, subspace_id, box, &drop)) {
		return false;
	}
	/* Before it goes there: then the view can follow it. */
	const struct shale_spot spot =
	    find_drop(model, shale_subspace_find(model, subspace_id), window, box);
	bool goes = window->subspace != subspace_id;
	if (is_too_far(spot) || (!goes && shale_canvas_is_at(spot, window->spot)) ||
	    (goes && !shale_window_move_to_subspace(model, id, subspace_id))) {
		return false;
	}
	window->spot = spot;
	shale_subspace_find(model, subspace_id)->scroll.rests = 0;
	shale_model_update(model);
	return true;
}

/* The one whose middle is nearest to that of the view. */
static struct shale_window *find_middle(const struct shale_model *model, shale_id subspace_id) {
	const struct shale_subspace *subspace = shale_subspace_find(model, subspace_id);
	const struct shale_box view = view_now(model, subspace);
	struct shale_window *best = NULL;
	double nearest = INFINITY;
	shale_for_each(struct shale_window, window, &model->windows) {
		const struct shale_window_place *place =
		    &model->now.windows[shale_id_row(window->id)];
		if (!lies_on(window, subspace_id) || !place->visible) {
			continue;
		}
		double off =
		    hypot(place->box.x + place->box.width / 2.0 - view.x - view.width / 2.0,
			  place->box.y + place->box.height / 2.0 - view.y - view.height / 2.0);
		if (off < nearest) {
			best = window;
			nearest = off;
		}
	}
	return best;
}

bool shale_subspace_move_view(struct shale_model *model, shale_id id, int right, int down) {
	struct shale_subspace *subspace = shale_subspace_find(model, id);
	const struct shale_subspace_place *place = &model->now.subspaces[shale_id_row(id)];
	if (subspace == NULL || subspace->layout != SHALE_LAYOUT_CANVAS || !place->visible ||
	    model->now.monitors[shale_id_row(place->monitor)].cover != 0) {
		return false;
	}
	const int was_x = place->origin_x, was_y = place->origin_y;
	bool had_focus = model->now.focus_subspace == id;
	if (had_focus) {
		shale_model_store_focus(model);
	}
	const struct shale_box view = view_now(model, subspace);
	const struct shale_window *newest = shale_row_newest(model, subspace);
	const struct shale_spot part = shown_part(model, subspace); /* the shares can be rounded */
	subspace->scroll.plane_x = -part.x - (double)right / view.width;
	subspace->scroll.plane_y = -part.y - (double)down / view.height;
	shale_scroll_set_rest(subspace, newest);
	const struct shale_window *focus = shale_window_find(model, model->focus);
	shale_model_update(model);
	place = &model->now.subspaces[shale_id_row(id)];
	if (place->origin_x == was_x && place->origin_y == was_y) {
		return false;
	}
	if (!had_focus || (focus != NULL && model->now.windows[shale_id_row(focus->id)].visible)) {
		return true;
	}
	struct shale_window *middle = find_middle(model, id);
	if (middle != NULL) {
		shale_window_take_focus(model, middle, true);
		return true;
	}
	/* What the user types would go to a window that they do not see. */
	model->focus = 0;
	model->focus_subspace = id;
	model->focus_empty = true;
	shale_model_update(model);
	return true;
}
