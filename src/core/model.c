// SPDX-License-Identifier: BSD-2-Clause
#include <stdlib.h>
#include <string.h>

#include "internal.h"

bool shale_text_copy(char *target, size_t size, const char *text) {
	size_t length = text != NULL ? strlen(text) : 0;
	if (length == 0 || length >= size) {
		return false;
	}
	memset(target, 0, size);
	memcpy(target, text, length + 1);
	return true;
}

void shale_model_init(struct shale_model *model) {
	*model = (struct shale_model){
	    .monitors.row_size = sizeof(struct shale_core_monitor),
	    .views.row_size = sizeof(struct shale_view),
	    .workspaces.row_size = sizeof(struct shale_workspace),
	    .subspaces.row_size = sizeof(struct shale_core_subspace),
	    .windows.row_size = sizeof(struct shale_window),
	    .nodes.row_size = sizeof(struct shale_core_node),
	    .layout = {.min_width = 80,
		       .min_height = 60,
		       .min_ratio = 0.1,
		       .split_ratio = 0.5,
		       .floating_width = 0.5,
		       .floating_height = 0.6,
		       .scratch_width = 0.5,
		       .scratch_height = 0.5},
	};
}

void shale_model_finish(struct shale_model *model) {
	struct shale_table *tables[] = {&model->monitors,  &model->views,   &model->workspaces,
					&model->subspaces, &model->windows, &model->nodes};
	for (size_t i = 0; i < sizeof(tables) / sizeof(tables[0]); i++) {
		free(tables[i]->rows);
		free(tables[i]->generations);
	}
	free(model->rules);
	shale_arrangement_finish(&model->now);
	*model = (struct shale_model){0};
}

void shale_model_update(struct shale_model *model) {
	shale_arrangement_resolve(model, &model->now);
}

void shale_model_store_focus(struct shale_model *model) {
	struct shale_core_monitor *monitor =
	    shale_core_monitor_find(model, model->now.focus_monitor);
	if (monitor == NULL) {
		return;
	}
	monitor->focused = ++model->clock;
	model->focus_covered = model->focus_covered && model->focus == model->now.focus;
	model->focus = model->now.focus;
	struct shale_window *window = shale_window_find(model, model->focus);
	if (window != NULL) {
		window->focused = ++model->clock;
	}
}
