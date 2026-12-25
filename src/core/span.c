// SPDX-License-Identifier: BSD-2-Clause
/* A layout that is larger than its subspace can span the monitors of its workspace: `spans`, and
 * the monitors have the same top and height. Its subspaces are then members of one span, each with
 * its own tree, and what the user sees is one part for each monitor that shows the workspace.
 * Along the parts one goes from one to the next as if they touched. */
#include <stdlib.h>
#include <string.h>

#include "internal.h"
#include "base/log.h"

/* The monitor that it belongs to, also while that one is away. NULL: no name in its line ever was.
 */
static const struct shale_monitor *find_own_home(const struct shale_model *model,
						 const struct shale_subspace *subspace) {
	const struct shale_monitor *home =
	    shale_monitor_find(model, shale_subspace_find_home(model, subspace->id));
	for (int i = 0; i < subspace->preference_count && home == NULL; i++) {
		shale_for_each(struct shale_monitor, monitor, &model->monitors) {
			if (strcmp(monitor->key, subspace->preferences[i]) == 0) {
				home = monitor;
			}
		}
	}
	return home;
}

const struct shale_monitor *shale_span_home(const struct shale_model *model,
					    const struct shale_arrangement *result,
					    const struct shale_subspace *subspace) {
	const struct shale_monitor *home = find_own_home(model, subspace);
	return home != NULL ? home
			    : shale_monitor_find(
				  model, result->subspaces[shale_id_row(subspace->id)].monitor);
}

static bool is_beside(const struct shale_monitor *a, const struct shale_monitor *b) {
	return a != NULL && b != NULL && a->box.height > 0 && a->box.y == b->box.y &&
	       a->box.height == b->box.height;
}

static bool can_join(const struct shale_subspace *subspace) {
	return (subspace->layout == SHALE_LAYOUT_COLUMNS ||
		subspace->layout == SHALE_LAYOUT_CANVAS) &&
	       subspace->settings.spans;
}

/* One without a home of its own is a guest wherever it stands. While no other one of the canvas has
 * its monitor here, that says nothing about their places, so all of them stay together. */
static bool is_plane_adrift(const struct shale_model *model, const struct shale_subspace *member) {
	bool has_guest = false;
	shale_for_each(struct shale_subspace, other, &model->subspaces) {
		if (other->layout == SHALE_LAYOUT_CANVAS && other->workspace == member->workspace &&
		    shale_subspace_shares_plane(model, member->id, other->id)) {
			const struct shale_monitor *home = find_own_home(model, other);
			if (home != NULL && home->connected) {
				return false;
			}
			has_guest |= home == NULL;
		}
	}
	return has_guest;
}

bool shale_span_fits(const struct shale_model *model, const struct shale_arrangement *result,
		     const struct shale_subspace *a, const struct shale_subspace *b) {
	if (a == b) {
		return true;
	}
	if (a->workspace != b->workspace || a->layout != b->layout || !can_join(a) ||
	    !can_join(b)) {
		return false;
	}
	const struct shale_monitor *home = shale_span_home(model, result, a);
	const struct shale_monitor *other = shale_span_home(model, result, b);
	return is_beside(home, other) ||
	       (a->layout == SHALE_LAYOUT_CANVAS &&
		shale_subspace_shares_plane(model, a->id, b->id) && is_plane_adrift(model, a));
}

/* Two canvases first need one plane, which only a command gives them: an unplug stores nothing. */
static bool joins_span(const struct shale_model *model, const struct shale_arrangement *result,
		       const struct shale_subspace *a, const struct shale_subspace *b) {
	return shale_span_fits(model, result, a, b) &&
	       (a->layout != SHALE_LAYOUT_CANVAS ||
		shale_subspace_shares_plane(model, a->id, b->id));
}

/* The parts of a row are on monitors that are beside each other: those where its subspaces belong.
 * While all of these are away, it is one that has a subspace of it as a guest. */
static const struct shale_monitor *
find_level(const struct shale_model *model, const struct shale_arrangement *result, shale_id lead) {
	const struct shale_monitor *home =
	    shale_span_home(model, result, shale_subspace_find(model, lead));
	const struct shale_monitor *guest = NULL;
	shale_for_each(struct shale_subspace, subspace, &model->subspaces) {
		const struct shale_subspace_place *place =
		    &result->subspaces[shale_id_row(subspace->id)];
		const struct shale_monitor *monitor = shale_monitor_find(model, place->monitor);
		if (place->span.lead != lead || monitor == NULL) {
			continue;
		}
		if (is_beside(monitor, home)) {
			return monitor;
		}
		guest = guest != NULL ? guest : monitor;
	}
	return guest;
}

