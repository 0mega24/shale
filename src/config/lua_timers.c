// SPDX-License-Identifier: BSD-2-Clause
/* shale.after(): a Lua function that shale calls once, after a time. */
#include <stdlib.h>
#include <wayland-server-core.h>

#include "config/lua_internal.h"

#define MIN_MS 10
#define MAX_MS (24 * 60 * 60 * 1000)
#define MAX_TIMERS 64

static void drop_timer(lua_State *L, struct lua_pending_timer *timer) {
	if (timer->source != NULL) {
		wl_event_source_remove(timer->source);
	}
	luaL_unref(L, LUA_REGISTRYINDEX, timer->function);
	wl_list_remove(&timer->link);
	free(timer);
}

void shale_lua_stop_timers(struct shale_lua_pending *config) {
	struct lua_pending_timer *timer, *tmp;
	wl_list_for_each_safe(timer, tmp, &config->timers, link) {
		drop_timer(config->L, timer);
	}
}

static int run_timer(void *data) {
	struct lua_pending_timer *timer = data;
	struct shale_lua_pending *config = timer->config;
	lua_State *L = config->L;
	lua_rawgeti(L, LUA_REGISTRYINDEX, timer->function);
	drop_timer(L, timer); /* first: the function can start the next one, or stop this one */
	shale_lua_call_function(config, "shale.after(): ");
	if (!config->fatal) {
		config->slow_timers = 0;
	} else if (++config->slow_timers == SHALE_LUA_STRIKES) {
		shale_lua_report_error(config, "shale.after(): too slow three times in a row, off "
					       "until the next load of the config");
		shale_lua_stop_timers(config);
	}
	return 0;
}

static void start_timer(struct lua_pending_timer *timer) {
	struct wl_event_loop *loop = wl_display_get_event_loop(timer->config->server->wl_display);
	timer->source = wl_event_loop_add_timer(loop, run_timer, timer);
	if (timer->source != NULL) {
		wl_event_source_timer_update(timer->source, timer->ms);
	}
}

static bool is_off(const struct shale_lua_pending *config) {
	return config->server->hooks_off || config->slow_timers == SHALE_LUA_STRIKES;
}

/* The time of those from the load starts here: before, nobody knows that the config is good. */
void shale_lua_start_timers(struct shale_lua_pending *config) {
	if (is_off(config)) {
		shale_lua_stop_timers(config);
		return;
	}
	struct lua_pending_timer *timer;
	wl_list_for_each(timer, &config->timers, link) {
		start_timer(timer);
	}
}

/* What shale.after() returns. */
static int stop_one(lua_State *L) {
	struct shale_lua_pending *config = shale_lua_pending_from_registry(L);
	int number = (int)lua_tointeger(L, lua_upvalueindex(1));
	struct lua_pending_timer *timer;
	wl_list_for_each(timer, &config->timers, link) {
		if (timer->number == number) {
			drop_timer(L, timer);
			break;
		}
	}
	return 0;
}

/* shale.after(500, function() ... end), also in the load. */
int shale_lua_call_after(lua_State *L) {
	struct shale_lua_pending *config = shale_lua_pending_from_registry(L);
	int ms = (int)shale_lua_check_number(L, 1, "the time of shale.after()", MIN_MS, MAX_MS);
	luaL_checktype(L, 2, LUA_TFUNCTION);
	if (wl_list_length(&config->timers) == MAX_TIMERS) {
		return luaL_error(L, "shale.after(): %d functions wait already", MAX_TIMERS);
	}
	int number = ++config->last_timer;
	if (!config->loaded || !is_off(config)) {
		lua_pushvalue(L, 2);
		struct lua_pending_timer timer = {.config = config,
						  .function = luaL_ref(L, LUA_REGISTRYINDEX),
						  .ms = ms,
						  .number = number};
		STAGE(config, &config->timers, timer);
		if (config->loaded) {
			struct lua_pending_timer *last;
			last = wl_container_of(config->timers.prev, last, link);
			start_timer(last);
		}
	}
	lua_pushinteger(L, number);
	lua_pushcclosure(L, stop_one, 1);
	return 1;
}
