// SPDX-License-Identifier: BSD-2-Clause
#include <string.h>

#include "lua_internal.h"

/* The monitor() option of each profile field. */
const char *const shale_lua_monitor_fields[MONITOR_FIELD_COUNT] = {
    [MONITOR_POS] = "position",	   [MONITOR_MODE] = "mode",
    [MONITOR_SCALE] = "scale",	   [MONITOR_TRANSFORM] = "transform",
    [MONITOR_ENABLED] = "enabled", [MONITOR_NAME] = "name",
    [MONITOR_VRR] = "vrr",
};

const struct lua_pending_monitor *shale_lua_find_monitor(const struct shale_lua_pending *set,
							 const char *identity,
							 enum lua_monitor_field field) {
	const struct lua_pending_monitor *m;
	wl_list_for_each_reverse(m, &set->monitors, link) {
		if (m->field == field && strcmp(m->identity, identity) == 0) {
			return m;
		}
	}
	return NULL;
}

const char *shale_lua_config_scope(const struct shale_lua_pending *set,
				   const struct lua_pending_config *c) {
	const struct lua_pending_monitor *m;
	wl_list_for_each(m, &set->monitors, link) {
		if (m->field == MONITOR_NAME && strcmp(m->name, c->scope_name) == 0) {
			return m->identity;
		}
	}
	return c->scope_name;
}

bool shale_lua_output_config(const struct shale_output *output,
			     struct shale_output_config *config) {
	const struct shale_lua_pending *set = output->server->lua_applied;
	*config = (struct shale_output_config){0};
	if (set == NULL) {
		return false; /* the backend starts before init.lua runs */
	}
	char identity[SHALE_MONITOR_IDENTITY_SIZE];
	shale_output_identity_string(output->wlr_output, identity, sizeof(identity));
	bool found = false;
	const struct lua_pending_monitor *m;
	wl_list_for_each(m, &set->monitors, link) {
		if (strcmp(m->identity, identity) == 0) {
			found |= shale_output_config_merge(config, &m->config);
		}
	}
	return found;
}

void shale_lua_take_monitor_lines(const struct shale_lua_pending *set,
				  struct shale_output *output) {
	struct shale_server *server = output->server;
	char identity[SHALE_MONITOR_IDENTITY_SIZE];
	shale_output_identity_string(output->wlr_output, identity, sizeof(identity));
	const struct lua_pending_monitor *name =
	    shale_lua_find_monitor(set, identity, MONITOR_NAME);
	if (output->monitor == 0) {
		if (name != NULL) {
			SHALE_STR_COPY(output->name, name->name);
		}
		return;
	}
	if (name != NULL) {
		shale_monitor_rename(server, output->monitor, name->name);
	}
	const struct lua_pending_config *c;
	wl_list_for_each(c, &set->configs, link) {
		if (c->scope_kind == PENDING_CONFIG_MONITOR_OR_SUBSPACE &&
		    strcmp(shale_lua_config_scope(set, c), identity) == 0) {
			shale_config_set_for_monitor(server, output->monitor,
						     (struct shale_config_kv){c->key, c->value},
						     true);
		}
	}
	/* Back from a mirror or from off, with the name it had, unless another monitor took that.
	 */
	bool taken = output->name[0] == '\0';
	shale_for_each_monitor(other, server) {
		taken |= other != output->monitor &&
			 strcmp(shale_monitor_label(server, other), output->name) == 0;
	}
	if (!taken) {
		shale_monitor_rename(server, output->monitor, output->name);
	}
}

void shale_lua_output_bound(struct shale_output *output) {
	if (output->server->lua_applied != NULL) {
		shale_lua_take_monitor_lines(output->server->lua_applied, output);
	}
	shale_tilt_configure(output);
	shale_hdr_configure(output);
}

bool shale_lua_turns_on(const struct shale_server *server, const char *key) {
	bool on = false;
	const struct lua_pending_config *c;
	wl_list_for_each(c, &server->lua_applied->configs, link) {
		if (strcmp(c->key, key) == 0 && shale_config_parse_bool(c->value, &on) && on) {
			return true;
		}
	}
	return false;
}

void shale_lua_keep_monitor_field(struct shale_lua_pending *pending,
				  const struct lua_pending_keep *keep) {
	int index = shale_lua_name_index(shale_lua_monitor_fields, MONITOR_FIELD_COUNT, keep->name);
	if (index < 0) {
		return;
	}
	enum lua_monitor_field field = (enum lua_monitor_field)index;
	const struct lua_pending_monitor *live =
	    shale_lua_find_monitor(pending->live, keep->scope, field);
	if (live != NULL && shale_lua_find_monitor(pending, keep->scope, field) == NULL) {
		struct lua_pending_monitor kept = *live;
		STAGE(pending, &pending->monitors, kept);
	}
}

