// SPDX-License-Identifier: BSD-2-Clause
/* The config lines, and the subspaces that they give. */
#include <stdlib.h>
#include <string.h>

#include "internal.h"
#include "base/log.h"

struct shale_rule {
	bool each_external;
	int preference_count;
	char key[SHALE_NAME_SIZE], workspace[SHALE_NAME_SIZE];
	char preferences[SHALE_PREFERENCES_MAX][SHALE_NAME_SIZE];
};

static bool copy_rule(struct shale_rule *rule, const struct shale_workspace_line *line) {
	*rule = (struct shale_rule){.each_external = line->each_external};
	while (rule->preference_count < SHALE_PREFERENCES_MAX &&
	       line->preferences[rule->preference_count] != NULL) {
		int i = rule->preference_count++;
		if (!shale_text_copy(rule->preferences[i], SHALE_NAME_SIZE, line->preferences[i])) {
			return false;
		}
	}
	return shale_text_copy(rule->key, sizeof(rule->key), line->key) &&
	       shale_text_copy(rule->workspace, sizeof(rule->workspace), line->workspace) &&
	       (rule->preference_count > 0 || rule->each_external);
}

static bool copy_rules(struct shale_rule *rules, const struct shale_workspace_line *lines,
		       uint32_t count) {
	for (uint32_t i = 0; i < count; i++) {
		if (!copy_rule(&rules[i], &lines[i])) {
			return false;
		}
		for (uint32_t j = 0; j < i; j++) {
			if (strcmp(rules[j].key, rules[i].key) == 0) {
				return false;
			}
		}
	}
	return true;
}

static bool is_named(const struct shale_model *model, const struct shale_monitor *monitor) {
	for (uint32_t i = 0; i < model->rule_count; i++) {
		const struct shale_rule *rule = &model->rules[i];
		for (int j = 0; !rule->each_external && j < rule->preference_count; j++) {
			if (strcmp(rule->preferences[j], monitor->key) == 0) {
				return true;
			}
		}
	}
	return false;
}

static shale_id workspace_named(struct shale_model *model, const char *name) {
	shale_for_each(struct shale_workspace, workspace, &model->workspaces) {
		if (strcmp(workspace->name, name) == 0) {
			return workspace->id;
		}
	}
	struct shale_workspace *workspace = shale_table_add(&model->workspaces);
	if (workspace == NULL) {
		return 0;
	}
	memcpy(workspace->name, name, SHALE_NAME_SIZE);
	return workspace->id;
}

bool shale_monitor_is_listed(const struct shale_model *model, shale_id id) {
	const struct shale_monitor *monitor = shale_monitor_find(model, id);
	bool each = false;
	for (uint32_t i = 0; i < model->rule_count; i++) {
		each |= model->rules[i].each_external;
	}
	return monitor != NULL && (is_named(model, monitor) || (each && monitor->external));
}

static struct shale_subspace *find_subspace(const struct shale_model *model, const char *key,
					    shale_id own_monitor) {
	shale_for_each(struct shale_subspace, subspace, &model->subspaces) {
		if (subspace->own_monitor == own_monitor && strcmp(subspace->key, key) == 0) {
			return subspace;
		}
	}
	return NULL;
}

/* The subspace has another workspace now. Each monitor that showed the old one shows the new one.
 * On its own monitor the new one is newer, for when another subspace of the old one comes there. */
static void copy_views(struct shale_model *model, const struct shale_subspace *subspace,
		       shale_id to) {
	shale_id from = subspace->workspace;
	shale_id home = model->now.subspaces[shale_id_row(subspace->id)].monitor;
	for (uint32_t row = 0; row < model->views.count; row++) {
		struct shale_shown_workspace *view =
		    (struct shale_shown_workspace *)model->views.rows + row;
		if (view->id != 0 && view->workspace == from && view->shown > 0) {
			shale_id monitor = view->monitor;
			uint64_t shown = view->shown;
			view->shown -= monitor == home;
			shale_shown_workspace_touch(model, monitor, to, shown);
		}
	}
}

/* The subspace of a line, new or as it was. */
static void put_subspace(struct shale_model *model, const struct shale_rule *rule,
			 shale_id own_monitor, uint32_t order) {
	shale_id workspace = workspace_named(model, rule->workspace);
	struct shale_subspace *subspace = find_subspace(model, rule->key, own_monitor);
	bool is_new = subspace == NULL;
	if (is_new && workspace != 0) {
		subspace = shale_table_add(&model->subspaces);
	}
	if (workspace == 0 || subspace == NULL) {
		return;
	}
	bool was_any = shale_subspace_is_any(subspace);
	if (is_new) {
		/* With tabs until it gets its settings: those of the one it replaces stay. */
		subspace->settings = (struct shale_subspace_settings){.min_width = 80,
								      .min_height = 60,
								      .min_width_ratio = 0.1,
								      .min_height_ratio = 0.1,
								      .column_width = 0.5,
								      .tabs = true};
	}
	memcpy(subspace->key, rule->key, sizeof(subspace->key));
	memcpy(subspace->preferences, rule->preferences, sizeof(subspace->preferences));
	subspace->preference_count = rule->preference_count;
	if (!is_new && subspace->workspace != workspace) {
		copy_views(model, subspace, workspace);
	}
	subspace->workspace = workspace;
	subspace->own_monitor = own_monitor;
	subspace->order = order;
	subspace->dropped = false;
	if (!is_new && !was_any && shale_subspace_is_any(subspace)) {
		/* It is in use, so it stays where it is. */
		subspace->last_monitor = model->now.subspaces[shale_id_row(subspace->id)].monitor;
		if (subspace->last_monitor == 0) {
			subspace->last_monitor = shale_monitor_find_newest(model);
		}
	}
	if (!shale_subspace_is_any(subspace) &&
	    (was_any || shale_monitor_is_listed(model, subspace->last_monitor))) {
		subspace->last_monitor = 0;
	}
}

