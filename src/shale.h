// SPDX-License-Identifier: BSD-2-Clause
#ifndef SHALE_H
#define SHALE_H

#include <math.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <sys/types.h>
#include <wayland-server-core.h>
#include <wlr/types/wlr_cursor.h>
#include <wlr/types/wlr_layer_shell_v1.h>
#include <wlr/types/wlr_server_decoration.h>
#include <wlr/types/wlr_output_layout.h>
#include <scenefx/types/wlr_scene.h>
#include <wlr/types/wlr_seat.h>
#include <wlr/types/wlr_xcursor_manager.h>
#include <wlr/types/wlr_xdg_decoration_v1.h>
#include <wlr/types/wlr_xdg_shell.h>
#include <wlr/xwayland.h>
#include <xkbcommon/xkbcommon.h>

#include "log.h"

/* Core has its own struct shale_node. The one below leaves with the old tree (shale-h52t.10). */
#define shale_node shale_core_node
#include "core/model.h"
#undef shale_node

/* Small value types that stand in for adjacent same-typed parameters. */
struct shale_config_kv {
	const char *key;
	const char *value;
};
struct shale_identity_name {
	const char *identity;
	const char *name;
};
struct shale_ipoint {
	int x;
	int y;
};
struct shale_dpoint {
	double x;
	double y;
};
struct shale_isize {
	int width;
	int height;
};

struct wlr_backend_output_state;
struct wlr_session;
struct shale_protocols;
struct shale_toplevel;
struct wlr_buffer;
struct wlr_output;
struct wlr_output_manager_v1;
struct ipc_selector;
struct wlr_cursor_shape_manager_v1;
struct wlr_ext_foreign_toplevel_handle_v1;
struct wlr_ext_foreign_toplevel_image_capture_source_manager_v1;
struct wlr_ext_foreign_toplevel_list_v1;
struct wlr_ext_image_copy_capture_manager_v1;
struct wlr_ext_output_image_capture_source_manager_v1;
struct wlr_foreign_toplevel_manager_v1;
struct wlr_foreign_toplevel_handle_v1;
struct wlr_gamma_control_manager_v1;
struct wlr_idle_notifier_v1;
struct wlr_layer_shell_v1;
struct wlr_layer_surface_v1;
struct wlr_scene_layer_surface_v1;
struct wlr_session_lock_manager_v1;
struct wlr_session_lock_v1;
struct wlr_session_lock_surface_v1;
struct wlr_linux_dmabuf_v1;
struct wlr_screencopy_manager_v1;
struct wlr_security_context_manager_v1;
struct wlr_xdg_activation_v1;
struct wlr_xdg_output_manager_v1;
struct wlr_tablet_manager_v2;

/* Stable SceneFX strata in bottom-to-top order. Parentage defines effect
 * ordering because backdrop blur samples at its scene position. */
/* How a blur node gets its backdrop on the most recent frame.  Cached paths
 * sample SceneFX's preblurred background; live paths re-blur the framebuffer
 * whenever damage lands within the kernel's reach. */
enum shale_blur_path {
	SHALE_BLUR_PATH_OFF,
	SHALE_BLUR_PATH_CACHED,
	SHALE_BLUR_PATH_XRAY,
	SHALE_BLUR_PATH_LIVE_ANIMATING,
	SHALE_BLUR_PATH_LIVE_NO_CACHE,
	SHALE_BLUR_PATH_LIVE_CROSS_OUTPUT,
	SHALE_BLUR_PATH_LIVE_BACKDROP,
	SHALE_BLUR_PATH_LIVE_STRENGTH,
	SHALE_BLUR_PATH_LIVE_LAYER,
};

enum shale_fx_layer {
	SHALE_FX_BACKGROUND,
	SHALE_FX_BOTTOM,
	SHALE_FX_BLUR_CACHE,
	SHALE_FX_TILED_BELOW,
	SHALE_FX_TILED_NORMAL,
	SHALE_FX_TILED_ABOVE,
	SHALE_FX_FLOATING_BELOW,
	SHALE_FX_FLOATING_NORMAL,
	SHALE_FX_FLOATING_ABOVE,
	SHALE_FX_SCRATCHPAD,
	SHALE_FX_TOP,
	SHALE_FX_FULLSCREEN,
	SHALE_FX_POPUP,
	SHALE_FX_FADE,
	SHALE_FX_OVERLAY,
	SHALE_FX_UI,
	SHALE_FX_MODAL,	      /* overview: above all that maps meanwhile */
	SHALE_FX_ABOVE_MODAL, /* layer surfaces with the rule above_overview */
	SHALE_FX_LOCK,
	SHALE_FX_LAYER_COUNT,
};

/* Per-node blur render accounting, refreshed before each output frame. */
struct shale_blur_stats {
	enum shale_blur_path path;

	/* Scene node that kept the backdrop live (compared, never
	 * dereferenced: it may be gone by the time it is reported). */
	const void *blocker;

	enum shale_fx_layer blocker_layer;

	/* Frames where damage reached the node: re-blurred vs served from the
	 * background cache. */
	uint64_t live_frames, cached_frames;
};

enum shale_cursor_mode {
	SHALE_CURSOR_PASSTHROUGH,
	SHALE_CURSOR_MOVE,
	SHALE_CURSOR_RESIZE,
	SHALE_CURSOR_MOVE_TILED,
	SHALE_CURSOR_RESIZE_TILED,
};

struct shale_animation_effect {
	int window_open;
	int window_close;
	int move;
	int resize;
};

enum shale_curve_kind {
	SHALE_CURVE_LINEAR,
	SHALE_CURVE_EASE_OUT_SMOOTHSTEP,
	SHALE_CURVE_CUBIC_BEZIER,
};

struct shale_curve {
	enum shale_curve_kind kind;
	double x1, y1, x2, y2;
};

enum shale_anim_track {
	SHALE_ANIM_TRACK_OPACITY = 1 << 0,
	SHALE_ANIM_TRACK_SCALE = 1 << 1,
	SHALE_ANIM_TRACK_OFFSET = 1 << 2, /* reserved; no independent offset track is implemented */
};

struct shale_animation_state {
	bool active;
	uint32_t tracks;
	uint32_t start_ms;
	uint32_t duration_ms;
	struct shale_curve curve;

	double opacity_from, opacity_to;
	struct wlr_box box_from, box_to; /* same space as shale_toplevel_apply_outer_box */

	void (*on_complete)(struct shale_toplevel *toplevel, void *user_data);
	void *on_complete_data;
};

enum shale_anim_kind {
	SHALE_ANIM_KIND_OPEN,
	SHALE_ANIM_KIND_SHOW,
	SHALE_ANIM_KIND_HIDE,
	SHALE_ANIM_KIND_CLOSE,
	SHALE_ANIM_KIND_GEOMETRY,
};

struct shale_anim_kind_spec {
	uint32_t tracks;
	uint32_t duration_ms; /* 0 = disabled for this kind */
	struct shale_curve curve;
	double opacity_from, opacity_to;
	double scale_from;	  /* box-center-anchored, to 1.0 */
	int offset_dx, offset_dy; /* pixels, for slide profiles */
};

struct shale_anim_profile_def {
	struct shale_anim_kind_spec open, show, hide, close, geometry;
};

enum shale_split_type {
	TYPE_HORIZONTAL,
	TYPE_VERTICAL,
};

enum shale_dir {
	DIR_NORTH,
	DIR_WEST,
	DIR_SOUTH,
	DIR_EAST,
};

enum shale_tiled_drop_zone {
	SHALE_DROP_CENTER,
	SHALE_DROP_NORTH,
	SHALE_DROP_EAST,
	SHALE_DROP_SOUTH,
	SHALE_DROP_WEST,
};

enum shale_flip {
	FLIP_HORIZONTAL,
	FLIP_VERTICAL,
};

enum shale_circulate_dir {
	CIRCULATE_FORWARD,
	CIRCULATE_BACKWARD,
};

enum shale_node_state {
	NODE_TILED,
	NODE_PSEUDO_TILED,
	NODE_FLOATING,
	NODE_FULLSCREEN,
};

enum shale_layer {
	LAYER_BELOW,
	LAYER_NORMAL,
	LAYER_ABOVE,
};

enum shale_node_flag {
	NODE_FLAG_HIDDEN = 1 << 0,
	NODE_FLAG_STICKY = 1 << 1,
	NODE_FLAG_LOCKED = 1 << 2,
	NODE_FLAG_MARKED = 1 << 3,
	NODE_FLAG_URGENT = 1 << 4,
	NODE_FLAG_BORDERLESS = 1 << 5,
};

enum shale_desktop_layout {
	DESKTOP_TILED,
	DESKTOP_MONOCLE,
};

/* The coloured frame on a place that takes the next window. */
struct shale_feedback {
	struct wlr_scene_rect *fill;
	struct wlr_scene_rect *edge[4];	  /* north, south, west, east */
	struct wlr_scene_rect *corner[4]; /* nw, ne, se, sw */
};

struct shale_presel {
	double split_ratio;
	enum shale_dir split_dir;
	enum shale_dir applied_dir;
	double applied_ratio;
	struct shale_node *receptacle; /* ephemeral node splitting the tree for live retile */
	struct shale_feedback feedback;
};

struct shale_node {
	uint32_t id;
	enum shale_split_type split_type;
	double split_ratio;
	struct shale_presel *presel;
	struct wlr_box rectangle;
	struct shale_node *first_child;
	struct shale_node *second_child;
	struct shale_node *parent;
	struct shale_toplevel *client;

	bool accepts_next_client;
	struct shale_feedback queued;
	struct shale_node *place;    /* of a window out of the tree: the empty leaf it left */
	struct shale_node *place_of; /* of that leaf: the window. Walks over leaves skip it */
};

#define SHALE_MONITOR_IDENTITY_SIZE 256 /* "make:model:serial" and the end */
enum { SHALE_FLOATING_BOXES = 3 };

/* A floating window lives outside the BSP tree but remains owned by one
 * desktop for visibility and focus management. */
struct shale_floating_entry {
	struct shale_toplevel *toplevel;
	struct shale_desktop *desktop;
	struct wl_list link;

	/* The monitor that went away under the window. */
	char home[SHALE_MONITOR_IDENTITY_SIZE];

	/* Its place there and the one it got on the other monitor, each from the corner of that
	 * monitor, for each box of shale_floating_boxes. */
	struct wlr_box home_boxes[SHALE_FLOATING_BOXES], guest_boxes[SHALE_FLOATING_BOXES];
};

struct shale_floating {
	struct wl_list entries; /* shale_floating_entry.link */
};

struct shale_history {
	struct shale_node *node;
	struct shale_history *prev;
	struct shale_history *next;
};

/* A section of core, until core has the tree too. Only src/placement.c writes the second part. */
struct shale_desktop {
	uint32_t id;
	char name[64];
	enum shale_desktop_layout layout;
	struct shale_node *root;
	struct shale_node *focus;
	bool focus_floating; /* the last focus here was a floating window, so it wins over focus */
	struct shale_monitor *home; /* the one that it belongs to, also while that is away */
	char role[64];		    /* of the monitor that it was reclaimed from, or empty */
	struct wl_list line;	    /* server->sections, in the order of the config */

	shale_id section;
	struct shale_monitor *monitor, *came_from;
	struct shale_desktop *prev;
	struct shale_desktop *next;
	bool beside;	     /* shown next to monitor->desk: both are of one workspace */
	bool drawn;	     /* its windows are visible */
	struct wlr_box area; /* its part of the screen, or empty: all of it */
};

/* It stays when its output leaves, with its id and its settings. */
struct shale_monitor {
	struct shale_server *server;
	uint32_t id;
	char name[128];
	char connector[64];
	char make[64];
	char model[64];
	char serial[64];
	char identity[SHALE_MONITOR_IDENTITY_SIZE];

	struct wlr_box rectangle;
	struct wlr_box usable_rectangle;
	struct shale_output *output;
	bool session_suspended;
	bool placed;   /* it got its first desktops */
	bool left;     /* its output was here before */
	char role[64]; /* empty = no role bound to this monitor */
	struct shale_monitor_profile_value *desktop_list; /* the last one from the config */

	shale_id screen;      /* of core; 0 = before the first output */
	struct wl_list known; /* server->known_monitors */
	bool listed;	      /* in server->mon_head: it is live, or has desktops */
	bool stranger;	      /* it was new, and came while no other one was here */
	bool shares;	      /* it shows more than one desktop */
	bool rearranged;
	struct shale_desktop *desk; /* where a new window goes. NULL: the screen is blank */
	struct shale_desktop *desk_head;
	struct shale_desktop *desk_tail;
	struct shale_monitor *prev;
	struct shale_monitor *next;
};

struct shale_scratchpad_entry {
	struct shale_toplevel *toplevel;
	char profile[64];
	uint32_t focus; /* the window of its family that had the keyboard last; 0 = none */
	struct wl_list link;
};

struct shale_scratchpad {
	struct wl_list entries; /* shale_scratchpad_entry.link */
	struct wl_list pending; /* pending scratchpad spawns */
	struct shale_toplevel *last_shown;
};

struct shale_config_entry {
	char key[128];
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

	/* Scoped keys ("desktop:", "monitor:", "role:") present, so scoped
	 * reads can skip building and probing keys that cannot exist. */
	unsigned scoped_desktop, scoped_monitor, scoped_role;

	/* Set while a Lua reload applies its configs: the reload reconfigures input once at the
	 * end, so the order of keyboard keys cannot matter. */
	bool defer_input;
};

struct shale_rule {
	uint32_t index;
	char pattern[256];
	char options[512];
	bool from_lua;
	struct wl_list link;
};

struct shale_rule_store {
	struct wl_list rules; /* shale_rule.link */
	uint32_t next_index;
};

enum shale_event_type {
	EVENT_MONITOR_CONNECT,
	EVENT_MONITOR_DISCONNECT,
	EVENT_MONITOR_FOCUS,
	EVENT_DESKTOP_FOCUS,
	EVENT_DESKTOP_LAYOUT,
	EVENT_NODE_ADD,
	EVENT_NODE_REMOVE,
	EVENT_NODE_SWAP,
	EVENT_NODE_TRANSFER,
	EVENT_NODE_FOCUS,
	EVENT_NODE_ACTIVATE,
	EVENT_NODE_PRESEL,
	EVENT_NODE_STACK,
	EVENT_NODE_GEOMETRY,
	EVENT_NODE_STATE,
	EVENT_NODE_FLAG,
	EVENT_POINTER_ACTION,
	EVENT_REPORT,
	EVENT_CONFIG_RELOAD_ERROR,
	EVENT_IDLE_STATE,
	EVENT_ROLE_PARK,
	EVENT_ROLE_COLLAPSE,
	EVENT_ROLE_RESTORE,
	EVENT_MONITOR_PRIMARY,
	EVENT_MONITOR_GEOMETRY,
};

