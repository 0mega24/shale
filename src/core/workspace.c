// SPDX-License-Identifier: BSD-2-Clause
/* Workspaces and their subspaces. */
#include <string.h>

#include "internal.h"

void shale_shown_workspace_touch(struct shale_model *model, shale_id monitor, shale_id workspace,
				 uint64_t shown) {
	shale_for_each(struct shale_shown_workspace, view, &model->views) {
		if (view->monitor == monitor && view->workspace == workspace) {
			view->shown = view->shown > shown ? view->shown : shown;
			return;
		}
	}
	struct shale_shown_workspace *view = shale_table_add(&model->views);
	if (view != NULL) {
		view->monitor = monitor;
		view->workspace = workspace;
		view->shown = shown;
	}
}

void shale_workspace_touch(struct shale_model *model, shale_id workspace) {
	shale_for_each(struct shale_subspace, subspace, &model->subspaces) {
		shale_id monitor = model->now.subspaces[shale_id_row(subspace->id)].monitor;
		if (subspace->workspace == workspace && monitor != 0) {
			shale_shown_workspace_touch(model, monitor, workspace, ++model->clock);
		}
	}
}

/* A monitor that no line lists has only what the user opens there. That stays, as with "any". */
static void open_on_unlisted(struct shale_model *model, shale_id id) {
	struct shale_subspace *subspace = shale_subspace_find(model, id);
	const struct shale_subspace_place *place = &model->now.subspaces[shale_id_row(id)];
	shale_id monitor = model->now.focus_monitor;
	if (monitor != 0 && monitor != place->monitor && !place->visible &&
	    !shale_subspace_is_any(subspace) && !shale_monitor_is_listed(model, monitor)) {
		subspace->last_monitor = monitor;
		shale_model_update(model);
	}
}

/* The first workspace that no monitor shows, if possible one without a window: what is in it could
 * be private, and the monitor a projector. */
static shale_id find_hidden(const struct shale_model *model) {
	const struct shale_subspace *best = NULL;
	bool best_used = false;
	shale_for_each(struct shale_subspace, subspace, &model->subspaces) {
		bool shown = false, used = false;
		shale_for_each(struct shale_subspace, other, &model->subspaces) {
			if (other->workspace == subspace->workspace) {
				shown |= model->now.subspaces[shale_id_row(other->id)].visible;
			}
		}
		shale_for_each(struct shale_window, window, &model->windows) {
			const struct shale_subspace *at =
			    shale_subspace_find(model, window->subspace);
			used |= at != NULL && at->workspace == subspace->workspace;
		}
		if (!shown && (best == NULL || used < best_used ||
			       (used == best_used && subspace->order < best->order))) {
			best = subspace;
			best_used = used;
		}
	}
	return best != NULL ? best->workspace : 0;
}

void shale_workspace_fill_blank(struct shale_model *model) {
	shale_id monitor = model->now.focus_monitor;
	if (monitor != 0 && model->now.monitors[shale_id_row(monitor)].workspace == 0 &&
	    !shale_monitor_is_listed(model, monitor)) {
		shale_id workspace = find_hidden(model);
		struct shale_subspace *subspace = shale_subspace_find(
		    model, shale_subspace_find_for(model, &model->now, workspace, monitor));
		if (subspace != NULL && shale_subspace_is_any(subspace)) {
			subspace->last_monitor = monitor; /* also when it was a guest elsewhere */
			shale_model_update(model);
		}
		shale_workspace_show(model, workspace);
	}
}

bool shale_workspace_show(struct shale_model *model, shale_id id) {
	shale_id subspace =
	    shale_subspace_find_for(model, &model->now, id, model->now.focus_monitor);
	if (id == 0 || subspace == 0) {
		return false;
	}
	shale_subspace_open(model, subspace);
	open_on_unlisted(model, subspace);
	struct shale_monitor *monitor =
	    shale_monitor_find(model, model->now.subspaces[shale_id_row(subspace)].monitor);
	if (monitor == NULL) {
		return false;
	}
	shale_model_store_focus(model);
	shale_workspace_touch(model, id);
	model->focus = 0;
	monitor->focused = ++model->clock;
	shale_model_update(model);
	shale_model_store_focus(model);
	return true;
}

