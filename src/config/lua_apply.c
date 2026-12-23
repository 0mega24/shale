// SPDX-License-Identifier: BSD-2-Clause
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "ipc.h"
#include "config/lua_internal.h"

struct shale_autostart_entry {
	struct wl_list link;
	char cmd[512];
};
_Static_assert(offsetof(struct shale_autostart_entry, link) == 0,
	       "shale_lua_stage_link requires link first");

static bool resolve_config_for_scope(struct shale_server *server, const char *scope,
				     struct shale_monitor **out_m, struct shale_desktop **out_d) {
	struct ipc_selector sel = {0};
	sel.present = true;
	if (strcmp(scope, "focused") == 0) {
		sel.ref = SEL_FOCUSED;
	} else {
		sel.ref = SEL_NAME;
		snprintf(sel.name, sizeof(sel.name), "%s", scope);
	}

	struct shale_monitor *m = ipc_selector_resolve_monitor_ptr(server, &sel);
	if (m != NULL) {
		*out_m = m;
		*out_d = NULL;
		return true;
	}
	struct shale_desktop *d = ipc_selector_resolve_desktop_ptr(server, &sel);
	if (d != NULL) {
		*out_m = NULL;
		*out_d = d;
		return true;
	}
	return false;
}

/* A config_for scope that matches a monitor() name in the same file means that monitor, so it
 * resolves through the identity and is stored until the monitor connects. */
static const char *config_scope(struct shale_lua_pending *pending,
				const struct lua_pending_config *c) {
	struct lua_pending_monitor *mp;
	wl_list_for_each(mp, &pending->monitors, link) {
		if (mp->v.field == MON_PROFILE_NAME && strcmp(mp->v.str, c->scope_name) == 0) {
			return mp->identity;
		}
	}
	return c->scope_name;
}

static bool pending_declares_role(struct shale_lua_pending *pending, const char *name) {
	struct lua_pending_role *rp;
	wl_list_for_each(rp, &pending->roles, link) {
		if (strcmp(rp->name, name) == 0) {
			return true;
		}
	}
	return false;
}

static void stage_monitor_profiles(struct shale_lua_pending *pending) {
	struct shale_server *server = pending->server;
	struct lua_pending_config *c;
	wl_list_for_each(c, &pending->configs, link) {
		const char *scope = config_scope(pending, c);
		if (c->scope_kind == PENDING_CONFIG_MONITOR_OR_DESKTOP &&
		    shale_string_is_monitor_identity(scope)) {
			struct shale_monitor_profile_value v = {.field = MON_PROFILE_CONFIG};
			SHALE_STR_COPY(v.key, c->key);
			SHALE_STR_COPY(v.value, c->value);
			shale_monitor_profile_add(server, scope, &v);
		}
	}

	struct lua_pending_monitor *mp;
	wl_list_for_each(mp, &pending->monitors, link) {
		shale_monitor_profile_add(server, mp->identity, &mp->v);
	}
}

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
static const char *candidate_value(struct shale_lua_pending *pending, const char *key,
				   const char **where) {
	const struct lua_pending_config *c = find_config(pending, "", key);
	if (c != NULL) {
		*where = c->where;
		if (!is_live_config(pending, c)) {
			return c->value;
		}
	}
	struct shale_config_entry *e;
	wl_list_for_each(e, &pending->server->config.entries, link) {
		if (strcmp(e->key, key) == 0) {
			if (c == NULL && e->from_lua) {
				return shale_config_default(key);
			}
			return e->value;
		}
	}
	return NULL;
}

struct input_candidate {
	struct shale_lua_pending *pending;
	const char *where; /* the last staged input or keyboard write */
};

static const char *input_candidate_value(void *ctx, const char *key) {
	struct input_candidate *candidate = ctx;
	return candidate_value(candidate->pending, key, &candidate->where);
}

/* These five keys make one keymap, so they are checked and skipped together. */
static const char *const keymap_keys[] = {"keyboard.rules", "keyboard.model", "keyboard.layout",
					  "keyboard.variant", "keyboard.options"};

#define KEYMAP_KEY_COUNT (sizeof(keymap_keys) / sizeof(keymap_keys[0]))

