#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "shale.h"

struct default_kv {
	const char *key;
	const char *value;
};

static const struct default_kv defaults[] = {
    {"border_width", "2"},
    {"keyboard.rules", ""},
    {"keyboard.model", ""},
    {"keyboard.layout", ""},
    {"keyboard.variant", ""},
    {"keyboard.options", ""},
    {"keyboard.repeat_rate", "25"},
    {"keyboard.repeat_delay_ms", "600"},
    {"input.tablet_output", ""},
    {"input.tap_to_click", "true"},
    {"input.natural_scroll", "false"},
    {"input.left_handed", "false"},
    {"input.accel_speed", "0"},
    {"input.accel_profile", "adaptive"},
    {"render.allow_tearing", "false"},
    {"underscan.top", "0"},
    {"underscan.right", "0"},
    {"underscan.bottom", "0"},
    {"underscan.left", "0"},
    {"window_gap", "0"},
    {"window_gap_inner", "0"},
    {"split_ratio", "0.5"},
    {"borderless_monocle", "true"},
    {"gapless_monocle", "true"},
    {"focused_border_color", "#5CC4C4"},
    {"normal_border_color", "#2F4256"},
    {"urgent_border_color", "#E5533D"},
    {"presel_feedback_color", "#5CC4C4"},
    {"presel_feedback_fill_alpha", "0.12"},
    {"presel_feedback_mode", "retile"}, /* "retile" or "overlay" */
    {"opacity.enabled", "true"},
    {"opacity.default", "1.0"},
    {"blur.enabled", "false"},
    {"blur.strength",
     "-1"}, /* -1 = unset, use full strength; 0-10 = explicit level */
    {"blur.exclude", ""},
    {"blur.xray", "false"},
    /* "wallpaper": tiled windows sample only the cached, preblurred
     * background (as SwayFX does), so neighbouring tiles never force a
     * per-frame re-blur.  "exact": also blur neighbours within reach. */
    {"blur.tiled_backdrop", "wallpaper"},
    {"blur.ignore_transparent", "false"},
    {"blur.passes", "3"},
    {"blur.radius", "5"},
    {"blur.noise", "0.02"},
    {"blur.brightness", "0.9"},
    {"blur.contrast", "0.9"},
    {"blur.saturation", "1.1"},
    {"shadow.enabled", "false"},
    {"shadow.blur_sigma", "20"},
    {"shadow.offset_x", "0"},
    {"shadow.offset_y", "0"},
    {"shadow.color", "#0000007F"},
    {"dim_inactive.default", "0.0"},
    {"dim_inactive.unfocused_color", "#000000FF"},
    {"dim_inactive.urgent_color", "#900000FF"},
    {"corner.radius", "0"},
    {"corner.sdf.enabled", "false"},
    /* reserved: inert since the SDF pass replaced scene masks */
    {"corner.mask_color", "#00000000"},
    {"floating.width_ratio", "0.5"},
    {"floating.height_ratio", "0.6"},
    {"animation.window_open", "0"},
    {"animation.window_close", "0"},
    {"animation.move", "0"},
    {"animation.resize", "0"},
    {"animation.workspace", "0"},
    {"animation.profile", "default"},
    {"animation.curve", ""},
    {"scratchpad.spawn_command", "alacritty --class=shale-scratch"},
    {"scratchpad.default", ""},
    {"scratch.width_ratio", "0.5"},
    {"scratch.height_ratio", "0.5"},
    {"bindings.chain_timeout_ms", "1000"},
    {"bindings.repeat_delay_ms", "0"},
    {"bindings.repeat_interval_ms", "40"},
    {"navigation.cross_monitor", "false"},
    {"easymotion.keys", "abcdefghijklmnopqrstuvwxyz"},
    {"easymotion.font", "Sans Bold"},
    {"easymotion.font_file", ""},
    {"easymotion.font_size", "16"},
    {"easymotion.padding_x", "10"},
    {"easymotion.padding_y", "5"},
    {"easymotion.min_width", "28"},
    {"easymotion.min_height", "24"},
    {"easymotion.corner_radius", "5"},
    {"easymotion.border_width", "1"},
    {"easymotion.background_color", "#0A0D0FE0"},
    {"easymotion.border_color", "#D9EBFFFF"},
    {"easymotion.text_color", "#FFFFFFFF"},
    {"overview.mode", "expose"},
    {"overview.filter", "all-desktops"},
    {"overview.layout", "natural"},
    {"overview.animation", "skippy"},
    {"overview.blur", "false"},
    {"overview.focus_follows_mouse", "true"},
    {"overview.switch_release_key", "Super_L"},
    {"overview.action", "node -f {}"},
    {"overview.outer_gap", "32"},
    {"overview.inner_gap", "20"},
    {"overview.section_gap", "32"},
    {"overview.section_label_height", "0"},
    {"overview.min_preview_short_edge", "48"},
    {"overview.max_preview_scale", "1.0"},
    {"overview.dim_color", "#000000A0"},
    {"overview.selection_color", "#5CC4C4FF"},
    {"overview.selection_width", "4"},
    {"overview.workspace_gap", "20"},
    {"overview.workspace_strip_height", "0.30"},
    {"overview.activities_strip_height", "0.16"},
    {"overview.workspace_background_color", "#20242bd9"},
    {"layout.min_window_width", "80"},
    {"layout.min_window_height", "60"},
    {"layout.min_window_width_ratio", "0.10"},
    {"layout.min_window_height_ratio", "0.10"},
    /* reserved: float is the only overflow behavior (F-14) */
    {"bsp.overflow_policy", "float"},
    {"session.vt_switching", "true"},
    {"pointer_modifier", "super"},
    {"pointer_action1", "move"},
    {"pointer_action2", "resize_side"},
    {"pointer_action3", "resize_corner"},
    {"pointer_move_preview_color", "#5CC4C4"},
    {"pointer_move_preview_fill_alpha", "0.35"},
    {"pointer_move_preview_empty_fill_alpha", "0.14"},
    {"pointer_move_preview_empty_scale", "0.72"},
    {"pointer_move_preview_fade_duration_ms", "100"},
    {"pointer_move_preview_duration_ms", "120"},
    {"move_step", "20"},
    {"xwayland.enabled", "true"},
    {"monitor.primary", ""},
    {"idle.dim_color", "#00000090"},
    {"idle.fade_duration_ms", "500"},
    {"idle.power_fade_duration_ms", "500"},
};