void shale_subspace_open(struct shale_model *model, shale_id id) {
	struct shale_subspace *subspace = shale_subspace_find(model, id);
	if (subspace != NULL && shale_subspace_is_unopened(subspace)) {
		subspace->last_monitor = shale_monitor_find_newest(model);
		shale_model_update(model);
	}
}

shale_id shale_subspace_find_for(const struct shale_model *model,
				 const struct shale_arrangement *arrangement, shale_id workspace,
				 shale_id monitor) {
	const struct shale_subspace *best = NULL;
	int best_rank = 0;
	shale_for_each(struct shale_subspace, subspace, &model->subspaces) {
		if (workspace != 0 && subspace->workspace != workspace) {
			continue;
		}
		const struct shale_subspace_place *place =
		    &arrangement->subspaces[shale_id_row(subspace->id)];
		int rank = 4;
		if (place->monitor != 0 && place->monitor == monitor) {
			rank = 0;
		} else if (shale_subspace_is_unopened(subspace)) {
			rank = monitor != 0 ? 1 : 5; /* it would open here */
		} else if (place->visible) {
			rank = 2;
		} else if (place->monitor != 0) {
			rank = 3;
		}
		/* A subspace that is at home comes before one that is only a guest here. */
		rank = rank * (SHALE_PREFERENCES_MAX + 2) + place->preference;
		if (best == NULL || rank < best_rank ||
		    (rank == best_rank && subspace->order < best->order)) {
			best = subspace;
			best_rank = rank;
		}
	}
	return best != NULL ? best->id : 0;
}

void shale_subspace_touch(struct shale_model *model, shale_id id) {
	const struct shale_subspace *subspace = shale_subspace_find(model, id);
	if (subspace != NULL && model->now.subspaces[shale_id_row(id)].visible) {
		shale_shown_workspace_touch(model, model->now.subspaces[shale_id_row(id)].monitor,
					    subspace->workspace, ++model->clock);
	}
}

bool shale_subspace_focus(struct shale_model *model, shale_id id) {
	const struct shale_subspace *subspace = shale_subspace_find(model, id);
	if (subspace == NULL) {
		return false;
	}
	shale_subspace_open(model, id);
	if (model->now.monitors[shale_id_row(model->now.focus_monitor)].workspace == 0) {
		open_on_unlisted(model, id);
	}
	struct shale_monitor *monitor =
	    shale_monitor_find(model, model->now.subspaces[shale_id_row(id)].monitor);
	if (monitor == NULL) {
		return false;
	}
	shale_model_store_focus(model);
	const struct shale_window *focus = shale_window_find(model, model->focus);
	if (focus == NULL || focus->subspace != id ||
	    !model->now.windows[shale_id_row(focus->id)].visible) {
		model->focus = 0;
		model->focus_subspace = id;
		model->focus_empty = true;
	}
	if (!model->now.subspaces[shale_id_row(id)].visible) {
		shale_workspace_touch(model, subspace->workspace);
	}
	monitor->focused = ++model->clock;
	shale_model_update(model);
	shale_model_store_focus(model);
	return true;
}

shale_id shale_subspace_find_home(const struct shale_model *model, shale_id id) {
	const struct shale_subspace *subspace = shale_subspace_find(model, id);
	if (subspace == NULL || subspace->own_monitor != 0) {
		return subspace != NULL ? subspace->own_monitor : 0;
	}
	if (shale_subspace_is_any(subspace)) {
		return subspace->last_monitor;
	}
	shale_for_each(struct shale_monitor, monitor, &model->monitors) {
		if (strcmp(monitor->key, subspace->preferences[0]) == 0) {
			return monitor->id;
		}
	}
	return 0;
}

struct rank {
	bool guest;
	uint32_t order;
};

