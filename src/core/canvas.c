// SPDX-License-Identifier: BSD-2-Clause
/* The layout "canvas": the windows lie on a plane without an end, and the subspace shows a part of
 * it. Each one keeps its spot until the user moves it, and no two overlap. The tree stays beside
 * it for the other layouts, and nothing here reads its order. The subspaces of a span have one
 * plane, which goes on from the view of one monitor to that of the next one. Boxes on it are along
 * the span: only shale_canvas_box and the places of the windows are where the monitors are. */
#include <math.h>
#include <stdlib.h>

#include "internal.h"
#include "base/log.h"

/* All in shares of the view. What is closer than TINY touches: a spot is a sum of others. */
static const double TINY = 1e-6;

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

static struct shale_box box_around(struct shale_box a, struct shale_box b) {
	int right = a.x + a.width, bottom = a.y + a.height;
	right = b.x + b.width > right ? b.x + b.width : right;
	bottom = b.y + b.height > bottom ? b.y + b.height : bottom;
	a.x = b.x < a.x ? b.x : a.x;
	a.y = b.y < a.y ? b.y : a.y;
	return (struct shale_box){a.x, a.y, right - a.x, bottom - a.y};
}

bool shale_window_has_spot(const struct shale_model *model, const struct shale_window *window) {
	return window->subspace != 0 && window->spot.width != 0 && shale_window_has_space(window) &&
	       shale_window_is_front(model, window);
}

static bool lies_on(const struct shale_model *model, const struct shale_arrangement *result,
		    const struct shale_window *window, shale_id lead) {
	return shale_window_has_spot(model, window) &&
	       result->subspaces[shale_id_row(window->subspace)].span.lead == lead;
}

static const struct shale_subspace_place *place_of(const struct shale_model *model,
						   shale_id subspace) {
	return &model->now.subspaces[shale_id_row(subspace)];
}

shale_id shale_subspace_find_lead(const struct shale_model *model, shale_id subspace) {
	return place_of(model, subspace)->span.lead;
}

bool shale_subspace_shares_plane(const struct shale_model *model, shale_id a, shale_id b) {
	const struct shale_subspace *one = shale_subspace_find(model, a);
	const struct shale_subspace *other = shale_subspace_find(model, b);
	return a == b || (one != NULL && other != NULL && one->plane.id != 0 &&
			  one->plane.id == other->plane.id);
}

bool shale_canvas_is_shared(const struct shale_model *model, shale_id a, shale_id b) {
	const struct shale_subspace *one = shale_subspace_find(model, a);
	const struct shale_subspace *other = shale_subspace_find(model, b);
	return one != NULL && other != NULL && one->layout == SHALE_LAYOUT_CANVAS &&
	       other->layout == SHALE_LAYOUT_CANVAS && shale_subspace_shares_plane(model, a, b);
}

/* It takes room on the plane of the subspace, also where that is in two parts now. */
static bool takes_room(const struct shale_model *model, shale_id subspace, shale_id except,
		       const struct shale_window *window) {
	return window->id != except && shale_window_has_spot(model, window) &&
	       (shale_subspace_find_lead(model, window->subspace) ==
		    shale_subspace_find_lead(model, subspace) ||
		shale_canvas_is_shared(model, window->subspace, subspace));
}

/* A window in the way, other than this one. */
static const struct shale_window *find_blocker(const struct shale_model *model, shale_id subspace,
					       shale_id except, struct shale_spot spot) {
	shale_for_each(struct shale_window, window, &model->windows) {
		if (spots_overlap(window->spot, spot) &&
		    takes_room(model, subspace, except, window)) {
			return window;
		}
	}
	return NULL;
}

