// SPDX-License-Identifier: BSD-2-Clause
#ifndef SHALE_IPC_H
#define SHALE_IPC_H

#include "shale.h"

enum ipc_status {
	IPC_OK = 0,
	IPC_PARSE_ERROR = 1,
	IPC_EXEC_ERROR = 2,
};

struct ipc_response {
	enum ipc_status status;
	char *payload; /* malloc'd, NULL if none; caller frees */
};

enum ipc_subject {
	SUBJ_NODE,
	SUBJ_DESKTOP,
	SUBJ_MONITOR,
	SUBJ_GROUP,
	SUBJ_QUERY,
	SUBJ_RULE,
	SUBJ_CONFIG,
	SUBJ_WM,
	SUBJ_OVERVIEW,
	SUBJ_SCRATCHPAD,
	SUBJ_LUA,
	SUBJ_SUBSCRIBE,
};

enum ipc_sel_ref {
	SEL_FOCUSED,
	SEL_LAST,
	SEL_NEWEST,
	SEL_BIGGEST,
	SEL_NEXT,
	SEL_PREV,
	SEL_DIR,
	SEL_NAME,
};

enum ipc_sel_filter {
	FILT_FLOATING,
	FILT_TILED,
	FILT_HIDDEN,
	FILT_URGENT,
	FILT_LEAF,
	FILT_WINDOW,
	FILT_STICKY,
	FILT_LOCKED,
	FILT_MARKED,
};

#define IPC_MAX_FILTERS 8

struct ipc_filter {
	enum ipc_sel_filter filt;
	bool negate;
};

struct ipc_selector {
	bool present; /* token given at all vs. implicit default */
	enum ipc_sel_ref ref;
	enum shale_dir dir;			/* for SEL_DIR */
	char name[SHALE_MONITOR_IDENTITY_SIZE]; /* for SEL_NAME */
	bool local;
	struct ipc_filter filters[IPC_MAX_FILTERS];
	int filter_count;
};

enum ipc_node_action_kind {
	NACT_FOCUS,
	NACT_ACTIVATE,
	NACT_TO_DESKTOP,
	NACT_TO_MONITOR,
	NACT_TO_NODE,
	NACT_SWAP,
	NACT_FLAG,
	NACT_LAYER,
	NACT_STATE,
	NACT_PRESEL_DIR,
	NACT_PRESEL_RATIO,
	NACT_RATIO,
	NACT_MOVE,
	NACT_MOVE_DIR,
	NACT_DROP,
	NACT_CHORD,
	NACT_RESIZE,
	NACT_FLIP,
	NACT_EQUALIZE,
	NACT_BALANCE,
	NACT_CIRCULATE,
	NACT_CLOSE,
	NACT_KILL,
	NACT_INSERT_RECEPTACLE,
	NACT_SPLIT,
};

struct ipc_node_action {
	enum ipc_node_action_kind kind;
	struct ipc_selector sel;
	char str[32];
	int ivalue; /* tri-state, direction, transform, or cancel value */
	double d1, d2;
};

#define IPC_MAX_ACTIONS 16

struct ipc_node_command {
	struct ipc_selector target;
	struct ipc_node_action actions[IPC_MAX_ACTIONS];
	int action_count;
};

enum ipc_desktop_action_kind {
	DACT_FOCUS,
	DACT_ACTIVATE,
	DACT_TO_MONITOR,
	DACT_SWAP,
	DACT_LAYOUT,
	DACT_RENAME,
	DACT_REMOVE,
	DACT_RESET,
	DACT_ADD_VOID,
};

struct ipc_desktop_action {
	enum ipc_desktop_action_kind kind;
	struct ipc_selector sel;
	char str[64];
};

struct ipc_desktop_command {
	struct ipc_selector target;
	struct ipc_desktop_action actions[8];
	int action_count;
};