static bool sets_keymap(const struct lua_pending_config *c) {
	return c->scope_kind == PENDING_CONFIG_GLOBAL &&
	       shale_lua_name_index(keymap_keys, KEYMAP_KEY_COUNT, c->key) >= 0;
}

/* Keymap settings apply after the old Lua state is gone, so check the new set first, with the
 * same checks as shale_input_reconfigure. A set that does not compile keeps the live one. */
static void check_keymap(struct shale_lua_pending *pending) {
	bool sets = false;
	struct lua_pending_config *c, *tmp;
	wl_list_for_each(c, &pending->configs, link) {
		sets |= sets_keymap(c);
	}
	struct input_candidate candidate = {pending, ""};
	if (!sets || shale_input_settings_valid(input_candidate_value, &candidate)) {
		return;
	}
	const char *layout = input_candidate_value(&candidate, "keyboard.layout");
	char err[512];
	snprintf(err, sizeof(err), "%skeyboard settings are invalid (layout '%s')", candidate.where,
		 layout != NULL ? layout : "");
	shale_lua_report_error(pending, err);
	wl_list_for_each_safe(c, tmp, &pending->configs, link) {
		if (sets_keymap(c)) {
			wl_list_remove(&c->link);
			free(c);
		}
	}
	for (size_t i = 0; i < KEYMAP_KEY_COUNT; i++) {
		struct lua_pending_keep keep = {0};
		SHALE_STR_COPY(keep.name, keymap_keys[i]);
		shale_lua_keep_config(pending, &keep);
	}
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
	return x->v.field == y->v.field && strcmp(x->identity, y->identity) == 0;
}

static bool same_role_identity(struct item_pair pair) {
	const struct lua_pending_role *x = pair.a, *y = pair.b;
	return strcmp(x->identity, y->identity) == 0;
}

static bool same_rule(struct item_pair pair) {
	const struct lua_pending_rule *x = pair.a, *y = pair.b;
	return strcmp(x->pattern, y->pattern) == 0 && strcmp(x->options, y->options) == 0;
}

static bool same_role(struct item_pair pair) {
	const struct lua_pending_role *x = pair.a, *y = pair.b;
	return same_role_identity(pair) && strcmp(x->name, y->name) == 0 &&
	       x->policy == y->policy && strcmp(x->fallback_role, y->fallback_role) == 0;
}

/* The members are a table in the file, so they have no order. */
static bool same_group(struct item_pair pair) {
	const struct lua_pending_group *x = pair.a, *y = pair.b;
	bool same = strcmp(x->name, y->name) == 0 && x->member_count == y->member_count;
	for (int i = 0; same && i < x->member_count; i++) {
		same = false;
		for (int k = 0; !same && k < y->member_count; k++) {
			same = strcmp(x->member_roles[i], y->member_roles[k]) == 0 &&
			       strcmp(x->member_desktops[i], y->member_desktops[k]) == 0;
		}
	}
	return same;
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
	drop_older(&pending->roles, same_role_identity);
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
	check_keymap(pending);
	resolve_idle(pending);
}

static void take_list(struct wl_list *to, struct wl_list *from) {
	wl_list_init(to);
	wl_list_insert_list(to, from);
	wl_list_init(from);
}

/* Stages the live settings of the output in place of the ones that the backend refused. */
static void keep_live_output(struct shale_lua_pending *pending, struct shale_output *output) {
	char identity[SHALE_MONITOR_IDENTITY_SIZE];
	shale_output_identity_string(output->wlr_output, identity, sizeof(identity));
	struct lua_pending_monitor *mp, *tmp;
	wl_list_for_each_safe(mp, tmp, &pending->monitors, link) {
		if (mp->v.field <= MON_PROFILE_ENABLED && strcmp(mp->identity, identity) == 0) {
			wl_list_remove(&mp->link);
			free(mp);
		}
	}
	for (int field = MON_PROFILE_POS; field <= MON_PROFILE_ENABLED; field++) {
		struct lua_pending_keep keep = {0};
		SHALE_STR_COPY(keep.scope, identity);
		SHALE_STR_COPY(keep.name, shale_lua_monitor_fields[field]);
		shale_lua_keep_monitor_field(pending, &keep);
	}
}

