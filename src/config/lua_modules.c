// SPDX-License-Identifier: BSD-2-Clause
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#include "config/lua_internal.h"

#define PLUGIN_LIMIT_MS 500

struct module_text {
	const char *name, *path, *text;
	size_t len;
};

static void stage_module(struct shale_lua_pending *pending, const struct module_text *from) {
	struct lua_module *m = shale_xcalloc(1, sizeof(*m) + from->len);
	SHALE_STR_COPY(m->name, from->name);
	SHALE_STR_COPY(m->path, from->path);
	m->module = pending->module;
	m->len = from->len;
	memcpy(m->text, from->text, from->len);
	wl_list_insert(pending->modules.prev, &m->link);
}

/* Compiles the text and stages it as the text of the module that loads now. */
static int load_module_text(lua_State *L, const struct module_text *from, const char *note) {
	const char *chunk = lua_pushfstring(L, "@%s%s", from->path, note);
	if (luaL_loadbuffer(L, from->text, from->len, chunk) != LUA_OK) {
		return luaL_error(L, "error loading module '%s' from file '%s':\n\t%s", from->name,
				  from->path, lua_tostring(L, -1));
	}
	stage_module(shale_lua_pending_from_registry(L), from);
	return 1;
}

/* Replaces the file loader of require(): the same search, and it keeps the text that it runs. */
static int l_load_module(lua_State *L) {
	const char *name = luaL_checkstring(L, 1);
	struct shale_lua_pending *pending = shale_lua_pending_from_registry(L);
	const struct lua_module *good = pending->last_good;
	if (good != NULL) {
		pending->last_good = NULL;
		return load_module_text(
		    L, &(struct module_text){good->name, good->path, good->text, good->len},
		    " (last good)");
	}
	lua_getglobal(L, "package");
	lua_getfield(L, -1, "searchpath");
	lua_pushvalue(L, 1);
	lua_getfield(L, -3, "path");
	lua_call(L, 2, 2);
	if (lua_isnil(L, -2)) {
		return 1; /* where it looked */
	}
	const char *path = lua_tostring(L, -2);
	FILE *f = fopen(path, "r");
	if (f == NULL) {
		return luaL_error(L, "cannot read %s", path);
	}
	luaL_Buffer buffer;
	luaL_buffinit(L, &buffer);
	char chunk[4096];
	size_t n;
	do {
		n = fread(chunk, 1, sizeof(chunk), f);
		luaL_addlstring(&buffer, chunk, n);
	} while (n == sizeof(chunk));
	bool ok = ferror(f) == 0;
	fclose(f);
	luaL_pushresult(&buffer);
	if (!ok) {
		return luaL_error(L, "cannot read %s", path);
	}
	size_t len;
	const char *text = lua_tolstring(L, -1, &len);
	return load_module_text(L, &(struct module_text){name, path, text, len}, "");
}

/* Runs Lua's require of the name at index 1. After an error nothing of the module is left. */
static int run_require(lua_State *L, struct shale_lua_pending *pending) {
	int caller = pending->module;
	int module = pending->module = ++pending->module_count;
	lua_pushvalue(L, lua_upvalueindex(1));
	lua_pushvalue(L, 1);
	int status = lua_pcall(L, 1, 1, 0);
	pending->module = caller;
	if (status != LUA_OK) {
		shale_lua_drop_module(pending, module);
		if (lua_isstring(L, 1)) {
			lua_getfield(L, LUA_REGISTRYINDEX, "_LOADED");
			lua_pushnil(L);
			lua_setfield(L, -2, lua_tostring(L, 1));
			lua_pop(L, 1);
		}
	}
	return status;
}

/* The text that the module had in the live config, or NULL. */
static const struct lua_module *live_module(struct shale_lua_pending *pending, const char *name) {
	const struct lua_module *m;
	wl_list_for_each(m, &pending->live->modules, link) {
		if (strcmp(m->name, name) == 0) {
			return m;
		}
	}
	return NULL;
}

