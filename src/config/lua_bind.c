// SPDX-License-Identifier: BSD-2-Clause
#include <math.h>
#include <stdio.h>
#include <string.h>
#include <wlr/xwayland.h>

#include "lua_internal.h"

const struct lua_pending_bind *shale_lua_find_bind(const struct shale_lua_pending *set,
						   const char *combo) {
	const struct lua_pending_bind *b;
	wl_list_for_each_reverse(b, &set->binds, link) {
		if (strcmp(b->combo, combo) == 0) {
			return b;
		}
	}
	return NULL;
}

/* The bind() of the keys that the last load applied. A built-in one does not count: kept alone, it
 * would leave a session with a single bind. */
static const struct lua_pending_bind *live_bind(const struct shale_lua_pending *pending,
						const char *combo) {
	return pending->live->builtin_binds ? NULL : shale_lua_find_bind(pending->live, combo);
}

void shale_lua_keep_bind(struct shale_lua_pending *pending, const struct lua_pending_keep *keep) {
	const struct lua_pending_bind *live = live_bind(pending, keep->name);
	/* A function can not move to the new state. */
	if (live != NULL && live->function == 0 &&
	    shale_lua_find_bind(pending, keep->name) == NULL) {
		struct lua_pending_bind kept = *live;
		STAGE(pending, &pending->binds, kept);
	}
}

/* The text of the option at the top of the stack, or false for anything that is no label. */
static bool read_label(lua_State *L, char *label, size_t size) {
	size_t length = 0;
	const char *text = lua_type(L, -1) == LUA_TSTRING ? lua_tolstring(L, -1, &length) : "";
	if (length == 0 || length >= size || strlen(text) != length) {
		return false;
	}
	memcpy(label, text, length + 1);
	return true;
}

/* Reads the options table of bind() or gesture() at index 3. A field left out stays -1 and inherits
 * the global value when the key fires; repeats=false wins over the timing fields. A bad option is
 * skipped: its field keeps the live value, and the key still works. */
static void bind_options(lua_State *L, struct lua_pending_bind *b, const char *caller) {
	if (lua_isnoneornil(L, 3)) {
		return;
	}
	if (lua_type(L, 3) != LUA_TTABLE) {
		shale_lua_item_error(L, "%s() options must be a table", caller);
		return;
	}
	const struct lua_pending_bind *live =
	    live_bind(shale_lua_pending_from_registry(L), lua_tostring(L, 1));
	bool disable = false;
	lua_pushnil(L);
	while (lua_next(L, 3) != 0) {
		const char *key = shale_lua_key_name(L, -2);
		lua_Number n = lua_type(L, -1) == LUA_TNUMBER ? lua_tonumber(L, -1) : -1;
		bool is_ms = n >= 0 && n <= INT_MAX && n == floor(n);
		if (strcmp(key, "label") == 0) {
			if (!read_label(L, b->options.label, sizeof(b->options.label))) {
				shale_lua_item_error(
				    L, "%s() option 'label' must be a text of 1 to %d bytes",
				    caller, (int)sizeof(b->options.label) - 1);
				SHALE_STR_COPY(b->options.label,
					       live != NULL ? live->options.label : "");
			}
		} else if (strcmp(caller, "gesture") == 0) { /* it is not held */
			shale_lua_item_error(L, "gesture() has no option '%s'", key);
		} else if (strcmp(key, "while_locked") == 0) {
			b->options.while_locked = lua_toboolean(L, -1) != 0;
			const char *combo = lua_tostring(L, 1);
			if (lua_type(L, -1) != LUA_TBOOLEAN) {
				shale_lua_item_error(
				    L, "bind() option 'while_locked' must be a boolean");
				b->options.while_locked =
				    live != NULL && live->options.while_locked;
			} else if (b->options.while_locked &&
				   !shale_binding_can_run_locked(combo)) {
				shale_lua_item_error(L,
						     "bind() option 'while_locked' is for one key "
						     "with its modifiers, not for '%s'",
						     combo);
				b->options.while_locked = false;
			}
		} else if (strcmp(key, "repeats") == 0) {
			if (lua_type(L, -1) == LUA_TBOOLEAN) {
				disable = !lua_toboolean(L, -1);
			} else {
				shale_lua_item_error(L,
						     "bind() option 'repeats' must be a boolean");
				disable = live != NULL && live->options.repeat_delay_ms == 0;
			}
		} else if (strcmp(key, "repeat_delay_ms") == 0 && is_ms) {
			b->options.repeat_delay_ms = (int)n;
		} else if (strcmp(key, "repeat_interval_ms") == 0 && is_ms) {
			b->options.repeat_interval_ms = (int)n;
		} else if (strcmp(key, "repeat_delay_ms") == 0) {
			shale_lua_item_error(
			    L, "bind() option '%s' must be an integer of 0 or more", key);
			b->options.repeat_delay_ms =
			    live != NULL ? live->options.repeat_delay_ms : -1;
		} else if (strcmp(key, "repeat_interval_ms") == 0) {
			shale_lua_item_error(
			    L, "bind() option '%s' must be an integer of 0 or more", key);
			b->options.repeat_interval_ms =
			    live != NULL ? live->options.repeat_interval_ms : -1;
		} else {
			shale_lua_item_error(L, "bind() has no option '%s'", key);
		}
		lua_pop(L, 1);
	}
	if (disable) {
		b->options.repeat_delay_ms = 0;
	}
}

