// SPDX-License-Identifier: BSD-2-Clause
/* on(): Lua functions that shale calls after a change, with the objects of the event stream. */
#include <stdlib.h>
#include <string.h>
#include <yyjson.h>

#include "lua_internal.h"
#include "events/events.h"

/* A pattern on a longer text can stop shale for seconds: the time limit does not reach into it. */
#define TEXT_BYTES 200
/* on("exit"): no kind of record, and the turns pass it by. */
#define KIND_EXIT SHALE_RECORD_KINDS

/* The object as a table. A null is no key. */
static void push_value(lua_State *L, yyjson_mut_val *value) {
	luaL_checkstack(L, 3, "object");
	size_t i, max;
	yyjson_mut_val *key, *item;
	if (yyjson_mut_is_obj(value)) {
		lua_newtable(L);
		yyjson_mut_obj_foreach(value, i, max, key, item) {
			push_value(L, item);
			lua_setfield(L, -2, yyjson_mut_get_str(key));
		}
	} else if (yyjson_mut_is_arr(value)) {
		lua_newtable(L);
		yyjson_mut_arr_foreach(value, i, max, item) {
			push_value(L, item);
			lua_rawseti(L, -2, (int)i + 1);
		}
	} else if (yyjson_mut_is_str(value)) {
		const char *text = yyjson_mut_get_str(value);
		size_t length = yyjson_mut_get_len(value);
		if (length > TEXT_BYTES) {
			length = TEXT_BYTES;
			while (((unsigned char)text[length] & 0xc0) == 0x80) {
				length--; /* not in the middle of a character */
			}
		}
		lua_pushlstring(L, text, length);
	} else if (yyjson_mut_is_bool(value)) {
		lua_pushboolean(L, yyjson_mut_get_bool(value));
	} else if (yyjson_mut_is_num(value)) {
		lua_pushnumber(L, yyjson_mut_get_num(value));
	} else {
		lua_pushnil(L);
	}
}

void shale_lua_push_json(lua_State *L, const char *text, size_t length) {
	yyjson_doc *answer = yyjson_read(text, length, 0);
	yyjson_mut_doc *doc = yyjson_doc_mut_copy(answer, NULL);
	yyjson_doc_free(answer);
	push_value(L, yyjson_mut_doc_get_root(doc));
	yyjson_mut_doc_free(doc);
}

static void push_record(lua_State *L, const struct shale_events *events,
			enum shale_record_kind kind, const struct shale_record *record) {
	yyjson_mut_doc *doc = yyjson_mut_doc_new(NULL);
	push_value(L, shale_record_value(doc, events, &shale_record_types[kind], record));
	yyjson_mut_doc_free(doc);
}

static enum shale_record_kind check_kind(lua_State *L) {
	const char *name = luaL_checkstring(L, 1);
	for (int kind = 0; kind < SHALE_RECORD_KINDS; kind++) {
		if (strcmp(shale_record_types[kind].name, name) == 0) {
			return kind;
		}
	}
	luaL_error(L,
		   "no kind '%s', only monitor, workspace, subspace, window, tab, card, thumbnail, "
		   "focus, stack, overview, pick_place, session and device, and exit for on()%s",
		   name, ipc_renamed("on()", name));
	return SHALE_RECORD_KINDS;
}

/* on("window", function(new, old) ... end), on("exit", function() ... end) */
int shale_lua_call_on(lua_State *L) {
	struct shale_lua_pending *pending = shale_lua_pending_from_registry(L);
	bool at_exit = strcmp(luaL_checkstring(L, 1), "exit") == 0;
	struct lua_pending_hook hook = {.kind = (int)(at_exit ? KIND_EXIT : check_kind(L))};
	luaL_checktype(L, 2, LUA_TFUNCTION);
	shale_lua_push_where(L);
	SHALE_STR_COPY(hook.where, lua_tostring(L, -1));
	lua_pushvalue(L, 2);
	hook.function = luaL_ref(L, LUA_REGISTRYINDEX);
	STAGE(pending, &pending->hooks, hook);
	return 0;
}

static void push_records(lua_State *L, const struct shale_events *events,
			 enum shale_record_kind kind, const struct shale_records *records) {
	if (!shale_record_types[kind].single) {
		lua_newtable(L);
	} else if (records->count == 0) {
		lua_pushnil(L);
	} else {
		push_record(L, events, kind, shale_records_row(records, 0));
		return;
	}
	for (size_t i = 0; i < records->count; i++) {
		const struct shale_record *record = shale_records_row(records, i);
		push_record(L, events, kind, record);
		lua_rawseti(L, -2, (int)record->id);
	}
}

/* shale.get("window"): the objects of a kind by id, or its one object, nil for none. */
int shale_lua_call_get(lua_State *L) {
	const struct shale_events *events = shale_lua_need_call(L, "shale.get")->server->events;
	enum shale_record_kind kind = check_kind(L);
	const struct shale_records *records = &events->records[kind];
	if (events->followed || !(SHALE_EVENTS_ON_DEMAND & (1U << kind))) {
		push_records(L, events, kind, records);
		return 1;
	}
	struct shale_records live = {.size = shale_record_types[kind].size};
	shale_record_types[kind].collect(events->server, records, &live);
	push_records(L, events, kind, &live);
	free(live.rows);
	return 1;
}

static bool is_watched(const struct shale_lua_pending *config, enum shale_record_kind kind) {
	const struct lua_pending_hook *hook;
	wl_list_for_each(hook, &config->hooks, link) {
		if (hook->kind == (int)kind && hook->strikes < SHALE_LUA_STRIKES) {
			return true;
		}
	}
	return false;
}