/* A function of a module, at startup. An error in a call from init.lua costs only that call; other
 * callers get it as usual. */
static int l_module_function(lua_State *L) {
	struct shale_lua_pending *pending = shale_lua_pending_from_registry(L);
	lua_Debug ar;
	bool from_init = true; /* a tail call of init.lua leaves no caller */
	if (lua_getstack(L, 1, &ar)) {
		lua_getinfo(L, "S", &ar);
		from_init = ar.source[0] == '@' && strcmp(ar.source + 1, pending->init_path) == 0;
	}
	int nargs = lua_gettop(L);
	lua_pushvalue(L, lua_upvalueindex(1));
	lua_insert(L, 1);
	if (!from_init || pending->loaded) {
		lua_call(L, nargs, LUA_MULTRET);
	} else if (!shale_lua_settle(L, lua_pcall(L, nargs, LUA_MULTRET, 0), false, "")) {
		shale_lua_push_stand_in(L);
		return 1;
	}
	return lua_gettop(L);
}

/* Puts l_module_function in front of the module on the stack top if it is a function, or of each
 * function in it if it is a table. */
static void guard_module(lua_State *L) {
	int table = lua_gettop(L);
	if (lua_isfunction(L, table)) {
		lua_pushcclosure(L, l_module_function, 1);
		return;
	}
	if (!lua_istable(L, table)) {
		return;
	}
	lua_pushnil(L);
	while (lua_next(L, table) != 0) {
		if (lua_isfunction(L, -1)) {
			lua_pushcclosure(L, l_module_function, 1);
			lua_pushvalue(L, -2);
			lua_insert(L, -2);
			lua_rawset(L, table);
		} else {
			lua_pop(L, 1);
		}
	}
}

static bool is_loop_error(lua_State *L) {
	const char *msg = lua_tostring(L, -1);
	return msg != NULL && strstr(msg, "loop or previous error loading module") != NULL;
}

static bool is_missing_error(lua_State *L, const char *name) {
	const char *msg = lua_tostring(L, -1);
	const char *want = lua_pushfstring(L, "module '%s' not found:", name);
	bool same = msg != NULL && strncmp(msg, want, strlen(want)) == 0;
	lua_pop(L, 1);
	return same;
}

/* require() that goes on without a module which does not load: with the last good text of it, else
 * with the stand-in. */
static int l_require(lua_State *L) {
	struct shale_lua_pending *pending = shale_lua_pending_from_registry(L);
	lua_settop(L, 1);
	bool optional = shale_lua_called_by_pcall(L);
	lua_getfield(L, LUA_REGISTRYINDEX, "_LOADED");
	lua_getfield(L, 2, shale_lua_key_name(L, 1));
	if (lua_toboolean(L, -1)) { /* loaded, or an error for a module that loads now */
		lua_pushvalue(L, lua_upvalueindex(1));
		lua_pushvalue(L, 1);
		lua_call(L, 1, 1);
		pending->stand_ins += shale_lua_is_stand_in(L, -1);
		return 1;
	}
	if (pending->loaded) {
		return luaL_error(L, "require('%s') works only while the config loads",
				  shale_lua_key_name(L, 1));
	}
	const struct lua_module *good = live_module(pending, shale_lua_key_name(L, 1));
	int stand_ins = pending->stand_ins;
	int status = run_require(L, pending);
	/* A pcall takes the error of a module that did not work before, and that of a loop: such a
	 * module can load later. */
	bool raise = optional && status != LUA_OK && (good == NULL || is_loop_error(L));
	/* A module that got the stand-in fails because of another one, which is reported. */
	if (raise && status == LUA_ERRRUN && !pending->fatal && stand_ins == pending->stand_ins &&
	    !is_loop_error(L) && !is_missing_error(L, shale_lua_key_name(L, 1))) {
		shale_lua_report_caught(L, pending, shale_lua_key_name(L, 1));
	}
	if (raise && good != NULL && !pending->fatal) {
		lua_getfield(L, LUA_REGISTRYINDEX, "shale_looped");
		shale_lua_push_where(L);
		lua_pushfstring(L, "%s%s", lua_tostring(L, -1), lua_tostring(L, -3));
		lua_setfield(L, -3, good->name);
		lua_pop(L, 2);
	}
	if (shale_lua_settle(L, status, raise, "")) {
		if (pending->startup) {
			guard_module(L);
			lua_pushvalue(L, -1);
			lua_setfield(L, 2, shale_lua_key_name(L, 1));
		}
		return 1;
	}
	if (good != NULL) {
		pending->last_good = good;
		bool ok = shale_lua_settle(L, run_require(L, pending), false, "");
		pending->last_good = NULL;
		if (ok) {
			return 1;
		}
		pending->keep_live = true;
	}
	pending->stand_ins++;
	shale_lua_push_stand_in(L);
	if (lua_isstring(L, 1)) {
		lua_pushvalue(L, -1);
		lua_setfield(L, 2, lua_tostring(L, 1));
	}
	/* The module may hold the lock stage: keep the live idle list if no other file sets one. */
	shale_lua_keep_later(pending, "", shale_lua_keep_idle, "");
	return 1;
}

