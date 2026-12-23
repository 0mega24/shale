// SPDX-License-Identifier: BSD-2-Clause
#include <string.h>

#include "config/lua_internal.h"
#include "ipc.h"

/* The monitor() option of each profile field. */
const char *const shale_lua_monitor_fields[] = {
    [MON_PROFILE_POS] = "pos",	       [MON_PROFILE_MODE] = "mode",
    [MON_PROFILE_SCALE] = "scale",     [MON_PROFILE_TRANSFORM] = "transform",
    [MON_PROFILE_ENABLED] = "enabled", [MON_PROFILE_DESKTOPS] = "desktop",
    [MON_PROFILE_NAME] = "name",       [MON_PROFILE_VRR] = "vrr",
};

#define MONITOR_FIELD_COUNT (sizeof(shale_lua_monitor_fields) / sizeof(shale_lua_monitor_fields[0]))

const struct lua_pending_monitor *shale_lua_find_monitor(const struct shale_lua_pending *set,
							 const char *identity,
							 enum shale_monitor_profile_field field) {
	const struct lua_pending_monitor *m;
	wl_list_for_each_reverse(m, &set->monitors, link) {
		if (m->v.field == field && strcmp(m->identity, identity) == 0) {
			return m;
		}
	}
	return NULL;
}