void shale_spans_find(const struct shale_model *model, struct shale_arrangement *result) {
	shale_for_each(struct shale_subspace, subspace, &model->subspaces) {
		const struct shale_subspace *lead = subspace;
		result->subspaces[shale_id_row(subspace->id)].span.lead = lead->id;
		if (!can_join(subspace)) {
			continue;
		}
		shale_for_each(struct shale_subspace, other, &model->subspaces) {
			bool before = other->order < lead->order ||
				      (other->order == lead->order && other->id < lead->id);
			if (before && joins_span(model, result, subspace, other)) {
				lead = other;
			}
		}
		result->subspaces[shale_id_row(subspace->id)].span.lead = lead->id;
	}
	shale_for_each(struct shale_subspace, subspace, &model->subspaces) {
		struct shale_subspace_place *place = &result->subspaces[shale_id_row(subspace->id)];
		place->span.monitor = place->monitor;
		if (!can_join(subspace)) {
			continue;
		}
		const struct shale_monitor *level = find_level(model, result, place->span.lead);
		const struct shale_monitor *monitor = shale_monitor_find(model, place->monitor);
		if (level == NULL) {
			const struct shale_monitor *home = shale_span_home(model, result, subspace);
			place->span.monitor = home != NULL ? home->id : 0;
		} else if (level != monitor && !is_beside(level, monitor)) {
			place->span.monitor = 0;
		}
	}
}

bool shale_subspace_is_joined(const struct shale_model *model,
			      const struct shale_arrangement *result, shale_id id) {
	shale_id lead = result->subspaces[shale_id_row(id)].span.lead;
	const struct shale_subspace *subspace = shale_subspace_find(model, id);
	if (subspace == NULL || !can_join(subspace)) {
		return false;
	}
	shale_for_each(struct shale_subspace, other, &model->subspaces) {
		if (other->id != id &&
		    result->subspaces[shale_id_row(other->id)].span.lead == lead) {
			return true;
		}
	}
	return false;
}

shale_id shale_span_member_on(const struct shale_model *model,
			      const struct shale_arrangement *result, shale_id id,
			      shale_id monitor) {
	const struct shale_subspace_place *places = result->subspaces;
	const struct shale_subspace *best = NULL;
	if (places[shale_id_row(id)].span.monitor == monitor) {
		return id;
	}
	shale_for_each(struct shale_subspace, other, &model->subspaces) {
		const struct shale_subspace_place *place = &places[shale_id_row(other->id)];
		if (place->span.lead == places[shale_id_row(id)].span.lead &&
		    place->span.monitor == monitor &&
		    (best == NULL || other->order < best->order)) {
			best = other;
		}
	}
	return best != NULL ? best->id : id;
}

/* While the monitor of one is away, the others can stand in other places. */
static bool is_before(const struct shale_model *model, const struct shale_arrangement *result,
		      const struct shale_subspace *a, const struct shale_subspace *b,
		      bool one_away) {
	int at_a = one_away ? 0 : shale_span_home(model, result, a)->box.x;
	int at_b = one_away ? 0 : shale_span_home(model, result, b)->box.x;
	if (at_a != at_b) {
		return at_a < at_b;
	}
	return a->pan.rank != b->pan.rank ? a->pan.rank < b->pan.rank : a->order < b->order;
}

static void add_member(const struct shale_model *model, const struct shale_arrangement *result,
		       struct shale_span *span, const struct shale_subspace *subspace) {
	int at = span->member_count++;
	for (;
	     at > 0 && is_before(model, result, subspace,
				 shale_subspace_find(model, span->members[at - 1]), span->one_away);
	     at--) {
		span->members[at] = span->members[at - 1];
	}
	span->members[at] = subspace->id;
}

static void add_part(struct shale_span *span, shale_id monitor, struct shale_box view) {
	int at = span->part_count++;
	for (; at > 0 && view.x < span->parts[at - 1].view.x; at--) {
		span->parts[at] = span->parts[at - 1];
	}
	span->parts[at] = (struct shale_span_part){monitor, view, 0};
}