void shale_lua_keep_monitor(struct shale_lua_pending *pending,
			    const struct lua_pending_keep *keep) {
	for (size_t i = 0; i < MONITOR_FIELD_COUNT; i++) {
		struct lua_pending_keep field = {0};
		SHALE_STR_COPY(field.scope, keep->name);
		SHALE_STR_COPY(field.name, shale_lua_monitor_fields[i]);
		shale_lua_keep_monitor_field(pending, &field);
	}
}

/* Checks and stages one monitor() field. Arguments: the identity, the field name, the value. */
static int monitor_item(lua_State *L) {
	static const int types[] = {
	    [MONITOR_POS] = LUA_TTABLE,	      [MONITOR_MODE] = LUA_TSTRING,
	    [MONITOR_SCALE] = LUA_TNUMBER,    [MONITOR_TRANSFORM] = LUA_TSTRING,
	    [MONITOR_ENABLED] = LUA_TBOOLEAN, [MONITOR_NAME] = LUA_TSTRING,
	    [MONITOR_VRR] = LUA_TSTRING,
	};
	const char *name = shale_lua_key_name(L, 2);
	int field = shale_lua_name_index(shale_lua_monitor_fields, MONITOR_FIELD_COUNT, name);
	if (field < 0) {
		return luaL_error(L, "no field '%s'%s", name, ipc_renamed("monitor()", name));
	}
	if (lua_type(L, 3) != types[field]) {
		return luaL_error(L, "%s must be a %s", name, lua_typename(L, types[field]));
	}
	struct lua_pending_monitor m = {.field = (enum lua_monitor_field)field};
	struct shale_output_config *config = &m.config;
	switch (m.field) {
	case MONITOR_POS:
		config->has_position = true;
		lua_rawgeti(L, 3, 1);
		config->x = (int)shale_lua_check_number(
		    L, -1, "position x", -SHALE_OUTPUT_PLACE_MAX, SHALE_OUTPUT_PLACE_MAX);
		lua_rawgeti(L, 3, 2);
		config->y = (int)shale_lua_check_number(
		    L, -1, "position y", -SHALE_OUTPUT_PLACE_MAX, SHALE_OUTPUT_PLACE_MAX);
		break;
	case MONITOR_MODE: {
		char mode[64];
		STAGE_STR(L, mode, lua_tostring(L, 3), "mode");
		if (!shale_output_parse_mode(mode, config)) {
			return luaL_error(L, "invalid mode '%s'", mode);
		}
		break;
	}
	case MONITOR_SCALE:
		config->has_scale = true;
		config->scale = lua_tonumber(L, 3);
		if (!shale_output_scale_valid(config->scale)) {
			return luaL_error(L, "scale must be from %f to %f", SHALE_OUTPUT_SCALE_MIN,
					  SHALE_OUTPUT_SCALE_MAX);
		}
		break;
	case MONITOR_TRANSFORM:
		config->has_transform = true;
		if (!shale_output_transform_parse(lua_tostring(L, 3), &config->transform)) {
			return luaL_error(L, "invalid transform '%s'", lua_tostring(L, 3));
		}
		break;
	case MONITOR_VRR: {
		int setting;
		if (!ipc_value_of(ipc_vrr_settings, lua_tostring(L, 3), &setting)) {
			return luaL_error(L, "vrr must be off, on or fullscreen, not '%s'",
					  lua_tostring(L, 3));
		}
		config->has_vrr = true;
		config->vrr = (enum shale_vrr)setting;
		break;
	}
	case MONITOR_ENABLED:
		config->has_enabled = true;
		config->enabled = lua_toboolean(L, 3);
		break;
	case MONITOR_NAME:
		STAGE_STR(L, m.name, lua_tostring(L, 3), "name");
		break;
	case MONITOR_FIELD_COUNT:
		break;
	}
	struct shale_lua_pending *pending = shale_lua_pending_from_registry(L);
	SHALE_STR_COPY(m.identity, lua_tostring(L, 1));
	STAGE(pending, &pending->monitors, m);
	return 0;
}

