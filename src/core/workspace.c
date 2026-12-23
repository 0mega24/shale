// SPDX-License-Identifier: BSD-2-Clause
/* Workspaces and their sections. */
#include <string.h>

#include "internal.h"

void shale_view_touch(struct shale_model *model, shale_id screen, shale_id workspace,
		      uint64_t shown) {
	shale_for_each(struct shale_view, view, &model->views) {
		if (view->screen == screen && view->workspace == workspace) {
			view->shown = view->shown > shown ? view->shown : shown;
			return;
		}
	}
	struct shale_view *view = shale_table_add(&model->views);
	if (view != NULL) {
		view->screen = screen;
		view->workspace = workspace;
		view->shown = shown;
	}
}

void shale_workspace_touch(struct shale_model *model, shale_id workspace) {
	shale_for_each(struct shale_section, section, &model->sections) {
		shale_id screen = model->now.sections[shale_id_row(section->id)].screen;
		if (section->workspace == workspace && screen != 0) {
			shale_view_touch(model, screen, workspace, ++model->clock);
		}
	}
}

/* A screen that no line lists has only what the user opens there. That stays, as with "any". */
static void open_on_unlisted(struct shale_model *model, shale_id id) {
	struct shale_section *section = shale_section_find(model, id);
	const struct shale_section_place *place = &model->now.sections[shale_id_row(id)];
	shale_id screen = model->now.focus_screen;
	if (screen != 0 && screen != place->screen && !place->visible &&
	    !shale_section_is_any(section) && !shale_screen_is_listed(model, screen)) {
		section->last_screen = screen;
		shale_model_update(model);
	}
}

/* The first workspace that no screen shows, if possible one without a window: what is in it could
 * be private, and the screen a projector. */
static shale_id find_hidden(const struct shale_model *model) {
	const struct shale_section *best = NULL;
	bool best_used = false;
	shale_for_each(struct shale_section, section, &model->sections) {
		bool shown = false, used = false;
		shale_for_each(struct shale_section, other, &model->sections) {
			if (other->workspace == section->workspace) {
				shown |= model->now.sections[shale_id_row(other->id)].visible;
			}
		}
		shale_for_each(struct shale_window, window, &model->windows) {
			const struct shale_section *at = shale_section_find(model, window->section);
			used |= at != NULL && at->workspace == section->workspace;
		}
		if (!shown && (best == NULL || used < best_used ||
			       (used == best_used && section->order < best->order))) {
			best = section;
			best_used = used;
		}
	}
	return best != NULL ? best->workspace : 0;
}

void shale_workspace_fill_blank(struct shale_model *model) {
	shale_id screen = model->now.focus_screen;
	if (screen != 0 && model->now.screens[shale_id_row(screen)].workspace == 0 &&
	    !shale_screen_is_listed(model, screen)) {
		shale_id workspace = find_hidden(model);
		struct shale_section *section = shale_section_find(
		    model, shale_section_find_for(model, &model->now, workspace, screen));
		if (section != NULL && shale_section_is_any(section)) {
			section->last_screen = screen; /* also when it was a guest elsewhere */
			shale_model_update(model);
		}
		shale_workspace_show(model, workspace);
	}
}

bool shale_workspace_show(struct shale_model *model, shale_id id) {
	shale_id section = shale_section_find_for(model, &model->now, id, model->now.focus_screen);
	if (id == 0 || section == 0) {
		return false;
	}
	shale_section_open(model, section);
	open_on_unlisted(model, section);
	struct shale_screen *screen =
	    shale_screen_find(model, model->now.sections[shale_id_row(section)].screen);
	if (screen == NULL) {
		return false;
	}
	shale_model_store_focus(model);
	shale_workspace_touch(model, id);
	model->focus = 0;
	screen->focused = ++model->clock;
	shale_model_update(model);
	shale_model_store_focus(model);
	return true;
}

void shale_section_open(struct shale_model *model, shale_id id) {
	struct shale_section *section = shale_section_find(model, id);
	if (section != NULL && shale_section_is_unopened(section)) {
		section->last_screen = shale_screen_find_newest(model);
		shale_model_update(model);
	}
}

shale_id shale_section_find_for(const struct shale_model *model,
				const struct shale_arrangement *arrangement, shale_id workspace,
				shale_id screen) {
	const struct shale_section *best = NULL;
	int best_rank = 0;
	shale_for_each(struct shale_section, section, &model->sections) {
		if (workspace != 0 && section->workspace != workspace) {
			continue;
		}
		const struct shale_section_place *place =
		    &arrangement->sections[shale_id_row(section->id)];
		int rank = 4;
		if (place->screen != 0 && place->screen == screen) {
			rank = 0;
		} else if (shale_section_is_unopened(section)) {
			rank = screen != 0 ? 1 : 5; /* it would open here */
		} else if (place->visible) {
			rank = 2;
		} else if (place->screen != 0) {
			rank = 3;
		}
		/* A section that is at home comes before one that is only a guest here. */
		rank = rank * (SHALE_PREFERENCES_MAX + 2) + place->preference;
		if (best == NULL || rank < best_rank ||
		    (rank == best_rank && section->order < best->order)) {
			best = section;
			best_rank = rank;
		}
	}
	return best != NULL ? best->id : 0;
}

void shale_section_touch(struct shale_model *model, shale_id id) {
	const struct shale_section *section = shale_section_find(model, id);
	if (section != NULL && model->now.sections[shale_id_row(id)].visible) {
		shale_view_touch(model, model->now.sections[shale_id_row(id)].screen,
				 section->workspace, ++model->clock);
	}
}

shale_id shale_section_find_last(const struct shale_model *model, shale_id focused) {
	const struct shale_section *now = shale_section_find(model, focused);
	shale_id last = 0;
	uint64_t newest = 0;
	shale_for_each(struct shale_view, view, &model->views) {
		shale_id section =
		    shale_section_find_for(model, &model->now, view->workspace, view->screen);
		if (view->shown > newest && section != 0 &&
		    model->now.sections[shale_id_row(section)].screen != 0 &&
		    (now == NULL || view->workspace != now->workspace)) {
			last = section;
			newest = view->shown;
		}
	}
	return last;
}

bool shale_section_set_layout(struct shale_model *model, shale_id id,
			      enum shale_section_layout layout) {
	struct shale_section *section = shale_section_find(model, id);
	if (section == NULL || section->layout == layout) {
		return false;
	}
	section->layout = layout;
	shale_model_update(model);
	return true;
}

bool shale_section_swap(struct shale_model *model, shale_id first, shale_id second) {
	struct shale_section *a = shale_section_find(model, first);
	struct shale_section *b = shale_section_find(model, second);
	if (a == NULL || b == NULL || a == b) {
		return false;
	}
	shale_section_open(model, first);
	shale_section_open(model, second);
	shale_model_store_focus(model);
	shale_id root = a->root;
	a->root = b->root;
	b->root = root;
	shale_for_each(struct shale_window, window, &model->windows) {
		if (window->section == first) {
			window->section = second;
		} else if (window->section == second) {
			window->section = first;
		}
	}
	shale_model_update(model);
	shale_model_store_focus(model);
	return true;
}