static struct rank rank_on(const struct shale_model *model, shale_id monitor,
			   const struct shale_subspace *subspace) {
	return (struct rank){shale_subspace_find_home(model, subspace->id) != monitor,
			     subspace->order};
}

static bool is_before(struct rank a, struct rank b) {
	return a.guest != b.guest ? b.guest : a.order < b.order;
}

shale_id shale_subspace_next_on(const struct shale_model *model, shale_id monitor, shale_id after,
				bool forward) {
	const struct shale_subspace *start = shale_subspace_find(model, after);
	struct rank from = start != NULL ? rank_on(model, monitor, start) : (struct rank){0};
	struct rank best = {0};
	shale_id next = 0;
	shale_for_each(struct shale_subspace, subspace, &model->subspaces) {
		shale_id place = model->now.subspaces[shale_id_row(subspace->id)].monitor;
		if (place == 0) {
			place = shale_subspace_find_home(model, subspace->id);
		}
		struct rank rank = rank_on(model, monitor, subspace);
		if (place != monitor ||
		    (start != NULL && !(forward ? is_before(from, rank) : is_before(rank, from)))) {
			continue;
		}
		if (next == 0 || (forward ? is_before(rank, best) : is_before(best, rank))) {
			next = subspace->id;
			best = rank;
		}
	}
	return next;
}

shale_id shale_subspace_find_last(const struct shale_model *model, shale_id focused) {
	const struct shale_subspace *now = shale_subspace_find(model, focused);
	shale_id last = 0;
	uint64_t newest = 0;
	shale_for_each(struct shale_shown_workspace, view, &model->views) {
		shale_id subspace =
		    shale_subspace_find_for(model, &model->now, view->workspace, view->monitor);
		if (view->shown > newest && subspace != 0 &&
		    model->now.subspaces[shale_id_row(subspace)].monitor != 0 &&
		    (now == NULL || view->workspace != now->workspace)) {
			last = subspace;
			newest = view->shown;
		}
	}
	return last;
}

bool shale_subspace_spans_to(const struct shale_model *model, shale_id from, shale_id to) {
	const struct shale_subspace *a = shale_subspace_find(model, from);
	const struct shale_subspace *b = shale_subspace_find(model, to);
	return a != NULL && b != NULL &&
	       (a == b || (a->settings.spans && a->workspace == b->workspace));
}

/* Also an empty cell counts: the user made it. What goes over several monitors can have the window
 * of one subspace on the monitor of another one. */
static bool has_tile(const struct shale_model *model, shale_id monitor) {
	shale_for_each(struct shale_window, window, &model->windows) {
		const struct shale_window_place *place =
		    &model->now.windows[shale_id_row(window->id)];
		if (place->monitor == monitor && place->visible && window->node != 0 &&
		    shale_window_has_space(window)) {
			return true;
		}
	}
	shale_for_each(struct shale_subspace, subspace, &model->subspaces) {
		const struct shale_subspace_place *place =
		    &model->now.subspaces[shale_id_row(subspace->id)];
		if (place->monitor == monitor && place->visible && subspace->root != 0 &&
		    !shale_subspace_is_joined(model, &model->now, subspace->id) &&
		    model->now.nodes[shale_id_row(subspace->root)].cells > 0) {
			return true;
		}
	}
	return false;
}

/* The next window goes to a cell or a space that the user made for it. */
static bool has_chosen_place(const struct shale_model *model,
			     const struct shale_subspace *subspace) {
	const struct shale_node *cell =
	    shale_node_find(model, shale_subspace_find_chosen(model, subspace->id).node);
	return (cell != NULL && (cell->window == 0 || cell->preselected)) ||
	       shale_node_find_waiting(model, subspace->root) != 0;
}

