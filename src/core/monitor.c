// SPDX-License-Identifier: BSD-2-Clause
#include <limits.h>
#include <string.h>

#include "internal.h"

/* Two connected displays with one identity are told apart by their connector from then on. */
static struct shale_monitor *add_monitor(struct shale_model *model, struct shale_display display,
					 shale_id twin) {
	struct shale_monitor *monitor = shale_table_add(&model->monitors);
	if (monitor == NULL) {
		return NULL;
	}
	shale_text_copy(monitor->identity, sizeof(monitor->identity), display.identity);
	struct shale_monitor *other = shale_monitor_find(model, twin);
	if (other != NULL) {
		other->by_connector = true;
		monitor->by_connector = true;
	}
	return monitor;
}

static bool is_area_of(struct shale_box area, struct shale_box box) {
	return area.width > 0 && area.height > 0 && area.x >= box.x && area.y >= box.y &&
	       (long)area.x + area.width <= (long)box.x + box.width &&
	       (long)area.y + area.height <= (long)box.y + box.height;
}

shale_id shale_monitor_connect(struct shale_model *model, struct shale_display display) {
	char identity[SHALE_IDENTITY_SIZE], connector[SHALE_NAME_SIZE];
	if (!shale_text_copy(identity, sizeof(identity), display.identity) ||
	    !shale_text_copy(connector, sizeof(connector), display.connector) ||
	    !is_area_of(display.area, display.box)) {
		return 0;
	}
	struct shale_monitor *found = NULL;
	bool changed = false;
	shale_id twin = 0;
	shale_for_each(struct shale_monitor, monitor, &model->monitors) {
		if (strcmp(monitor->identity, identity) != 0) {
			continue;
		}
		twin = monitor->id;
		if (strcmp(monitor->connector, connector) == 0 ||
		    (!monitor->by_connector && !monitor->connected)) {
			found = monitor;
		}
	}
	if (found == NULL) {
		found = add_monitor(model, display, twin);
		changed = true;
	}
	if (found == NULL) {
		return 0;
	}
	shale_id id = found->id;
	memcpy(found->connector, connector, sizeof(connector));
	found->box = display.box;
	found->area = display.area;
	found->connected = true;
	changed = changed || found->external != display.external;
	found->external = display.external;
	if (changed) {
		shale_workspace_lines_apply(model);
	} else {
		shale_model_resolve(model);
	}
	/* A window can be older than the first monitor. */
	shale_for_each(struct shale_window, window, &model->windows) {
		shale_subspace_open(model, window->subspace);
	}
	return id;
}

bool shale_monitor_disconnect(struct shale_model *model, shale_id id) {
	struct shale_monitor *monitor = shale_monitor_find(model, id);
	if (monitor == NULL || !monitor->connected) {
		return false;
	}
	monitor->connected = false;
	shale_model_resolve(model);
	return true;
}

bool shale_monitor_set_key(struct shale_model *model, shale_id id, const char *key) {
	struct shale_monitor *monitor = shale_monitor_find(model, id);
	char copy[SHALE_NAME_SIZE];
	if (monitor == NULL || !shale_text_copy(copy, sizeof(copy), key) ||
	    strcmp(copy, "any") == 0) {
		return false;
	}
	shale_for_each(struct shale_monitor, other, &model->monitors) {
		if (other != monitor && strcmp(other->key, copy) == 0) {
			return false;
		}
	}
	memcpy(monitor->key, copy, sizeof(copy));
	shale_workspace_lines_apply(model); /* a line can name it now */
	return true;
}

bool shale_monitor_set_name(struct shale_model *model, shale_id id, const char *name) {
	struct shale_monitor *monitor = shale_monitor_find(model, id);
	char copy[SHALE_NAME_SIZE] = "";
	if (monitor == NULL || (name[0] != '\0' && !shale_text_copy(copy, sizeof(copy), name))) {
		return false;
	}
	memcpy(monitor->name, copy, sizeof(copy));
	return true;
}

static bool is_before(const struct shale_monitor *monitor, const struct shale_monitor *other) {
	struct shale_box a = monitor->box, b = other->box;
	return a.y != b.y ? a.y < b.y : a.x != b.x ? a.x < b.x : monitor->id < other->id;
}

shale_id shale_monitor_next(const struct shale_model *model, shale_id after, bool forward) {
	const struct shale_monitor *start = shale_monitor_find(model, after);
	const struct shale_monitor *next = NULL;
	shale_for_each(struct shale_monitor, monitor, &model->monitors) {
		bool follows = start == NULL ||
			       (forward ? is_before(start, monitor) : is_before(monitor, start));
		if (follows && (next == NULL || is_before(monitor, next) == forward)) {
			next = monitor;
		}
	}
	return next != NULL ? next->id : 0;
}