#define SHALE_MAX_CONFIG_ERRORS 32

/* What the last init.lua load reported, in order. text holds the first SHALE_MAX_CONFIG_ERRORS,
 * count is all of them. */
struct shale_config_errors {
	char text[SHALE_MAX_CONFIG_ERRORS][512];
	int count;
};

struct shale_event {
	enum shale_event_type type;
	uint32_t monitor_id;
	uint32_t desktop_id;
	uint32_t node_id;
	uint32_t node_id_b;
	uint32_t monitor_id_b;
	uint32_t desktop_id_b;
	enum shale_dir dir;
	double ratio;
	struct wlr_box geometry;
	struct wlr_box content;
	bool bool_val;
	char str_val[256];
	const char *text; /* report or reload error; borrowed for the emit call, any length */
	const struct shale_config_errors *errors; /* reload errors, borrowed like text */
};

struct shale_ipc_connection {
	struct shale_server *server;
	struct wl_event_source *source;
	unsigned char *inbuf;
	size_t inbuf_len;
	size_t inbuf_cap;
	unsigned char *outbuf;
	size_t outbuf_off;
	size_t outbuf_len;
	size_t outbuf_cap;
	bool close_when_flushed;
	bool busy;
	bool dead;
	bool subscribed;
	bool json;
	char event_filter[32][32];
	int fd;
	int event_filter_count;
	struct wl_list link;
};

struct shale_ipc {
	int listen_fd;
	struct wl_event_source *listen_source;
	char socket_path[256];
	struct wl_list connections; /* shale_ipc_connection.link */
	bool check_model; /* SHALE_CHECK_MODEL=1: abort on a broken model after each command */
	bool window_ids;  /* of the command that runs */
};

enum shale_chord_flag {
	CHORD_REPLAY = 1 << 0,	/* '~': also forward the event to the client */
	CHORD_RELEASE = 1 << 1, /* '@': trigger on key release, not press */
};

#define SHALE_MAX_CHAIN_LEN 8
#define SHALE_MAX_BIND_ARGS 16

struct shale_chord {
	uint32_t modifiers;
	xkb_keysym_t keysym;
	unsigned int flags; /* enum shale_chord_flag bitmask */
};

/* One already brace-expanded binding (Lua's bind() stages one entry per call
 * directly). */
struct shale_binding {
	char combo[256];
	struct shale_chord chords[SHALE_MAX_CHAIN_LEN];
	bool locked_after[SHALE_MAX_CHAIN_LEN]; /* ':' follows this chord */
	int chord_count;
	char command_argv[SHALE_MAX_BIND_ARGS][256];
	int command_argc;
	bool from_lua;
	int repeat_delay_ms;	/* -1: bindings.repeat_delay_ms when the key fires */
	int repeat_interval_ms; /* -1: bindings.repeat_interval_ms when it repeats */
	int lua_function;	/* what bind() got in place of a command, or 0 */
	struct wl_list link;
};

struct shale_hkd_state {
	struct wl_list bindings; /* shale_binding.link */
	int depth;		 /* 0 = idle, no chain in progress */
	int lock_depth;		 /* -1 = not locked; else the frozen chain depth */
	uint32_t chain_changes;	 /* goes up when a chain starts, goes on or ends */
	struct shale_binding **candidates;
	int candidate_count;
	struct shale_binding **lock_candidates;
	int lock_candidate_count;
	struct wl_event_source *chain_timeout;
	struct wl_event_source *repeat_timer;
	struct shale_binding *repeat_binding;
};

/* What bindings have of a scroll on one axis. */
struct shale_trigger_scroll {
	xkb_keysym_t sym;
	double sum; /* moved since the last step */
	bool taken; /* a finger movement that no window gets the rest of */
};

struct shale_triggers {
	uint32_t buttons; /* held, and no window got the press: bits from BTN_LEFT */
	struct shale_trigger_scroll scroll[2];
};

struct shale_move_chord {
	bool active;
	uint32_t node_id; /* window being moved */

	/* chosen drop target, 0 before the first key */
	uint32_t target_id;

	/* chosen empty desktop on another monitor */
	uint32_t target_desktop_id;

	struct wlr_scene_tree *hints; /* key badges for the possible motions */
};

struct shale_overview_card;

struct shale_overview_options {
	const char *mode;
	const char *filter;
	const char *layout;
	const char *action;
	bool reverse;
};

struct shale_overview_key {
	xkb_keysym_t keysym; /* without the modifiers */
	uint32_t modifiers;
	const char *text; /* what it types with the modifiers, "" for nothing */
	bool released;
};

enum shale_overview_phase {
	SHALE_OVERVIEW_HIDDEN,
	SHALE_OVERVIEW_OPENING,
	SHALE_OVERVIEW_ACTIVE,
	SHALE_OVERVIEW_CLOSING,
};

struct shale_overview {
	bool active;
	enum shale_overview_phase phase;
	char action[512];
	char mode[16];
	char filter[32];
	char layout[16];
	char app_id[256];
	char search[256]; /* a part of the title or app_id of each card; empty: no search */
	struct wlr_scene_tree *scene_tree;
	struct wlr_scene_blur *blur;
	struct wlr_scene_rect *dim;
	struct wl_list cards; /* shale_overview_card.link */
	struct shale_overview_card *selected;
	uint32_t monitor_id;
	uint32_t transition_start_ms;
	uint32_t transition_duration_ms;
	uint32_t move_ms; /* of the last move of the cards to a new target, for the event stream */
	struct wl_event_source *preview_timer; /* the next frames of hidden windows */
	bool preview_armed;
	uint32_t preview_ms; /* the last ones */
	struct shale_curve transition_curve;
	bool layout_animating;
	bool rebuild_pending;
	uint32_t layout_start_ms;
	uint32_t layout_duration_ms;
	float dim_alpha;
	bool reverse;
	bool action_pending;
	bool pending_by_pointer;
	uint32_t pending_node_id;
	xkb_keysym_t release_key;
	xkb_keysym_t suppress_release;
};

#define SHALE_MAX_IDLE_ENTRIES 16

struct shale_idle_entry {
	uint32_t timeout_ms;
	char action[256];
};

struct shale_idle_state {
	struct shale_idle_entry entries[SHALE_MAX_IDLE_ENTRIES];
	int entry_count;
	int current_stage; /* -1 = active, no stage entered */
	struct wl_event_source *timer;
	bool dim_active;
	struct wlr_scene_rect *dim_overlay;
	struct shale_animation_state dim_animation;
	float dim_color[4];
};

struct shale_perf_stats {
	uint64_t start_ns;
	uint64_t frames;

	/* Frame events that had damage to render (frames counts every
	 * frame event, including the idle one after each commit). */
	uint64_t frames_rendered;

	/* Damaged buffer pixels submitted by those frames, before blur
	 * padding is added by the renderer. */
	uint64_t damage_px;

	/* New content of a window for its Overview card: the card was built again, or its window
	 * came with another texture. Most frames need neither. */
	uint64_t card_rebuilds, card_textures;

	uint64_t commit_ns_total;
	uint64_t commit_ns_max;
	uint64_t window_start_ns;
	uint64_t window_frames;
	uint64_t window_commit_ns_total;
	uint64_t window_commit_ns_max;
};

/* A press that waits until X has done the last move or restack. */
struct shale_x11_hold {
	uint32_t wake; /* number of the wake event that ends it, 0: no press waits */
	struct wlr_surface *surface;
	double x, y; /* the point of the press */
	struct wlr_seat_pointer_grab pointer;
	struct wlr_seat_keyboard_grab keyboard;
	struct wl_array events; /* struct held_event, the press is the first */
	struct wl_event_source *limit;
};

struct shale_server {
	struct shale_gestures *gestures;
	struct shale_constraints *constraints;
	struct shale_text_inputs *text_inputs;
	struct shale_workspaces *workspaces;
	struct shale_events *events;
	struct shale_pacing *pacing;
	struct shale_dnd *dnd;
	struct shale_dnd *dnd_seats;
	struct shale_toplevel_drags *toplevel_drags;
	struct shale_transient_seats *transient_seats;
	struct shale_input_state *input_state;
	struct wlr_scene_tree *dnd_toplevel_tree;
	struct shale_syncobj *syncobj;
	struct shale_input_method *input_method;
	struct wlr_tearing_control_manager_v1 *tearing_manager;
	struct wlr_drm_lease_v1_manager *drm_lease_manager;
	struct wl_listener drm_lease_request;
	struct shale_protocols *protocols;
	bool hooks_off;	     /* --no-hooks */
	char **restart_argv; /* retained for wm --restart-hard */
	struct wl_display *wl_display;
	struct wlr_backend *backend;
	struct wlr_session *session;
	struct wlr_renderer *renderer;
	struct wlr_allocator *allocator;
	struct wlr_compositor *compositor;
	struct wlr_linux_dmabuf_v1 *linux_dmabuf;
	struct wlr_screencopy_manager_v1 *screencopy_manager;
	struct wlr_security_context_manager_v1 *security_context_manager;
	struct wlr_foreign_toplevel_manager_v1 *foreign_toplevel_manager;
	struct wlr_ext_foreign_toplevel_list_v1 *ext_foreign_toplevel_list;
	struct wlr_ext_image_copy_capture_manager_v1 *ext_image_copy_capture_manager;
	struct wl_listener new_capture_session;
	struct wlr_ext_output_image_capture_source_manager_v1
	    *ext_output_image_capture_source_manager;
	struct wlr_ext_foreign_toplevel_image_capture_source_manager_v1
	    *ext_foreign_toplevel_image_capture_source_manager;
	struct wl_listener ext_foreign_toplevel_image_capture_source_request;
	struct wlr_gamma_control_manager_v1 *gamma_control_manager;
	struct wlr_xdg_output_manager_v1 *xdg_output_manager;
	struct wlr_idle_notifier_v1 *idle_notifier;
	struct wlr_cursor_shape_manager_v1 *cursor_shape_manager;
	struct wl_listener request_set_shape;
	struct wlr_scene *scene;
	struct wlr_scene_output_layout *scene_layout;
	struct wlr_scene_tree *fx_layers[SHALE_FX_LAYER_COUNT];

	/* Strongest configured blur.strength (0..1), folded into the scene's
	 * global kernel so blur nodes can run at node strength 1.0. */
	float blur_kernel_strength;

	uint32_t xwayland_frame_extents_atom, xwayland_wm_state_atom;
	struct wlr_xwayland *xwayland;
	struct wl_listener new_xwayland_surface;
	struct wl_listener xwayland_ready;
	struct wl_event_source *xwm_wake;
	struct wl_event_source *xwayland_restack_idle;
	uint64_t xwm_read;	       /* bytes that xcb had read at the last wake */
	uint32_t wake_sent, wake_read; /* numbers of the last wake events */
	uint32_t x11_change; /* the wake event that comes after the last move or restack */
	struct shale_x11_hold x11_hold;
	struct wlr_output_layout *xwayland_layout; /* output_layout moved to start at 0,0 */
	struct wlr_xdg_output_manager_v1 *xwayland_xdg_output_manager; /* Xwayland's only */
	struct wl_listener xwayland_layout_change;
	int xwayland_dx, xwayland_dy; /* X coordinate = layout coordinate + d */

	struct wlr_xdg_shell *xdg_shell;
	struct wl_listener new_xdg_toplevel;
	struct wl_listener new_xdg_popup;

	struct wlr_xdg_decoration_manager_v1 *xdg_decoration_manager;
	struct wl_listener new_toplevel_decoration;
	struct wlr_server_decoration_manager *server_decoration_manager;

	struct wlr_xdg_activation_v1 *xdg_activation;
	struct wl_listener xdg_activation_request_activate;
	struct wl_listener xdg_activation_new_token;
	uint32_t last_user_action_msec;
	bool has_user_action;
	bool session_locked; /* independent of the lock client lifetime */
	bool mirror_overlap_reconciling;
	bool session_lock_acknowledged;

	struct wlr_layer_shell_v1 *layer_shell;
	struct wl_listener new_layer_surface;
	struct wl_list layer_surfaces;

	struct wlr_session_lock_manager_v1 *session_lock_manager;
	struct wlr_session_lock_v1 *session_lock;
	struct wlr_scene_tree *session_lock_tree;
	struct wl_listener new_session_lock;
	struct wl_listener session_lock_new_surface;
	struct wl_listener session_lock_unlock;
	struct wl_listener session_lock_destroy;
	struct wl_list session_lock_surfaces;
	struct wl_list popups;
	struct wl_list capture_toplevels; /* XDG and Xwayland, including unmapped */
	int demand; /* of all windows: 0 = nobody asks for frames of a hidden one */

	struct shale_scratchpad scratchpad;
	struct shale_floating floating;
	struct shale_monitor *mon;
	struct shale_monitor *mon_head;
	struct shale_monitor *mon_tail;
	struct wl_list known_monitors; /* shale_monitor.known, also the ones that are away */
	struct wl_list sections;       /* shale_desktop.line */
	struct shale_model model;      /* only src/placement.c changes it */
	uint32_t next_node_id;
	uint32_t next_desktop_id;
	uint32_t next_monitor_id;
	uint32_t next_window_id;
	uint32_t animation_tick_ms;
	bool animation_tick_valid;
	bool animation_tick_any_active;
	bool autostart_ran;
	struct shale_config_errors config_errors; /* wm -d, config_reload_error */
	uint32_t config_loads;			  /* with or without errors */
	uint32_t config_call_errors;		  /* since the start, beside those of the loads */
	bool session_listener_attached;

	struct shale_config config;
	struct shale_rule_store rules;
	bool private_rules; /* a rule has the option capture */
	struct shale_ipc ipc;
	struct shale_hkd_state hkd;
	struct shale_move_chord move_chord;
	struct shale_overview overview;
	struct wl_event_source *animation_timer;
	struct wl_list close_snapshots;

	struct wl_list anim_profiles;
	struct wl_list monitor_profiles;
	struct wl_list monitor_roles;
	struct wl_list workspace_groups;
	struct wl_list autostart_commands;
	struct shale_lua_pending
	    *lua_applied;	       /* the items of init.lua that the last load applied */
	struct shale_history *history; /* windows by last focus, newest first */

	struct shale_idle_state idle;

