/*
 * Phase 4 Stage 4a: the Lua config core (docs/roadmap.md, plan-lua-config-
 * core.md). A fresh LuaJIT state is created for every load/reload attempt,
 * evaluated once end to end with lua_pcall, and staged into a
 * shale_lua_pending struct rather than mutating the live config/rule/
 * binding stores directly -- only once the whole script has evaluated
 * without error does shale_lua_apply_pending() clear prior Lua-owned state
 * and commit the staged state in one pass. This is what makes a mid-script
 * error leave zero partially-applied state, and what makes a reload not
 * need to keep the Lua VM alive between evaluations.
 */
#include <lauxlib.h>
#include <lua.h>
#include <lualib.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <wlr/util/log.h>

#include "ipc.h"
#include "shale.h"

struct lua_pending_bind {
	char combo[256];
	char argv[SHALE_MAX_BIND_ARGS][256];
	int argc;
	struct wl_list link;
};

struct lua_pending_rule {
	char pattern[256];
	char options[512];
	struct wl_list link;
};

enum lua_pending_config_scope {
	PENDING_CONFIG_GLOBAL,
	PENDING_CONFIG_MONITOR_OR_DESKTOP,
};

struct lua_pending_config {
	char key[128];
	char value[256];
	enum lua_pending_config_scope scope_kind;
	char scope_name[128]; /* only meaningful if scope_kind != PENDING_CONFIG_GLOBAL */
	struct wl_list link;
};

struct shale_lua_pending {
	struct shale_server *server;
	struct wl_list binds;   /* lua_pending_bind.link */
	struct wl_list rules;   /* lua_pending_rule.link */
	struct wl_list configs; /* lua_pending_config.link */
};

/*
 * Default init.lua, used when neither $XDG_CONFIG_HOME/shale/init.lua (or
 * ~/.config/shale/init.lua) nor /etc/xdg/shale/init.lua exist. Baked in
 * rather than installed, since the tree has no meson install() rules yet --
 * see plan-lua-config-core.md's "Default init.lua contents".
 */
static const char *default_init_lua =
	"bind(\"super+Return\", \"foot\")\n"
	"bind(\"super+shift+q\", \"shalec node -k\")\n"
	"bind(\"super+h\", \"shalec node -f west\")\n"
	"bind(\"super+j\", \"shalec node -f south\")\n"
	"bind(\"super+k\", \"shalec node -f north\")\n"
	"bind(\"super+l\", \"shalec node -f east\")\n"
	"for i = 1, 9 do\n"
	"  bind(\"super+\" .. i, \"shalec desktop -f \" .. i)\n"
	"end\n";

static void pending_init(struct shale_lua_pending *pending, struct shale_server *server) {
	pending->server = server;
	wl_list_init(&pending->binds);
	wl_list_init(&pending->rules);
	wl_list_init(&pending->configs);
}

static void pending_free(struct shale_lua_pending *pending) {
	struct lua_pending_bind *b, *btmp;
	wl_list_for_each_safe(b, btmp, &pending->binds, link) {
		wl_list_remove(&b->link);
		free(b);
	}
	struct lua_pending_rule *r, *rtmp;
	wl_list_for_each_safe(r, rtmp, &pending->rules, link) {
		wl_list_remove(&r->link);
		free(r);
	}
	struct lua_pending_config *c, *ctmp;
	wl_list_for_each_safe(c, ctmp, &pending->configs, link) {
		wl_list_remove(&c->link);
		free(c);
	}
}

static struct shale_lua_pending *pending_from_registry(lua_State *L) {
	lua_getfield(L, LUA_REGISTRYINDEX, "shale_lua_pending");
	struct shale_lua_pending *pending = lua_touserdata(L, -1);
	lua_pop(L, 1);
	return pending;
}

/* Coerces a Lua value (string/number/boolean) at the given stack index to a
 * string, matching how shalec's own argv-shaped config values already work
 * (everything is ultimately a string in shale_config_entry). */
static const char *lua_value_to_string(lua_State *L, int idx, char *buf, size_t buflen) {
	int type = lua_type(L, idx);
	switch (type) {
	case LUA_TSTRING:
		snprintf(buf, buflen, "%s", lua_tostring(L, idx));
		return buf;
	case LUA_TNUMBER:
		snprintf(buf, buflen, "%s", lua_tostring(L, idx));
		return buf;
	case LUA_TBOOLEAN:
		snprintf(buf, buflen, "%s", lua_toboolean(L, idx) ? "true" : "false");
		return buf;
	default:
		return NULL;
	}
}

