// SPDX-License-Identifier: BSD-2-Clause
#include <lauxlib.h>
#include <lua.h>
#include <luajit.h>
#include <lualib.h>
#include <limits.h>
#include <math.h>
#include <stddef.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#include "ipc.h"
#include "shale.h"

#define SHALE_STR_COPY(dst, src) snprintf((dst), sizeof(dst), "%s", (src))
#define STAGE_STR(L, dst, src, what) stage_str((L), (what), (dst), sizeof(dst), (src))
#define EVAL_DEADLINE_SEC 2
#define EVAL_HOOK_COUNT 10000

struct lua_pending_bind {
	struct wl_list link;
	char combo[256];
	char argv[SHALE_MAX_BIND_ARGS][256];
	int argc;
	int repeat_delay_ms;
	int repeat_interval_ms;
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
	char scope_name[128]; /* empty for global scope */
	char where[160];      /* "file:line:" of the config call, for reload errors */
};

struct lua_pending_profile {
	struct wl_list link;
	char name[64];
	struct shale_anim_profile_def def;
};

/* monitor(identity, opts): one entry per opts field present, staged in
 * declaration order and handed to monitor_profile.c's store as-is. */
struct lua_pending_monitor {
	struct wl_list link;
	char identity[128];
	struct shale_monitor_profile_value v;
};

struct lua_pending_autostart {
	struct wl_list link;
	char cmd[512];
};

/* role(name, opts): identity-bound role declaration, staged and handed to
 * workspace_group.c's store as-is. */
struct lua_pending_role {
	struct wl_list link;
	char identity[128];
	char name[64];
	char policy_str[32];
	char fallback_role[64];
};

/* group(name, {role=desktop, ...}): name -> per-role desktop-name mapping. */
struct lua_pending_group {
	struct wl_list link;
	char name[64];
	char member_roles[SHALE_MAX_GROUP_MEMBERS][64];
	char member_desktops[SHALE_MAX_GROUP_MEMBERS][64];
	int member_count;
};

struct shale_lua_pending {
	struct shale_server *server;
	struct wl_list binds;
	struct wl_list rules;
	struct wl_list configs;
	struct wl_list profiles;
	struct wl_list monitors;
	struct wl_list autostarts;
	struct wl_list roles;
	struct wl_list groups;
	struct shale_idle_entry idle_entries[SHALE_MAX_IDLE_ENTRIES];
	int idle_entry_count;
};

struct shale_autostart_entry {
	struct wl_list link;
	char cmd[512];
};

_Static_assert(offsetof(struct lua_pending_bind, link) == 0, "stage_link requires link first");
_Static_assert(offsetof(struct lua_pending_rule, link) == 0, "stage_link requires link first");
_Static_assert(offsetof(struct lua_pending_config, link) == 0, "stage_link requires link first");
_Static_assert(offsetof(struct lua_pending_profile, link) == 0, "stage_link requires link first");
_Static_assert(offsetof(struct lua_pending_monitor, link) == 0, "stage_link requires link first");
_Static_assert(offsetof(struct lua_pending_autostart, link) == 0, "stage_link requires link first");
_Static_assert(offsetof(struct shale_autostart_entry, link) == 0, "stage_link requires link first");
_Static_assert(offsetof(struct lua_pending_role, link) == 0, "stage_link requires link first");
_Static_assert(offsetof(struct lua_pending_group, link) == 0, "stage_link requires link first");

/* Callers fill obj on the C stack and link a copy as the last step: a Lua error that a pcall
 * catches then leaves nothing staged and nothing to free. */
static void stage_link(struct wl_list *list, const void *obj, size_t size) {
	struct wl_list *link = shale_xcalloc(1, size);
	memcpy(link, obj, size);
	wl_list_insert(list->prev, link);
}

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
	pending->server = server;
	wl_list_init(&pending->binds);
	wl_list_init(&pending->rules);
	wl_list_init(&pending->configs);
	wl_list_init(&pending->profiles);
	wl_list_init(&pending->monitors);
	wl_list_init(&pending->autostarts);
	wl_list_init(&pending->roles);
	wl_list_init(&pending->groups);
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
	struct lua_pending_role *ro, *rotmp;
	wl_list_for_each_safe(ro, rotmp, &pending->roles, link) {
		wl_list_remove(&ro->link);
		free(ro);
	}
	struct lua_pending_group *g, *gtmp;
	wl_list_for_each_safe(g, gtmp, &pending->groups, link) {
		wl_list_remove(&g->link);
		free(g);
	}
}