void shale_lua_keep_monitor_field(struct shale_lua_pending *pending,
				  const struct lua_pending_keep *keep) {
	int index = shale_lua_name_index(shale_lua_monitor_fields, MONITOR_FIELD_COUNT, keep->name);
	if (index < 0) {
		return;
	}
	enum shale_monitor_profile_field field = (enum shale_monitor_profile_field)index;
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

static void parse_desktops(lua_State *L, struct shale_monitor_profile_value *v) {
	int len = (int)lua_objlen(L, 3);
	if (len == 0 || !shale_lua_is_list(L, 3)) {
		luaL_error(L, "desktop must be a list of names");
	}
	if (len > 32) {
		luaL_error(L, "more than 32 desktops");
	}
	for (int i = 1; i <= len; i++) {
		lua_rawgeti(L, 3, i);
		if (!lua_isstring(L, -1)) {
			luaL_error(L, "desktop names must be strings");
		}
		STAGE_STR(L, v->names[v->name_count], lua_tostring(L, -1), "desktop name");
		v->name_count++;
		lua_pop(L, 1);
	}
}

/* Checks and stages one monitor() field. Arguments: the identity, the field name, the value. */
static int monitor_item(lua_State *L) {
	static const int types[] = {
	    [MON_PROFILE_POS] = LUA_TTABLE,	  [MON_PROFILE_MODE] = LUA_TSTRING,
	    [MON_PROFILE_SCALE] = LUA_TNUMBER,	  [MON_PROFILE_TRANSFORM] = LUA_TSTRING,
	    [MON_PROFILE_ENABLED] = LUA_TBOOLEAN, [MON_PROFILE_DESKTOPS] = LUA_TTABLE,
	    [MON_PROFILE_NAME] = LUA_TSTRING,	  [MON_PROFILE_VRR] = LUA_TSTRING,
	};
	const char *name = shale_lua_key_name(L, 2);
	int field = shale_lua_name_index(shale_lua_monitor_fields, MONITOR_FIELD_COUNT, name);
	if (field < 0) {
		return luaL_error(L, "no field '%s'", name);
	}
	if (lua_type(L, 3) != types[field]) {
		return luaL_error(L, "%s must be a %s", name, lua_typename(L, types[field]));
	}
	struct shale_monitor_profile_value v = {.field = (enum shale_monitor_profile_field)field};
	switch (v.field) {
	case MON_PROFILE_POS:
		lua_rawgeti(L, 3, 1);
		v.x = (int)shale_lua_check_number(L, -1, "pos x", -INT_MAX, INT_MAX);
		lua_rawgeti(L, 3, 2);
		v.y = (int)shale_lua_check_number(L, -1, "pos y", -INT_MAX, INT_MAX);
		break;
	case MON_PROFILE_MODE: {
		char mode_str[64];
		STAGE_STR(L, mode_str, lua_tostring(L, 3), "mode");
		struct shale_output_config mode = {0};
		if (!shale_output_parse_mode(mode_str, &mode)) {
			return luaL_error(L, "invalid mode '%s'", mode_str);
		}
		v.width = mode.width;
		v.height = mode.height;
		v.refresh_mhz = mode.refresh_mhz;
		break;
	}
	case MON_PROFILE_SCALE:
		v.scale = lua_tonumber(L, 3);
		if (!shale_output_scale_valid(v.scale)) {
			return luaL_error(L, "scale must be from %f to %f", SHALE_OUTPUT_SCALE_MIN,
					  SHALE_OUTPUT_SCALE_MAX);
		}
		break;
	case MON_PROFILE_TRANSFORM:
		if (!shale_output_transform_parse(lua_tostring(L, 3), &v.transform)) {
			return luaL_error(L, "invalid transform '%s'", lua_tostring(L, 3));
		}
		break;
	case MON_PROFILE_VRR: {
		int setting;
		if (!ipc_value_of(ipc_vrr_settings, lua_tostring(L, 3), &setting)) {
			return luaL_error(L, "vrr must be off, on or fullscreen, not '%s'",
					  lua_tostring(L, 3));
		}
		v.vrr = (enum shale_vrr)setting;
		break;
	}
	case MON_PROFILE_ENABLED:
		v.enabled = lua_toboolean(L, 3);
		break;
	case MON_PROFILE_DESKTOPS:
		parse_desktops(L, &v);
		break;
	case MON_PROFILE_NAME:
		STAGE_STR(L, v.str, lua_tostring(L, 3), "name");
		break;
	case MON_PROFILE_CONFIG:
		break;
	}
	struct shale_lua_pending *pending = shale_lua_pending_from_registry(L);
	struct lua_pending_monitor m = {.v = v};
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

static const char *const role_policies[] = {
    [ROLE_POLICY_PARK] = "park",
    [ROLE_POLICY_COLLAPSE] = "collapse",
    [ROLE_POLICY_MOVE_TO_FALLBACK] = "move_to_fallback",
};

void shale_lua_keep_role(struct shale_lua_pending *pending, const struct lua_pending_keep *keep) {
	const struct lua_pending_role *r, *live = NULL;
	wl_list_for_each(r, &pending->live->roles, link) {
		if (strcmp(r->name, keep->name) == 0) {
			live = r;
		}
	}
	if (live == NULL) {
		return;
	}
	wl_list_for_each(r, &pending->roles, link) {
		if (strcmp(r->name, live->name) == 0 || strcmp(r->identity, live->identity) == 0) {
			return;
		}
	}
	struct lua_pending_role kept = *live;
	STAGE(pending, &pending->roles, kept);
}

/* role(name, {identity=..., policy="park"|"collapse"|"move_to_fallback",
 * fallback=...}): identity-bound role declaration. */
int shale_lua_call_role(lua_State *L) {
	struct shale_lua_pending *pending = shale_lua_pending_from_registry(L);
	const char *name = luaL_checkstring(L, 1);
	luaL_checktype(L, 2, LUA_TTABLE);

	struct lua_pending_role a = {.policy = ROLE_POLICY_PARK};
	STAGE_STR(L, a.name, name, "role name");
	if (name[0] == '\0') {
		return luaL_error(L, "role(): name is empty");
	}
	if (strchr(name, ':') != NULL) {
		return luaL_error(L, "role('%s', ...): name has a ':'", name);
	}
	if (!shale_lua_field_string(L, 2, "identity", a.identity, sizeof(a.identity))) {
		return luaL_error(L, "role('%s', ...): 'identity' is required", name);
	}
	char policy[32];
	if (shale_lua_field_string(L, 2, "policy", policy, sizeof(policy))) {
		int i = shale_lua_name_index(
		    role_policies, sizeof(role_policies) / sizeof(role_policies[0]), policy);
		if (i < 0) {
			return luaL_error(L, "role('%s', ...): invalid policy '%s'", name, policy);
		}
		a.policy = (enum shale_monitor_role_policy)i;
	}
	shale_lua_field_string(L, 2, "fallback", a.fallback_role, sizeof(a.fallback_role));

	struct lua_pending_role *other;
	wl_list_for_each(other, &pending->roles, link) {
		if (strcmp(other->name, name) == 0 && strcmp(other->identity, a.identity) != 0) {
			return luaL_error(L, "role('%s', ...): already bound to another monitor",
					  name);
		}
	}
	static const char *const fields[] = {"identity", "policy", "fallback"};
	lua_pushnil(L);
	for (; lua_next(L, 2) != 0; lua_pop(L, 1)) {
		if (shale_lua_name_index(fields, sizeof(fields) / sizeof(fields[0]),
					 shale_lua_key_name(L, -2)) < 0) {
			shale_lua_item_error(L, "role('%s', ...): no field '%s'", name,
					     shale_lua_key_name(L, -2));
		}
	}
	STAGE(pending, &pending->roles, a);
	return 0;
}

static const struct lua_pending_group *find_group(const struct shale_lua_pending *set,
						  const char *name) {
	const struct lua_pending_group *g;
	wl_list_for_each_reverse(g, &set->groups, link) {
		if (strcmp(g->name, name) == 0) {
			return g;
		}
	}
	return NULL;
}

void shale_lua_keep_group(struct shale_lua_pending *pending, const struct lua_pending_keep *keep) {
	const struct lua_pending_group *live = find_group(pending->live, keep->name);
	if (live != NULL && find_group(pending, keep->name) == NULL) {
		struct lua_pending_group kept = *live;
		STAGE(pending, &pending->groups, kept);
	}
}

/* group(name, {role=desktop, ...}): table keys are role names, values are
 * the desktop name to activate on that role's monitor. */
int shale_lua_call_group(lua_State *L) {
	struct shale_lua_pending *pending = shale_lua_pending_from_registry(L);
	const char *name = luaL_checkstring(L, 1);
	luaL_checktype(L, 2, LUA_TTABLE);

	struct lua_pending_group a = {0};
	STAGE_STR(L, a.name, name, "group name");

	lua_pushnil(L);
	while (lua_next(L, 2) != 0) {
		if (lua_type(L, -2) != LUA_TSTRING) {
			return luaL_error(L, "group('%s', ...): keys must be strings", name);
		}
		if (lua_type(L, -1) != LUA_TSTRING) {
			return luaL_error(L, "group('%s', ...): values must be strings", name);
		}
		if (a.member_count >= SHALE_MAX_GROUP_MEMBERS) {
			return luaL_error(L, "group('%s', ...): more than %d members", name,
					  SHALE_MAX_GROUP_MEMBERS);
		}
		const char *role_name = lua_tostring(L, -2);
		const char *desktop_name = lua_tostring(L, -1);
		STAGE_STR(L, a.member_roles[a.member_count], role_name, "group role");
		STAGE_STR(L, a.member_desktops[a.member_count], desktop_name, "group desktop");
		a.member_count++;
		lua_pop(L, 1);
	}
	STAGE(pending, &pending->groups, a);
	return 0;
}

int shale_lua_call_monitors(lua_State *L) {
	struct shale_lua_pending *pending = shale_lua_pending_from_registry(L);
	struct shale_server *server = pending->server;
	lua_newtable(L);
	int idx = 1;
	for (struct shale_monitor *m = server->mon_head; m != NULL; m = m->next) {
		if (m->output == NULL) {
			continue;
		}
		char identity[SHALE_MONITOR_IDENTITY_SIZE];
		shale_monitor_identity_string(m, identity, sizeof(identity));
		lua_pushstring(L, identity);
		lua_rawseti(L, -2, idx++);
	}
	return 1;
}