	struct wlr_cursor *cursor;
	struct wlr_xcursor_manager *cursor_mgr;
	struct wl_listener cursor_motion;
	struct wl_listener cursor_motion_absolute;
	struct wl_listener cursor_button;
	struct wl_listener cursor_axis;
	struct wl_listener cursor_frame;

	struct wlr_seat *seat;
	struct wl_listener new_input;
	struct wl_listener request_cursor;
	struct wl_listener request_set_selection;
	struct wl_list keyboards;

	struct wl_listener cursor_touch_down;
	struct wl_listener cursor_touch_up;
	struct wl_listener cursor_touch_motion;
	struct wl_listener cursor_touch_cancel;
	struct wl_listener cursor_touch_frame;
	struct wl_list touch_points;

	struct wlr_tablet_manager_v2 *tablet_manager;
	struct wl_listener cursor_tablet_tool_axis;
	struct wl_listener cursor_tablet_tool_proximity;
	struct wl_listener cursor_tablet_tool_tip;
	struct wl_listener cursor_tablet_tool_button;
	struct wl_list tablets;
	struct wl_list tablet_tools;
	struct wl_list tablet_pads;

	enum shale_cursor_mode cursor_mode;
	xkb_keysym_t suppress_grab_release;
	struct shale_triggers triggers;
	uint32_t resize_edges;
	struct shale_toplevel *focused_toplevel;

	/* While layers have the keyboard: the window that had it before them, and the last one that
	 * was asked for. The last layer that lets go gives it to the second, else to the first. */
	struct shale_toplevel *restore_focus, *pending_activation;

	struct shale_toplevel *grabbed_toplevel;
	double grab_x, grab_y;
	struct wlr_box grab_geobox;
	struct shale_node *resize_fence_v;
	struct shale_node *resize_fence_h;
	double tiled_grab_x, tiled_grab_y;

	const struct wlr_xdg_popup *press_menu; /* the open menu at the press; only compared */
	struct shale_dpoint hold_told; /* the place of the pointer that a held surface knows */
	struct wl_event_source *pointer_rebase_idle;
	bool pointer_rebase_due;
	bool cursor_hidden;
	struct wl_event_source *pointer_follow_idle;
	const struct shale_toplevel *pointer_follow_toplevel;
	uint32_t pointer_follow_monitor_id;
	bool pointer_follow_by_pointer;

	struct wlr_scene_rect *tiled_move_preview;
	struct shale_animation_state tiled_move_preview_anim;
	struct shale_animation_state tiled_move_preview_fade_anim;
	struct wlr_box tiled_move_preview_box;
	float tiled_move_preview_color[4];
	uint32_t tiled_move_target_node_id;
	uint32_t tiled_move_target_desktop_id;
	enum shale_tiled_drop_zone tiled_move_target_zone;

	struct wlr_output_layout *output_layout;
	struct wlr_output_manager_v1 *output_manager;
	struct wl_list outputs;
	struct wl_listener new_output;
	struct wl_listener output_layout_change;
	struct wl_listener session_active;
	struct wl_event_source *session_resume_idle;
	struct wl_listener output_manager_apply;
	struct wl_listener output_manager_test;
	struct wl_listener output_manager_destroy;
	struct wl_list children;

	struct shale_perf_stats perf;
};

struct shale_layer_surface {
	struct wl_list link;
	struct shale_server *server;
	struct wlr_layer_surface_v1 *layer_surface;
	struct wlr_scene_layer_surface_v1 *scene_layer_surface;
	struct wlr_scene_blur *blur;
	struct shale_blur_stats blur_stats;

	/* blur_xray = "auto": xray while only the background lies under the
	 * surface's bounds, live blur once another client's content does. */
	bool blur_xray_auto;

	struct shale_animation_state anim;
	char animation_profile_override[64];
	bool arrangement_cached;
	struct wlr_layer_surface_v1_state cached_arrangement;
	struct wlr_output *cached_output;
	struct wl_listener commit;
	struct wl_listener map;
	struct wl_listener unmap;
	struct wl_listener new_popup;
	struct wl_listener destroy;
};

enum shale_vrr {
	SHALE_VRR_OFF,
	SHALE_VRR_ON,
	SHALE_VRR_FULLSCREEN, /* while a fullscreen window is on the screen */
};

struct shale_output {
	struct wl_list link;
	struct shale_server *server;
	struct wlr_output *wlr_output;
	struct wlr_scene_output *scene_output;
	struct wlr_scene_optimized_blur *optimized_blur;

	/* Frames rendered, and those that rebuilt the blurred background. */
	uint64_t blur_frames, blur_cache_rebuilds;

	struct shale_monitor *monitor;

	/* The name that the monitor had when a mirror or a disabled output lost it. */
	char name[128];

	/* Mirroring: a mirror copies mirror_source's frames; a source keeps
	 * its latest committed buffer while anything mirrors it. */
	struct shale_output *mirror_source;

	/* Failed-commit backoff: retry on a timer instead of immediately. */
	struct wl_event_source *retry_timer;

	/* No frame before the timer fires, whatever damages the scene. */
	bool retry_waits;

	struct wlr_buffer *mirror_frame;
	uint32_t frames_rendered;
	uint32_t mirror_frames; /* frames committed as a mirror */
	uint32_t commit_failures;
	uint32_t mirror_frame_seq;

	/* A region mirror was placed overlapping its source and shows only
	 * that part of it; mirror_x/y keep its layout position. */
	int mirror_x, mirror_y;

	bool mirror_from_config; /* started by a mirror.<name> key */
	bool mirror_showing;	 /* last mirror frame showed the source */
	bool mirror_region;
	bool mirror_stale; /* the mirror must draw at its next frame */
	struct wl_listener mirror_commit;

	/* What a client that takes a picture gets while a window rule has capture=off. */
	struct wlr_swapchain *private_swapchain;

	struct wlr_buffer *private_picture;
	struct wlr_output_state private_state;
	struct wlr_damage_ring private_ring; /* what each picture lacks */
	pixman_region32_t private_region;    /* what is black in the last picture */
	bool private_shown;		     /* the last frame has private pixels */
	struct wl_listener private_commit;
	struct wl_listener frame;
	struct wl_listener request_state;
	struct wl_listener needs_frame;
	struct wl_listener destroy;
	struct wl_listener lock_present;
	struct wlr_scene_rect *lock_cover;
	struct wlr_box lock_cover_box;
	uint32_t lock_commit_seq;
	bool lock_frame_pending;
	bool lock_presented;
	bool monitor_resumed;
	struct wlr_scene_rect *power_overlay;
	struct shale_animation_state power_animation;
	bool power_off_pending;
	bool power_black_committed;
	bool idle_power_off;

	/* The mode that a dark output gets when it wakes. Without a width there is none. */
	int wake_width, wake_height, wake_refresh_mhz;

	enum shale_vrr vrr; /* the setting */
	bool vrr_wanted;    /* at the last frame */
	bool vrr_refused;   /* no new try until the setting, the mode or vrr_wanted changes */
};

struct shale_output_config {
	bool has_mode;
	int width, height, refresh_mhz;
	bool has_scale;
	double scale;
	bool has_transform;
	enum wl_output_transform transform;
	bool has_vrr;
	enum shale_vrr vrr;
	bool has_enabled;
	bool enabled;
	bool has_position;
	int x, y;
	bool auto_position; /* next to the other outputs, as a new one */
};

/* wp_fractional_scale_v1 tells clients the scale in 1/120 steps, so
 * output scales are rounded to that precision before they are applied. */
#define SHALE_OUTPUT_SCALE_MIN 0.5
#define SHALE_OUTPUT_SCALE_MAX 8.0
static inline bool shale_output_scale_valid(double scale) {
	return isfinite(scale) && scale >= SHALE_OUTPUT_SCALE_MIN &&
	       scale <= SHALE_OUTPUT_SCALE_MAX;
}

static inline double shale_output_scale_round(double scale) { return round(scale * 120.0) / 120.0; }

/* What the rules set for a window. A value counts only with its _set. */
struct shale_rule_effects {
	double opacity;
	double dim_inactive;
	int corner_radius;
	bool opacity_set, dim_inactive_set, corner_radius_set;
	bool blur;
	bool blur_xray, blur_xray_set;
	bool blur_ignore_transparent, blur_ignore_transparent_set;
};

/* The effects of the last frame, to see a change. */
struct shale_applied_effects {
	bool initialized;
	bool blur;
	double opacity;
	int corner_radius;
	struct shale_animation_effect animation;
};

struct shale_toplevel {
	struct wlr_xdg_toplevel_icon_v1 *icon;
	struct wl_list capture_link;
	struct shale_server *server;
	uint32_t id; /* of the window, for its whole life; a node id can change */
	shale_id core_window;
	bool events_marked;
	struct shale_node *node;
	struct shale_scratchpad_entry *scratchpad_entry;
	uint32_t hidden_with; /* a dialog: the id of its hidden scratchpad window; 0 = none */
	struct shale_floating_entry *floating_entry;

	enum shale_node_state state; /* these five last from the map to the unmap */
	enum shale_layer layer;
	unsigned int flags;	       /* enum shale_node_flag bitmask */
	struct wlr_box saved_geometry; /* while fullscreen: the box that it returns to */
	bool fullscreen_from_tiled;    /* and whether that is its place in the tree */

	struct wlr_xdg_toplevel *xdg_toplevel;
	struct wlr_xwayland_surface *xwayland_surface;
	struct wlr_foreign_toplevel_handle_v1 *foreign_handle;
	struct wlr_ext_foreign_toplevel_handle_v1 *ext_foreign_handle;
	struct wlr_scene_tree *scene_tree;
	struct wlr_scene_tree *content_tree;

	/* A compositor-decoration-free scene used exclusively for portal window
	 * capture. Keeping it separate from scene_tree prevents overlapping
	 * windows and shell surfaces from leaking into a toplevel capture. */
	struct wlr_scene *image_capture_scene;

	bool is_private; /* capture=off */
	struct wlr_scene_tree *image_capture_tree;
	struct wlr_ext_image_capture_source_v1 *image_capture_source;
	struct wlr_scene_blur *blur;
	struct wlr_scene_shadow *shadow;
	struct wlr_scene_rect *border[4];	 /* north, south, west, east */
	struct wlr_scene_rect *border_corner[4]; /* nw, ne, se, sw */
	struct wlr_scene_rect *dim_overlay;
	struct wl_event_source *close_timeout_timer;

	/* Reconciled from the backdrop before rendering. */
	struct shale_blur_stats blur_stats;

	struct shale_animation_state anim;
	struct shale_curve animation_curve_override;
	struct shale_rule_effects rule_effects;
	struct shale_applied_effects applied_effects;
	int demand; /* who asks for frames while it is hidden: recordings, Overview cards */

	/* Profile kept across promote/demote so the window keeps its key. */
	char scratchpad_profile[64];

	char animation_profile_override[64];

	/* Offset of native-size content centered in its box; popups follow it (shale-pnd). */
	int content_pad_x, content_pad_y;

	/* The client's geometry and the content box when the content was placed; no box: place it
	 * again at the next commit. */
	struct shale_placed_content {
		struct wlr_box geometry;
		struct shale_isize box;
	} placed;

	/* A window that opened in a tile: that tile, its own box, and when. */
	struct shale_opened {
		struct wlr_box tile, box;
		uint32_t msec;
	} opened;

	struct wlr_box maximize_restore_box;
	struct wlr_box scratchpad_box;
	struct wlr_box last_outer_box;
	enum shale_node_state maximize_restore_state;
	int last_bounds_width, last_bounds_height;
	int applied_border_width;
	int last_synced_content_w;
	int last_synced_content_h;

	/* The size that the client drew when it answered a configure. */
	struct shale_answer {
		uint32_t serial;
		struct shale_isize size;
	} answer;

	int32_t last_tiled_edges_sent;
	bool blur_automatic_cache;
	bool activation_pending, activation_urgent;
	bool maximized, minimized, last_suspended;
	bool has_outer_box;
	bool xwayland_frame_extents_set;
	bool close_pending;
	bool close_snapshot_started;
	bool animation_curve_override_set;
	struct wl_listener map;
	struct wl_listener unmap;
	struct wl_listener commit;
	struct wl_listener destroy;
	struct wl_listener request_move;
	struct wl_listener request_resize;
	struct wl_listener xwayland_geometry;
	struct wl_listener xwayland_decorations;
	struct wl_listener xwayland_size_hints;
	struct wl_listener xwayland_hints;
	struct wl_listener xwayland_grab_focus;
	struct wl_listener xwayland_attention;
	struct wl_listener xwayland_map_request;
	struct wl_listener request_maximize;
	struct wl_listener request_minimize;
	struct wl_listener request_fullscreen;
	struct wl_listener request_activate;
	struct wl_listener foreign_request_activate;
	struct wl_listener foreign_request_close;
	struct wl_listener foreign_request_fullscreen;
	struct wl_listener foreign_request_maximize;
	struct wl_listener foreign_request_minimize;
	struct wl_listener foreign_handle_destroy;
	struct wl_listener ext_foreign_handle_destroy;
	struct wl_listener set_title;
	struct wl_listener set_app_id;
	struct wl_listener set_parent;
	struct wl_listener set_class;
	struct wl_listener associate;
	struct wl_listener dissociate;
	struct wl_listener set_override_redirect;
	struct wl_listener request_configure;
};

struct shale_keyboard {
	struct wl_list link;
	struct shale_server *server;
	struct wlr_keyboard *wlr_keyboard;

	uint8_t forwarded_keycodes[32];
	struct wlr_input_method_keyboard_grab_v2 *ime_key_grabs[256];

	struct wl_listener modifiers;
	struct wl_listener key;
	struct wl_listener destroy;
};

/* Mirrors X11 touch delivery: clients that bound wl_touch receive every
 * contact as wl_touch; clients without it get one pointer-emulating contact.
 * See docs/architecture.md (Windows).
 */
enum shale_touch_contact_mode {
	SHALE_TOUCH_CONTACT_PENDING,  /* emulating, tap-vs-drag undecided */
	SHALE_TOUCH_CONTACT_DRAGGING, /* emulating, pointer button held */
	SHALE_TOUCH_CONTACT_REAL,     /* delivered as wl_touch */
	SHALE_TOUCH_CONTACT_IGNORED,  /* extra contact on a non-touch client */
};

/* One tablet-v2 bridge per WLR_INPUT_DEVICE_TABLET input device. */
struct shale_tablet {
	struct wl_list link; /* server->tablets */
	struct shale_server *server;
	struct wlr_tablet *wlr_tablet;
	struct wlr_tablet_v2_tablet *tablet_v2;
	struct wl_listener destroy;
};

