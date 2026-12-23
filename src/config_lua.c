// SPDX-License-Identifier: BSD-2-Clause
#include <lauxlib.h>
#include <lua.h>
#include <luajit.h>
#include <lualib.h>
#include <limits.h>
#include <math.h>
#include <stdarg.h>
#include <stddef.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <time.h>
#include <unistd.h>

#include "ipc.h"
#include "shale.h"

#define SHALE_STR_COPY(dst, src) snprintf((dst), sizeof(dst), "%s", (src))
#define STAGE_STR(L, dst, src, what) stage_str((L), (what), (dst), sizeof(dst), (src))
#define EVAL_DEADLINE_SEC 2
#define EVAL_HOOK_COUNT 10000

struct lua_pending_bind {
	struct wl_list link;
	int module;
	char combo[256];
	char argv[SHALE_MAX_BIND_ARGS][256];
	int argc;
	int repeat_delay_ms;
	int repeat_interval_ms;
};

struct lua_pending_rule {
	struct wl_list link;
	int module;
	char pattern[256];
	char options[512];
	bool skipped; /* holds the place of a skipped rule: the first match wins */
};

enum lua_pending_config_scope {
	PENDING_CONFIG_GLOBAL,
	PENDING_CONFIG_MONITOR_OR_DESKTOP,
};

struct lua_pending_config {
	struct wl_list link;
	int module;
	char key[128];
	char value[256];
	enum lua_pending_config_scope scope_kind;
	char scope_name[SHALE_MONITOR_IDENTITY_SIZE]; /* empty for global scope */
	char where[160]; /* "file:line:" of the config call, for reload errors */
};

struct lua_pending_profile {
	struct wl_list link;
	int module;
	char name[64];
	struct shale_anim_profile_def def;
};

/* monitor(identity, opts): one entry per opts field present, staged in
 * declaration order and handed to monitor_profile.c's store as-is. */
struct lua_pending_monitor {
	struct wl_list link;
	int module;
	char identity[SHALE_MONITOR_IDENTITY_SIZE];
	struct shale_monitor_profile_value v;
};

struct lua_pending_autostart {
	struct wl_list link;
	int module;
	char cmd[512];
};

/* role(name, opts): identity-bound role declaration, staged and handed to
 * workspace_group.c's store as-is. */
struct lua_pending_role {
	struct wl_list link;
	int module;
	char identity[SHALE_MONITOR_IDENTITY_SIZE];
	char name[64];
	char fallback_role[64];
	enum shale_monitor_role_policy policy;
};

/* group(name, {role=desktop, ...}): name -> per-role desktop-name mapping. */
struct lua_pending_group {
	struct wl_list link;
	int module;
	char name[64];
	char member_roles[SHALE_MAX_GROUP_MEMBERS][64];
	char member_desktops[SHALE_MAX_GROUP_MEMBERS][64];
	int member_count;
};

/* idle(list): the last one wins. */
struct lua_pending_idle {
	struct wl_list link;
	int module;
	struct shale_idle_entry entries[SHALE_MAX_IDLE_ENTRIES];
	int count;
	bool bad; /* a bad entry: the live list stays, if there is one */
};

/* The text of a module that loaded. The server keeps those of the applied config: a reload runs
 * the old text when the module does not load any more. */
struct lua_module {
	struct wl_list link;
	int module;
	char name[PATH_MAX];
	char path[PATH_MAX];
	size_t len;
	char text[];
};

struct shale_lua_pending;
struct lua_pending_keep;
typedef void (*keep_fn)(struct shale_lua_pending *pending, const struct lua_pending_keep *keep);

/* A skipped item. After the evaluation, fn stages its live value unless the file sets the item in
 * another place. */
struct lua_pending_keep {
	struct wl_list link;
	int module;
	keep_fn fn;
	char scope[SHALE_MONITOR_IDENTITY_SIZE];
	char name[256];
};

struct shale_lua_pending {
	struct shale_server *server;
	int module; /* the require() that runs now, 0 for init.lua; staged items carry it */
	int module_count;
	struct wl_list keeps;
	struct wl_list binds;
	struct wl_list rules;
	struct wl_list configs;
	struct wl_list profiles;
	struct wl_list monitors;
	struct wl_list autostarts;
	struct wl_list roles;
	struct wl_list groups;
	struct wl_list idles;
	struct wl_list modules;
	const struct lua_module *last_good; /* the next module load runs this text, not a file */
	int stand_ins;			    /* how often a require gave the stand-in */
	const char *init_path;
	bool startup;	/* no live config to fall back on */
	bool keep_live; /* a module failed, and its old text too: reject the reload */
	bool raise;	/* the config called the API through pcall and handles the error itself */
	bool fatal;	/* deadline or memory: stop the load, apply nothing */
	bool check;	/* shale --check-config: print each error, commit nothing */
};

struct shale_autostart_entry {
	struct wl_list link;
	char cmd[512];
};

/* The head of every staged item. stage_link and drop_items work on it. */
struct pending_item {
	struct wl_list link;
	int module;
};

#define ASSERT_ITEM(type)                                                                          \
	_Static_assert(offsetof(type, link) == offsetof(struct pending_item, link) &&              \
			   offsetof(type, module) == offsetof(struct pending_item, module),        \
		       "a staged item starts as struct pending_item")
ASSERT_ITEM(struct lua_pending_bind);
ASSERT_ITEM(struct lua_pending_rule);
ASSERT_ITEM(struct lua_pending_config);
ASSERT_ITEM(struct lua_pending_profile);
ASSERT_ITEM(struct lua_pending_monitor);
ASSERT_ITEM(struct lua_pending_autostart);
ASSERT_ITEM(struct lua_pending_role);
ASSERT_ITEM(struct lua_pending_group);
ASSERT_ITEM(struct lua_pending_keep);
ASSERT_ITEM(struct lua_pending_idle);
ASSERT_ITEM(struct lua_module);
_Static_assert(offsetof(struct shale_autostart_entry, link) == 0, "stage_link requires link first");

/* Callers fill obj on the C stack and link a copy as the last step: a Lua error that a pcall
 * catches then leaves nothing staged and nothing to free. */
static void stage_link(struct wl_list *list, const void *obj, size_t size) {
	struct wl_list *link = shale_xcalloc(1, size);
	memcpy(link, obj, size);
	wl_list_insert(list->prev, link);
}

#define STAGE(pending, list, obj)                                                                  \
	((obj).module = (pending)->module, stage_link((list), &(obj), sizeof(obj)))

static const char *default_init_lua = "bind(\"super+Return\", \"foot\")\n"
				      "bind(\"super+shift+q\", \"shalec node -k\")\n"
				      "bind(\"super+h\", \"shalec node -f west\")\n"
				      "bind(\"super+j\", \"shalec node -f south\")\n"
				      "bind(\"super+k\", \"shalec node -f north\")\n"
				      "bind(\"super+l\", \"shalec node -f east\")\n"
				      "for i = 1, 9 do\n"
				      "  bind(\"super+\" .. i, \"shalec desktop -f \" .. i)\n"
				      "end\n";

static void pending_init(struct shale_lua_pending *pending, struct shale_server *server) {
	*pending = (struct shale_lua_pending){.server = server};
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
}