enum ipc_monitor_action_kind {
	MACT_FOCUS,
	MACT_RESET_DESKTOPS,
	MACT_ADD_DESKTOPS,
	MACT_REORDER_DESKTOPS,
	MACT_SWAP,
	MACT_RENAME,
	MACT_MODE,
	MACT_SCALE,
	MACT_POS,
	MACT_TRANSFORM,
	MACT_VRR,
	MACT_ENABLED,
	MACT_PRIMARY,
	MACT_MIRROR,
};

#define IPC_MAX_NAMES 32

struct ipc_monitor_action {
	enum ipc_monitor_action_kind kind;
	struct ipc_selector sel;
	char names[IPC_MAX_NAMES][64];
	int name_count;
	char str[64];
	double scale;
	int x, y;
	int transform;
	int vrr;
	bool enabled;
};

struct ipc_monitor_command {
	struct ipc_selector target;
	struct ipc_monitor_action actions[8];
	int action_count;
};

enum ipc_group_action_kind {
	GACT_DEFINE_ROLE,
	GACT_ROLE_POLICY,
	GACT_DEFINE_GROUP,
	GACT_ACTIVATE,
	GACT_RECLAIM,
};

struct ipc_group_action {
	enum ipc_group_action_kind kind;
	struct ipc_selector sel;
	char role_name[64];
	char identity_or_policy[SHALE_MONITOR_IDENTITY_SIZE];
	char fallback_role[64];
	char group_name[64];
	char member_roles[IPC_MAX_NAMES][64];
	char member_desktops[IPC_MAX_NAMES][64];
	int member_count;
};

struct ipc_group_command {
	struct ipc_group_action actions[8];
	int action_count;
};

struct ipc_query_command {
	bool nodes, desktops, monitors, tree, history, stack, windows, effects, perf, blur;
	bool roles, groups, devices;
	bool json;
	bool has_m_sel, has_d_sel, has_n_sel;
	struct ipc_selector m_sel, d_sel, n_sel;
};

enum ipc_rule_verb {
	RULE_ADD,
	RULE_REMOVE,
	RULE_LIST,
};

struct ipc_rule_command {
	enum ipc_rule_verb verb;
	char pattern[256];
	char options_raw[512];
	char remove_arg[16]; /* index or "all" */
};

struct ipc_config_command {
	char key[128];
	bool has_value;
	char value[256];
	bool has_scope;
	bool scope_is_monitor;
	struct ipc_selector scope;
	bool scope_is_role;
	char scope_role_name[64];
	char device[128]; /* the name or the type of an input device, or empty */
};

enum ipc_wm_verb {
	WM_DUMP_STATE,
	WM_RESTART,
	WM_RESTART_HARD,
	WM_QUIT,
	WM_GET_STATUS,
	WM_BIND,
	WM_UNBIND,
	WM_BINDS,
};

struct ipc_wm_command {
	enum ipc_wm_verb verb;
	char arg[256];	 /* unbind combo */
	char combo[256]; /* bind's COMBO */
	char command_argv[SHALE_MAX_BIND_ARGS][256];
	int command_argc;
	int repeat_delay_ms;	/* -1 when --repeat-delay is absent */
	int repeat_interval_ms; /* -1 when --repeat-interval is absent */
};

enum ipc_overview_verb {
	OVERVIEW_OPEN,
	OVERVIEW_CLOSE,
	OVERVIEW_TOGGLE,
	OVERVIEW_SELECT,
	OVERVIEW_SEARCH,
};

struct ipc_overview_command {
	enum ipc_overview_verb verb;
	char mode[16];
	char filter[32];
	char layout[16];
	char action[512];
	bool reverse;
	struct ipc_selector target; /* of SELECT */
	char search[256];
};