/* Lazily-created tablet tool, cached in wlr_tablet_tool->data. */
struct shale_tablet_tool {
	struct shale_server *server;
	struct shale_tablet *tablet;
	bool fallback, fallback_down;
	uint32_t fallback_buttons;
	struct wl_listener set_cursor;
	struct wl_list link; /* server->tablet_tools */
	struct wlr_tablet_tool *wlr_tool;
	struct wlr_tablet_v2_tablet_tool *tool_v2;
	struct wl_listener destroy;
};

void shale_output_init(struct shale_server *server);
void shale_output_finish(struct shale_server *server);
void shale_output_reconcile_session_resume(struct shale_server *server);
void shale_output_schedule_all_frames(struct shale_server *server);
void shale_output_set_power(struct shale_output *output, bool enabled);
void shale_output_forget_power(struct shale_output *output);
bool shale_output_in_use(const struct shale_output *output);
bool shale_output_commit_states(struct shale_server *server,
				struct wlr_backend_output_state *states, size_t count,
				bool test_only);
struct shale_output *shale_output_from_wlr(struct shale_server *server,
					   const struct wlr_output *wlr_output);
bool shale_output_power_tick(struct shale_output *output, uint32_t now);
bool shale_output_configure(struct shale_server *server, struct shale_output *output,
			    const struct shale_output_config *config, char *err, size_t errlen);
/* "WxH", "WxH@RATE" or "WxH@RATEHz". On failure config is not changed. */
bool shale_output_parse_mode(const char *text, struct shale_output_config *config);
bool shale_output_configure_many(struct shale_server *server, struct shale_output **outputs,
				 const struct shale_output_config *configs, size_t count, char *err,
				 size_t errlen);
void shale_output_sync_configuration(struct shale_server *server, struct shale_output *output,
				     bool enabled, bool has_position, int x, int y);
struct shale_output *shale_output_resolve(struct shale_server *server,
					  const struct ipc_selector *sel);
bool shale_output_transform_parse(const char *value, enum wl_output_transform *transform);
const char *shale_output_transform_name(enum wl_output_transform transform);

/* src/vrr.c */
struct shale_vrr_state {
	bool supported;
	enum shale_vrr setting;
	bool active;
};
/* All zero for NULL. */
struct shale_vrr_state shale_vrr_get_state(const struct shale_output *output);
bool shale_vrr_is_active(const struct shale_output *output);
/* The next frame changes the rate. */
bool shale_vrr_update(struct shale_output *output);
/* The commit of a frame, with the change. When the screen refuses that, without it. */
bool shale_vrr_commit(struct shale_output *output, struct wlr_output_state *state);
void shale_vrr_set(struct shale_output *output, enum shale_vrr setting);

bool shale_fx_scene_init(struct shale_server *server);
struct wlr_scene_tree *shale_fx_layer(struct shale_server *server, enum shale_fx_layer layer);
void shale_fx_blur_configure(struct shale_server *server);
float shale_fx_blur_node_strength(struct shale_server *server, struct shale_desktop *desktop);
const char *shale_blur_path_name(enum shale_blur_path path);
bool shale_blur_path_is_live(enum shale_blur_path path);
void shale_fx_blur_describe_blocker(struct shale_server *server,
				    const struct shale_blur_stats *stats, char *out, size_t len);
bool shale_fx_blur_toplevel_create(struct shale_toplevel *toplevel);
void shale_fx_blur_toplevel_update(struct shale_toplevel *toplevel);
void shale_fx_blur_prepare_output(struct shale_output *output);
void shale_fx_blur_toplevel_update_box(struct shale_toplevel *toplevel, struct wlr_box outer);
void shale_fx_blur_layer_update(struct shale_layer_surface *surface);
bool shale_layer_rule_bool(struct shale_layer_surface *surface, const char *key, bool *value);
void shale_fx_blur_output_create(struct shale_output *output);
void shale_fx_blur_output_update(struct shale_output *output);
void shale_fx_blur_output_destroy(struct shale_output *output);
void shale_fx_blur_output_dirty(struct shale_output *output);

void shale_output_management_init(struct shale_server *server);
void shale_output_management_update(struct shale_server *server);

void shale_layer_shell_init(struct shale_server *server);
void shale_layer_shell_finish(struct shale_server *server);
void shale_layer_configure_all(struct shale_server *server);
void shale_layer_forget_toplevel(struct shale_server *server, struct shale_toplevel *toplevel);
void shale_layer_effects_reapply_all(struct shale_server *server);

void shale_session_lock_init(struct shale_server *server);
void shale_session_lock_finish(struct shale_server *server);
void shale_session_lock_restack(struct shale_server *server);
void shale_session_lock_output_update(struct shale_output *output);
/* Gives lock keyboard focus to the primary output's lock surface, else any
 * mapped lock surface. */
void shale_session_lock_focus_primary(struct shale_server *server);
void shale_session_lock_default_cursor(struct shale_server *server);
void shale_mirror_output_init(struct shale_output *output);
void shale_mirror_output_finish(struct shale_output *output);
bool shale_output_mirror(struct shale_server *server, struct shale_output *output,
			 struct shale_output *source, char *err, size_t errlen);
void shale_output_unmirror(struct shale_server *server, struct shale_output *output);
void shale_mirror_render(struct shale_output *output);
/* The first config names some screens: the other ones are blank, except when nothing else is left.
 */
void shale_monitor_drop_unnamed(struct shale_server *server);

/* src/placement.c */
void shale_placement_init(struct shale_server *server);
/* Frees the monitors and desktops, but no window or tree. */
void shale_placement_finish(struct shale_server *server);
/* The screen of core for an output with the identity, connector and box of `seen`. */
shale_id shale_placement_connect(struct shale_server *server, const struct shale_monitor *seen);
/* The one that has the screen, else the one from before the first output, else NULL. */
struct shale_monitor *shale_placement_monitor(struct shale_server *server, shale_id screen);
void shale_placement_disconnect(struct shale_server *server, struct shale_monitor *m);
/* After a change of the desktops, roles or groups. */
void shale_placement_update(struct shale_server *server);
/* What each of the two showed before, for shale_monitor_swap_desktops. */
void shale_placement_swap_history(struct shale_server *server, const struct shale_monitor *a,
				  const struct shale_monitor *b);
/* d belongs to home from now on. shale_placement_update moves it. */
void shale_placement_settle_on(struct shale_server *server, struct shale_desktop *d,
			       struct shale_monitor *home);
/* Each screen that has a part of the workspace of d shows it. The keyboard focus does not move. */
void shale_placement_show(struct shale_server *server, struct shale_desktop *d);
void shale_placement_show_workspace(struct shale_server *server, const char *name);
/* The desktop for a new window on m. A blank one opens a workspace that no screen shows. */
struct shale_desktop *shale_placement_open_blank(struct shale_server *server,
						 struct shale_monitor *m);
/* Before a layout: the desktops that m shows side by side get their part of it. */
void shale_placement_share(struct shale_server *server, struct shale_monitor *m);
/* The user is on this monitor and its desktop now: the `last` ones are those from before. */
void shale_placement_tell_focus(struct shale_server *server);
/* The ones that had the focus before, or NULL. */
struct shale_monitor *shale_placement_last_monitor(struct shale_server *server);
struct shale_desktop *shale_placement_last_desktop(struct shale_server *server);
/* The newest focused monitor that has an output, or NULL. */
struct shale_monitor *shale_placement_focused(struct shale_server *server);
bool shale_placement_check(struct shale_server *server);

void shale_private_output_init(struct shale_output *output);
void shale_private_output_finish(struct shale_output *output);
/* After a change of the rules, or of what they match: a title, class, parent or new window. */
void shale_private_update(struct shale_server *server);
/* The surface belongs to a private window or to a popup of it. */
bool shale_private_surface(struct shale_server *server, struct wlr_surface *surface);
/* For a copy of a window outside its own tree. The mark ends with the node. */
void shale_private_mark(struct wlr_addon *mark, struct wlr_scene_node *node, bool is_private);
void shale_overview_mark_private(struct shale_server *server, struct shale_toplevel *toplevel);
/* Applies `mirror.<connector|identity>` = `primary` or a source monitor
 * name/connector/identity to every connected output. */
void shale_mirror_reconcile(struct shale_server *server);
/* Turns each enabled output that overlaps a larger one into a region mirror
 * of it, and restores region mirrors that no longer overlap. */
void shale_mirror_overlap_reconcile(struct shale_server *server);
/* Reschedules a frame after a rejected commit, backing off up to 1s so a
 * lost DRM master or a rejected state cannot spin the compositor. */
void shale_output_retry_frame(struct shale_output *output);
void shale_output_commit_succeeded(struct shale_output *output);
/* Sends `closed` to every layer surface on `output`. */
void shale_layer_close_output(struct shale_server *server, struct wlr_output *output);
void shale_session_lock_output_init(struct shale_output *output);
void shale_session_lock_output_finish(struct shale_output *output);
void shale_session_lock_maybe_acknowledge(struct shale_server *server);
bool shale_session_lock_surface_allowed(struct shale_server *server, struct wlr_surface *surface);
/* True without a scene when no capture is allowed now: locked, private or without a surface. */
bool shale_toplevel_capture_create(struct shale_toplevel *toplevel);
void shale_toplevel_capture_set_locked(struct shale_server *server, bool locked);
void shale_bindings_cancel(struct shale_server *server);
void shale_touch_cancel_all(struct shale_server *server);
void shale_tablet_cancel_all(struct shale_server *server);

void shale_monitor_init_single(struct shale_server *server);
struct shale_monitor *shale_focused_monitor(struct shale_server *server);
struct shale_desktop *shale_focused_desktop(struct shale_server *server);
struct shale_monitor *shale_monitor_in_direction(struct shale_server *server,
						 struct shale_monitor *from, enum shale_dir dir);
/* In server->mon_head, top left first, or not. Also after its position changed. */
void shale_monitor_set_listed(struct shale_server *server, struct shale_monitor *m, bool listed);
struct shale_monitor *shale_monitor_at(struct shale_server *server, double lx, double ly);
void shale_monitor_press(struct shale_server *server, double lx, double ly);
/* Each place that a floating window has or returns to. */
void shale_floating_boxes(struct shale_toplevel *t, struct wlr_box *boxes[SHALE_FLOATING_BOXES]);
/* A box with no part on a monitor moves onto home. */
void shale_monitor_keep_reachable(struct shale_server *server, const struct shale_monitor *home,
				  struct wlr_box *box);
struct shale_monitor *shale_toplevel_monitor(struct shale_server *server,
					     struct shale_toplevel *toplevel);
/* A screen shows it now. Do not compare with monitor->desk, which is where a new window goes. */
bool shale_desktop_shown(const struct shale_desktop *d);
/* The shown desktop at the point, or NULL. */
struct shale_desktop *shale_desktop_at(struct shale_server *server, double lx, double ly);
struct wlr_box shale_desktop_layout_rect(struct shale_desktop *d);
struct wlr_box shale_monitor_content_rect(struct shale_monitor *m);
struct wlr_box shale_desktop_full_rect(struct shale_desktop *d);
struct shale_desktop *shale_monitor_add_desktop(struct shale_server *server,
						struct shale_monitor *m, const char *name);
/* An output came. It gets its old monitor back, which shows nothing until shale_monitor_place. */
struct shale_monitor *shale_monitor_attach_output(struct shale_server *server,
						  struct shale_output *output, const char *name,
						  struct wlr_box rect);
/* With the size and the name from the config: m gets its desktops. */
void shale_monitor_place(struct shale_server *server, struct shale_monitor *m);
/* Both. */
struct shale_monitor *shale_monitor_bind_output(struct shale_server *server,
						struct shale_output *output, const char *name,
						struct wlr_box rect);
void shale_monitor_unbind_output(struct shale_server *server, struct shale_monitor *m);
/* Matches the desktops of m by name. Windows of a desktop that is not in names go to the one before
 * it. */
void shale_monitor_apply_desktop_list(struct shale_server *server, struct shale_monitor *m,
				      const char names[][64], int count);
bool shale_monitor_reset_desktops(struct shale_server *server, struct shale_monitor *m,
				  const char names[][64], int name_count, char *err, size_t errlen);
bool shale_monitor_reorder_desktops(struct shale_monitor *m, const char names[][64], int name_count,
				    char *err, size_t errlen);
bool shale_monitor_live(const struct shale_monitor *m);
/* The live monitor that shows t, or NULL. */
struct shale_monitor *shale_monitor_showing(struct shale_server *server, struct shale_toplevel *t);
bool shale_monitor_focus(struct shale_server *server, struct shale_monitor *m);
/* The last step of a hotplug or group change. A focused window still on screen keeps the keyboard
 * and its monitor is the focused one; else a live monitor is, with a window it shows or none. */
void shale_refocus(struct shale_server *server);
/* shale_refocus, only when no screen shows the focused window: the focused monitor stays. */
void shale_refocus_hidden(struct shale_server *server);
bool shale_monitor_swap_desktops(struct shale_server *server, struct shale_monitor *a,
				 struct shale_monitor *b, char *err, size_t errlen);
/* The windows of a desktop, not its borders in the tree. */
void shale_desktop_set_visible(struct shale_server *server, struct shale_desktop *d, bool visible);
/* The focus is on this shown desktop, and new windows go there. */
void shale_desktop_set_current(struct shale_server *server, struct shale_desktop *d);
/* d has another monitor. Its floating windows go along, and find their old place at home. */
void shale_monitor_carry_floating(struct shale_server *server, struct shale_desktop *d);
void shale_monitor_set_rect(struct shale_server *server, struct shale_monitor *m,
			    struct wlr_box rect);
const char *shale_monitor_connector(struct shale_monitor *m);
/* The primary monitor: `monitor.primary` names it by name, connector or
 * EDID identity; otherwise the top-left enabled monitor. */
struct shale_monitor *shale_primary_monitor(struct shale_server *server);
bool shale_monitor_matches_name(struct shale_monitor *m, const char *name);
struct shale_monitor_identity {
	const char *make;
	const char *model;
	const char *serial;
};
struct shale_monitor_identity shale_output_identity_parts(const struct wlr_output *output);
void shale_output_identity_string(const struct wlr_output *output, char *out, size_t outlen);
struct shale_monitor_identity shale_monitor_identity_parts(struct shale_monitor *m);
void shale_monitor_identity_string(struct shale_monitor *m, char *out, size_t outlen);
bool shale_string_is_monitor_identity(const char *s);
/* Puts the desktop on its monitor, and new windows go there. The keyboard stays where it is, for a
 * caller that gives it to a window. False: the monitor has no screen. */
