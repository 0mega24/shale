// SPDX-License-Identifier: BSD-2-Clause
#include <luajit.h>
#include <lualib.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <time.h>

#include "config/lua_internal.h"

#define EVAL_DEADLINE_SEC 2
#define EVAL_HOOK_COUNT 10000

static const char *default_init_lua = "bind(\"super+Return\", \"foot\")\n"
				      "bind(\"super+shift+q\", \"shalec node -k\")\n"
				      "bind(\"super+h\", \"shalec node -f west\")\n"
				      "bind(\"super+j\", \"shalec node -f south\")\n"
				      "bind(\"super+k\", \"shalec node -f north\")\n"
				      "bind(\"super+l\", \"shalec node -f east\")\n"
				      "for i = 1, 9 do\n"
				      "  bind(\"super+\" .. i, \"shalec desktop -f \" .. i)\n"
				      "end\n";

/* Callers fill obj on the C stack and link a copy as the last step: a Lua error that a pcall
 * catches then leaves nothing staged and nothing to free. */
void shale_lua_stage_link(struct wl_list *list, const void *obj, size_t size) {
	struct wl_list *link = shale_xcalloc(1, size);
	memcpy(link, obj, size);
	wl_list_insert(list->prev, link);
}

static struct shale_lua_pending *pending_create(struct shale_server *server) {
	struct shale_lua_pending *pending = shale_xcalloc(1, sizeof(*pending));
	pending->server = server;
	wl_list_init(&pending->keeps);
	wl_list_init(&pending->binds);
	wl_list_init(&pending->rules);
	wl_list_init(&pending->configs);
	wl_list_init(&pending->profiles);
	wl_list_init(&pending->monitors);
	wl_list_init(&pending->autostarts);
	wl_list_init(&pending->roles);
	wl_list_init(&pending->groups);
	wl_list_init(&pending->idles);
	wl_list_init(&pending->modules);
	return pending;
}

/* The items of a new load, beside those that the last one applied: none before the first. */
static struct shale_lua_pending *start_load(struct shale_server *server) {
	if (server->lua_applied == NULL) {
		server->lua_applied = pending_create(server);
	}
	struct shale_lua_pending *pending = pending_create(server);
	pending->live = server->lua_applied;
	return pending;
}

/* Frees the items of the module; -1 is all of them. */
void shale_lua_drop_items(struct wl_list *list, int module) {
	struct wl_list *link = list->next;
	while (link != list) {
		struct pending_item item;
		memcpy(&item, link, sizeof(item));
		if (module < 0 || item.module == module) {
			wl_list_remove(link);
			free(link);
		}
		link = item.link.next;
	}
}

/* Frees what the module staged; a module of -1 is all of them. */
void shale_lua_drop_module(struct shale_lua_pending *pending, int module) {
	shale_lua_drop_items(&pending->keeps, module);
	shale_lua_drop_items(&pending->binds, module);
	shale_lua_drop_items(&pending->rules, module);
	shale_lua_drop_items(&pending->configs, module);
	shale_lua_drop_items(&pending->profiles, module);
	shale_lua_drop_items(&pending->monitors, module);
	shale_lua_drop_items(&pending->autostarts, module);
	shale_lua_drop_items(&pending->roles, module);
	shale_lua_drop_items(&pending->groups, module);
	shale_lua_drop_items(&pending->idles, module);
	shale_lua_drop_items(&pending->modules, module);
}

static void pending_destroy(struct shale_lua_pending *pending) {
	shale_lua_drop_module(pending, -1);
	free(pending);
}

static void apply(struct shale_lua_pending *pending) {
	struct shale_server *server = pending->server;
	shale_lua_apply_pending(pending);
	shale_lua_drop_items(&pending->keeps, -1);
	pending->live = NULL;
	pending_destroy(server->lua_applied);
	server->lua_applied = pending;
}

void shale_lua_keep_later(struct shale_lua_pending *pending, const char *scope, keep_fn fn,
			  const char *name) {
	struct lua_pending_keep keep = {.fn = fn};
	if (strlen(scope) >= sizeof(keep.scope) || strlen(name) >= sizeof(keep.name)) {
		return; /* longer than any live item */
	}
	SHALE_STR_COPY(keep.scope, scope);
	SHALE_STR_COPY(keep.name, name);
	STAGE(pending, &pending->keeps, keep);
}

static void resolve_init_lua_path(char *out, size_t outlen) {
	const char *xdg = getenv("XDG_CONFIG_HOME");
	if (xdg != NULL && xdg[0] != '\0') {
		snprintf(out, outlen, "%s/shale/init.lua", xdg);
		return;
	}
	const char *home = getenv("HOME");
	if (home == NULL) {
		home = "";
	}
	snprintf(out, outlen, "%s/.config/shale/init.lua", home);
}

