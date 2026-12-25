// SPDX-License-Identifier: BSD-2-Clause
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "lua_internal.h"

static const struct lua_pending_config *find_config(const struct shale_lua_pending *set,
						    const char *scope, const char *key) {
	const struct lua_pending_config *c;
	wl_list_for_each_reverse(c, &set->configs, link) {
		if (strcmp(c->key, key) == 0 && strcmp(c->scope_name, scope) == 0) {
			return c;
		}
	}
	return NULL;
}

/* The last load had this line too. */
static bool is_live_config(const struct shale_lua_pending *pending,
			   const struct lua_pending_config *c) {
	const struct lua_pending_config *live = find_config(pending->live, c->scope_name, c->key);
	return live != NULL && strcmp(live->value, c->value) == 0;
}

void shale_lua_keep_config(struct shale_lua_pending *pending, const struct lua_pending_keep *keep) {
	const struct lua_pending_config *live = find_config(pending->live, keep->scope, keep->name);
	if (live != NULL && find_config(pending, keep->scope, keep->name) == NULL) {
		struct lua_pending_config kept = *live;
		kept.where[0] = '\0';
		STAGE(pending, &pending->configs, kept);
	}
}

/* All live settings of the device in keep->name. */
void shale_lua_keep_input(struct shale_lua_pending *pending, const struct lua_pending_keep *keep) {
	const struct lua_pending_config *live;
	wl_list_for_each(live, &pending->live->configs, link) {
		if (live->scope_kind == PENDING_CONFIG_DEVICE &&
		    strcmp(live->scope_name + strlen("device:"), keep->name) == 0) {
			struct lua_pending_keep one = {0};
			SHALE_STR_COPY(one.scope, live->scope_name);
			SHALE_STR_COPY(one.name, live->key);
			shale_lua_keep_config(pending, &one);
		}
	}
}

/* The value a key has after this reload: that of a new line, else the live one, which a command can
 * have set, else the built-in default when the file drops its line. Sets *where for a line. */
static const char *candidate_value(struct shale_lua_pending *pending, const char *scope,
				   const char *key, const char **where) {
	const struct lua_pending_config *c = find_config(pending, scope, key);
	char stored[SHALE_SCOPED_KEY_SIZE];
	snprintf(stored, sizeof(stored), "%s%s%s", scope, scope[0] != '\0' ? ":" : "", key);
	if (c != NULL) {
		*where = c->where;
		if (!is_live_config(pending, c)) {
			return c->value;
		}
	}
	struct shale_config_entry *e;
	wl_list_for_each(e, &pending->server->config.entries, link) {
		if (strcmp(e->key, stored) == 0) {
			if (c == NULL && e->from_lua) {
				return shale_config_default(stored);
			}
			return e->value;
		}
	}
	return NULL;
}

struct input_candidate {
	struct shale_lua_pending *pending;
	const char *scope; /* "device:" and the device, or empty */
	const char *where; /* the last staged input or keyboard write */
};

static const char *input_candidate_value(void *ctx, const char *key) {
	struct input_candidate *candidate = ctx;
	const char *value =
	    candidate->scope[0] != '\0'
		? candidate_value(candidate->pending, candidate->scope, key, &candidate->where)
		: NULL;
	return value != NULL ? value
			     : candidate_value(candidate->pending, "", key, &candidate->where);
}

/* The keymap keys make one keymap, so they are checked and skipped together. */
static bool sets_keymap(const struct lua_pending_config *c, const char *scope) {
	return strcmp(c->scope_name, scope) == 0 && shale_config_is_keymap_key(c->key);
}

/* Keymap settings apply after the old Lua state is gone, so check the new set first, with the
 * same checks as shale_input_apply_keyboard. A set that does not compile keeps the live one. */