/* What is not in the way of a window that moves: its own spot, unless its other tabs stay there. */
static shale_id left_free_by(const struct shale_model *model, const struct shale_window *window) {
	return shale_window_shares_cell(model, window) ? 0 : window->id;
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

struct shale_spot shale_canvas_find_free(const struct shale_model *model, shale_id subspace,
					 shale_id except, struct shale_spot spot,
					 enum shale_direction direction) {
	const struct shale_window *blocker;
	while ((blocker = find_blocker(model, subspace, except, spot)) != NULL) {
		spot = put_past(spot, blocker->spot, direction);
	}
	return spot;
}

/* What the size of a window is a share of: the view of the narrowest monitor. */
static struct shale_box unit_of(const struct shale_model *model,
				const struct shale_subspace *subspace) {
	const struct shale_span_place *span = &place_of(model, subspace->id)->span;
	return (struct shale_box){span->view.x, span->view.y, span->unit, span->view.height};
}

static struct shale_spot spot_of(const struct shale_model *model,
				 const struct shale_subspace *subspace, struct shale_box box) {
	const struct shale_subspace_place *place = place_of(model, subspace->id);
	const struct shale_box unit = unit_of(model, subspace);
	return (struct shale_spot){(double)(box.x - place->origin_x) / unit.width,
				   (double)(box.y - place->origin_y) / unit.height,
				   (double)box.width / unit.width,
				   (double)box.height / unit.height};
}

/* What the user sees of the plane. */
static struct shale_spot shown_part(const struct shale_model *model,
				    const struct shale_subspace *subspace) {
	return spot_of(model, subspace, place_of(model, subspace->id)->span.view);
}

/* The view of one monitor, along. */
static struct shale_box part_view(const struct shale_span *span,
				  const struct shale_span_part *part) {
	return (struct shale_box){span->parts[0].view.x + part->from, span->y, part->view.width,
				  span->height};
}

/* The least width or height of a window. */
static double least_share(const struct shale_model *model, const struct shale_subspace *subspace,
			  bool top_bottom) {
	const struct shale_box unit = unit_of(model, subspace);
	double least = (double)shale_subspace_min_size(subspace, unit, top_bottom) /
		       shale_box_extent(unit, top_bottom);
	return fmin(fmax(least, SHALE_CANVAS_LEAST_SIZE), 1);
}

static double new_size(const struct shale_model *model, const struct shale_subspace *subspace,
		       bool top_bottom) {
	const struct shale_subspace_settings *settings = &subspace->settings;
	double size = top_bottom ? settings->canvas_height : settings->canvas_width;
	size = size != 0 ? size : top_bottom ? 1 : 0.5;
	return fmin(fmax(size, least_share(model, subspace, top_bottom)), 1);
}

/* The size that it has there already, or that of a new window. */
static struct shale_spot size_for(const struct shale_model *model,
				  const struct shale_subspace *subspace,
				  const struct shale_window *window) {
	if (window->spot.width != 0 &&
	    shale_subspace_shares_plane(model, window->subspace, subspace->id)) {
		return window->spot;
	}
	return (struct shale_spot){0, 0, new_size(model, subspace, false),
				   new_size(model, subspace, true)};
}

/* Where a spot is for the user who stands at one monitor. */
enum shale_sight { SHALE_SIGHT_HERE, SHALE_SIGHT_ELSEWHERE, SHALE_SIGHT_NONE };

static enum shale_sight find_sight(const struct shale_model *model,
				   const struct shale_subspace *subspace,
				   const struct shale_span *span, struct shale_spot spot,
				   const struct shale_span_part *here) {
	enum shale_sight sight = SHALE_SIGHT_NONE;
	for (int i = 0; i < span->part_count; i++) {
		if (is_whole_in(spot, spot_of(model, subspace, part_view(span, &span->parts[i])))) {
			sight = &span->parts[i] == here ? SHALE_SIGHT_HERE : SHALE_SIGHT_ELSEWHERE;
		}
	}
	return sight;
}

struct shale_spot shale_canvas_find_spot(const struct shale_model *model,
					 const struct shale_window *window,
					 const struct shale_window *beside, shale_id monitor,
					 bool stays) {
	const struct shale_subspace *subspace = shale_subspace_find(model, window->subspace);
	struct shale_span span =
	    shale_span_find(model, &model->now, shale_subspace_find_lead(model, subspace->id));
	const struct shale_span_part *here = shale_span_find_part(&span, monitor);
	here = here != NULL ? here : &span.parts[0];
	const struct shale_spot view = spot_of(model, subspace, part_view(&span, here));
	struct shale_spot spot = size_for(model, subspace, window);
	bool found = false;
	if (beside == NULL || !spots_overlap(beside->spot, view)) {
		spot.x = view.x;
		spot.y = view.y;
		beside = NULL;
	} else {
		spot.x = beside->spot.x;
		spot.y = beside->spot.y;
	}
	static const enum shale_direction SIDES[] = {SHALE_EAST, SHALE_SOUTH, SHALE_WEST,
						     SHALE_NORTH};
	for (int wanted = SHALE_SIGHT_HERE; wanted <= SHALE_SIGHT_NONE && beside != NULL && !found;
	     wanted++) {
		for (size_t i = 0; i < sizeof(SIDES) / sizeof(SIDES[0]) && !found; i++) {
			const struct shale_spot at = put_past(spot, beside->spot, SIDES[i]);
			found = (int)find_sight(model, subspace, &span, at, here) == wanted &&
				!(stays && wanted == SHALE_SIGHT_ELSEWHERE) &&
				find_blocker(model, subspace->id, window->id, at) == NULL;
			spot = found ? at : spot;
		}
	}
	shale_span_finish(&span);
	return found ? spot
		     : shale_canvas_find_free(model, subspace->id, window->id, spot, SHALE_EAST);
}

struct shale_spot shale_canvas_find_spot_at(const struct shale_model *model,
					    const struct shale_window *window,
					    const struct shale_window *other,
					    enum shale_direction side) {
	const struct shale_subspace *subspace = shale_subspace_find(model, other->subspace);
	struct shale_spot spot = size_for(model, subspace, window);
	spot.x = other->spot.x;
	spot.y = other->spot.y;
	return shale_canvas_find_free(model, subspace->id, left_free_by(model, window),
				      put_past(spot, other->spot, side), side);
}

bool shale_canvas_is_at(struct shale_spot a, struct shale_spot b) {
	return fabs(a.x - b.x) < TINY && fabs(a.y - b.y) < TINY;
}

const struct shale_window *shale_canvas_newest_on(const struct shale_model *model,
						  const struct shale_window *except,
						  shale_id monitor) {
	const struct shale_window *newest = NULL;
	const bool joined = shale_subspace_is_joined(model, &model->now, except->subspace);
	const shale_id lead = shale_subspace_find_lead(model, except->subspace);
	shale_for_each(struct shale_window, window, &model->windows) {
		const struct shale_node_place *at = &model->now.nodes[shale_id_row(window->node)];
		if (window != except && lies_on(model, &model->now, window, lead) &&
		    !window->minimized && (!joined || (at->in_view && at->monitor == monitor)) &&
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
		    window->spot.width == 0 && shale_window_has_space(window) &&
		    shale_window_is_front(model, window)) {
			const shale_id monitor = place_of(model, subspace->id)->span.monitor;
			window->spot = shale_canvas_find_spot(
			    model, window, shale_canvas_newest_on(model, window, monitor), monitor,
			    false);
			settled = true;
		}
	}
	return settled;
}

/* A row over several monitors can have the cell on another one than that of its subspace. */
static struct shale_box view_of_cell(const struct shale_model *model,
				     const struct shale_subspace *subspace, shale_id cell) {
	const struct shale_span_place *span = &place_of(model, subspace->id)->span;
	const struct shale_node_place *column =
	    &model->now.nodes[shale_id_row(shale_node_find_column(model, cell)->id)];
	if (span->unit == 0) {
		return shale_subspace_view(subspace, place_of(model, subspace->id)->area);
	}
	return (struct shale_box){column->box.x - column->along + span->from, column->box.y,
				  span->unit, span->view.height};
}

void shale_canvas_enter(struct shale_model *model, struct shale_subspace *subspace) {
	shale_for_each(struct shale_window, window, &model->windows) {
		if (window->subspace == subspace->id &&
		    shale_window_has_spot(model, window)) { /* also a hidden one */
			return;
		}
	}
	/* The first time, so nothing moves. What has no box now, or a tiny one, is as a new one. */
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
		if (spot.width >= SHALE_CANVAS_LEAST_SIZE &&
		    spot.height >= SHALE_CANVAS_LEAST_SIZE) {
			window->spot = spot;
			subspace->plane =
			    (struct shale_plane){.width = view.width, .height = view.height};
		}
	}
}