static struct shale_lua_pending *pending_from_registry(lua_State *L) {
	lua_getfield(L, LUA_REGISTRYINDEX, "shale_lua_pending");
	struct shale_lua_pending *pending = lua_touserdata(L, -1);
	lua_pop(L, 1);
	return pending;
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

/* Reads bind()'s options table at index 3. A field left out stays -1 and inherits the global
 * value when the key fires; repeats=false wins over the timing fields. */
static void bind_options(lua_State *L, struct lua_pending_bind *b) {
	if (lua_isnoneornil(L, 3)) {
		return;
	}
	luaL_checktype(L, 3, LUA_TTABLE);
	bool disable = false;
	lua_pushnil(L);
	while (lua_next(L, 3) != 0) {
		const char *key = lua_type(L, -2) == LUA_TSTRING ? lua_tostring(L, -2) : "?";
		int *field = NULL;
		if (strcmp(key, "repeat_delay_ms") == 0) {
			field = &b->repeat_delay_ms;
		} else if (strcmp(key, "repeat_interval_ms") == 0) {
			field = &b->repeat_interval_ms;
		} else if (strcmp(key, "repeats") != 0) {
			luaL_error(L, "bind() has no option '%s'", key);
		}
		if (field == NULL) {
			if (lua_type(L, -1) != LUA_TBOOLEAN) {
				luaL_error(L, "bind() option 'repeats' must be a boolean");
			}
			disable = !lua_toboolean(L, -1);
		} else {
			lua_Number n = lua_type(L, -1) == LUA_TNUMBER ? lua_tonumber(L, -1) : -1;
			if (!(n >= 0 && n <= INT_MAX && n == floor(n))) {
				luaL_error(L, "bind() option '%s' must be an integer of 0 or more",
					   key);
			}
			*field = (int)n;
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
	stage_link(&pending->binds, &b, sizeof(b));
	return 0;
}

/* rule(pattern, {key=value, ...}): flattens the options table into the same
 * space-separated "key=value" string shale_rule_add already expects. */
static int l_rule(lua_State *L) {
	struct shale_lua_pending *pending = pending_from_registry(L);
	const char *pattern = luaL_checkstring(L, 1);
	luaL_checktype(L, 2, LUA_TTABLE);

	struct lua_pending_rule r = {0};
	STAGE_STR(L, r.pattern, pattern, "rule pattern");

	lua_pushnil(L);
	while (lua_next(L, 2) != 0) {
		if (lua_type(L, -2) != LUA_TSTRING) {
			return luaL_error(L, "rule() option keys must be strings");
		}
		const char *key = lua_tostring(L, -2);
		const char *val = lua_value_to_string(L, -1);
		if (val == NULL) {
			return luaL_error(L, "rule() option '%s' has an unsupported value type",
					  key);
		}
		size_t used = strlen(r.options);
		size_t room = sizeof(r.options) - used;
		if ((size_t)snprintf(r.options + used, room, "%s%s=%s", used > 0 ? " " : "", key,
				     val) >= room) {
			return luaL_error(L, "rule options are longer than %d bytes",
					  (int)sizeof(r.options) - 1);
		}
		lua_pop(L, 1);
	}
	stage_link(&pending->rules, &r, sizeof(r));
	return 0;
}

static void stage_config_kv(lua_State *L, struct shale_config_kv kv,
			    enum lua_pending_config_scope scope_kind, const char *scope_name) {
	struct shale_lua_pending *pending = pending_from_registry(L);
	struct lua_pending_config c = {.scope_kind = scope_kind};
	luaL_where(L, 1);
	SHALE_STR_COPY(c.where, lua_tostring(L, -1));
	lua_pop(L, 1);
	STAGE_STR(L, c.key, kv.key, "config key");
	STAGE_STR(L, c.value, kv.value, "config value");
	if (scope_name != NULL) {
		STAGE_STR(L, c.scope_name, scope_name, "config_for scope");
	}
	stage_link(&pending->configs, &c, sizeof(c));
}

/* Checks a config write when it is staged, so a bad key or value rejects the whole reload. */
static void check_config_kv(lua_State *L, struct shale_config_kv kv) {
	char err[128];
	if (!shale_config_check(kv, err, sizeof(err))) {
		luaL_error(L, "config: %s", err);
	}
}

static int l_config(lua_State *L) {
	if (lua_type(L, 1) == LUA_TTABLE) {
		lua_pushnil(L);
		while (lua_next(L, 1) != 0) {
			if (lua_type(L, -2) != LUA_TSTRING) {
				return luaL_error(L, "config{} keys must be strings");
			}
			const char *key = lua_tostring(L, -2);
			const char *val = lua_value_to_string(L, -1);
			if (val == NULL) {
				return luaL_error(L, "config.%s has an unsupported value type",
						  key);
			}
			check_config_kv(L, (struct shale_config_kv){key, val});
			stage_config_kv(L, (struct shale_config_kv){key, val},
					PENDING_CONFIG_GLOBAL, NULL);
			lua_pop(L, 1);
		}
		return 0;
	}

	const char *key = luaL_checkstring(L, 1);
	const char *val = lua_value_to_string(L, 2);
	if (val == NULL) {
		return luaL_error(L, "config('%s', value): unsupported value type", key);
	}
	check_config_kv(L, (struct shale_config_kv){key, val});
	stage_config_kv(L, (struct shale_config_kv){key, val}, PENDING_CONFIG_GLOBAL, NULL);
	return 0;
}

static int l_config_for(lua_State *L) {
	const char *scope = luaL_checkstring(L, 1);
	const char *key = luaL_checkstring(L, 2);
	const char *val = lua_value_to_string(L, 3);
	if (val == NULL) {
		return luaL_error(L, "config_for('%s', '%s', value): unsupported value type", scope,
				  key);
	}
	if (strcmp(key, "xwayland.enabled") == 0) {
		return luaL_error(L, "xwayland.enabled cannot be scoped");
	}
	/* The stored key is "role:<name>:<key>"; a 63-byte role name leaves 58 of the 127. */
	if (strlen(key) > 58) {
		return luaL_error(L, "config_for key is longer than 58 bytes");
	}
	check_config_kv(L, (struct shale_config_kv){key, val});
	stage_config_kv(L, (struct shale_config_kv){key, val}, PENDING_CONFIG_MONITOR_OR_DESKTOP,
			scope);
	return 0;
}

static bool lua_field_number(lua_State *L, int table_idx, const char *field, double *out) {
	lua_getfield(L, table_idx, field);
	bool present = !lua_isnil(L, -1);
	if (present) {
		*out = lua_tonumber(L, -1);
	}
	lua_pop(L, 1);
	return present;
}

static bool lua_field_string(lua_State *L, int table_idx, const char *field, char *out,
			     size_t outlen) {
	lua_getfield(L, table_idx, field);
	bool present = lua_type(L, -1) == LUA_TSTRING;
	if (present) {
		stage_str(L, field, out, outlen, lua_tostring(L, -1));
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
				if (strcmp(t, "opacity") == 0) {
					parsed |= SHALE_ANIM_TRACK_OPACITY;
				} else if (strcmp(t, "scale") == 0) {
					parsed |= SHALE_ANIM_TRACK_SCALE;
				} else if (strcmp(t, "offset") == 0) {
					parsed |= SHALE_ANIM_TRACK_OFFSET;
				}
			}
			lua_pop(L, 1);
		}
		*tracks = parsed;
	}
	lua_pop(L, 1);
}

static void parse_kind_spec(lua_State *L, int table_idx, struct shale_anim_kind_spec *spec) {
	double num;
	if (lua_field_number(L, table_idx, "duration_ms", &num)) {
		spec->duration_ms = (uint32_t)num;
	}
	if (lua_field_number(L, table_idx, "opacity_from", &num)) {
		spec->opacity_from = num;
	}
	if (lua_field_number(L, table_idx, "opacity_to", &num)) {
		spec->opacity_to = num;
	}
	if (lua_field_number(L, table_idx, "scale_from", &num)) {
		spec->scale_from = num;
	}
	if (lua_field_number(L, table_idx, "offset_dx", &num)) {
		spec->offset_dx = (int)num;
	}
	if (lua_field_number(L, table_idx, "offset_dy", &num)) {
		spec->offset_dy = (int)num;
	}
	char curve_str[128];
	if (lua_field_string(L, table_idx, "curve", curve_str, sizeof(curve_str))) {
		struct shale_curve c;
		if (shale_curve_parse(curve_str, &c)) {
			spec->curve = c;
		}
	}
	parse_track_list(L, table_idx, &spec->tracks);
}

static int l_profile(lua_State *L) {
	struct shale_lua_pending *pending = pending_from_registry(L);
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
	} else if (!shale_anim_profile_builtin_get(name, &def)) {
		shale_anim_profile_builtin_get("default", &def);
	}

