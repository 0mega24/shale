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

static struct shale_box box_around(struct shale_box a, struct shale_box b) {
	int right = a.x + a.width, bottom = a.y + a.height;
	right = b.x + b.width > right ? b.x + b.width : right;
	bottom = b.y + b.height > bottom ? b.y + b.height : bottom;
	a.x = b.x < a.x ? b.x : a.x;
	a.y = b.y < a.y ? b.y : a.y;
	return (struct shale_box){a.x, a.y, right - a.x, bottom - a.y};
}

/* It has its spot also while it is hidden or fullscreen. One that floats left it free. */
static bool has_spot(const struct shale_window *window) {
	return window->subspace != 0 && window->spot.width != 0 && shale_window_has_space(window);
}

static bool lies_on(const struct shale_arrangement *result, const struct shale_window *window,
		    shale_id lead) {
	return has_spot(window) &&
	       result->subspaces[shale_id_row(window->subspace)].span.lead == lead;
}

static const struct shale_subspace_place *place_of(const struct shale_model *model,
						   shale_id subspace) {
	return &model->now.subspaces[shale_id_row(subspace)];
}

static shale_id lead_of(const struct shale_model *model, shale_id subspace) {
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

/* A window in the way, other than this one. */
static const struct shale_window *find_blocker(const struct shale_model *model, shale_id subspace,
					       shale_id except, struct shale_spot spot) {
	shale_for_each(struct shale_window, window, &model->windows) {
		if (window->id != except && has_spot(window) && spots_overlap(window->spot, spot) &&
		    (lead_of(model, window->subspace) == lead_of(model, subspace) ||
		     shale_canvas_is_shared(model, window->subspace, subspace))) {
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
	return fmin(fmax(least, LEAST_SIZE), 1);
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
	struct shale_span span = shale_span_find(model, &model->now, lead_of(model, subspace->id));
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
	return found ? spot : find_free(model, subspace->id, window->id, spot, SHALE_EAST);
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

const struct shale_window *shale_canvas_newest_on(const struct shale_model *model,
						  const struct shale_window *except,
						  shale_id monitor) {
	const struct shale_window *newest = NULL;
	const bool joined = shale_subspace_is_joined(model, &model->now, except->subspace);
	const shale_id lead = lead_of(model, except->subspace);
	shale_for_each(struct shale_window, window, &model->windows) {
		const struct shale_node_place *at = &model->now.nodes[shale_id_row(window->node)];
		if (window != except && lies_on(&model->now, window, lead) && !window->minimized &&
		    (!joined || (at->in_view && at->monitor == monitor)) &&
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
		if (window->subspace == subspace->id && has_spot(window)) { /* also a hidden one */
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
		if (spot.width >= LEAST_SIZE && spot.height >= LEAST_SIZE) {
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
		if (!lies_on(result, window, lead) || window->minimized) {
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
	plane->x = keep_strip(plane->x, extent.x, extent.width, (int)(unit.width * LEAST_SIZE),
			      view.x, view.width);
	plane->y = keep_strip(plane->y, extent.y, extent.height, (int)(unit.height * LEAST_SIZE),
			      view.y, view.height);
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
		if (window->node == 0 || !lies_on(result, window, lead)) {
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
	const shale_id lead = lead_of(model, span->members[0]);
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
		if (!same || !shale_pan_is_rounded(plane->x, x, span->unit, plane->width) ||
		    !shale_pan_is_rounded(plane->y, y, span->height, plane->height)) {
			plane->x = x;
			plane->y = y;
			plane->width = span->unit;
			plane->height = span->height;
		}
	}
}

void shale_canvas_store(struct shale_model *model) {
	shale_for_each(struct shale_subspace, subspace, &model->subspaces) {
		if (subspace->layout == SHALE_LAYOUT_CANVAS &&
		    lead_of(model, subspace->id) == subspace->id) {
			struct shale_span span = shale_span_find(model, &model->now, subspace->id);
			store_plane(model, &span);
			shale_span_finish(&span);
		}
	}
}

/* Where the monitor of a member begins, along, when each monitor of the span shows it. */
static int home_from(const struct shale_model *model, const struct shale_span *span, int member) {
	int from = 0;
	for (int i = 0; i < member; i++) {
		const struct shale_subspace *subspace =
		    shale_subspace_find(model, span->members[i]);
		const struct shale_subspace *next =
		    shale_subspace_find(model, span->members[i + 1]);
		const struct shale_monitor *home = shale_span_home(model, &model->now, subspace);
		if (home != shale_span_home(model, &model->now, next)) {
			from += shale_subspace_view(subspace, home->area).width;
		}
	}
	return from;
}

static void move_spots(struct shale_model *model, const struct shale_subspace *subspace,
		       double scale, double right, double down) {
	shale_for_each(struct shale_window, window, &model->windows) {
		if (window->subspace == subspace->id && window->spot.width != 0) {
			window->spot.x = window->spot.x * scale + right;
			window->spot.width = fmin(fmax(window->spot.width * scale, LEAST_SIZE), 1);
			window->spot.y += down;
		}
	}
}

/* Those that were not there make way for those that were. */
static bool clear_way(struct shale_model *model, const struct shale_subspace *subspace) {
	bool moved = false;
	shale_for_each(struct shale_window, window, &model->windows) {
		if (window->subspace == subspace->id && has_spot(window)) {
			const struct shale_spot spot =
			    find_free(model, subspace->id, window->id, window->spot, SHALE_EAST);
			moved |= !shale_canvas_is_at(spot, window->spot);
			window->spot = spot;
		}
	}
	return moved;
}

/* The member that knows best where the plane is now: one that shows it, or the lead. */
static int find_guide(const struct shale_model *model, const struct shale_span *span,
		      const struct shale_plane *before) {
	const shale_id lead = lead_of(model, span->members[0]);
	int guide = 0;
	while (span->members[guide] != lead) {
		guide++;
	}
	const uint64_t was = before[shale_id_row(lead)].id;
	for (int i = 0; i < span->member_count && was != 0; i++) {
		const uint32_t row = shale_id_row(span->members[i]);
		if (before[row].id == was &&
		    before[row].kept > before[shale_id_row(span->members[guide])].kept) {
			guide = i;
		}
	}
	return guide;
}

/* The share for whole pixels: with a part of one a window could move by a pixel. */
static double whole_pixels(double share, int unit) { return (double)lround(share * unit) / unit; }

/* The members that come go to the plane of the lead, so that each monitor goes on showing what it
 * shows. One without a plane so far comes from another layout, and its windows keep their pixels.
 */
static void join_plane(struct shale_model *model, const struct shale_span *span,
		       const struct shale_plane *before) {
	const uint64_t id = before[shale_id_row(lead_of(model, span->members[0]))].id;
	const int at = find_guide(model, span, before);
	double guide_x = 0, guide_y = 0;
	for (int i = -1; i < span->member_count; i++) { /* first the guide */
		struct shale_subspace *subspace =
		    shale_subspace_find(model, span->members[i < 0 ? at : i]);
		struct shale_plane *plane = &subspace->plane;
		const uint64_t was = before[shale_id_row(subspace->id)].id;
		const double scale =
		    was == 0 && plane->width != 0 ? (double)plane->width / span->unit : 1;
		const double from = (double)home_from(model, span, i < 0 ? at : i) / span->unit;
		if (i < 0) {
			guide_x = from + plane->x * scale;
			guide_y = plane->y;
			move_spots(model, subspace, scale, 0, 0);
			plane->left |= was == 0; /* a tiny one gets larger */
		} else if (i != at && (was == 0 || was != id)) {
			move_spots(model, subspace, scale,
				   whole_pixels(from + plane->x * scale, span->unit) -
				       whole_pixels(guide_x, span->unit),
				   whole_pixels(plane->y, span->height) -
				       whole_pixels(guide_y, span->height));
			plane->left = true; /* it can be in the way */
		}
		if (i >= 0 && (was == 0 || was != id)) {
			*plane = (struct shale_plane){.id = plane->id,
						      .x = guide_x - from,
						      .y = guide_y,
						      .width = span->unit,
						      .height = span->height,
						      .kept = plane->kept,
						      .monitor = plane->monitor,
						      .rests = plane->rests,
						      .left = plane->left};
		}
	}
}

/* Two canvases that were one, and whose monitors are not beside each other any more, part. */
static void part_planes(struct shale_model *model) {
	shale_for_each(struct shale_subspace, lead, &model->subspaces) {
		const uint64_t was = lead->plane.id;
		bool taken = was == 0;
		if (lead->layout != SHALE_LAYOUT_CANVAS || lead_of(model, lead->id) != lead->id) {
			continue;
		}
		shale_for_each(struct shale_subspace, other, &model->subspaces) {
			taken |= other->layout == SHALE_LAYOUT_CANVAS && other->plane.id == was &&
				 shale_id_row(lead_of(model, other->id)) < shale_id_row(lead->id);
		}
		const uint64_t id = taken ? ++model->clock : was;
		shale_for_each(struct shale_subspace, other, &model->subspaces) {
			if (lead_of(model, other->id) == lead->id) {
				other->plane.id = id;
			}
		}
	}
}

/* Those whose monitors are beside each other now have one plane. False: nothing joined. */
static bool unite_planes(struct shale_model *model) {
	bool joined = false;
	shale_for_each(struct shale_subspace, subspace, &model->subspaces) {
		const struct shale_subspace *lead = subspace;
		shale_for_each(struct shale_subspace, other, &model->subspaces) {
			if (subspace->layout == SHALE_LAYOUT_CANVAS && other->order < lead->order &&
			    shale_span_fits(model, &model->now, subspace, other)) {
				lead = other;
			}
		}
		joined |= subspace->plane.id != lead->plane.id;
		subspace->plane.id = lead->plane.id;
	}
	return joined;
}

bool shale_canvas_join(struct shale_model *model) {
	struct shale_plane *before = shale_xcalloc(model->subspaces.count + 1, sizeof(*before));
	shale_for_each(struct shale_subspace, subspace, &model->subspaces) {
		before[shale_id_row(subspace->id)] = subspace->plane;
		subspace->plane.left |= subspace->layout != SHALE_LAYOUT_CANVAS;
	}
	part_planes(model);
	const bool joined = unite_planes(model);
	bool moved = joined;
	if (joined) {
		shale_arrangement_resolve(model, &model->now);
	}
	shale_for_each(struct shale_subspace, lead, &model->subspaces) {
		if (lead->layout != SHALE_LAYOUT_CANVAS || lead_of(model, lead->id) != lead->id) {
			continue;
		}
		struct shale_span span = shale_span_find(model, &model->now, lead->id);
		bool comes = false;
		for (int i = 0; i < span.member_count; i++) {
			const uint64_t was = before[shale_id_row(span.members[i])].id;
			comes |= was == 0 || was != before[shale_id_row(lead->id)].id;
		}
		if (comes && span.member_count > 1) {
			join_plane(model, &span, before);
		}
		for (int i = 0; i < span.member_count; i++) {
			struct shale_subspace *subspace =
			    shale_subspace_find(model, span.members[i]);
			if (subspace->plane.left && span.member_count > 1) {
				moved |= clear_way(model, subspace);
			}
			subspace->plane.left = false;
		}
		shale_span_finish(&span);
	}
	free(before);
	return moved;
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
	const shale_id lead = lead_of(model, subspace->id);
	struct shale_span span = shale_span_find(model, &model->now, lead);
	const struct shale_span_part *part = shale_span_find_part(&span, monitor);
	const bool shown = part != NULL;
	*all = (struct shale_box){0};
	*view = shown ? (struct shale_box){part->view.x, span.y, part->view.width, span.height}
		      : (struct shale_box){0};
	shale_span_finish(&span);
	shale_for_each(struct shale_window, window, &model->windows) {
		const struct shale_node_place *at = &model->now.nodes[shale_id_row(window->node)];
		if (shown && lies_on(&model->now, window, lead) && !window->minimized &&
		    at->monitor == monitor) {
			*all = all->width != 0 ? box_around(*all, at->content) : at->content;
		}
	}
	return all->width > 0;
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
		    lies_on(&model->now, other, lead_of(model, window->subspace)) &&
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
		    !lies_on(&model->now, other, lead_of(model, window->subspace)) ||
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
	struct shale_window *window = shale_window_find(model, id);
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
	    shale_span_newest(model, &model->now, lead_of(model, subspace->id));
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

/* The free spot that is nearest to the box, at a side of another window. The box is on the monitor
 * of the subspace, and stays there. */
static struct shale_spot find_drop(const struct shale_model *model,
				   const struct shale_subspace *subspace,
				   const struct shale_window *window, struct shale_box box) {
	const struct shale_subspace_place *place = place_of(model, subspace->id);
	const struct shale_box unit = unit_of(model, subspace);
	box.x +=
	    place->span.view.x + place->span.from - shale_subspace_view(subspace, place->area).x;
	const struct shale_spot asked = spot_of(model, subspace, box);
	struct shale_spot spot = size_for(model, subspace, window);
	/* Around the same middle. */
	spot.x = asked.x + asked.width / 2 - spot.width / 2;
	spot.y = asked.y + asked.height / 2 - spot.height / 2;
	struct shale_spot best = spot;
	double nearest = INFINITY;
	struct shale_span span = shale_span_find(model, &model->now, place->span.lead);
	const struct shale_span_part *here = shale_span_find_part(&span, place->span.monitor);
	const bool joined = here != NULL && span.part_count > 1;
	shale_for_each(struct shale_window, other, &model->windows) {
		if (other == window || !lies_on(&model->now, other, place->span.lead)) {
			continue;
		}
		for (int i = 0; i < 8; i++) { /* at each side, with one edge of both on a line */
			enum shale_direction side = (enum shale_direction)(i / 2);
			struct shale_spot at = put_past(spot, other->spot, side);
			if (shale_direction_is_top_bottom(side)) {
				at.x = other->spot.x;
				at.x += i % 2 != 0 ? other->spot.width - at.width : 0;
			} else {
				at.y = other->spot.y;
				at.y += i % 2 != 0 ? other->spot.height - at.height : 0;
			}
			double off =
			    hypot((at.x - spot.x) * unit.width, (at.y - spot.y) * unit.height);
			if (off < nearest &&
			    (!joined || is_on_monitor(model, subspace, &span, at, here->monitor)) &&
			    find_blocker(model, subspace->id, window->id, at) == NULL) {
				best = at;
				nearest = off;
			}
		}
	}
	if (joined && nearest == INFINITY) { /* the corner, as on an empty canvas */
		const struct shale_spot view = spot_of(model, subspace, part_view(&span, here));
		best.x = view.x;
		best.y = view.y;
		best = find_free(model, subspace->id, window->id, best, SHALE_EAST);
	}
	shale_span_finish(&span);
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
	bool goes = lead_of(model, window->subspace) != lead_of(model, subspace_id);
	if (is_too_far(spot) || (!goes && shale_canvas_is_at(spot, window->spot)) ||
	    (goes && !shale_window_move_to_subspace(model, id, subspace_id))) {
		return false;
	}
	window->spot = spot;
	shale_span_set_rest(model, subspace_id, NULL);
	shale_model_update(model);
	shale_window_follow_monitor(model, window);
	return true;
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
		if (!lies_on(&model->now, window, lead_of(model, subspace)) || !place->visible ||
		    place->monitor != monitor) {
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
	const shale_id lead = lead_of(model, id);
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
	bool had_focus = lead_of(model, model->now.focus_subspace) == was.span.lead;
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
		shale_window_take_focus(model, middle, true);
		return true;
	}
	/* What the user types would go to a window that they do not see, or on another monitor. */
	model->focus = 0;
	model->focus_empty = true;
	shale_model_update(model);
	return true;
}