/* From the corner of the plane. Windows that touch share the edge. */
static struct shale_box box_on_plane(struct shale_spot spot, struct shale_box unit) {
	int x = (int)lround(spot.x * unit.width + TINY);
	int y = (int)lround(spot.y * unit.height + TINY);
	int right = (int)lround((spot.x + spot.width) * unit.width + TINY);
	int bottom = (int)lround((spot.y + spot.height) * unit.height + TINY);
	return (struct shale_box){x, y, right > x ? right - x : 1, bottom > y ? bottom - y : 1};
}

/* Around all windows that show, from the corner of the plane. False: there is none. */
static bool find_extent(const struct shale_model *model, const struct shale_arrangement *result,
			shale_id lead, struct shale_box unit, struct shale_box *extent) {
	bool found = false;
	shale_for_each(struct shale_window, window, &model->windows) {
		if (!lies_on(model, result, window, lead) || window->minimized) {
			continue;
		}
		const struct shale_box box = box_on_plane(window->spot, unit);
		*extent = found ? box_around(*extent, box) : box;
		found = true;
	}
	return found;
}

/* A strip of the plane that has windows stays in view, so nobody gets lost. */
static int keep_strip(int origin, int from, int size, int strip, int view, int view_size) {
	if (origin + from + size < view + strip) {
		return view + strip - from - size;
	}
	return origin + from > view + view_size - strip ? view + view_size - strip - from : origin;
}

/* Moves the corner of the plane until a part of it with windows is in view. */
static void keep_in_view(struct shale_box extent, struct shale_box unit, struct shale_box view,
			 struct shale_box *plane) {
	plane->x = keep_strip(plane->x, extent.x, extent.width,
			      (int)(unit.width * SHALE_CANVAS_LEAST_SIZE), view.x, view.width);
	plane->y = keep_strip(plane->y, extent.y, extent.height,
			      (int)(unit.height * SHALE_CANVAS_LEAST_SIZE), view.y, view.height);
}

void shale_subspace_limit_view(const struct shale_model *model, shale_id id, int *right,
			       int *down) {
	const struct shale_subspace *subspace = shale_subspace_find(model, id);
	if (subspace == NULL || subspace->layout != SHALE_LAYOUT_CANVAS) {
		*right = *down = 0;
		return;
	}
	const struct shale_subspace_place *place = place_of(model, id);
	const struct shale_box unit = unit_of(model, subspace);
	struct shale_box plane = {place->origin_x - *right, place->origin_y - *down, 0, 0}, extent;
	if (find_extent(model, &model->now, place->span.lead, unit, &extent)) {
		keep_in_view(extent, unit, place->span.view, &plane);
	}
	*right = place->origin_x - plane.x;
	*down = place->origin_y - plane.y;
}

/* Where the plane begins, along, as the monitors that showed it know it. The one with the newest
 * window counts first. `stays`: a monitor came or went, so nothing moves on the other ones. */
struct kept_plane {
	int x, y;
	bool stays;
};

static struct kept_plane find_kept(const struct shale_model *model, const struct shale_span *span,
				   const struct shale_arrangement *result) {
	struct kept_plane best = {span->parts[0].view.x, span->y, false};
	enum shale_kept kept = SHALE_KEPT_OLD;
	bool found = false, other_parts = false;
	for (int i = 0; i < span->member_count; i++) {
		const struct shale_plane *plane =
		    &shale_subspace_find(model, span->members[i])->plane;
		const struct shale_span_part *part = shale_span_find_part(
		    span, result->subspaces[shale_id_row(span->members[i])].span.monitor);
		other_parts |= plane->monitor != (part != NULL ? part->monitor : 0);
		const enum shale_kept holds =
		    part != NULL && part->monitor == plane->monitor ? plane->kept : SHALE_KEPT_OLD;
		if (part != NULL && (!found || holds > kept)) {
			best.x =
			    span->parts[0].view.x + part->from + (int)lround(plane->x * span->unit);
			best.y = span->y + (int)lround(plane->y * span->height);
			kept = holds;
			found = true;
		}
	}
	best.stays = span->member_count > 1 && other_parts && kept > SHALE_KEPT_OLD;
	return best;
}