/* Takes back the module and all that it loaded. Another require of one of these loads it again. */
static void undo_modules(lua_State *L, struct shale_lua_pending *pending, int first) {
	const struct lua_module *m;
	lua_getfield(L, LUA_REGISTRYINDEX, "_LOADED");
	wl_list_for_each(m, &pending->modules, link) {
		if (m->module >= first) {
			lua_pushnil(L);
			lua_setfield(L, -2, m->name);
		}
	}
	lua_pop(L, 1);
	for (int module = first; module <= pending->module_count; module++) {
		shale_lua_drop_module(pending, module);
	}
}

/* Arguments: the name, the options. An error of the file is reported by require() already. */
static int run_plugin(lua_State *L) {
	const char *name = lua_tostring(L, 1);
	lua_getglobal(L, "require");
	lua_pushfstring(L, "plugins.%s", name);
	lua_call(L, 1, 1);
	if (shale_lua_is_stand_in(L, -1)) {
		return 0;
	}
	if (!lua_isfunction(L, -1)) {
		return luaL_error(L, "plugins/%s/init.lua must return a function", name);
	}
	lua_pushvalue(L, 2);
	lua_call(L, 1, 0);
	return 0;
}

/* plugin("name", {...}): plugins/name/init.lua returns a function that takes the options. After an
 * error or at the time limit nothing of the plugin is left, and the config goes on. */
int shale_lua_call_plugin(lua_State *L) {
	struct shale_lua_pending *pending = shale_lua_pending_from_registry(L);
	const char *name = luaL_checkstring(L, 1);
	if (name[0] == '\0' || strpbrk(name, "./") != NULL) {
		return luaL_error(L, "'%s' is no name of a folder in plugins/", name);
	}
	lua_settop(L, 2);
	if (lua_isnil(L, 2)) {
		lua_newtable(L);
		lua_replace(L, 2);
	}
	luaL_checktype(L, 2, LUA_TTABLE);
	lua_getfield(L, 2, "enabled");
	if (!lua_isnil(L, -1) && !lua_isboolean(L, -1)) {
		return luaL_error(L, "plugin() option 'enabled' must be a boolean");
	}
	if (lua_isboolean(L, -1) && !lua_toboolean(L, -1)) {
		return 0;
	}
	lua_settop(L, 2);
	lua_pushcfunction(L, run_plugin);
	lua_insert(L, 1);
	int caller = pending->module;
	int module = pending->module = ++pending->module_count;
	bool keep_live = pending->keep_live;
	struct shale_lua_running outer = shale_lua_push_limit(
	    L, (struct shale_lua_limit){.clock = CLOCK_THREAD_CPUTIME_ID,
					.ms = PLUGIN_LIMIT_MS,
					.error = "the plugin exceeded 500 ms"});
	int status = lua_pcall(L, 2, 0, 0);
	shale_lua_pop_limit(L, &outer);
	pending->module = caller;
	pending->keep_live = keep_live;
	if (status == LUA_OK) {
		return 0;
	}
	pending->fatal = status == LUA_ERRMEM;
	undo_modules(L, pending, module);
	return lua_error(L);
}

