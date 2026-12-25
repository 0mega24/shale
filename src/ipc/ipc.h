// SPDX-License-Identifier: BSD-2-Clause
#ifndef SHALE_IPC_H
#define SHALE_IPC_H

#include "shale.h"

enum ipc_subject {
	SUBJ_NODE,
	SUBJ_SUBSPACE,
	SUBJ_MONITOR,
	SUBJ_WORKSPACE,
	SUBJ_QUERY,
	SUBJ_RULE,
	SUBJ_CONFIG,
	SUBJ_WM,
	SUBJ_OVERVIEW,
	SUBJ_SCRATCHPAD,
	SUBJ_LUA,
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
	FILT_MINIMIZED,
	FILT_URGENT,
	FILT_CELL,
	FILT_WINDOW,
	FILT_STICKY,
	FILT_PROTECTED,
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
	enum shale_direction dir;		/* for SEL_DIR */
	char name[SHALE_MONITOR_IDENTITY_SIZE]; /* for SEL_NAME */
	bool local;
	struct ipc_filter filters[IPC_MAX_FILTERS];
	int filter_count;
	int parents; /* so many steps up from what the rest finds */
};

enum ipc_node_action_kind {
	NACT_FOCUS,
	NACT_TO_WORKSPACE,
	NACT_TO_MONITOR,
	NACT_TO_NODE,
	NACT_TAB,
	NACT_TAB_SHOW,	/* ivalue: the next one, else the one before */
	NACT_TAB_ORDER, /* ivalue: the place, or with d1 != 0 so many steps */
	NACT_UNTAB,
	NACT_SWAP,
	NACT_FLAG,
	NACT_LEVEL,
	NACT_STATE,
	NACT_PRESEL_DIR,
	NACT_PRESEL_RATIO,
	NACT_RATIO,
	NACT_WIDTH, /* ivalue: the next step, else the one before */
	NACT_MOVE,
	NACT_MOVE_DIR,
	NACT_PLACE, /* str: as shale_place_parse */
	NACT_DROP,
	NACT_PICK_PLACE,
	NACT_RESIZE,
	NACT_FLIP,
	NACT_EQUALIZE,
	NACT_BALANCE,
	NACT_CIRCULATE,
	NACT_CLOSE,
	NACT_KILL,
	NACT_INSERT_SLOT,
	NACT_SPLIT,
	NACT_OVERRIDE,	     /* option: KEY=VALUE */
	NACT_CLEAR_OVERRIDE, /* option: KEY, or empty for all */
};

/* What one flag asks for. */
struct ipc_action {
	int kind; /* an ipc_*_action_kind */
	struct ipc_selector sel;
	char str[64];
	char option[160];
	int ivalue;    /* the value of a word, or yes and no */
	double d1, d2; /* numbers; X and Y */
};

#define IPC_MAX_ACTIONS 16
#define IPC_MAX_MONITOR_ACTIONS 8 /* also of a subspace and a workspace */

/* Of a node, a subspace, a monitor or a workspace. */
struct ipc_action_command {
	struct ipc_selector target;
	struct ipc_action actions[IPC_MAX_ACTIONS];
	int action_count;
};

enum ipc_subspace_action_kind {
	SACT_FOCUS,
	SACT_SWAP,
	SACT_LAYOUT,
	SACT_ADD_SPACER,
	SACT_MOVE_VIEW,
};

enum ipc_workspace_action_kind {
	WACT_SHOW,  /* on its monitors; the focus stays */
	WACT_FOCUS, /* as subspace -f */
	WACT_CLOSE, /* its windows, or those of the focused one without a name */
	WACT_MINIMIZE,
};

enum ipc_monitor_action_kind {
	MACT_FOCUS,
	MACT_RENAME,
	MACT_MODE,
	MACT_SCALE,
	MACT_POS,
	MACT_TRANSFORM,
	MACT_VRR,
	MACT_ENABLED,
	MACT_AWAKE,
	MACT_PRIMARY,
	MACT_MIRROR,
	MACT_ZOOM, /* to d1, or without one by ivalue steps */
};