static bool is_live_monitor(const struct shale_lua_pending *pending,
			    const struct lua_pending_monitor *m) {
	const struct lua_pending_monitor *live =
	    shale_lua_find_monitor(pending->live, m->identity, m->v.field);
	return live != NULL && shale_monitor_profile_value_same(&live->v, &m->v);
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
			changed |= shale_monitor_profile_value_config(&m->v, config);
		}
	}
	wl_list_for_each(m, &pending->live->monitors, link) {
		if (strcmp(m->identity, identity) == 0 &&
		    shale_lua_find_monitor(pending, identity, m->v.field) == NULL) {
			changed |= shale_monitor_profile_start_config(output, &m->v, config);
		}
	}
	if (config->has_enabled && config->enabled && !shale_output_in_use(output)) {
		/* An output that is disabled took none of its fields. */
		wl_list_for_each(m, &pending->monitors, link) {
			if (strcmp(m->identity, identity) == 0) {
				shale_monitor_profile_value_config(&m->v, config);
			}
		}
	}
	return changed;
}

/* One commit for the changed fields of all outputs. If the backend refuses it, every output stays
 * as it is; the names, desktops and scoped settings still apply. */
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

struct screen_name {
	const char *identity;
	const char *now;
	const char *connector;
};

/* A changed name of the file, the connector for a dropped one, or NULL to keep the name. */
static const char *changed_name(const struct shale_lua_pending *pending, struct screen_name name) {
	const struct lua_pending_monitor *want =
	    shale_lua_find_monitor(pending, name.identity, MON_PROFILE_NAME);
	const struct lua_pending_monitor *live =
	    shale_lua_find_monitor(pending->live, name.identity, MON_PROFILE_NAME);
	if (want != NULL && !is_live_monitor(pending, want)) {
		return want->v.str;
	}
	if (want == NULL && live != NULL && strcmp(live->v.str, name.now) == 0) {
		return name.connector;
	}
	return NULL;
}

static void apply_monitors(struct shale_lua_pending *pending) {
	struct shale_server *server = pending->server;
	struct shale_output *output;
	wl_list_for_each(output, &server->outputs, link) {
		if (output->monitor != NULL) {
			output->name[0] = '\0'; /* set again only while it is off or a mirror */
		}
	}
	apply_outputs(pending);
	/* A monitor that connects later gets all of its fields from this store. */
	shale_monitor_profile_store_clear(server);
	stage_monitor_profiles(pending);
	wl_list_for_each(output, &server->outputs, link) {
		if (output->monitor != NULL && output->name[0] != '\0') {
			/* This reload turned it on. */
			shale_monitor_profile_apply_logical(server, output);
		} else if (output->monitor == NULL) {
			char identity[SHALE_MONITOR_IDENTITY_SIZE];
			shale_output_identity_string(output->wlr_output, identity,
						     sizeof(identity));
			const char *name =
			    changed_name(pending, (struct screen_name){identity, output->name,
								       output->wlr_output->name});
			if (name != NULL) {
				snprintf(output->name, sizeof(output->name), "%s", name);
			}
		}
	}
	for (struct shale_monitor *m = server->mon_head; m != NULL; m = m->next) {
		/* Also a parked one: config_for sees the new name. */
		const char *name =
		    changed_name(pending, (struct screen_name){m->identity, m->name, m->connector});
		if (name != NULL) {
			snprintf(m->name, sizeof(m->name), "%s", name);
			shale_events_mark(server, SHALE_EVENTS_SCREENS);
		}
		if (m->output != NULL) {
			shale_monitor_profile_apply_desktops(server, m);
		}
	}
}