int shale_lua_call_monitor(lua_State *L) {
	char identity[SHALE_MONITOR_IDENTITY_SIZE];
	STAGE_STR(L, identity, luaL_checkstring(L, 1), "monitor identity");
	luaL_checktype(L, 2, LUA_TTABLE);
	const char *what = lua_pushfstring(L, "monitor('%s', ...): ", identity);
	lua_pushnil(L);
	while (lua_next(L, 2) != 0) {
		lua_pushcfunction(L, monitor_item);
		lua_pushvalue(L, 1);
		lua_pushvalue(L, -4);
		lua_pushvalue(L, -4);
		if (!shale_lua_item_call(L, 3, what)) {
			shale_lua_keep_later(shale_lua_pending_from_registry(L), identity,
					     shale_lua_keep_monitor_field,
					     shale_lua_key_name(L, -2));
		}
		lua_pop(L, 1);
	}
	return 0;
}

static const struct lua_pending_subspace *find_subspace(const struct shale_lua_pending *set,
							const struct shale_subspace_line *line) {
	const struct lua_pending_subspace *s;
	wl_list_for_each(s, &set->subspaces, link) {
		if (shale_subspace_line_same(&s->line, line)) {
			return s;
		}
	}
	return NULL;
}

/* The place of a live subspace in the last config, or after all of them. */
static int live_order(const struct shale_lua_pending *pending,
		      const struct shale_subspace_line *line) {
	int order = 0;
	const struct lua_pending_subspace *s;
	wl_list_for_each(s, &pending->live->subspaces, link) {
		if (shale_subspace_line_same(&s->line, line)) {
			break;
		}
		order++;
	}
	return order;
}

/* The subspaces of the workspace go back to where they were: the order is the one of the keys. */
void shale_lua_keep_workspace(struct shale_lua_pending *pending,
			      const struct lua_pending_keep *keep) {
	struct lua_pending_subspace *s;
	wl_list_for_each(s, &pending->subspaces, link) {
		if (strcmp(s->line.workspace, keep->name) == 0) {
			return;
		}
	}
	const struct lua_pending_subspace *live;
	wl_list_for_each(live, &pending->live->subspaces, link) {
		if (strcmp(live->line.workspace, keep->name) != 0) {
			continue;
		}
		struct wl_list *place = &pending->subspaces;
		wl_list_for_each_reverse(s, &pending->subspaces, link) {
			if (live_order(pending, &s->line) > live_order(pending, &live->line)) {
				place = &s->link;
			}
		}
		struct lua_pending_subspace kept = *live;
		STAGE(pending, place, kept);
	}
}

static int subspace_error(lua_State *L, const struct shale_subspace_line *line, const char *text) {
	return luaL_error(L, "workspace('%s', ...): %s", line->workspace, text);
}

/* Reads one list of monitors at the index: {"a", "b"}, or what each() gives. */
static void parse_subspace(lua_State *L, int index, struct shale_subspace_line *line) {
	if (lua_type(L, index) != LUA_TTABLE) {
		subspace_error(L, line, "a subspace must be a list of monitors");
	}
	lua_getfield(L, index, "each");
	if (!lua_isnil(L, -1)) {
		if (lua_type(L, -1) != LUA_TSTRING ||
		    strcmp(lua_tostring(L, -1), "external") != 0) {
			subspace_error(L, line, "each() takes \"external\" first");
		}
		line->each_external = true;
	} else if (!shale_lua_is_list(L, index)) {
		subspace_error(L, line, "a subspace must be a list of monitors");
	}
	lua_pop(L, 1);
	int count = (int)lua_objlen(L, index);
	if (count == 0 && !line->each_external) {
		subspace_error(L, line, "a subspace needs a monitor");
	}
	if (count > SHALE_PREFERENCES_MAX) {
		subspace_error(L, line,
			       lua_pushfstring(L, "a subspace has more than %d monitors",
					       SHALE_PREFERENCES_MAX));
	}
	for (int i = 0; i < count; i++) {
		lua_rawgeti(L, index, i + 1);
		if (lua_type(L, -1) != LUA_TSTRING || lua_objlen(L, -1) == 0) {
			subspace_error(L, line, "a monitor must be a name");
		}
		STAGE_STR(L, line->monitors[i], lua_tostring(L, -1), "monitor name");
		for (int k = 0; k < i; k++) {
			if (strcmp(line->monitors[k], line->monitors[i]) == 0) {
				subspace_error(L, line,
					       lua_pushfstring(L, "a subspace has '%s' twice",
							       line->monitors[i]));
			}
		}
		lua_pop(L, 1);
	}
}

