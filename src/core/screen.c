// SPDX-License-Identifier: BSD-2-Clause
#include <limits.h>
#include <string.h>

#include "internal.h"

/* Two connected displays with one identity are told apart by their port from then on. */
static struct shale_screen *add_screen(struct shale_model *model, struct shale_display display,
				       shale_id twin) {
	struct shale_screen *screen = shale_table_add(&model->screens);
	if (screen == NULL) {
		return NULL;
	}
	shale_text_copy(screen->identity, sizeof(screen->identity), display.identity);
	struct shale_screen *other = shale_screen_find(model, twin);
	if (other != NULL) {
		other->by_port = true;
		screen->by_port = true;
	}
	return screen;
}

static bool is_area_of(struct shale_box area, struct shale_box box) {
	return area.width > 0 && area.height > 0 && area.x >= box.x && area.y >= box.y &&
	       (long)area.x + area.width <= (long)box.x + box.width &&
	       (long)area.y + area.height <= (long)box.y + box.height;
}

shale_id shale_screen_connect(struct shale_model *model, struct shale_display display) {
	char identity[SHALE_IDENTITY_SIZE], port[SHALE_NAME_SIZE];
	if (!shale_text_copy(identity, sizeof(identity), display.identity) ||
	    !shale_text_copy(port, sizeof(port), display.port) ||
	    !is_area_of(display.area, display.box)) {
		return 0;
	}
	struct shale_screen *found = NULL;
	bool changed = false;
	shale_id twin = 0;
	shale_for_each(struct shale_screen, screen, &model->screens) {
		if (strcmp(screen->identity, identity) != 0) {
			continue;
		}
		twin = screen->id;
		if (strcmp(screen->port, port) == 0 || (!screen->by_port && !screen->connected)) {
			found = screen;
		}
	}
	if (found == NULL) {
		found = add_screen(model, display, twin);
		changed = true;
	}
	if (found == NULL) {
		return 0;
	}
	shale_id id = found->id;
	memcpy(found->port, port, sizeof(port));
	found->box = display.box;
	found->area = display.area;
	found->connected = true;
	changed = changed || found->external != display.external;
	found->external = display.external;
	if (changed) {
		shale_rules_apply(model);
	} else {
		shale_model_update(model);
	}
	/* A window can be older than the first screen. */
	shale_for_each(struct shale_window, window, &model->windows) {
		shale_section_open(model, window->section);
	}
	return id;
}

bool shale_screen_disconnect(struct shale_model *model, shale_id id) {
	struct shale_screen *screen = shale_screen_find(model, id);
	if (screen == NULL || !screen->connected) {
		return false;
	}
	screen->connected = false;
	shale_model_update(model);
	return true;
}

bool shale_screen_set_name(struct shale_model *model, shale_id id, const char *name) {
	struct shale_screen *screen = shale_screen_find(model, id);
	char copy[SHALE_NAME_SIZE];
	if (screen == NULL || !shale_text_copy(copy, sizeof(copy), name) ||
	    strcmp(copy, "any") == 0) {
		return false;
	}
	shale_for_each(struct shale_screen, other, &model->screens) {
		if (other != screen && strcmp(other->name, copy) == 0) {
			return false;
		}
	}
	memcpy(screen->name, copy, sizeof(copy));
	shale_rules_apply(model); /* a line can name it now */
	return true;
}

bool shale_screen_set_area(struct shale_model *model, shale_id id, struct shale_box area) {
	struct shale_screen *screen = shale_screen_find(model, id);
	if (screen == NULL || !is_area_of(area, screen->box)) {
		return false;
	}
	screen->area = area;
	shale_model_update(model);
	return true;
}

bool shale_screen_focus(struct shale_model *model, shale_id id) {
	struct shale_screen *screen = shale_screen_find(model, id);
	if (screen == NULL || !screen->connected) {
		return false;
	}
	if (model->now.focus_screen == id) {
		return true;
	}
	shale_model_store_focus(model);
	model->focus = 0;
	screen->focused = ++model->clock;
	shale_model_update(model);
	shale_model_store_focus(model);
	return true;
}

shale_id shale_screen_find_last(const struct shale_model *model) {
	const struct shale_screen *last = NULL;
	shale_for_each(struct shale_screen, screen, &model->screens) {
		if (screen->connected && screen->focused != 0 &&
		    screen->id != model->now.focus_screen &&
		    (last == NULL || screen->focused > last->focused)) {
			last = screen;
		}
	}
	return last != NULL ? last->id : 0;
}

bool shale_screen_set_primary(struct shale_model *model, shale_id id) {
	if (model->primary == id || (id != 0 && shale_screen_find(model, id) == NULL)) {
		return false;
	}
	model->primary = id;
	shale_model_update(model);
	return true;
}

shale_id shale_screen_find_newest(const struct shale_model *model) {
	const struct shale_screen *newest = shale_screen_find(model, model->now.focus_screen);
	if (newest != NULL) {
		return newest->id;
	}
	shale_for_each(struct shale_screen, screen, &model->screens) {
		if (newest == NULL || screen->focused > newest->focused) {
			newest = screen;
		}
	}
	return newest != NULL ? newest->id : 0;
}

/* The gap between two screens in a direction; negative when `to` is not on that side. */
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

shale_id shale_screen_find_toward(const struct shale_model *model, shale_id from,
				  enum shale_direction direction) {
	const struct shale_screen *start = shale_screen_find(model, from);
	if (start == NULL) {
		return 0;
	}
	struct shale_box a = start->area;
	shale_id best = 0;
	bool best_beside = false;
	long best_gap = LONG_MAX;
	shale_for_each(struct shale_screen, screen, &model->screens) {
		struct shale_box b = screen->area;
		long gap = gap_toward(a, b, direction);
		if (screen == start || !screen->connected || gap < 0) {
			continue;
		}
		bool beside = a.y < b.y + b.height && b.y < a.y + a.height;
		if (shale_direction_is_stacked(direction)) {
			beside = a.x < b.x + b.width && b.x < a.x + a.width;
		}
		if (best == 0 || (beside && !best_beside) ||
		    (beside == best_beside && gap < best_gap)) {
			best = screen->id;
			best_beside = beside;
			best_gap = gap;
		}
	}
	return best;
}