	static const char *kind_names[] = {"open", "show", "hide", "close", "geometry"};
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
		struct lua_pending_profile staged = {.def = def};
		STAGE_STR(L, staged.name, name, "profile name");
		stage_link(&pending->profiles, &staged, sizeof(staged));
		return 0;
	}
	p->def = def;
	return 0;
}

static void stage_monitor_action(struct shale_lua_pending *pending, const char *identity,
				 const struct shale_monitor_profile_value *v) {
	struct lua_pending_monitor a = {.v = *v};
	SHALE_STR_COPY(a.identity, identity);
	stage_link(&pending->monitors, &a, sizeof(a));
}

static int l_monitor(lua_State *L) {
	struct shale_lua_pending *pending = pending_from_registry(L);
	char identity[sizeof(((struct lua_pending_monitor *)0)->identity)];
	STAGE_STR(L, identity, luaL_checkstring(L, 1), "monitor identity");
	luaL_checktype(L, 2, LUA_TTABLE);

	lua_getfield(L, 2, "pos");
	if (lua_type(L, -1) == LUA_TTABLE) {
		lua_rawgeti(L, -1, 1);
		int x = (int)luaL_checknumber(L, -1);
		lua_pop(L, 1);
		lua_rawgeti(L, -1, 2);
		int y = (int)luaL_checknumber(L, -1);
		lua_pop(L, 1);
		stage_monitor_action(pending, identity,
				     &(struct shale_monitor_profile_value){
					 .field = MON_PROFILE_POS, .x = x, .y = y});
	}
	lua_pop(L, 1);

	char mode_str[64];
	if (lua_field_string(L, 2, "mode", mode_str, sizeof(mode_str))) {
		int w = 0, h = 0;
		double rate = 0;
		int consumed = 0;
		if (sscanf(mode_str, "%dx%d%n", &w, &h, &consumed) != 2 || w <= 0 || h <= 0 ||
		    (mode_str[consumed] != '\0' && mode_str[consumed] != '@')) {
			return luaL_error(L, "monitor('%s', ...): invalid mode '%s'", identity,
					  mode_str);
		}
		if (mode_str[consumed] == '@') {
			int rate_consumed = 0;
			if (sscanf(mode_str + consumed + 1, "%lf%n", &rate, &rate_consumed) != 1 ||
			    !isfinite(rate) || rate <= 0 || rate > INT_MAX / 1000.0 ||
			    mode_str[consumed + 1 + rate_consumed] != '\0') {
				return luaL_error(L, "monitor('%s', ...): invalid mode '%s'",
						  identity, mode_str);
			}
		}
		stage_monitor_action(
		    pending, identity,
		    &(struct shale_monitor_profile_value){
			.field = MON_PROFILE_MODE, .width = w, .height = h, .refresh_hz = rate});
	}

	lua_getfield(L, 2, "desktop");
	if (lua_type(L, -1) == LUA_TTABLE) {
		struct shale_monitor_profile_value v = {.field = MON_PROFILE_DESKTOPS};
		int len = (int)lua_objlen(L, -1);
		if (len > 32) {
			return luaL_error(L, "monitor('%s', ...): more than 32 desktops", identity);
		}
		for (int i = 1; i <= len; i++) {
			lua_rawgeti(L, -1, i);
			STAGE_STR(L, v.names[v.name_count], luaL_checkstring(L, -1),
				  "desktop name");
			v.name_count++;
			lua_pop(L, 1);
		}
		stage_monitor_action(pending, identity, &v);
	}
	lua_pop(L, 1);

	char name_str[128];
	if (lua_field_string(L, 2, "name", name_str, sizeof(name_str))) {
		struct shale_monitor_profile_value v = {.field = MON_PROFILE_NAME};
		SHALE_STR_COPY(v.str, name_str);
		stage_monitor_action(pending, identity, &v);
	}

	lua_getfield(L, 2, "scale");
	if (!lua_isnil(L, -1)) {
		double scale = luaL_checknumber(L, -1);
		if (!shale_output_scale_valid(scale)) {
			return luaL_error(L,
					  "monitor('%s', ...): scale must be "
					  "from %.1f to %.1f",
					  identity, SHALE_OUTPUT_SCALE_MIN, SHALE_OUTPUT_SCALE_MAX);
		}
		stage_monitor_action(pending, identity,
				     &(struct shale_monitor_profile_value){
					 .field = MON_PROFILE_SCALE, .scale = scale});
	}
	lua_pop(L, 1);

	lua_getfield(L, 2, "transform");
	if (!lua_isnil(L, -1)) {
		if (lua_type(L, -1) != LUA_TSTRING) {
			return luaL_error(L, "monitor('%s', ...): transform must be a string",
					  identity);
		}
		const char *transform_str = lua_tostring(L, -1);
		enum wl_output_transform transform;
		if (!shale_output_transform_parse(transform_str, &transform)) {
			return luaL_error(L, "monitor('%s', ...): invalid transform '%s'", identity,
					  transform_str);
		}
		stage_monitor_action(pending, identity,
				     &(struct shale_monitor_profile_value){
					 .field = MON_PROFILE_TRANSFORM, .transform = transform});
	}
	lua_pop(L, 1);

	lua_getfield(L, 2, "enabled");
	if (!lua_isnil(L, -1)) {
		if (!lua_isboolean(L, -1)) {
			return luaL_error(L, "monitor('%s', ...): enabled must be boolean",
					  identity);
		}
		stage_monitor_action(
		    pending, identity,
		    &(struct shale_monitor_profile_value){.field = MON_PROFILE_ENABLED,
							  .enabled = lua_toboolean(L, -1)});
	}
	lua_pop(L, 1);

	return 0;
}