static uint32_t key_hash(const char *key) {
	uint32_t h = 2166136261u; /* FNV-1a */
	for (const unsigned char *p = (const unsigned char *)key; *p; p++) {
		h ^= *p;
		h *= 16777619u;
	}
	return h;
}

static unsigned *scope_counter(struct shale_config *config, const char *key) {
	if (strncmp(key, "desktop:", 8) == 0) {
		return &config->scoped_desktop;
	}
	if (strncmp(key, "monitor:", 8) == 0) {
		return &config->scoped_monitor;
	}
	if (strncmp(key, "role:", 5) == 0) {
		return &config->scoped_role;
	}
	return NULL;
}

static struct shale_config_entry *find_entry(struct shale_server *server,
					     const char *key) {
	uint32_t h = key_hash(key);
	for (struct shale_config_entry *e =
		 server->config.buckets[h % SHALE_CONFIG_BUCKETS];
	     e != NULL; e = e->hash_next) {
		if (e->hash == h && strcmp(e->key, key) == 0) {
			return e;
		}
	}
	return NULL;
}

static struct shale_config_entry *entry_create(struct shale_server *server,
					       const char *key) {
	struct shale_config_entry *e = shale_xcalloc(1, sizeof(*e));
	snprintf(e->key, sizeof(e->key), "%s", key);
	e->hash = key_hash(e->key);
	struct shale_config_entry **bucket =
	    &server->config.buckets[e->hash % SHALE_CONFIG_BUCKETS];
	e->hash_next = *bucket;
	*bucket = e;
	unsigned *count = scope_counter(&server->config, e->key);
	if (count != NULL) {
		(*count)++;
	}
	wl_list_insert(&server->config.entries, &e->link);
	return e;
}

static void entry_destroy(struct shale_server *server,
			  struct shale_config_entry *e) {
	struct shale_config_entry **p =
	    &server->config.buckets[e->hash % SHALE_CONFIG_BUCKETS];
	while (*p != NULL && *p != e) {
		p = &(*p)->hash_next;
	}
	if (*p == e) {
		*p = e->hash_next;
	}
	unsigned *count = scope_counter(&server->config, e->key);
	if (count != NULL && *count > 0) {
		(*count)--;
	}
	wl_list_remove(&e->link);
	free(e);
}

static void scoped_key(char *out, size_t out_len, const char *scope,
		       uint32_t id, const char *key) {
	snprintf(out, out_len, "%s:%u:%s", scope, id, key);
}

static void scoped_key_name(char *out, size_t out_len, const char *scope,
			    const char *name, const char *key) {
	snprintf(out, out_len, "%s:%s:%s", scope, name, key);
}