static void add_require_path(lua_State *L, const char *script_path) {
	const char *slash = strrchr(script_path, '/');
	if (slash == NULL) { /* a file in the current directory */
		script_path = ".";
		slash = script_path + 1;
	}
	lua_getglobal(L, "package");
	lua_pushlstring(L, script_path, (size_t)(slash - script_path));
	const char *dir = lua_tostring(L, -1);
	lua_getfield(L, -2, "path");
	lua_pushfstring(L, "%s/\x3f.lua;%s/\x3f/init.lua;%s", dir, dir, lua_tostring(L, -1));
	lua_setfield(L, -4, "path");
	lua_pop(L, 3);
}

/* Only one evaluation runs at a time: the compositor is single-threaded and the state closes
 * before shale_lua_load_and_run returns. */
static struct timespec eval_deadline;

static void eval_deadline_hook(lua_State *L, lua_Debug *ar) {
	(void)ar;
	struct timespec now;
	clock_gettime(CLOCK_MONOTONIC, &now);
	if (now.tv_sec > eval_deadline.tv_sec ||
	    (now.tv_sec == eval_deadline.tv_sec && now.tv_nsec >= eval_deadline.tv_nsec)) {
		/* Raise on every instruction from now on, so code that catches the error with
		 * pcall cannot run on. */
		lua_sethook(L, eval_deadline_hook, LUA_MASKCOUNT, 1);
		shale_lua_pending_from_registry(L)->fatal = true;
		shale_lua_push_where(L); /* luaL_error names the caller, and init.lua has none */
		lua_pushfstring(L, "config evaluation exceeded %d s", EVAL_DEADLINE_SEC);
		lua_concat(L, 2);
		lua_error(L);
	}
}

/* For --check-config: commands do not run, and popen gives an empty stream, so that a config which
 * reads from it goes on. */
static const char *check_mode_lua = "os.execute = function() return 0 end\n"
				    "io.popen = function() return io.open('/dev/null', 'r+') end\n";

/* os.exit for --check-config. It returns, so the check finds the errors behind it too. */
static int l_check_exit(lua_State *L) {
	shale_lua_push_where(L);
	lua_pushliteral(L, "os.exit would end the session");
	lua_concat(L, 2);
	shale_lua_report_error(shale_lua_pending_from_registry(L), lua_tostring(L, -1));
	return 0;
}

/* Reports its errors. A user file starts a new error list; the built-in source (path NULL) adds to
 * the list of the file it replaces. */
enum lua_load_result shale_lua_load_and_run(struct shale_lua_pending *pending, const char *path) {
	struct shale_server *server = pending->server;
	if (path != NULL) {
		FILE *f = fopen(path, "r");
		if (f == NULL) {
			return LUA_LOAD_MISSING;
		}
		fclose(f);
		server->config_errors.count = 0;
	}
	pending->init_path = path != NULL ? path : "";

	lua_State *L = luaL_newstate();
	if (L == NULL) {
		shale_lua_report_error(pending, "failed to create Lua state");
		return LUA_LOAD_FATAL;
	}
	luaL_openlibs(L);
	shale_lua_register_modules(L);
	shale_lua_register_api(L);
	if (path != NULL) {
		add_require_path(L, path);
	}
	lua_pushlightuserdata(L, pending);
	lua_setfield(L, LUA_REGISTRYINDEX, "shale_lua_pending");
	lua_pushlightuserdata(L, server);
	lua_setfield(L, LUA_REGISTRYINDEX, "shale_server");
	if (pending->check) {
		(void)luaL_dostring(L, check_mode_lua);
		lua_getglobal(L, "os");
		lua_pushcfunction(L, l_check_exit);
		lua_setfield(L, -2, "exit");
		lua_pop(L, 1);
	}

	/* LuaJIT does not call hooks in compiled code; the state lives only for this evaluation. */
	luaJIT_setmode(L, 0, LUAJIT_MODE_ENGINE | LUAJIT_MODE_OFF);
	clock_gettime(CLOCK_MONOTONIC, &eval_deadline);
	eval_deadline.tv_sec += EVAL_DEADLINE_SEC;
	lua_sethook(L, eval_deadline_hook, LUA_MASKCOUNT, EVAL_HOOK_COUNT);

