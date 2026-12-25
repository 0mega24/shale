// SPDX-License-Identifier: BSD-2-Clause
#ifndef SHALE_CONFIG_CONFIG_H
#define SHALE_CONFIG_CONFIG_H

#include "core/model.h"
#include "render/render.h"

struct shale_binding;
struct shale_output;
struct shale_output_config;

/* Small value types that stand in for adjacent same-typed parameters. */
struct shale_config_kv {
	const char *key;
	const char *value;
};

#define SHALE_MONITOR_IDENTITY_SIZE 256 /* "make:model:serial" and the end */

struct shale_config_entry {
	char key[256]; /* "device:", the identity of a keyboard, ":" and 40 bytes */
	char value[256];
	bool from_lua;
	struct wl_list link;
	uint32_t hash;
	struct shale_config_entry *hash_next;
};

#define SHALE_CONFIG_BUCKETS 512

struct shale_config {
	struct wl_list entries; /* shale_config_entry.link */

	/* Hashed index over entries: effects code reads config on every
	 * client commit, so lookups must not scan the list. */
	struct shale_config_entry *buckets[SHALE_CONFIG_BUCKETS];

	/* Scoped keys ("workspace:", "monitor:") present, so scoped
	 * reads can skip building and probing keys that cannot exist. */
	unsigned scoped_subspace, scoped_monitor;

	/* Set while a Lua reload applies its configs: the reload reconfigures input once at the
	 * end, so the order of keyboard keys cannot matter. */
	bool defer_input;
};

#define SHALE_MAX_CONFIG_ERRORS 32

/* What the last init.lua load reported, and what failed since, in order. text holds the first
 * SHALE_MAX_CONFIG_ERRORS, count is all of them. */
struct shale_config_errors {
	char text[SHALE_MAX_CONFIG_ERRORS][512];
	int count;
};

/* Reads one config value for a check that runs before the value is stored. */
typedef const char *(*shale_setting_get)(void *ctx, const char *key);

/* "workspace:NAME:KEY" with the longest name and key. The store takes keys up to 255 bytes. */
#define SHALE_SCOPED_KEY_SIZE (SHALE_MONITOR_IDENTITY_SIZE + 138)

/* What the settings of a device can be for, the first one that has the setting counts. Each but
 * the name can be NULL. */
struct shale_config_device {
	const char *identity;
	const char *name;
	const char *board; /* the name without the word that the kernel adds for a part of it */
	const char *type;
};

/* These make one keymap. A keyboard can have its own. */
#define SHALE_KEYMAP_KEYS 5
extern const char *const shale_keymap_keys[SHALE_KEYMAP_KEYS];
bool shale_config_is_keymap_key(const char *key);

/* config.c */
void shale_config_init(struct shale_server *server);
void shale_config_finish(struct shale_server *server);
const char *shale_config_get(const struct shale_server *server, const char *key);
bool shale_config_set(struct shale_server *server, const char *key, const char *value);
bool shale_config_set_lua(struct shale_server *server, const char *key, const char *value);
/* Reapplies what a config write touches. A NULL key means that any key may have changed. */
void shale_config_applied(struct shale_server *server, const char *key);
/* Every Lua-owned key that is not in keep takes its built-in default again, or goes when it has
 * none. Returns true if there was one. */
bool shale_config_clear_lua_owned(struct shale_server *server, char (*keep)[SHALE_SCOPED_KEY_SIZE],
				  size_t count);
/* The key of a setting for one input device. match is its identity, its name, or "type:" and its
 * type. */
void shale_config_device_key(char out[SHALE_SCOPED_KEY_SIZE], const char *match, const char *key);
/* The value for the identity, the name or the type, else the global one. */
const char *shale_config_get_for_device(struct shale_server *server,
					struct shale_config_device device, const char *key);
const char *shale_config_get_for_monitor(const struct shale_server *server, shale_id m,
					 const char *key);
/* The setting of its workspace, else of its monitor, else the global one. */
const char *shale_config_get_for_subspace(struct shale_server *server, shale_id d, const char *key);
/* from_lua marks the entry as owned by the Lua config, so a reload clears it. */
bool shale_config_set_for_monitor(struct shale_server *server, shale_id m,
				  struct shale_config_kv kv, bool from_lua);
/* For all subspaces of the workspace. */
bool shale_config_set_for_subspace(struct shale_server *server, shale_id d,
				   struct shale_config_kv kv, bool from_lua);
double shale_config_get_double(struct shale_server *server, const char *key, double fallback);
int shale_config_get_int(struct shale_server *server, const char *key, int fallback);
bool shale_config_get_bool(struct shale_server *server, const char *key, bool fallback);
void shale_config_get_color(struct shale_server *server, const char *key, float out[4]);
double shale_config_get_double_for_subspace(struct shale_server *server, shale_id d,
					    const char *key, double fallback);