/* Frees the items of the module; -1 is all of them. */
static void drop_items(struct wl_list *list, int module) {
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
static void drop_module(struct shale_lua_pending *pending, int module) {
	drop_items(&pending->keeps, module);
	drop_items(&pending->binds, module);
	drop_items(&pending->rules, module);
	drop_items(&pending->configs, module);
	drop_items(&pending->profiles, module);
	drop_items(&pending->monitors, module);
	drop_items(&pending->autostarts, module);
	drop_items(&pending->roles, module);
	drop_items(&pending->groups, module);
	drop_items(&pending->idles, module);
	drop_items(&pending->modules, module);
}

static void pending_free(struct shale_lua_pending *pending) { drop_module(pending, -1); }

static struct shale_lua_pending *pending_from_registry(lua_State *L) {
	lua_getfield(L, LUA_REGISTRYINDEX, "shale_lua_pending");
	struct shale_lua_pending *pending = lua_touserdata(L, -1);
	lua_pop(L, 1);
	return pending;
}

/* Adds one error to the list of this load. A control character would break the terse event line. */
static void report_error(struct shale_lua_pending *pending, const char *message) {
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
	if (pending->check) {
		fprintf(stderr, "%s\n", text);
	} else if (errors->count < SHALE_MAX_CONFIG_ERRORS) {
		memcpy(errors->text[errors->count], text, sizeof(text));
		shale_log_error("config_lua: %s", text);
	}
	errors->count++;
}

/* Pushes "file:line: " of the innermost Lua code that runs, also below pcall and C functions. */
static void push_where(lua_State *L) {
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
static bool called_by_pcall(lua_State *L) {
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
static bool is_reported(lua_State *L) {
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
static void report_caught(lua_State *L, struct shale_lua_pending *pending, const char *source) {
	if (is_reported(L)) {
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
	push_where(L);
	report_error(pending, lua_pushfstring(L, "%s%s", lua_tostring(L, -1), msg));
	lua_settop(L, top);
}

/* Takes the status of a lua_pcall. An error costs only the called item: it is reported with the
 * config line, after what (the call it belongs to), and popped. raise passes it on; a fatal one
 * always goes on. */
static bool settle(lua_State *L, int status, bool raise, const char *what) {
	if (status == LUA_OK) {
		return true;
	}
	struct shale_lua_pending *pending = pending_from_registry(L);
	pending->fatal |= status == LUA_ERRMEM;
	if (pending->fatal || raise) {
		lua_error(L);
	}
	if (!is_reported(L)) {
		const char *msg = lua_tostring(L, -1);
		push_where(L);
		report_error(pending, lua_pushfstring(L, "%s%s%s", lua_tostring(L, -1), what,
						      msg != NULL ? msg : "unknown Lua error"));
		lua_pop(L, 2);
	}
	lua_pop(L, 1);
	return false;
}

/* Calls the function below its nargs arguments on the stack for one item. */
static bool item_call(lua_State *L, int nargs, const char *what) {
	int status = lua_pcall(L, nargs, 0, 0);
	return settle(L, status, pending_from_registry(L)->raise, what);
}

static void item_error(lua_State *L, const char *fmt, ...) {
	va_list args;
	va_start(args, fmt);
	lua_pushvfstring(L, fmt, args);
	va_end(args);
	settle(L, LUA_ERRRUN, pending_from_registry(L)->raise, "");
}

static void keep_later(struct shale_lua_pending *pending, const char *scope, keep_fn fn,
		       const char *name) {
	struct lua_pending_keep keep = {.fn = fn};
	if (strlen(scope) >= sizeof(keep.scope) || strlen(name) >= sizeof(keep.name)) {
		return; /* longer than any live item */
	}
	SHALE_STR_COPY(keep.scope, scope);
	SHALE_STR_COPY(keep.name, name);
	STAGE(pending, &pending->keeps, keep);
}

/* Copies a config string into its fixed buffer. A value that does not fit is a config error
 * that names the line, never a truncated value. */
static void stage_str(lua_State *L, const char *what, char *dst, size_t size, const char *src) {
	size_t len = strlen(src);
	if (len >= size) {
		luaL_error(L, "%s is longer than %d bytes", what, (int)size - 1);
	}
	memcpy(dst, src, len + 1);
}

/* What require() gives for a module that did not load: a table that is empty, and that gives itself
 * for every field, call and operation. The config goes on, and no API call takes it as a value. */
static void push_stand_in(lua_State *L) { lua_getfield(L, LUA_REGISTRYINDEX, "shale_stand_in"); }

static bool is_stand_in(lua_State *L, int idx) {
	lua_pushvalue(L, idx);
	push_stand_in(L);
	bool same = lua_rawequal(L, -1, -2);
	lua_pop(L, 2);
	return same;
}

static int l_stand_in(lua_State *L) {
	/* "for x in mod.list() do" calls it with two nils: end the loop. */
	if (lua_gettop(L) == 3 && lua_isnil(L, 2) && lua_isnil(L, 3)) {
		return 0;
	}
	push_stand_in(L);
	return 1;
}

static void create_stand_in(lua_State *L) {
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
static bool is_list(lua_State *L, int idx) {
	size_t count = 0;
	lua_pushnil(L);
	for (; lua_next(L, idx) != 0; lua_pop(L, 1)) {
		count++;
	}
	return count == lua_objlen(L, idx);
}

/* The result borrows the Lua stack slot; a number is converted in place. */
static const char *lua_value_to_string(lua_State *L, int idx) {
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

static double check_number(lua_State *L, int idx, const char *what, double min, double max) {
	double n = lua_tonumber(L, idx);
	if (!lua_isnumber(L, idx) || !(n >= min && n <= max)) {
		luaL_error(L, "%s must be a number from %f to %f", what, min, max);
	}
	return n;
}

/* The index of name in names, or -1. */
static int name_index(const char *const *names, size_t count, const char *name) {
	for (size_t i = 0; i < count; i++) {
		if (strcmp(names[i], name) == 0) {
			return (int)i;
		}
	}
	return -1;
}

/* A table key for lookups and messages; "?" for a key that is not a string. */
static const char *key_name(lua_State *L, int idx) {
	return lua_type(L, idx) == LUA_TSTRING ? lua_tostring(L, idx) : "?";
}

/* The live bind() of the keys. A built-in one does not count: kept alone, it would leave a session
 * with a single bind. */
static const struct shale_binding *live_bind(struct shale_lua_pending *pending, const char *combo) {
	if (pending->server->builtin_binds) {
		return NULL;
	}
	const struct shale_binding *live = shale_bindings_find(pending->server, combo);
	return live != NULL && live->from_lua ? live : NULL;
}

static void keep_bind(struct shale_lua_pending *pending, const struct lua_pending_keep *keep) {
	struct lua_pending_bind *b;
	wl_list_for_each(b, &pending->binds, link) {
		if (strcmp(b->combo, keep->name) == 0) {
			return;
		}
	}
	const struct shale_binding *live = live_bind(pending, keep->name);
	if (live == NULL) {
		return;
	}
	struct lua_pending_bind kept = {.argc = live->command_argc,
					.repeat_delay_ms = live->repeat_delay_ms,
					.repeat_interval_ms = live->repeat_interval_ms};
	SHALE_STR_COPY(kept.combo, live->combo);
	memcpy(kept.argv, live->command_argv, sizeof(kept.argv));
	STAGE(pending, &pending->binds, kept);
}

/* Reads bind()'s options table at index 3. A field left out stays -1 and inherits the global
 * value when the key fires; repeats=false wins over the timing fields. A bad option is skipped:
 * its field keeps the live value, and the key still works. */
static void bind_options(lua_State *L, struct lua_pending_bind *b) {
	if (lua_isnoneornil(L, 3)) {
		return;
	}
	if (lua_type(L, 3) != LUA_TTABLE) {
		item_error(L, "bind() options must be a table");
		return;
	}
	const struct shale_binding *live = live_bind(pending_from_registry(L), lua_tostring(L, 1));
	bool disable = false;
	lua_pushnil(L);
	while (lua_next(L, 3) != 0) {
		const char *key = key_name(L, -2);
		lua_Number n = lua_type(L, -1) == LUA_TNUMBER ? lua_tonumber(L, -1) : -1;
		bool is_ms = n >= 0 && n <= INT_MAX && n == floor(n);
		if (strcmp(key, "repeats") == 0) {
			if (lua_type(L, -1) == LUA_TBOOLEAN) {
				disable = !lua_toboolean(L, -1);
			} else {
				item_error(L, "bind() option 'repeats' must be a boolean");
				disable = live != NULL && live->repeat_delay_ms == 0;
			}
		} else if (strcmp(key, "repeat_delay_ms") == 0 && is_ms) {
			b->repeat_delay_ms = (int)n;
		} else if (strcmp(key, "repeat_interval_ms") == 0 && is_ms) {
			b->repeat_interval_ms = (int)n;
		} else if (strcmp(key, "repeat_delay_ms") == 0) {
			item_error(L, "bind() option '%s' must be an integer of 0 or more", key);
			b->repeat_delay_ms = live != NULL ? live->repeat_delay_ms : -1;
		} else if (strcmp(key, "repeat_interval_ms") == 0) {
			item_error(L, "bind() option '%s' must be an integer of 0 or more", key);
			b->repeat_interval_ms = live != NULL ? live->repeat_interval_ms : -1;
		} else {
			item_error(L, "bind() has no option '%s'", key);
		}
		lua_pop(L, 1);
	}
	if (disable) {
		b->repeat_delay_ms = 0;
	}
}

static int l_bind(lua_State *L) {
	struct shale_lua_pending *pending = pending_from_registry(L);
	const char *combo = luaL_checkstring(L, 1);
	const char *command = luaL_checkstring(L, 2);

	char err[128];
	if (!shale_binding_check(combo, err, sizeof(err))) {
		return luaL_error(L, "bind('%s'): %s", combo, err);
	}

	struct lua_pending_bind b = {.argc = 3, .repeat_delay_ms = -1, .repeat_interval_ms = -1};
	bind_options(L, &b);
	STAGE_STR(L, b.combo, combo, "bind combo");
	SHALE_STR_COPY(b.argv[0], "/bin/sh");
	SHALE_STR_COPY(b.argv[1], "-c");
	STAGE_STR(L, b.argv[2], command, "bind command");
	STAGE(pending, &pending->binds, b);
	return 0;
}

static void skip_rule(struct shale_lua_pending *pending, const char *pattern) {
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
static void keep_rules(struct shale_lua_pending *pending) {
	struct lua_pending_rule *r;
	wl_list_for_each(r, &pending->rules, link) {
		if (!r->skipped || sets_rule(pending, r->pattern)) {
			continue;
		}
		struct shale_rule *live;
		wl_list_for_each(live, &pending->server->rules.rules, link) {
			if (live->from_lua && strcmp(live->pattern, r->pattern) == 0) {
				struct lua_pending_rule kept = {0};
				SHALE_STR_COPY(kept.pattern, live->pattern);
				SHALE_STR_COPY(kept.options, live->options);
				STAGE(pending, &r->link, kept);
			}
		}
	}
}

/* The value a live Lua rule with this pattern has for the option key, or NULL. */
static const char *live_rule_option(struct shale_server *server, struct shale_config_kv rule,
				    char *out, size_t out_len) {
	struct shale_rule *live;
	wl_list_for_each(live, &server->rules.rules, link) {
		if (live->from_lua && strcmp(live->pattern, rule.value) == 0 &&
		    shale_rule_option_value(live->options, out, out_len, rule.key)) {
			return out;
		}
	}
	return NULL;
}

/* rule(pattern, {key=value, ...}): flattens the options table into the same
 * space-separated "key=value" string shale_rule_add already expects. A bad option is skipped. */
static int l_rule(lua_State *L) {
	struct shale_lua_pending *pending = pending_from_registry(L);
	const char *pattern = luaL_checkstring(L, 1);
	luaL_checktype(L, 2, LUA_TTABLE);

	struct lua_pending_rule r = {0};
	STAGE_STR(L, r.pattern, pattern, "rule pattern");

	lua_pushnil(L);
	for (; lua_next(L, 2) != 0; lua_pop(L, 1)) {
		if (lua_type(L, -2) != LUA_TSTRING) {
			item_error(L, "rule('%s', ...): option keys must be strings", pattern);
			continue;
		}
		const char *key = lua_tostring(L, -2);
		const char *val = lua_value_to_string(L, -1);
		char live[sizeof(r.options)];
		char err[384];
		if (val == NULL) {
			snprintf(err, sizeof(err), "option '%.127s' has an unsupported value type",
				 key);
		}
		if (val == NULL || !shale_rule_option_check((struct shale_config_kv){key, val}, err,
							    sizeof(err))) {
			item_error(L, "rule('%s', ...): %s", pattern, err);
			val = live_rule_option(pending->server,
					       (struct shale_config_kv){key, pattern}, live,
					       sizeof(live));
			if (val == NULL) {
				continue;
			}
		}
		size_t used = strlen(r.options);
		size_t room = sizeof(r.options) - used;
		if ((size_t)snprintf(r.options + used, room, "%s%s=%s", used > 0 ? " " : "", key,
				     val) >= room) {
			return luaL_error(L, "rule options are longer than %d bytes",
					  (int)sizeof(r.options) - 1);
		}
	}
	STAGE(pending, &pending->rules, r);
	return 0;
}

static void keep_config(struct shale_lua_pending *pending, const struct lua_pending_keep *keep);

/* Checks and stages one config write. Arguments: the config_for scope or nil, the key, the value.
 */
static int config_item(lua_State *L) {
	struct lua_pending_config c = {.scope_kind = PENDING_CONFIG_GLOBAL};
	const char *scope = lua_tostring(L, 1);
	if (lua_type(L, 2) != LUA_TSTRING) {
		return luaL_error(L, "keys must be strings");
	}
	const char *key = lua_tostring(L, 2);
	const char *val = lua_value_to_string(L, 3);
	if (val == NULL) {
		return luaL_error(L, "%s has an unsupported value type", key);
	}
	if (scope != NULL) {
		c.scope_kind = PENDING_CONFIG_MONITOR_OR_DESKTOP;
		STAGE_STR(L, c.scope_name, scope, "config_for scope");
		if (strcmp(key, "xwayland.enabled") == 0) {
			return luaL_error(L, "xwayland.enabled cannot be scoped");
		}
		/* The stored key is "role:<name>:<key>"; a 63-byte role name leaves 58 of the 127.
		 */
		if (strlen(key) > 58) {
			return luaL_error(L, "config_for key is longer than 58 bytes");
		}
	}
	char err[384];
	if (!shale_config_check((struct shale_config_kv){key, val}, err, sizeof(err))) {
		return luaL_error(L, "%s", err);
	}
	STAGE_STR(L, c.key, key, "config key");
	STAGE_STR(L, c.value, val, "config value");
	push_where(L);
	SHALE_STR_COPY(c.where, lua_tostring(L, -1));
	STAGE(pending_from_registry(L), &pending_from_registry(L)->configs, c);
	return 0;
}

/* Takes the key and the value from the stack top; scope is NULL for a global write. */
static void stage_config(lua_State *L, const char *scope) {
	int value = lua_gettop(L);
	lua_pushcfunction(L, config_item);
	lua_pushstring(L, scope);
	lua_pushvalue(L, value - 1);
	lua_pushvalue(L, value);
	if (!item_call(L, 3, "config: ")) {
		keep_later(pending_from_registry(L), scope != NULL ? scope : "", keep_config,
			   key_name(L, value - 1));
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

static bool lua_field_string(lua_State *L, int table_idx, const char *field, char *out,
			     size_t outlen) {
	lua_getfield(L, table_idx, field);
	bool present = !lua_isnil(L, -1);
	if (present) {
		if (lua_type(L, -1) != LUA_TSTRING) {
			luaL_error(L, "%s must be a string", field);
		}
		stage_str(L, field, out, outlen, lua_tostring(L, -1));
	}
	lua_pop(L, 1);
	return present;
}

/* The track list at index 3 as a bit mask. */
static uint32_t parse_track_list(lua_State *L) {
	luaL_checktype(L, 3, LUA_TTABLE);
	if (is_stand_in(L, 3)) {
		return (uint32_t)luaL_error(L, "tracks come from a module that did not load");
	}
	static const char *const names[] = {"opacity", "scale", "offset"};
	static const uint32_t bits[] = {SHALE_ANIM_TRACK_OPACITY, SHALE_ANIM_TRACK_SCALE,
					SHALE_ANIM_TRACK_OFFSET};
	uint32_t tracks = 0;
	lua_pushnil(L);
	while (lua_next(L, 3) != 0) {
		int i = name_index(names, sizeof(names) / sizeof(names[0]), key_name(L, -1));
		if (i < 0) {
			return (uint32_t)luaL_error(L, "no track '%s'", key_name(L, -1));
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
		*(uint32_t *)out = (uint32_t)check_number(L, 3, field->name, 0, INT_MAX);
		break;
	case KIND_INT:
		*(int *)out = (int)check_number(L, 3, field->name, -INT_MAX, INT_MAX);
		break;
	case KIND_DOUBLE:
		*(double *)out = check_number(L, 3, field->name, -INT_MAX, INT_MAX);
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
			if (strcmp(kind_fields[i].name, key_name(L, -2)) == 0) {
				field = &kind_fields[i];
			}
		}
		if (field == NULL) {
			item_error(L, "%sno field '%s'", what, key_name(L, -2));
			continue;
		}
		lua_pushcfunction(L, kind_field_item);
		lua_pushlightuserdata(L, spec);
		lua_pushlightuserdata(L, (void *)field);
		lua_pushvalue(L, -4);
		if (!item_call(L, 3, what)) {
			memcpy((char *)spec + field->offset, (const char *)live + field->offset,
			       field->size);
		}
	}
}

static struct lua_pending_profile *find_pending_profile(struct shale_lua_pending *pending,
							const char *name) {
	struct lua_pending_profile *p;
	wl_list_for_each_reverse(p, &pending->profiles, link) {
		if (strcmp(p->name, name) == 0) {
			return p;
		}
	}
	return NULL;
}

static void keep_profile(struct shale_lua_pending *pending, const struct lua_pending_keep *keep) {
	struct lua_pending_profile kept = {0};
	if (find_pending_profile(pending, keep->name) == NULL &&
	    shale_anim_profile_store_get(pending->server, keep->name, &kept.def)) {
		snprintf(kept.name, sizeof(kept.name), "%.63s", keep->name);
		STAGE(pending, &pending->profiles, kept);
	}
}

static int l_profile(lua_State *L) {
	struct shale_lua_pending *pending = pending_from_registry(L);
	struct lua_pending_profile staged = {0};
	STAGE_STR(L, staged.name, luaL_checkstring(L, 1), "profile name");
	luaL_checktype(L, 2, LUA_TTABLE);

	struct lua_pending_profile *p = find_pending_profile(pending, staged.name);
	if (p != NULL) {
		staged.def = p->def;
	} else if (!shale_anim_profile_builtin_get(staged.name, &staged.def)) {
		shale_anim_profile_builtin_get("default", &staged.def);
	}
	struct shale_anim_profile_def live = staged.def;
	if (p == NULL) {
		shale_anim_profile_store_get(pending->server, staged.name, &live);
	}

	static const char *const names[] = {"open", "show", "hide", "close", "geometry"};
	struct shale_anim_profile_def *def = &staged.def;
	struct shale_anim_kind_spec *specs[] = {&def->open, &def->show, &def->hide, &def->close,
						&def->geometry};
	const struct shale_anim_kind_spec *lives[] = {&live.open, &live.show, &live.hide,
						      &live.close, &live.geometry};
	lua_pushnil(L);
	for (; lua_next(L, 2) != 0; lua_pop(L, 1)) {
		int i = name_index(names, sizeof(names) / sizeof(names[0]), key_name(L, -2));
		if (i < 0) {
			item_error(L, "profile('%s', ...): no kind '%s'", staged.name,
				   key_name(L, -2));
		} else if (lua_type(L, -1) != LUA_TTABLE || is_stand_in(L, -1)) {
			item_error(L, "profile('%s', ...): %s must be a table", staged.name,
				   names[i]);
			*specs[i] = *lives[i];
		} else {
			const char *what =
			    lua_pushfstring(L, "profile('%s', ...) %s: ", staged.name, names[i]);
			lua_insert(L, -2);
			parse_kind_spec(L, what, specs[i], lives[i]);
			lua_remove(L, -2);
		}
	}

	STAGE(pending, &pending->profiles, staged);
	return 0;
}

/* The monitor() option of each profile field. */
static const char *const monitor_fields[] = {
    [MON_PROFILE_POS] = "pos",	       [MON_PROFILE_MODE] = "mode",
    [MON_PROFILE_SCALE] = "scale",     [MON_PROFILE_TRANSFORM] = "transform",
    [MON_PROFILE_ENABLED] = "enabled", [MON_PROFILE_DESKTOPS] = "desktop",
    [MON_PROFILE_NAME] = "name",
};

#define MONITOR_FIELD_COUNT (sizeof(monitor_fields) / sizeof(monitor_fields[0]))

static void stage_monitor_value(struct shale_lua_pending *pending, const char *identity,
				const struct shale_monitor_profile_value *v) {
	struct lua_pending_monitor a = {.v = *v};
	SHALE_STR_COPY(a.identity, identity);
	STAGE(pending, &pending->monitors, a);
}

static void keep_monitor_field(struct shale_lua_pending *pending,
			       const struct lua_pending_keep *keep) {
	int field = name_index(monitor_fields, MONITOR_FIELD_COUNT, keep->name);
	if (field < 0) {
		return;
	}
	struct lua_pending_monitor *mp;
	wl_list_for_each(mp, &pending->monitors, link) {
		if ((int)mp->v.field == field && strcmp(mp->identity, keep->scope) == 0) {
			return;
		}
	}
	const struct shale_monitor_profile_value *live =
	    shale_monitor_profile_find(pending->server, keep->scope,
				       &(struct shale_monitor_profile_value){
					   .field = (enum shale_monitor_profile_field)field});
	if (live != NULL) {
		stage_monitor_value(pending, keep->scope, live);
	}
}

static void keep_monitor(struct shale_lua_pending *pending, const struct lua_pending_keep *keep) {
	for (size_t i = 0; i < MONITOR_FIELD_COUNT; i++) {
		struct lua_pending_keep field = {0};
		SHALE_STR_COPY(field.scope, keep->name);
		SHALE_STR_COPY(field.name, monitor_fields[i]);
		keep_monitor_field(pending, &field);
	}
}

static void parse_desktops(lua_State *L, struct shale_monitor_profile_value *v) {
	int len = (int)lua_objlen(L, 3);
	if (len == 0 || !is_list(L, 3)) {
		luaL_error(L, "desktop must be a list of names");
	}
	if (len > 32) {
		luaL_error(L, "more than 32 desktops");
	}
	for (int i = 1; i <= len; i++) {
		lua_rawgeti(L, 3, i);
		if (!lua_isstring(L, -1)) {
			luaL_error(L, "desktop names must be strings");
		}
		STAGE_STR(L, v->names[v->name_count], lua_tostring(L, -1), "desktop name");
		v->name_count++;
		lua_pop(L, 1);
	}
}

/* Checks and stages one monitor() field. Arguments: the identity, the field name, the value. */
static int monitor_item(lua_State *L) {
	static const int types[] = {
	    [MON_PROFILE_POS] = LUA_TTABLE,	  [MON_PROFILE_MODE] = LUA_TSTRING,
	    [MON_PROFILE_SCALE] = LUA_TNUMBER,	  [MON_PROFILE_TRANSFORM] = LUA_TSTRING,
	    [MON_PROFILE_ENABLED] = LUA_TBOOLEAN, [MON_PROFILE_DESKTOPS] = LUA_TTABLE,
	    [MON_PROFILE_NAME] = LUA_TSTRING,
	};
	const char *name = key_name(L, 2);
	int field = name_index(monitor_fields, MONITOR_FIELD_COUNT, name);
	if (field < 0) {
		return luaL_error(L, "no field '%s'", name);
	}
	if (lua_type(L, 3) != types[field]) {
		return luaL_error(L, "%s must be a %s", name, lua_typename(L, types[field]));
	}
	struct shale_monitor_profile_value v = {.field = (enum shale_monitor_profile_field)field};
	switch (v.field) {
	case MON_PROFILE_POS:
		lua_rawgeti(L, 3, 1);
		v.x = (int)check_number(L, -1, "pos x", -INT_MAX, INT_MAX);
		lua_rawgeti(L, 3, 2);
		v.y = (int)check_number(L, -1, "pos y", -INT_MAX, INT_MAX);
		break;
	case MON_PROFILE_MODE: {
		char mode_str[64];
		STAGE_STR(L, mode_str, lua_tostring(L, 3), "mode");
		struct shale_output_config mode = {0};
		if (!shale_output_parse_mode(mode_str, &mode)) {
			return luaL_error(L, "invalid mode '%s'", mode_str);
		}
		v.width = mode.width;
		v.height = mode.height;
		v.refresh_mhz = mode.refresh_mhz;
		break;
	}
	case MON_PROFILE_SCALE:
		v.scale = lua_tonumber(L, 3);
		if (!shale_output_scale_valid(v.scale)) {
			return luaL_error(L, "scale must be from %f to %f", SHALE_OUTPUT_SCALE_MIN,
					  SHALE_OUTPUT_SCALE_MAX);
		}
		break;
	case MON_PROFILE_TRANSFORM:
		if (!shale_output_transform_parse(lua_tostring(L, 3), &v.transform)) {
			return luaL_error(L, "invalid transform '%s'", lua_tostring(L, 3));
		}
		break;
	case MON_PROFILE_ENABLED:
		v.enabled = lua_toboolean(L, 3);
		break;
	case MON_PROFILE_DESKTOPS:
		parse_desktops(L, &v);
		break;
	case MON_PROFILE_NAME:
		STAGE_STR(L, v.str, lua_tostring(L, 3), "name");
		break;
	case MON_PROFILE_CONFIG:
		break;
	}
	stage_monitor_value(pending_from_registry(L), lua_tostring(L, 1), &v);
	return 0;
}

static int l_monitor(lua_State *L) {
	char identity[SHALE_MONITOR_IDENTITY_SIZE];
	STAGE_STR(L, identity, luaL_checkstring(L, 1), "monitor identity");
	luaL_checktype(L, 2, LUA_TTABLE);
	const char *what = lua_pushfstring(L, "monitor('%s', ...): ", identity);
	lua_pushnil(L);
	while (lua_next(L, 2) != 0) {
		lua_pushcfunction(L, monitor_item);
		lua_pushvalue(L, 1);
		lua_pushvalue(L, -4);
		lua_pushvalue(L, -4);
		if (!item_call(L, 3, what)) {
			keep_later(pending_from_registry(L), identity, keep_monitor_field,
				   key_name(L, -2));
		}
		lua_pop(L, 1);
	}
	return 0;
}

static const char *const role_policies[] = {
    [ROLE_POLICY_PARK] = "park",
    [ROLE_POLICY_COLLAPSE] = "collapse",
    [ROLE_POLICY_MOVE_TO_FALLBACK] = "move_to_fallback",
};

static void keep_role(struct shale_lua_pending *pending, const struct lua_pending_keep *keep) {
	const struct shale_monitor_role *live =
	    shale_monitor_role_find_by_name(pending->server, keep->name);
	if (live == NULL) {
		return;
	}
	struct lua_pending_role kept = {.policy = shale_monitor_role_get_policy(live)};
	SHALE_STR_COPY(kept.name, shale_monitor_role_get_name(live));
	SHALE_STR_COPY(kept.identity, shale_monitor_role_get_identity(live));
	SHALE_STR_COPY(kept.fallback_role, shale_monitor_role_get_fallback_role(live));
	struct lua_pending_role *r;
	wl_list_for_each(r, &pending->roles, link) {
		if (strcmp(r->name, kept.name) == 0 || strcmp(r->identity, kept.identity) == 0) {
			return;
		}
	}
	STAGE(pending, &pending->roles, kept);
}

/* role(name, {identity=..., policy="park"|"collapse"|"move_to_fallback",
 * fallback=...}): identity-bound role declaration. */
static int l_role(lua_State *L) {
	struct shale_lua_pending *pending = pending_from_registry(L);
	const char *name = luaL_checkstring(L, 1);
	luaL_checktype(L, 2, LUA_TTABLE);

	struct lua_pending_role a = {.policy = ROLE_POLICY_PARK};
	STAGE_STR(L, a.name, name, "role name");
	if (name[0] == '\0') {
		return luaL_error(L, "role(): name is empty");
	}
	if (strchr(name, ':') != NULL) {
		return luaL_error(L, "role('%s', ...): name has a ':'", name);
	}
	if (!lua_field_string(L, 2, "identity", a.identity, sizeof(a.identity))) {
		return luaL_error(L, "role('%s', ...): 'identity' is required", name);
	}
	char policy[32];
	if (lua_field_string(L, 2, "policy", policy, sizeof(policy))) {
		int i = name_index(role_policies, sizeof(role_policies) / sizeof(role_policies[0]),
				   policy);
		if (i < 0) {
			return luaL_error(L, "role('%s', ...): invalid policy '%s'", name, policy);
		}
		a.policy = (enum shale_monitor_role_policy)i;
	}
	lua_field_string(L, 2, "fallback", a.fallback_role, sizeof(a.fallback_role));

	struct lua_pending_role *other;
	wl_list_for_each(other, &pending->roles, link) {
		if (strcmp(other->name, name) == 0 && strcmp(other->identity, a.identity) != 0) {
			return luaL_error(L, "role('%s', ...): already bound to another monitor",
					  name);
		}
	}
	static const char *const fields[] = {"identity", "policy", "fallback"};
	lua_pushnil(L);
	for (; lua_next(L, 2) != 0; lua_pop(L, 1)) {
		if (name_index(fields, sizeof(fields) / sizeof(fields[0]), key_name(L, -2)) < 0) {
			item_error(L, "role('%s', ...): no field '%s'", name, key_name(L, -2));
		}
	}
	STAGE(pending, &pending->roles, a);
	return 0;
}

static void keep_group_member(struct shale_group_member_ref member, void *data) {
	struct lua_pending_group *g = data;
	SHALE_STR_COPY(g->member_roles[g->member_count], member.role_name);
	SHALE_STR_COPY(g->member_desktops[g->member_count], member.desktop_name);
	g->member_count++;
}

static void keep_group(struct shale_lua_pending *pending, const struct lua_pending_keep *keep) {
	struct lua_pending_group *g;
	wl_list_for_each(g, &pending->groups, link) {
		if (strcmp(g->name, keep->name) == 0) {
			return;
		}
	}
	struct shale_workspace_group *live =
	    shale_workspace_group_find(pending->server, keep->name);
	if (live != NULL) {
		struct lua_pending_group kept = {0};
		SHALE_STR_COPY(kept.name, shale_workspace_group_get_name(live));
		shale_workspace_group_member_for_each(live, keep_group_member, &kept);
		STAGE(pending, &pending->groups, kept);
	}
}

/* group(name, {role=desktop, ...}): table keys are role names, values are
 * the desktop name to activate on that role's monitor. */
static int l_group(lua_State *L) {
	struct shale_lua_pending *pending = pending_from_registry(L);
	const char *name = luaL_checkstring(L, 1);
	luaL_checktype(L, 2, LUA_TTABLE);

	struct lua_pending_group a = {0};
	STAGE_STR(L, a.name, name, "group name");

	lua_pushnil(L);
	while (lua_next(L, 2) != 0) {
		if (lua_type(L, -2) != LUA_TSTRING) {
			return luaL_error(L, "group('%s', ...): keys must be strings", name);
		}
		if (lua_type(L, -1) != LUA_TSTRING) {
			return luaL_error(L, "group('%s', ...): values must be strings", name);
		}
		if (a.member_count >= SHALE_MAX_GROUP_MEMBERS) {
			return luaL_error(L, "group('%s', ...): more than %d members", name,
					  SHALE_MAX_GROUP_MEMBERS);
		}
		const char *role_name = lua_tostring(L, -2);
		const char *desktop_name = lua_tostring(L, -1);
		STAGE_STR(L, a.member_roles[a.member_count], role_name, "group role");
		STAGE_STR(L, a.member_desktops[a.member_count], desktop_name, "group desktop");
		a.member_count++;
		lua_pop(L, 1);
	}
	STAGE(pending, &pending->groups, a);
	return 0;
}

static int l_shale_monitors(lua_State *L) {
	struct shale_lua_pending *pending = pending_from_registry(L);
	struct shale_server *server = pending->server;
	lua_newtable(L);
	int idx = 1;
	for (struct shale_monitor *m = server->mon_head; m != NULL; m = m->next) {
		if (m->output == NULL) {
			continue;
		}
		char identity[SHALE_MONITOR_IDENTITY_SIZE];
		shale_monitor_identity_string(m, identity, sizeof(identity));
		lua_pushstring(L, identity);
		lua_rawseti(L, -2, idx++);
	}
	return 1;
}

/* Stages one command. Argument: the command. */
static int autostart_item(lua_State *L) {
	struct lua_pending_autostart a;
	if (!lua_isstring(L, 1)) {
		return luaL_error(L, "commands must be strings");
	}
	STAGE_STR(L, a.cmd, lua_tostring(L, 1), "autostart command");
	STAGE(pending_from_registry(L), &pending_from_registry(L)->autostarts, a);
	return 0;
}

static int l_autostart(lua_State *L) {
	bool list = lua_type(L, 1) == LUA_TTABLE;
	int len = list ? (int)lua_objlen(L, 1) : 1;
	if (list && !is_list(L, 1)) {
		item_error(L, "autostart(): commands must be a list");
	}
	for (int i = 1; i <= len; i++) {
		lua_pushcfunction(L, autostart_item);
		if (list) {
			lua_rawgeti(L, 1, i);
		} else {
			lua_pushvalue(L, 1);
		}
		item_call(L, 1, "autostart(): ");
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
	entry->timeout_ms = (uint32_t)check_number(L, -1, "timeout_ms", 0, INT_MAX);
	if (!lua_field_string(L, 2, "action", entry->action, sizeof(entry->action))) {
		return luaL_error(L, "stage without an action");
	}
	return 0;
}

static void keep_idle(struct shale_lua_pending *pending, const struct lua_pending_keep *keep) {
	(void)keep;
	if (wl_list_empty(&pending->idles)) {
		struct lua_pending_idle kept = {.bad = true};
		STAGE(pending, &pending->idles, kept);
	}
}

static int l_idle(lua_State *L) {
	struct shale_lua_pending *pending = pending_from_registry(L);
	luaL_checktype(L, 1, LUA_TTABLE);
	int len = (int)lua_objlen(L, 1);
	if (len > SHALE_MAX_IDLE_ENTRIES) {
		return luaL_error(L, "idle(): more than %d entries", SHALE_MAX_IDLE_ENTRIES);
	}
	struct lua_pending_idle idle = {.bad = !is_list(L, 1)};
	if (idle.bad) {
		item_error(L, "idle(): stages must be a list of tables");
	}
	for (int i = 1; i <= len; i++) {
		struct shale_idle_entry entry;
		lua_pushcfunction(L, idle_item);
		lua_pushlightuserdata(L, &entry);
		lua_rawgeti(L, 1, i);
		if (!item_call(L, 2, "idle(): ")) {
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
    {"bind", l_bind, keep_bind},	  {"rule", l_rule, NULL},
    {"config", l_config, NULL},		  {"config_for", l_config_for, NULL},
    {"profile", l_profile, keep_profile}, {"monitor", l_monitor, keep_monitor},
    {"role", l_role, keep_role},	  {"group", l_group, keep_group},
    {"autostart", l_autostart, NULL},	  {"idle", l_idle, keep_idle},
};

/* Every API function runs through this call, so an error in it does not stop the config. */
static int l_api(lua_State *L) {
	const struct lua_api *api = lua_touserdata(L, lua_upvalueindex(1));
	struct shale_lua_pending *pending = pending_from_registry(L);
	int nargs = lua_gettop(L);
	luaL_checkstack(L, nargs + 1, api->name);
	bool stand_in = false;
	lua_pushcfunction(L, api->fn);
	for (int i = 1; i <= nargs; i++) {
		stand_in |= is_stand_in(L, i);
		lua_pushvalue(L, i);
	}
	bool raise = called_by_pcall(L);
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
	if (settle(L, status, raise, "")) {
		return 0;
	}
	const char *name = nargs > 0 ? key_name(L, 1) : "";
	if (api->fn == l_rule) {
		skip_rule(pending, name);
	} else if (api->keep != NULL) {
		keep_later(pending, "", api->keep, name);
	}
	return 0;
}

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
	stage_module(pending_from_registry(L), from);
	return 1;
}

/* Replaces the file loader of require(): the same search, and it keeps the text that it runs. */
static int l_load_module(lua_State *L) {
	const char *name = luaL_checkstring(L, 1);
	struct shale_lua_pending *pending = pending_from_registry(L);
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
		drop_module(pending, module);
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
	wl_list_for_each(m, &pending->server->lua_modules, link) {
		if (strcmp(m->name, name) == 0) {
			return m;
		}
	}
	return NULL;
}

/* A function of a module, at startup. An error in a call from init.lua costs only that call; other
 * callers get it as usual. */
static int l_module_function(lua_State *L) {
	struct shale_lua_pending *pending = pending_from_registry(L);
	lua_Debug ar;
	bool from_init = true; /* a tail call of init.lua leaves no caller */
	if (lua_getstack(L, 1, &ar)) {
		lua_getinfo(L, "S", &ar);
		from_init = ar.source[0] == '@' && strcmp(ar.source + 1, pending->init_path) == 0;
	}
	int nargs = lua_gettop(L);
	lua_pushvalue(L, lua_upvalueindex(1));
	lua_insert(L, 1);
	if (!from_init) {
		lua_call(L, nargs, LUA_MULTRET);
	} else if (!settle(L, lua_pcall(L, nargs, LUA_MULTRET, 0), false, "")) {
		push_stand_in(L);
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
	struct shale_lua_pending *pending = pending_from_registry(L);
	lua_settop(L, 1);
	const struct lua_module *good = live_module(pending, key_name(L, 1));
	bool optional = called_by_pcall(L);
	lua_getfield(L, LUA_REGISTRYINDEX, "_LOADED");
	lua_getfield(L, 2, key_name(L, 1));
	if (lua_toboolean(L, -1)) { /* loaded, or an error for a module that loads now */
		lua_pushvalue(L, lua_upvalueindex(1));
		lua_pushvalue(L, 1);
		lua_call(L, 1, 1);
		pending->stand_ins += is_stand_in(L, -1);
		return 1;
	}
	int stand_ins = pending->stand_ins;
	int status = run_require(L, pending);
	/* A pcall takes the error of a module that did not work before, and that of a loop: such a
	 * module can load later. */
	bool raise = optional && status != LUA_OK && (good == NULL || is_loop_error(L));
	/* A module that got the stand-in fails because of another one, which is reported. */
	if (raise && status == LUA_ERRRUN && !pending->fatal && stand_ins == pending->stand_ins &&
	    !is_loop_error(L) && !is_missing_error(L, key_name(L, 1))) {
		report_caught(L, pending, key_name(L, 1));
	}
	if (raise && good != NULL && !pending->fatal) {
		lua_getfield(L, LUA_REGISTRYINDEX, "shale_looped");
		push_where(L);
		lua_pushfstring(L, "%s%s", lua_tostring(L, -1), lua_tostring(L, -3));
		lua_setfield(L, -3, good->name);
		lua_pop(L, 2);
	}
	if (settle(L, status, raise, "")) {
		if (pending->startup) {
			guard_module(L);
			lua_pushvalue(L, -1);
			lua_setfield(L, 2, key_name(L, 1));
		}
		return 1;
	}
	if (good != NULL) {
		pending->last_good = good;
		bool ok = settle(L, run_require(L, pending), false, "");
		pending->last_good = NULL;
		if (ok) {
			return 1;
		}
		pending->keep_live = true;
	}
	pending->stand_ins++;
	push_stand_in(L);
	if (lua_isstring(L, 1)) {
		lua_pushvalue(L, -1);
		lua_setfield(L, 2, lua_tostring(L, 1));
	}
	/* The module may hold the lock stage: keep the live idle list if no other file sets one. */
	keep_later(pending, "", keep_idle, "");
	return 1;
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
	struct shale_lua_pending *pending = pending_from_registry(L);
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
		report_caught(L, pending, file);
	}
	return lua_error(L);
}

/* A live module that hit a loop and did not load after it would lose its settings. */
static void report_looped(lua_State *L, struct shale_lua_pending *pending) {
	lua_getfield(L, LUA_REGISTRYINDEX, "_LOADED");
	lua_getfield(L, LUA_REGISTRYINDEX, "shale_looped");
	int looped = lua_gettop(L);
	lua_pushnil(L);
	while (lua_next(L, looped) != 0) {
		lua_pushvalue(L, -2);
		lua_rawget(L, looped - 1);
		if (!lua_toboolean(L, -1)) {
			report_error(pending, lua_tostring(L, -2));
			pending->keep_live = true;
		}
		lua_pop(L, 2);
	}
	lua_pop(L, 2);
}

static void register_api(lua_State *L) {
	lua_newtable(L);
	lua_setfield(L, LUA_REGISTRYINDEX, "shale_caught");
	lua_newtable(L);
	lua_setfield(L, LUA_REGISTRYINDEX, "shale_looped");
	for (size_t i = 0; i < sizeof(lua_apis) / sizeof(lua_apis[0]); i++) {
		lua_pushlightuserdata(L, (void *)&lua_apis[i]);
		lua_pushcclosure(L, l_api, 1);
		lua_setglobal(L, lua_apis[i].name);
	}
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
	create_stand_in(L);
	lua_newtable(L);
	lua_pushcfunction(L, l_shale_monitors);
	lua_setfield(L, -2, "monitors");
	lua_setglobal(L, "shale");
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

enum lua_load_result {
	LUA_LOAD_OK,
	LUA_LOAD_MISSING,
	LUA_LOAD_ERROR, /* init.lua stopped at an error; what it set before is staged */
	LUA_LOAD_FATAL, /* deadline or memory */
};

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
 * before load_and_run returns. */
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
		pending_from_registry(L)->fatal = true;
		push_where(L); /* luaL_error names the caller, and init.lua has none */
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
	push_where(L);
	lua_pushliteral(L, "os.exit would end the session");
	lua_concat(L, 2);
	report_error(pending_from_registry(L), lua_tostring(L, -1));
	return 0;
}

/* Reports its errors. A user file starts a new error list; the built-in source (path NULL) adds to
 * the list of the file it replaces. */
static enum lua_load_result load_and_run(struct shale_lua_pending *pending, const char *path) {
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
		report_error(pending, "failed to create Lua state");
		return LUA_LOAD_FATAL;
	}
	luaL_openlibs(L);
	register_api(L);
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
		if (status == LUA_OK || !is_reported(L)) {
			report_error(pending, msg != NULL ? msg : "unknown Lua error");
		}
		result = pending->fatal ? LUA_LOAD_FATAL : LUA_LOAD_ERROR;
	}
	if (result == LUA_LOAD_OK) {
		report_looped(L, pending);
	}
	if (result == LUA_LOAD_OK && pending->keep_live) {
		result = LUA_LOAD_ERROR;
	}
	lua_close(L);
	return result;
}

static bool resolve_config_for_scope(struct shale_server *server, const char *scope,
				     struct shale_monitor **out_m, struct shale_desktop **out_d) {
	struct ipc_selector sel = {0};
	sel.present = true;
	if (strcmp(scope, "focused") == 0) {
		sel.ref = SEL_FOCUSED;
	} else {
		sel.ref = SEL_NAME;
		snprintf(sel.name, sizeof(sel.name), "%s", scope);
	}

	struct shale_monitor *m = ipc_selector_resolve_monitor_ptr(server, &sel);
	if (m != NULL) {
		*out_m = m;
		*out_d = NULL;
		return true;
	}
	struct shale_desktop *d = ipc_selector_resolve_desktop_ptr(server, &sel);
	if (d != NULL) {
		*out_m = NULL;
		*out_d = d;
		return true;
	}
	return false;
}

/* A config_for scope that matches a monitor() name in the same file means that monitor, so it
 * resolves through the identity and is stored until the monitor connects. */
static const char *config_scope(struct shale_lua_pending *pending,
				const struct lua_pending_config *c) {
	struct lua_pending_monitor *mp;
	wl_list_for_each(mp, &pending->monitors, link) {
		if (mp->v.field == MON_PROFILE_NAME && strcmp(mp->v.str, c->scope_name) == 0) {
			return mp->identity;
		}
	}
	return c->scope_name;
}

static bool pending_declares_role(struct shale_lua_pending *pending, const char *name) {
	struct lua_pending_role *rp;
	wl_list_for_each(rp, &pending->roles, link) {
		if (strcmp(rp->name, name) == 0) {
			return true;
		}
	}
	return false;
}

static void stage_monitor_profiles(struct shale_lua_pending *pending) {
	struct shale_server *server = pending->server;
	struct lua_pending_config *c;
	wl_list_for_each(c, &pending->configs, link) {
		const char *scope = config_scope(pending, c);
		if (c->scope_kind == PENDING_CONFIG_MONITOR_OR_DESKTOP &&
		    shale_string_is_monitor_identity(scope)) {
			struct shale_monitor_profile_value v = {.field = MON_PROFILE_CONFIG};
			SHALE_STR_COPY(v.key, c->key);
			SHALE_STR_COPY(v.value, c->value);
			shale_monitor_profile_add(server, scope, &v);
		}
	}

	struct lua_pending_monitor *mp;
	wl_list_for_each(mp, &pending->monitors, link) {
		shale_monitor_profile_add(server, mp->identity, &mp->v);
	}
}

static const char *live_lua_value(struct shale_server *server, const char *key) {
	struct shale_config_entry *e;
	wl_list_for_each(e, &server->config.entries, link) {
		if (e->from_lua && strcmp(e->key, key) == 0) {
			return e->value;
		}
	}
	return NULL;
}

static void keep_config(struct shale_lua_pending *pending, const struct lua_pending_keep *keep) {
	struct shale_server *server = pending->server;
	struct lua_pending_config kept = {.scope_kind = PENDING_CONFIG_GLOBAL};
	if (keep->scope[0] != '\0') {
		kept.scope_kind = PENDING_CONFIG_MONITOR_OR_DESKTOP;
	}
	SHALE_STR_COPY(kept.scope_name, keep->scope);
	snprintf(kept.key, sizeof(kept.key), "%.127s", keep->name);
	struct lua_pending_config *c;
	wl_list_for_each(c, &pending->configs, link) {
		if (c->scope_kind == kept.scope_kind && strcmp(c->key, kept.key) == 0 &&
		    strcmp(c->scope_name, kept.scope_name) == 0) {
			return;
		}
	}

	const char *value;
	if (kept.scope_kind == PENDING_CONFIG_GLOBAL) {
		value = live_lua_value(server, kept.key);
	} else {
		const char *scope = config_scope(pending, &kept);
		char scoped[sizeof("role::") + sizeof(kept.scope_name) + sizeof(kept.key)];
		struct shale_monitor *m = NULL;
		struct shale_desktop *d = NULL;
		resolve_config_for_scope(server, scope, &m, &d);
		if (m != NULL) {
			snprintf(scoped, sizeof(scoped), "monitor:%u:%s", m->id, kept.key);
		} else if (d != NULL) {
			snprintf(scoped, sizeof(scoped), "desktop:%u:%s", d->id, kept.key);
		} else {
			snprintf(scoped, sizeof(scoped), "role:%s:%s", scope, kept.key);
		}
		value = live_lua_value(server, scoped);
		if (value == NULL) { /* a monitor that is not connected */
			struct shale_monitor_profile_value want = {.field = MON_PROFILE_CONFIG};
			SHALE_STR_COPY(want.key, kept.key);
			const struct shale_monitor_profile_value *live =
			    shale_monitor_profile_find(server, scope, &want);
			value = live != NULL ? live->value : NULL;
		}
	}
	if (value != NULL) {
		SHALE_STR_COPY(kept.value, value);
		STAGE(pending, &pending->configs, kept);
	}
}

/* The value a key has after this reload: the last staged global write, else a value not owned by
 * Lua, else the built-in default (Lua-owned values are dropped by the reload). Sets *where for a
 * staged write. */
static const char *candidate_value(struct shale_lua_pending *pending, const char *key,
				   const char **where) {
	const char *value = NULL;
	struct lua_pending_config *c;
	wl_list_for_each(c, &pending->configs, link) {
		if (c->scope_kind == PENDING_CONFIG_GLOBAL && strcmp(c->key, key) == 0) {
			value = c->value;
			*where = c->where;
		}
	}
	if (value != NULL) {
		return value;
	}
	struct shale_config_entry *e;
	wl_list_for_each(e, &pending->server->config.entries, link) {
		if (strcmp(e->key, key) == 0) {
			return e->from_lua ? shale_config_default(key) : e->value;
		}
	}
	return NULL;
}

struct input_candidate {
	struct shale_lua_pending *pending;
	const char *where; /* the last staged input or keyboard write */
};

static const char *input_candidate_value(void *ctx, const char *key) {
	struct input_candidate *candidate = ctx;
	return candidate_value(candidate->pending, key, &candidate->where);
}

/* These five keys make one keymap, so they are checked and skipped together. */
static const char *const keymap_keys[] = {"keyboard.rules", "keyboard.model", "keyboard.layout",
					  "keyboard.variant", "keyboard.options"};

#define KEYMAP_KEY_COUNT (sizeof(keymap_keys) / sizeof(keymap_keys[0]))

static bool sets_keymap(const struct lua_pending_config *c) {
	return c->scope_kind == PENDING_CONFIG_GLOBAL &&
	       name_index(keymap_keys, KEYMAP_KEY_COUNT, c->key) >= 0;
}

/* Keymap settings apply after the old Lua state is gone, so check the new set first, with the
 * same checks as shale_input_reconfigure. A set that does not compile keeps the live one. */
static void check_keymap(struct shale_lua_pending *pending) {
	bool sets = false;
	struct lua_pending_config *c, *tmp;
	wl_list_for_each(c, &pending->configs, link) {
		sets |= sets_keymap(c);
	}
	struct input_candidate candidate = {pending, ""};
	if (!sets || shale_input_settings_valid(input_candidate_value, &candidate)) {
		return;
	}
	const char *layout = input_candidate_value(&candidate, "keyboard.layout");
	char err[512];
	snprintf(err, sizeof(err), "%skeyboard settings are invalid (layout '%s')", candidate.where,
		 layout != NULL ? layout : "");
	report_error(pending, err);
	wl_list_for_each_safe(c, tmp, &pending->configs, link) {
		if (sets_keymap(c)) {
			wl_list_remove(&c->link);
			free(c);
		}
	}
	for (size_t i = 0; i < KEYMAP_KEY_COUNT; i++) {
		struct lua_pending_keep keep = {0};
		SHALE_STR_COPY(keep.name, keymap_keys[i]);
		keep_config(pending, &keep);
	}
}

/* The last value of an identity wins. Not while the file runs: a module that fails takes its
 * values back. */
static void drop_replaced(struct shale_lua_pending *pending) {
	struct lua_pending_monitor *m, *mtmp, *mlast;
	wl_list_for_each_safe(m, mtmp, &pending->monitors, link) {
		wl_list_for_each_reverse(mlast, &pending->monitors, link) {
			if (mlast->v.field == m->v.field &&
			    strcmp(mlast->identity, m->identity) == 0) {
				break;
			}
		}
		if (mlast != m) {
			wl_list_remove(&m->link);
			free(m);
		}
	}
	struct lua_pending_role *r, *rtmp, *rlast;
	wl_list_for_each_safe(r, rtmp, &pending->roles, link) {
		wl_list_for_each_reverse(rlast, &pending->roles, link) {
			if (strcmp(rlast->identity, r->identity) == 0) {
				break;
			}
		}
		if (rlast != r) {
			wl_list_remove(&r->link);
			free(r);
		}
	}
}

/* The work that needs the whole file: live values for skipped items, and the keymap. */
static void resolve_pending(struct shale_lua_pending *pending) {
	drop_replaced(pending);
	struct lua_pending_keep *k;
	wl_list_for_each(k, &pending->keeps, link) {
		k->fn(pending, k);
	}
	keep_rules(pending);
	check_keymap(pending);
}

static void take_list(struct wl_list *to, struct wl_list *from) {
	wl_list_init(to);
	wl_list_insert_list(to, from);
	wl_list_init(from);
}

/* Stages the live settings of the output in place of the ones that the backend refused. */
static void keep_live_output(struct shale_lua_pending *pending, struct shale_output *output) {
	char identity[SHALE_MONITOR_IDENTITY_SIZE];
	shale_output_identity_string(output->wlr_output, identity, sizeof(identity));
	struct lua_pending_monitor *mp, *tmp;
	wl_list_for_each_safe(mp, tmp, &pending->monitors, link) {
		if (mp->v.field <= MON_PROFILE_ENABLED && strcmp(mp->identity, identity) == 0) {
			wl_list_remove(&mp->link);
			free(mp);
		}
	}
	for (int field = MON_PROFILE_POS; field <= MON_PROFILE_ENABLED; field++) {
		struct lua_pending_keep keep = {0};
		SHALE_STR_COPY(keep.scope, identity);
		SHALE_STR_COPY(keep.name, monitor_fields[field]);
		keep_monitor_field(pending, &keep);
	}
}

/* One commit for all outputs. If the backend refuses it, every output stays as it is; the names,
 * desktops and scoped settings of the profiles still apply. */
static void apply_monitor_profiles(struct shale_lua_pending *pending) {
	struct shale_server *server = pending->server;
	struct wl_list live;
	take_list(&live, &server->monitor_profiles);
	stage_monitor_profiles(pending);
	size_t output_count = wl_list_length(&server->outputs);
	struct shale_output **profile_outputs =
	    (struct shale_output **)shale_xcalloc(output_count, sizeof(*profile_outputs));
	struct shale_output_config *profile_configs =
	    shale_xcalloc(output_count, sizeof(*profile_configs));
	size_t configured_count = 0;
	struct shale_output *profile_output;
	wl_list_for_each(profile_output, &server->outputs, link) {
		struct shale_output_config config;
		if (!shale_monitor_profile_output_config(server, profile_output, &config) ||
		    !(config.has_position || config.has_mode || config.has_scale ||
		      config.has_transform || config.has_enabled)) {
			continue;
		}
		profile_outputs[configured_count] = profile_output;
		profile_configs[configured_count++] = config;
	}
	char err[256];
	bool ok = shale_output_configure_many(server, profile_outputs, profile_configs,
					      configured_count, err, sizeof(err));
	shale_monitor_profile_store_clear(server);
	take_list(&server->monitor_profiles, &live);
	if (!ok) {
		char text[300];
		snprintf(text, sizeof(text), "monitor(): %s", err);
		report_error(pending, text);
		for (size_t i = 0; i < configured_count; i++) {
			keep_live_output(pending, profile_outputs[i]);
		}
	}
	shale_monitor_profile_store_clear(server);
	stage_monitor_profiles(pending);
	free(profile_configs);
	free((void *)profile_outputs);
	wl_list_for_each(profile_output, &server->outputs, link) {
		shale_monitor_profile_apply_logical(server, profile_output);
		if (profile_output->monitor != NULL) {
			shale_monitor_profile_apply_desktops(server, profile_output->monitor);
		}
	}
	for (struct shale_monitor *m = server->mon_head; m != NULL; m = m->next) {
		const struct shale_monitor_profile_value *name = shale_monitor_profile_find(
		    server, m->identity,
		    &(struct shale_monitor_profile_value){.field = MON_PROFILE_NAME});
		if (m->output == NULL && name != NULL) { /* parked: config_for sees the new name */
			SHALE_STR_COPY(m->name, name->str);
			shale_events_mark(server, SHALE_EVENTS_SCREENS);
		}
	}
}

static void apply_pending(struct shale_lua_pending *pending) {
	struct shale_server *server = pending->server;
	resolve_pending(pending);
	/* A session without a bind is not usable: the built-in config is only binds. Keys and
	 * chains that are bound over IPC stay. */
	server->builtin_binds = wl_list_empty(&pending->binds);
	if (server->builtin_binds) {
		load_and_run(pending, NULL);
		struct lua_pending_bind *b, *tmp;
		wl_list_for_each_safe(b, tmp, &pending->binds, link) {
			if (shale_bindings_shadow_ipc(server, b->combo)) {
				wl_list_remove(&b->link);
				free(b);
			}
		}
	}
	apply_monitor_profiles(pending);

	shale_config_clear_lua_owned(server);
	shale_bindings_remove_lua_owned(server);
	shale_rule_remove_lua_owned(server);
	shale_anim_profile_store_reset(server);
	struct wl_list old_roles, old_groups;
	take_list(&old_roles, &server->monitor_roles);
	take_list(&old_groups, &server->workspace_groups);

	struct lua_pending_bind *b;
	wl_list_for_each(b, &pending->binds, link) {
		char *argv[SHALE_MAX_BIND_ARGS];
		for (int i = 0; i < b->argc; i++) {
			argv[i] = b->argv[i];
		}
		char bind_err[256];
		if (!shale_bindings_add_lua(server, b->combo, argv, b->argc, bind_err,
					    sizeof(bind_err))) {
			shale_log_error("config_lua: bind('%s', ...) rejected: %s", b->combo,
					bind_err);
			continue;
		}
		struct shale_binding *added = shale_bindings_find(server, b->combo);
		added->repeat_delay_ms = b->repeat_delay_ms;
		added->repeat_interval_ms = b->repeat_interval_ms;
	}

	struct lua_pending_rule *r;
	wl_list_for_each(r, &pending->rules, link) {
		if (!r->skipped) {
			shale_rule_add_lua(server, r->pattern, r->options);
		}
	}

	struct lua_pending_profile *p;
	wl_list_for_each(p, &pending->profiles, link) {
		shale_anim_profile_store_set(server, p->name, &p->def, true);
	}

	struct lua_pending_config *c;
	server->config.defer_input = true;
	wl_list_for_each(c, &pending->configs, link) {
		if (c->scope_kind == PENDING_CONFIG_GLOBAL) {
			shale_config_set_lua(server, c->key, c->value);
			continue;
		}
		const char *scope = config_scope(pending, c);
		struct shale_monitor *m;
		struct shale_desktop *d;
		if (resolve_config_for_scope(server, scope, &m, &d)) {
			if (m != NULL) {
				shale_config_set_for_monitor(
				    server, m, (struct shale_config_kv){c->key, c->value}, true);
			} else {
				shale_config_set_for_desktop(
				    server, d, (struct shale_config_kv){c->key, c->value}, true);
			}
		} else if (pending_declares_role(pending, scope)) {
			shale_config_set_for_role(server, scope,
						  (struct shale_config_kv){c->key, c->value}, true);
		} else if (c->where[0] != '\0' && !shale_string_is_monitor_identity(scope)) {
			/* a kept value has no line: the error that kept it is reported */
			char err[512];
			snprintf(err, sizeof(err),
				 "%sconfig_for('%s', ...): no such monitor, desktop, or role",
				 c->where, c->scope_name);
			report_error(pending, err);
		}
	}
	server->config.defer_input = false;

	struct lua_pending_role *rp;
	wl_list_for_each(rp, &pending->roles, link) {
		shale_monitor_role_declare(server,
					   (struct shale_identity_name){rp->identity, rp->name},
					   rp->policy, rp->fallback_role, true);
	}

	struct lua_pending_group *gp;
	wl_list_for_each(gp, &pending->groups, link) {
		shale_workspace_group_declare(
		    server, gp->name, (const char (*)[64])gp->member_roles, gp->member_count,
		    (const char (*)[64])gp->member_desktops, true);
	}
	shale_workspace_group_store_keep(server, &old_roles, &old_groups);

	if (!server->autostart_ran) {
		struct lua_pending_autostart *a;
		wl_list_for_each(a, &pending->autostarts, link) {
			struct shale_autostart_entry entry;
			SHALE_STR_COPY(entry.cmd, a->cmd);
			stage_link(&server->autostart_commands, &entry, sizeof(entry));
		}
	}

	struct lua_pending_idle none = {0}, *idle = &none, *i;
	wl_list_for_each(i, &pending->idles, link) {
		idle = i;
	}
	if (!idle->bad || server->idle.entry_count == 0) {
		shale_idle_set_entries(server, idle->entries, idle->count);
	}

	drop_items(&server->lua_modules, -1);
	take_list(&server->lua_modules, &pending->modules);

	shale_input_reconfigure(server);
	shale_config_applied(server, NULL);
	shale_rule_effects_reapply_all(server);
	shale_layer_effects_reapply_all(server);
}

void shale_autostart_run(struct shale_server *server) {
	if (server->autostart_ran) {
		return;
	}
	server->autostart_ran = true;
	struct shale_autostart_entry *entry;
	wl_list_for_each(entry, &server->autostart_commands, link) {
		shale_spawn_command(server, entry->cmd);
	}
}

void shale_lua_init(struct shale_server *server) {
	char user_path[PATH_MAX];
	resolve_init_lua_path(user_path, sizeof(user_path));

	struct shale_lua_pending pending;
	pending_init(&pending, server);
	pending.startup = true;
	enum lua_load_result result = load_and_run(&pending, user_path);
	if (result == LUA_LOAD_MISSING) {
		result = load_and_run(&pending, "/etc/xdg/shale/init.lua");
	}
	if (result == LUA_LOAD_FATAL) {
		pending_free(&pending);
		pending_init(&pending, server);
	}
	apply_pending(&pending);
	pending_free(&pending);
	server->config_loads++;
	shale_events_mark(server, SHALE_EVENTS_SESSION);
}

void shale_lua_finish(struct shale_server *server) { drop_items(&server->lua_modules, -1); }

bool shale_lua_reload(struct shale_server *server) {
	char path[PATH_MAX];
	resolve_init_lua_path(path, sizeof(path));

	struct shale_lua_pending pending;
	pending_init(&pending, server);
	enum lua_load_result result = load_and_run(&pending, path);
	if (result == LUA_LOAD_OK) {
		apply_pending(&pending);
	}
	pending_free(&pending);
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
	wl_list_init(&server.lua_modules);
	shale_config_init(&server);
	shale_anim_profile_store_init(&server);
	shale_monitor_profile_store_init(&server);
	shale_workspace_group_store_init(&server);
	shale_rule_init(&server);

	struct shale_lua_pending pending;
	pending_init(&pending, &server);
	pending.check = true;
	pending.startup = true; /* an error in one setup() does not hide the next ones */
	char file[PATH_MAX];
	struct stat st;
	if (path == NULL) {
		resolve_init_lua_path(file, sizeof(file));
	} else if (stat(path, &st) == 0 && S_ISDIR(st.st_mode)) {
		snprintf(file, sizeof(file), "%s/init.lua", path);
	} else {
		snprintf(file, sizeof(file), "%s", path);
	}
	enum lua_load_result result = load_and_run(&pending, file);
	if (result == LUA_LOAD_MISSING && path == NULL) {
		result = load_and_run(&pending, "/etc/xdg/shale/init.lua");
	}
	if (result == LUA_LOAD_MISSING) {
		char err[PATH_MAX + 64];
		snprintf(err, sizeof(err), "cannot read %s", file);
		report_error(&pending, err);
	} else if (result != LUA_LOAD_FATAL) {
		resolve_pending(&pending);
	}
	pending_free(&pending);
	return server.config_errors.count > 0 ? 1 : 0;
}