void shale_config_init(struct shale_server *server) {
	memset(&server->config, 0, sizeof(server->config));
	wl_list_init(&server->config.entries);
	shale_config_reset(server);
}

void shale_config_finish(struct shale_server *server) {
	struct shale_config_entry *e, *tmp;
	wl_list_for_each_safe(e, tmp, &server->config.entries, link) {
		entry_destroy(server, e);
	}
}

void shale_config_reset(struct shale_server *server) {
	shale_config_finish(server);
	for (size_t i = 0; i < sizeof(defaults) / sizeof(defaults[0]); i++) {
		shale_config_set(server, defaults[i].key, defaults[i].value);
	}
}

/* The result borrows config storage; copy it before changes or reset. */
const char *shale_config_get(struct shale_server *server, const char *key) {
	struct shale_config_entry *e = find_entry(server, key);
	if (e == NULL) {
		return NULL;
	}
	return e->value;
}

static bool config_set(struct shale_server *server, const char *key,
		       bool from_lua, const char *value) {
	struct shale_config_entry *e = find_entry(server, key);
	if (e == NULL) {
		e = entry_create(server, key);
	}
	char previous[sizeof(e->value)];
	snprintf(previous, sizeof(previous), "%s", e->value);
	bool previous_lua = e->from_lua;
	snprintf(e->value, sizeof(e->value), "%s", value);
	e->from_lua = from_lua;
	if ((!strncmp(key, "keyboard.", 9) || !strncmp(key, "input.", 6)) &&
	    !shale_input_reconfigure(server)) {
		snprintf(e->value, sizeof(e->value), "%s", previous);
		e->from_lua = previous_lua;
		return false;
	}
	if (strcmp(key, "monitor.primary") == 0) {
		shale_primary_monitor_refresh(server);
	}
	if (strncmp(key, "mirror.", 7) == 0) {
		shale_mirror_reconcile(server);
	}
	return true;
}

bool shale_config_set(struct shale_server *server, const char *key,
		      const char *value) {
	return config_set(server, key, false, value);
}

bool shale_config_set_lua(struct shale_server *server, const char *key,
			  const char *value) {
	return config_set(server, key, true, value);
}

void shale_config_clear_lua_owned(struct shale_server *server) {
	struct shale_config_entry *e, *tmp;
	wl_list_for_each_safe(e, tmp, &server->config.entries, link) {
		if (e->from_lua) {
			entry_destroy(server, e);
		}
	}
}

const char *shale_config_get_for_role(struct shale_server *server,
				      const char *role_name, const char *key) {
	if (role_name != NULL && role_name[0] != '\0' &&
	    server->config.scoped_role > 0) {
		char scoped[256];
		scoped_key_name(scoped, sizeof(scoped), "role", role_name, key);
		const char *v = shale_config_get(server, scoped);
		if (v != NULL) {
			return v;
		}
	}
	return shale_config_get(server, key);
}

const char *shale_config_get_for_monitor(struct shale_server *server,
					 struct shale_monitor *m,
					 const char *key) {
	if (m != NULL) {
		char scoped[256];
		const char *v = NULL;
		if (server->config.scoped_monitor > 0) {
			scoped_key(scoped, sizeof(scoped), "monitor", m->id,
				   key);
			v = shale_config_get(server, scoped);
		}
		if (v != NULL) {
			return v;
		}
		if (m->role[0] != '\0') {
			return shale_config_get_for_role(server, m->role, key);
		}
	}
	return shale_config_get(server, key);
}

const char *shale_config_get_for_desktop(struct shale_server *server,
					 struct shale_desktop *d,
					 const char *key) {
	if (d != NULL) {
		char scoped[256];
		const char *v = NULL;
		if (server->config.scoped_desktop > 0) {
			scoped_key(scoped, sizeof(scoped), "desktop", d->id,
				   key);
			v = shale_config_get(server, scoped);
		}
		if (v != NULL) {
			return v;
		}
		return shale_config_get_for_monitor(server, d->monitor, key);
	}
	return shale_config_get(server, key);
}

bool shale_config_set_for_monitor(struct shale_server *server,
				  struct shale_monitor *m,
				  struct shale_config_kv kv) {
	if (m == NULL) {
		return false;
	}
	char scoped[256];
	scoped_key(scoped, sizeof(scoped), "monitor", m->id, kv.key);
	return shale_config_set(server, scoped, kv.value);
}

