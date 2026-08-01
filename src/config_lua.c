/* Lua config is staged before live stores are replaced; see design notes. */
#include <lauxlib.h>
#include <lua.h>
#include <lualib.h>
#include <stddef.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "ipc.h"
#include "shale.h"

#define SHALE_STR_COPY(dst, src) snprintf((dst), sizeof(dst), "%s", (src))

struct lua_pending_bind {
	struct wl_list link;
	char combo[256];
	char argv[SHALE_MAX_BIND_ARGS][256];
	int argc;
};

struct lua_pending_rule {
	struct wl_list link;
	char pattern[256];
	char options[512];
};

enum lua_pending_config_scope {
	PENDING_CONFIG_GLOBAL,
	PENDING_CONFIG_MONITOR_OR_DESKTOP,
};

struct lua_pending_config {
	struct wl_list link;
	char key[128];
	char value[256];
	enum lua_pending_config_scope scope_kind;
	char scope_name[128]; /* only meaningful if scope_kind !=
				 PENDING_CONFIG_GLOBAL */
};

/* profile(name, opts): staged as a full merged shale_anim_profile_def
 * (config_lua.c merges opts onto the profile's current definition at eval
 * time -- see l_profile below), applied verbatim by
 * shale_anim_profile_store_set() in apply_pending(). */
struct lua_pending_profile {
	struct wl_list link;
	char name[64];
	struct shale_anim_profile_def def;
};

/* monitor(identity, opts): one entry per opts field present, staged in
 * declaration order and handed to monitor_profile.c's store as-is. */
enum lua_pending_monitor_action_kind {
	PENDING_MON_POS,
	PENDING_MON_MODE,
	PENDING_MON_DESKTOPS,
	PENDING_MON_NAME,
};
struct lua_pending_monitor {
	struct wl_list link;
	char identity[128];
	enum lua_pending_monitor_action_kind kind;
	int x, y;
	int width, height;
	double refresh_hz;
	char names[32][64];
	int name_count;
	char str[128];
};

struct lua_pending_autostart {
	struct wl_list link;
	char cmd[512];
};

struct shale_lua_pending {
	struct shale_server *server;
	struct wl_list binds;	   /* lua_pending_bind.link */
	struct wl_list rules;	   /* lua_pending_rule.link */
	struct wl_list configs;	   /* lua_pending_config.link */
	struct wl_list profiles;   /* lua_pending_profile.link */
	struct wl_list monitors;   /* lua_pending_monitor.link */
	struct wl_list autostarts; /* lua_pending_autostart.link */
	/* idle{} (Stage 4c): small fixed bound, plain array rather than a
	 * list -- wholesale-replaced on every apply like the other stores,
	 * see shale_idle_set_entries() in apply_pending(). */
	struct shale_idle_entry idle_entries[SHALE_MAX_IDLE_ENTRIES];
	int idle_entry_count;
};

/* Persistent (not staged) -- populated once, from the very first Lua
 * evaluation's autostart{} calls, and never touched again on reload. See
 * shale_autostart_run() / apply_pending(). */
struct shale_autostart_entry {
	struct wl_list link;
	char cmd[512];
};

_Static_assert(offsetof(struct lua_pending_bind, link) == 0,
	       "stage_alloc requires link first");
_Static_assert(offsetof(struct lua_pending_rule, link) == 0,
	       "stage_alloc requires link first");
_Static_assert(offsetof(struct lua_pending_config, link) == 0,
	       "stage_alloc requires link first");
_Static_assert(offsetof(struct lua_pending_profile, link) == 0,
	       "stage_alloc requires link first");
_Static_assert(offsetof(struct lua_pending_monitor, link) == 0,
	       "stage_alloc requires link first");
_Static_assert(offsetof(struct lua_pending_autostart, link) == 0,
	       "stage_alloc requires link first");
_Static_assert(offsetof(struct shale_autostart_entry, link) == 0,
	       "stage_alloc requires link first");