/* The window is whole in view on one monitor: the one for which the plane moves least. */
static void follow_window(const struct shale_span *span, struct shale_box box,
			  struct shale_box *plane) {
	const struct shale_box from = *plane;
	for (int i = 0; i < span->part_count; i++) {
		struct shale_box moved = from;
		shale_pan_follow(&moved, box, part_view(span, &span->parts[i]), false);
		if (i == 0 || abs(moved.x - from.x) < abs(plane->x - from.x)) {
			*plane = moved;
		}
	}
}

static struct shale_box find_plane(const struct shale_model *model, const struct shale_span *span,
				   const struct shale_arrangement *result) {
	const shale_id lead = result->subspaces[shale_id_row(span->members[0])].span.lead;
	const struct shale_box view = {span->parts[0].view.x, span->y, span->width, span->height};
	const struct shale_box unit = {view.x, view.y, span->unit, span->height};
	const struct shale_window *newest = shale_span_newest(model, result, lead);
	const struct kept_plane kept = find_kept(model, span, result);
	struct shale_box plane = {kept.x, kept.y, 0, 0}, extent;
	if (!find_extent(model, result, lead, unit, &extent)) {
		return plane;
	}
	bool rests = kept.stays;
	for (int i = 0; i < span->member_count; i++) {
		rests |= shale_pan_rests(shale_subspace_find(model, span->members[i]), newest);
	}
	if (rests && span->member_count > 1) {
		const struct shale_box all = {plane.x + extent.x, plane.y + extent.y, extent.width,
					      extent.height};
		if (shale_box_overlaps(all, view)) {
			return plane;
		}
		rests = false; /* all of them were on the monitor that went */
	}
	if (newest != NULL && newest->spot.width != 0 && !rests) {
		follow_window(span, box_on_plane(newest->spot, unit), &plane);
	}
	keep_in_view(extent, unit, view, &plane);
	return plane;
}

void shale_canvas_place(const struct shale_model *model, const struct shale_span *span,
			struct shale_arrangement *result) {
	const struct shale_box view = {span->parts[0].view.x, span->y, span->width, span->height};
	const struct shale_box unit = {view.x, view.y, span->unit, span->height};
	const struct shale_box plane = find_plane(model, span, result);
	for (int i = 0; i < span->member_count; i++) {
		struct shale_subspace_place *place =
		    &result->subspaces[shale_id_row(span->members[i])];
		const struct shale_span_part *part =
		    shale_span_find_part(span, place->span.monitor);
		place->origin_x = plane.x;
		place->origin_y = plane.y;
		place->span.visible = span->visible;
		place->span.unit = span->unit;
		place->span.view = view;
		place->span.from = part != NULL ? part->from : 0;
	}
	const shale_id lead = result->subspaces[shale_id_row(span->members[0])].span.lead;
	shale_for_each(struct shale_window, window, &model->windows) {
		if (window->node == 0 || !lies_on(model, result, window, lead)) {
			continue;
		}
		struct shale_node_place *place = &result->nodes[shale_id_row(window->node)];
		struct shale_box box = box_on_plane(window->spot, unit);
		box.x += plane.x;
		box.y += plane.y;
		place->along = box.x - view.x;
		place->in_view = shale_box_overlaps(box, view);
		const struct shale_span_part *part =
		    shale_span_part_at(span, place->along, box.width);
		place->monitor = part->monitor;
		box.x = part->view.x + place->along - part->from;
		place->content = box;
	}
}

struct shale_box shale_canvas_box(const struct shale_model *model, shale_id subspace,
				  struct shale_spot spot) {
	const struct shale_subspace_place *place = place_of(model, subspace);
	struct shale_span span = shale_span_find(model, &model->now, place->span.lead);
	struct shale_box box =
	    box_on_plane(spot, unit_of(model, shale_subspace_find(model, subspace)));
	const int along = box.x + place->origin_x - place->span.view.x;
	const struct shale_span_part *part = shale_span_part_at(&span, along, box.width);
	box.x = part->view.x + along - part->from;
	box.y += place->origin_y;
	shale_span_finish(&span);
	return box;
}

/* Each monitor that shows the plane keeps where it is there. The others keep what they showed. */
static void store_plane(struct shale_model *model, const struct shale_span *span) {
	const struct shale_arrangement *now = &model->now;
	const shale_id lead = shale_subspace_find_lead(model, span->members[0]);
	const struct shale_window *newest = shale_span_newest(model, now, lead);
	const struct shale_node_place *front =
	    newest != NULL ? &now->nodes[shale_id_row(newest->node)] : NULL;
	if (newest != NULL && find_kept(model, span, now).stays) {
		shale_span_set_rest(model, span->members[0], newest);
	}
	for (int i = 0; i < span->member_count; i++) {
		struct shale_plane *plane = &shale_subspace_find(model, span->members[i])->plane;
		const struct shale_subspace_place *place = place_of(model, span->members[i]);
		const struct shale_span_part *part =
		    shale_span_find_part(span, place->span.monitor);
		plane->monitor = part != NULL ? part->monitor : 0;
		plane->kept = SHALE_KEPT_OLD;
		if (part == NULL) {
			continue;
		}
		plane->kept = front != NULL && front->in_view && front->monitor == part->monitor
				  ? SHALE_KEPT_NEWEST
				  : SHALE_KEPT_SHOWN;
		const int from_x = place->origin_x - span->parts[0].view.x - part->from;
		const int from_y = place->origin_y - span->y;
		const double x = (double)from_x / span->unit, y = (double)from_y / span->height;
		/* All that show it must give the same place. */
		const bool same =
		    span->member_count == 1 || (lround(plane->x * span->unit) == from_x &&
						lround(plane->y * span->height) == from_y);
		if (!same || !shale_pan_is_rounded(plane->x, x, span->unit, plane->width)) {
			plane->x = x;
			plane->width = span->unit;
		}
		if (!same || !shale_pan_is_rounded(plane->y, y, span->height, plane->height)) {
			plane->y = y;
			plane->height = span->height;
		}
	}
}