/* bind(combo, command): command is run through "/bin/sh -c command", the
 * same shape `wm --bind COMBO -- sh -c CMD` already produces over IPC, so
 * `shalec wm --binds` renders Lua-declared binds identically to CLI ones. */
static int l_bind(lua_State *L) {
	struct shale_lua_pending *pending = pending_from_registry(L);
	const char *combo = luaL_checkstring(L, 1);
	const char *command = luaL_checkstring(L, 2);

	struct lua_pending_bind *b = calloc(1, sizeof(*b));
	snprintf(b->combo, sizeof(b->combo), "%s", combo);
	snprintf(b->argv[0], sizeof(b->argv[0]), "/bin/sh");
	snprintf(b->argv[1], sizeof(b->argv[1]), "-c");
	snprintf(b->argv[2], sizeof(b->argv[2]), "%s", command);
	b->argc = 3;
	wl_list_insert(pending->binds.prev, &b->link);
	return 0;
}

/* rule(pattern, {key=value, ...}): flattens the options table into the same
 * space-separated "key=value" string shale_rule_add already expects. */
static int l_rule(lua_State *L) {
	struct shale_lua_pending *pending = pending_from_registry(L);
	const char *pattern = luaL_checkstring(L, 1);
	luaL_checktype(L, 2, LUA_TTABLE);

	struct lua_pending_rule *r = calloc(1, sizeof(*r));
	snprintf(r->pattern, sizeof(r->pattern), "%s", pattern);
	r->options[0] = '\0';

	lua_pushnil(L);
	while (lua_next(L, 2) != 0) {
		if (lua_type(L, -2) != LUA_TSTRING) {
			free(r);
			return luaL_error(L, "rule() option keys must be strings");
		}
		const char *key = lua_tostring(L, -2);
		char valbuf[128];
		const char *val = lua_value_to_string(L, -1, valbuf, sizeof(valbuf));
		if (val == NULL) {
			free(r);
			return luaL_error(L, "rule() option '%s' has an unsupported value type", key);
		}
		char tok[256];
		snprintf(tok, sizeof(tok), "%s%s=%s", r->options[0] != '\0' ? " " : "", key, val);
		strncat(r->options, tok, sizeof(r->options) - strlen(r->options) - 1);
		lua_pop(L, 1);
	}

	wl_list_insert(pending->rules.prev, &r->link);
	return 0;
}

static void stage_config_kv(struct shale_lua_pending *pending, const char *key,
		const char *value, enum lua_pending_config_scope scope_kind, const char *scope_name) {
	struct lua_pending_config *c = calloc(1, sizeof(*c));
	snprintf(c->key, sizeof(c->key), "%s", key);
	snprintf(c->value, sizeof(c->value), "%s", value);
	c->scope_kind = scope_kind;
	if (scope_name != NULL) {
		snprintf(c->scope_name, sizeof(c->scope_name), "%s", scope_name);
	}
	wl_list_insert(pending->configs.prev, &c->link);
}

/* config(key, value) or config{key=value, ...}. */
static int l_config(lua_State *L) {
	struct shale_lua_pending *pending = pending_from_registry(L);

	if (lua_type(L, 1) == LUA_TTABLE) {
		lua_pushnil(L);
		while (lua_next(L, 1) != 0) {
			if (lua_type(L, -2) != LUA_TSTRING) {
				return luaL_error(L, "config{} keys must be strings");
			}
			const char *key = lua_tostring(L, -2);
			char valbuf[256];
			const char *val = lua_value_to_string(L, -1, valbuf, sizeof(valbuf));
			if (val == NULL) {
				return luaL_error(L, "config.%s has an unsupported value type", key);
			}
			stage_config_kv(pending, key, val, PENDING_CONFIG_GLOBAL, NULL);
			lua_pop(L, 1);
		}
		return 0;
	}

	const char *key = luaL_checkstring(L, 1);
	char valbuf[256];
	const char *val = lua_value_to_string(L, 2, valbuf, sizeof(valbuf));
	if (val == NULL) {
		return luaL_error(L, "config('%s', value): unsupported value type", key);
	}
	stage_config_kv(pending, key, val, PENDING_CONFIG_GLOBAL, NULL);
	return 0;
}

/* config_for(scope_selector, key, value): scope_selector is resolved at
 * apply time (once every monitor from this evaluation's connected set is
 * known) against monitors then desktops, via the identical name/identity
 * resolution ipc/selector.c's ipc_selector_resolve_monitor_ptr/
 * _desktop_ptr already implement -- see resolve_config_for_scope() below. */