/* The function at index 2, and where it is in the file for the list of binds. */
static void bind_function(lua_State *L, struct lua_pending_bind *b) {
	lua_Debug ar;
	lua_pushvalue(L, 2);
	lua_getinfo(L, ">S", &ar);
	const char *file = strrchr(ar.short_src, '/');
	if (file != NULL) {
		file++;
	} else {
		file = ar.short_src;
	}
	b->argc = 2;
	SHALE_STR_COPY(b->argv[0], "function");
	snprintf(b->argv[1], sizeof(b->argv[1]), "%s:%d", file, ar.linedefined);
	lua_pushvalue(L, 2);
	b->function = luaL_ref(L, LUA_REGISTRYINDEX);
}

static int stage_bind(lua_State *L, const char *caller) {
	struct shale_lua_pending *pending = shale_lua_pending_from_registry(L);
	const char *combo = luaL_checkstring(L, 1);
	bool function = lua_isfunction(L, 2);
	if (!function && !lua_isstring(L, 2)) {
		return luaL_argerror(L, 2, "command or function expected");
	}

	char err[128];
	if (!shale_binding_check(combo, err, sizeof(err))) {
		return luaL_error(L, "bind('%s'): %s", combo, err);
	}

	struct lua_pending_bind b = {.options = SHALE_BIND_OPTIONS_NONE};
	bind_options(L, &b, caller);
	STAGE_STR(L, b.combo, combo, "bind combo");
	if (function) {
		bind_function(L, &b);
	} else {
		b.argc = 3;
		SHALE_STR_COPY(b.argv[0], "/bin/sh");
		SHALE_STR_COPY(b.argv[1], "-c");
		STAGE_STR(L, b.argv[2], lua_tostring(L, 2), "bind command");
	}
	STAGE(pending, &pending->binds, b);
	return 0;
}

int shale_lua_call_bind(lua_State *L) { return stage_bind(L, "bind"); }

/* gesture("swipe:3:left", command or function): a bind with the name of a gesture for its keys. */
int shale_lua_call_gesture(lua_State *L) {
	const char *name = luaL_checkstring(L, 1);
	if (shale_gesture_from_name(name) == XKB_KEY_NoSymbol) {
		return luaL_error(
		    L,
		    "gesture('%s'): no such gesture; swipe:3:left (or right, up, down; 3 to 5 "
		    "fingers) or pinch:2:in (or out; 2 to 5)",
		    name);
	}
	return stage_bind(L, "gesture");
}

void shale_lua_skip_rule(struct shale_lua_pending *pending, const char *pattern) {
	struct lua_pending_rule r = {.skipped = true};
	if (strlen(pattern) < sizeof(r.pattern)) {
		SHALE_STR_COPY(r.pattern, pattern);
		STAGE(pending, &pending->rules, r);
	}
}

