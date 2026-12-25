// SPDX-License-Identifier: BSD-2-Clause
/* Canvases of one workspace on monitors that are beside each other are one plane. They join when
 * the monitors come together, and part when they do not touch any more. */
#include <math.h>
#include <stdlib.h>

#include "internal.h"
#include "base/log.h"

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
			const struct shale_box area =
			    home != NULL ? home->area
					 : model->now.subspaces[shale_id_row(subspace->id)].area;
			from += shale_subspace_view(subspace, area).width;
		}
	}
	return from;
}

static void move_spots(struct shale_model *model, const struct shale_subspace *subspace,
		       double scale, double right, double down) {
	shale_for_each(struct shale_window, window, &model->windows) {
		if (window->subspace == subspace->id && window->spot.width != 0) {
			window->spot.x = window->spot.x * scale + right;
			window->spot.width =
			    fmin(fmax(window->spot.width * scale, SHALE_CANVAS_LEAST_SIZE), 1);
			window->spot.y += down;
		}
	}
}

/* Those that were not there make way for those that were. */
static bool clear_way(struct shale_model *model, const struct shale_subspace *subspace) {
	bool moved = false;
	shale_for_each(struct shale_window, window, &model->windows) {
		if (window->subspace == subspace->id && shale_window_has_spot(model, window)) {
			const struct shale_spot spot = shale_canvas_find_free(
			    model, subspace->id, window->id, window->spot, SHALE_EAST);
			moved |= !shale_canvas_is_at(spot, window->spot);
			window->spot = spot;
		}
	}
	return moved;
}

/* The member that knows best where the plane is now: one that shows it, or the lead. */
static int find_guide(const struct shale_model *model, const struct shale_span *span,
		      const struct shale_plane *before) {
	const shale_id lead = shale_subspace_find_lead(model, span->members[0]);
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
	const uint64_t id =
	    before[shale_id_row(shale_subspace_find_lead(model, span->members[0]))].id;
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
		if (lead->layout != SHALE_LAYOUT_CANVAS ||
		    shale_subspace_find_lead(model, lead->id) != lead->id) {
			continue;
		}
		shale_for_each(struct shale_subspace, other, &model->subspaces) {
			taken |= other->layout == SHALE_LAYOUT_CANVAS && other->plane.id == was &&
				 shale_id_row(shale_subspace_find_lead(model, other->id)) <
				     shale_id_row(lead->id);
		}
		const uint64_t id = taken ? ++model->clock : was;
		shale_for_each(struct shale_subspace, other, &model->subspaces) {
			if (shale_subspace_find_lead(model, other->id) == lead->id) {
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

static struct shale_plane *copy_planes(const struct shale_model *model) {
	struct shale_plane *planes = shale_xcalloc(model->subspaces.count + 1, sizeof(*planes));
	shale_for_each(struct shale_subspace, subspace, &model->subspaces) {
		planes[shale_id_row(subspace->id)] = subspace->plane;
	}
	return planes;
}

/* The windows of those that come go to their place on the one plane. True: one moved. */
static bool move_together(struct shale_model *model, const struct shale_plane *before) {
	bool moved = false;
	shale_for_each(struct shale_subspace, lead, &model->subspaces) {
		if (lead->layout != SHALE_LAYOUT_CANVAS ||
		    shale_subspace_find_lead(model, lead->id) != lead->id) {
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
	return moved;
}

bool shale_canvas_join(struct shale_model *model) {
	struct shale_plane *before = copy_planes(model);
	shale_for_each(struct shale_subspace, subspace, &model->subspaces) {
		subspace->plane.left |= subspace->layout != SHALE_LAYOUT_CANVAS;
	}
	part_planes(model);
	const bool joined = unite_planes(model);
	if (joined) {
		shale_arrangement_resolve(model, &model->now);
	}
	const bool moved = move_together(model, before);
	free(before);
	return joined || moved;
}

bool shale_canvas_unite(struct shale_model *model) {
	struct shale_plane *before = copy_planes(model);
	const bool joined = unite_planes(model);
	if (joined) {
		shale_arrangement_resolve(model, &model->now);
		move_together(model, before);
	}
	free(before);
	return joined;
}