bool shale_config_set_for_desktop(struct shale_server *server,
				  struct shale_desktop *d,
				  struct shale_config_kv kv) {
	if (d == NULL) {
		return false;
	}
	char scoped[256];
	scoped_key(scoped, sizeof(scoped), "desktop", d->id, kv.key);
	return shale_config_set(server, scoped, kv.value);
}

bool shale_config_set_for_monitor_lua(struct shale_server *server,
				      struct shale_monitor *m,
				      struct shale_config_kv kv) {
	if (m == NULL) {
		return false;
	}
	char scoped[256];
	scoped_key(scoped, sizeof(scoped), "monitor", m->id, kv.key);
	return shale_config_set_lua(server, scoped, kv.value);
}

bool shale_config_set_for_role(struct shale_server *server,
			       const char *role_name,
			       struct shale_config_kv kv) {
	if (role_name == NULL || role_name[0] == '\0') {
		return false;
	}
	char scoped[256];
	scoped_key_name(scoped, sizeof(scoped), "role", role_name, kv.key);
	return shale_config_set(server, scoped, kv.value);
}

bool shale_config_set_for_role_lua(struct shale_server *server,
				   const char *role_name,
				   struct shale_config_kv kv) {
	if (role_name == NULL || role_name[0] == '\0') {
		return false;
	}
	char scoped[256];
	scoped_key_name(scoped, sizeof(scoped), "role", role_name, kv.key);
	return shale_config_set_lua(server, scoped, kv.value);
}

bool shale_config_set_for_desktop_lua(struct shale_server *server,
				      struct shale_desktop *d,
				      struct shale_config_kv kv) {
	if (d == NULL) {
		return false;
	}
	char scoped[256];
	scoped_key(scoped, sizeof(scoped), "desktop", d->id, kv.key);
	return shale_config_set_lua(server, scoped, kv.value);
}

double shale_config_get_double(struct shale_server *server, const char *key,
			       double fallback) {
	const char *v = shale_config_get(server, key);
	if (v == NULL || v[0] == '\0') {
		return fallback;
	}
	return atof(v);
}

int shale_config_get_int(struct shale_server *server, const char *key,
			 int fallback) {
	const char *v = shale_config_get(server, key);
	if (v == NULL || v[0] == '\0') {
		return fallback;
	}
	return atoi(v);
}

bool shale_config_get_bool(struct shale_server *server, const char *key,
			   bool fallback) {
	const char *v = shale_config_get(server, key);
	if (v == NULL || v[0] == '\0') {
		return fallback;
	}
	return strcmp(v, "true") == 0 || strcmp(v, "on") == 0 ||
	       strcmp(v, "1") == 0;
}

static void parse_color_value(const char *value, float out[4]) {
	out[3] = 1.0f;
	if (value == NULL || value[0] != '#' || strlen(value) < 7) {
		out[0] = out[1] = out[2] = 0.5f;
		return;
	}
	unsigned int r = 0, g = 0, b = 0, a = 255;
	sscanf(value + 1, "%2x%2x%2x%2x", &r, &g, &b, &a);
	out[0] = (float)r / 255.0f;
	out[1] = (float)g / 255.0f;
	out[2] = (float)b / 255.0f;
	out[3] = (float)a / 255.0f;
}

void shale_config_get_color(struct shale_server *server, const char *key,
			    float out[4]) {
	parse_color_value(shale_config_get(server, key), out);
}

double shale_config_get_double_for_desktop(struct shale_server *server,
					   struct shale_desktop *d,
					   const char *key, double fallback) {
	const char *v = shale_config_get_for_desktop(server, d, key);
	if (v == NULL || v[0] == '\0') {
		return fallback;
	}
	return atof(v);
}

int shale_config_get_int_for_desktop(struct shale_server *server,
				     struct shale_desktop *d, const char *key,
				     int fallback) {
	const char *v = shale_config_get_for_desktop(server, d, key);
	if (v == NULL || v[0] == '\0') {
		return fallback;
	}
	return atoi(v);
}

bool shale_config_get_bool_for_desktop(struct shale_server *server,
				       struct shale_desktop *d, const char *key,
				       bool fallback) {
	const char *v = shale_config_get_for_desktop(server, d, key);
	if (v == NULL || v[0] == '\0') {
		return fallback;
	}
	return strcmp(v, "true") == 0 || strcmp(v, "on") == 0 ||
	       strcmp(v, "1") == 0;
}

void shale_config_get_color_for_desktop(struct shale_server *server,
					struct shale_desktop *d,
					const char *key, float out[4]) {
	parse_color_value(shale_config_get_for_desktop(server, d, key), out);
}