static bool sets_rule(struct shale_lua_pending *pending, const char *pattern) {
	struct lua_pending_rule *r;
	wl_list_for_each(r, &pending->rules, link) {
		if (!r->skipped && strcmp(r->pattern, pattern) == 0) {
			return true;
		}
	}
	return false;
}

/* Puts the live rules of the pattern in the place of a skipped one. */
void shale_lua_keep_rules(struct shale_lua_pending *pending) {
	struct lua_pending_rule *r, *tmp;
	wl_list_for_each(r, &pending->rules, link) {
		if (!r->skipped) {
			continue;
		}
		bool set = sets_rule(pending, r->pattern);
		const struct lua_pending_rule *live;
		wl_list_for_each(live, &pending->live->rules, link) {
			if (!set && strcmp(live->pattern, r->pattern) == 0) {
				struct lua_pending_rule kept = *live;
				kept.where[0] = '\0';
				STAGE(pending, &r->link, kept);
			}
		}
	}
	wl_list_for_each_safe(r, tmp, &pending->rules, link) {
		if (r->skipped) {
			wl_list_remove(&r->link);
			free(r);
		}
	}
}

/* The value that a live rule with this pattern has for the option key, or NULL. */
static const char *live_rule_option(const struct shale_lua_pending *pending,
				    struct shale_config_kv rule, char *out, size_t out_len) {
	const struct lua_pending_rule *live;
	wl_list_for_each(live, &pending->live->rules, link) {
		if (strcmp(live->pattern, rule.value) == 0 &&
		    shale_rule_option_value(live->options, out, out_len, rule.key)) {
			return out;
		}
	}
	return NULL;
}

/* rule(pattern, {key=value, ...}): flattens the options table into the same
 * space-separated "key=value" string shale_rule_add already expects. A bad option is skipped. */
int shale_lua_call_rule(lua_State *L) {
	struct shale_lua_pending *pending = shale_lua_pending_from_registry(L);
	const char *pattern = luaL_checkstring(L, 1);
	luaL_checktype(L, 2, LUA_TTABLE);

	struct lua_pending_rule r = {0};
	STAGE_STR(L, r.pattern, pattern, "rule pattern");
	/* Sorted, each with a space after it: a table has no order, and a reload compares the text.
	 */
	char options[sizeof(r.options) + 1] = "";
	size_t used = 0;

	lua_pushnil(L);
	for (; lua_next(L, 2) != 0; lua_pop(L, 1)) {
		if (lua_type(L, -2) != LUA_TSTRING) {
			shale_lua_item_error(L, "rule('%s', ...): option keys must be strings",
					     pattern);
			continue;
		}
		const char *key = lua_tostring(L, -2);
		const char *val = shale_lua_value_to_string(L, -1);
		char live[sizeof(r.options)];
		char err[384];
		if (val == NULL) {
			snprintf(err, sizeof(err), "option '%.127s' has an unsupported value type",
				 key);
		}
		if (val == NULL || !shale_rule_option_check((struct shale_config_kv){key, val}, err,
							    sizeof(err))) {
			shale_lua_item_error(L, "rule('%s', ...): %s", pattern, err);
			val = live_rule_option(pending, (struct shale_config_kv){key, pattern},
					       live, sizeof(live));
			if (val == NULL) {
				continue;
			}
		}
		char option[sizeof(options)];
		size_t len = (size_t)snprintf(option, sizeof(option), "%s=%s ", key, val);
		if (used + len >= sizeof(options)) {
			return luaL_error(L, "rule options are longer than %d bytes",
					  (int)sizeof(r.options) - 1);
		}
		size_t at = 0;
		while (at < used && strcmp(options + at, option) < 0) {
			at += strcspn(options + at, " ") + 1;
		}
		memmove(options + at + len, options + at, used - at + 1);
		memcpy(options + at, option, len);
		used += len;
	}
	if (used > 0) {
		memcpy(r.options, options, used - 1);
	}
	shale_lua_push_where(L);
	SHALE_STR_COPY(r.where, lua_tostring(L, -1));
	STAGE(pending, &pending->rules, r);
	return 0;
}