static int l_config_for(lua_State *L) {
	struct shale_lua_pending *pending = pending_from_registry(L);
	const char *scope = luaL_checkstring(L, 1);
	const char *key = luaL_checkstring(L, 2);
	char valbuf[256];
	const char *val = lua_value_to_string(L, 3, valbuf, sizeof(valbuf));
	if (val == NULL) {
		return luaL_error(L, "config_for('%s', '%s', value): unsupported value type", scope, key);
	}
	if (strcmp(key, "xwayland.enabled") == 0) {
		return luaL_error(L, "xwayland.enabled cannot be scoped");
	}
	stage_config_kv(pending, key, val, PENDING_CONFIG_MONITOR_OR_DESKTOP, scope);
	return 0;
}

static void register_api(lua_State *L) {
	lua_pushcfunction(L, l_bind);
	lua_setglobal(L, "bind");
	lua_pushcfunction(L, l_rule);
	lua_setglobal(L, "rule");
	lua_pushcfunction(L, l_config);
	lua_setglobal(L, "config");
	lua_pushcfunction(L, l_config_for);
	lua_setglobal(L, "config_for");
}

static void resolve_init_lua_path(char *out, size_t outlen) {
	const char *xdg = getenv("XDG_CONFIG_HOME");
	if (xdg != NULL && xdg[0] != '\0') {
		snprintf(out, outlen, "%s/shale/init.lua", xdg);
		return;
	}
	const char *home = getenv("HOME");
	snprintf(out, outlen, "%s/.config/shale/init.lua", home != NULL ? home : "");
}

enum lua_load_result {
	LUA_LOAD_OK,
	LUA_LOAD_MISSING,
	LUA_LOAD_ERROR,
};

static enum lua_load_result load_and_run(struct shale_server *server, const char *path,
		const char *inline_source, struct shale_lua_pending *pending, char *err, size_t errlen) {
	if (path != NULL) {
		FILE *f = fopen(path, "r");
		if (f == NULL) {
			return LUA_LOAD_MISSING;
		}
		fclose(f);
	}

	lua_State *L = luaL_newstate();
	if (L == NULL) {
		snprintf(err, errlen, "failed to create Lua state");
		return LUA_LOAD_ERROR;
	}
	luaL_openlibs(L);
	register_api(L);
	lua_pushlightuserdata(L, pending);
	lua_setfield(L, LUA_REGISTRYINDEX, "shale_lua_pending");
	lua_pushlightuserdata(L, server);
	lua_setfield(L, LUA_REGISTRYINDEX, "shale_server");

	int status = (path != NULL) ?
		luaL_loadfile(L, path) :
		luaL_loadstring(L, inline_source);
	if (status == LUA_OK) {
		status = lua_pcall(L, 0, 0, 0);
	}
	if (status != LUA_OK) {
		const char *msg = lua_tostring(L, -1);
		snprintf(err, errlen, "%s", msg != NULL ? msg : "unknown Lua error");
		lua_close(L);
		return LUA_LOAD_ERROR;
	}
	lua_close(L);
	return LUA_LOAD_OK;
}

/* Resolves a config_for() scope string the same way IPC's `config -m`/`-d`
 * scoping resolves a selector: try a monitor name/identity match first
 * (ipc_selector_resolve_monitor_ptr already also matches the
 * <MAKE>:<MODEL>:<SERIAL> form), then a desktop name match. "focused" is
 * accepted for both, matching the IPC selector grammar's SEL_FOCUSED. */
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

static bool apply_pending(struct shale_lua_pending *pending, char *err, size_t errlen) {
	struct shale_server *server = pending->server;

	/* Resolve every scoped config_for() target before mutating anything,
	 * so a bad scope selector rejects the whole reload atomically instead
	 * of leaving earlier entries applied and later ones missing. */
	struct lua_pending_config *c;
	wl_list_for_each(c, &pending->configs, link) {
		if (c->scope_kind != PENDING_CONFIG_MONITOR_OR_DESKTOP) {
			continue;
		}
		struct shale_monitor *m;
		struct shale_desktop *d;
		if (!resolve_config_for_scope(server, c->scope_name, &m, &d)) {
			snprintf(err, errlen, "config_for('%s', ...): no such monitor or desktop",
				c->scope_name);
			return false;
		}
	}

	shale_config_clear_lua_owned(server);
	shale_bindings_remove_lua_owned(server);
	shale_rule_remove_lua_owned(server);

	struct lua_pending_bind *b;
	wl_list_for_each(b, &pending->binds, link) {
		char *argv[SHALE_MAX_BIND_ARGS];
		for (int i = 0; i < b->argc; i++) {
			argv[i] = b->argv[i];
		}
		char bind_err[256];
		if (!shale_bindings_add_lua(server, b->combo, argv, b->argc, bind_err, sizeof(bind_err))) {
			wlr_log(WLR_ERROR, "config_lua: bind('%s', ...) rejected: %s", b->combo, bind_err);
		}
	}

	struct lua_pending_rule *r;
	wl_list_for_each(r, &pending->rules, link) {
		shale_rule_add_lua(server, r->pattern, r->options);
	}

	wl_list_for_each(c, &pending->configs, link) {
		if (c->scope_kind == PENDING_CONFIG_GLOBAL) {
			shale_config_set_lua(server, c->key, c->value);
			continue;
		}
		struct shale_monitor *m;
		struct shale_desktop *d;
		/* Already validated to resolve above; re-resolve since nothing
		 * moved in between (all mutation so far is config/bind/rule
		 * stores, not monitor/desktop topology). */
		resolve_config_for_scope(server, c->scope_name, &m, &d);
		if (m != NULL) {
			shale_config_set_for_monitor_lua(server, m, c->key, c->value);
		} else {
			shale_config_set_for_desktop_lua(server, d, c->key, c->value);
		}
	}

	shale_tree_relayout(server);
	shale_effects_apply_all(server);
	shale_rule_effects_reapply_all(server);
	return true;
}

