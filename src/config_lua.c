#include <lauxlib.h>
#include <lua.h>
#include <lualib.h>
#include <limits.h>
#include <math.h>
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
enum lua_pending_monitor_action_kind {
	PENDING_MON_POS,
	PENDING_MON_MODE,
	PENDING_MON_SCALE,
	PENDING_MON_TRANSFORM,
	PENDING_MON_ENABLED,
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
	double scale;
	enum wl_output_transform transform;
	bool enabled;
	char names[32][64];
	int name_count;
	char str[128];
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
	char member_roles[32][64];
	char member_desktops[32][64];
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

_Static_assert(offsetof(struct lua_pending_bind, link) == 0, "stage_alloc requires link first");
_Static_assert(offsetof(struct lua_pending_rule, link) == 0, "stage_alloc requires link first");
_Static_assert(offsetof(struct lua_pending_config, link) == 0, "stage_alloc requires link first");
_Static_assert(offsetof(struct lua_pending_profile, link) == 0, "stage_alloc requires link first");
_Static_assert(offsetof(struct lua_pending_monitor, link) == 0, "stage_alloc requires link first");
_Static_assert(offsetof(struct lua_pending_autostart, link) == 0,
	       "stage_alloc requires link first");
_Static_assert(offsetof(struct shale_autostart_entry, link) == 0,
	       "stage_alloc requires link first");
_Static_assert(offsetof(struct lua_pending_role, link) == 0, "stage_alloc requires link first");
_Static_assert(offsetof(struct lua_pending_group, link) == 0, "stage_alloc requires link first");

static void *stage_alloc(struct wl_list *list, size_t size) {
	struct wl_list *link = shale_xcalloc(1, size);
	wl_list_insert(list->prev, link);
	return link;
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

static const char *lua_value_to_string(lua_State *L, int idx, char *buf, size_t buflen) {
	int type = lua_type(L, idx);
	switch (type) {
	case LUA_TSTRING:
	case LUA_TNUMBER:
		snprintf(buf, buflen, "%s", lua_tostring(L, idx));
		return buf;
	case LUA_TBOOLEAN: {
		const char *value = "false";
		if (lua_toboolean(L, idx)) {
			value = "true";
		}
		snprintf(buf, buflen, "%s", value);
		return buf;
	}
	default:
		return NULL;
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
			return luaL_error(L, "rule() option keys must be strings");
		}
		const char *key = lua_tostring(L, -2);
		char valbuf[128];
		const char *val = lua_value_to_string(L, -1, valbuf, sizeof(valbuf));
		if (val == NULL) {
			wl_list_remove(&r->link);
			free(r);
			return luaL_error(L, "rule() option '%s' has an unsupported value type",
					  key);
		}
		char tok[256];
		const char *sep = "";
		if (r->options[0] != '\0') {
			sep = " ";
		}
		snprintf(tok, sizeof(tok), "%s%s=%s", sep, key, val);
		strncat(r->options, tok, sizeof(r->options) - strlen(r->options) - 1);
		lua_pop(L, 1);
	}

	return 0;
}

static void stage_config_kv(lua_State *L, struct shale_config_kv kv,
			    enum lua_pending_config_scope scope_kind, const char *scope_name) {
	struct shale_lua_pending *pending = pending_from_registry(L);
	struct lua_pending_config *c = stage_alloc(&pending->configs, sizeof(*c));
	luaL_where(L, 1);
	SHALE_STR_COPY(c->where, lua_tostring(L, -1));
	lua_pop(L, 1);
	SHALE_STR_COPY(c->key, kv.key);
	SHALE_STR_COPY(c->value, kv.value);
	c->scope_kind = scope_kind;
	if (scope_name != NULL) {
		SHALE_STR_COPY(c->scope_name, scope_name);
	}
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
			char valbuf[256];
			const char *val = lua_value_to_string(L, -1, valbuf, sizeof(valbuf));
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
	char valbuf[256];
	const char *val = lua_value_to_string(L, 2, valbuf, sizeof(valbuf));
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
	char valbuf[256];
	const char *val = lua_value_to_string(L, 3, valbuf, sizeof(valbuf));
	if (val == NULL) {
		return luaL_error(L, "config_for('%s', '%s', value): unsupported value type", scope,
				  key);
	}
	if (strcmp(key, "xwayland.enabled") == 0) {
		return luaL_error(L, "xwayland.enabled cannot be scoped");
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
		p = stage_alloc(&pending->profiles, sizeof(*p));
		SHALE_STR_COPY(p->name, name);
	}
	p->def = def;
	return 0;
}

static struct lua_pending_monitor *stage_monitor_action(struct shale_lua_pending *pending,
							const char *identity,
							enum lua_pending_monitor_action_kind kind) {
	struct lua_pending_monitor *a = stage_alloc(&pending->monitors, sizeof(*a));
	SHALE_STR_COPY(a->identity, identity);
	a->kind = kind;
	return a;
}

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
		struct lua_pending_monitor *a =
		    stage_monitor_action(pending, identity, PENDING_MON_MODE);
		a->width = w;
		a->height = h;
		a->refresh_hz = rate;
	}

	lua_getfield(L, 2, "desktop");
	if (lua_type(L, -1) == LUA_TTABLE) {
		struct lua_pending_monitor *a =
		    stage_monitor_action(pending, identity, PENDING_MON_DESKTOPS);
		int len = (int)lua_objlen(L, -1);
		for (int i = 1; i <= len && a->name_count < 32; i++) {
			lua_rawgeti(L, -1, i);
			snprintf(a->names[a->name_count++], sizeof(a->names[0]), "%s",
				 luaL_checkstring(L, -1));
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

	lua_getfield(L, 2, "scale");
	if (!lua_isnil(L, -1)) {
		double scale = luaL_checknumber(L, -1);
		if (!shale_output_scale_valid(scale)) {
			return luaL_error(L,
					  "monitor('%s', ...): scale must be "
					  "from %.1f to %.1f",
					  identity, SHALE_OUTPUT_SCALE_MIN, SHALE_OUTPUT_SCALE_MAX);
		}
		struct lua_pending_monitor *a =
		    stage_monitor_action(pending, identity, PENDING_MON_SCALE);
		a->scale = scale;
	}
	lua_pop(L, 1);

	char transform_str[32];
	lua_getfield(L, 2, "transform");
	if (!lua_isnil(L, -1)) {
		if (lua_type(L, -1) != LUA_TSTRING) {
			return luaL_error(L, "monitor('%s', ...): transform must be a string",
					  identity);
		}
		snprintf(transform_str, sizeof(transform_str), "%s", lua_tostring(L, -1));
		enum wl_output_transform transform;
		if (!shale_output_transform_parse(transform_str, &transform)) {
			return luaL_error(L, "monitor('%s', ...): invalid transform '%s'", identity,
					  transform_str);
		}
		struct lua_pending_monitor *a =
		    stage_monitor_action(pending, identity, PENDING_MON_TRANSFORM);
		a->transform = transform;
	}
	lua_pop(L, 1);

	lua_getfield(L, 2, "enabled");
	if (!lua_isnil(L, -1)) {
		if (!lua_isboolean(L, -1)) {
			return luaL_error(L, "monitor('%s', ...): enabled must be boolean",
					  identity);
		}
		struct lua_pending_monitor *a =
		    stage_monitor_action(pending, identity, PENDING_MON_ENABLED);
		a->enabled = lua_toboolean(L, -1);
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

	struct lua_pending_role *a = stage_alloc(&pending->roles, sizeof(*a));
	SHALE_STR_COPY(a->name, name);
	SHALE_STR_COPY(a->identity, identity);
	SHALE_STR_COPY(a->policy_str, policy);
	SHALE_STR_COPY(a->fallback_role, fallback);

	return 0;
}

/* group(name, {role=desktop, ...}): table keys are role names, values are
 * the desktop name to activate on that role's monitor. */
static int l_group(lua_State *L) {
	struct shale_lua_pending *pending = pending_from_registry(L);
	const char *name = luaL_checkstring(L, 1);
	luaL_checktype(L, 2, LUA_TTABLE);

	struct lua_pending_group *a = stage_alloc(&pending->groups, sizeof(*a));
	SHALE_STR_COPY(a->name, name);

	lua_pushnil(L);
	while (lua_next(L, 2) != 0) {
		if (lua_type(L, -2) != LUA_TSTRING) {
			wl_list_remove(&a->link);
			free(a);
			return luaL_error(L, "group('%s', ...): keys must be strings", name);
		}
		if (lua_type(L, -1) != LUA_TSTRING) {
			wl_list_remove(&a->link);
			free(a);
			return luaL_error(L, "group('%s', ...): values must be strings", name);
		}
		if (a->member_count >= 32) {
			lua_pop(L, 1);
			continue;
		}
		const char *role_name = lua_tostring(L, -2);
		const char *desktop_name = lua_tostring(L, -1);
		SHALE_STR_COPY(a->member_roles[a->member_count], role_name);
		SHALE_STR_COPY(a->member_desktops[a->member_count], desktop_name);
		a->member_count++;
		lua_pop(L, 1);
	}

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

static void stage_autostart(struct shale_lua_pending *pending, const char *cmd) {
	struct lua_pending_autostart *a = stage_alloc(&pending->autostarts, sizeof(*a));
	SHALE_STR_COPY(a->cmd, cmd);
}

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

static int l_idle(lua_State *L) {
	struct shale_lua_pending *pending = pending_from_registry(L);
	luaL_checktype(L, 1, LUA_TTABLE);
	int len = (int)lua_objlen(L, 1);
	pending->idle_entry_count = 0;
	for (int i = 1; i <= len && pending->idle_entry_count < SHALE_MAX_IDLE_ENTRIES; i++) {
		lua_rawgeti(L, 1, i);
		luaL_checktype(L, -1, LUA_TTABLE);
		lua_getfield(L, -1, "timeout_ms");
		double timeout = luaL_checknumber(L, -1);
		lua_pop(L, 1);
		lua_getfield(L, -1, "action");
		const char *action = luaL_checkstring(L, -1);
		struct shale_idle_entry *e = &pending->idle_entries[pending->idle_entry_count++];
		e->timeout_ms = (uint32_t)timeout;
		snprintf(e->action, sizeof(e->action), "%s", action);
		lua_pop(L, 2); /* action value + the entry table from lua_rawgeti */
	}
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
		if (mp->kind == PENDING_MON_NAME && strcmp(mp->str, c->scope_name) == 0) {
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
			shale_monitor_profile_add_config(
			    server, scope, (struct shale_config_kv){c->key, c->value});
		}
	}

	struct lua_pending_monitor *mp;
	wl_list_for_each(mp, &pending->monitors, link) {
		switch (mp->kind) {
		case PENDING_MON_POS:
			shale_monitor_profile_add_pos(server, mp->identity,
						      (struct shale_ipoint){mp->x, mp->y});
			break;
		case PENDING_MON_MODE:
			shale_monitor_profile_add_mode(server, mp->identity,
						       (struct shale_isize){mp->width, mp->height},
						       mp->refresh_hz);
			break;
		case PENDING_MON_SCALE:
			shale_monitor_profile_add_scale(server, mp->identity, mp->scale);
			break;
		case PENDING_MON_TRANSFORM:
			shale_monitor_profile_add_transform(server, mp->identity, mp->transform);
			break;
		case PENDING_MON_ENABLED:
			shale_monitor_profile_add_enabled(server, mp->identity, mp->enabled);
			break;
		case PENDING_MON_DESKTOPS:
			shale_monitor_profile_add_desktops(
			    server, mp->identity, (const char (*)[64])mp->names, mp->name_count);
			break;
		case PENDING_MON_NAME:
			shale_monitor_profile_add_name(
			    server, (struct shale_identity_name){mp->identity, mp->str});
			break;
		}
	}
}

/* The value a key has after this reload: the last staged global write, else a value not owned by
 * Lua (Lua-owned values are dropped by the reload), else NULL. Sets *where for a staged write. */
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
		if (!e->from_lua && strcmp(e->key, key) == 0) {
			return e->value;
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
			 candidate.where, input_candidate_value(&candidate, "keyboard.layout")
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
				shale_config_set_for_monitor_lua(
				    server, m, (struct shale_config_kv){c->key, c->value});
			} else {
				shale_config_set_for_desktop_lua(
				    server, d, (struct shale_config_kv){c->key, c->value});
			}
		} else if (!is_identity) {
			shale_config_set_for_role_lua(server, scope,
						      (struct shale_config_kv){c->key, c->value});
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

	struct lua_pending_group *gp;
	wl_list_for_each(gp, &pending->groups, link) {
		shale_workspace_group_declare(
		    server, gp->name, (const char (*)[64])gp->member_roles, gp->member_count,
		    (const char (*)[64])gp->member_desktops);
	}

	if (!server->autostart_ran) {
		struct lua_pending_autostart *a;
		wl_list_for_each(a, &pending->autostarts, link) {
			struct shale_autostart_entry *entry =
			    stage_alloc(&server->autostart_commands, sizeof(*entry));
			SHALE_STR_COPY(entry->cmd, a->cmd);
		}
	}

	shale_idle_set_entries(server, pending->idle_entries, pending->idle_entry_count);

	shale_fx_blur_configure(server);
	shale_layer_configure_all(server);
	shale_tree_relayout(server);
	shale_input_reconfigure(server);
	shale_effects_apply_all(server);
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

	for (size_t i = 0; i < sizeof(candidates) / sizeof(candidates[0]); i++) {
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
		if (result == LUA_LOAD_ERROR) {
			const char *path_name = "built-in default init.lua";
			if (candidates[i].path != NULL) {
				path_name = candidates[i].path;
			}
			shale_log_error("config_lua: failed to load %s: %s", path_name, err);
			pending_free(&pending);
			continue;
		}

		char apply_err[256];
		bool applied = apply_pending(&pending, apply_err, sizeof(apply_err));
		pending_free(&pending);
		if (applied) {
			return;
		}
		/* A rejected config changed nothing, so the next one can load. */
		shale_log_error("config_lua: %s: %s",
				candidates[i].path != NULL ? candidates[i].path
							   : "built-in default init.lua",
				apply_err);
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
	if (!ok) {
		emit_reload_error(server, apply_err);
	}
	pending_free(&pending);
	return ok;
}