static void check_keymap(struct shale_lua_pending *pending, const char *scope) {
	bool sets = false;
	struct lua_pending_config *c, *tmp;
	wl_list_for_each(c, &pending->configs, link) {
		sets |= sets_keymap(c, scope);
	}
	struct input_candidate candidate = {pending, scope, ""};
	if (!sets || shale_input_settings_valid(input_candidate_value, &candidate)) {
		return;
	}
	const char *layout = input_candidate_value(&candidate, "keyboard.layout");
	char err[768];
	if (scope[0] != '\0') {
		snprintf(err, sizeof(err),
			 "%sthe keyboard settings of '%s' do not produce a valid keymap "
			 "(layout '%s')",
			 candidate.where, scope + strlen("device:"), layout != NULL ? layout : "");
	} else {
		snprintf(err, sizeof(err), "%skeyboard settings are invalid (layout '%s')",
			 candidate.where, layout != NULL ? layout : "");
	}
	shale_lua_report_error(pending, err);
	wl_list_for_each_safe(c, tmp, &pending->configs, link) {
		if (sets_keymap(c, scope)) {
			wl_list_remove(&c->link);
			free(c);
		}
	}
	for (size_t i = 0; i < SHALE_KEYMAP_KEYS; i++) {
		struct lua_pending_keep keep = {0};
		SHALE_STR_COPY(keep.scope, scope);
		SHALE_STR_COPY(keep.name, shale_keymap_keys[i]);
		shale_lua_keep_config(pending, &keep);
	}
}

/* All keyboards first: a device takes from them what it does not set. */
static void check_keymaps(struct shale_lua_pending *pending) {
	check_keymap(pending, "");
	size_t count = (size_t)wl_list_length(&pending->configs), devices = 0;
	char (*scopes)[SHALE_MONITOR_IDENTITY_SIZE] = shale_xcalloc(count + 1, sizeof(*scopes));
	const struct lua_pending_config *c;
	wl_list_for_each(c, &pending->configs, link) {
		if (c->scope_kind == PENDING_CONFIG_DEVICE && shale_config_is_keymap_key(c->key) &&
		    (devices == 0 || strcmp(scopes[devices - 1], c->scope_name) != 0)) {
			SHALE_STR_COPY(scopes[devices], c->scope_name);
			devices++;
		}
	}
	for (size_t i = 0; i < devices; i++) {
		check_keymap(pending, scopes[i]);
	}
	free(scopes);
}

/* An item starts with its link, so a link is an item. */
struct item_pair {
	const void *a, *b;
};
typedef bool (*same_fn)(struct item_pair pair);

static bool same_bind_keys(struct item_pair pair) {
	const struct lua_pending_bind *x = pair.a, *y = pair.b;
	return strcmp(x->combo, y->combo) == 0;
}

static bool same_config_key(struct item_pair pair) {
	const struct lua_pending_config *x = pair.a, *y = pair.b;
	return strcmp(x->key, y->key) == 0 && strcmp(x->scope_name, y->scope_name) == 0;
}

static bool same_monitor_field(struct item_pair pair) {
	const struct lua_pending_monitor *x = pair.a, *y = pair.b;
	return x->field == y->field && strcmp(x->identity, y->identity) == 0;
}

static bool same_rule(struct item_pair pair) {
	const struct lua_pending_rule *x = pair.a, *y = pair.b;
	return strcmp(x->pattern, y->pattern) == 0 && strcmp(x->options, y->options) == 0;
}

static bool same_items(const struct wl_list *a, const struct wl_list *b, same_fn same) {
	const struct wl_list *x = a->next, *y = b->next;
	while (x != a && y != b && same((struct item_pair){x, y})) {
		x = x->next;
		y = y->next;
	}
	return x == a && y == b;
}

/* The last of the items that are the same stays. */
static void drop_older(struct wl_list *list, same_fn same) {
	struct wl_list *link, *next;
	for (link = list->next; link != list; link = next) {
		next = link->next;
		struct wl_list *later = next;
		while (later != list && !same((struct item_pair){link, later})) {
			later = later->next;
		}
		if (later != list) {
			wl_list_remove(link);
			free(link);
		}
	}
}