/* Two functions count as the same: Lua can not compare those of two loads. */
static bool same_bind(const struct lua_pending_bind *old, const struct lua_pending_bind *b) {
	if (old == NULL || old->repeat_delay_ms != b->repeat_delay_ms ||
	    old->repeat_interval_ms != b->repeat_interval_ms) {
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
	wl_list_for_each_safe(live, tmp, &server->hkd.bindings, link) {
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
				wl_list_insert(server->hkd.bindings.prev, &live->link);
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
		live->repeat_delay_ms = b->repeat_delay_ms;
		live->repeat_interval_ms = b->repeat_interval_ms;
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
	const char *scope = config_scope(pending, c);
	struct shale_monitor *m = NULL;
	struct shale_desktop *d = NULL;
	out[0] = '\0';
	if (c->scope_kind == PENDING_CONFIG_GLOBAL) {
		snprintf(out, SHALE_SCOPED_KEY_SIZE, "%s", c->key);
	} else if (c->scope_kind == PENDING_CONFIG_DEVICE) {
		snprintf(out, SHALE_SCOPED_KEY_SIZE, "%s:%s", c->scope_name, c->key);
	} else if (resolve_config_for_scope(pending->server, scope, &m, &d)) {
		if (m != NULL) {
			snprintf(out, SHALE_SCOPED_KEY_SIZE, "monitor:%u:%s", m->id, c->key);
		} else {
			snprintf(out, SHALE_SCOPED_KEY_SIZE, "desktop:%u:%s", d->id, c->key);
		}
	} else if (pending_declares_role(pending, scope)) {
		snprintf(out, SHALE_SCOPED_KEY_SIZE, "role:%s:%s", scope, c->key);
	} else if (c->where[0] != '\0' && !shale_string_is_monitor_identity(scope)) {
		/* a kept value has no line: the error that kept it is reported */
		char err[512];
		snprintf(err, sizeof(err),
			 "%sconfig_for('%s', ...): no such monitor, desktop, or role", c->where,
			 c->scope_name);
		shale_lua_report_error(pending, err);
	}
}

/* A line that did not change leaves its key alone: a command can have set another value. Only a
 * desktop, monitor or role that is new since then has no value yet. */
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

/* Roles and groups name each other, so a change in one declares all of them again. */
static bool apply_roles(struct shale_lua_pending *pending) {
	struct shale_server *server = pending->server;
	if (same_items(&pending->live->roles, &pending->roles, same_role) &&
	    same_items(&pending->live->groups, &pending->groups, same_group)) {
		return false;
	}
	struct wl_list old_roles, old_groups;
	take_list(&old_roles, &server->monitor_roles);
	take_list(&old_groups, &server->workspace_groups);
	struct lua_pending_role *rp;
	wl_list_for_each(rp, &pending->roles, link) {
		shale_monitor_role_declare(server,
					   (struct shale_identity_name){rp->identity, rp->name},
					   rp->policy, rp->fallback_role, true);
	}
	struct lua_pending_group *gp;
	wl_list_for_each(gp, &pending->groups, link) {
		shale_workspace_group_declare(
		    server, gp->name, (const char (*)[64])gp->member_roles, gp->member_count,
		    (const char (*)[64])gp->member_desktops, true);
	}
	shale_workspace_group_store_keep(server, &old_roles, &old_groups);
	return true;
}

/* Brings what changed since pending->live to the session. */
void shale_lua_apply_pending(struct shale_lua_pending *pending) {
	struct shale_server *server = pending->server;
	shale_lua_resolve_pending(pending);
	/* A session without a bind is not usable: the built-in config is only binds. Keys and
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
	apply_binds(pending);
	bool changed = apply_rules(pending);
	shale_anim_profile_store_reset(server);
	struct lua_pending_profile *p;
	wl_list_for_each(p, &pending->profiles, link) {
		shale_anim_profile_store_set(server, p->name, &p->def, true);
	}
	changed |= apply_configs(pending);
	changed |= apply_roles(pending);
	shale_monitor_drop_unnamed(server);
	shale_placement_update(server);

	if (!server->autostart_ran) {
		struct lua_pending_autostart *a;
		wl_list_for_each(a, &pending->autostarts, link) {
			struct shale_autostart_entry entry;
			SHALE_STR_COPY(entry.cmd, a->cmd);
			shale_lua_stage_link(&server->autostart_commands, &entry, sizeof(entry));
		}
	}

	struct lua_pending_idle *idle;
	wl_list_for_each(idle, &pending->idles, link) {
		shale_idle_set_entries(server, idle->entries, idle->count);
	}

	if (changed) {
		shale_input_reconfigure(server);
		shale_config_applied(server, NULL);
		shale_rule_effects_reapply_all(server);
	}
}

void shale_autostart_run(struct shale_server *server) {
	if (server->autostart_ran) {
		return;
	}
	server->autostart_ran = true;
	struct shale_autostart_entry *entry;
	wl_list_for_each(entry, &server->autostart_commands, link) {
		shale_spawn_command(server, entry->cmd);
	}
}