void shale_canvas_store(struct shale_model *model) {
	shale_for_each(struct shale_subspace, subspace, &model->subspaces) {
		if (subspace->layout == SHALE_LAYOUT_CANVAS &&
		    shale_subspace_find_lead(model, subspace->id) == subspace->id) {
			struct shale_span span = shale_span_find(model, &model->now, subspace->id);
			store_plane(model, &span);
			shale_span_finish(&span);
		}
	}
}

bool shale_canvas_find_extent(const struct shale_model *model,
			      const struct shale_subspace *subspace, struct shale_box *all,
			      struct shale_box *view) {
	const struct shale_subspace_place *place = place_of(model, subspace->id);
	*view = place->span.view;
	if (!find_extent(model, &model->now, place->span.lead, unit_of(model, subspace), all)) {
		return false;
	}
	all->x += place->origin_x;
	all->y += place->origin_y;
	return true;
}

bool shale_canvas_find_part(const struct shale_model *model, const struct shale_subspace *subspace,
			    shale_id monitor, struct shale_box *all, struct shale_box *view) {
	const shale_id lead = shale_subspace_find_lead(model, subspace->id);
	struct shale_span span = shale_span_find(model, &model->now, lead);
	const struct shale_span_part *part = shale_span_find_part(&span, monitor);
	const bool shown = part != NULL;
	*all = (struct shale_box){0};
	*view = shown ? (struct shale_box){part->view.x, span.y, part->view.width, span.height}
		      : (struct shale_box){0};
	shale_span_finish(&span);
	shale_for_each(struct shale_window, window, &model->windows) {
		const struct shale_node_place *at = &model->now.nodes[shale_id_row(window->node)];
		if (shown && lies_on(model, &model->now, window, lead) && !window->minimized &&
		    at->monitor == monitor) {
			*all = all->width != 0 ? box_around(*all, at->content) : at->content;
		}
	}
	return all->width > 0;
}

void shale_canvas_free_spot(struct shale_model *model, struct shale_window *window) {
	if (window->spot.width != 0 && !shale_window_shares_cell(model, window) &&
	    find_blocker(model, window->subspace, window->id, window->spot) != NULL) {
		window->spot.width = 0;
	}
}

/* Along a direction the end of a spot is always the larger number. */
struct reach {
	double start, end;
};

static struct reach reach_of(struct shale_spot spot, enum shale_direction direction) {
	bool top_bottom = shale_direction_is_top_bottom(direction);
	double start = top_bottom ? spot.y : spot.x;
	double end = start + (top_bottom ? spot.height : spot.width);
	return shale_direction_is_first(direction) ? (struct reach){-end, -start}
						   : (struct reach){start, end};
}

static bool is_on_line(struct shale_spot a, struct shale_spot b, enum shale_direction direction) {
	return shale_direction_is_top_bottom(direction)
		   ? sides_overlap(a.x, a.width, b.x, b.width)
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
		if (other != window &&
		    lies_on(model, &model->now, other,
			    shale_subspace_find_lead(model, window->subspace)) &&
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
			spot = shale_canvas_find_free(model, window->subspace, window->id,
						      put_past(spot, next->spot, direction),
						      direction);
		}
	}
	if (is_too_far(spot)) {
		return false;
	}
	window->spot = spot;
	shale_span_set_rest(model, window->subspace, NULL);
	shale_model_update(model);
	shale_window_follow_monitor(model, window);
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
		if (other == window ||
		    !lies_on(model, &model->now, other,
			     shale_subspace_find_lead(model, window->subspace)) ||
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
	bool top_bottom = shale_direction_is_top_bottom(side);
	const struct shale_spot was = window->spot;
	double before = top_bottom ? was.height : was.width;
	double least = fmin(least_share(model, subspace, top_bottom), before);
	double size = fmin(fmax(wanted, least), 1);
	if (fabs(size - before) < TINY) {
		return false;
	}
	*(top_bottom ? &window->spot.height : &window->spot.width) = size;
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
	const struct shale_node *cell = shale_node_find(model, shale_node_ref_node(model, id));
	struct shale_window *window = shale_window_find(model, cell != NULL ? cell->window : 0);
	struct shale_subspace *subspace =
	    shale_subspace_find(model, window != NULL ? window->subspace : 0);
	if (subspace == NULL || subspace->layout != SHALE_LAYOUT_CANVAS ||
	    !shale_window_is_tiled(window)) {
		return false;
	}
	bool top_bottom = shale_direction_is_top_bottom(side);
	double size = top_bottom ? window->spot.height : window->spot.width;
	if (!set_size(model, window, side,
		      size +
			  (double)delta / shale_box_extent(unit_of(model, subspace), top_bottom))) {
		return false;
	}
	/* The view stays, unless this pushed the window with the focus out of it. */
	const struct shale_window *newest =
	    shale_span_newest(model, &model->now, shale_subspace_find_lead(model, subspace->id));
	bool seen = newest != NULL && spots_overlap(newest->spot, shown_part(model, subspace));
	shale_span_set_rest(model, subspace->id, seen ? newest : NULL);
	shale_model_update(model);
	return true;
}