/* Not while the file runs: a module that fails takes its values back. */
static void drop_replaced(struct shale_lua_pending *pending) {
	drop_older(&pending->binds, same_bind_keys);
	drop_older(&pending->configs, same_config_key);
	drop_older(&pending->monitors, same_monitor_field);
}

/* The last idle() of the file, or the live one when it has a bad entry. */
static void resolve_idle(struct shale_lua_pending *pending) {
	struct lua_pending_idle idle = {0};
	const struct lua_pending_idle *i;
	wl_list_for_each(i, &pending->idles, link) {
		idle = *i;
	}
	if (idle.bad) {
		wl_list_for_each(i, &pending->live->idles, link) {
			if (i->count > 0) {
				idle = *i;
			}
		}
	}
	idle.bad = false;
	shale_lua_drop_items(&pending->idles, -1);
	STAGE(pending, &pending->idles, idle);
}

/* The work that needs the whole file: live values for skipped items, and the keymap. */
void shale_lua_resolve_pending(struct shale_lua_pending *pending) {
	drop_replaced(pending);
	struct lua_pending_keep *k;
	wl_list_for_each(k, &pending->keeps, link) {
		k->fn(pending, k);
	}
	shale_lua_keep_rules(pending);
	check_keymaps(pending);
	resolve_idle(pending);
	shale_lua_check_layouts(pending);
	shale_lua_check_animations(pending);
	shale_lua_warn_unknown_monitors(pending);
}

/* Stages the live settings of the output in place of the ones that the backend refused. */
static void keep_live_output(struct shale_lua_pending *pending, struct shale_output *output) {
	char identity[SHALE_MONITOR_IDENTITY_SIZE];
	shale_output_identity_string(output->wlr_output, identity, sizeof(identity));
	struct lua_pending_monitor *mp, *tmp;
	wl_list_for_each_safe(mp, tmp, &pending->monitors, link) {
		if (mp->field != MONITOR_NAME && strcmp(mp->identity, identity) == 0) {
			wl_list_remove(&mp->link);
			free(mp);
		}
	}
	for (int field = 0; field < MONITOR_NAME; field++) {
		struct lua_pending_keep keep = {0};
		SHALE_STR_COPY(keep.scope, identity);
		SHALE_STR_COPY(keep.name, shale_lua_monitor_fields[field]);
		shale_lua_keep_monitor_field(pending, &keep);
	}
}

static bool is_live_monitor(const struct shale_lua_pending *pending,
			    const struct lua_pending_monitor *m) {
	const struct lua_pending_monitor *live =
	    shale_lua_find_monitor(pending->live, m->identity, m->field);
	return live != NULL && strcmp(live->name, m->name) == 0 &&
	       shale_output_config_same(&live->config, &m->config);
}

/* The changed and the dropped fields of the output. Returns false when there are none. */
static bool changed_output(struct shale_lua_pending *pending, struct shale_output *output,
			   struct shale_output_config *config) {
	char identity[SHALE_MONITOR_IDENTITY_SIZE];
	shale_output_identity_string(output->wlr_output, identity, sizeof(identity));
	bool changed = false;
	const struct lua_pending_monitor *m;
	wl_list_for_each(m, &pending->monitors, link) {
		if (strcmp(m->identity, identity) == 0 && !is_live_monitor(pending, m)) {
			changed |= shale_output_config_merge(config, &m->config);
		}
	}
	wl_list_for_each(m, &pending->live->monitors, link) {
		if (strcmp(m->identity, identity) == 0 &&
		    shale_lua_find_monitor(pending, identity, m->field) == NULL) {
			changed |= shale_output_config_drop(output, &m->config, config);
		}
	}
	if (config->has_enabled && config->enabled && !shale_output_in_use(output)) {
		/* An output that is disabled took none of its fields. */
		wl_list_for_each(m, &pending->monitors, link) {
			if (strcmp(m->identity, identity) == 0) {
				shale_output_config_merge(config, &m->config);
			}
		}
	}
	return changed;
}

/* One commit for the changed fields of all outputs. If the backend refuses it, every output stays
 * as it is; the names and scoped settings still apply. */
