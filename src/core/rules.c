// SPDX-License-Identifier: BSD-2-Clause
/* The config lines, and the sections that they give. */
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

static bool copy_rule(struct shale_rule *rule, const struct shale_section_rule *line) {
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

static bool copy_rules(struct shale_rule *rules, const struct shale_section_rule *lines,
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

static bool is_named(const struct shale_model *model, const struct shale_screen *screen) {
	for (uint32_t i = 0; i < model->rule_count; i++) {
		const struct shale_rule *rule = &model->rules[i];
		for (int j = 0; !rule->each_external && j < rule->preference_count; j++) {
			if (strcmp(rule->preferences[j], screen->name) == 0) {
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

bool shale_screen_is_listed(const struct shale_model *model, shale_id id) {
	const struct shale_screen *screen = shale_screen_find(model, id);
	bool each = false;
	for (uint32_t i = 0; i < model->rule_count; i++) {
		each |= model->rules[i].each_external;
	}
	return screen != NULL && (is_named(model, screen) || (each && screen->external));
}

static struct shale_section *find_section(const struct shale_model *model, const char *key,
					  shale_id own_screen) {
	shale_for_each(struct shale_section, section, &model->sections) {
		if (section->own_screen == own_screen && strcmp(section->key, key) == 0) {
			return section;
		}
	}
	return NULL;
}

/* The section has another workspace now. Each screen that showed the old one shows the new one. On
 * its own screen the new one is newer, for when another section of the old one comes there. */
static void copy_views(struct shale_model *model, const struct shale_section *section,
		       shale_id to) {
	shale_id from = section->workspace;
	shale_id home = model->now.sections[shale_id_row(section->id)].screen;
	for (uint32_t row = 0; row < model->views.count; row++) {
		struct shale_view *view = (struct shale_view *)model->views.rows + row;
		if (view->id != 0 && view->workspace == from && view->shown > 0) {
			shale_id screen = view->screen;
			uint64_t shown = view->shown;
			view->shown -= screen == home;
			shale_view_touch(model, screen, to, shown);
		}
	}
}

/* The section of a line, new or as it was. */
static void put_section(struct shale_model *model, const struct shale_rule *rule,
			shale_id own_screen, uint32_t order) {
	shale_id workspace = workspace_named(model, rule->workspace);
	struct shale_section *section = find_section(model, rule->key, own_screen);
	bool is_new = section == NULL;
	if (is_new && workspace != 0) {
		section = shale_table_add(&model->sections);
	}
	if (workspace == 0 || section == NULL) {
		return;
	}
	bool was_any = shale_section_is_any(section);
	memcpy(section->key, rule->key, sizeof(section->key));
	memcpy(section->preferences, rule->preferences, sizeof(section->preferences));
	section->preference_count = rule->preference_count;
	if (!is_new && section->workspace != workspace) {
		copy_views(model, section, workspace);
	}
	section->workspace = workspace;
	section->own_screen = own_screen;
	section->order = order;
	section->dropped = false;
	if (!is_new && !was_any && shale_section_is_any(section)) {
		/* It is in use, so it stays where it is. */
		section->last_screen = model->now.sections[shale_id_row(section->id)].screen;
		if (section->last_screen == 0) {
			section->last_screen = shale_screen_find_newest(model);
		}
	}
	if (!shale_section_is_any(section) &&
	    (was_any || shale_screen_is_listed(model, section->last_screen))) {
		section->last_screen = 0;
	}
}

/* The first section of the same workspace, else of the workspace before it, else of all. */
static struct shale_section *find_heir(const struct shale_model *model,
				       const struct shale_section *dropped) {
	const struct shale_section *before = NULL;
	struct shale_section *same = NULL, *first = NULL;
	shale_for_each(struct shale_section, section, &model->sections) {
		if (section->dropped) {
			continue;
		}
		if (section->workspace == dropped->workspace &&
		    (same == NULL || section->order < same->order)) {
			same = section;
		}
		if (first == NULL || section->order < first->order) {
			first = section;
		}
		if (section->order < dropped->order &&
		    (before == NULL || section->order > before->order)) {
			before = section;
		}
	}
	if (same != NULL || before == NULL) {
		return same != NULL ? same : first;
	}
	first = NULL;
	shale_for_each(struct shale_section, section, &model->sections) {
		if (!section->dropped && section->workspace == before->workspace &&
		    (first == NULL || section->order < first->order)) {
			first = section;
		}
	}
	return first;
}

/* A screen that showed the old workspace shows the one that got its windows. */
static void move_views(struct shale_model *model, shale_id from, shale_id to) {
	shale_for_each(struct shale_view, view, &model->views) {
		if (view->workspace != from) {
			continue;
		}
		struct shale_view *known = NULL;
		shale_for_each(struct shale_view, other, &model->views) {
			if (other->screen == view->screen && other->workspace == to) {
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

static void drop_section(struct shale_model *model, struct shale_section *section) {
	struct shale_section *heir = find_heir(model, section);
	bool had_cells = section->root != 0;
	if (heir == NULL || !shale_node_merge(model, section, heir)) {
		return;
	}
	bool used = heir->root != 0, moved = had_cells;
	shale_for_each(struct shale_window, window, &model->windows) {
		if (window->section == section->id) {
			window->section = heir->id;
			used = moved = true;
		}
	}
	/* When nothing moved, a screen that showed it shows what it showed before. */
	if (moved && heir->workspace != section->workspace) {
		move_views(model, section->workspace, heir->workspace);
	}
	shale_table_remove(&model->sections, section->id);
	if (used) {
		shale_section_open(model, heir->id);
	}
	shale_model_update(model);
}

static void remove_unused_workspaces(struct shale_model *model) {
	shale_for_each(struct shale_workspace, workspace, &model->workspaces) {
		bool used = false;
		shale_for_each(struct shale_section, section, &model->sections) {
			used |= section->workspace == workspace->id;
		}
		if (used) {
			continue;
		}
		shale_for_each(struct shale_view, view, &model->views) {
			if (view->workspace == workspace->id) {
				shale_table_remove(&model->views, view->id);
			}
		}
		shale_table_remove(&model->workspaces, workspace->id);
	}
}

void shale_rules_apply(struct shale_model *model) {
	shale_for_each(struct shale_section, section, &model->sections) {
		section->dropped = true;
	}
	for (uint32_t i = 0; i < model->rule_count; i++) {
		const struct shale_rule *rule = &model->rules[i];
		uint32_t order = i * SHALE_ROWS_MAX;
		if (!rule->each_external) {
			put_section(model, rule, 0, order);
			continue;
		}
		shale_for_each(struct shale_screen, screen, &model->screens) {
			if (screen->external && !is_named(model, screen)) {
				put_section(model, rule, screen->id,
					    order + shale_id_row(screen->id));
			}
		}
	}
	/* A merge reads the boxes of the new sections. */
	shale_model_update(model);
	shale_for_each(struct shale_section, section, &model->sections) {
		if (section->dropped) {
			drop_section(model, section);
		}
	}
	remove_unused_workspaces(model);
	shale_model_update(model);
}

bool shale_model_configure(struct shale_model *model, const struct shale_section_rule *rules,
			   uint32_t count) {
	if (count == 0 || !shale_table_has_room(&model->workspaces, count) ||
	    !shale_table_has_room(&model->sections, count)) {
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
	shale_rules_apply(model);
	return true;
}
