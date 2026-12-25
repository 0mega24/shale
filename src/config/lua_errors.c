// SPDX-License-Identifier: BSD-2-Clause
#include <stdarg.h>
#include <stdio.h>
#include <string.h>

#include "lua_internal.h"

struct shale_lua_pending *shale_lua_pending_from_registry(lua_State *L) {
	lua_getfield(L, LUA_REGISTRYINDEX, "shale_lua_pending");
	struct shale_lua_pending *pending = lua_touserdata(L, -1);
	lua_pop(L, 1);
	return pending;
}

/* Adds one error to the list of this load. A control character would break the terse event line. */
void shale_lua_report_error(struct shale_lua_pending *pending, const char *message) {
	struct shale_config_errors *errors = &pending->server->config_errors;
	char text[sizeof(errors->text[0])];
	/* Lua puts the path of a file before the line and the reason: a long error loses its
	 * middle. */
	size_t len = strlen(message), half = sizeof(text) / 2;
	if (len < sizeof(text)) {
		memcpy(text, message, len + 1);
	} else {
		snprintf(text, sizeof(text), "%.*s...%s", (int)half - 4, message,
			 message + len - half);
	}
	for (char *c = text; *c != '\0'; c++) {
		if ((unsigned char)*c < ' ') {
			*c = ' ';
		}
	}
	int listed = errors->count;
	if (listed > SHALE_MAX_CONFIG_ERRORS) {
		listed = SHALE_MAX_CONFIG_ERRORS;
	}
	for (int i = 0; pending->loaded && i < listed; i++) {
		if (strcmp(errors->text[i], text) == 0) {
			return; /* a key that fails again */
		}
	}
	if (pending->check) {
		fprintf(stderr, "%s\n", text);
	} else if (errors->count < SHALE_MAX_CONFIG_ERRORS) {
		memcpy(errors->text[errors->count], text, sizeof(text));
		shale_log_error("config_lua: %s", text);
	}
	errors->count++;
	if (pending->loaded) {
		pending->server->config_call_errors++;
		shale_events_changed(pending->server, SHALE_EVENTS_SESSION);
	}
}

void shale_config_report_error(struct shale_server *server, const char *fmt, ...) {
	char text[sizeof(server->config_errors.text[0])];
	va_list args;
	va_start(args, fmt);
	vsnprintf(text, sizeof(text), fmt, args);
	va_end(args);
	if (server->lua_applied != NULL) {
		shale_lua_report_error(server->lua_applied, text);
	} else { /* no file is read yet */
		shale_log_error("%s", text);
	}
}

/* Pushes "file:line: " of the innermost Lua code that runs, also below pcall and C functions. */
void shale_lua_push_where(lua_State *L) {
	lua_Debug ar;
	for (int level = 0; lua_getstack(L, level, &ar); level++) {
		lua_getinfo(L, "Sl", &ar);
		if (ar.currentline > 0) {
			lua_pushfstring(L, "%s:%d: ", ar.short_src, ar.currentline);
			return;
		}
	}
	lua_pushliteral(L, "");
}

/* The config calls the running C function as pcall(fn, ...). */
bool shale_lua_called_by_pcall(lua_State *L) {
	lua_Debug ar;
	if (!lua_getstack(L, 1, &ar)) {
		return false;
	}
	lua_getinfo(L, "f", &ar);
	lua_getfield(L, LUA_REGISTRYINDEX, "shale_pcall");
	bool same = lua_rawequal(L, -1, -2);
	lua_pop(L, 2);
	return same;
}

/* msg is text, or text after a position ("file:line: ") or before a traceback. */
static bool holds_error(const char *msg, const char *text) {
	size_t len = strlen(text);
	while (strncmp(msg, text, len) != 0 || (msg[len] != '\0' && msg[len] != '\n')) {
		msg = strstr(msg, ": ");
		if (msg == NULL) {
			return false;
		}
		msg += 2;
	}
	return true;
}

/* The error on the stack top is one of shale_caught, which the config raises again. */
bool shale_lua_is_reported(lua_State *L) {
	int top = lua_gettop(L);
	const char *msg = lua_tostring(L, top);
	bool same = false;
	lua_getfield(L, LUA_REGISTRYINDEX, "shale_caught");
	for (int i = (int)lua_objlen(L, -1); i > 0 && !same; i--) {
		lua_rawgeti(L, top + 1, i);
		const char *text = lua_tostring(L, -1);
		same = msg != NULL && text != NULL ? holds_error(msg, text)
						   : lua_rawequal(L, top, -1) != 0;
		lua_pop(L, 1);
	}
	lua_pop(L, 1);
	return same;
}

/* Reports the error on the stack top, which a pcall of the config takes, once: shale_caught holds
 * the first of them. An empty text would match each later error. */
void shale_lua_report_caught(lua_State *L, struct shale_lua_pending *pending, const char *source) {
	if (shale_lua_is_reported(L)) {
		return;
	}
	int top = lua_gettop(L);
	const char *msg = lua_tostring(L, top);
	lua_getfield(L, LUA_REGISTRYINDEX, "shale_caught");
	int count = (int)lua_objlen(L, -1);
	if (count < SHALE_MAX_CONFIG_ERRORS && (msg == NULL || msg[0] != '\0')) {
		lua_pushvalue(L, top);
		lua_rawseti(L, -2, count + 1);
	}
	if (msg == NULL) {
		msg = lua_pushfstring(L, "%s: unknown Lua error", source);
	}
	shale_lua_push_where(L);
	shale_lua_report_error(pending, lua_pushfstring(L, "%s%s", lua_tostring(L, -1), msg));
	lua_settop(L, top);
}

/* Takes the status of a lua_pcall. An error costs only the called item: it is reported with the
 * config line, after what (the call it belongs to), and popped. raise passes it on; a fatal one
 * always goes on. */
bool shale_lua_settle(lua_State *L, int status, bool raise, const char *what) {
	if (status == LUA_OK) {
		return true;
	}
	struct shale_lua_pending *pending = shale_lua_pending_from_registry(L);
	pending->fatal |= status == LUA_ERRMEM;
	if (pending->fatal || raise) {
		lua_error(L);
	}
	if (!shale_lua_is_reported(L)) {
		const char *msg = lua_tostring(L, -1);
		shale_lua_push_where(L);
		shale_lua_report_error(pending,
				       lua_pushfstring(L, "%s%s%s", lua_tostring(L, -1), what,
						       msg != NULL ? msg : "unknown Lua error"));
		lua_pop(L, 2);
	}
	lua_pop(L, 1);
	return false;
}

/* Calls the function below its nargs arguments on the stack for one item. */
bool shale_lua_item_call(lua_State *L, int nargs, const char *what) {
	int status = lua_pcall(L, nargs, 0, 0);
	return shale_lua_settle(L, status, shale_lua_pending_from_registry(L)->raise, what);
}

void shale_lua_item_error(lua_State *L, const char *fmt, ...) {
	va_list args;
	va_start(args, fmt);
	lua_pushvfstring(L, fmt, args);
	va_end(args);
	shale_lua_settle(L, LUA_ERRRUN, shale_lua_pending_from_registry(L)->raise, "");
}