bool shale_desktop_show(struct shale_server *server, struct shale_desktop *d);
/* The same, and the last window of the desktop gets the keyboard. */
bool shale_desktop_focus(struct shale_server *server, struct shale_desktop *d);
void shale_desktop_note_focus(struct shale_server *server, struct shale_toplevel *toplevel);
struct shale_toplevel *shale_desktop_focus_target(struct shale_server *server,
						  struct shale_desktop *d);
bool shale_desktop_move_to_monitor(struct shale_server *server, struct shale_desktop *d,
				   struct shale_monitor *dest, char *err, size_t errlen);
bool shale_desktop_swap(struct shale_server *server, struct shale_desktop *a,
			struct shale_desktop *b, char *err, size_t errlen);
bool shale_desktop_remove(struct shale_server *server, struct shale_desktop *d, char *err,
			  size_t errlen);

void shale_monitor_profile_store_init(struct shale_server *server);
void shale_monitor_profile_store_clear(struct shale_server *server);
/* One monitor() field; field picks the members that hold its value. */
enum shale_monitor_profile_field {
	MON_PROFILE_POS,
	MON_PROFILE_MODE,
	MON_PROFILE_SCALE,
	MON_PROFILE_TRANSFORM,
	MON_PROFILE_VRR,
	MON_PROFILE_ENABLED,
	MON_PROFILE_DESKTOPS,
	MON_PROFILE_NAME,
	MON_PROFILE_CONFIG,
};
struct shale_monitor_profile_value {
	enum shale_monitor_profile_field field;
	int x, y;
	int width, height, refresh_mhz;
	double scale;
	enum wl_output_transform transform;
	enum shale_vrr vrr;
	bool enabled;
	char names[32][64];
	int name_count;
	char str[128];
	char key[128];
	char value[256];
};
bool shale_monitor_profile_value_same(const struct shale_monitor_profile_value *a,
				      const struct shale_monitor_profile_value *b);
/* Sets the field in config. Returns false for one that is no setting of the output itself. */
bool shale_monitor_profile_value_config(const struct shale_monitor_profile_value *v,
					struct shale_output_config *config);
/* Sets the field in config to what a new output has. Returns false when the output does not have
 * the value v that the file gave it: then a command set another one, and that stays. */
bool shale_monitor_profile_start_config(struct shale_output *output,
					const struct shale_monitor_profile_value *v,
					struct shale_output_config *config);
void shale_monitor_profile_add(struct shale_server *server, const char *identity,
			       const struct shale_monitor_profile_value *value);
/* The stored value with the field (and the key, for MON_PROFILE_CONFIG) of want, or NULL. */
const struct shale_monitor_profile_value *
shale_monitor_profile_find(struct shale_server *server, const char *identity,
			   const struct shale_monitor_profile_value *want);
bool shale_monitor_profile_apply(struct shale_server *server, struct shale_monitor *m, char *err,
				 size_t errlen);
void shale_monitor_profile_apply_logical(struct shale_server *server, struct shale_output *output);
/* Gives m the desktop list of its profile, unless m has that list already. */
void shale_monitor_profile_apply_desktops(struct shale_server *server, struct shale_monitor *m);
/* The config lists desktops for some monitor. */
bool shale_monitor_profile_has_desktops(struct shale_server *server);
bool shale_monitor_profile_output_config(struct shale_server *server, struct shale_output *output,
					 struct shale_output_config *config);

enum shale_monitor_role_policy {
	ROLE_POLICY_PARK,
	ROLE_POLICY_COLLAPSE,
	ROLE_POLICY_MOVE_TO_FALLBACK,
};

struct shale_monitor_role;
struct shale_workspace_group;

void shale_workspace_group_store_init(struct shale_server *server);
void shale_workspace_group_store_clear(struct shale_server *server);
/* Reload: takes over the lists from before it. Roles and groups from IPC stay, except where
 * init.lua now declares the same one; a role that is declared again keeps its collapse state. */
void shale_workspace_group_store_keep(struct shale_server *server, struct wl_list *old_roles,
				      struct wl_list *old_groups);

struct shale_monitor_role *shale_monitor_role_declare(struct shale_server *server,
						      struct shale_identity_name id,
						      enum shale_monitor_role_policy policy,
						      const char *fallback_role, bool from_lua);
struct shale_monitor_role *shale_monitor_role_find_by_identity(struct shale_server *server,
							       const char *identity);
struct shale_monitor_role *shale_monitor_role_find_by_name(struct shale_server *server,
							   const char *name);
enum shale_monitor_role_policy shale_monitor_role_get_policy(const struct shale_monitor_role *role);
const char *shale_monitor_role_get_name(const struct shale_monitor_role *role);
bool shale_monitor_role_is_collapsed(struct shale_server *server,
				     const struct shale_monitor_role *role);
bool shale_monitor_role_set_policy(struct shale_server *server, const char *name,
				   enum shale_monitor_role_policy policy,
				   const char *fallback_role);
const char *shale_monitor_role_get_identity(const struct shale_monitor_role *role);
const char *shale_monitor_role_get_fallback_role(const struct shale_monitor_role *role);
void shale_monitor_role_for_each(struct shale_server *server,
				 void (*fn)(struct shale_monitor_role *role, void *data),
				 void *data);

#define SHALE_MAX_GROUP_MEMBERS 32

struct shale_workspace_group *
shale_workspace_group_declare(struct shale_server *server, const char *name,
			      const char (*member_roles)[64], int member_count,
			      const char (*member_desktops)[64], bool from_lua);
struct shale_workspace_group *shale_workspace_group_find(struct shale_server *server,
							 const char *name);
const char *shale_workspace_group_get_name(const struct shale_workspace_group *group);

/* Of core. */
uint32_t shale_desktop_workspace(struct shale_server *server, const struct shale_desktop *d);
const char *shale_desktop_workspace_name(struct shale_server *server,
					 const struct shale_desktop *d);
void shale_workspace_group_for_each(struct shale_server *server,
				    void (*fn)(struct shale_workspace_group *group, void *data),
				    void *data);
struct shale_group_member_ref {
	const char *role_name;
	const char *desktop_name;
};
void shale_workspace_group_member_for_each(struct shale_workspace_group *group,
					   void (*fn)(struct shale_group_member_ref member,
						      void *data),
					   void *data);

bool shale_workspace_role_reclaim(struct shale_server *server, const char *role_name,
				  struct shale_monitor *dest, char *err, size_t errlen);
bool shale_workspace_group_activate(struct shale_server *server,
				    struct shale_workspace_group *group, char *err, size_t errlen);

double shale_curve_eval(struct shale_curve curve, double t);
bool shale_curve_parse(const char *text, struct shale_curve *out);

void shale_anim_profile_store_init(struct shale_server *server);
void shale_anim_profile_store_reset(struct shale_server *server);
bool shale_anim_profile_builtin_get(const char *name, struct shale_anim_profile_def *out);
void shale_anim_profile_store_finish(struct shale_server *server);
bool shale_anim_profile_store_get(struct shale_server *server, const char *name,
				  struct shale_anim_profile_def *out);
void shale_anim_profile_store_set(struct shale_server *server, const char *name,
				  const struct shale_anim_profile_def *def, bool from_lua);
const struct shale_anim_kind_spec *shale_anim_profile_resolve_kind(struct shale_server *server,
								   const char *name,
								   enum shale_anim_kind kind);
const char *shale_toplevel_resolved_profile(struct shale_toplevel *toplevel);
struct shale_anim_kind_spec shale_animation_resolve(enum shale_anim_kind kind,
						    struct shale_toplevel *toplevel,
						    int legacy_duration_ms);
struct wlr_box shale_anim_scaled_offset_box(struct wlr_box target,
					    const struct shale_anim_kind_spec *spec);

void shale_surface_init(struct shale_server *server);
void shale_surface_finish(struct shale_server *server);
struct wlr_surface *shale_toplevel_surface(struct shale_toplevel *toplevel);
const char *shale_toplevel_app_id(struct shale_toplevel *toplevel);
const char *shale_toplevel_instance(struct shale_toplevel *toplevel);
const char *shale_toplevel_title(struct shale_toplevel *toplevel);
/* A Wayland message is at most 4096 bytes and libwayland disconnects a client that would get a
 * longer one. X11 titles have no limit, so foreign-toplevel events carry at most 2048 bytes (room
 * for the event header), cut at a UTF-8 character start. IPC keeps the full string. */
#define SHALE_PROTOCOL_STRING_MAX 2048
const char *shale_protocol_string(const char *s, char buf[SHALE_PROTOCOL_STRING_MAX + 1]);
void shale_toplevel_set_size(struct shale_toplevel *toplevel, int width, int height);
void shale_toplevel_set_activated(struct shale_toplevel *toplevel, bool activated);
void shale_toplevel_set_fullscreen(struct shale_toplevel *toplevel, bool fullscreen);
bool shale_toplevel_close(struct shale_toplevel *toplevel); /* false: it is locked */
void shale_toplevel_kill(struct shale_toplevel *toplevel);
/* Starts a retained close snapshot before unmap tears down live content. */
void shale_toplevel_start_geometry_animation(struct shale_toplevel *toplevel, struct wlr_box from,
					     struct wlr_box to, uint32_t duration_ms,
					     struct shale_curve curve);
/* Returns current animated geometry, or fallback when no geometry track is
 * active. Use it as the origin when retargeting an animation. */
struct wlr_box shale_toplevel_current_animated_box(struct shale_toplevel *toplevel,
						   struct wlr_box fallback);
/* The outer box a window has, or moves to while it animates. */
struct wlr_box shale_toplevel_rest_box(struct shale_toplevel *toplevel);
void shale_toplevel_start_show_animation(struct shale_toplevel *toplevel);
void shale_toplevel_start_hide_animation(struct shale_toplevel *toplevel,
					 void (*on_complete)(struct shale_toplevel *toplevel,
							     void *user_data),
					 void *user_data);
bool shale_toplevel_hiding(struct shale_toplevel *toplevel);
void shale_toplevel_finish_animation(struct shale_toplevel *toplevel);
void shale_toplevel_set_visible(struct shale_toplevel *toplevel, bool visible);
/* Shows or hides the window in the scene at once, without an animation. */
void shale_toplevel_set_enabled(struct shale_toplevel *toplevel, bool enabled);
struct wlr_scene *shale_capture_scene_create(void);
/* Call after a frame of a screen, and when a screen stops having frames. */
void shale_capture_answer_waiting(struct shale_server *server);
bool shale_capture_answers(struct wlr_surface *surface, struct wlr_output *capture);
/* Where a window takes its settings from; a scratchpad window shows on the focused desktop. */
struct shale_desktop *shale_toplevel_config_desktop(struct shale_toplevel *toplevel);
uint32_t shale_now_msec(void);
/* Raw progress 0..1: 1.0 once the duration ends, and for an inactive or zero-length state. */
double shale_animation_progress(const struct shale_animation_state *anim, uint32_t now);
/* An active state that starts now; the caller sets the from/to values of its tracks. */
struct shale_animation_state shale_animation_begin(uint32_t tracks, uint32_t duration_ms,
						   struct shale_curve curve);
double shale_animation_opacity_at(struct shale_animation_state *animation, uint32_t now);
void shale_animation_kick(struct shale_server *server);
/* Applies the current layer animation frame now, so input matches it from map on. */
void shale_layer_animation_apply(struct shale_layer_surface *surface);
void shale_toplevel_map(struct shale_toplevel *toplevel);
/* Takes the window out of the layout; the close animation starts from its last picture. */
void shale_toplevel_unmap(struct shale_toplevel *toplevel);
void shale_toplevel_scene_destroy(struct shale_toplevel *toplevel);
void shale_toplevel_capture_destroy(struct shale_toplevel *toplevel);
/* Puts the window in the lists that taskbars read, once. */
void shale_foreign_toplevel_create(struct shale_toplevel *toplevel);
bool shale_foreign_toplevel_update(struct shale_toplevel *toplevel);
bool shale_toplevel_blur_excluded(struct shale_toplevel *toplevel);
struct shale_animation_effect shale_node_effective_animation(struct shale_server *server,
							     struct shale_node *n);
double shale_toplevel_effective_opacity(struct shale_toplevel *toplevel);
double shale_toplevel_render_opacity(struct shale_toplevel *toplevel);
int shale_toplevel_effective_corner_radius(struct shale_toplevel *toplevel);
bool shale_toplevel_effective_blur(struct shale_toplevel *toplevel);
bool shale_toplevel_effective_blur_xray(struct shale_toplevel *toplevel);
bool shale_toplevel_effective_blur_ignore_transparent(struct shale_toplevel *toplevel);
bool shale_toplevel_effective_shadow(struct shale_toplevel *toplevel);
void shale_effects_apply_toplevel(struct shale_toplevel *toplevel);
void shale_effects_apply_all(struct shale_server *server);
void shale_animation_init(struct shale_server *server);
bool shale_animation_tick(struct shale_server *server);
/* Animates a retained buffer snapshot in parent-relative coordinates. The
 * snapshot self-destructs; zero tracks or duration is a no-op. */
bool shale_scene_start_close_snapshot(struct shale_server *server, struct wlr_scene_tree *parent,
				      struct wlr_scene_node *source_root, struct wlr_box box_from,
				      struct wlr_box box_to, uint32_t tracks, double opacity_from,
				      double opacity_to, uint32_t duration_ms,
				      struct shale_curve curve);
void shale_scene_close_snapshots_finish(struct shale_server *server);
void shale_animation_defer_watchdog(struct shale_server *server, bool any_active);
void shale_toplevel_apply_rule_effects(struct shale_toplevel *toplevel);
void shale_rule_effects_reapply_all(struct shale_server *server);

void shale_input_init(struct shale_server *server);
void shale_input_add_device(struct shale_server *server, struct wlr_input_device *device);
void shale_input_finish(struct shale_server *server);
/* Whether a pointer button, or a touch or pen press that emulates one, is held. */
bool shale_input_press_held(struct shale_server *server);
size_t shale_input_forwarded_keys(struct shale_server *server, struct wlr_keyboard *wlr_keyboard,
				  uint32_t keycodes[WLR_KEYBOARD_KEYS_CAP]);
bool shale_input_is_modal(const struct shale_server *server);
/* Whether the serial is of the press on the surface. A touch or pen press ends for the client and
 * goes on as an emulated one. */