/* role(name, {identity=..., policy="park"|"collapse"|"move_to_fallback",
 * fallback=...}): identity-bound role declaration. */
static int l_role(lua_State *L) {
	struct shale_lua_pending *pending = pending_from_registry(L);
	const char *name = luaL_checkstring(L, 1);
	luaL_checktype(L, 2, LUA_TTABLE);

	char identity[128];
	if (!lua_field_string(L, 2, "identity", identity, sizeof(identity))) {
		return luaL_error(L, "role('%s', ...): 'identity' is required", name);
	}

	char policy[32];
	if (lua_field_string(L, 2, "policy", policy, sizeof(policy))) {
		if (strcmp(policy, "park") != 0 && strcmp(policy, "collapse") != 0 &&
		    strcmp(policy, "move_to_fallback") != 0) {
			return luaL_error(L, "role('%s', ...): invalid policy '%s'", name, policy);
		}
	} else {
		SHALE_STR_COPY(policy, "park");
	}

	char fallback[64];
	fallback[0] = '\0';
	lua_field_string(L, 2, "fallback", fallback, sizeof(fallback));

	struct lua_pending_role a = {0};
	STAGE_STR(L, a.name, name, "role name");
	SHALE_STR_COPY(a.identity, identity);
	SHALE_STR_COPY(a.policy_str, policy);
	SHALE_STR_COPY(a.fallback_role, fallback);
	stage_link(&pending->roles, &a, sizeof(a));

	return 0;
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
	stage_link(&pending->groups, &a, sizeof(a));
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
		char identity[128];
		shale_monitor_identity_string(m, identity, sizeof(identity));
		lua_pushstring(L, identity);
		lua_rawseti(L, -2, idx++);
	}
	return 1;
}

