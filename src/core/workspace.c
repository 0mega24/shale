// SPDX-License-Identifier: BSD-2-Clause
/* Workspaces and their sections. */
#include <string.h>

#include "internal.h"

shale_id shale_workspace_add(struct shale_model *model, const char *name) {
	char copy[SHALE_NAME_SIZE];
	if (!shale_text_copy(copy, sizeof(copy), name)) {
		return 0;
	}
	shale_for_each(struct shale_workspace, other, &model->workspaces) {
		if (strcmp(other->name, copy) == 0) {
			return 0;
		}
	}
	struct shale_workspace *workspace = shale_table_add(&model->workspaces);
	if (workspace == NULL) {
		return 0;
	}
	memcpy(workspace->name, copy, sizeof(copy));
	shale_id id = workspace->id;
	shale_model_update(model);
	return id;
}

static void touch_view(struct shale_model *model, shale_id screen, shale_id workspace) {
	model->clock++;
	shale_for_each(struct shale_view, view, &model->views) {
		if (view->screen == screen && view->workspace == workspace) {
			view->shown = model->clock;
			return;
		}
	}
	struct shale_view *view = shale_table_add(&model->views);
	if (view != NULL) {
		view->screen = screen;
		view->workspace = workspace;
		view->shown = model->clock;
	}
}

void shale_workspace_touch(struct shale_model *model, shale_id workspace) {
	shale_for_each(struct shale_section, section, &model->sections) {
		shale_id screen = model->now.sections[shale_id_row(section->id)].screen;
		if (section->workspace == workspace && screen != 0) {
			touch_view(model, screen, workspace);
		}
	}
}

bool shale_workspace_show(struct shale_model *model, shale_id id) {
	shale_id section = shale_section_find_for(model, &model->now, id, model->now.focus_screen);
	if (id == 0 || section == 0) {
		return false;
	}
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

shale_id shale_section_add(struct shale_model *model, shale_id workspace,
			   const char *const *preferences, int preference_count) {
	char copy[SHALE_PREFERENCES_MAX][SHALE_NAME_SIZE] = {{0}};
	if (shale_workspace_find(model, workspace) == NULL || preference_count < 1 ||
	    preference_count > SHALE_PREFERENCES_MAX) {
		return 0;
	}
	for (int i = 0; i < preference_count; i++) {
		if (!shale_text_copy(copy[i], sizeof(copy[i]), preferences[i])) {
			return 0;
		}
	}
	struct shale_section *section = shale_table_add(&model->sections);
	if (section == NULL) {
		return 0;
	}
	section->workspace = workspace;
	section->preference_count = preference_count;
	memcpy(section->preferences, copy, sizeof(copy));
	shale_id id = section->id;
	shale_model_update(model);
	return id;
}

shale_id shale_section_find_for(const struct shale_model *model,
				const struct shale_arrangement *arrangement, shale_id workspace,
				shale_id screen) {
	shale_id best = 0;
	int best_rank = 0;
	shale_for_each(struct shale_section, section, &model->sections) {
		if (workspace != 0 && section->workspace != workspace) {
			continue;
		}
		const struct shale_section_place *place =
		    &arrangement->sections[shale_id_row(section->id)];
		int rank = 3;
		if (place->screen != 0 && place->screen == screen) {
			rank = 0;
		} else if (place->visible) {
			rank = 1;
		} else if (place->screen != 0) {
			rank = 2;
		}
		/* A section that is at home comes before one that is only a guest here. */
		rank = rank * SHALE_PREFERENCES_MAX + place->preference;
		if (best == 0 || rank < best_rank) {
			best = section->id;
			best_rank = rank;
		}
	}
	return best;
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