	int status;
	if (path != NULL) {
		status = luaL_loadfile(L, path);
	} else {
		status = luaL_loadstring(L, default_init_lua);
	}
	if (status == LUA_OK) {
		status = lua_pcall(L, 0, 0, 0);
	}
	pending->fatal |= status == LUA_ERRMEM;
	enum lua_load_result result = LUA_LOAD_OK;
	if (status != LUA_OK || pending->fatal) {
		const char *msg = status != LUA_OK ? lua_tostring(L, -1) : NULL;
		if (status == LUA_OK || !shale_lua_is_reported(L)) {
			shale_lua_report_error(pending, msg != NULL ? msg : "unknown Lua error");
		}
		result = pending->fatal ? LUA_LOAD_FATAL : LUA_LOAD_ERROR;
	}
	if (result == LUA_LOAD_OK) {
		shale_lua_report_looped(L, pending);
	}
	if (result == LUA_LOAD_OK && pending->keep_live) {
		result = LUA_LOAD_ERROR;
	}
	lua_close(L);
	return result;
}

void shale_lua_init(struct shale_server *server) {
	char user_path[PATH_MAX];
	resolve_init_lua_path(user_path, sizeof(user_path));

	struct shale_lua_pending *pending = start_load(server);
	pending->startup = true;
	enum lua_load_result result = shale_lua_load_and_run(pending, user_path);
	if (result == LUA_LOAD_MISSING) {
		result = shale_lua_load_and_run(pending, "/etc/xdg/shale/init.lua");
	}
	if (result == LUA_LOAD_FATAL) {
		pending_destroy(pending);
		pending = start_load(server);
	}
	apply(pending);
	server->config_loads++;
	shale_events_mark(server, SHALE_EVENTS_SESSION);
}

void shale_lua_finish(struct shale_server *server) {
	if (server->lua_applied != NULL) {
		pending_destroy(server->lua_applied);
		server->lua_applied = NULL;
	}
}

void shale_lua_forget(struct shale_server *server) {
	if (server->lua_applied != NULL) {
		shale_lua_drop_items(&server->lua_applied->binds, -1);
		shale_lua_drop_items(&server->lua_applied->rules, -1);
		shale_lua_drop_items(&server->lua_applied->configs, -1);
	}
}

bool shale_lua_reload(struct shale_server *server) {
	char path[PATH_MAX];
	resolve_init_lua_path(path, sizeof(path));

	struct shale_lua_pending *pending = start_load(server);
	enum lua_load_result result = shale_lua_load_and_run(pending, path);
	if (result == LUA_LOAD_OK) {
		apply(pending);
	} else {
		pending_destroy(pending);
	}
	if (result == LUA_LOAD_MISSING) {
		return true; /* nothing to reload; not an error */
	}
	server->config_loads++;
	shale_events_mark(server, SHALE_EVENTS_SESSION);
	if (server->config_errors.count == 0) {
		return true;
	}
	struct shale_event event = {.type = EVENT_CONFIG_RELOAD_ERROR,
				    .text = server->config_errors.text[0],
				    .errors = &server->config_errors};
	shale_ipc_emit(server, &event);
	return false;
}

int shale_lua_check(const char *path) {
	/* Only the stores that the loader reads: no display, backend or socket. */
	static struct shale_server server;
	wl_list_init(&server.outputs);
	wl_list_init(&server.ipc.connections);
	wl_list_init(&server.hkd.bindings);
	shale_config_init(&server);
	shale_anim_profile_store_init(&server);
	shale_monitor_profile_store_init(&server);
	shale_workspace_group_store_init(&server);
	shale_rule_init(&server);

	struct shale_lua_pending *pending = start_load(&server);
	pending->check = true;
	pending->startup = true; /* an error in one setup() does not hide the next ones */
	char file[PATH_MAX];
	struct stat st;
	if (path == NULL) {
		resolve_init_lua_path(file, sizeof(file));
	} else if (stat(path, &st) == 0 && S_ISDIR(st.st_mode)) {
		snprintf(file, sizeof(file), "%s/init.lua", path);
	} else {
		snprintf(file, sizeof(file), "%s", path);
	}
	enum lua_load_result result = shale_lua_load_and_run(pending, file);
	if (result == LUA_LOAD_MISSING && path == NULL) {
		result = shale_lua_load_and_run(pending, "/etc/xdg/shale/init.lua");
	}
	if (result == LUA_LOAD_MISSING) {
		char err[PATH_MAX + 64];
		snprintf(err, sizeof(err), "cannot read %s", file);
		shale_lua_report_error(pending, err);
	} else if (result != LUA_LOAD_FATAL) {
		shale_lua_resolve_pending(pending);
	}
	pending_destroy(pending);
	shale_lua_finish(&server);
	return server.config_errors.count > 0 ? 1 : 0;
}