bool shale_input_claim_press(struct shale_server *server, struct wlr_surface *surface,
			     uint32_t serial);
bool shale_touch_claim_press(struct shale_server *server, struct wlr_surface *surface,
			     uint32_t serial);
bool shale_tablet_claim_press(struct shale_server *server, struct wlr_surface *surface,
			      uint32_t serial);
/* Call after a press of a pen or a finger: the last one ends a window move or resize. */
void shale_input_press_ended(struct shale_server *server);
bool shale_touch_press_held(struct shale_server *server);
void shale_touch_new_input(struct shale_server *server, struct wlr_input_device *device);
void shale_tablet_new_input(struct shale_server *server, struct wlr_input_device *device);

void shale_seat_init(struct shale_server *server);
void shale_seat_cursor_configure(struct shale_server *server);
void shale_seat_finish(struct shale_server *server);
void shale_touch_init(struct shale_server *server);
void shale_touch_finish(struct shale_server *server);
void shale_tablet_pad_new_input(struct shale_server *server, struct wlr_input_device *device);
void shale_tablet_init(struct shale_server *server);
void shale_tablet_finish(struct shale_server *server);
/* Moves focus off a window that is leaving view to the most recently focused
 * visible window on the focused workspace, or clears keyboard focus. */
void shale_focus_fallback(struct shale_server *server, struct shale_toplevel *leaving);
/* Most recent window of the history on the desktop that can take focus. */
struct shale_toplevel *shale_focus_history(struct shale_server *server,
					   struct shale_desktop *desktop,
					   struct shale_toplevel *leaving, bool tiled_only);
struct wlr_surface *shale_popup_owner(struct wlr_surface *surface);
void shale_keyboard_enter(struct shale_server *server, struct wlr_surface *surface);
/* False: its screen is disconnected, and shale_focus_toplevel leaves the focus where it is. */
bool shale_toplevel_has_screen(struct shale_toplevel *toplevel);
/* Before an explicit request for the focus. False: a layer surface holds the keyboard, and the
 * request is done when it lets go. A choice of shale itself never shows a hidden window, and
 * shale_focus_toplevel leaves the focus where it is. */
bool shale_toplevel_show_for_focus(struct shale_toplevel *toplevel);
void shale_focus_toplevel(struct shale_toplevel *toplevel, struct wlr_surface *surface);
void shale_reset_cursor_mode(struct shale_server *server);
void shale_pointer_enter(struct shale_server *server, struct wlr_surface *surface, double sx,
			 double sy);
void shale_pointer_hold_here(struct shale_server *server);
bool shale_pointer_hold_motion(struct shale_server *server, uint32_t time);
void shale_pointer_button(struct shale_server *server, uint32_t time, uint32_t button,
			  enum wl_pointer_button_state state);
/* Use these, not the wlr_cursor calls: a theme or size change keeps a hidden cursor hidden. */
void shale_cursor_set_xcursor(struct shale_server *server, const char *name);
void shale_cursor_hide(struct shale_server *server);
/* Gives pointer focus to the surface under the cursor after the scene changed
 * without pointer motion, so a hidden surface keeps no focus or constraint.
 * Runs once when the current event is done, however many windows changed. */
void shale_pointer_rebase(struct shale_server *server);
/* Call when a held button goes up or a client has drawn: runs a lookup that waited for it. */
void shale_pointer_rebase_if_due(struct shale_server *server);
/* Call after the window moved or changed its size. In an animation the lookup waits for the end. */
void shale_pointer_geometry_changed(struct shale_toplevel *toplevel);
bool shale_toplevel_scale_animating(const struct shale_toplevel *toplevel);
/* Whether the window will have the point, but still moves or its client has not drawn its size. */
bool shale_toplevel_settles_at(struct shale_toplevel *top, double x, double y);
/* Whether an animation moves the window and its content covers the point at the end. */
bool shale_toplevel_slides_to(struct shale_toplevel *top, double x, double y);
/* The surface point at x, y once the window has drawn its size. */
struct shale_dpoint shale_toplevel_rest_point(struct shale_toplevel *top, double x, double y);
/* Moves the window in the scene. */
void shale_toplevel_set_position(struct shale_toplevel *toplevel, int x, int y);
void shale_toplevel_place_content(struct shale_toplevel *toplevel, struct wlr_box content);
/* Call after a change of the focused window or monitor. When the current event is done, the
 * pointer moves there as pointer_follows_focus and pointer_follows_monitor say, unless a
 * pointer, touch or pen (by_pointer) made the change. */
void shale_pointer_follow(struct shale_server *server, bool by_pointer);
/* Tells the surface with the pointer its point, also when it is the last one: X may have moved the
 * window since then. */
void shale_pointer_send_point(struct shale_server *server, double sx, double sy);
struct shale_toplevel *shale_desktop_toplevel_at(struct shale_server *server, double lx, double ly,
						 struct wlr_surface **surface, double *sx,
						 double *sy);
/* The window at the point; where nothing is drawn, the one that has still to draw there. */
struct shale_toplevel *shale_window_at(struct shale_server *server, double x, double y,
				       struct wlr_surface **surface, double *sx, double *sy);
/* Moves or resizes the grabbed window to the cursor. False when none is grabbed. */
bool shale_cursor_mode_motion(struct shale_server *server, uint32_t time);
void shale_begin_interactive(enum shale_cursor_mode mode, struct shale_toplevel *toplevel,
			     uint32_t edges);
/* A client asks for a move or resize with the serial of its pointer, touch or pen press. */
void shale_client_interactive(enum shale_cursor_mode mode, struct shale_toplevel *toplevel,
			      uint32_t edges, struct wlr_seat_client *client, uint32_t serial);
void shale_begin_tiled_resize(struct shale_server *server, struct shale_node *n, uint32_t edges);

bool shale_is_leaf(struct shale_node *n);
struct shale_node *shale_brother_tree(struct shale_node *n);
/* Whether n gets a rectangle: the place of a floating window has none, of a fullscreen one it has.
 */
bool shale_node_has_space(struct shale_node *n);
/* n or the highest split above it that n fills. Its parent is the split that shows beside n. */
struct shale_node *shale_node_outer(struct shale_node *n);
/* End the places of the windows that are on another desktop now, and all on m (NULL: none). */
void shale_tree_drop_places(struct shale_server *server);
struct shale_node *shale_first_extrema(struct shale_node *n);
struct shale_node *shale_second_extrema(struct shale_node *n);
struct shale_node *shale_next_leaf(struct shale_node *n, const struct shale_node *r);
struct shale_node *shale_prev_leaf(struct shale_node *n, const struct shale_node *r);
void shale_rotate_tree(struct shale_node *n, int deg);
void shale_flip_tree(struct shale_node *n, enum shale_flip flp);
void shale_equalize_tree(struct shale_node *n);
int shale_balance_tree(struct shale_node *n);
void shale_circulate_leaves(struct shale_desktop *d, enum shale_circulate_dir dir);
void shale_apply_layout(struct shale_server *server, struct shale_node *n, struct wlr_box rect);
/* Every monitor, for a global change. A change of one node or desktop takes the ones below. */
void shale_tree_relayout(struct shale_server *server);
void shale_tree_relayout_monitor(struct shale_server *server, struct shale_monitor *m);
void shale_tree_relayout_node(struct shale_server *server, struct shale_node *n);
void shale_scene_restack(struct shale_server *server);
/* The fullscreen window in front of toplevel on its desktop, or NULL. */
struct shale_toplevel *shale_toplevel_covered_by(struct shale_server *server,
						 struct shale_toplevel *toplevel);
void shale_tree_insert_toplevel(struct shale_server *server, struct shale_toplevel *toplevel);
/* The content box that the window would get in the tree of d now. */
struct wlr_box shale_tree_next_box(struct shale_server *server, struct shale_toplevel *toplevel,
				   struct shale_desktop *d);
void shale_tree_split(struct shale_desktop *d, struct shale_node *f, struct shale_node *c,
		      struct shale_node *n, enum shale_dir dir);
struct wlr_box shale_layout_box_of(struct shale_server *server, struct shale_desktop *d,
				   const struct shale_node *leaf);
void shale_tree_insert_toplevel_on_desktop(struct shale_server *server,
					   struct shale_toplevel *toplevel,
					   struct shale_desktop *d);
void shale_tree_remove_toplevel(struct shale_server *server, struct shale_toplevel *toplevel);
void shale_tree_circulate(struct shale_server *server, enum shale_circulate_dir dir);
struct shale_node *shale_tree_find_node(struct shale_server *server, uint32_t id);
void shale_tree_for_each_leaf(struct shale_node *root, void (*fn)(struct shale_node *n, void *data),
			      void *data);
double shale_tree_leaf_area(struct shale_node *n);
bool shale_tree_detach_toplevel(struct shale_server *server, struct shale_toplevel *toplevel);
/* A floating window goes into the tree of its own desktop, any other of the focused one. */
bool shale_tree_reattach_toplevel(struct shale_server *server, struct shale_toplevel *toplevel);
/* An empty cell counts as tiled. */
bool shale_node_is_tiled(const struct shale_node *n);
/* A window is drawn when a screen shows its desktop and it has no hidden flag. */
bool shale_node_drawn(const struct shale_desktop *d, const struct shale_node *n);
bool shale_tree_reattach_toplevel_on_desktop(struct shale_server *server,
					     struct shale_toplevel *toplevel,
					     struct shale_desktop *desktop);
struct shale_desktop *shale_node_owning_desktop(struct shale_server *server, struct shale_node *n);
/* The desktop of a floating or tiled window; NULL for one in the scratchpad. */
struct shale_desktop *shale_toplevel_desktop(struct shale_toplevel *toplevel);
/* Log the first broken monitor, desktop, node or window link and return false. */
bool shale_model_check(struct shale_server *server);
bool shale_tree_move_toplevel_to_desktop(struct shale_server *server,
					 struct shale_toplevel *toplevel,
					 struct shale_desktop *dest);
bool shale_tree_float_toplevel(struct shale_server *server, struct shale_toplevel *toplevel);
bool shale_tree_add_floating_toplevel_on_desktop(struct shale_server *server,
						 struct shale_toplevel *toplevel,
						 struct shale_desktop *d, struct wlr_box box,
						 bool log_overflow);
void shale_tree_remove_floating_toplevel(struct shale_server *server,
					 struct shale_toplevel *toplevel);
void shale_tree_insert_receptacle(struct shale_server *server);
/* An empty leaf beside target, or on d beside its focused leaf when target is NULL. */
bool shale_tree_insert_void(struct shale_server *server, struct shale_desktop *d,
			    struct shale_node *target);
bool shale_tree_split_leaf_even(struct shale_server *server, enum shale_dir dir,
				struct shale_node *target, int count);
void shale_desktop_feedback_set_visible(struct shale_desktop *d, bool visible);
void shale_tree_set_fullscreen(struct shale_server *server, struct shale_toplevel *toplevel,
			       bool enable);
void shale_tree_set_layer(struct shale_toplevel *toplevel, enum shale_layer layer);
void shale_tree_set_flag(struct shale_toplevel *toplevel, unsigned int bit, bool value);
struct shale_node *shale_tree_find_fence(struct shale_node *n, enum shale_dir dir);
bool shale_tree_resize_tiled(struct shale_server *server, enum shale_dir dir, struct shale_node *n,
			     int delta);
void shale_tree_swap_clients(struct shale_server *server, struct shale_node *a,
			     struct shale_node *b);
bool shale_tree_move_toplevel_to_edge(struct shale_server *server, struct shale_toplevel *toplevel,
				      struct shale_node *target, enum shale_tiled_drop_zone zone);
bool shale_tree_can_move_toplevel_to_edge(struct shale_server *server,
					  struct shale_toplevel *toplevel,
					  struct shale_node *target,
					  enum shale_tiled_drop_zone zone);
/* Pointer-drop semantics shared by drags and IPC: CENTER swaps with the
 * target, an edge zone reinserts beside it on that side. */
bool shale_tree_drop_toplevel(struct shale_server *server, struct shale_toplevel *toplevel,
			      struct shale_node *target, enum shale_tiled_drop_zone zone);
/* Keyboard move: drop onto the neighbour's facing edge (swap when that order
 * already holds), else cross to the adjacent monitor's desktop. */
bool shale_tree_move_toplevel_dir(struct shale_server *server, struct shale_toplevel *toplevel,
				  enum shale_dir dir);
/* Where pointer travel in `dir` would land: the nearest tiled window on this
 * desktop, else on the adjacent monitor's desktop. An empty adjacent desktop
 * is returned through `empty` with a NULL result. */
struct shale_node *shale_tree_drop_target_toward(struct shale_server *server,
						 struct shale_toplevel *toplevel,
						 enum shale_dir dir, struct shale_desktop **empty);
enum shale_tiled_drop_zone shale_tiled_drop_box(struct wlr_box target, double lx, double ly,
						struct wlr_box *preview);
bool shale_tiled_move_preview_tick(struct shale_server *server, uint32_t now);
/* The drop-preview rectangle shared by pointer drags and keyboard chords. */
void shale_tiled_move_preview_begin(struct shale_server *server);
void shale_tiled_move_preview_show(struct shale_server *server, struct shale_desktop *d,
				   struct wlr_box box, bool empty_target);
void shale_tiled_move_preview_hide(struct shale_server *server);
void shale_tiled_move_preview_end(struct shale_server *server);
/* Ends a move like a pointer drop: the moved window keeps focus and its
 * monitor becomes the focused one. */
void shale_focus_moved_toplevel(struct shale_server *server, struct shale_toplevel *moved);
struct shale_desktop *shale_desktop_find_by_id(struct shale_server *server, uint32_t id);
struct wlr_box shale_tiled_empty_drop_box(struct wlr_box box, double scale);
void shale_toplevel_request_attention(struct shale_toplevel *top, const char *reason);
bool shale_xwayland_wants_focus(struct shale_toplevel *top);
void shale_xwayland_set_activated(struct shale_toplevel *top, bool activated);
void shale_xwayland_reconfigure_decorations(struct shale_toplevel *top);
void shale_xwayland_constrain_size(struct shale_toplevel *top, struct wlr_box *box);
void shale_xwayland_frame_extents(struct shale_toplevel *top, int border);
void shale_xwayland_configure(struct shale_toplevel *top, int x, int y, int width, int height);
bool shale_toplevel_server_decorations(struct shale_toplevel *toplevel);
int shale_toplevel_border_width(struct shale_toplevel *toplevel);
void shale_toplevel_apply_outer_box(struct shale_toplevel *toplevel, struct wlr_box box);
void shale_toplevel_apply_outer_box_immediate(struct shale_toplevel *toplevel, struct wlr_box box);
void shale_floating_update_desktop(struct shale_toplevel *toplevel);

