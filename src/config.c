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
	{"window_gap", "0"},
	{"split_ratio", "0.5"},
	{"borderless_monocle", "true"},
	{"gapless_monocle", "true"},
	{"focused_border_color", "#5CC4C4"},
	{"normal_border_color", "#2F4256"},
	{"urgent_border_color", "#E5533D"},
	{"presel_feedback_color", "#5CC4C4"},
	{"presel_feedback_fill_alpha", "0.12"},
	{"presel_feedback_mode", "retile"}, /* "retile" or "overlay" */
	{"external_rules_command", ""},
	{"blur.enabled", "false"},
	{"blur.strength", "0"},
	{"blur.exclude", ""},
	{"corner.radius", "0"},
	{"shadow.enabled", "false"},
	{"shadow.radius", "0"},
	{"shadow.opacity", "0"},
	{"shadow.offset", "0,0"},
	{"animation.window_open", "0"},
	{"animation.window_close", "0"},
	{"animation.move", "0"},
	{"animation.resize", "0"},
	{"animation.workspace", "0"},
	{"scratchpad.spawn_command", "alacritty --class=shale-scratch"},
	{"scratchpad.default", ""},
	{"scratch.width_ratio", "0.5"},
	{"scratch.height_ratio", "0.5"},
	{"bindings.chain_timeout_ms", "1000"},
	{"bindings.repeat_delay_ms", "600"},
	{"bindings.repeat_interval_ms", "40"},
	{"layout.min_window_width", "80"},
	{"layout.min_window_height", "60"},
	{"session.vt_switching", "true"},
	{"pointer_modifier", "super"},
	{"pointer_action1", "move"},
	{"pointer_action2", "resize_side"},
	{"pointer_action3", "resize_corner"},
	{"xwayland.enabled", "true"},
};

static struct shale_config_entry *find_entry(struct shale_server *server, const char *key) {
	struct shale_config_entry *e;
	wl_list_for_each(e, &server->config.entries, link) {
		if (strcmp(e->key, key) == 0) {
			return e;
		}
	}
	return NULL;
}

void shale_config_init(struct shale_server *server) {
	wl_list_init(&server->config.entries);
	shale_config_reset(server);
}

void shale_config_reset(struct shale_server *server) {
	struct shale_config_entry *e, *tmp;
	wl_list_for_each_safe(e, tmp, &server->config.entries, link) {
		wl_list_remove(&e->link);
		free(e);
	}
	for (size_t i = 0; i < sizeof(defaults) / sizeof(defaults[0]); i++) {
		shale_config_set(server, defaults[i].key, defaults[i].value);
	}
}

const char *shale_config_get(struct shale_server *server, const char *key) {
	struct shale_config_entry *e = find_entry(server, key);
	return e != NULL ? e->value : NULL;
}

bool shale_config_set(struct shale_server *server, const char *key, const char *value) {
	struct shale_config_entry *e = find_entry(server, key);
	if (e == NULL) {
		e = calloc(1, sizeof(*e));
		snprintf(e->key, sizeof(e->key), "%s", key);
		wl_list_insert(&server->config.entries, &e->link);
	}
	snprintf(e->value, sizeof(e->value), "%s", value);
	return true;
}

double shale_config_get_double(struct shale_server *server, const char *key, double fallback) {
	const char *v = shale_config_get(server, key);
	if (v == NULL || v[0] == '\0') {
		return fallback;
	}
	return atof(v);
}

int shale_config_get_int(struct shale_server *server, const char *key, int fallback) {
	const char *v = shale_config_get(server, key);
	if (v == NULL || v[0] == '\0') {
		return fallback;
	}
	return atoi(v);
}

bool shale_config_get_bool(struct shale_server *server, const char *key, bool fallback) {
	const char *v = shale_config_get(server, key);
	if (v == NULL || v[0] == '\0') {
		return fallback;
	}
	return strcmp(v, "true") == 0 || strcmp(v, "on") == 0 || strcmp(v, "1") == 0;
}

void shale_config_get_color(struct shale_server *server, const char *key, float out[4]) {
	const char *v = shale_config_get(server, key);
	out[3] = 1.0f;
	if (v == NULL || v[0] != '#' || strlen(v) < 7) {
		out[0] = out[1] = out[2] = 0.5f;
		return;
	}
	unsigned int r = 0, g = 0, b = 0;
	sscanf(v + 1, "%2x%2x%2x", &r, &g, &b);
	out[0] = r / 255.0f;
	out[1] = g / 255.0f;
	out[2] = b / 255.0f;
}
