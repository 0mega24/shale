// SPDX-License-Identifier: BSD-2-Clause
/* What the files of src/config/ share: the staged items of one load of init.lua, and the helpers.
 */
#ifndef SHALE_CONFIG_LUA_INTERNAL_H
#define SHALE_CONFIG_LUA_INTERNAL_H

#include <lauxlib.h>
#include <lua.h>
#include <limits.h>
#include <stddef.h>
#include <time.h>

#include "events/records.h"
#include "shale.h"

#define SHALE_STR_COPY(dst, src) snprintf((dst), sizeof(dst), "%s", (src))
#define STAGE_STR(L, dst, src, what) shale_lua_stage_str((L), (what), (dst), sizeof(dst), (src))

struct lua_pending_bind {
	struct wl_list link;
	int module;
	char combo[256];
	char argv[SHALE_MAX_BIND_ARGS][256];
	int argc;
	struct shale_bind_options options;
	int function; /* in the registry of the state, or 0 for a command */
};

struct lua_pending_hook {
	struct wl_list link;
	int module;
	int kind;     /* enum shale_record_kind */
	int function; /* in the registry of the state */
	int strikes;  /* how often in a row it was too slow */
	char where[160];
};

struct lua_pending_command {
	struct wl_list link;
	int module;
	int function; /* in the registry of the state */
	char name[64];
};

struct lua_pending_layout {
	struct wl_list link;
	int module;
	int function; /* in the registry of the state */
	int strikes;  /* how often in a row it was too slow */
	bool reported;
	char name[SHALE_NAME_SIZE];
};

struct shale_lua_pending;

struct lua_pending_timer {
	struct wl_list link;
	int module;
	struct shale_lua_pending *config;
	struct wl_event_source *source; /* NULL while the config loads */
	int function;			/* in the registry of the state */
	int ms;
	int number; /* its name for the function that stops it */
};

struct lua_pending_rule {
	struct wl_list link;
	int module;
	char pattern[256];
	char options[512];
	bool skipped; /* holds the place of a skipped rule: the first match wins */
	char where[160];
};

enum lua_pending_config_scope {
	PENDING_CONFIG_GLOBAL,
	PENDING_CONFIG_MONITOR_OR_SUBSPACE,
	PENDING_CONFIG_DEVICE, /* scope_name is "device:" and the name or type */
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

enum lua_monitor_field {
	MONITOR_POS,
	MONITOR_MODE,
	MONITOR_SCALE,
	MONITOR_TRANSFORM,
	MONITOR_VRR,
	MONITOR_ENABLED,
	MONITOR_NAME, /* the last one, and no setting of the output */
	MONITOR_FIELD_COUNT,
};

/* One field of monitor(identity, opts), in config or in name. */
struct lua_pending_monitor {
	struct wl_list link;
	int module;
	char identity[SHALE_MONITOR_IDENTITY_SIZE];
	enum lua_monitor_field field;
	struct shale_output_config config;
	char name[SHALE_NAME_SIZE];
};

struct lua_pending_autostart {
	struct wl_list link;
	int module;
	char cmd[512];
};

/* One list of workspace(name, list, ...). */
struct lua_pending_subspace {
	struct wl_list link;
	int module;
	struct shale_subspace_line line;
	char where[160]; /* "file:line:" of the call */
};

#define SHALE_WORKSPACE_SUBSPACES_MAX 16

/* idle(list): the last one wins. */
struct lua_pending_idle {
	struct wl_list link;
	int module;
	struct shale_idle_entry entries[SHALE_MAX_IDLE_ENTRIES];
	int count;
	bool bad; /* a bad entry: the live list stays, if there is one */
};

/* The text of a module that loaded. A reload runs that of the live config when the module does not
 * load any more. */
struct lua_module {
	struct wl_list link;
	int module;
	char name[PATH_MAX];
	char path[PATH_MAX];
	size_t len;
	char text[];
};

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
	const struct shale_lua_pending *live; /* what the last load applied */
	lua_State *L;			      /* of init.lua; it lives as long as the items */
	bool loaded;			      /* applied: from now on only calls run in it */
	int module; /* the require() that runs now, 0 for init.lua; staged items carry it */
	int module_count;
	struct wl_list keeps;
	struct wl_list binds;
	struct wl_list hooks;
	struct wl_list commands;
	struct wl_list layouts;
	struct wl_list answers; /* of the layouts */
	struct wl_list timers;
	struct wl_list rules;
	struct wl_list configs;
	struct wl_list profiles;
	struct wl_list monitors;
	struct wl_list autostarts;
	struct wl_list subspaces;
	struct wl_list idles;
	struct wl_list modules;
	const struct lua_module *last_good; /* the next module load runs this text, not a file */
	int stand_ins;			    /* how often a require gave the stand-in */
	char init_path[PATH_MAX];
	bool builtin_binds;	      /* no bind() in the file: the binds are the built-in ones */
	int seen[SHALE_RECORD_KINDS]; /* the objects of the last turn, for the hooks of a kind */
	uint64_t seen_revision;
	lua_State *caller; /* that waits for its shale.run(), or NULL */
	int depth;	   /* of the commands that run */
	bool arranges;	   /* a layout runs: the model is in the middle of a change */
	int last_timer;	   /* the number of the newest one */
	int slow_timers;   /* how many in a row were too slow */
	bool startup;	   /* no live config to fall back on */
	bool keep_live;	   /* a module failed, and its old text too: reject the reload */
	bool raise; /* the config called the API through pcall and handles the error itself */
	bool fatal; /* time or memory: stop the load and apply nothing, or stop the call */
	bool check; /* shale --check-config: print each error, commit nothing */
};

