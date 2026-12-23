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

static const char *live_lua_value(struct shale_server *server, const char *key) {
	struct shale_config_entry *e;
	wl_list_for_each(e, &server->config.entries, link) {
		if (e->from_lua && strcmp(e->key, key) == 0) {
			return e->value;
		}
	}
	return NULL;
}

void shale_lua_keep_config(struct shale_lua_pending *pending, const struct lua_pending_keep *keep) {
	struct shale_server *server = pending->server;
	struct lua_pending_config kept = {.scope_kind = PENDING_CONFIG_GLOBAL};
	if (keep->scope[0] != '\0') {
		kept.scope_kind = PENDING_CONFIG_MONITOR_OR_DESKTOP;
	}
	SHALE_STR_COPY(kept.scope_name, keep->scope);
	snprintf(kept.key, sizeof(kept.key), "%.127s", keep->name);
	struct lua_pending_config *c;
	wl_list_for_each(c, &pending->configs, link) {
		if (c->scope_kind == kept.scope_kind && strcmp(c->key, kept.key) == 0 &&
		    strcmp(c->scope_name, kept.scope_name) == 0) {
			return;
		}
	}

	const char *value;
	if (kept.scope_kind == PENDING_CONFIG_GLOBAL) {
		value = live_lua_value(server, kept.key);
	} else {
		const char *scope = config_scope(pending, &kept);
		char scoped[sizeof("role::") + sizeof(kept.scope_name) + sizeof(kept.key)];
		struct shale_monitor *m = NULL;
		struct shale_desktop *d = NULL;
		resolve_config_for_scope(server, scope, &m, &d);
		if (m != NULL) {
			snprintf(scoped, sizeof(scoped), "monitor:%u:%s", m->id, kept.key);
		} else if (d != NULL) {
			snprintf(scoped, sizeof(scoped), "desktop:%u:%s", d->id, kept.key);
		} else {
			snprintf(scoped, sizeof(scoped), "role:%s:%s", scope, kept.key);
		}
		value = live_lua_value(server, scoped);
		if (value == NULL) { /* a monitor that is not connected */
			struct shale_monitor_profile_value want = {.field = MON_PROFILE_CONFIG};
			SHALE_STR_COPY(want.key, kept.key);
			const struct shale_monitor_profile_value *live =
			    shale_monitor_profile_find(server, scope, &want);
			value = live != NULL ? live->value : NULL;
		}
	}
	if (value != NULL) {
		SHALE_STR_COPY(kept.value, value);
		STAGE(pending, &pending->configs, kept);
	}
}

/* The value a key has after this reload: the last staged global write, else a value not owned by
 * Lua, else the built-in default (Lua-owned values are dropped by the reload). Sets *where for a
 * staged write. */
