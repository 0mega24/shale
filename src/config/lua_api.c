// SPDX-License-Identifier: BSD-2-Clause
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "lua_internal.h"

/* {"desk", "laptop"} as the text "desk; laptop", which stays on the stack. */
static const char *list_text(lua_State *L, int index, const char *key) {
	if (!shale_lua_is_list(L, index)) {
		luaL_error(L, "%s must be a list of names", key);
	}
	lua_pushliteral(L, "");
	for (int i = 1; i <= (int)lua_objlen(L, index); i++) {
		lua_pushstring(L, i > 1 ? "; " : "");
		lua_rawgeti(L, index, i);
		if (lua_type(L, -1) != LUA_TSTRING || strchr(lua_tostring(L, -1), ';') != NULL) {
			luaL_error(L, "%s must be a list of names, without a ';'", key);
		}
		lua_concat(L, 3);
	}
	return lua_tostring(L, -1);
}

/* Checks and stages one config write. Arguments: the config_for scope, "device:" and the device of
 * input(), or nil; the key; the value. */
static int config_item(lua_State *L) {
	struct lua_pending_config c = {.scope_kind = PENDING_CONFIG_GLOBAL};
	const char *scope = lua_tostring(L, 1);
	if (lua_type(L, 2) != LUA_TSTRING) {
		return luaL_error(L, "keys must be strings");
	}
	const char *key = lua_tostring(L, 2);
	const char *val = lua_type(L, 3) == LUA_TTABLE && shale_config_is_list(key)
			      ? list_text(L, 3, key)
			      : shale_lua_value_to_string(L, 3);
	if (val == NULL) {
		return luaL_error(L, "%s has an unsupported value type", key);
	}
	const char *checked = key;
	if (scope != NULL && lua_toboolean(L, 4)) {
		c.scope_kind = PENDING_CONFIG_DEVICE;
		STAGE_STR(L, c.scope_name, scope, "device name");
		checked = lua_pushfstring(L, "%s:%s", scope, key);
	} else if (scope != NULL) {
		c.scope_kind = PENDING_CONFIG_MONITOR_OR_SUBSPACE;
		STAGE_STR(L, c.scope_name, scope, "config_for scope");
		/* Which of the two it is, is known when it applies: a monitor can have more keys.
		 */
		checked = lua_pushfstring(L, "monitor:0:%s", key);
	}
	char err[384];
	if (!shale_config_check((struct shale_config_kv){checked, val}, err, sizeof(err))) {
		return luaL_error(L, "%s", err);
	}
	STAGE_STR(L, c.key, key, "config key");
	STAGE_STR(L, c.value, val, "config value");
	shale_lua_push_where(L);
	SHALE_STR_COPY(c.where, lua_tostring(L, -1));
	STAGE(shale_lua_pending_from_registry(L), &shale_lua_pending_from_registry(L)->configs, c);
	return 0;
}

/* Takes the key and the value from the stack top; scope is NULL for a global write. */
static void stage_config(lua_State *L, const char *scope) {
	int value = lua_gettop(L);
	lua_pushcfunction(L, config_item);
	lua_pushstring(L, scope);
	lua_pushvalue(L, value - 1);
	lua_pushvalue(L, value);
	if (!shale_lua_item_call(L, 3, "config: ")) {
		shale_lua_keep_later(shale_lua_pending_from_registry(L), scope != NULL ? scope : "",
				     shale_lua_keep_config, shale_lua_key_name(L, value - 1));
	}
}

static int l_config(lua_State *L) {
	if (lua_type(L, 1) != LUA_TTABLE) {
		luaL_checkstring(L, 1);
		lua_settop(L, 2);
		stage_config(L, NULL);
		return 0;
	}
	lua_pushnil(L);
	while (lua_next(L, 1) != 0) {
		stage_config(L, NULL);
		lua_pop(L, 1);
	}
	return 0;
}

static int l_config_for(lua_State *L) {
	const char *scope = luaL_checkstring(L, 1);
	if (scope[0] == '\0') {
		return luaL_error(L, "config_for scope is empty");
	}
	lua_settop(L, 3);
	stage_config(L, scope);
	return 0;
}

/* input(match, {tap_to_click=..., ...}): the input.* settings of one device, or of one type, and
 * the keymap of a keyboard. */