/* The head of every staged item. shale_lua_stage_link and shale_lua_drop_items work on it. */
struct pending_item {
	struct wl_list link;
	int module;
};

#define ASSERT_ITEM(type)                                                                          \
	_Static_assert(offsetof(type, link) == offsetof(struct pending_item, link) &&              \
			   offsetof(type, module) == offsetof(struct pending_item, module),        \
		       "a staged item starts as struct pending_item")
ASSERT_ITEM(struct lua_pending_bind);
ASSERT_ITEM(struct lua_pending_hook);
ASSERT_ITEM(struct lua_pending_command);
ASSERT_ITEM(struct lua_pending_layout);
ASSERT_ITEM(struct lua_pending_timer);
ASSERT_ITEM(struct lua_pending_rule);
ASSERT_ITEM(struct lua_pending_config);
ASSERT_ITEM(struct lua_pending_profile);
ASSERT_ITEM(struct lua_pending_monitor);
ASSERT_ITEM(struct lua_pending_autostart);
ASSERT_ITEM(struct lua_pending_subspace);
ASSERT_ITEM(struct lua_pending_keep);
ASSERT_ITEM(struct lua_pending_idle);
ASSERT_ITEM(struct lua_module);

enum lua_load_result {
	LUA_LOAD_OK,
	LUA_LOAD_MISSING,
	LUA_LOAD_ERROR, /* init.lua stopped at an error; what it set before is staged */
	LUA_LOAD_FATAL, /* deadline or memory */
};

#define STAGE(pending, list, obj)                                                                  \
	((obj).module = (pending)->module, shale_lua_stage_link((list), &(obj), sizeof(obj)))

/* lua_load.c */
void shale_lua_stage_link(struct wl_list *list, const void *obj, size_t size);
void shale_lua_drop_items(struct wl_list *list, int module);
void shale_lua_drop_module(struct shale_lua_pending *pending, int module);
void shale_lua_keep_later(struct shale_lua_pending *pending, const char *scope, keep_fn fn,
			  const char *name);
enum lua_load_result shale_lua_load_and_run(struct shale_lua_pending *pending, const char *path);

/* lua_calls.c */
struct shale_lua_limit {
	clockid_t clock;
	int ms;
	const char *error;
};
struct shale_lua_running {
	struct shale_lua_limit limit;
	struct timespec end;
};
/* Processor time: a busy machine does not end a call that is not slow itself. */
#define SHALE_LUA_CALL_LIMIT                                                                       \
	((struct shale_lua_limit){CLOCK_THREAD_CPUTIME_ID, 100, "the function exceeded 100 ms"})
void shale_lua_start_limit(lua_State *L, struct shale_lua_limit limit);
/* A limit inside another one, which goes on after the second call. */
struct shale_lua_running shale_lua_push_limit(lua_State *L, struct shale_lua_limit limit);
void shale_lua_pop_limit(lua_State *L, const struct shale_lua_running *outer);
/* Before and after a lua_pcall of a call. The second reports an error, after what. */
void shale_lua_start_call(struct shale_lua_pending *config);
bool shale_lua_end_call(struct shale_lua_pending *config, int status, const char *what);
#define SHALE_LUA_STRIKES 3 /* too slow so often in a row: off until the next load */
/* Calls the function on the top of the stack. False after an error, which it reports after what. */
bool shale_lua_call_function(struct shale_lua_pending *config, const char *what);
/* An error in the load. */
struct shale_lua_pending *shale_lua_need_call(lua_State *L, const char *name);
void shale_lua_register_calls(lua_State *L);
int shale_lua_call_run(lua_State *L);
int shale_lua_call_spawn(lua_State *L);

/* lua_commands.c */
/* The first argument of the call: a word for shalec. */
const char *shale_lua_check_name(lua_State *L, const char *call);
int shale_lua_call_command(lua_State *L);

/* lua_layout.c */
int shale_lua_call_layout(lua_State *L);