/* Helpers that tree.c shares with the tree_*.c files split from it. */
#define BORDER_WIDTH 2
bool shale_is_first_child(struct shale_node *n);
void scene_rect_color_apply_opacity(float color[4], double opacity);
double desktop_effective_opacity(struct shale_server *server, struct shale_desktop *d);
struct shale_node *shale_make_node(struct shale_server *server);
void shale_tree_graft_subtree(struct shale_server *server, struct shale_desktop *d,
			      struct shale_node *r);
void shale_unlink_from_tree(struct shale_server *server, struct shale_desktop *d,
			    struct shale_node *n);
struct shale_desktop *config_desktop_for_node(struct shale_server *server, struct shale_node *n);
/* A number of px, or a part of the room there is. */
struct shale_length {
	int value;
	bool percent;
};
bool shale_size_parse(const char *text, struct shale_length size[2]);
bool shale_position_parse(const char *text, struct shale_length position[2]);
bool shale_rule_get_size(struct shale_toplevel *toplevel, struct shale_length size[2]);
bool shale_rule_get_position(struct shale_toplevel *toplevel, struct shale_length position[2]);
/* The box of a window that floats or is a scratchpad, after its rules. No rule: as it is. */
struct wlr_box shale_rule_place(struct shale_toplevel *toplevel, struct wlr_box box,
				struct wlr_box bounds);
bool shale_toplevel_has_fixed_size(struct shale_toplevel *toplevel);
struct wlr_box fit_box_to_bounds(struct wlr_box box, struct wlr_box bounds);
struct wlr_box default_floating_box(struct shale_server *server, struct shale_toplevel *toplevel,
				    struct shale_desktop *d);
int min_layout_width(struct shale_server *server, struct shale_desktop *d);
int min_layout_height(struct shale_server *server, struct shale_desktop *d);

void shale_history_add(struct shale_server *server, struct shale_node *n);
void shale_history_remove(struct shale_server *server, struct shale_node *n);
struct shale_node *shale_history_last_node(struct shale_server *server, struct shale_node *exclude);
void shale_history_for_each(struct shale_server *server,
			    void (*fn)(struct shale_node *n, void *data), void *data);
void shale_border_update_box(struct shale_toplevel *toplevel, struct wlr_box box, bool focused,
			     bool urgent, bool hide);
void shale_border_update(struct shale_toplevel *toplevel, bool focused);
/* One operation on the four edges and four corners of a border; NULL slots are skipped.
 * DESTROY also sets each slot to NULL. */
enum shale_rects_op {
	SHALE_RECTS_SHOW,
	SHALE_RECTS_HIDE,
	SHALE_RECTS_RAISE,
	SHALE_RECTS_DESTROY,
};
void shale_border_rects_apply(struct wlr_scene_rect *edges[4], struct wlr_scene_rect *corners[4],
			      enum shale_rects_op op);
/* box is the outside of the border, in the coordinates of the parent of the rects. */
void shale_border_rects_place(struct wlr_scene_rect *edges[4], struct wlr_scene_rect *corners[4],
			      struct wlr_box box, int bw, int radius, const float color[4]);
void shale_feedback_apply(struct shale_feedback *feedback, enum shale_rects_op op);
/* Draws feedback in box, on top, and shows it when d is on the screen. */
void shale_feedback_draw(struct shale_server *server, struct shale_desktop *d,
			 struct shale_feedback *feedback, struct wlr_box box);
bool shale_toplevel_is_focused(struct shale_server *server, struct shale_toplevel *toplevel);
void shale_presel_update(struct shale_server *server, struct shale_node *n);
void shale_presel_free(struct shale_server *server, struct shale_node *n);
/* The node of d whose preselection has leaf as its receptacle, or NULL. */
struct shale_node *shale_presel_owner(struct shale_desktop *d, struct shale_node *leaf);

void shale_scratchpad_init(struct shale_server *server);
struct wlr_box shale_scratchpad_box(struct shale_toplevel *toplevel);
void shale_scratchpad_add(struct shale_server *server, struct shale_toplevel *toplevel);
void shale_scratchpad_remove(struct shale_toplevel *toplevel);
void shale_scratchpad_toggle(struct shale_server *server, const char *profile);
void shale_scratchpad_toggle_last(struct shale_server *server);
void shale_scratchpad_hide_all(struct shale_server *server, const char *profile);
void shale_scratchpad_hide_focused(struct shale_server *server);
void shale_scratchpad_cycle(struct shale_server *server);
void shale_scratchpad_list_profiles(struct shale_server *server, char *out, size_t out_len);
/* Whether toplevel is top, or a dialog of it, or a dialog of a dialog of it. NULL is not. */
bool shale_toplevel_in_family_of(struct shale_toplevel *toplevel, struct shale_toplevel *top);
void shale_scratchpad_hide_others(struct shale_server *server, struct shale_toplevel *except);
/* For a new window: hides a dialog of a scratchpad window that is hidden. False for another one. */
bool shale_scratchpad_hide_dialog(struct shale_toplevel *dialog);
/* Shows the scratchpad window that this dialog was hidden with, and its dialogs. No new focus. */
void shale_scratchpad_show_family(struct shale_toplevel *dialog);
void shale_scratchpad_blur(struct shale_server *server, struct wlr_surface *prev_surface,
			   struct wlr_surface *next_surface);
bool shale_scratchpad_promote(struct shale_server *server, const char *profile, bool last,
			      char *err, size_t errlen);
bool shale_scratchpad_demote(struct shale_server *server, const char *profile, char *err,
			     size_t errlen);
bool shale_scratchpad_move(struct shale_server *server, const char *profile, char *err,
			   size_t errlen);

bool shale_modifier_from_name(const char *name, uint32_t *out);
void shale_bindings_init(struct shale_server *server);
void shale_bindings_finish(struct shale_server *server);
void shale_bindings_add_defaults(struct shale_server *server);
bool shale_bindings_add(struct shale_server *server, const char *combo, char **argv, int argc,
			char *err, size_t errlen);
/* True when combo parses as a binding; else false with the reason in err. */
bool shale_binding_check(const char *combo, char *err, size_t errlen);
/* Reads one config value for a check that runs before the value is stored. */
typedef const char *(*shale_setting_get)(void *ctx, const char *key);
/* True when the input and keyboard settings read through get are valid and their keymap
 * compiles: the same checks shale_input_reconfigure makes. */
bool shale_input_settings_valid(shale_setting_get get, void *ctx);
bool shale_bindings_add_lua(struct shale_server *server, const char *combo, char **argv, int argc,
			    char *err, size_t errlen);
bool shale_bindings_remove(struct shale_server *server, const char *combo);
struct shale_binding *shale_bindings_find(struct shale_server *server, const char *combo);
/* True when combo and a binding that Lua does not own have the same keys, or one starts the
 * chain of the other: the shorter one would hide the longer one. */
bool shale_bindings_shadow_ipc(struct shale_server *server, const char *combo);
void shale_bindings_remove_all(struct shale_server *server);
/* JSON: [{"keys": "super+q", "command": the arguments with a space between them}, ...] */
char *shale_bindings_list(struct shale_server *server);
#define SHALE_BINDING_COMMAND_SIZE ((size_t)SHALE_MAX_BIND_ARGS * 256)
/* The arguments with a space between them. */
void shale_binding_command_text(const struct shale_binding *b,
				char text[SHALE_BINDING_COMMAND_SIZE]);
/* One chord as the config has it, such as "super+w". */
void shale_binding_chord_text(const struct shale_binding *b, int index, char text[256]);
bool shale_bindings_handle_key(struct shale_server *server, uint32_t modifiers, xkb_keysym_t keysym,
			       bool released, bool *out_replay);
void shale_bindings_stop_repeat(struct shale_server *server);
bool shale_bindings_want(struct shale_server *server, uint32_t modifiers, xkb_keysym_t keysym);
/* For the lid, tablet mode and gestures: they have no part in a chain. The lock does not stop them
 * here; gestures.c lets no gesture through while it is locked. */
bool shale_bindings_have_alone(struct shale_server *server, xkb_keysym_t keysym);
void shale_bindings_run_alone(struct shale_server *server, xkb_keysym_t keysym);

/* triggers.c: XKB_KEY_NoSymbol when the name is none. */
xkb_keysym_t shale_trigger_from_name(const char *name);
bool shale_trigger_has_release(xkb_keysym_t sym);
bool shale_trigger_is_switch(xkb_keysym_t sym);
/* True when a binding took the event, so no window gets it. */
bool shale_trigger_button(struct shale_server *server,
			  const struct wlr_pointer_button_event *event);
bool shale_trigger_axis(struct shale_server *server, const struct wlr_pointer_axis_event *event);
void shale_trigger_new_switch(struct shale_server *server, struct wlr_input_device *input);
enum shale_gesture {
	SHALE_SWIPE_LEFT,
	SHALE_SWIPE_RIGHT,
	SHALE_SWIPE_UP,
	SHALE_SWIPE_DOWN,
	SHALE_PINCH_IN,
	SHALE_PINCH_OUT,
	SHALE_GESTURES,
};
xkb_keysym_t shale_gesture_sym(enum shale_gesture gesture, unsigned fingers);
/* "swipe:3:left"; XKB_KEY_NoSymbol for anything else. */
xkb_keysym_t shale_gesture_from_name(const char *name);

bool shale_move_chord_begin(struct shale_server *server, struct shale_toplevel *toplevel,
			    int first_dir, char *err, size_t errlen);
bool shale_move_chord_handle_key(struct shale_server *server, xkb_keysym_t sym, bool released);
void shale_move_chord_cancel(struct shale_server *server);

void shale_overview_init(struct shale_server *server);
void shale_overview_finish(struct shale_server *server);
bool shale_overview_open_with_options(struct shale_server *server,
				      const struct shale_overview_options *options, char *err,
				      size_t errlen);
void shale_overview_close(struct shale_server *server);
void shale_overview_abort(struct shale_server *server);
bool shale_overview_handle_key(struct shale_server *server, const struct shale_overview_key *key);
bool shale_overview_handle_motion(struct shale_server *server);
bool shale_overview_handle_button(struct shale_server *server, uint32_t button, bool pressed);
bool shale_overview_tick(struct shale_server *server, uint32_t now);
void shale_overview_mark_dirty(struct shale_server *server, uint32_t node_id);
void shale_overview_send_frame_done(struct shale_output *output);
bool shale_overview_shows(struct shale_server *server, struct wlr_surface *surface);
void shale_overview_request_rebuild(struct shale_server *server);
void shale_overview_handle_title(struct shale_server *server); /* or an app_id: of any window */
bool shale_overview_select(struct shale_server *server, uint32_t node_id, char *err, size_t errlen);
bool shale_overview_set_search(struct shale_server *server, const char *search, char *err,
			       size_t errlen);
/* What the state records have of it. It is open until it starts to close. A card has the id of its
 * window and the place where it rests. */
bool shale_overview_is_open(const struct shale_server *server);
uint32_t shale_overview_get_selected(struct shale_server *server); /* 0 = none */
void shale_overview_for_each_card(struct shale_server *server,
				  void (*call)(uint32_t window, const struct wlr_box *box,
					       void *data),
				  void *data);

void shale_child_reset_signals(void);
void shale_child_watch(struct shale_server *server, pid_t pid);
void shale_child_reap(struct shale_server *server);
void shale_child_terminate_all(struct shale_server *server);
pid_t shale_spawn_command(struct shale_server *server, const char *cmd);

void shale_config_init(struct shale_server *server);
void shale_config_reset(struct shale_server *server);
void shale_config_finish(struct shale_server *server);
const char *shale_config_get(struct shale_server *server, const char *key);
/* Checks key and value against the config schema. False with a message in err when the key is
 * unknown or the value does not fit its type. Every config write calls it. */
bool shale_config_check(struct shale_config_kv kv, char *err, size_t errlen);
bool shale_rule_option_check(struct shale_config_kv kv, char *err, size_t errlen);
bool shale_config_set(struct shale_server *server, const char *key, const char *value);
bool shale_config_set_lua(struct shale_server *server, const char *key, const char *value);
/* Reapplies what a config write touches. A NULL key means that any key may have changed. */
void shale_config_applied(struct shale_server *server, const char *key);
/* "role:NAME:KEY" with the longest name and key. The store takes keys up to 127 bytes. */
#define SHALE_SCOPED_KEY_SIZE (SHALE_MONITOR_IDENTITY_SIZE + 136)
/* Every Lua-owned key that is not in keep takes its built-in default again, or goes when it has
 * none. Returns true if there was one. */
bool shale_config_clear_lua_owned(struct shale_server *server, char (*keep)[SHALE_SCOPED_KEY_SIZE],
				  size_t count);
/* The key of a setting for one input device. match is its name, or "type:" and its type. */
void shale_config_device_key(char out[SHALE_SCOPED_KEY_SIZE], const char *match, const char *key);
struct shale_config_device {
	const char *name;
	const char *type; /* or NULL */
};
/* The value for the name, else for the type, else the global one. */
const char *shale_config_get_for_device(struct shale_server *server,
					struct shale_config_device device, const char *key);
/* The built-in default of a global key, or NULL for a scoped or dynamic key. */
const char *shale_config_default(const char *key);
const char *shale_config_get_for_monitor(struct shale_server *server, struct shale_monitor *m,
					 const char *key);
const char *shale_config_get_for_desktop(struct shale_server *server, struct shale_desktop *d,
					 const char *key);
const char *shale_config_get_for_role(struct shale_server *server, const char *role_name,
				      const char *key);
/* from_lua marks the entry as owned by the Lua config, so a reload clears it. */
bool shale_config_set_for_monitor(struct shale_server *server, struct shale_monitor *m,
				  struct shale_config_kv kv, bool from_lua);
bool shale_config_set_for_desktop(struct shale_server *server, struct shale_desktop *d,
				  struct shale_config_kv kv, bool from_lua);
bool shale_config_set_for_role(struct shale_server *server, const char *role_name,
			       struct shale_config_kv kv, bool from_lua);
/* Moves the settings of the role. The names must differ. */
void shale_config_rename_role(struct shale_server *server, const char *from, const char *to);
double shale_config_get_double(struct shale_server *server, const char *key, double fallback);
int shale_config_get_int(struct shale_server *server, const char *key, int fallback);
bool shale_config_get_bool(struct shale_server *server, const char *key, bool fallback);
void shale_config_get_color(struct shale_server *server, const char *key, float out[4]);
double shale_config_get_double_for_desktop(struct shale_server *server, struct shale_desktop *d,
					   const char *key, double fallback);