/* workspace(name, list, ...): one subspace for each list of monitors, the best one first. */
int shale_lua_call_workspace(lua_State *L) {
	struct shale_lua_pending *pending = shale_lua_pending_from_registry(L);
	struct lua_pending_subspace all[SHALE_WORKSPACE_SUBSPACES_MAX] = {0};
	char name[sizeof(all[0].line.workspace)];
	STAGE_STR(L, name, luaL_checkstring(L, 1), "workspace name");
	/* IPC writes MONITOR/WORKSPACE, and a stored setting has "workspace:NAME:KEY". */
	if (name[0] == '\0' || strpbrk(name, ":/") != NULL) {
		return luaL_error(L, "workspace('%s', ...): the name is empty, or has a ':' or '/'",
				  name);
	}
	int count = lua_gettop(L) - 1;
	if (count == 0 || count > SHALE_WORKSPACE_SUBSPACES_MAX) {
		return luaL_error(L, "workspace('%s', ...): needs 1 to %d lists of monitors", name,
				  SHALE_WORKSPACE_SUBSPACES_MAX);
	}
	for (int i = 0; i < count; i++) {
		struct shale_subspace_line *line = &all[i].line;
		SHALE_STR_COPY(line->workspace, name);
		parse_subspace(L, i + 2, line);
		bool twice = find_subspace(pending, line) != NULL;
		for (int k = 0; k < i; k++) {
			twice |= shale_subspace_line_same(&all[k].line, line);
		}
		if (twice) {
			return luaL_error(L, "workspace('%s', ...): two subspaces start with %s",
					  name, line->each_external ? "each()" : line->monitors[0]);
		}
	}
	shale_lua_push_where(L);
	for (int i = 0; i < count; i++) {
		SHALE_STR_COPY(all[i].where, lua_tostring(L, -1));
		STAGE(pending, &pending->subspaces, all[i]);
	}
	return 0;
}

/* each("external", name, ...): only a list with a mark, which workspace() checks. */
int shale_lua_call_each(lua_State *L) {
	int count = lua_gettop(L);
	lua_newtable(L);
	int list = lua_gettop(L);
	for (int i = 1; i <= count; i++) {
		lua_pushvalue(L, i);
		if (i > 1) {
			lua_rawseti(L, list, i - 1);
		} else {
			lua_setfield(L, list, "each");
		}
	}
	if (count == 0 || lua_isnil(L, 1)) {
		lua_pushboolean(L, false);
		lua_setfield(L, list, "each");
	}
	return 1;
}

static bool is_known_monitor(const struct shale_lua_pending *pending, const char *name) {
	const struct lua_pending_monitor *m;
	wl_list_for_each(m, &pending->monitors, link) {
		if (strcmp(m->identity, name) == 0 ||
		    (m->field == MONITOR_NAME && strcmp(m->name, name) == 0)) {
			return true;
		}
	}
	shale_for_each(struct shale_monitor, known, &pending->server->model.monitors) {
		if (shale_monitor_matches_name(pending->server, known->id, name)) {
			return true;
		}
	}
	return strcmp(name, "any") == 0;
}

void shale_lua_warn_unknown_monitors(const struct shale_lua_pending *pending) {
	const struct lua_pending_subspace *s, *before;
	wl_list_for_each(s, &pending->subspaces, link) {
		for (int i = 0; i < SHALE_PREFERENCES_MAX && s->line.monitors[i][0] != '\0'; i++) {
			const char *name = s->line.monitors[i];
			bool told = is_known_monitor(pending, name);
			wl_list_for_each(before, &pending->subspaces, link) {
				if (before == s) {
					break;
				}
				for (int k = 0; k < SHALE_PREFERENCES_MAX && !told; k++) {
					told = strcmp(before->line.monitors[k], name) == 0;
				}
			}
			if (told) {
				continue;
			}
			char text[768];
			snprintf(text, sizeof(text),
				 "%swarning: workspace('%s', ...): no monitor() has the name '%s', "
				 "and no monitor had it so far",
				 s->where, s->line.workspace, name);
			if (pending->check) {
				fprintf(stderr, "%s\n", text);
			} else {
				shale_log_warn("config_lua: %s", text);
			}
		}
	}
}

int shale_lua_call_monitors(lua_State *L) {
	struct shale_lua_pending *pending = shale_lua_pending_from_registry(L);
	struct shale_server *server = pending->server;
	lua_newtable(L);
	int idx = 1;
	shale_for_each_monitor(m, server) {
		if (shale_monitor_output(server, m) == NULL) {
			continue;
		}
		lua_pushstring(L, shale_monitor_identity(server, m));
		lua_rawseti(L, -2, idx++);
	}
	return 1;
}