static void stage_autostart(lua_State *L, struct shale_lua_pending *pending, const char *cmd) {
	struct lua_pending_autostart a;
	STAGE_STR(L, a.cmd, cmd, "autostart command");
	stage_link(&pending->autostarts, &a, sizeof(a));
}

static int l_autostart(lua_State *L) {
	struct shale_lua_pending *pending = pending_from_registry(L);
	if (lua_type(L, 1) == LUA_TTABLE) {
		int len = (int)lua_objlen(L, 1);
		for (int i = 1; i <= len; i++) {
			lua_rawgeti(L, 1, i);
			stage_autostart(L, pending, luaL_checkstring(L, -1));
			lua_pop(L, 1);
		}
		return 0;
	}
	stage_autostart(L, pending, luaL_checkstring(L, 1));
	return 0;
}

static int l_idle(lua_State *L) {
	struct shale_lua_pending *pending = pending_from_registry(L);
	luaL_checktype(L, 1, LUA_TTABLE);
	int len = (int)lua_objlen(L, 1);
	if (len > SHALE_MAX_IDLE_ENTRIES) {
		return luaL_error(L, "idle(): more than %d entries", SHALE_MAX_IDLE_ENTRIES);
	}
	struct shale_idle_entry entries[SHALE_MAX_IDLE_ENTRIES];
	for (int i = 1; i <= len; i++) {
		lua_rawgeti(L, 1, i);
		luaL_checktype(L, -1, LUA_TTABLE);
		lua_getfield(L, -1, "timeout_ms");
		double timeout = luaL_checknumber(L, -1);
		lua_pop(L, 1);
		lua_getfield(L, -1, "action");
		const char *action = luaL_checkstring(L, -1);
		entries[i - 1].timeout_ms = (uint32_t)timeout;
		STAGE_STR(L, entries[i - 1].action, action, "idle action");
		lua_pop(L, 2); /* action value + the entry table from lua_rawgeti */
	}
	memcpy(pending->idle_entries, entries, (size_t)len * sizeof(entries[0]));
	pending->idle_entry_count = len;
	for (int i = 1; i < pending->idle_entry_count; i++) {
		struct shale_idle_entry key = pending->idle_entries[i];
		int j = i - 1;
		while (j >= 0 && pending->idle_entries[j].timeout_ms > key.timeout_ms) {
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
	lua_pushcfunction(L, l_role);
	lua_setglobal(L, "role");
	lua_pushcfunction(L, l_group);
	lua_setglobal(L, "group");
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
	if (home == NULL) {
		home = "";
	}
	snprintf(out, outlen, "%s/.config/shale/init.lua", home);
}

enum lua_load_result {
	LUA_LOAD_OK,
	LUA_LOAD_MISSING,
	LUA_LOAD_ERROR,
};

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
	if (existing == NULL) {
		existing = "";
	}
	char newpath[1024];
	snprintf(newpath, sizeof(newpath), "%s/\x3f.lua;%s/\x3f/init.lua;%s", dir, dir, existing);
	lua_pop(L, 1);
	lua_pushstring(L, newpath);
	lua_setfield(L, -2, "path");
	lua_pop(L, 1);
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
		luaL_error(L, "config evaluation exceeded %d s", EVAL_DEADLINE_SEC);
	}
}