bool shale_canvas_set_width(struct shale_model *model, struct shale_window *window, double width) {
	if (set_size(model, window, SHALE_EAST, width)) {
		shale_span_set_rest(model, window->subspace, NULL);
		shale_model_update(model);
	}
	return true; /* also when it has that width, as a column */
}

static bool is_on_monitor(const struct shale_model *model, const struct shale_subspace *subspace,
			  const struct shale_span *span, struct shale_spot spot, shale_id monitor) {
	const struct shale_subspace_place *place = place_of(model, subspace->id);
	const struct shale_box box = box_on_plane(spot, unit_of(model, subspace));
	const int along = box.x + place->origin_x - place->span.view.x;
	return shale_span_part_at(span, along, box.width)->monitor == monitor;
}

/* A window that looks for a place on the plane. */
struct search {
	const struct shale_model *model;
	const struct shale_subspace *subspace;
	const struct shale_window *window;
	const struct shale_span *span;
	struct shale_box unit;
	shale_id free;	  /* what is not in the way */
	shale_id monitor; /* it stays on this one, or 0 */
};

static struct search search_for(const struct shale_model *model,
				const struct shale_subspace *subspace,
				const struct shale_window *window, const struct shale_span *span) {
	return (struct search){.model = model,
			       .subspace = subspace,
			       .window = window,
			       .span = span,
			       .unit = unit_of(model, subspace),
			       .free = window->id};
}

static bool is_free(const struct search *search, struct shale_spot spot) {
	return (search->monitor == 0 || is_on_monitor(search->model, search->subspace, search->span,
						      spot, search->monitor)) &&
	       find_blocker(search->model, search->subspace->id, search->free, spot) == NULL;
}

/* In pixels. */
static double pixels_between(const struct search *search, struct shale_spot a,
			     struct shale_spot b) {
	return hypot((a.x - b.x) * search->unit.width, (a.y - b.y) * search->unit.height);
}

static bool is_other(const struct search *search, const struct shale_window *other) {
	return !(other == search->window && search->free == other->id) &&
	       lies_on(search->model, &search->model->now, other,
		       shale_subspace_find_lead(search->model, search->subspace->id));
}

/* The free place that is nearest to the spot. On each axis it is as asked, or touches another
 * window. False: there is none. */
static bool find_nearest(const struct search *search, struct shale_spot *spot) {
	if (is_free(search, *spot)) {
		return true;
	}
	const struct shale_spot asked = *spot;
	double *xs = shale_xcalloc((size_t)search->model->windows.count * 2 + 1, sizeof(*xs));
	double *ys = shale_xcalloc((size_t)search->model->windows.count * 2 + 1, sizeof(*ys));
	size_t count = 0;
	xs[count] = asked.x;
	ys[count++] = asked.y;
	shale_for_each(struct shale_window, other, &search->model->windows) {
		if (takes_room(search->model, search->subspace->id, search->free, other)) {
			/* Of two that are as near, the one at the right or below. */
			xs[count] = other->spot.x + other->spot.width;
			ys[count++] = other->spot.y + other->spot.height;
			xs[count] = other->spot.x - asked.width;
			ys[count++] = other->spot.y - asked.height;
		}
	}
	double nearest = INFINITY;
	for (size_t i = 0; i < count * count; i++) {
		const struct shale_spot at = {xs[i / count], ys[i % count], asked.width,
					      asked.height};
		const double off = pixels_between(search, at, asked);
		if (off < nearest && is_free(search, at)) {
			*spot = at;
			nearest = off;
		}
	}
	free(xs);
	free(ys);
	return nearest < INFINITY;
}

/* How far the spot is from a line with an edge of a window beside it or of the view, on one axis.
 * 0: none is near. */
static double find_line(const struct search *search, struct shale_spot spot, struct shale_spot view,
			bool top_bottom) {
	const enum shale_direction direction = top_bottom ? SHALE_SOUTH : SHALE_EAST;
	const double near_x = (double)SHALE_SNAP_DISTANCE / search->unit.width;
	const double near_y = (double)SHALE_SNAP_DISTANCE / search->unit.height;
	const struct shale_spot around = {spot.x - near_x, spot.y - near_y, spot.width + 2 * near_x,
					  spot.height + 2 * near_y};
	const struct reach own = reach_of(spot, direction), shown = reach_of(view, direction);
	double best = shown.start - own.start;
	best = fabs(shown.end - own.end) < fabs(best) ? shown.end - own.end : best;
	shale_for_each(struct shale_window, other, &search->model->windows) {
		if (!is_other(search, other) || !is_on_line(around, other->spot, direction)) {
			continue;
		}
		const struct reach edges = reach_of(other->spot, direction);
		const double ways[] = {edges.end - own.start, edges.start - own.end,
				       edges.start - own.start, edges.end - own.end};
		for (size_t i = 0; i < sizeof(ways) / sizeof(ways[0]); i++) {
			best = fabs(ways[i]) < fabs(best) ? ways[i] : best;
		}
	}
	return fabs(best) <= (top_bottom ? near_y : near_x) + TINY ? best : 0;
}

