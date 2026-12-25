// SPDX-License-Identifier: BSD-2-Clause
#include <stdlib.h>
#include <string.h>

#include "internal.h"
#include "base/log.h"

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
	    .monitors.row_size = sizeof(struct shale_monitor),
	    .views.row_size = sizeof(struct shale_shown_workspace),
	    .workspaces.row_size = sizeof(struct shale_workspace),
	    .subspaces.row_size = sizeof(struct shale_subspace),
	    .windows.row_size = sizeof(struct shale_window),
	    .nodes.row_size = sizeof(struct shale_node),
	    .nodes.kind = SHALE_KIND_NODE,
	    .split_ratio = 0.5,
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

void shale_model_set_arrange(struct shale_model *model, shale_arrange_fn arrange, void *data) {
	model->arrange = arrange;
	model->arrange_data = data;
	shale_model_update(model);
}

static struct shale_table copy_table(const struct shale_table *table) {
	struct shale_table copy = *table;
	copy.capacity = table->count;
	copy.rows = shale_xcalloc(table->count, table->row_size);
	copy.generations = shale_xcalloc(table->count, sizeof(*copy.generations));
	if (table->count > 0) {
		memcpy(copy.rows, table->rows, table->count * table->row_size);
		memcpy(copy.generations, table->generations,
		       table->count * sizeof(*copy.generations));
	}
	return copy;
}

/* Opens the window in a copy, so that the answer is the box that it gets. */
bool shale_subspace_find_next_box(const struct shale_model *model, shale_id id,
				  struct shale_box *box) {
	struct shale_model copy = *model;
	copy.monitors = copy_table(&model->monitors);
	copy.views = copy_table(&model->views);
	copy.workspaces = copy_table(&model->workspaces);
	copy.subspaces = copy_table(&model->subspaces);
	copy.windows = copy_table(&model->windows);
	copy.nodes = copy_table(&model->nodes);
	copy.rules = NULL;
	copy.rule_count = 0;
	copy.now = (struct shale_arrangement){0};
	shale_model_resolve(&copy);
	shale_id window =
	    shale_window_open(&copy, (struct shale_opening){.subspace = id, .leaves_focus = true});
	const struct shale_window *opened = shale_window_find(&copy, window);
	bool tiled = opened != NULL && opened->state == SHALE_WINDOW_TILED;
	if (tiled) {
		*box = copy.now.windows[shale_id_row(window)].box;
	}
	shale_model_finish(&copy);
	return tiled;
}

void shale_model_resolve(struct shale_model *model) {
	shale_tabs_pick(model);
	shale_arrangement_resolve(model, &model->now);
	if (shale_canvas_settle(model)) {
		shale_tabs_pick(model); /* the hidden ones have the new spot too */
		shale_arrangement_resolve(model, &model->now);
	}
}

void shale_model_update(struct shale_model *model) {
	shale_model_resolve(model);
	if (shale_canvas_join(model)) {
		shale_model_resolve(model);
	}
	shale_columns_store(model);
	shale_canvas_store(model);
}

bool shale_model_take_monitors(struct shale_model *model) {
	const bool joined = shale_canvas_unite(model);
	if (joined) {
		shale_model_resolve(model);
	}
	return joined;
}

void shale_model_take_settings(struct shale_model *model) {
	shale_model_update(model);
	shale_tabs_end(model);
}

void shale_model_store_focus(struct shale_model *model) {
	struct shale_monitor *monitor = shale_monitor_find(model, model->now.focus_monitor);
	if (monitor == NULL) {
		return;
	}
	monitor->focused = ++model->clock;
	shale_subspace_touch(model, model->now.focus_subspace);
	struct shale_window *window = shale_window_find(model, model->now.focus);
	/* The user did not choose it, so it is not the last used one of its own workspace. */
	if (window != NULL && model->focus != window->id &&
	    shale_window_is_guest(window, &model->now)) {
		window = NULL;
	}
	shale_id focus = window != NULL ? window->id : 0;
	model->focus_covered = model->focus_covered && model->focus == focus;
	model->focus = focus;
	/* A scratchpad window shows over it and goes again. */
	bool leaves_empty = window == NULL || window->state == SHALE_WINDOW_SCRATCHPAD;
	model->focus_empty = model->focus_empty && leaves_empty &&
			     model->focus_subspace == model->now.focus_subspace;
	model->focus_subspace = model->now.focus_subspace;
	if (window != NULL) {
		shale_span_pass_rest(model, window);
		window->focused = ++model->clock;
	}
	shale_model_update(model); /* what is newest can decide what is in front */
}