shale_id shale_span_find_entry(struct shale_model *model, shale_id id,
			       const struct shale_window *window) {
	const struct shale_arrangement *now = &model->now;
	const struct shale_subspace_place *place = &now->subspaces[shale_id_row(id)];
	const struct shale_window *newest = NULL;
	if (!shale_subspace_is_joined(model, now, id) ||
	    shale_subspace_find(model, id)->layout == SHALE_LAYOUT_CANVAS) {
		return id; /* a canvas does not read the trees */
	}
	shale_for_each(struct shale_window, other, &model->windows) {
		const struct shale_window_place *at = &now->windows[shale_id_row(other->id)];
		if (other != window && other->node != 0 && shale_window_has_space(other) &&
		    at->visible && at->monitor == place->monitor &&
		    now->subspaces[shale_id_row(other->subspace)].span.lead == place->span.lead &&
		    (newest == NULL || other->focused > newest->focused)) {
			newest = other;
		}
	}
	struct shale_subspace *entry =
	    shale_subspace_find(model, newest != NULL ? newest->subspace : 0);
	if (entry == NULL || (!has_chosen_place(model, entry) &&
			      has_chosen_place(model, shale_subspace_find(model, id)))) {
		return id;
	}
	if (!has_chosen_place(model, entry)) {
		entry->cell = newest->node;
	}
	return entry->id;
}

shale_id shale_subspace_find_for_tile(const struct shale_model *model, shale_id id,
				      shale_seen_fn is_seen, const void *data) {
	const struct shale_subspace *from = shale_subspace_find(model, id), *best = NULL;
	if (from == NULL || !from->settings.spans || has_chosen_place(model, from) ||
	    shale_subspace_is_joined(model, &model->now, id) ||
	    !has_tile(model, model->now.subspaces[shale_id_row(id)].monitor)) {
		return id;
	}
	int64_t nearest = 0;
	shale_for_each(struct shale_subspace, subspace, &model->subspaces) {
		const struct shale_subspace_place *place =
		    &model->now.subspaces[shale_id_row(subspace->id)];
		const struct shale_monitor_place *monitor =
		    &model->now.monitors[shale_id_row(place->monitor)];
		if (subspace->workspace != from->workspace || !place->visible ||
		    monitor->subspace != subspace->id || monitor->cover != 0 ||
		    has_tile(model, place->monitor) || !is_seen(data, place->monitor)) {
			continue;
		}
		/* Of two at the same distance it is the later one. */
		int64_t steps = (int64_t)subspace->order - from->order;
		int64_t distance = steps > 0 ? 2 * steps - 1 : -2 * steps;
		if (best == NULL || distance < nearest) {
			best = subspace;
			nearest = distance;
		}
	}
	return best != NULL ? best->id : id;
}

/* The shares are for one custom_layout, and wait for it while the subspace has another layout. */
static bool take_layout(struct shale_model *model, struct shale_subspace *subspace,
			enum shale_subspace_layout layout, const char *custom_layout) {
	bool other =
	    layout == SHALE_LAYOUT_CUSTOM && strcmp(subspace->custom_layout, custom_layout) != 0;
	if (subspace->layout == layout && !other) {
		return false;
	}
	if (layout == SHALE_LAYOUT_CANVAS) {
		shale_canvas_enter(model, subspace);
	}
	subspace->layout = layout;
	if (other) {
		shale_text_copy(subspace->custom_layout, sizeof(subspace->custom_layout),
				custom_layout);
		memset(subspace->shares, 0, sizeof(subspace->shares));
	}
	return true;
}

bool shale_subspace_set_layout(struct shale_model *model, shale_id id,
			       enum shale_subspace_layout layout, const char *custom_layout) {
	bool changed = false;
	/* All at once, so that a canvas has the windows where the user sees them now. */
	shale_for_each(struct shale_subspace, subspace, &model->subspaces) {
		if (shale_subspace_spans_to(model, id, subspace->id)) {
			changed |= take_layout(model, subspace, layout,
					       custom_layout != NULL ? custom_layout : "");
		}
	}
	if (changed) {
		shale_model_update(model);
	}
	return changed;
}