bool shale_monitor_set_area(struct shale_model *model, shale_id id, struct shale_box area) {
	struct shale_monitor *monitor = shale_monitor_find(model, id);
	if (monitor == NULL || !is_area_of(area, monitor->box) ||
	    memcmp(&area, &monitor->area, sizeof(area)) == 0) {
		return false;
	}
	monitor->area = area;
	shale_model_resolve(model);
	return true;
}

/* A row that follows the window could bring it below a fullscreen one of another monitor, and that
 * one would get the focus. */
static void keep_row(struct shale_model *model, const struct shale_window *window) {
	if (window == NULL || window->subspace == 0) {
		return;
	}
	shale_for_each(struct shale_subspace, other, &model->subspaces) {
		const shale_id monitor = model->now.subspaces[shale_id_row(other->id)].monitor;
		if (monitor != 0 && model->now.monitors[shale_id_row(monitor)].cover != 0 &&
		    shale_subspace_shares_row(model, window->subspace, other->id)) {
			shale_span_set_rest(model, window->subspace, window);
			return;
		}
	}
}

bool shale_monitor_focus(struct shale_model *model, shale_id id) {
	struct shale_monitor *monitor = shale_monitor_find(model, id);
	if (monitor == NULL || !monitor->connected) {
		return false;
	}
	const struct shale_window *focus = shale_window_find(model, model->now.focus);
	shale_model_store_focus(model);
	/* The window with the focus keeps it, but a scratchpad window goes. */
	if (model->now.focus_monitor != id || (focus != NULL && focus->subspace == 0)) {
		model->focus = 0;
		monitor->focused = ++model->clock;
		shale_model_update(model);
		keep_row(model, shale_window_find(model, model->now.focus));
		shale_model_store_focus(model);
	}
	return true;
}

shale_id shale_monitor_find_last(const struct shale_model *model) {
	const struct shale_monitor *last = NULL;
	shale_for_each(struct shale_monitor, monitor, &model->monitors) {
		if (monitor->connected && monitor->focused != 0 &&
		    monitor->id != model->now.focus_monitor &&
		    (last == NULL || monitor->focused > last->focused)) {
			last = monitor;
		}
	}
	return last != NULL ? last->id : 0;
}

bool shale_monitor_set_primary(struct shale_model *model, shale_id id) {
	if (model->primary == id || (id != 0 && shale_monitor_find(model, id) == NULL)) {
		return false;
	}
	model->primary = id;
	shale_model_resolve(model);
	return true;
}

shale_id shale_monitor_find_newest(const struct shale_model *model) {
	const struct shale_monitor *newest = shale_monitor_find(model, model->now.focus_monitor);
	if (newest != NULL) {
		return newest->id;
	}
	shale_for_each(struct shale_monitor, monitor, &model->monitors) {
		if (newest == NULL || monitor->focused > newest->focused) {
			newest = monitor;
		}
	}
	return newest != NULL ? newest->id : 0;
}

/* The gap between two monitors in a direction; negative when `to` is not on that side. */
static long gap_toward(struct shale_box from, struct shale_box to, enum shale_direction direction) {
	switch (direction) {
	case SHALE_WEST:
		return (long)from.x - to.x - to.width;
	case SHALE_EAST:
		return (long)to.x - from.x - from.width;
	case SHALE_NORTH:
		return (long)from.y - to.y - to.height;
	case SHALE_SOUTH:
	default:
		return (long)to.y - from.y - from.height;
	}
}

shale_id shale_monitor_find_toward(const struct shale_model *model, shale_id from,
				   enum shale_direction direction) {
	const struct shale_monitor *start = shale_monitor_find(model, from);
	if (start == NULL) {
		return 0;
	}
	struct shale_box a = start->area;
	shale_id best = 0;
	bool best_beside = false;
	long best_gap = LONG_MAX;
	shale_for_each(struct shale_monitor, monitor, &model->monitors) {
		struct shale_box b = monitor->area;
		long gap = gap_toward(a, b, direction);
		if (monitor == start || !monitor->connected || gap < 0) {
			continue;
		}
		bool beside = a.y < b.y + b.height && b.y < a.y + a.height;
		if (shale_direction_is_top_bottom(direction)) {
			beside = a.x < b.x + b.width && b.x < a.x + a.width;
		}
		if (best == 0 || (beside && !best_beside) ||
		    (beside == best_beside && gap < best_gap)) {
			best = monitor->id;
			best_beside = beside;
			best_gap = gap;
		}
	}
	return best;
}
