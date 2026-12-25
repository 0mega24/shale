// SPDX-License-Identifier: BSD-2-Clause
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "shale.h"

static uint32_t key_hash(const char *key) {
	uint32_t h = 2166136261u; /* FNV-1a */
	for (const unsigned char *p = (const unsigned char *)key; *p; p++) {
		h ^= *p;
		h *= 16777619u;
	}
	return h;
}

static unsigned *scope_counter(struct shale_config *config, const char *key) {
	if (strncmp(key, "workspace:", 10) == 0) {
		return &config->scoped_subspace;
	}
	if (strncmp(key, "monitor:", 8) == 0) {
		return &config->scoped_monitor;
	}
	return NULL;
}

static struct shale_config_entry *find_entry(const struct shale_server *server, const char *key) {
	uint32_t h = key_hash(key);
	for (struct shale_config_entry *e = server->config.buckets[h % SHALE_CONFIG_BUCKETS];
	     e != NULL; e = e->hash_next) {
		if (e->hash == h && strcmp(e->key, key) == 0) {
			return e;
		}
	}
	return NULL;
}

static struct shale_config_entry *entry_create(struct shale_server *server, const char *key) {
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

static void entry_destroy(struct shale_server *server, struct shale_config_entry *e) {
	struct shale_config_entry **p = &server->config.buckets[e->hash % SHALE_CONFIG_BUCKETS];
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

static void scoped_key(char *out, size_t out_len, const char *scope, uint32_t id, const char *key) {
	snprintf(out, out_len, "%s:%u:%s", scope, id, key);
}

static void scoped_key_name(char *out, size_t out_len, const char *scope, const char *name,
			    const char *key) {
	snprintf(out, out_len, "%s:%s:%s", scope, name, key);
}

void shale_config_init(struct shale_server *server) {
	memset(&server->config, 0, sizeof(server->config));
	wl_list_init(&server->config.entries);
	server->config.defer_input = true; /* the devices read them all */
	shale_config_set_defaults(server);
	server->config.defer_input = false;
	shale_input_apply_keyboard(server);
}

void shale_config_finish(struct shale_server *server) {
	struct shale_config_entry *e, *tmp;
	wl_list_for_each_safe(e, tmp, &server->config.entries, link) {
		entry_destroy(server, e);
	}
}

/* The result borrows config storage; copy it before changes. */
const char *shale_config_get(const struct shale_server *server, const char *key) {
	struct shale_config_entry *e = find_entry(server, key);
	if (e == NULL) {
		return NULL;
	}
	return e->value;
}

/* Whether the keyboards take the new value of the key. */
static bool apply_keyboard(struct shale_server *server, const char *key) {
	const char *base = key;
	if (strncmp(key, SHALE_DEVICE_SCOPE, strlen(SHALE_DEVICE_SCOPE)) == 0) {
		base = strrchr(key, ':') + 1;
		char match[sizeof(((struct shale_config_entry *)NULL)->key)];
		snprintf(match, sizeof(match), "%.*s",
			 (int)(base - 1 - key - strlen(SHALE_DEVICE_SCOPE)),
			 key + strlen(SHALE_DEVICE_SCOPE));
		/* It can be for a keyboard that is not there. */
		if (shale_config_is_keymap_key(base) &&
		    !shale_input_keymap_compiles(server, match)) {
			return false;
		}
	}
	return strncmp(base, "keyboard.", 9) != 0 || shale_input_apply_keyboard(server);
}

static bool config_set(struct shale_server *server, const char *key, bool from_lua,
		       const char *value) {
	char err[128];
	if (!shale_config_check((struct shale_config_kv){key, value}, err, sizeof(err))) {
		return false;
	}
	struct shale_config_entry *e = find_entry(server, key);
	bool is_new = e == NULL;
	if (is_new) {
		e = entry_create(server, key);
	}
	char previous[sizeof(e->value)];
	snprintf(previous, sizeof(previous), "%s", e->value);
	bool previous_lua = e->from_lua;
	snprintf(e->value, sizeof(e->value), "%s", value);
	e->from_lua = from_lua;
	bool device_key = strncmp(key, "input.", 6) == 0 ||
			  strncmp(key, SHALE_DEVICE_SCOPE, strlen(SHALE_DEVICE_SCOPE)) == 0;
	if (!server->config.defer_input && !apply_keyboard(server, key)) {
		snprintf(e->value, sizeof(e->value), "%s", previous);
		e->from_lua = previous_lua;
		if (is_new) {
			entry_destroy(server, e);
		}
		return false;
	}
	if (device_key && !server->config.defer_input) {
		shale_input_configure_devices(server);
	}
	if (strcmp(key, "monitor.primary") == 0) {
		shale_events_changed(server, SHALE_EVENTS_MONITORS);
	}
	if (strncmp(key, "mirror.", 7) == 0) {
		shale_mirror_update_all(server);
	}
	return true;
}

bool shale_config_set(struct shale_server *server, const char *key, const char *value) {
	return config_set(server, key, false, value);
}

bool shale_config_set_lua(struct shale_server *server, const char *key, const char *value) {
	return config_set(server, key, true, value);
}

void shale_config_applied(struct shale_server *server, const char *key) {
	/* A set key reconciles by itself; only a reload can drop one. */
	if (key == NULL) {
		shale_mirror_update_all(server);
	}
	if (key == NULL || strncmp(key, "blur.", 5) == 0) {
		shale_fx_blur_configure(server);
	}
	if (key == NULL || strncmp(key, "cursor.", 7) == 0) {
		shale_seat_cursor_configure(server);
	}
	if (key == NULL || strncmp(key, "underscan.", 10) == 0) {
		shale_layer_configure_all(server);
	}
	if (key == NULL || strcmp(key, "tilt") == 0) {
		struct shale_output *output;
		wl_list_for_each(output, &server->outputs, link) {
			shale_tilt_configure(output);
		}
	}
	if (key == NULL || strcmp(key, "hdr") == 0 || strcmp(key, "sdr_brightness") == 0) {
		struct shale_output *output;
		wl_list_for_each(output, &server->outputs, link) {
			shale_hdr_configure(output);
		}
	}
	if (key != NULL && strcmp(key, "monitor.primary") == 0) {
		shale_placement_update(server);	 /* a reload does it itself */
		shale_mirror_update_all(server); /* one can show the primary monitor */
	}
	if (key == NULL || strncmp(key, "zoom.", 5) == 0) {
		shale_zoom_configure(server);
	}
	shale_placement_relayout(server);
	shale_effects_apply_all(server);
}

bool shale_config_clear_lua_owned(struct shale_server *server, char (*keep)[SHALE_SCOPED_KEY_SIZE],
				  size_t count) {
	bool cleared = false;
	struct shale_config_entry *e, *tmp;
	wl_list_for_each_safe(e, tmp, &server->config.entries, link) {
		size_t i = 0;
		while (i < count && strcmp(keep[i], e->key) != 0) {
			i++;
		}
		if (!e->from_lua || i < count) {
			continue;
		}
		cleared = true;
		/* A key init.lua no longer sets returns to its built-in default. */
		const char *value = shale_config_default(e->key);
		if (value != NULL) {
			snprintf(e->value, sizeof(e->value), "%s", value);
			e->from_lua = false;
		} else {
			entry_destroy(server, e);
		}
	}
	return cleared;
}

void shale_config_device_key(char out[SHALE_SCOPED_KEY_SIZE], const char *match, const char *key) {
	snprintf(out, SHALE_SCOPED_KEY_SIZE, SHALE_DEVICE_SCOPE "%s:%s", match, key);
}

const char *shale_config_get_for_device(struct shale_server *server,
					struct shale_config_device device, const char *key) {
	char scoped[SHALE_SCOPED_KEY_SIZE];
	const char *const matches[] = {device.identity, device.name, device.board};
	const char *value = NULL;
	for (size_t i = 0; i < sizeof(matches) / sizeof(matches[0]) && value == NULL; i++) {
		if (matches[i] != NULL) {
			shale_config_device_key(scoped, matches[i], key);
			value = shale_config_get(server, scoped);
		}
	}
	if (value == NULL && device.type != NULL) {
		snprintf(scoped, sizeof(scoped), SHALE_DEVICE_SCOPE "type:%s:%s", device.type, key);
		value = shale_config_get(server, scoped);
	}
	if (value == NULL) {
		value = shale_config_get(server, key);
	}
	return value;
}

const char *shale_config_get_for_monitor(const struct shale_server *server, shale_id m,
					 const char *key) {
	if (m != 0) {
		char scoped[256];
		const char *v = NULL;
		if (server->config.scoped_monitor > 0) {
			scoped_key(scoped, sizeof(scoped), "monitor", m, key);
			v = shale_config_get(server, scoped);
		}
		if (v != NULL) {
			return v;
		}
	}
	return shale_config_get(server, key);
}

const char *shale_config_get_for_subspace(struct shale_server *server, shale_id d,
					  const char *key) {
	if (d != 0) {
		char scoped[256];
		const char *v = NULL;
		if (server->config.scoped_subspace > 0) {
			scoped_key_name(scoped, sizeof(scoped), "workspace",
					shale_subspace_name(server, d), key);
			v = shale_config_get(server, scoped);
		}
		if (v != NULL) {
			return v;
		}
		return shale_config_get_for_monitor(server, shale_subspace_monitor(server, d), key);
	}
	return shale_config_get(server, key);
}

bool shale_config_set_for_monitor(struct shale_server *server, shale_id m,
				  struct shale_config_kv kv, bool from_lua) {
	if (m == 0) {
		return false;
	}
	char scoped[256];
	scoped_key(scoped, sizeof(scoped), "monitor", m, kv.key);
	return config_set(server, scoped, from_lua, kv.value);
}

bool shale_config_set_for_subspace(struct shale_server *server, shale_id d,
				   struct shale_config_kv kv, bool from_lua) {
	if (d == 0) {
		return false;
	}
	char scoped[256];
	scoped_key_name(scoped, sizeof(scoped), "workspace", shale_subspace_name(server, d),
			kv.key);
	return config_set(server, scoped, from_lua, kv.value);
}

bool shale_config_parse_bool(const char *text, bool *value) {
	static const struct {
		const char *word;
		bool value;
	} words[] = {{"true", true},   {"on", true},   {"1", true},
		     {"false", false}, {"off", false}, {"0", false}};
	for (size_t i = 0; i < sizeof(words) / sizeof(words[0]); i++) {
		if (strcmp(text, words[i].word) == 0) {
			*value = words[i].value;
			return true;
		}
	}
	return false;
}

double shale_config_get_double(struct shale_server *server, const char *key, double fallback) {
	return shale_config_get_double_for_subspace(server, 0, key, fallback);
}

int shale_config_get_int(struct shale_server *server, const char *key, int fallback) {
	return shale_config_get_int_for_subspace(server, 0, key, fallback);
}

bool shale_config_get_bool(struct shale_server *server, const char *key, bool fallback) {
	return shale_config_get_bool_for_subspace(server, 0, key, fallback);
}

void shale_config_get_color(struct shale_server *server, const char *key, float out[4]) {
	shale_config_parse_color(shale_config_get(server, key), out);
}

double shale_config_get_double_for_subspace(struct shale_server *server, shale_id d,
					    const char *key, double fallback) {
	const char *v = shale_config_get_for_subspace(server, d, key);
	if (v == NULL || v[0] == '\0') {
		return fallback;
	}
	return atof(v);
}

int shale_config_get_int_for_subspace(struct shale_server *server, shale_id d, const char *key,
				      int fallback) {
	const char *v = shale_config_get_for_subspace(server, d, key);
	if (v == NULL || v[0] == '\0') {
		return fallback;
	}
	return atoi(v);
}

bool shale_config_get_bool_for_subspace(struct shale_server *server, shale_id d, const char *key,
					bool fallback) {
	const char *v = shale_config_get_for_subspace(server, d, key);
	if (v == NULL || v[0] == '\0') {
		return fallback;
	}
	bool value = false;
	shale_config_parse_bool(v, &value);
	return value;
}

int shale_subspace_border_width(struct shale_server *server, shale_id d) {
	int width = shale_config_get_int_for_subspace(server, d, "border_width", BORDER_WIDTH);
	return width > 0 ? width : 0;
}

void shale_config_get_color_for_subspace(struct shale_server *server, shale_id d, const char *key,
					 float out[4]) {
	shale_config_parse_color(shale_config_get_for_subspace(server, d, key), out);
}
