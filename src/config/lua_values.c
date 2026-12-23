// SPDX-License-Identifier: BSD-2-Clause
#include <string.h>

#include "config/lua_internal.h"

/* Copies a config string into its fixed buffer. A value that does not fit is a config error
 * that names the line, never a truncated value. */
void shale_lua_stage_str(lua_State *L, const char *what, char *dst, size_t size, const char *src) {
	size_t len = strlen(src);
	if (len >= size) {
		luaL_error(L, "%s is longer than %d bytes", what, (int)size - 1);
	}
	memcpy(dst, src, len + 1);
}

/* What require() gives for a module that did not load: a table that is empty, and that gives itself
 * for every field, call and operation. The config goes on, and no API call takes it as a value. */
void shale_lua_push_stand_in(lua_State *L) { lua_getfield(L, LUA_REGISTRYINDEX, "shale_stand_in"); }

bool shale_lua_is_stand_in(lua_State *L, int idx) {
	lua_pushvalue(L, idx);
	shale_lua_push_stand_in(L);
	bool same = lua_rawequal(L, -1, -2);
	lua_pop(L, 2);
	return same;
}

static int l_stand_in(lua_State *L) {
	/* "for x in mod.list() do" calls it with two nils: end the loop. */
	if (lua_gettop(L) == 3 && lua_isnil(L, 2) && lua_isnil(L, 3)) {
		return 0;
	}
	shale_lua_push_stand_in(L);
	return 1;
}

void shale_lua_create_stand_in(lua_State *L) {
	static const char *const events[] = {"__index", "__newindex", "__call", "__concat",
					     "__add",	"__sub",      "__mul",	"__div",
					     "__mod",	"__pow",      "__unm"};
	lua_newtable(L);
	lua_newtable(L);
	for (size_t i = 0; i < sizeof(events) / sizeof(events[0]); i++) {
		lua_pushcfunction(L, l_stand_in);
		lua_setfield(L, -2, events[i]);
	}
	lua_setmetatable(L, -2);
	lua_setfield(L, LUA_REGISTRYINDEX, "shale_stand_in");
}

/* The table has no key besides 1 to its length. */
bool shale_lua_is_list(lua_State *L, int idx) {
	size_t count = 0;
	lua_pushnil(L);
	for (; lua_next(L, idx) != 0; lua_pop(L, 1)) {
		count++;
	}
	return count == lua_objlen(L, idx);
}

/* The result borrows the Lua stack slot; a number is converted in place. */
const char *shale_lua_value_to_string(lua_State *L, int idx) {
	switch (lua_type(L, idx)) {
	case LUA_TSTRING:
	case LUA_TNUMBER:
		return lua_tostring(L, idx);
	case LUA_TBOOLEAN:
		return lua_toboolean(L, idx) ? "true" : "false";
	default:
		return NULL;
	}
}

double shale_lua_check_number(lua_State *L, int idx, const char *what, double min, double max) {
	double n = lua_tonumber(L, idx);
	if (!lua_isnumber(L, idx) || !(n >= min && n <= max)) {
		luaL_error(L, "%s must be a number from %f to %f", what, min, max);
	}
	return n;
}

/* The index of name in names, or -1. */
int shale_lua_name_index(const char *const *names, size_t count, const char *name) {
	for (size_t i = 0; i < count; i++) {
		if (strcmp(names[i], name) == 0) {
			return (int)i;
		}
	}
	return -1;
}

/* A table key for lookups and messages; "?" for a key that is not a string. */
const char *shale_lua_key_name(lua_State *L, int idx) {
	return lua_type(L, idx) == LUA_TSTRING ? lua_tostring(L, idx) : "?";
}

bool shale_lua_field_string(lua_State *L, int table_idx, const char *field, char *out,
			    size_t outlen) {
	lua_getfield(L, table_idx, field);
	bool present = !lua_isnil(L, -1);
	if (present) {
		if (lua_type(L, -1) != LUA_TSTRING) {
			luaL_error(L, "%s must be a string", field);
		}
		shale_lua_stage_str(L, field, out, outlen, lua_tostring(L, -1));
	}
	lua_pop(L, 1);
	return present;
}