static void *stage_alloc(struct wl_list *list, size_t size) {
	struct wl_list *link = shale_xcalloc(1, size);
	wl_list_insert(list->prev, link);
	return link;
}

/* Fallback init.lua is baked in until Meson install rules exist. */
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

static void pending_init(struct shale_lua_pending *pending,
			 struct shale_server *server) {
	pending->server = server;
	wl_list_init(&pending->binds);
	wl_list_init(&pending->rules);
	wl_list_init(&pending->configs);
	wl_list_init(&pending->profiles);
	wl_list_init(&pending->monitors);
	wl_list_init(&pending->autostarts);
	pending->idle_entry_count = 0;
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
	struct lua_pending_profile *p, *ptmp;
	wl_list_for_each_safe(p, ptmp, &pending->profiles, link) {
		wl_list_remove(&p->link);
		free(p);
	}
	struct lua_pending_monitor *m, *mtmp;
	wl_list_for_each_safe(m, mtmp, &pending->monitors, link) {
		wl_list_remove(&m->link);
		free(m);
	}
	struct lua_pending_autostart *a, *atmp;
	wl_list_for_each_safe(a, atmp, &pending->autostarts, link) {
		wl_list_remove(&a->link);
		free(a);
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
static const char *lua_value_to_string(lua_State *L, int idx, char *buf,
				       size_t buflen) {
	int type = lua_type(L, idx);
	switch (type) {
	case LUA_TSTRING:
		snprintf(buf, buflen, "%s", lua_tostring(L, idx));
		return buf;
	case LUA_TNUMBER:
		snprintf(buf, buflen, "%s", lua_tostring(L, idx));
		return buf;
	case LUA_TBOOLEAN:
		snprintf(buf, buflen, "%s",
			 lua_toboolean(L, idx) ? "true" : "false");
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

	struct lua_pending_bind *b = stage_alloc(&pending->binds, sizeof(*b));
	SHALE_STR_COPY(b->combo, combo);
	SHALE_STR_COPY(b->argv[0], "/bin/sh");
	SHALE_STR_COPY(b->argv[1], "-c");
	SHALE_STR_COPY(b->argv[2], command);
	b->argc = 3;
	return 0;
}

/* rule(pattern, {key=value, ...}): flattens the options table into the same
 * space-separated "key=value" string shale_rule_add already expects. */
static int l_rule(lua_State *L) {
	struct shale_lua_pending *pending = pending_from_registry(L);
	const char *pattern = luaL_checkstring(L, 1);
	luaL_checktype(L, 2, LUA_TTABLE);

	struct lua_pending_rule *r = stage_alloc(&pending->rules, sizeof(*r));
	SHALE_STR_COPY(r->pattern, pattern);
	r->options[0] = '\0';

	lua_pushnil(L);
	while (lua_next(L, 2) != 0) {
		if (lua_type(L, -2) != LUA_TSTRING) {
			wl_list_remove(&r->link);
			free(r);
			return luaL_error(L,
					  "rule() option keys must be strings");
		}
		const char *key = lua_tostring(L, -2);
		char valbuf[128];
		const char *val =
		    lua_value_to_string(L, -1, valbuf, sizeof(valbuf));
		if (val == NULL) {
			wl_list_remove(&r->link);
			free(r);
			return luaL_error(
			    L,
			    "rule() option '%s' has an unsupported value type",
			    key);
		}
		char tok[256];
		snprintf(tok, sizeof(tok), "%s%s=%s",
			 r->options[0] != '\0' ? " " : "", key, val);
		strncat(r->options, tok,
			sizeof(r->options) - strlen(r->options) - 1);
		lua_pop(L, 1);
	}

	return 0;
}

static void stage_config_kv(struct shale_lua_pending *pending, const char *key,
			    const char *value,
			    enum lua_pending_config_scope scope_kind,
			    const char *scope_name) {
	struct lua_pending_config *c =
	    stage_alloc(&pending->configs, sizeof(*c));
	SHALE_STR_COPY(c->key, key);
	SHALE_STR_COPY(c->value, value);
	c->scope_kind = scope_kind;
	if (scope_name != NULL) {
		SHALE_STR_COPY(c->scope_name, scope_name);
	}
}

/* config(key, value) or config{key=value, ...}. */
static int l_config(lua_State *L) {
	struct shale_lua_pending *pending = pending_from_registry(L);

	if (lua_type(L, 1) == LUA_TTABLE) {
		lua_pushnil(L);
		while (lua_next(L, 1) != 0) {
			if (lua_type(L, -2) != LUA_TSTRING) {
				return luaL_error(
				    L, "config{} keys must be strings");
			}
			const char *key = lua_tostring(L, -2);
			char valbuf[256];
			const char *val =
			    lua_value_to_string(L, -1, valbuf, sizeof(valbuf));
			if (val == NULL) {
				return luaL_error(
				    L,
				    "config.%s has an unsupported value type",
				    key);
			}
			stage_config_kv(pending, key, val,
					PENDING_CONFIG_GLOBAL, NULL);
			lua_pop(L, 1);
		}
		return 0;
	}

	const char *key = luaL_checkstring(L, 1);
	char valbuf[256];
	const char *val = lua_value_to_string(L, 2, valbuf, sizeof(valbuf));
	if (val == NULL) {
		return luaL_error(
		    L, "config('%s', value): unsupported value type", key);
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
		return luaL_error(
		    L, "config_for('%s', '%s', value): unsupported value type",
		    scope, key);
	}
	if (strcmp(key, "xwayland.enabled") == 0) {
		return luaL_error(L, "xwayland.enabled cannot be scoped");
	}
	stage_config_kv(pending, key, val, PENDING_CONFIG_MONITOR_OR_DESKTOP,
			scope);
	return 0;
}

static bool lua_field_number(lua_State *L, int table_idx, const char *field,
			     double *out) {
	lua_getfield(L, table_idx, field);
	bool present = !lua_isnil(L, -1);
	if (present) {
		*out = lua_tonumber(L, -1);
	}
	lua_pop(L, 1);
	return present;
}

static bool lua_field_string(lua_State *L, int table_idx, const char *field,
			     char *out, size_t outlen) {
	lua_getfield(L, table_idx, field);
	bool present = lua_type(L, -1) == LUA_TSTRING;
	if (present) {
		snprintf(out, outlen, "%s", lua_tostring(L, -1));
	}
	lua_pop(L, 1);
	return present;
}

static void parse_track_list(lua_State *L, int table_idx, uint32_t *tracks) {
	lua_getfield(L, table_idx, "tracks");
	if (lua_type(L, -1) == LUA_TTABLE) {
		uint32_t parsed = 0;
		lua_pushnil(L);
		while (lua_next(L, -2) != 0) {
			if (lua_type(L, -1) == LUA_TSTRING) {
				const char *t = lua_tostring(L, -1);
				if (strcmp(t, "opacity") == 0)
					parsed |= SHALE_ANIM_TRACK_OPACITY;
				else if (strcmp(t, "scale") == 0)
					parsed |= SHALE_ANIM_TRACK_SCALE;
				else if (strcmp(t, "offset") == 0)
					parsed |= SHALE_ANIM_TRACK_OFFSET;
			}
			lua_pop(L, 1);
		}
		*tracks = parsed;
	}
	lua_pop(L, 1);
}

/* Parses one kind sub-table (open/show/hide/close/geometry) onto *spec,
 * only overwriting fields the table actually sets -- so
 * profile("default", {open = {duration_ms = 500}}) changes just the
 * duration and leaves every other field (curve, tracks, opacity_from/to,
 * scale_from, offsets) at whatever l_profile's merge base already had. */
static void parse_kind_spec(lua_State *L, int table_idx,
			    struct shale_anim_kind_spec *spec) {
	double num;
	if (lua_field_number(L, table_idx, "duration_ms", &num))
		spec->duration_ms = (uint32_t)num;
	if (lua_field_number(L, table_idx, "opacity_from", &num))
		spec->opacity_from = num;
	if (lua_field_number(L, table_idx, "opacity_to", &num))
		spec->opacity_to = num;
	if (lua_field_number(L, table_idx, "scale_from", &num))
		spec->scale_from = num;
	if (lua_field_number(L, table_idx, "offset_dx", &num))
		spec->offset_dx = (int)num;
	if (lua_field_number(L, table_idx, "offset_dy", &num))
		spec->offset_dy = (int)num;
	char curve_str[128];
	if (lua_field_string(L, table_idx, "curve", curve_str,
			     sizeof(curve_str))) {
		struct shale_curve c;
		if (shale_curve_parse(curve_str, &c)) {
			spec->curve = c;
		}
	}
	parse_track_list(L, table_idx, &spec->tracks);
}

/* profile(name, opts): opts has optional open/show/hide/close/geometry
 * sub-tables, each parsed onto a merge base -- this run's own earlier
 * profile(name, ...) call if any, else the live store's current definition
 * for that name (built-in or a previous Lua run's override), else compiled
 * "default". This is what lets `profile("default", {open = {...}})`
 * tweak one kind without having to restate the other four. */
static int l_profile(lua_State *L) {
	struct shale_lua_pending *pending = pending_from_registry(L);
	struct shale_server *server = pending->server;
	const char *name = luaL_checkstring(L, 1);
	luaL_checktype(L, 2, LUA_TTABLE);

	struct lua_pending_profile *p = NULL;
	struct lua_pending_profile *existing;
	wl_list_for_each(existing, &pending->profiles, link) {
		if (strcmp(existing->name, name) == 0) {
			p = existing;
			break;
		}
	}

	struct shale_anim_profile_def def;
	if (p != NULL) {
		def = p->def;
	} else if (!shale_anim_profile_store_get(server, name, &def)) {
		shale_anim_profile_store_get(server, "default", &def);
	}

	static const char *kind_names[] = {"open", "show", "hide", "close",
					   "geometry"};
	struct shale_anim_kind_spec *kind_ptrs[] = {
	    &def.open, &def.show, &def.hide, &def.close, &def.geometry,
	};
	for (int i = 0; i < 5; i++) {
		lua_getfield(L, 2, kind_names[i]);
		if (lua_type(L, -1) == LUA_TTABLE) {
			parse_kind_spec(L, lua_gettop(L), kind_ptrs[i]);
		}
		lua_pop(L, 1);
	}

	if (p == NULL) {
		p = stage_alloc(&pending->profiles, sizeof(*p));
		SHALE_STR_COPY(p->name, name);
	}
	p->def = def;
	return 0;
}

static struct lua_pending_monitor *
stage_monitor_action(struct shale_lua_pending *pending, const char *identity,
		     enum lua_pending_monitor_action_kind kind) {
	struct lua_pending_monitor *a =
	    stage_alloc(&pending->monitors, sizeof(*a));
	SHALE_STR_COPY(a->identity, identity);
	a->kind = kind;
	return a;
}

/* monitor(identity, opts): opts.pos = {x, y}, opts.mode = "WxH@RATEHz",
 * opts.desktop = {"1", "2", ...}, opts.name = "logical-name" -- the Lua
 * counterpart of `shalec monitor <identity> --pos/--mode/-d/-n` (docs/
 * ipc.md §11), staged for monitor_profile.c's identity-keyed pending store
 * rather than applied directly (see apply_pending()). Scoped config for an
 * identity goes through config_for(), not here. */
static int l_monitor(lua_State *L) {
	struct shale_lua_pending *pending = pending_from_registry(L);
	const char *identity = luaL_checkstring(L, 1);
	luaL_checktype(L, 2, LUA_TTABLE);

	lua_getfield(L, 2, "pos");
	if (lua_type(L, -1) == LUA_TTABLE) {
		lua_rawgeti(L, -1, 1);
		int x = (int)luaL_checknumber(L, -1);
		lua_pop(L, 1);
		lua_rawgeti(L, -1, 2);
		int y = (int)luaL_checknumber(L, -1);
		lua_pop(L, 1);
		struct lua_pending_monitor *a =
		    stage_monitor_action(pending, identity, PENDING_MON_POS);
		a->x = x;
		a->y = y;
	}
	lua_pop(L, 1);

	char mode_str[64];
	if (lua_field_string(L, 2, "mode", mode_str, sizeof(mode_str))) {
		int w = 0, h = 0;
		double rate = 0;
		if (sscanf(mode_str, "%dx%d@%lf", &w, &h, &rate) < 2) {
			return luaL_error(
			    L, "monitor('%s', ...): invalid mode '%s'",
			    identity, mode_str);
		}
		struct lua_pending_monitor *a =
		    stage_monitor_action(pending, identity, PENDING_MON_MODE);
		a->width = w;
		a->height = h;
		a->refresh_hz = rate;
	}

	lua_getfield(L, 2, "desktop");
	if (lua_type(L, -1) == LUA_TTABLE) {
		struct lua_pending_monitor *a = stage_monitor_action(
		    pending, identity, PENDING_MON_DESKTOPS);
		int len = (int)lua_objlen(L, -1);
		for (int i = 1; i <= len && a->name_count < 32; i++) {
			lua_rawgeti(L, -1, i);
			snprintf(a->names[a->name_count++], sizeof(a->names[0]),
				 "%s", luaL_checkstring(L, -1));
			lua_pop(L, 1);
		}
	}
	lua_pop(L, 1);

	char name_str[128];
	if (lua_field_string(L, 2, "name", name_str, sizeof(name_str))) {
		struct lua_pending_monitor *a =
		    stage_monitor_action(pending, identity, PENDING_MON_NAME);
		SHALE_STR_COPY(a->str, name_str);
	}

	return 0;
}

static int l_shale_monitors(lua_State *L) {
	struct shale_lua_pending *pending = pending_from_registry(L);
	struct shale_server *server = pending->server;
	lua_newtable(L);
	int idx = 1;
	for (struct shale_monitor *m = server->mon_head; m != NULL;
	     m = m->next) {
		if (m->output == NULL) {
			continue;
		}
		char identity[128];
		shale_monitor_identity_string(m, identity, sizeof(identity));
		lua_pushstring(L, identity);
		lua_rawseti(L, -2, idx++);
	}
	return 1;
}

static void stage_autostart(struct shale_lua_pending *pending,
			    const char *cmd) {
	struct lua_pending_autostart *a =
	    stage_alloc(&pending->autostarts, sizeof(*a));
	SHALE_STR_COPY(a->cmd, cmd);
}

/* autostart{"cmd1", "cmd2"} or repeated autostart("cmd") calls -- run once
 * at the very first Lua evaluation only, never again on SIGUSR1 reload (see
 * apply_pending()/shale_autostart_run()). Each command runs through the
 * same shared spawn helper (src/child.c) as scratchpad/idle actions. */
static int l_autostart(lua_State *L) {
	struct shale_lua_pending *pending = pending_from_registry(L);
	if (lua_type(L, 1) == LUA_TTABLE) {
		int len = (int)lua_objlen(L, 1);
		for (int i = 1; i <= len; i++) {
			lua_rawgeti(L, 1, i);
			stage_autostart(pending, luaL_checkstring(L, -1));
			lua_pop(L, 1);
		}
		return 0;
	}
	stage_autostart(pending, luaL_checkstring(L, 1));
	return 0;
}

/* idle{{timeout_ms = N, action = "dim"|"<shell command>"}, ...}: staged as
 * a plain array, sorted ascending by timeout_ms (the timer chain in
 * src/idle.c assumes non-decreasing order regardless of declaration
 * order), and wholesale-replaces the previous idle policy in
 * apply_pending() -- calling idle{} again on reload replaces the chain;
 * not calling it at all clears any previous Lua-declared idle policy. */
static int l_idle(lua_State *L) {
	struct shale_lua_pending *pending = pending_from_registry(L);
	luaL_checktype(L, 1, LUA_TTABLE);
	int len = (int)lua_objlen(L, 1);
	pending->idle_entry_count = 0;
	for (int i = 1;
	     i <= len && pending->idle_entry_count < SHALE_MAX_IDLE_ENTRIES;
	     i++) {
		lua_rawgeti(L, 1, i);
		luaL_checktype(L, -1, LUA_TTABLE);
		lua_getfield(L, -1, "timeout_ms");
		double timeout = luaL_checknumber(L, -1);
		lua_pop(L, 1);
		lua_getfield(L, -1, "action");
		const char *action = luaL_checkstring(L, -1);
		struct shale_idle_entry *e =
		    &pending->idle_entries[pending->idle_entry_count++];
		e->timeout_ms = (uint32_t)timeout;
		snprintf(e->action, sizeof(e->action), "%s", action);
		lua_pop(
		    L, 2); /* action value + the entry table from lua_rawgeti */
	}
	for (int i = 1; i < pending->idle_entry_count; i++) {
		struct shale_idle_entry key = pending->idle_entries[i];
		int j = i - 1;
		while (j >= 0 &&
		       pending->idle_entries[j].timeout_ms > key.timeout_ms) {
			pending->idle_entries[j + 1] = pending->idle_entries[j];
			j--;
		}
		pending->idle_entries[j + 1] = key;
	}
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
	lua_pushcfunction(L, l_profile);
	lua_setglobal(L, "profile");
	lua_pushcfunction(L, l_monitor);
	lua_setglobal(L, "monitor");
	lua_pushcfunction(L, l_autostart);
	lua_setglobal(L, "autostart");
	lua_pushcfunction(L, l_idle);
	lua_setglobal(L, "idle");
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
	snprintf(out, outlen, "%s/.config/shale/init.lua",
		 home != NULL ? home : "");
}

enum lua_load_result {
	LUA_LOAD_OK,
	LUA_LOAD_MISSING,
	LUA_LOAD_ERROR,
};

/* plan-lua-config-core.md requirement 3: "ordinary require() semantics for
 * other .lua files in that directory". LuaJIT's default package.path is
 * relative to the process's cwd (or its own install prefix), not to
 * init.lua's location, and shale is normally launched with an unrelated
 * cwd (a session manager, systemd, a TTY login shell) -- so without this,
 * require("config") from init.lua would only ever work by accident.
 * Prepends "<init.lua's dir>/?.lua;<dir>/?/init.lua;" onto package.path in
 * this (freshly created, per-load) Lua state before the script runs. */
static void add_require_path(lua_State *L, const char *script_path) {
	const char *slash = strrchr(script_path, '/');
	if (slash == NULL) {
		return;
	}
	char dir[400];
	size_t len = (size_t)(slash - script_path);
	if (len >= sizeof(dir)) {
		len = sizeof(dir) - 1;
	}
	memcpy(dir, script_path, len);
	dir[len] = '\0';

	lua_getglobal(L, "package");
	lua_getfield(L, -1, "path");
	const char *existing = lua_tostring(L, -1);
	char newpath[1024];
	snprintf(newpath, sizeof(newpath), "%s/?.lua;%s/?/init.lua;%s", dir,
		 dir, existing != NULL ? existing : "");
	lua_pop(L, 1);
	lua_pushstring(L, newpath);
	lua_setfield(L, -2, "path");
	lua_pop(L, 1);
}

static enum lua_load_result load_and_run(struct shale_server *server,
					 const char *path,
					 const char *inline_source,
					 struct shale_lua_pending *pending,
					 char *err, size_t errlen) {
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
	if (path != NULL) {
		add_require_path(L, path);
	}
	lua_pushlightuserdata(L, pending);
	lua_setfield(L, LUA_REGISTRYINDEX, "shale_lua_pending");
	lua_pushlightuserdata(L, server);
	lua_setfield(L, LUA_REGISTRYINDEX, "shale_server");

	int status = (path != NULL) ? luaL_loadfile(L, path)
				    : luaL_loadstring(L, inline_source);
	if (status == LUA_OK) {
		status = lua_pcall(L, 0, 0, 0);
	}
	if (status != LUA_OK) {
		const char *msg = lua_tostring(L, -1);
		snprintf(err, errlen, "%s",
			 msg != NULL ? msg : "unknown Lua error");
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
static bool resolve_config_for_scope(struct shale_server *server,
				     const char *scope,
				     struct shale_monitor **out_m,
				     struct shale_desktop **out_d) {
	struct ipc_selector sel = {0};
	sel.present = true;
	if (strcmp(scope, "focused") == 0) {
		sel.ref = SEL_FOCUSED;
	} else {
		sel.ref = SEL_NAME;
		snprintf(sel.name, sizeof(sel.name), "%s", scope);
	}

	struct shale_monitor *m =
	    ipc_selector_resolve_monitor_ptr(server, &sel);
	if (m != NULL) {
		*out_m = m;
		*out_d = NULL;
		return true;
	}
	struct shale_desktop *d =
	    ipc_selector_resolve_desktop_ptr(server, &sel);
	if (d != NULL) {
		*out_m = NULL;
		*out_d = d;
		return true;
	}
	return false;
}

static bool apply_pending(struct shale_lua_pending *pending, char *err,
			  size_t errlen) {
	struct shale_server *server = pending->server;

	/* Resolve every scoped config_for() target before mutating anything, so
	 * a bad scope selector rejects the whole reload atomically instead of
	 * leaving earlier entries applied and later ones missing. An identity-
	 * shaped scope (<MAKE>:<MODEL>:<SERIAL>) that doesn't currently resolve
	 * is not an error -- see docs/ipc.md §11: it's recorded as a pending
	 * monitor profile below and applied the moment that identity connects.
	 */
	struct lua_pending_config *c;
	wl_list_for_each(c, &pending->configs, link) {
		if (c->scope_kind != PENDING_CONFIG_MONITOR_OR_DESKTOP) {
			continue;
		}
		struct shale_monitor *m;
		struct shale_desktop *d;
		if (!resolve_config_for_scope(server, c->scope_name, &m, &d) &&
		    !shale_string_is_monitor_identity(c->scope_name)) {
			snprintf(
			    err, errlen,
			    "config_for('%s', ...): no such monitor or desktop",
			    c->scope_name);
			return false;
		}
	}

	shale_config_clear_lua_owned(server);
	shale_bindings_remove_lua_owned(server);
	shale_rule_remove_lua_owned(server);
	shale_anim_profile_store_reset(server);
	shale_monitor_profile_store_clear(server);

	struct lua_pending_bind *b;
	wl_list_for_each(b, &pending->binds, link) {
		char *argv[SHALE_MAX_BIND_ARGS];
		for (int i = 0; i < b->argc; i++) {
			argv[i] = b->argv[i];
		}
		char bind_err[256];
		if (!shale_bindings_add_lua(server, b->combo, argv, b->argc,
					    bind_err, sizeof(bind_err))) {
			shale_log_error(
			    "config_lua: bind('%s', ...) rejected: %s",
			    b->combo, bind_err);
		}
	}

	struct lua_pending_rule *r;
	wl_list_for_each(r, &pending->rules, link) {
		shale_rule_add_lua(server, r->pattern, r->options);
	}

	struct lua_pending_profile *p;
	wl_list_for_each(p, &pending->profiles, link) {
		shale_anim_profile_store_set(server, p->name, &p->def, true);
	}

	wl_list_for_each(c, &pending->configs, link) {
		if (c->scope_kind == PENDING_CONFIG_GLOBAL) {
			shale_config_set_lua(server, c->key, c->value);
			continue;
		}
		bool is_identity =
		    shale_string_is_monitor_identity(c->scope_name);
		if (is_identity) {
			shale_monitor_profile_add_config(server, c->scope_name,
							 c->key, c->value);
		}
		struct shale_monitor *m;
		struct shale_desktop *d;
		/* Already validated to resolve or be identity-shaped above;
		 * re-resolve since nothing moved in between (all mutation so
		 * far is config/bind/rule/profile stores, not monitor/desktop
		 * topology). */
		if (resolve_config_for_scope(server, c->scope_name, &m, &d)) {
			if (m != NULL) {
				shale_config_set_for_monitor_lua(
				    server, m, c->key, c->value);
			} else {
				shale_config_set_for_desktop_lua(
				    server, d, c->key, c->value);
			}
		}
	}

	struct lua_pending_monitor *mp;
	wl_list_for_each(mp, &pending->monitors, link) {
		switch (mp->kind) {
		case PENDING_MON_POS:
			shale_monitor_profile_add_pos(server, mp->identity,
						      mp->x, mp->y);
			break;
		case PENDING_MON_MODE:
			shale_monitor_profile_add_mode(server, mp->identity,
						       mp->width, mp->height,
						       mp->refresh_hz);
			break;
		case PENDING_MON_DESKTOPS:
			shale_monitor_profile_add_desktops(
			    server, mp->identity, mp->names, mp->name_count);
			break;
		case PENDING_MON_NAME:
			shale_monitor_profile_add_name(server, mp->identity,
						       mp->str);
			break;
		}
	}

	/* Re-apply to every already-connected monitor so a monitor()/
	 * config_for() declaration for a currently-live identity takes effect
	 * immediately, not just on the next reconnect. */
	for (struct shale_monitor *m = server->mon_head; m != NULL;
	     m = m->next) {
		shale_monitor_profile_apply(server, m);
	}

	/* autostart{} only ever populates server->autostart_commands from the
	 * very first Lua evaluation (main() calls shale_autostart_run() once,
	 * before the event loop -- and thus before any SIGUSR1 reload -- can
	 * run); every later reload's autostart{} calls are parsed (so they
	 * don't error) but otherwise discarded here, per docs/roadmap.md Stage
	 * 4b: "autostart{} ... never reruns on SIGUSR1 reload." */
	if (!server->autostart_ran) {
		struct lua_pending_autostart *a;
		wl_list_for_each(a, &pending->autostarts, link) {
			struct shale_autostart_entry *entry = stage_alloc(
			    &server->autostart_commands, sizeof(*entry));
			SHALE_STR_COPY(entry->cmd, a->cmd);
		}
	}

	shale_idle_set_entries(server, pending->idle_entries,
			       pending->idle_entry_count);

	shale_tree_relayout(server);
	shale_effects_apply_all(server);
	shale_rule_effects_reapply_all(server);
	return true;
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

static void emit_reload_error(struct shale_server *server,
			      const char *message) {
	shale_log_error("config_lua: %s", message);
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

	struct {
		const char *path;
		const char *inline_source;
	} candidates[] = {
	    {user_path, NULL},
	    {"/etc/xdg/shale/init.lua", NULL},
	    {NULL, default_init_lua},
	};

	for (size_t i = 0; i < sizeof(candidates) / sizeof(candidates[0]);
	     i++) {
		struct shale_lua_pending pending;
		pending_init(&pending, server);
		char err[512];
		enum lua_load_result result = load_and_run(
		    server, candidates[i].path, candidates[i].inline_source,
		    &pending, err, sizeof(err));

		if (result == LUA_LOAD_MISSING) {
			pending_free(&pending);
			continue;
		}
		if (result == LUA_LOAD_ERROR) {
			shale_log_error("config_lua: failed to load %s: %s",
					candidates[i].path != NULL
					    ? candidates[i].path
					    : "built-in default init.lua",
					err);
			pending_free(&pending);
			continue;
		}

		char apply_err[256];
		if (!apply_pending(&pending, apply_err, sizeof(apply_err))) {
			shale_log_error("config_lua: %s", apply_err);
		}
		pending_free(&pending);
		return;
	}

	shale_log_error("config_lua: no init.lua could be loaded; running with "
			"compiled-in defaults only");
}

void shale_lua_finish(struct shale_server *server) { (void)server; }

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
	enum lua_load_result result =
	    load_and_run(server, path, NULL, &pending, err, sizeof(err));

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