static void apply_outputs(struct shale_lua_pending *pending) {
	struct shale_server *server = pending->server;
	size_t output_count = wl_list_length(&server->outputs);
	struct shale_output **outputs =
	    (struct shale_output **)shale_xcalloc(output_count, sizeof(*outputs));
	struct shale_output_config *configs = shale_xcalloc(output_count, sizeof(*configs));
	size_t count = 0;
	struct shale_output *output;
	wl_list_for_each(output, &server->outputs, link) {
		if (changed_output(pending, output, &configs[count])) {
			outputs[count++] = output;
		}
	}
	char err[256];
	if (!shale_output_configure_many(server, outputs, configs, count, err, sizeof(err))) {
		char text[300];
		snprintf(text, sizeof(text), "monitor(): %s", err);
		shale_lua_report_error(pending, text);
		for (size_t i = 0; i < count; i++) {
			keep_live_output(pending, outputs[i]);
		}
	}
	free(configs);
	free((void *)outputs);
}

struct monitor_name {
	const char *identity;
	const char *now;
	const char *connector;
};

/* A changed name of the file, the connector for a dropped one, or NULL to keep the name. */
static const char *changed_name(const struct shale_lua_pending *pending, struct monitor_name name) {
	const struct lua_pending_monitor *want =
	    shale_lua_find_monitor(pending, name.identity, MONITOR_NAME);
	const struct lua_pending_monitor *live =
	    shale_lua_find_monitor(pending->live, name.identity, MONITOR_NAME);
	if (want != NULL && !is_live_monitor(pending, want)) {
		return want->name;
	}
	if (want == NULL && live != NULL && strcmp(live->name, name.now) == 0) {
		return name.connector;
	}
	return NULL;
}

static void apply_monitors(struct shale_lua_pending *pending) {
	struct shale_server *server = pending->server;
	struct shale_output *output;
	wl_list_for_each(output, &server->outputs, link) {
		if (output->monitor != 0) {
			output->name[0] = '\0'; /* set again only while it is off or a mirror */
		}
	}
	apply_outputs(pending);
	wl_list_for_each(output, &server->outputs, link) {
		if (output->monitor != 0 && output->name[0] != '\0') {
			/* This reload turned it on. */
			shale_lua_take_monitor_lines(pending, output);
		} else if (output->monitor == 0) {
			char identity[SHALE_MONITOR_IDENTITY_SIZE];
			shale_output_identity_string(output->wlr_output, identity,
						     sizeof(identity));
			const char *name =
			    changed_name(pending, (struct monitor_name){identity, output->name,
									output->wlr_output->name});
			if (name != NULL) {
				snprintf(output->name, sizeof(output->name), "%s", name);
			}
		}
	}
	shale_for_each(struct shale_monitor, monitor, &server->model.monitors) {
		/* Also one that is away: config_for and workspace() see the new name. */
		const char *name = changed_name(
		    pending, (struct monitor_name){monitor->identity, shale_monitor_name(monitor),
						   monitor->connector});
		if (name != NULL) {
			shale_monitor_rename(server, monitor->id, name);
		}
	}
}

static bool same_bind_options(const struct shale_bind_options *old,
			      const struct shale_bind_options *now) {
	return old->repeat_delay_ms == now->repeat_delay_ms &&
	       old->repeat_interval_ms == now->repeat_interval_ms &&
	       old->while_locked == now->while_locked && strcmp(old->label, now->label) == 0;
}

/* Two functions count as the same: Lua can not compare those of two loads. */
static bool same_bind(const struct lua_pending_bind *old, const struct lua_pending_bind *b) {
	if (old == NULL || !same_bind_options(&old->options, &b->options)) {
		return false;
	}
	if (old->function != 0 || b->function != 0) {
		return old->function != 0 && b->function != 0;
	}
	return memcmp(old->argv, b->argv, sizeof(b->argv)) == 0;
}