static int l_input(lua_State *L) {
	const char *match = luaL_checkstring(L, 1);
	luaL_checktype(L, 2, LUA_TTABLE);
	lua_settop(L, 2);
	if (match[0] == '\0') {
		return luaL_error(L, "input(): the device name is empty");
	}
	const char *what = lua_pushfstring(L, "input('%s', ...): ", match);
	const char *scope = lua_pushfstring(L, "device:%s", match);
	lua_pushnil(L);
	for (; lua_next(L, 2) != 0; lua_settop(L, 5)) {
		const char *name = shale_lua_key_name(L, 5);
		const char *key = lua_pushfstring(L, "keyboard.%s", name);
		if (!shale_config_is_keymap_key(key)) {
			lua_pop(L, 1);
			key = lua_pushfstring(L, "input.%s", name);
		}
		lua_pushcfunction(L, config_item);
		lua_pushvalue(L, 4);
		lua_pushvalue(L, 7);
		lua_pushvalue(L, 6);
		lua_pushboolean(L, true);
		if (!shale_lua_item_call(L, 4, what)) {
			shale_lua_keep_later(shale_lua_pending_from_registry(L), scope,
					     shale_lua_keep_config, key);
		}
	}
	return 0;
}

/* The track list at index 3 as a bit mask. */
static uint32_t parse_track_list(lua_State *L) {
	luaL_checktype(L, 3, LUA_TTABLE);
	if (shale_lua_is_stand_in(L, 3)) {
		return (uint32_t)luaL_error(L, "tracks come from a module that did not load");
	}
	static const char *const names[] = {"opacity", "scale", "offset"};
	static const uint32_t bits[] = {SHALE_ANIM_TRACK_OPACITY, SHALE_ANIM_TRACK_SCALE,
					SHALE_ANIM_TRACK_OFFSET};
	uint32_t tracks = 0;
	lua_pushnil(L);
	while (lua_next(L, 3) != 0) {
		int i = shale_lua_name_index(names, sizeof(names) / sizeof(names[0]),
					     shale_lua_key_name(L, -1));
		if (i < 0) {
			return (uint32_t)luaL_error(L, "no track '%s'", shale_lua_key_name(L, -1));
		}
		tracks |= bits[i];
		lua_pop(L, 1);
	}
	return tracks;
}

#define KIND_FIELD(member, type)                                                                   \
	{#member, type, offsetof(struct shale_anim_kind_spec, member),                             \
	 sizeof(((struct shale_anim_kind_spec *)0)->member)}

enum kind_field_type { KIND_UINT, KIND_INT, KIND_DOUBLE, KIND_CURVE, KIND_TRACKS };

static const struct kind_field {
	const char *name;
	enum kind_field_type type;
	size_t offset, size;
} kind_fields[] = {
    KIND_FIELD(duration_ms, KIND_UINT),	 KIND_FIELD(opacity_from, KIND_DOUBLE),
    KIND_FIELD(opacity_to, KIND_DOUBLE), KIND_FIELD(scale_from, KIND_DOUBLE),
    KIND_FIELD(offset_dx, KIND_INT),	 KIND_FIELD(offset_dy, KIND_INT),
    KIND_FIELD(curve, KIND_CURVE),	 KIND_FIELD(tracks, KIND_TRACKS),
};

/* Sets one field. Arguments: the kind spec, the field description, the value. */
static int kind_field_item(lua_State *L) {
	const struct kind_field *field = lua_touserdata(L, 2);
	void *out = (char *)lua_touserdata(L, 1) + field->offset;
	switch (field->type) {
	case KIND_UINT:
		*(uint32_t *)out = (uint32_t)shale_lua_check_number(L, 3, field->name, 0, INT_MAX);
		break;
	case KIND_INT:
		*(int *)out = (int)shale_lua_check_number(L, 3, field->name, -10000, 10000);
		break;
	case KIND_DOUBLE:
		*(double *)out = shale_lua_check_number(L, 3, field->name, -INT_MAX, INT_MAX);
		break;
	case KIND_CURVE: {
		char text[128];
		if (lua_type(L, 3) != LUA_TSTRING) {
			return luaL_error(L, "curve must be a string");
		}
		STAGE_STR(L, text, lua_tostring(L, 3), "curve");
		struct shale_curve curve;
		if (!shale_curve_parse(text, &curve)) {
			return luaL_error(L, "invalid curve '%s'", text);
		}
		*(struct shale_curve *)out = curve;
		break;
	}
	case KIND_TRACKS:
		*(uint32_t *)out = parse_track_list(L);
		break;
	}
	return 0;
}