static void emit_reload_error(struct shale_server *server, const char *message) {
	wlr_log(WLR_ERROR, "config_lua: %s", message);
	struct shale_event event = {0};
	event.type = EVENT_CONFIG_RELOAD_ERROR;
	snprintf(event.lua_error, sizeof(event.lua_error), "%s", message);
	shale_ipc_emit(server, &event);
}

/*
 * Startup load: try $XDG_CONFIG_HOME/shale/init.lua (or
 * ~/.config/shale/init.lua), then /etc/xdg/shale/init.lua, then the
 * baked-in default -- per requirement 14 (first-load-at-startup failure
 * falls back rather than leaving shale with no Lua-owned config at all).
 * A parse/runtime error at any of those three stages is logged, and the
 * next fallback is tried; if all three fail, shale continues with only the
 * compiled-in config.c defaults (shale_config_reset() already applied
 * those before this runs).
 */
void shale_lua_init(struct shale_server *server) {
	char user_path[512];
	resolve_init_lua_path(user_path, sizeof(user_path));

	struct { const char *path; const char *inline_source; } candidates[] = {
		{user_path, NULL},
		{"/etc/xdg/shale/init.lua", NULL},
		{NULL, default_init_lua},
	};

	for (size_t i = 0; i < sizeof(candidates) / sizeof(candidates[0]); i++) {
		struct shale_lua_pending pending;
		pending_init(&pending, server);
		char err[512];
		enum lua_load_result result = load_and_run(server, candidates[i].path,
			candidates[i].inline_source, &pending, err, sizeof(err));

		if (result == LUA_LOAD_MISSING) {
			pending_free(&pending);
			continue;
		}
		if (result == LUA_LOAD_ERROR) {
			wlr_log(WLR_ERROR, "config_lua: failed to load %s: %s",
				candidates[i].path != NULL ? candidates[i].path : "built-in default init.lua", err);
			pending_free(&pending);
			continue;
		}

		char apply_err[256];
		if (!apply_pending(&pending, apply_err, sizeof(apply_err))) {
			wlr_log(WLR_ERROR, "config_lua: %s", apply_err);
		}
		pending_free(&pending);
		return;
	}

	wlr_log(WLR_ERROR, "config_lua: no init.lua could be loaded; running with compiled-in defaults only");
}

void shale_lua_finish(struct shale_server *server) {
	(void)server;
}

/*
 * SIGUSR1 reload: only the user's own init.lua is retried (no fallback to
 * /etc/xdg or the built-in default -- those are strictly a first-load
 * safety net). On any failure the live Lua-owned state is left completely
 * untouched, config_reload_error fires, and the failure is logged.
 */
bool shale_lua_reload(struct shale_server *server) {
	char path[512];
	resolve_init_lua_path(path, sizeof(path));

	struct shale_lua_pending pending;
	pending_init(&pending, server);
	char err[512];
	enum lua_load_result result = load_and_run(server, path, NULL, &pending, err, sizeof(err));

	if (result == LUA_LOAD_MISSING) {
		pending_free(&pending);
		return true; /* nothing to reload; not an error */
	}
	if (result == LUA_LOAD_ERROR) {
		emit_reload_error(server, err);
		pending_free(&pending);
		return false;
	}

	char apply_err[256];
	bool ok = apply_pending(&pending, apply_err, sizeof(apply_err));
	if (!ok) {
		emit_reload_error(server, apply_err);
	}
	pending_free(&pending);
	return ok;
}