/* The state of the old functions ends with this reload. */
static void take_function(struct shale_binding *live, const struct lua_pending_bind *b) {
	live->lua_function = b->function;
	memcpy(live->command_argv, b->argv, sizeof(b->argv));
}

/* A bind that did not change keeps its memory, so a chain or a repeat that uses it goes on, and so
 * does what a command bound to its keys. */
static void apply_binds(struct shale_lua_pending *pending) {
	struct shale_server *server = pending->server;
	struct shale_binding *live, *tmp;
	wl_list_for_each_safe(live, tmp, &server->binds.bindings, link) {
		if (live->from_lua && shale_lua_find_bind(pending, live->combo) == NULL) {
			shale_bindings_remove(server, live->combo);
		}
	}
	struct lua_pending_bind *b;
	wl_list_for_each(b, &pending->binds, link) {
		live = shale_bindings_find(server, b->combo);
		const struct lua_pending_bind *old = shale_lua_find_bind(pending->live, b->combo);
		if (same_bind(old, b)) {
			if (live != NULL && live->from_lua) { /* the order of the file */
				take_function(live, b);
				wl_list_remove(&live->link);
				wl_list_insert(server->binds.bindings.prev, &live->link);
			}
			continue;
		}
		char *argv[SHALE_MAX_BIND_ARGS];
		for (int i = 0; i < b->argc; i++) {
			argv[i] = b->argv[i];
		}
		char err[256];
		if (!shale_bindings_add_lua(server, b->combo, argv, b->argc, err, sizeof(err))) {
			shale_log_error("config_lua: bind('%s', ...) rejected: %s", b->combo, err);
			continue;
		}
		live = shale_bindings_find(server, b->combo);
		take_function(live, b);
		live->options = b->options;
	}
}

static bool apply_rules(struct shale_lua_pending *pending) {
	if (same_items(&pending->live->rules, &pending->rules, same_rule)) {
		return false;
	}
	shale_rule_remove_lua_owned(pending->server);
	struct lua_pending_rule *r;
	wl_list_for_each(r, &pending->rules, link) {
		shale_rule_add_lua(pending->server, r->pattern, r->options);
	}
	return true;
}

/* The key of the line in the live store, or "" when its scope is nothing that exists. */
static void stored_key(struct shale_lua_pending *pending, const struct lua_pending_config *c,
		       char out[SHALE_SCOPED_KEY_SIZE]) {
	const char *scope = shale_lua_config_scope(pending, c);
	out[0] = '\0';
	if (c->scope_kind == PENDING_CONFIG_GLOBAL) {
		snprintf(out, SHALE_SCOPED_KEY_SIZE, "%s", c->key);
		return;
	}
	if (c->scope_kind == PENDING_CONFIG_DEVICE) {
		snprintf(out, SHALE_SCOPED_KEY_SIZE, "%s:%s", c->scope_name, c->key);
		return;
	}
	bool focused = strcmp(scope, "focused") == 0;
	shale_id m = focused ? shale_focused_monitor(pending->server)
			     : shale_monitor_by_name(pending->server, scope);
	if (m != 0) {
		snprintf(out, SHALE_SCOPED_KEY_SIZE, "monitor:%u:%s", m, c->key);
	} else if (shale_placement_has_line(pending->server, scope)) {
		snprintf(out, SHALE_SCOPED_KEY_SIZE, "workspace:%s:%s", scope, c->key);
		char why[256], err[768];
		if (!shale_config_check((struct shale_config_kv){out, c->value}, why,
					sizeof(why))) {
			snprintf(err, sizeof(err), "%sconfig_for('%s', ...): %s", c->where,
				 c->scope_name, why);
			shale_lua_report_error(pending, err);
			out[0] = '\0';
		}
	} else if (c->where[0] != '\0' && !focused && !shale_string_is_monitor_identity(scope)) {
		/* a kept value has no line: the error that kept it is reported */
		char err[512];
		snprintf(err, sizeof(err), "%sconfig_for('%s', ...): no such monitor or workspace",
			 c->where, c->scope_name);
		shale_lua_report_error(pending, err);
	}
}