struct shale_span shale_span_find(const struct shale_model *model,
				  const struct shale_arrangement *result, shale_id lead) {
	const struct shale_subspace_place *places = result->subspaces;
	struct shale_span span = {0};
	int members = 0;
	bool nowhere = true; /* no member has a monitor: then the parts are of all */
	shale_for_each(struct shale_subspace, subspace, &model->subspaces) {
		const struct shale_subspace_place *place = &places[shale_id_row(subspace->id)];
		if (place->span.lead == lead) {
			members++;
			nowhere &= place->span.monitor == 0;
			span.visible |= place->visible && place->span.monitor != 0;
			const struct shale_monitor *home = shale_span_home(model, result, subspace);
			span.one_away |= home == NULL || place->span.monitor != home->id;
		}
	}
	span.members = shale_xcalloc(members, sizeof(*span.members));
	span.parts = shale_xcalloc(members, sizeof(*span.parts));
	int bottom = 0;
	shale_for_each(struct shale_subspace, subspace, &model->subspaces) {
		const struct shale_subspace_place *place = &places[shale_id_row(subspace->id)];
		if (place->span.lead != lead) {
			continue;
		}
		const struct shale_box view = shale_subspace_view(subspace, place->area);
		const struct shale_monitor *home =
		    members > 1 ? shale_span_home(model, result, subspace) : NULL;
		int unit =
		    home != NULL ? shale_subspace_view(subspace, home->area).width : view.width;
		bool counts = place->span.monitor != 0 || nowhere;
		unit = counts && view.width < unit ? view.width : unit;
		span.unit = span.member_count == 0 || unit < span.unit ? unit : span.unit;
		add_member(model, result, &span, subspace);
		if (counts && (span.height == 0 || view.y > span.y)) {
			span.y = view.y;
		}
		if (counts && (span.height == 0 || view.y + view.height < bottom)) {
			bottom = view.y + view.height;
		}
		span.height = counts ? bottom - span.y : span.height;
		/* While no monitor shows it, it is as if all did. */
		if (counts && (place->visible || !span.visible) &&
		    shale_span_find_part(&span, place->span.monitor) == NULL) {
			add_part(&span, place->span.monitor, view);
		}
	}
	for (int i = 0; i < span.part_count; i++) {
		span.parts[i].from = span.width;
		span.width += span.parts[i].view.width;
	}
	return span;
}

void shale_span_finish(struct shale_span *span) {
	free(span->members);
	free(span->parts);
}

const struct shale_span_part *shale_span_find_part(const struct shale_span *span,
						   shale_id monitor) {
	for (int i = 0; i < span->part_count; i++) {
		if (span->parts[i].monitor == monitor) {
			return &span->parts[i];
		}
	}
	return NULL;
}

const struct shale_span_part *shale_span_part_at(const struct shale_span *span, int along,
						 int width) {
	const struct shale_span_part *best = &span->parts[0];
	int most = 0;
	for (int i = 0; i < span->part_count; i++) {
		const struct shale_span_part *part = &span->parts[i];
		int from = along > part->from ? along : part->from;
		int end = part->from + part->view.width;
		int shown = (along + width < end ? along + width : end) - from;
		if (shown > most) {
			best = part;
			most = shown;
		}
	}
	return most == 0 && along > 0 ? &span->parts[span->part_count - 1] : best;
}

bool shale_subspace_shares_row(const struct shale_model *model, shale_id a, shale_id b) {
	return a == b ||
	       (shale_subspace_find(model, a) != NULL && shale_subspace_find(model, b) != NULL &&
		model->now.subspaces[shale_id_row(a)].span.lead ==
		    model->now.subspaces[shale_id_row(b)].span.lead);
}

shale_id shale_subspace_next_beside(const struct shale_model *model, shale_id id, shale_id after) {
	struct shale_span span =
	    shale_span_find(model, &model->now, model->now.subspaces[shale_id_row(id)].span.lead);
	shale_id next = after == 0 ? span.members[0] : 0;
	for (int i = 1; i < span.member_count; i++) {
		next = span.members[i - 1] == after ? span.members[i] : next;
	}
	shale_span_finish(&span);
	return next;
}

shale_id shale_subspace_find_beside(const struct shale_model *model, shale_id id,
				    shale_id monitor) {
	return shale_subspace_find(model, id) != NULL && monitor != 0
		   ? shale_span_member_on(model, &model->now, id, monitor)
		   : id;
}

void shale_span_set_rest(struct shale_model *model, shale_id subspace,
			 const struct shale_window *window) {
	const struct shale_subspace_place *places = model->now.subspaces;
	shale_for_each(struct shale_subspace, other, &model->subspaces) {
		if (other->id == subspace || places[shale_id_row(other->id)].span.lead ==
						 places[shale_id_row(subspace)].span.lead) {
			shale_pan_set_rest(other, window);
		}
	}
}

void shale_span_pass_rest(struct shale_model *model, const struct shale_window *window) {
	const struct shale_subspace *subspace = shale_subspace_find(model, window->subspace);
	if (subspace == NULL || !shale_window_has_space(window) ||
	    (subspace->layout != SHALE_LAYOUT_CANVAS &&
	     !shale_subspace_is_joined(model, &model->now, subspace->id))) {
		return;
	}
	const struct shale_window *newest = shale_span_newest(
	    model, &model->now, model->now.subspaces[shale_id_row(subspace->id)].span.lead);
	if (shale_pan_rests(subspace, newest) &&
	    model->now.windows[shale_id_row(window->id)].visible) {
		shale_span_set_rest(model, subspace->id, window);
	}
}