/* Reads the kind table on the stack top into spec. A bad field gets the value it has in live. */
static void parse_kind_spec(lua_State *L, const char *what, struct shale_anim_kind_spec *spec,
			    const struct shale_anim_kind_spec *live) {
	int table = lua_gettop(L);
	lua_pushnil(L);
	for (; lua_next(L, table) != 0; lua_pop(L, 1)) {
		const struct kind_field *field = NULL;
		for (size_t i = 0; i < sizeof(kind_fields) / sizeof(kind_fields[0]); i++) {
			if (strcmp(kind_fields[i].name, shale_lua_key_name(L, -2)) == 0) {
				field = &kind_fields[i];
			}
		}
		if (field == NULL) {
			shale_lua_item_error(L, "%sno field '%s'", what, shale_lua_key_name(L, -2));
			continue;
		}
		lua_pushcfunction(L, kind_field_item);
		lua_pushlightuserdata(L, spec);
		lua_pushlightuserdata(L, (void *)field);
		lua_pushvalue(L, -4);
		if (!shale_lua_item_call(L, 3, what)) {
			memcpy((char *)spec + field->offset, (const char *)live + field->offset,
			       field->size);
		}
	}
}

static const struct lua_pending_profile *find_profile(const struct shale_lua_pending *set,
						      const char *name) {
	const struct lua_pending_profile *p;
	wl_list_for_each_reverse(p, &set->profiles, link) {
		if (strcmp(p->name, name) == 0) {
			return p;
		}
	}
	return NULL;
}

static bool has_animation(const struct shale_lua_pending *pending, const char *name) {
	struct shale_anim_profile_def def;
	return name[0] == '\0' || find_profile(pending, name) != NULL ||
	       shale_anim_profile_builtin_get(name, &def);
}

void shale_lua_check_animations(struct shale_lua_pending *pending) {
	char err[768], name[256];
	struct lua_pending_config *c, *tmp;
	wl_list_for_each_safe(c, tmp, &pending->configs, link) {
		if (shale_config_is_animation(c->key) && !has_animation(pending, c->value)) {
			snprintf(err, sizeof(err), "%s%s: no animation '%s'%s", c->where, c->key,
				 c->value, ipc_renamed("animation", c->value));
			shale_lua_report_error(pending, err);
			wl_list_remove(&c->link);
			free(c);
		}
	}
	struct lua_pending_rule *r;
	wl_list_for_each(r, &pending->rules, link) {
		if (shale_rule_option_value(r->options, name, sizeof(name), "animation") &&
		    !has_animation(pending, name)) {
			snprintf(err, sizeof(err), "%srule('%s', ...): no animation '%s'%s",
				 r->where, r->pattern, name, ipc_renamed("animation", name));
			shale_lua_report_error(pending, err);
			char *option = strstr(r->options, "animation=");
			char *rest = option + strcspn(option, " ");
			rest += *rest == ' ';
			memmove(option, rest, strlen(rest) + 1);
		}
	}
}

static void keep_profile(struct shale_lua_pending *pending, const struct lua_pending_keep *keep) {
	const struct lua_pending_profile *live = find_profile(pending->live, keep->name);
	if (live != NULL && find_profile(pending, keep->name) == NULL) {
		struct lua_pending_profile kept = *live;
		STAGE(pending, &pending->profiles, kept);
	}
}

/* The word before animation(). */
static int l_profile(lua_State *L) { return luaL_error(L, "profile(): it is animation() now"); }

static int l_animation(lua_State *L) {
	struct shale_lua_pending *pending = shale_lua_pending_from_registry(L);
	struct lua_pending_profile staged = {0};
	STAGE_STR(L, staged.name, luaL_checkstring(L, 1), "animation name");
	luaL_checktype(L, 2, LUA_TTABLE);

	const struct lua_pending_profile *p = find_profile(pending, staged.name);
	if (p != NULL) {
		staged.def = p->def;
	} else if (!shale_anim_profile_builtin_get(staged.name, &staged.def)) {
		shale_anim_profile_builtin_get("default", &staged.def);
	}
	struct shale_anim_profile_def live = staged.def;
	const struct lua_pending_profile *applied = find_profile(pending->live, staged.name);
	if (p == NULL && applied != NULL) {
		live = applied->def;
	}

	static const char *const names[] = {"open", "show", "hide", "close", "geometry"};
	struct shale_anim_profile_def *def = &staged.def;
	struct shale_anim_kind_spec *specs[] = {&def->open, &def->show, &def->hide, &def->close,
						&def->geometry};
	const struct shale_anim_kind_spec *lives[] = {&live.open, &live.show, &live.hide,
						      &live.close, &live.geometry};
	lua_pushnil(L);
	for (; lua_next(L, 2) != 0; lua_pop(L, 1)) {
		int i = shale_lua_name_index(names, sizeof(names) / sizeof(names[0]),
					     shale_lua_key_name(L, -2));
		if (i < 0) {
			shale_lua_item_error(L, "animation('%s', ...): no kind '%s'", staged.name,
					     shale_lua_key_name(L, -2));
		} else if (lua_type(L, -1) != LUA_TTABLE || shale_lua_is_stand_in(L, -1)) {
			shale_lua_item_error(L, "animation('%s', ...): %s must be a table",
					     staged.name, names[i]);
			*specs[i] = *lives[i];
		} else {
			const char *what =
			    lua_pushfstring(L, "animation('%s', ...) %s: ", staged.name, names[i]);
			lua_insert(L, -2);
			parse_kind_spec(L, what, specs[i], lives[i]);
			lua_remove(L, -2);
		}
	}

	STAGE(pending, &pending->profiles, staged);
	return 0;
}