static char *real_folder(const char *file) {
	const char *slash = strrchr(file, '/');
	if (slash == NULL) {
		return realpath(".", NULL);
	}
	char *dir = strndup(file, (size_t)(slash - file) + 1);
	char *real = dir != NULL ? realpath(dir, NULL) : NULL;
	free(dir);
	return real;
}

/* The file exists and its folder is that of init.lua, or below it. The file may be a link. */
static bool is_config_file(const struct shale_lua_pending *pending, const char *file) {
	if (access(file, F_OK) != 0) {
		return false;
	}
	char *config = real_folder(pending->init_path);
	char *dir = real_folder(file);
	size_t len = config != NULL ? strlen(config) : 0;
	bool below = len > 0 && dir != NULL && strncmp(dir, config, len) == 0 &&
		     (dir[len] == '/' || dir[len] == '\0');
	free(config);
	free(dir);
	return below;
}

/* dofile() that reports a broken config file even when a pcall takes the error. */
static int l_dofile(lua_State *L) {
	struct shale_lua_pending *pending = shale_lua_pending_from_registry(L);
	lua_settop(L, 1);
	lua_pushvalue(L, lua_upvalueindex(1));
	lua_pushvalue(L, 1);
	int status = lua_pcall(L, 1, LUA_MULTRET, 0);
	if (status == LUA_OK) {
		return lua_gettop(L) - 1;
	}
	const char *file = lua_tostring(L, 1);
	if (status == LUA_ERRRUN && !pending->fatal && file != NULL &&
	    is_config_file(pending, file)) {
		lua_settop(L, 2);
		shale_lua_report_caught(L, pending, file);
	}
	return lua_error(L);
}

/* A live module that hit a loop and did not load after it would lose its settings. */
void shale_lua_report_looped(lua_State *L, struct shale_lua_pending *pending) {
	lua_getfield(L, LUA_REGISTRYINDEX, "_LOADED");
	lua_getfield(L, LUA_REGISTRYINDEX, "shale_looped");
	int looped = lua_gettop(L);
	lua_pushnil(L);
	while (lua_next(L, looped) != 0) {
		lua_pushvalue(L, -2);
		lua_rawget(L, looped - 1);
		if (!lua_toboolean(L, -1)) {
			shale_lua_report_error(pending, lua_tostring(L, -2));
			pending->keep_live = true;
		}
		lua_pop(L, 2);
	}
	lua_pop(L, 2);
}

/* The loader's own require() and dofile(), and what the error reports need. */
void shale_lua_register_modules(lua_State *L) {
	lua_newtable(L);
	lua_setfield(L, LUA_REGISTRYINDEX, "shale_caught");
	lua_newtable(L);
	lua_setfield(L, LUA_REGISTRYINDEX, "shale_looped");
	lua_getglobal(L, "pcall");
	lua_setfield(L, LUA_REGISTRYINDEX, "shale_pcall");
	lua_getglobal(L, "require");
	lua_pushcclosure(L, l_require, 1);
	lua_setglobal(L, "require");
	lua_getglobal(L, "dofile");
	lua_pushcclosure(L, l_dofile, 1);
	lua_setglobal(L, "dofile");
	lua_getglobal(L, "package");
	lua_getfield(L, -1, "loaders");
	lua_pushcfunction(L, l_load_module);
	lua_rawseti(L, -2, 2);
	lua_pop(L, 2);
	shale_lua_create_stand_in(L);
}