int shale_config_get_int_for_desktop(struct shale_server *server, struct shale_desktop *d,
				     const char *key, int fallback);
/* The words true, on, 1, false, off and 0. Another word is false and leaves *value as it is. */
bool shale_config_parse_bool(const char *text, bool *value);
/* The border_width setting, never negative. NULL: the global one. */
int shale_desktop_border_width(struct shale_server *server, struct shale_desktop *d);
bool shale_config_get_bool_for_desktop(struct shale_server *server, struct shale_desktop *d,
				       const char *key, bool fallback);
void shale_config_get_color_for_desktop(struct shale_server *server, struct shale_desktop *d,
					const char *key, float out[4]);

void shale_rule_init(struct shale_server *server);
uint32_t shale_rule_add(struct shale_server *server, const char *pattern, const char *options);
uint32_t shale_rule_add_lua(struct shale_server *server, const char *pattern, const char *options);
bool shale_rule_remove(struct shale_server *server, uint32_t index);
void shale_rule_remove_all(struct shale_server *server);
void shale_rule_remove_lua_owned(struct shale_server *server);
bool shale_rule_option_value(const char *options, char *out, size_t out_len, const char *key);
bool shale_rule_match_state(struct shale_server *server, struct shale_toplevel *toplevel,
			    const char *state);
bool shale_rule_has_option(struct shale_server *server,
			   const char *key); /* true: some rule has it */
bool shale_rule_match_option(struct shale_server *server, struct shale_toplevel *toplevel,
			     const char *key, char *out, size_t out_len);
bool shale_rule_match_layer_option(struct shale_server *server, const char *namespace,
				   const char *key, char *out, size_t out_len);

bool shale_xwayland_update(struct shale_server *server);
/* Call after a change of the window order or of which windows show. When the current event is done,
 * X gets the order of the scene; nothing is sent when it has it. */
void shale_xwayland_restack(struct shale_server *server);
/* Whether X may not have done a move or restack yet. */
bool shale_xwayland_behind(struct shale_server *server);
void shale_xwayland_hold_press(struct shale_server *server);
void shale_xwayland_end_hold(struct shale_server *server);
void shale_xwayland_set_root_cursor(struct shale_server *server);
void shale_xwayland_finish(struct shale_server *server);

void shale_lua_init(struct shale_server *server);
void shale_lua_finish(struct shale_server *server);
bool shale_lua_reload(struct shale_server *server);
/* Calls the function of the bind. It can remove the bind and change anything that a command can. */
void shale_lua_run_bind(struct shale_server *server, const struct shale_binding *b);
/* Calls the functions of on() for what changed in the last turn. call = false: only takes note of
 * it. */
void shale_lua_run_hooks(struct shale_server *server, bool call);
bool shale_lua_has_hook(struct shale_server *server, unsigned int kinds); /* shale_events_kind */
/* wm -r drops the configs, rules and binds of init.lua. The next reload sets them again. */
void shale_lua_forget(struct shale_server *server);
/* shale --check-config: path is a config directory, a file, or NULL for the normal places. Prints
 * each error on stderr and returns the exit status. */
int shale_lua_check(const char *path);
void shale_autostart_run(struct shale_server *server);

void shale_idle_init(struct shale_server *server);
void shale_idle_finish(struct shale_server *server);
void shale_idle_set_entries(struct shale_server *server, const struct shale_idle_entry *entries,
			    int entry_count);
void shale_idle_notify_activity(struct shale_server *server);
bool shale_idle_tick(struct shale_server *server, uint32_t now);
bool shale_protocols_update_idle(struct shale_server *server); /* true: it changed */
bool shale_protocols_idle_inhibited(struct shale_server *server);
void shale_protocols_relative_motion(struct shale_server *server, uint32_t time_msec, double dx,
				     double dy, double raw_dx, double raw_dy);
bool shale_protocols_shortcuts_inhibited(struct shale_server *server);
void shale_protocols_release_shortcuts(struct shale_server *server);
bool shale_gestures_init(struct shale_server *server);
void shale_gestures_finish(struct shale_server *server);
void shale_gestures_cancel(struct shale_server *server);
bool shale_protocols_init(struct shale_server *server);
void shale_protocols_finish(struct shale_server *server);

/* An event about n, with the monitor and the desktop that n is on. */
struct shale_event shale_node_event(struct shale_server *server, enum shale_event_type type,
				    struct shale_node *n);
void shale_ipc_emit(struct shale_server *server, struct shale_event *event);
char *shale_ipc_build_report(struct shale_server *server);
const char *ipc_event_type_name(enum shale_event_type type);

bool shale_ipc_init(struct shale_server *server);
void shale_ipc_finish(struct shale_server *server);
void ipc_server_close_connection(struct shale_ipc_connection *conn);
struct iovec;
/* Writes what the socket takes now and queues the rest. False when it closed the connection. */
bool ipc_server_send(struct shale_ipc_connection *conn, const struct iovec *iov, int iovcnt);

bool shale_constraints_init(struct shale_server *server);
void shale_constraints_finish(struct shale_server *server);
void shale_constraints_release(struct shale_server *server);
bool shale_constraints_motion(struct shale_server *server, double *dx, double *dy);

struct wlr_drm_lease_request_v1;
void shale_drm_lease_init(struct shale_server *server);
void shale_drm_lease_finish(struct shale_server *server);
void shale_drm_lease_lock(struct shale_server *server);
bool shale_drm_lease_offer(struct shale_server *server, struct wlr_output *output);
bool shale_drm_lease_allowed(struct shale_server *server, struct wlr_drm_lease_request_v1 *request);

struct wlr_text_input_v3;
bool shale_text_input_init(struct shale_server *server);
void shale_text_input_finish(struct shale_server *server);
struct wlr_text_input_v3 *shale_text_input_active(struct shale_server *server);
struct wl_signal *shale_text_input_signal(struct shale_server *server);

bool shale_input_method_init(struct shale_server *server);
void shale_input_method_finish(struct shale_server *server);
bool shale_input_method_update_popups(struct shale_server *server); /* true: one changed */
bool shale_input_method_key(struct shale_server *server, struct shale_keyboard *keyboard,
			    struct wlr_keyboard_key_event *event);
bool shale_input_method_modifiers(struct shale_server *server, struct wlr_keyboard *keyboard);

bool shale_workspaces_init(struct shale_server *server);
void shale_workspaces_finish(struct shale_server *server);
void shale_workspaces_schedule(struct shale_server *server);

/* The state records of src/events/, as bits. A window (1 << 3) has a mark of its own. */
enum shale_events_kind {
	SHALE_EVENTS_SCREENS = 1 << 0,
	SHALE_EVENTS_WORKSPACES = 1 << 1,
	SHALE_EVENTS_SECTIONS = 1 << 2,
	SHALE_EVENTS_FOCUS = 1 << 4,
	SHALE_EVENTS_SESSION = 1 << 5,
	SHALE_EVENTS_CARDS = 1 << 6,
	SHALE_EVENTS_OVERVIEW = 1 << 7,
};
void shale_events_init(struct shale_server *server);
void shale_events_finish(struct shale_server *server);
bool shale_stream_init(struct shale_server *server); /* finishes with the events */
/* Call after a change of something that a record holds. The records are compared once, when the
 * turn of the event loop ends. With SHALE_CHECK_MODEL=1 a change that nobody marked aborts. */
void shale_events_mark(struct shale_server *server, unsigned int kinds);
void shale_events_mark_window(struct shale_toplevel *toplevel);	  /* NULL: no window */
void shale_events_forget_window(struct shale_toplevel *toplevel); /* before its memory is freed */

bool shale_syncobj_output_allowed(struct shale_server *server, struct wlr_output *output);
bool shale_syncobj_init(struct shale_server *server);
void shale_syncobj_finish(struct shale_server *server);
void shale_syncobj_track_scene(struct shale_server *server);
/* Compositor effects implemented against unmodified SceneFX public APIs. */
void shale_scene_buffer_set_opacity(struct wlr_scene_buffer *buffer, float opacity);
struct wlr_box shale_scene_buffer_get_corner_clip(struct wlr_scene_buffer *buffer);
void shale_scene_buffer_set_corner_clip(struct wlr_scene_buffer *buffer, const struct wlr_box *clip,
					struct fx_corner_radii corners);
bool shale_scene_buffer_kept(struct wlr_scene_buffer *buffer);
void shale_scene_buffer_restore_clip(struct wlr_scene_buffer *buffer);
void shale_scene_buffer_unclip_point(struct wlr_scene_buffer *buffer, struct shale_dpoint *point);
void shale_scene_buffer_copy_buffer(struct wlr_scene_buffer *copy, struct wlr_scene_buffer *source);

bool shale_pacing_init(struct shale_server *server);
void shale_pacing_finish(struct shale_server *server);
void shale_pacing_latched(struct shale_server *server, struct wlr_output *output);
bool shale_pacing_waits(struct shale_server *server, struct wlr_surface *surface);
/* The Overview closed: what waited for it goes on. */
void shale_pacing_wake(struct shale_server *server);
/* A surface that is on no screen was shown in another way. */
void shale_pacing_shown(struct shale_server *server, struct wlr_surface *surface);

bool shale_dnd_init(struct shale_server *server);
void shale_dnd_finish(struct shale_server *server);
void shale_dnd_update(struct shale_server *server);
void shale_drag_cancel(struct wlr_drag *drag);
bool shale_dnd_cancel(struct shale_server *server); /* true: there was a drag */
bool shale_dnd_touch_motion(struct shale_server *server, uint32_t time, struct shale_dpoint pos,
			    int32_t id);

struct wlr_data_source;
bool shale_toplevel_drag_init(struct shale_server *server);
void shale_toplevel_drag_finish(struct shale_server *server);
void shale_toplevel_drag_update(struct shale_server *server);
bool shale_toplevel_drag_selection_allowed(struct shale_server *server,
					   struct wlr_data_source *source);

bool shale_dnd_attach_seat(struct shale_server *server, struct wlr_seat *seat,
			   struct wlr_cursor *cursor);
void shale_dnd_detach_seat(struct shale_server *server, struct wlr_seat *seat);
void shale_dnd_position_for_seat(struct shale_server *server, struct wlr_seat *seat, double *x,
				 double *y);
struct wlr_scene_node *shale_dnd_scene_at_for_seat(struct shale_server *server,
						   struct wlr_seat *seat, double lx, double ly,
						   double *sx, double *sy);
struct wlr_drag;
void shale_toplevel_drag_started(struct shale_server *server, struct wlr_drag *drag);
void shale_toplevel_drag_drop(struct shale_server *server, struct wlr_drag *drag);
struct wlr_scene_tree *shale_toplevel_drag_tree(struct shale_server *server, struct wlr_seat *seat);
struct shale_toplevel *shale_desktop_toplevel_at_for_seat(struct shale_server *server,
							  struct wlr_seat *seat, double lx,
							  double ly, struct wlr_surface **surface,
							  double *sx, double *sy);

bool shale_transient_seats_init(struct shale_server *server);
void shale_transient_seats_finish(struct shale_server *server);
void shale_transient_seats_reconfigure(struct shale_server *server);
/* Moves the cursors to the new server->cursor_mgr; call it before the old one is freed. */
void shale_transient_seats_cursor_configure(struct shale_server *server);
bool shale_transient_seats_update(struct shale_server *server); /* true: one lost its focus */
bool shale_transient_seats_focuses(struct shale_server *server, struct shale_toplevel *toplevel);
struct wlr_input_device;
bool shale_transient_seats_add_device(struct shale_server *server, struct wlr_seat *seat,
				      struct wlr_input_device *device, struct wlr_output *output);
void shale_protocols_relative_motion_for_seat(struct shale_server *server, struct wlr_seat *seat,
					      uint32_t time, double dx, double dy, double raw_dx,
					      double raw_dy);
void shale_text_input_refresh(struct shale_server *server);

bool shale_input_reconfigure(struct shale_server *server);
void shale_input_configure_devices(struct shale_server *server);
/* The factor for what this pointer scrolls (input.scroll_speed). */
double shale_input_scroll_speed(struct shale_server *server, const struct wlr_pointer *pointer);
void shale_input_apply_startup_numlock(struct shale_server *server);
void shale_input_update_capabilities(struct shale_server *server);

void shale_input_note_user_action(struct shale_server *server);
/* Report seat input to idle-notify clients and shale's idle stages. */
void shale_input_activity(struct shale_server *server, struct wlr_seat *seat);
/* What a window gets that asks for the focus. */
enum shale_activation { SHALE_ACTIVATION_OFF, SHALE_ACTIVATION_URGENT, SHALE_ACTIVATION_FOCUS };
enum shale_activation shale_toplevel_find_activation(struct shale_toplevel *toplevel, bool allowed);
void shale_toplevel_apply_activation(struct shale_toplevel *toplevel,
				     enum shale_activation activation, const char *reason);
bool shale_toplevel_activate_visible(struct shale_toplevel *toplevel);

bool shale_session_import_environment(void);
void shale_session_start(void);

void shale_toplevel_set_maximized(struct shale_toplevel *toplevel, bool maximized);
void shale_toplevel_request_maximized(struct shale_toplevel *toplevel, bool maximized);
void shale_toplevel_set_minimized(struct shale_toplevel *toplevel, bool minimized);
bool shale_toplevel_update_window_state(struct shale_toplevel *toplevel);
void shale_toplevel_demand(struct shale_toplevel *toplevel, int change);
void shale_toplevel_request_fullscreen(struct shale_toplevel *toplevel, bool enabled,
				       struct wlr_output *output);
/* Tell the client, the bars and the popups what changed. The events module calls them at the end of
 * a turn for what was marked. True: something was behind. */
bool shale_toplevel_sync(struct shale_toplevel *toplevel);
bool shale_popups_sync(struct shale_server *server);
void shale_popup_unconstrain(struct shale_server *server, struct wlr_xdg_popup *popup);

bool shale_layer_focus_exclusive(struct shale_server *server);
bool shale_layer_defer_activation(struct shale_toplevel *toplevel);
/* The user asked for another desktop or monitor: when the exclusive layer lets go, a window of that
 * one gets the focus. */
void shale_layer_forget_focus(struct shale_server *server);
bool shale_layer_focus_surface(struct shale_server *server, struct wlr_surface *surface);

#endif /* SHALE_H */