/* Stages one command. Argument: the command. */
static int autostart_item(lua_State *L) {
	struct lua_pending_autostart a;
	if (!lua_isstring(L, 1)) {
		return luaL_error(L, "commands must be strings");
	}
	STAGE_STR(L, a.cmd, lua_tostring(L, 1), "autostart command");
	STAGE(shale_lua_pending_from_registry(L), &shale_lua_pending_from_registry(L)->autostarts,
	      a);
	return 0;
}

static int l_autostart(lua_State *L) {
	bool list = lua_type(L, 1) == LUA_TTABLE;
	int len = list ? (int)lua_objlen(L, 1) : 1;
	if (list && !shale_lua_is_list(L, 1)) {
		shale_lua_item_error(L, "autostart(): commands must be a list");
	}
	for (int i = 1; i <= len; i++) {
		lua_pushcfunction(L, autostart_item);
		if (list) {
			lua_rawgeti(L, 1, i);
		} else {
			lua_pushvalue(L, 1);
		}
		shale_lua_item_call(L, 1, "autostart(): ");
	}
	return 0;
}

/* Reads one idle stage. Arguments: the shale_idle_entry to fill, the stage table. */
static int idle_item(lua_State *L) {
	struct shale_idle_entry *entry = lua_touserdata(L, 1);
	if (lua_type(L, 2) != LUA_TTABLE) {
		return luaL_error(L, "stages must be tables");
	}
	lua_getfield(L, 2, "timeout_ms");
	entry->timeout_ms = (uint32_t)shale_lua_check_number(L, -1, "timeout_ms", 0, INT_MAX);
	if (!shale_lua_field_string(L, 2, "action", entry->action, sizeof(entry->action))) {
		return luaL_error(L, "stage without an action");
	}
	static const char *const powers[] = {[SHALE_IDLE_ON_BATTERY - 1] = "battery",
					     [SHALE_IDLE_PLUGGED_IN - 1] = "plugged_in"};
	entry->power = SHALE_IDLE_ANY_POWER;
	lua_getfield(L, 2, "power");
	if (!lua_isnil(L, -1)) {
		const char *word = lua_tostring(L, -1);
		int i = word != NULL ? shale_lua_name_index(powers, 2, word) : -1;
		if (i < 0) {
			return luaL_error(L, "power must be 'battery' or 'plugged_in', not '%s'",
					  word != NULL ? word : luaL_typename(L, -1));
		}
		entry->power = (enum shale_idle_power)(i + 1);
	}
	return 0;
}

void shale_lua_keep_idle(struct shale_lua_pending *pending, const struct lua_pending_keep *keep) {
	(void)keep;
	if (wl_list_empty(&pending->idles)) {
		struct lua_pending_idle kept = {.bad = true};
		STAGE(pending, &pending->idles, kept);
	}
}

static int l_idle(lua_State *L) {
	struct shale_lua_pending *pending = shale_lua_pending_from_registry(L);
	luaL_checktype(L, 1, LUA_TTABLE);
	int len = (int)lua_objlen(L, 1);
	if (len > SHALE_MAX_IDLE_ENTRIES) {
		return luaL_error(L, "idle(): more than %d entries", SHALE_MAX_IDLE_ENTRIES);
	}
	struct lua_pending_idle idle = {.bad = !shale_lua_is_list(L, 1)};
	if (idle.bad) {
		shale_lua_item_error(L, "idle(): stages must be a list of tables");
	}
	for (int i = 1; i <= len; i++) {
		struct shale_idle_entry entry;
		lua_pushcfunction(L, idle_item);
		lua_pushlightuserdata(L, &entry);
		lua_rawgeti(L, 1, i);
		if (!shale_lua_item_call(L, 2, "idle(): ")) {
			idle.bad = true;
			continue;
		}
		int j = idle.count++;
		for (; j > 0 && idle.entries[j - 1].timeout_ms > entry.timeout_ms; j--) {
			idle.entries[j] = idle.entries[j - 1];
		}
		idle.entries[j] = entry;
	}
	STAGE(pending, &pending->idles, idle);
	return 0;
}