bool shale_lua_has_hook(struct shale_server *server, unsigned int kinds) {
	const struct shale_lua_pending *config = server->lua_applied;
	if (config == NULL || config->L == NULL || server->hooks_off) {
		return false;
	}
	for (int kind = 0; kind < SHALE_RECORD_KINDS; kind++) {
		if ((kinds & (1U << kind)) && is_watched(config, kind)) {
			return true;
		}
	}
	return false;
}

/* Adds what changed since the last turn to the table at index 1, as new, old, new, old, and returns
 * how many. The registry keeps the objects of the last turn: the old ones of the next. */
static int take_changes(lua_State *L, struct shale_lua_pending *config,
			enum shale_record_kind kind) {
	const struct shale_events *events = config->server->events;
	const struct shale_records *records = &events->records[kind];
	bool first = config->seen[kind] == 0;
	if (first) {
		lua_newtable(L);
		config->seen[kind] = luaL_ref(L, LUA_REGISTRYINDEX);
	}
	lua_rawgeti(L, LUA_REGISTRYINDEX, config->seen[kind]);
	int seen = lua_gettop(L), count = 0;
	for (size_t i = 0; i < records->count; i++) {
		const struct shale_record *record = shale_records_row(records, i);
		if (!first && record->revision <= config->seen_revision) {
			continue;
		}
		push_record(L, events, kind, record);
		if (!first) {
			lua_pushvalue(L, -1);
			lua_rawseti(L, 1, 2 * count + 1);
			lua_rawgeti(L, seen, (int)record->id);
			lua_rawseti(L, 1, 2 * ++count);
		}
		lua_rawseti(L, seen, (int)record->id);
	}
	size_t next = 0;
	lua_pushnil(L);
	while (lua_next(L, seen) != 0) {
		uint32_t id = (uint32_t)lua_tonumber(L, -2);
		if (shale_records_find(records, id, &next) != NULL) {
			lua_pop(L, 1);
			continue;
		}
		lua_rawseti(L, 1, 2 * ++count);
		lua_pushnil(L);
		lua_rawseti(L, 1, 2 * count - 1);
		lua_pushnil(L);
		lua_rawseti(L, seen, (int)id);
	}
	lua_settop(L, 1);
	return count;
}

/* The time limit is for all calls of the turn: a hundred windows can change in one. */
static void run_hook(lua_State *L, struct lua_pending_hook *hook, int count) {
	struct shale_lua_pending *config = shale_lua_pending_from_registry(L);
	const char *name = hook->kind == KIND_EXIT ? "exit" : shale_record_types[hook->kind].name;
	const char *what = lua_pushfstring(L, "on('%s'): ", name);
	shale_lua_start_call(config);
	for (int i = 0; i < count && !config->fatal; i++) {
		lua_rawgeti(L, LUA_REGISTRYINDEX, hook->function);
		lua_rawgeti(L, 1, 2 * i + 1);
		lua_rawgeti(L, 1, 2 * i + 2);
		shale_lua_end_call(config, lua_pcall(L, 2, 0, 0), what);
	}
	lua_sethook(L, NULL, 0, 0);
	if (!config->fatal) {
		hook->strikes = 0;
	} else if (++hook->strikes == SHALE_LUA_STRIKES) {
		shale_lua_report_error(
		    config, lua_pushfstring(L,
					    "%s%stoo slow three times in a row, off until the "
					    "next load of the config",
					    what, hook->where));
	}
	lua_settop(L, 1);
}

struct turn {
	struct shale_lua_pending *config;
	bool call;
};

static int run_turn(lua_State *L) {
	const struct turn *turn = lua_touserdata(L, 1);
	struct shale_lua_pending *config = turn->config;
	for (int kind = 0; kind < SHALE_RECORD_KINDS; kind++) {
		if (!is_watched(config, kind)) {
			continue;
		}
		lua_settop(L, 0);
		lua_newtable(L);
		int count = take_changes(L, config, kind);
		struct lua_pending_hook *hook;
		wl_list_for_each(hook, &config->hooks, link) {
			if (turn->call && count > 0 && hook->kind == kind &&
			    hook->strikes < SHALE_LUA_STRIKES) {
				run_hook(L, hook, count);
			}
		}
	}
	return 0;
}

void shale_lua_run_hooks(struct shale_server *server, bool call) {
	struct shale_lua_pending *config = server->lua_applied;
	if (config == NULL || config->L == NULL || wl_list_empty(&config->hooks) ||
	    server->hooks_off || config->seen_revision == server->events->revision) {
		return;
	}
	struct turn turn = {config, call};
	/* Protected: without memory for an object, Lua would end shale. */
	shale_lua_end_call(config, lua_cpcall(config->L, run_turn, &turn), "on(): ");
	config->seen_revision = server->events->revision;
}

static int run_exit(lua_State *L) {
	struct shale_lua_pending *config = lua_touserdata(L, 1);
	lua_settop(L, 0);
	lua_newtable(L); /* no new and no old */
	struct lua_pending_hook *hook;
	wl_list_for_each(hook, &config->hooks, link) {
		if (hook->kind == KIND_EXIT) {
			run_hook(L, hook, 1);
		}
	}
	return 0;
}

void shale_lua_run_exit(struct shale_server *server) {
	struct shale_lua_pending *config = server->lua_applied;
	if (config != NULL && config->L != NULL && !server->hooks_off) {
		shale_lua_end_call(config, lua_cpcall(config->L, run_exit, config), "on(): ");
	}
}