/* A line that did not change leaves its key alone: a command can have set another value. Only a
 * monitor that is new since then has no value yet. */
static bool apply_configs(struct shale_lua_pending *pending) {
	struct shale_server *server = pending->server;
	size_t count = 0;
	char (*keys)[SHALE_SCOPED_KEY_SIZE] =
	    shale_xcalloc((size_t)wl_list_length(&pending->configs), sizeof(*keys));
	struct lua_pending_config *c;
	wl_list_for_each(c, &pending->configs, link) {
		stored_key(pending, c, keys[count++]);
	}
	bool changed = shale_config_clear_lua_owned(server, keys, count);
	server->config.defer_input = true;
	size_t i = 0;
	wl_list_for_each(c, &pending->configs, link) {
		const char *key = keys[i++];
		if (key[0] != '\0' &&
		    (!is_live_config(pending, c) || shale_config_get(server, key) == NULL)) {
			shale_config_set_lua(server, key, c->value);
			changed = true;
		}
	}
	server->config.defer_input = false;
	free(keys);
	return changed;
}

static void apply_subspaces(struct shale_lua_pending *pending) {
	size_t count = 0;
	struct shale_subspace_line *lines =
	    shale_xcalloc((size_t)wl_list_length(&pending->subspaces), sizeof(*lines));
	const struct lua_pending_subspace *s;
	wl_list_for_each(s, &pending->subspaces, link) {
		lines[count++] = s->line;
	}
	shale_placement_set_lines(pending->server, lines, count);
	free(lines);
}

/* The commands whose text the last load did not have. */
static void start_new_programs(struct shale_lua_pending *pending) {
	const struct lua_pending_autostart *a, *old;
	wl_list_for_each(a, &pending->autostarts, link) {
		bool is_live = false;
		wl_list_for_each(old, &pending->live->autostarts, link) {
			is_live |= strcmp(old->cmd, a->cmd) == 0;
		}
		if (!is_live) {
			shale_spawn_command(&pending->server->children, a->cmd);
		}
	}
}

/* Brings what changed since pending->live to the session. */
void shale_lua_apply_pending(struct shale_lua_pending *pending) {
	struct shale_server *server = pending->server;
	shale_lua_resolve_pending(pending);
	/* A session without a bind is not usable: it gets those of contrib/init.lua. Keys and
	 * chains that are bound over IPC stay. */
	pending->builtin_binds = wl_list_empty(&pending->binds);
	if (pending->builtin_binds) {
		shale_lua_load_and_run(pending, NULL);
		struct lua_pending_bind *b, *tmp;
		wl_list_for_each_safe(b, tmp, &pending->binds, link) {
			if (shale_bindings_shadow_ipc(server, b->combo)) {
				wl_list_remove(&b->link);
				free(b);
			}
		}
	}
	apply_monitors(pending);
	apply_subspaces(pending);
	shale_placement_update(server);
	shale_refocus(server);
	apply_binds(pending);
	bool changed = apply_rules(pending);
	shale_anim_profile_store_reset(server);
	struct lua_pending_profile *p;
	wl_list_for_each(p, &pending->profiles, link) {
		shale_anim_profile_store_set(server, p->name, &p->def, true);
	}
	changed |= apply_configs(pending);
	shale_placement_update(server); /* the primary monitor can be another one */

	struct lua_pending_idle *idle;
	wl_list_for_each(idle, &pending->idles, link) {
		shale_idle_set_entries(server, idle->entries, idle->count);
	}

	if (changed) {
		shale_input_apply_keyboard(server);
		shale_config_applied(server, NULL);
		shale_rule_effects_apply_all(server);
	}
	if (!pending->startup) {
		start_new_programs(pending);
	}
}

void shale_autostart_run(struct shale_server *server) {
	const struct lua_pending_autostart *a;
	wl_list_for_each(a, &server->lua_applied->autostarts, link) {
		shale_spawn_command(&server->children, a->cmd);
	}
}