/* The first subspace of the same workspace, else of the workspace before it, else of all. */
static struct shale_subspace *find_heir(const struct shale_model *model,
					const struct shale_subspace *dropped) {
	const struct shale_subspace *before = NULL;
	struct shale_subspace *same = NULL, *first = NULL;
	shale_for_each(struct shale_subspace, subspace, &model->subspaces) {
		if (subspace->dropped) {
			continue;
		}
		if (subspace->workspace == dropped->workspace &&
		    (same == NULL || subspace->order < same->order)) {
			same = subspace;
		}
		if (first == NULL || subspace->order < first->order) {
			first = subspace;
		}
		if (subspace->order < dropped->order &&
		    (before == NULL || subspace->order > before->order)) {
			before = subspace;
		}
	}
	if (same != NULL || before == NULL) {
		return same != NULL ? same : first;
	}
	first = NULL;
	shale_for_each(struct shale_subspace, subspace, &model->subspaces) {
		if (!subspace->dropped && subspace->workspace == before->workspace &&
		    (first == NULL || subspace->order < first->order)) {
			first = subspace;
		}
	}
	return first;
}

/* A monitor that showed the old workspace shows the one that got its windows. */
static void move_views(struct shale_model *model, shale_id from, shale_id to) {
	shale_for_each(struct shale_shown_workspace, view, &model->views) {
		if (view->workspace != from) {
			continue;
		}
		struct shale_shown_workspace *known = NULL;
		shale_for_each(struct shale_shown_workspace, other, &model->views) {
			if (other->monitor == view->monitor && other->workspace == to) {
				known = other;
			}
		}
		if (known == NULL) {
			view->workspace = to;
			continue;
		}
		if (view->shown > known->shown) {
			known->shown = view->shown;
		}
		shale_table_remove(&model->views, view->id);
	}
}

static void drop_subspace(struct shale_model *model, struct shale_subspace *subspace) {
	struct shale_subspace *heir = find_heir(model, subspace);
	bool had_cells = subspace->root != 0;
	if (heir == NULL || !shale_node_merge(model, subspace, heir)) {
		return;
	}
	bool used = heir->root != 0, moved = had_cells;
	shale_for_each(struct shale_window, window, &model->windows) {
		if (window->subspace == subspace->id) {
			window->subspace = heir->id;
			window->spot.width = shale_canvas_is_shared(model, subspace->id, heir->id)
						 ? window->spot.width
						 : 0;
			used = moved = true;
		}
	}
	/* When nothing moved, a monitor that showed it shows what it showed before. */
	if (moved && heir->workspace != subspace->workspace) {
		move_views(model, subspace->workspace, heir->workspace);
	}
	shale_table_remove(&model->subspaces, subspace->id);
	if (used) {
		shale_subspace_open(model, heir->id);
	}
	shale_model_resolve(model);
}

static void remove_unused_workspaces(struct shale_model *model) {
	shale_for_each(struct shale_workspace, workspace, &model->workspaces) {
		bool used = false;
		shale_for_each(struct shale_subspace, subspace, &model->subspaces) {
			used |= subspace->workspace == workspace->id;
		}
		if (used) {
			continue;
		}
		shale_for_each(struct shale_shown_workspace, view, &model->views) {
			if (view->workspace == workspace->id) {
				shale_table_remove(&model->views, view->id);
			}
		}
		shale_table_remove(&model->workspaces, workspace->id);
	}
}

void shale_workspace_lines_apply(struct shale_model *model) {
	shale_for_each(struct shale_subspace, subspace, &model->subspaces) {
		subspace->dropped = true;
	}
	for (uint32_t i = 0; i < model->rule_count; i++) {
		const struct shale_rule *rule = &model->rules[i];
		uint32_t order = i * SHALE_ROWS_MAX;
		if (!rule->each_external) {
			put_subspace(model, rule, 0, order);
			continue;
		}
		shale_for_each(struct shale_monitor, monitor, &model->monitors) {
			if (monitor->external && !is_named(model, monitor)) {
				put_subspace(model, rule, monitor->id,
					     order + shale_id_row(monitor->id));
			}
		}
	}
	/* A merge reads the boxes of the new subspaces. */
	shale_model_resolve(model);
	shale_for_each(struct shale_subspace, subspace, &model->subspaces) {
		if (subspace->dropped) {
			drop_subspace(model, subspace);
		}
	}
	remove_unused_workspaces(model);
	shale_model_resolve(model);
	shale_tabs_end(model);
}

bool shale_model_configure(struct shale_model *model, const struct shale_workspace_line *rules,
			   uint32_t count) {
	if (count == 0 || !shale_table_has_room(&model->workspaces, count) ||
	    !shale_table_has_room(&model->subspaces, count)) {
		return false;
	}
	struct shale_rule *copies = shale_xcalloc(count, sizeof(*copies));
	if (!copy_rules(copies, rules, count)) {
		free(copies);
		return false;
	}
	free(model->rules);
	model->rules = copies;
	model->rule_count = count;
	shale_workspace_lines_apply(model);
	return true;
}