/* What node -t takes: a state of core, or one of these. */
enum { IPC_FULLSCREEN = SHALE_WINDOW_SCRATCHPAD + 1, IPC_MAXIMIZED };

struct ipc_query_command {
	bool tree, effects, perf, blur, devices, layer_surfaces;
	bool has_m_sel, has_w_sel, has_n_sel;
	struct ipc_selector m_sel, w_sel, n_sel;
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
	char device[SHALE_MONITOR_IDENTITY_SIZE]; /* an input device, or empty */
};

enum ipc_wm_verb {
	WM_QUIT,
	WM_BIND,
	WM_UNBIND,
	WM_BINDS,
	WM_STAY_AWAKE,
	WM_KEYBOARD_LAYOUT,
	WM_MAP_POSITION,
};

struct ipc_wm_command {
	enum ipc_wm_verb verb;
	char arg[256]; /* unbind combo, keyboard layout */
	int value;     /* stay-awake: 0 off, 1 on, 2 toggle; map-position: a shale_map_target */
	char device[SHALE_MONITOR_IDENTITY_SIZE]; /* of map-position, or empty: all */
	char combo[256];			  /* bind's COMBO */
	char command_argv[SHALE_MAX_BIND_ARGS][256];
	int command_argc;
	struct shale_bind_options options;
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
	char style[16];
	char filter[32];
	bool reverse;
	struct ipc_selector target; /* of SELECT */
	char search[256];
};

enum ipc_scratchpad_verb {
	SCRATCH_TOGGLE,
	SCRATCH_HIDE,
	SCRATCH_CYCLE,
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

struct ipc_command {
	enum ipc_subject subject;
	union {
		struct ipc_action_command node, subspace, monitor, workspace;
		struct ipc_query_command query;
		struct ipc_rule_command rule;
		struct ipc_config_command config;
		struct ipc_wm_command wm;
		struct ipc_overview_command overview;
		struct ipc_scratchpad_command scratchpad;
		struct ipc_lua_command lua;
	} u;
};

bool ipc_parse(int argc, char **argv, struct ipc_command *out, char *errbuf, size_t errbuf_len);
bool ipc_parse_selector(const char *tok, struct ipc_selector *sel, char *err, size_t errlen);

/* Reads a whole text as an id; false for anything else and for more than 32 bits. */
bool ipc_parse_id(const char *text, int base, uint32_t *id);
/* A window, an empty cell, a preselected space or a split, which is in a subspace. */
struct shale_node_ref ipc_find_part(struct shale_server *server, shale_id id);
/* Also a split, when the selector has a .parent. The id is 0 when nothing matches. */
struct shale_node_ref ipc_selector_resolve_part(struct shale_server *server,
						const struct ipc_selector *sel);
/* The same, and never a split. */
struct shale_node_ref ipc_selector_resolve_node(struct shale_server *server,
						const struct ipc_selector *sel);
shale_id ipc_selector_resolve_subspace(struct shale_server *server, const struct ipc_selector *sel);
shale_id ipc_selector_resolve_monitor(struct shale_server *server, const struct ipc_selector *sel);
struct shale_output *ipc_selector_resolve_output(struct shale_server *server,
						 const struct ipc_selector *sel);

struct ipc_response ipc_exec(struct shale_server *server, const struct ipc_command *cmd);

char *ipc_json_tree(struct shale_server *server, struct shale_node_ref root);
char *ipc_json_devices(struct shale_server *server);
char *ipc_json_layer_surfaces(struct shale_server *server, shale_id m); /* 0: of all monitors */
char *ipc_json_blur(struct shale_server *server);
char *ipc_json_effects(struct shale_server *server, shale_id d);
char *ipc_json_perf(struct shale_server *server);

/* node.c */
bool ipc_has_animation(struct shale_server *server, const char *name);
bool ipc_exec_node(struct shale_server *server, const struct ipc_action_command *cmd, char *err,
		   size_t errlen);

#endif /* SHALE_IPC_H */