static enum lua_load_result load_and_run(struct shale_server *server, const char *path,
					 struct shale_lua_pending *pending, char *err,
					 size_t errlen, const char *inline_source) {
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

	/* LuaJIT does not call hooks in compiled code; the state lives only for this evaluation. */
	luaJIT_setmode(L, 0, LUAJIT_MODE_ENGINE | LUAJIT_MODE_OFF);
	clock_gettime(CLOCK_MONOTONIC, &eval_deadline);
	eval_deadline.tv_sec += EVAL_DEADLINE_SEC;
	lua_sethook(L, eval_deadline_hook, LUA_MASKCOUNT, EVAL_HOOK_COUNT);

	int status;
	if (path != NULL) {
		status = luaL_loadfile(L, path);
	} else {
		status = luaL_loadstring(L, inline_source);
	}
	if (status == LUA_OK) {
		status = lua_pcall(L, 0, 0, 0);
	}
	if (status != LUA_OK) {
		const char *msg = lua_tostring(L, -1);
		if (msg == NULL) {
			msg = "unknown Lua error";
		}
		snprintf(err, errlen, "%s", msg);
		lua_close(L);
		return LUA_LOAD_ERROR;
	}
	lua_close(L);
	return LUA_LOAD_OK;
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

struct link_move {
	struct wl_list *dest;
	struct wl_list *src;
};

static void move_all_links(struct link_move move) {
	struct wl_list *dest = move.dest, *src = move.src;
	wl_list_init(dest);
	while (!wl_list_empty(src)) {
		struct wl_list *link = src->next;
		wl_list_remove(link);
		wl_list_insert(dest->prev, link);
	}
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

static bool check_role_names(struct shale_lua_pending *pending, char *err, size_t errlen) {
	struct lua_pending_role *a;
	wl_list_for_each(a, &pending->roles, link) {
		struct lua_pending_role *b;
		wl_list_for_each(b, &pending->roles, link) {
			if (strcmp(a->name, b->name) == 0 &&
			    strcmp(a->identity, b->identity) != 0) {
				snprintf(err, errlen,
					 "role('%s', ...): already bound to another monitor",
					 a->name);
				return false;
			}
		}
	}
	return true;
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

/* Input settings apply after the old Lua state is gone, so check the new set first, with the
 * same checks as shale_input_reconfigure. Only when the reload writes such a key. */
static bool check_input(struct shale_lua_pending *pending, char *err, size_t errlen) {
	bool writes_input = false;
	struct lua_pending_config *c;
	wl_list_for_each(c, &pending->configs, link) {
		writes_input |= c->scope_kind == PENDING_CONFIG_GLOBAL &&
				(!strncmp(c->key, "keyboard.", 9) || !strncmp(c->key, "input.", 6));
	}
	if (!writes_input) {
		return true;
	}
	struct input_candidate candidate = {pending, ""};
	if (!shale_input_settings_valid(input_candidate_value, &candidate)) {
		snprintf(err, errlen, "%s keyboard or input settings are invalid (layout '%s')",
			 candidate.where,
			 input_candidate_value(&candidate, "keyboard.layout")
			     ? input_candidate_value(&candidate, "keyboard.layout")
			     : "");
		return false;
	}
	return true;
}

static bool apply_pending(struct shale_lua_pending *pending, char *err, size_t errlen) {
	struct shale_server *server = pending->server;

	struct lua_pending_config *c;
	wl_list_for_each(c, &pending->configs, link) {
		if (c->scope_kind != PENDING_CONFIG_MONITOR_OR_DESKTOP) {
			continue;
		}
		const char *scope = config_scope(pending, c);
		struct shale_monitor *m;
		struct shale_desktop *d;
		if (!resolve_config_for_scope(server, scope, &m, &d) &&
		    !shale_string_is_monitor_identity(scope) &&
		    shale_monitor_role_find_by_name(server, scope) == NULL &&
		    !pending_declares_role(pending, scope)) {
			snprintf(err, errlen,
				 "config_for('%s', ...): no such monitor, "
				 "desktop, or role",
				 c->scope_name);
			return false;
		}
	}
	if (!check_input(pending, err, errlen)) {
		return false;
	}
	if (!check_role_names(pending, err, errlen)) {
		return false;
	}

	/* Build the replacement monitor profile store separately. If a live
	 * backend rejects it, restore the previous store before touching any
	 * other Lua-owned state. */
	struct wl_list old_monitor_profiles;
	move_all_links((struct link_move){&old_monitor_profiles, &server->monitor_profiles});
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
	bool outputs_ok = shale_output_configure_many(server, profile_outputs, profile_configs,
						      configured_count, err, errlen);
	free(profile_configs);
	free((void *)profile_outputs);
	if (!outputs_ok) {
		shale_monitor_profile_store_clear(server);
		move_all_links(
		    (struct link_move){&server->monitor_profiles, &old_monitor_profiles});
		return false;
	}
	wl_list_for_each(profile_output, &server->outputs, link) {
		shale_monitor_profile_apply_logical(server, profile_output);
	}
	struct wl_list new_monitor_profiles;
	move_all_links((struct link_move){&new_monitor_profiles, &server->monitor_profiles});
	move_all_links((struct link_move){&server->monitor_profiles, &old_monitor_profiles});
	shale_monitor_profile_store_clear(server);
	move_all_links((struct link_move){&server->monitor_profiles, &new_monitor_profiles});

	shale_config_clear_lua_owned(server);
	shale_bindings_remove_lua_owned(server);
	shale_rule_remove_lua_owned(server);
	shale_anim_profile_store_reset(server);
	/* The roles are declared again below; keep the runtime collapse state of each one. */
	struct wl_list old_roles;
	move_all_links((struct link_move){&old_roles, &server->monitor_roles});
	shale_workspace_group_store_clear(server);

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
		shale_rule_add_lua(server, r->pattern, r->options);
	}

	struct lua_pending_profile *p;
	wl_list_for_each(p, &pending->profiles, link) {
		shale_anim_profile_store_set(server, p->name, &p->def, true);
	}

	server->config.defer_input = true;
	wl_list_for_each(c, &pending->configs, link) {
		if (c->scope_kind == PENDING_CONFIG_GLOBAL) {
			shale_config_set_lua(server, c->key, c->value);
			continue;
		}
		const char *scope = config_scope(pending, c);
		bool is_identity = shale_string_is_monitor_identity(scope);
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
		} else if (!is_identity) {
			shale_config_set_for_role(server, scope,
						  (struct shale_config_kv){c->key, c->value}, true);
		}
	}
	server->config.defer_input = false;

	struct lua_pending_role *rp;
	wl_list_for_each(rp, &pending->roles, link) {
		enum shale_monitor_role_policy policy = ROLE_POLICY_PARK;
		if (strcmp(rp->policy_str, "collapse") == 0) {
			policy = ROLE_POLICY_COLLAPSE;
		} else if (strcmp(rp->policy_str, "move_to_fallback") == 0) {
			policy = ROLE_POLICY_MOVE_TO_FALLBACK;
		}
		shale_monitor_role_declare(server,
					   (struct shale_identity_name){rp->identity, rp->name},
					   policy, rp->fallback_role);
	}
	shale_monitor_role_keep_collapse(server, &old_roles);

	struct lua_pending_group *gp;
	wl_list_for_each(gp, &pending->groups, link) {
		shale_workspace_group_declare(
		    server, gp->name, (const char (*)[64])gp->member_roles, gp->member_count,
		    (const char (*)[64])gp->member_desktops);
	}

	if (!server->autostart_ran) {
		struct lua_pending_autostart *a;
		wl_list_for_each(a, &pending->autostarts, link) {
			struct shale_autostart_entry entry;
			SHALE_STR_COPY(entry.cmd, a->cmd);
			stage_link(&server->autostart_commands, &entry, sizeof(entry));
		}
	}

	shale_idle_set_entries(server, pending->idle_entries, pending->idle_entry_count);

	shale_input_reconfigure(server);
	shale_config_applied(server, NULL);
	shale_rule_effects_reapply_all(server);
	shale_layer_effects_reapply_all(server);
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

static void emit_reload_error(struct shale_server *server, const char *message) {
	shale_log_error("config_lua: %s", message);
	snprintf(server->config_error, sizeof(server->config_error), "%s", message);
	struct shale_event event = {0};
	event.type = EVENT_CONFIG_RELOAD_ERROR;
	event.text = message;
	shale_ipc_emit(server, &event);
}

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
	const size_t count = sizeof(candidates) / sizeof(candidates[0]);

	for (size_t i = 0; i < count; i++) {
		struct shale_lua_pending pending;
		pending_init(&pending, server);
		char err[512];
		enum lua_load_result result =
		    load_and_run(server, candidates[i].path, &pending, err, sizeof(err),
				 candidates[i].inline_source);

		if (result == LUA_LOAD_MISSING) {
			pending_free(&pending);
			continue;
		}
		bool applied = result == LUA_LOAD_OK && apply_pending(&pending, err, sizeof(err));
		pending_free(&pending);
		if (applied) {
			return;
		}
		/* A rejected config changed nothing, so the next one can load. */
		shale_log_error("config_lua: failed to load %s: %s",
				candidates[i].path != NULL ? candidates[i].path
							   : "built-in default init.lua",
				err);
		snprintf(server->config_error, sizeof(server->config_error), "%s", err);
		/* A broken user file starts on the built-in defaults (shale-453). */
		if (i == 0) {
			i = count - 2;
		}
	}

	shale_log_error("config_lua: no init.lua could be loaded; running with "
			"compiled-in defaults only");
}

void shale_lua_finish(struct shale_server *server) { (void)server; }

bool shale_lua_reload(struct shale_server *server) {
	char path[512];
	resolve_init_lua_path(path, sizeof(path));

	struct shale_lua_pending pending;
	pending_init(&pending, server);
	char err[512];
	enum lua_load_result result = load_and_run(server, path, &pending, err, sizeof(err), NULL);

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
	if (ok) {
		server->config_error[0] = '\0';
	} else {
		emit_reload_error(server, apply_err);
	}
	pending_free(&pending);
	return ok;
}
