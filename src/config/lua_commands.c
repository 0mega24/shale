// SPDX-License-Identifier: BSD-2-Clause
/* command(): a Lua function with a name, for shalec lua NAME and for a function that calls it. */
#include <string.h>

#include "config/lua_internal.h"
#include "ipc.h"
#include "ipc/strbuf.h"

#define NAME_BYTES "abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789_-."
#define MAX_DEPTH 8

static const struct lua_pending_command *find_command(const struct shale_lua_pending *config,
						      const char *name) {
	const struct lua_pending_command *command;
	wl_list_for_each(command, &config->commands, link) {
		if (strcmp(command->name, name) == 0) {
			return command;
		}
	}
	return NULL;
}

/* command("next", function(args) ... return text end) */
int shale_lua_call_command(lua_State *L) {
	struct shale_lua_pending *pending = shale_lua_pending_from_registry(L);
	struct lua_pending_command command = {0};
	size_t length;
	const char *name = luaL_checklstring(L, 1, &length);
	if (length == 0 || strspn(name, NAME_BYTES) != length) {
		return luaL_error(L, "command('%s'): a name has letters, digits, _, - and . only",
				  name);
	}
	STAGE_STR(L, command.name, name, "command name");
	luaL_checktype(L, 2, LUA_TFUNCTION);
	if (find_command(pending, name) != NULL) {
		return luaL_error(L, "command('%s'): there is one with this name already", name);
	}
	lua_pushvalue(L, 2);
	command.function = luaL_ref(L, LUA_REGISTRYINDEX);
	STAGE(pending, &pending->commands, command);
	return 0;
}

struct command_call {
	int function;
	const struct ipc_lua_command *words;
	char *answer;
};

static int call_command(lua_State *L) {
	struct command_call *call = lua_touserdata(L, 1);
	const char *name = call->words->name;
	lua_rawgeti(L, LUA_REGISTRYINDEX, call->function);
	lua_newtable(L);
	for (int i = 0; i < call->words->arg_count; i++) {
		lua_pushstring(L, call->words->args[i]);
		lua_rawseti(L, -2, i + 1);
	}
	lua_call(L, 1, 1);
	if (lua_isnil(L, -1)) {
		return 0;
	}
	size_t length;
	const char *text = lua_tolstring(L, -1, &length);
	if (text == NULL) {
		return luaL_error(L, "command('%s') returned a %s, not a text", name,
				  luaL_typename(L, -1));
	}
	if (strlen(text) != length) {
		return luaL_error(L, "command('%s') returned a text with a zero byte", name);
	}
	call->answer = strdup(text);
	return 0;
}

static struct ipc_response refuse_name(const struct shale_lua_pending *config, const char *name) {
	struct strbuf text;
	sb_init(&text);
	sb_appendf(&text, "no command '%s'", name);
	if (config == NULL || wl_list_empty(&config->commands)) {
		sb_append(&text, ": no command() in the config");
		return (struct ipc_response){IPC_EXEC_ERROR, text.data};
	}
	const char *before = ", there are: ";
	const struct lua_pending_command *command;
	wl_list_for_each(command, &config->commands, link) {
		sb_appendf(&text, "%s%s", before, command->name);
		before = ", ";
	}
	return (struct ipc_response){IPC_EXEC_ERROR, text.data};
}

/* An error goes to the caller, and not into the list of config errors. */
struct ipc_response shale_lua_run_command(struct shale_server *server,
					  const struct ipc_lua_command *words) {
	struct shale_lua_pending *config = server->lua_applied;
	const struct lua_pending_command *command = NULL;
	if (config != NULL) {
		command = find_command(config, words->name);
	}
	if (command == NULL) {
		return refuse_name(config, words->name);
	}
	if (config->depth == MAX_DEPTH) {
		return (struct ipc_response){IPC_EXEC_ERROR,
					     strdup("commands call each other more than 8 deep")};
	}
	struct command_call call = {.function = command->function, .words = words};
	/* From another function: in its coroutine, and inside its time limit. */
	lua_State *caller = config->caller;
	lua_State *L = caller;
	if (caller == NULL) {
		L = config->L;
		shale_lua_start_call(config);
	}
	config->depth++;
	int status = lua_cpcall(L, call_command, &call);
	config->depth--;
	struct ipc_response response = {IPC_OK, call.answer};
	if (status != LUA_OK) {
		const char *error = lua_tostring(L, -1);
		if (error == NULL) {
			error = "unknown Lua error";
		}
		response = (struct ipc_response){IPC_EXEC_ERROR, strdup(error)};
		lua_pop(L, 1);
	}
	if (caller == NULL) {
		lua_sethook(L, NULL, 0, 0);
	}
	return response;
}
