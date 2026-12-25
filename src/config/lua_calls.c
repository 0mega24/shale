// SPDX-License-Identifier: BSD-2-Clause
/* Lua functions that run after the load: the time limit, what would block shale, and shale.run().
 */
#include <lualib.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <time.h>

#include "lua_internal.h"

#define LIMIT_HOOK_COUNT 10000

/* Only one piece of Lua runs at a time: the compositor is single-threaded, and a command that a
 * call runs is inside its limit. A plugin has its own limit inside that of the load. */
static struct shale_lua_running running;

static void limit_hook(lua_State *L, lua_Debug *ar) {
	(void)ar;
	struct timespec now;
	clock_gettime(running.limit.clock, &now);
	if (now.tv_sec < running.end.tv_sec ||
	    (now.tv_sec == running.end.tv_sec && now.tv_nsec < running.end.tv_nsec)) {
		return;
	}
	/* Raise on every instruction from now on, so code that catches the error with pcall cannot
	 * run on. */
	lua_sethook(L, limit_hook, LUA_MASKCOUNT, 1);
	shale_lua_pending_from_registry(L)->fatal = true;
	shale_lua_push_where(L); /* luaL_error names the caller, and init.lua has none */
	lua_pushstring(L, running.limit.error);
	lua_concat(L, 2);
	lua_error(L);
}

void shale_lua_start_limit(lua_State *L, struct shale_lua_limit limit) {
	running.limit = limit;
	clock_gettime(limit.clock, &running.end);
	running.end.tv_sec += limit.ms / 1000;
	running.end.tv_nsec += limit.ms % 1000 * 1000000L;
	if (running.end.tv_nsec >= 1000000000L) {
		running.end.tv_sec++;
		running.end.tv_nsec -= 1000000000L;
	}
	lua_sethook(L, limit_hook, LUA_MASKCOUNT, LIMIT_HOOK_COUNT);
}

struct shale_lua_running shale_lua_push_limit(lua_State *L, struct shale_lua_limit limit) {
	struct shale_lua_running outer = running;
	shale_lua_start_limit(L, limit);
	return outer;
}

void shale_lua_pop_limit(lua_State *L, const struct shale_lua_running *outer) {
	running = *outer;
	lua_sethook(L, limit_hook, LUA_MASKCOUNT, LIMIT_HOOK_COUNT);
}

void shale_lua_start_call(struct shale_lua_pending *config) {
	config->fatal = false;
	config->raise = false;
	shale_lua_start_limit(config->L, SHALE_LUA_CALL_LIMIT);
}

bool shale_lua_end_call(struct shale_lua_pending *config, int status, const char *what) {
	if (status == LUA_OK) {
		return true;
	}
	const char *msg = lua_tostring(config->L, -1);
	if (msg == NULL) {
		msg = "unknown Lua error";
	}
	shale_lua_report_error(config, lua_pushfstring(config->L, "%s%s", what, msg));
	lua_pop(config->L, 2);
	return false;
}

bool shale_lua_call_function(struct shale_lua_pending *config, const char *what) {
	shale_lua_start_call(config);
	int status = lua_pcall(config->L, 0, 0, 0);
	lua_sethook(config->L, NULL, 0, 0);
	return shale_lua_end_call(config, status, what);
}

void shale_lua_run_bind(struct shale_server *server, const struct shale_binding *b) {
	struct shale_lua_pending *config = server->lua_applied;
	if (b->lua_function == 0 || config == NULL || config->L == NULL) {
		return;
	}
	lua_State *L = config->L;
	/* The call can remove the bind. */
	const char *what = lua_pushfstring(L, "bind('%s'): ", b->combo);
	lua_rawgeti(L, LUA_REGISTRYINDEX, b->lua_function);
	if (!shale_lua_call_function(config, what)) {
		shale_bindings_stop_repeat(server);
	}
	lua_settop(L, 0);
}

struct shale_lua_pending *shale_lua_need_call(lua_State *L, const char *name) {
	struct shale_lua_pending *config = shale_lua_pending_from_registry(L);
	if (!config->loaded) {
		luaL_error(L, "%s works only in a function that runs after the load, as in bind()",
			   name);
	}
	if (config->arranges) {
		luaL_error(L, "%s does not work in the function of a layout", name);
	}
	return config;
}

/* The words of shalec are on the stack, the first `own` ones not from the caller. Pushes the
 * answer, or raises the error. */