static const char *candidate_value(struct shale_lua_pending *pending, const char *key,
				   const char **where) {
	const char *value = NULL;
	struct lua_pending_config *c;
	wl_list_for_each(c, &pending->configs, link) {
		if (c->scope_kind == PENDING_CONFIG_GLOBAL && strcmp(c->key, key) == 0) {
			value = c->value;
			*where = c->where;
		}
	}
	if (value != NULL) {
		return value;
	}
	struct shale_config_entry *e;
	wl_list_for_each(e, &pending->server->config.entries, link) {
		if (strcmp(e->key, key) == 0) {
			return e->from_lua ? shale_config_default(key) : e->value;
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

/* The last value of an identity wins. Not while the file runs: a module that fails takes its
 * values back. */
static void drop_replaced(struct shale_lua_pending *pending) {
	struct lua_pending_monitor *m, *mtmp, *mlast;
	wl_list_for_each_safe(m, mtmp, &pending->monitors, link) {
		wl_list_for_each_reverse(mlast, &pending->monitors, link) {
			if (mlast->v.field == m->v.field &&
			    strcmp(mlast->identity, m->identity) == 0) {
				break;
			}
		}
		if (mlast != m) {
			wl_list_remove(&m->link);
			free(m);
		}
	}
	struct lua_pending_role *r, *rtmp, *rlast;
	wl_list_for_each_safe(r, rtmp, &pending->roles, link) {
		wl_list_for_each_reverse(rlast, &pending->roles, link) {
			if (strcmp(rlast->identity, r->identity) == 0) {
				break;
			}
		}
		if (rlast != r) {
			wl_list_remove(&r->link);
			free(r);
		}
	}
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

/* One commit for all outputs. If the backend refuses it, every output stays as it is; the names,
 * desktops and scoped settings of the profiles still apply. */
static void apply_monitor_profiles(struct shale_lua_pending *pending) {
	struct shale_server *server = pending->server;
	struct wl_list live;
	take_list(&live, &server->monitor_profiles);
	stage_monitor_profiles(pending);
	size_t output_count = wl_list_length(&server->outputs);
	struct shale_output **profile_outputs =
	    (struct shale_output **)shale_xcalloc(output_count, sizeof(*profile_outputs));
	struct shale_output_config *profile_configs =
	    shale_xcalloc(output_count, sizeof(*profile_configs));
	size_t configured_count = 0;
	struct shale_output *profile_output;
	wl_list_for_each(profile_output, &server->outputs, link) {
		struct shale_output_config config;
		if (!shale_monitor_profile_output_config(server, profile_output, &config) ||
		    !(config.has_position || config.has_mode || config.has_scale ||
		      config.has_transform || config.has_enabled)) {
			continue;
		}
		profile_outputs[configured_count] = profile_output;
		profile_configs[configured_count++] = config;
	}
	char err[256];
	bool ok = shale_output_configure_many(server, profile_outputs, profile_configs,
					      configured_count, err, sizeof(err));
	shale_monitor_profile_store_clear(server);
	take_list(&server->monitor_profiles, &live);
	if (!ok) {
		char text[300];
		snprintf(text, sizeof(text), "monitor(): %s", err);
		shale_lua_report_error(pending, text);
		for (size_t i = 0; i < configured_count; i++) {
			keep_live_output(pending, profile_outputs[i]);
		}
	}
	shale_monitor_profile_store_clear(server);
	stage_monitor_profiles(pending);
	free(profile_configs);
	free((void *)profile_outputs);
	wl_list_for_each(profile_output, &server->outputs, link) {
		if (profile_output->monitor != NULL) {
			/* The file names a screen that it turned on. */
			profile_output->name[0] = '\0';
		}
		shale_monitor_profile_apply_logical(server, profile_output);
		if (profile_output->monitor != NULL) {
			shale_monitor_profile_apply_desktops(server, profile_output->monitor);
		}
	}
	for (struct shale_monitor *m = server->mon_head; m != NULL; m = m->next) {
		const struct shale_monitor_profile_value *name = shale_monitor_profile_find(
		    server, m->identity,
		    &(struct shale_monitor_profile_value){.field = MON_PROFILE_NAME});
		if (m->output == NULL && name != NULL) { /* parked: config_for sees the new name */
			SHALE_STR_COPY(m->name, name->str);
			shale_events_mark(server, SHALE_EVENTS_SCREENS);
		}
	}
}

void shale_lua_apply_pending(struct shale_lua_pending *pending) {
	struct shale_server *server = pending->server;
	shale_lua_resolve_pending(pending);
	/* A session without a bind is not usable: the built-in config is only binds. Keys and
	 * chains that are bound over IPC stay. */
	server->builtin_binds = wl_list_empty(&pending->binds);
	if (server->builtin_binds) {
		shale_lua_load_and_run(pending, NULL);
		struct lua_pending_bind *b, *tmp;
		wl_list_for_each_safe(b, tmp, &pending->binds, link) {
			if (shale_bindings_shadow_ipc(server, b->combo)) {
				wl_list_remove(&b->link);
				free(b);
			}
		}
	}
	apply_monitor_profiles(pending);

	shale_config_clear_lua_owned(server);
	shale_bindings_remove_lua_owned(server);
	shale_rule_remove_lua_owned(server);
	shale_anim_profile_store_reset(server);
	struct wl_list old_roles, old_groups;
	take_list(&old_roles, &server->monitor_roles);
	take_list(&old_groups, &server->workspace_groups);

	struct lua_pending_bind *b;
	wl_list_for_each(b, &pending->binds, link) {
		char *argv[SHALE_MAX_BIND_ARGS];
		for (int i = 0; i < b->argc; i++) {
			argv[i] = b->argv[i];
		}
		char bind_err[256];
		if (!shale_bindings_add_lua(server, b->combo, argv, b->argc, bind_err,
					    sizeof(bind_err))) {
			shale_log_error("config_lua: bind('%s', ...) rejected: %s", b->combo,
					bind_err);
			continue;
		}
		struct shale_binding *added = shale_bindings_find(server, b->combo);
		added->repeat_delay_ms = b->repeat_delay_ms;
		added->repeat_interval_ms = b->repeat_interval_ms;
	}

	struct lua_pending_rule *r;
	wl_list_for_each(r, &pending->rules, link) {
		if (!r->skipped) {
			shale_rule_add_lua(server, r->pattern, r->options);
		}
	}

	struct lua_pending_profile *p;
	wl_list_for_each(p, &pending->profiles, link) {
		shale_anim_profile_store_set(server, p->name, &p->def, true);
	}

	struct lua_pending_config *c;
	server->config.defer_input = true;
	wl_list_for_each(c, &pending->configs, link) {
		if (c->scope_kind == PENDING_CONFIG_GLOBAL) {
			shale_config_set_lua(server, c->key, c->value);
			continue;
		}
		const char *scope = config_scope(pending, c);
		struct shale_monitor *m;
		struct shale_desktop *d;
		if (resolve_config_for_scope(server, scope, &m, &d)) {
			if (m != NULL) {
				shale_config_set_for_monitor(
				    server, m, (struct shale_config_kv){c->key, c->value}, true);
			} else {
				shale_config_set_for_desktop(
				    server, d, (struct shale_config_kv){c->key, c->value}, true);
			}
		} else if (pending_declares_role(pending, scope)) {
			shale_config_set_for_role(server, scope,
						  (struct shale_config_kv){c->key, c->value}, true);
		} else if (c->where[0] != '\0' && !shale_string_is_monitor_identity(scope)) {
			/* a kept value has no line: the error that kept it is reported */
			char err[512];
			snprintf(err, sizeof(err),
				 "%sconfig_for('%s', ...): no such monitor, desktop, or role",
				 c->where, c->scope_name);
			shale_lua_report_error(pending, err);
		}
	}
	server->config.defer_input = false;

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

	if (!server->autostart_ran) {
		struct lua_pending_autostart *a;
		wl_list_for_each(a, &pending->autostarts, link) {
			struct shale_autostart_entry entry;
			SHALE_STR_COPY(entry.cmd, a->cmd);
			shale_lua_stage_link(&server->autostart_commands, &entry, sizeof(entry));
		}
	}

	struct lua_pending_idle none = {0}, *idle = &none, *i;
	wl_list_for_each(i, &pending->idles, link) {
		idle = i;
	}
	if (!idle->bad || server->idle.entry_count == 0) {
		shale_idle_set_entries(server, idle->entries, idle->count);
	}

	shale_lua_drop_items(&server->lua_modules, -1);
	take_list(&server->lua_modules, &pending->modules);

	shale_input_reconfigure(server);
	shale_config_applied(server, NULL);
	shale_rule_effects_reapply_all(server);
	shale_layer_effects_reapply_all(server);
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