/* A free spot goes to the lines that are near, on each axis for itself. */
static struct shale_spot snap_to_lines(const struct search *search, struct shale_spot spot,
				       struct shale_spot view) {
	const double right = find_line(search, spot, view, false);
	const double down = find_line(search, spot, view, true);
	for (int i = 0; i < 3; i++) {
		struct shale_spot at = spot;
		at.x += i != 1 ? right : 0;
		at.y += i != 2 ? down : 0;
		if (is_free(search, at)) {
			return at;
		}
	}
	return spot;
}

/* The free spot at a side of another window that is nearest, with one edge of both on a line. */
static bool find_side(const struct search *search, struct shale_spot *spot) {
	const struct shale_spot asked = *spot;
	double nearest = INFINITY;
	shale_for_each(struct shale_window, other, &search->model->windows) {
		for (int i = 0; i < 8 && is_other(search, other); i++) {
			enum shale_direction side = (enum shale_direction)(i / 2);
			struct shale_spot at = put_past(asked, other->spot, side);
			if (shale_direction_is_top_bottom(side)) {
				at.x = other->spot.x;
				at.x += i % 2 != 0 ? other->spot.width - at.width : 0;
			} else {
				at.y = other->spot.y;
				at.y += i % 2 != 0 ? other->spot.height - at.height : 0;
			}
			const double off = pixels_between(search, at, asked);
			if (off < nearest && is_free(search, at)) {
				*spot = at;
				nearest = off;
			}
		}
	}
	return nearest < INFINITY;
}

/* A box on the monitor of the subspace, as one on the plane. */
static struct shale_box along_plane(const struct shale_model *model,
				    const struct shale_subspace *subspace, struct shale_box box) {
	const struct shale_subspace_place *place = place_of(model, subspace->id);
	box.x +=
	    place->span.view.x + place->span.from - shale_subspace_view(subspace, place->area).x;
	return box;
}

/* Where a window goes that is let go with this box. The box is on the monitor of the subspace, and
 * the window stays there. */
static struct shale_spot find_drop(const struct shale_model *model,
				   const struct shale_subspace *subspace,
				   const struct shale_window *window, struct shale_box box) {
	const struct shale_subspace_place *place = place_of(model, subspace->id);
	const struct shale_spot asked = spot_of(model, subspace, along_plane(model, subspace, box));
	struct shale_spot spot = size_for(model, subspace, window);
	/* Around the same middle. */
	spot.x = asked.x + asked.width / 2 - spot.width / 2;
	spot.y = asked.y + asked.height / 2 - spot.height / 2;
	struct shale_span span = shale_span_find(model, &model->now, place->span.lead);
	const struct shale_span_part *here = shale_span_find_part(&span, place->span.monitor);
	const bool joined = here != NULL && span.part_count > 1;
	struct search search = search_for(model, subspace, window, &span);
	search.free = left_free_by(model, window);
	search.monitor = joined ? here->monitor : 0;
	const struct shale_spot view =
	    spot_of(model, subspace, part_view(&span, here != NULL ? here : &span.parts[0]));
	const bool free_placement = subspace->settings.free_placement;
	const bool found =
	    free_placement ? find_nearest(&search, &spot) : find_side(&search, &spot);
	if (found && free_placement) {
		spot = snap_to_lines(&search, spot, view);
	} else if (!found && joined) { /* the corner, as on an empty canvas */
		spot.x = view.x;
		spot.y = view.y;
		spot = shale_canvas_find_free(model, subspace->id, search.free, spot, SHALE_EAST);
	}
	shale_span_finish(&span);
	return spot;
}

bool shale_window_find_drop(const struct shale_model *model, shale_id id, shale_id subspace_id,
			    struct shale_box box, struct shale_box *drop) {
	const struct shale_window *window = shale_window_find(model, id);
	const struct shale_subspace *subspace = shale_subspace_find(model, subspace_id);
	if (window == NULL || !shale_window_is_tiled(window) || subspace == NULL ||
	    subspace->layout != SHALE_LAYOUT_CANVAS || box.width <= 0 || box.height <= 0) {
		return false;
	}
	*drop = shale_canvas_box(model, subspace_id, find_drop(model, subspace, window, box));
	return true;
}

bool shale_window_drop(struct shale_model *model, shale_id id, shale_id subspace_id,
		       struct shale_box box) {
	struct shale_window *window = shale_window_find(model, id);
	struct shale_box drop;
	if (!shale_window_find_drop(model, id, subspace_id, box, &drop)) {
		return false;
	}
	shale_model_store_focus(model); /* it can join two canvases, and that moves the others */
	/* Before it goes there: then the view can follow it. */
	const struct shale_spot spot =
	    find_drop(model, shale_subspace_find(model, subspace_id), window, box);
	bool goes = shale_subspace_find_lead(model, window->subspace) !=
		    shale_subspace_find_lead(model, subspace_id);
	const bool leaves = !goes && shale_window_shares_cell(model, window);
	if (is_too_far(spot) || (!goes && !leaves && shale_canvas_is_at(spot, window->spot)) ||
	    (leaves && !shale_window_move_next_to(model, id, window->node)) ||
	    (goes && !shale_window_move_to_subspace(model, id, subspace_id))) {
		return false;
	}
	window->spot = spot;
	shale_span_set_rest(
	    model, subspace_id,
	    shale_subspace_find(model, subspace_id)->settings.free_placement ? window : NULL);
	shale_model_update(model);
	shale_window_follow_monitor(model, window);
	return true;
}