static int run_words(lua_State *L, const char *name, int own) {
	struct shale_lua_pending *config = shale_lua_need_call(L, name);
	int argc = lua_gettop(L);
	if (argc <= own || argc > IPC_MAX_ARGV) {
		return luaL_error(L, "%s takes 1 to %d words", name, IPC_MAX_ARGV - own);
	}
	char *argv[IPC_MAX_ARGV];
	for (int i = 0; i < argc; i++) {
		size_t len;
		argv[i] = (char *)luaL_checklstring(L, i + 1, &len);
		if (strlen(argv[i]) != len || !shale_is_text(argv[i])) {
			return luaL_error(L, "word %d is not UTF-8 text", i + 1 - own);
		}
	}
	lua_State *outer = config->caller;
	config->caller = L;
	/* The ids are those in the objects of shale.get() and of the event stream. */
	struct ipc_response response = shale_ipc_run(config->server, argc, argv);
	config->caller = outer;
	luaL_where(L, 1);
	if (response.payload != NULL) {
		lua_pushstring(L, response.payload);
	} else {
		lua_pushliteral(L, "");
	}
	free(response.payload);
	if (!response.ok) {
		lua_concat(L, 2);
		return lua_error(L);
	}
	return 1;
}

/* shale.run("node", "-f", "west") */
int shale_lua_call_run(lua_State *L) { return run_words(L, "shale.run", 0); }

/* shale.query("-T"): the answer of shalec query as a table. */
int shale_lua_call_query(lua_State *L) {
	luaL_checkstack(L, 1, "query");
	lua_pushliteral(L, "query");
	lua_insert(L, 1);
	run_words(L, "shale.query", 1);
	size_t length;
	const char *text = lua_tolstring(L, -1, &length);
	shale_lua_push_json(L, text, length);
	return 1;
}

/* shale.spawn("foot"): a shell command that shale does not wait for. */
int shale_lua_call_spawn(lua_State *L) {
	struct shale_lua_pending *config = shale_lua_need_call(L, "shale.spawn");
	if (shale_spawn_command(&config->server->children, luaL_checkstring(L, 1)) < 0) {
		return luaL_error(L, "cannot start a process");
	}
	return 0;
}

enum guard_kind {
	GUARD_NEVER, /* waits for a process, or ends shale */
	GUARD_PATH,  /* a path at 1: only a plain file does not wait */
	GUARD_NAMED, /* the same, and without a path it does not wait */
	GUARD_FILE,  /* a file at 1 */
};

static const struct guard {
	const char *table; /* NULL is the metatable of files */
	const char *name;
	enum guard_kind kind;
} guards[] = {
    {"os", "execute", GUARD_NEVER}, {"os", "exit", GUARD_NEVER},   {"io", "popen", GUARD_NEVER},
    {"io", "read", GUARD_NEVER},    {"io", "open", GUARD_PATH},	   {"io", "lines", GUARD_PATH},
    {"io", "input", GUARD_NAMED},   {"io", "output", GUARD_NAMED}, {"_G", "dofile", GUARD_PATH},
    {"_G", "loadfile", GUARD_PATH}, {NULL, "read", GUARD_FILE},	   {NULL, "lines", GUARD_FILE},
    {NULL, "close", GUARD_FILE},
};

static bool would_block(lua_State *L, enum guard_kind kind) {
	struct stat st;
	if (kind == GUARD_NEVER) {
		return true;
	}
	if (kind == GUARD_PATH || kind == GUARD_NAMED) {
		const char *path = lua_tostring(L, 1);
		if (path == NULL) {
			return kind == GUARD_PATH;
		}
		return stat(path, &st) == 0 && !S_ISREG(st.st_mode);
	}
	FILE **file = (FILE **)luaL_checkudata(L, 1, LUA_FILEHANDLE);
	return *file != NULL && (fstat(fileno(*file), &st) != 0 || !S_ISREG(st.st_mode));
}

static int l_guarded(lua_State *L) {
	const struct guard *guard = lua_touserdata(L, lua_upvalueindex(2));
	if (shale_lua_pending_from_registry(L)->loaded && would_block(L, guard->kind)) {
		return luaL_error(L, "%s would stop shale here, shale.spawn starts a program",
				  guard->name);
	}
	lua_pushvalue(L, lua_upvalueindex(1));
	lua_insert(L, 1);
	lua_call(L, lua_gettop(L) - 1, LUA_MULTRET);
	return lua_gettop(L);
}

/* No way around the limit: compiled code calls no hook, and ffi calls C. */
static const char *closed_lua = "package.preload.ffi, package.loaded.jit, jit = nil\n"
				"debug.sethook = nil\n";

void shale_lua_register_calls(lua_State *L) {
	(void)luaL_dostring(L, closed_lua);
	for (size_t i = 0; i < sizeof(guards) / sizeof(guards[0]); i++) {
		if (guards[i].table != NULL) {
			lua_getglobal(L, guards[i].table);
		} else {
			luaL_getmetatable(L, LUA_FILEHANDLE);
		}
		lua_getfield(L, -1, guards[i].name);
		lua_pushlightuserdata(L, (void *)&guards[i]);
		lua_pushcclosure(L, l_guarded, 2);
		lua_setfield(L, -2, guards[i].name);
		lua_pop(L, 1);
	}
}