int shale_config_get_int_for_subspace(struct shale_server *server, shale_id d, const char *key,
				      int fallback);
/* The words true, on, 1, false, off and 0. Another word is false and leaves *value as it is. */
bool shale_config_parse_bool(const char *text, bool *value);
/* The border_width setting, never negative. NULL: the global one. */
int shale_subspace_border_width(struct shale_server *server, shale_id d);
bool shale_config_get_bool_for_subspace(struct shale_server *server, shale_id d, const char *key,
					bool fallback);
void shale_config_get_color_for_subspace(struct shale_server *server, shale_id d, const char *key,
					 float out[4]);

/* config_schema.c */
/* The start of a key that is for one input device: "device:<name>:input.KEY", or
 * "device:type:<type>:input.KEY". */
#define SHALE_DEVICE_SCOPE "device:"
/* Checks key and value against the config schema. False with a message in err when the key is
 * unknown, the monitor or workspace before it cannot have it, or the value does not fit its type.
 * Every config write calls it. */
bool shale_config_check(struct shale_config_kv kv, char *err, size_t errlen);
bool shale_rule_option_check(struct shale_config_kv kv, char *err, size_t errlen);
/* Why `node --override` can not take this option, or NULL when it can. */
const char *shale_rule_option_instead(const char *key);
/* The built-in default of a global key, or NULL for a scoped or dynamic key. */
const char *shale_config_default(const char *key);
/* Sets each global key to its built-in default. */
void shale_config_set_defaults(struct shale_server *server);
/* Whether the value is the name of an animation. */
bool shale_config_is_animation(const char *key);
/* Whether the setting is a list of names, as one text: "desk; laptop". */
bool shale_config_is_list(const char *key);
/* Takes the next name off the list, without the spaces around it. False at the end. */
bool shale_config_list_next(const char **list, char *name, size_t size);
/* "#RRGGBB" or "#RRGGBBAA". Gray for a text that is no color. */
void shale_config_parse_color(const char *value, float out[4]);
/* "#RRGGBB,#RRGGBBAA,45deg": the colors as they are written, not multiplied by their alpha. */
bool shale_config_parse_paint(const char *text, struct fx_paint *paint);

/* lua_apply.c */
/* Runs autostart() of init.lua, once at the start: a reload runs what is new in it. */
void shale_autostart_run(struct shale_server *server);

/* lua_calls.c */
/* Calls the function of the bind. It can remove the bind and change anything that a command can. */
void shale_lua_run_bind(struct shale_server *server, const struct shale_binding *b);

/* lua_commands.c */
struct ipc_response shale_lua_run_command(struct shale_server *server, const char *name,
					  char *const *args, int arg_count);

/* lua_hooks.c */
/* Calls the functions of on() for what changed in the last turn. call = false: only takes note of
 * it. */
void shale_lua_run_hooks(struct shale_server *server, bool call);
void shale_lua_run_exit(struct shale_server *server); /* on("exit"), while the windows are there */
bool shale_lua_has_hook(struct shale_server *server, unsigned int kinds); /* shale_events_kind */

/* lua_layout.c */
bool shale_lua_has_layout(const struct shale_server *server, const char *name);
/* For the model; `config` is the one whose functions it calls. An answer that is no good is an
 * error of the config, once for each function. */
bool shale_lua_arrange(void *config, const struct shale_layout_question *question,
		       struct shale_box *boxes);

/* lua_errors.c. A line of the config or a bind that fails after the load: for the list of errors
 * that a shell shows. The same error is there once. */
void shale_config_report_error(struct shale_server *server, const char *fmt, ...)
    __attribute__((format(printf, 2, 3)));

/* lua_load.c */
void shale_lua_init(struct shale_server *server);
void shale_lua_finish(struct shale_server *server);
bool shale_lua_reload(struct shale_server *server);
/* shale --check-config: path is a config directory, a file, or NULL for the normal places. Prints
 * each error on stderr and returns the exit status. */
int shale_lua_check(const char *path);

/* lua_monitor.c */
/* The settings that monitor() has for the output. False when there are none. */
bool shale_lua_output_config(const struct shale_output *output, struct shale_output_config *config);
/* The name and the settings that the config has for the monitor of the output, new or back. */
void shale_lua_output_bound(struct shale_output *output);
/* Whether init.lua turns this setting on for all or for any monitor, also one that is not there. */
bool shale_lua_turns_on(const struct shale_server *server, const char *key);

#endif /* SHALE_CONFIG_CONFIG_H */