/* lua_hooks.c */
int shale_lua_call_on(lua_State *L);
int shale_lua_call_get(lua_State *L);
/* As a table; a null is no key. */
void shale_lua_push_json(lua_State *L, const char *text, size_t length);
int shale_lua_call_query(lua_State *L);

/* lua_errors.c */
struct shale_lua_pending *shale_lua_pending_from_registry(lua_State *L);
void shale_lua_report_error(struct shale_lua_pending *pending, const char *message);
void shale_lua_push_where(lua_State *L);
bool shale_lua_called_by_pcall(lua_State *L);
bool shale_lua_is_reported(lua_State *L);
void shale_lua_report_caught(lua_State *L, struct shale_lua_pending *pending, const char *source);
bool shale_lua_settle(lua_State *L, int status, bool raise, const char *what);
bool shale_lua_item_call(lua_State *L, int nargs, const char *what);
void shale_lua_item_error(lua_State *L, const char *fmt, ...);

/* lua_values.c */
void shale_lua_stage_str(lua_State *L, const char *what, char *dst, size_t size, const char *src);
void shale_lua_push_stand_in(lua_State *L);
bool shale_lua_is_stand_in(lua_State *L, int idx);
void shale_lua_create_stand_in(lua_State *L);
bool shale_lua_is_list(lua_State *L, int idx);
const char *shale_lua_value_to_string(lua_State *L, int idx);
double shale_lua_check_number(lua_State *L, int idx, const char *what, double min, double max);
int shale_lua_name_index(const char *const *names, size_t count, const char *name);
const char *shale_lua_key_name(lua_State *L, int idx);
bool shale_lua_field_string(lua_State *L, int table_idx, const char *field, char *out,
			    size_t outlen);

/* lua_api.c */
void shale_lua_keep_idle(struct shale_lua_pending *pending, const struct lua_pending_keep *keep);
void shale_lua_register_api(lua_State *L);

/* lua_bind.c */
void shale_lua_keep_bind(struct shale_lua_pending *pending, const struct lua_pending_keep *keep);
int shale_lua_call_bind(lua_State *L);
int shale_lua_call_gesture(lua_State *L);
void shale_lua_skip_rule(struct shale_lua_pending *pending, const char *pattern);
void shale_lua_keep_rules(struct shale_lua_pending *pending);
const struct lua_pending_bind *shale_lua_find_bind(const struct shale_lua_pending *set,
						   const char *combo);
int shale_lua_call_rule(lua_State *L);

/* lua_monitor.c */
extern const char *const shale_lua_monitor_fields[MONITOR_FIELD_COUNT];

const struct lua_pending_monitor *shale_lua_find_monitor(const struct shale_lua_pending *set,
							 const char *identity,
							 enum lua_monitor_field field);
/* A config_for scope that matches a monitor() name in the same file means that monitor, also
 * before it connects: this gives its identity. */
const char *shale_lua_config_scope(const struct shale_lua_pending *set,
				   const struct lua_pending_config *c);
/* The name and the config_for() lines of the output, which can have no monitor now. */
void shale_lua_take_monitor_lines(const struct shale_lua_pending *set, struct shale_output *output);
void shale_lua_keep_monitor_field(struct shale_lua_pending *pending,
				  const struct lua_pending_keep *keep);
void shale_lua_keep_monitor(struct shale_lua_pending *pending, const struct lua_pending_keep *keep);
int shale_lua_call_monitor(lua_State *L);
void shale_lua_keep_workspace(struct shale_lua_pending *pending,
			      const struct lua_pending_keep *keep);
int shale_lua_call_workspace(lua_State *L);
int shale_lua_call_each(lua_State *L);
/* Not an error: it can be a connector, or a monitor that comes later. */
void shale_lua_warn_unknown_monitors(const struct shale_lua_pending *pending);
/* A layout.default that is no layout is an error, and its line does not count. */
void shale_lua_check_layouts(struct shale_lua_pending *pending);
/* The same for the name of an animation, also in a rule. */
void shale_lua_check_animations(struct shale_lua_pending *pending);
int shale_lua_call_monitors(lua_State *L);

/* lua_timers.c */
int shale_lua_call_after(lua_State *L);
void shale_lua_start_timers(struct shale_lua_pending *config);
void shale_lua_stop_timers(struct shale_lua_pending *config);

/* lua_modules.c */
void shale_lua_report_looped(lua_State *L, struct shale_lua_pending *pending);
int shale_lua_call_plugin(lua_State *L);
void shale_lua_register_modules(lua_State *L);

/* lua_apply.c */
void shale_lua_keep_config(struct shale_lua_pending *pending, const struct lua_pending_keep *keep);
void shale_lua_keep_input(struct shale_lua_pending *pending, const struct lua_pending_keep *keep);
void shale_lua_resolve_pending(struct shale_lua_pending *pending);
void shale_lua_apply_pending(struct shale_lua_pending *pending);

#endif