/* The window that stands for the cell, when it has a spot on a canvas. */
static struct shale_window *find_on_canvas(struct shale_model *model, shale_id id) {
	const struct shale_node *cell = shale_node_find(model, shale_node_ref_node(model, id));
	struct shale_window *window = shale_window_find(model, cell != NULL ? cell->window : 0);
	const struct shale_subspace *subspace =
	    shale_subspace_find(model, window != NULL ? window->subspace : 0);
	return subspace != NULL && subspace->layout == SHALE_LAYOUT_CANVAS &&
		       shale_window_is_tiled(window) && shale_window_has_spot(model, window)
		   ? window
		   : NULL;
}

static enum shale_put put_near(struct shale_model *model, struct shale_window *window,
			       struct shale_spot spot) {
	const struct shale_subspace *subspace = shale_subspace_find(model, window->subspace);
	const struct shale_spot was = window->spot;
	const struct search search = search_for(model, subspace, window, NULL);
	const bool found = find_nearest(&search, &spot);
	if (is_too_far(spot)) {
		return SHALE_PUT_TOO_FAR;
	}
	if (!found || (shale_canvas_is_at(spot, was) && fabs(spot.width - was.width) < TINY &&
		       fabs(spot.height - was.height) < TINY)) {
		return SHALE_PUT_STAYS;
	}
	window->spot = spot;
	shale_span_set_rest(model, window->subspace, NULL);
	shale_model_update(model);
	shale_window_follow_monitor(model, window);
	return SHALE_PUT_MOVED;
}

enum shale_put shale_window_shift(struct shale_model *model, shale_id id, int right, int down) {
	struct shale_window *window = find_on_canvas(model, id);
	if (window == NULL) {
		return SHALE_PUT_STAYS;
	}
	const struct shale_box unit = unit_of(model, shale_subspace_find(model, window->subspace));
	struct shale_spot spot = window->spot;
	spot.x += (double)right / unit.width;
	spot.y += (double)down / unit.height;
	return put_near(model, window, spot);
}

enum shale_put shale_window_place(struct shale_model *model, shale_id id, struct shale_box box) {
	struct shale_window *window = find_on_canvas(model, id);
	if (window == NULL || box.width <= 0 || box.height <= 0) {
		return SHALE_PUT_STAYS;
	}
	const struct shale_subspace *subspace = shale_subspace_find(model, window->subspace);
	struct shale_spot spot = spot_of(model, subspace, along_plane(model, subspace, box));
	spot.width = fmin(fmax(spot.width, least_share(model, subspace, false)), 1);
	spot.height = fmin(fmax(spot.height, least_share(model, subspace, true)), 1);
	return put_near(model, window, spot);
}

/* The one on the monitor whose middle is nearest to that of its view. */
static struct shale_window *find_middle(const struct shale_model *model, shale_id subspace,
					shale_id monitor) {
	struct shale_box all, view;
	struct shale_window *best = NULL;
	double nearest = INFINITY;
	shale_canvas_find_part(model, shale_subspace_find(model, subspace), monitor, &all, &view);
	shale_for_each(struct shale_window, window, &model->windows) {
		const struct shale_window_place *place =
		    &model->now.windows[shale_id_row(window->id)];
		if (!lies_on(model, &model->now, window,
			     shale_subspace_find_lead(model, subspace)) ||
		    !place->visible || place->monitor != monitor) {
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

void shale_canvas_move_plane(struct shale_model *model, shale_id id, int right, int down) {
	const shale_id lead = shale_subspace_find_lead(model, id);
	shale_for_each(struct shale_subspace, subspace, &model->subspaces) {
		const struct shale_subspace_place *place = place_of(model, subspace->id);
		const struct shale_span_place *span = &place->span;
		if (span->lead == lead && place->visible) {
			subspace->plane.x =
			    (double)(place->origin_x - right - span->view.x - span->from) /
			    span->unit;
			subspace->plane.y =
			    (double)(place->origin_y - down - span->view.y) / span->view.height;
		}
	}
}

bool shale_subspace_move_view(struct shale_model *model, shale_id id, int right, int down) {
	const struct shale_subspace *subspace = shale_subspace_find(model, id);
	const struct shale_monitor_place *shown =
	    &model->now.monitors[shale_id_row(place_of(model, id)->monitor)];
	if (subspace == NULL || subspace->layout != SHALE_LAYOUT_CANVAS ||
	    !place_of(model, id)->visible || !place_of(model, id)->span.visible ||
	    shown->cover != 0 || shown->filled) {
		return false;
	}
	const struct shale_subspace_place was = *place_of(model, id);
	bool had_focus =
	    shale_subspace_find_lead(model, model->now.focus_subspace) == was.span.lead;
	const shale_id monitor = model->now.focus_monitor;
	if (had_focus) {
		shale_model_store_focus(model);
	}
	shale_subspace_limit_view(model, id, &right, &down);
	shale_canvas_move_plane(model, id, right, down);
	shale_span_set_rest(model, id, shale_span_newest(model, &model->now, was.span.lead));
	const struct shale_window *focus = shale_window_find(model, model->focus);
	shale_model_update(model);
	if (place_of(model, id)->origin_x == was.origin_x &&
	    place_of(model, id)->origin_y == was.origin_y) {
		return false;
	}
	if (!had_focus || (focus != NULL && model->now.windows[shale_id_row(focus->id)].visible)) {
		return true;
	}
	struct shale_window *middle = find_middle(model, id, monitor);
	if (middle != NULL) {
		shale_window_take_focus(model, middle, true, false);
		return true;
	}
	/* What the user types would go to a window that they do not see, or on another monitor. */
	model->focus = 0;
	model->focus_empty = true;
	shale_model_update(model);
	return true;
}