enum ipc_scratchpad_verb {
	SCRATCH_TOGGLE,
	SCRATCH_HIDE,
	SCRATCH_HIDE_FOCUSED,
	SCRATCH_CLOSE,
	SCRATCH_CYCLE,
	SCRATCH_LIST_PROFILES,
	SCRATCH_PROMOTE,
	SCRATCH_DEMOTE,
	SCRATCH_MOVE,
};

struct ipc_scratchpad_command {
	enum ipc_scratchpad_verb verb;
	bool has_profile;
	char profile[64];
	bool last;
};

struct ipc_lua_command {
	const char *name; /* this and args are in the argv of ipc_parse(), not copied */
	char *const *args;
	int arg_count;
};

#define IPC_MAX_EVENT_TYPES 32

struct ipc_subscribe_command {
	char event_types[IPC_MAX_EVENT_TYPES][32];
	int event_type_count; /* 0 = all */
	bool json;
};

struct ipc_command {
	enum ipc_subject subject;
	bool window_ids; /* a number names a window by its lasting id, not a node */
	union {
		struct ipc_node_command node;
		struct ipc_desktop_command desktop;
		struct ipc_monitor_command monitor;
		struct ipc_group_command group;
		struct ipc_query_command query;
		struct ipc_rule_command rule;
		struct ipc_config_command config;
		struct ipc_wm_command wm;
		struct ipc_overview_command overview;
		struct ipc_scratchpad_command scratchpad;
		struct ipc_lua_command lua;
		struct ipc_subscribe_command subscribe;
	} u;
};

bool ipc_parse(int argc, char **argv, struct ipc_command *out, char *errbuf, size_t errbuf_len);

/* Reads a whole text as an id; false for anything else and for more than 32 bits. */
bool ipc_parse_id(const char *text, int base, uint32_t *id);
struct shale_node *ipc_selector_resolve_node(struct shale_server *server,
					     const struct ipc_selector *sel);
struct shale_desktop *ipc_selector_resolve_desktop_ptr(struct shale_server *server,
						       const struct ipc_selector *sel);
struct shale_monitor *ipc_selector_resolve_monitor_ptr(struct shale_server *server,
						       const struct ipc_selector *sel);

struct ipc_response ipc_exec(struct shale_server *server, const struct ipc_command *cmd,
			     struct shale_ipc_connection *conn);

/* lua_commands.c */
struct ipc_response shale_lua_run_command(struct shale_server *server,
					  const struct ipc_lua_command *words);

/* An enum value and its IPC word. Each table ends with a NULL name. */
struct ipc_name {
	int value;
	const char *name;
};

extern const struct ipc_name ipc_node_states[];
extern const struct ipc_name ipc_layers[];
extern const struct ipc_name ipc_node_flags[];
extern const struct ipc_name ipc_dirs[];
extern const struct ipc_name ipc_layouts[];
extern const struct ipc_name ipc_vrr_settings[];
extern const struct ipc_name ipc_role_policies[];
extern const struct ipc_name ipc_filters[];
extern const struct ipc_name ipc_event_types[];

const char *ipc_name_of(const struct ipc_name *table, int value, const char *fallback);
bool ipc_value_of(const struct ipc_name *table, const char *name, int *value);

char *ipc_json_tree(struct shale_server *server, struct shale_node *root);
char *ipc_json_history(struct shale_server *server);
char *ipc_json_stack(struct shale_server *server);
char *ipc_json_windows(struct shale_server *server, struct shale_monitor *scope_m,
		       struct shale_desktop *scope_d, struct shale_node *scope_node);
char *ipc_json_monitors(struct shale_server *server, struct shale_monitor *scope_m,
			struct shale_desktop *scope_d);
char *ipc_json_roles(struct shale_server *server);
char *ipc_json_groups(struct shale_server *server);
char *ipc_json_devices(struct shale_server *server);
char *ipc_json_blur(struct shale_server *server);

char *shale_wm_dump_state(struct shale_server *server);
char *ipc_json_event(const struct shale_event *event);

#endif /* SHALE_IPC_H */