bool shale_subspace_set_settings(struct shale_model *model, shale_id id,
				 struct shale_subspace_settings settings) {
	struct shale_subspace *subspace = shale_subspace_find(model, id);
	if (subspace == NULL) {
		return false;
	}
	const struct shale_subspace_settings *now = &subspace->settings;
	if (now->min_width == settings.min_width && now->min_height == settings.min_height &&
	    now->min_width_ratio == settings.min_width_ratio &&
	    now->min_height_ratio == settings.min_height_ratio &&
	    now->column_width == settings.column_width && now->row_inset == settings.row_inset &&
	    now->canvas_width == settings.canvas_width &&
	    now->canvas_height == settings.canvas_height &&
	    now->free_placement == settings.free_placement && now->layout == settings.layout &&
	    strcmp(now->custom_layout, settings.custom_layout) == 0 &&
	    now->spans == settings.spans && now->tabs == settings.tabs &&
	    now->opens_beside_tabs == settings.opens_beside_tabs) {
		return false;
	}
	if (now->layout != settings.layout ||
	    strcmp(now->custom_layout, settings.custom_layout) != 0) {
		take_layout(model, subspace, settings.layout, settings.custom_layout);
	}
	subspace->settings = settings;
	return true;
}

bool shale_subspace_can_swap(const struct shale_model *model, shale_id first, shale_id second) {
	const struct shale_arrangement *now = &model->now;
	const struct shale_subspace *a = shale_subspace_find(model, first);
	const struct shale_subspace *b = shale_subspace_find(model, second);
	if (a == NULL || b == NULL || a == b || !shale_subspace_shares_row(model, first, second)) {
		return a != NULL && b != NULL && a != b;
	}
	shale_for_each(struct shale_window, window, &model->windows) {
		if (window->state == SHALE_WINDOW_FLOATING &&
		    (window->subspace == first || window->subspace == second)) {
			return true; /* it goes to the other monitor */
		}
	}
	if (a->layout == SHALE_LAYOUT_CANVAS) {
		return false;
	}
	/* The columns are in the order of the subspaces. */
	struct shale_span span =
	    shale_span_find(model, now, now->subspaces[shale_id_row(first)].span.lead);
	bool inside = false;
	int with_columns = 0, between = 0;
	for (int i = 0; i < span.member_count; i++) {
		const struct shale_subspace *subspace = shale_subspace_find(model, span.members[i]);
		const bool has_columns =
		    subspace->root != 0 && now->nodes[shale_id_row(subspace->root)].cells > 0;
		const bool swaps = subspace == a || subspace == b;
		with_columns += swaps && has_columns;
		between += inside && !swaps && has_columns;
		inside ^= swaps;
	}
	shale_span_finish(&span);
	return with_columns == 2 || (with_columns == 1 && between > 0);
}

bool shale_subspace_swap(struct shale_model *model, shale_id first, shale_id second) {
	struct shale_subspace *a = shale_subspace_find(model, first);
	struct shale_subspace *b = shale_subspace_find(model, second);
	if (!shale_subspace_can_swap(model, first, second)) {
		return false;
	}
	shale_subspace_open(model, first);
	shale_subspace_open(model, second);
	shale_model_store_focus(model);
	const struct shale_subspace was = *a;
	a->root = b->root;
	a->cell = b->cell;
	a->chosen_space = b->chosen_space;
	a->pan = b->pan;
	if (!shale_subspace_shares_plane(model, first, second)) {
		a->plane = b->plane;
		b->plane = was.plane;
	} else {
		a->plane.left = b->plane.left = !shale_canvas_is_shared(model, first, second);
	}
	b->root = was.root;
	b->cell = was.cell;
	b->chosen_space = was.chosen_space;
	b->pan = was.pan;
	a->pan.rests = b->pan.rests = 0;
	a->plane.rests = b->plane.rests = 0;
	shale_for_each(struct shale_window, window, &model->windows) {
		if (window->subspace == first) {
			window->subspace = second;
		} else if (window->subspace == second) {
			window->subspace = first;
		}
	}
	shale_model_update(model);
	shale_model_store_focus(model);
	shale_tabs_end(model);
	return true;
}