/* keep restores the live item when the whole call is skipped. */
static const struct lua_api {
	const char *name;
	lua_CFunction fn;
	keep_fn keep;
} lua_apis[] = {
    {"bind", shale_lua_call_bind, shale_lua_keep_bind},
    {"gesture", shale_lua_call_gesture, shale_lua_keep_bind},
    {"on", shale_lua_call_on, NULL},
    {"command", shale_lua_call_command, NULL},
    {"layout", shale_lua_call_layout, NULL},
    {"plugin", shale_lua_call_plugin, NULL},
    {"rule", shale_lua_call_rule, NULL},
    {"config", l_config, NULL},
    {"config_for", l_config_for, NULL},
    {"input", l_input, shale_lua_keep_input},
    {"animation", l_animation, keep_profile},
    {"profile", l_profile, NULL},
    {"monitor", shale_lua_call_monitor, shale_lua_keep_monitor},
    {"workspace", shale_lua_call_workspace, shale_lua_keep_workspace},
    {"autostart", l_autostart, NULL},
    {"idle", l_idle, shale_lua_keep_idle},
};

/* Every API function runs through this call, so an error in it does not stop the config. */
static int l_api(lua_State *L) {
	const struct lua_api *api = lua_touserdata(L, lua_upvalueindex(1));
	struct shale_lua_pending *pending = shale_lua_pending_from_registry(L);
	if (pending->loaded) {
		return luaL_error(L, "%s() works only while the config loads, use shale.run()",
				  api->name);
	}
	int nargs = lua_gettop(L);
	luaL_checkstack(L, nargs + 1, api->name);
	bool stand_in = false;
	lua_pushcfunction(L, api->fn);
	for (int i = 1; i <= nargs; i++) {
		stand_in |= shale_lua_is_stand_in(L, i);
		lua_pushvalue(L, i);
	}
	bool raise = shale_lua_called_by_pcall(L);
	pending->raise = raise;
	int status = LUA_ERRRUN;
	if (stand_in) {
		lua_pushfstring(L, "%s(): uses a module that did not load", api->name);
	} else {
		status = lua_pcall(L, nargs, 0, 0);
	}
	if (status == LUA_ERRRUN && lua_isstring(L, -1)) {
		/* Lua cannot name a function that C called: "bad argument #1 to '?'". */
		lua_pushfstring(L, "to '%s'", api->name);
		luaL_gsub(L, lua_tostring(L, -2), "to '?'", lua_tostring(L, -1));
	}
	if (shale_lua_settle(L, status, raise, "")) {
		return 0;
	}
	const char *name = nargs > 0 ? shale_lua_key_name(L, 1) : "";
	if (api->fn == shale_lua_call_rule) {
		shale_lua_skip_rule(pending, name);
	} else if (api->keep != NULL) {
		shale_lua_keep_later(pending, "", api->keep, name);
	}
	return 0;
}

/* Every global that the config calls, and the table shale. */
void shale_lua_register_api(lua_State *L) {
	for (size_t i = 0; i < sizeof(lua_apis) / sizeof(lua_apis[0]); i++) {
		lua_pushlightuserdata(L, (void *)&lua_apis[i]);
		lua_pushcclosure(L, l_api, 1);
		lua_setglobal(L, lua_apis[i].name);
	}
	lua_pushcfunction(L, shale_lua_call_each);
	lua_setglobal(L, "each");
	lua_newtable(L);
	lua_pushcfunction(L, shale_lua_call_monitors);
	lua_setfield(L, -2, "monitors");
	lua_pushcfunction(L, shale_lua_call_get);
	lua_setfield(L, -2, "get");
	lua_pushcfunction(L, shale_lua_call_query);
	lua_setfield(L, -2, "query");
	lua_pushcfunction(L, shale_lua_call_run);
	lua_setfield(L, -2, "run");
	lua_pushcfunction(L, shale_lua_call_spawn);
	lua_setfield(L, -2, "spawn");
	lua_pushcfunction(L, shale_lua_call_after);
	lua_setfield(L, -2, "after");
	lua_setglobal(L, "shale");
}
