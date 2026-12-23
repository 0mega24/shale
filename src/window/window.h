// SPDX-License-Identifier: BSD-2-Clause
#ifndef SHALE_WINDOW_WINDOW_H
#define SHALE_WINDOW_WINDOW_H

#include <wlr/types/wlr_xdg_shell.h>

#include "config/config.h"

#include "core/model.h"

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

enum shale_subspace_layout {
	SUBSPACE_TILED,
	SUBSPACE_MONOCLE,
};

/* The coloured frame on a place that takes the next window. */
struct shale_feedback {
	struct wlr_scene_rect *fill;
	struct wlr_scene_rect *edge[4];	  /* north, south, west, east */
	struct wlr_scene_rect *corner[4]; /* nw, ne, se, sw */
};

/* The preselected space of a cell. Both nodes are NULL in the overlay mode. */
struct shale_presel {
	struct shale_node *space; /* an empty cell that core does not have */
	struct shale_node *split; /* the parent of the space and of the cell */
	struct shale_feedback feedback;
};

/* A copy of a cell or a split of core, which shale_tree_sync writes. A window that floats keeps its
 * node, but outside the tree. */
struct shale_node {
	uint32_t id;
	shale_id core_node; /* a space and its split have the cell that they belong to */
	struct shale_subspace *subspace; /* NULL out of the tree */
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
	struct shale_node *space_of; /* of a preselected space: the cell that keeps it */
};

/* A floating window lives outside the BSP tree but remains owned by one
 * subspace for visibility and focus management. */
struct shale_floating_entry {
	struct shale_toplevel *toplevel;
	struct shale_subspace *subspace;
	struct wl_list link;

	struct wlr_box placed; /* what core said last. Another box is from the user or the client */
	struct wlr_box placed_on; /* where its monitor was then */
	bool waits;		  /* its monitor was away since then */
	shale_id visits; /* the shown subspace that a sticky window of a hidden one is in */
};

struct shale_floating {
	struct wl_list entries; /* shale_floating_entry.link */
};

/* The live object of a subspace in core. shale_tree_sync writes the layout, the root and the focus,
 * and src/window/placement.c the second part. */
struct shale_subspace {
	uint32_t id;
	char name[64];
	enum shale_subspace_layout layout;
	struct shale_node *root;
	struct shale_node *focus;

	struct wl_list line; /* server->subspaces, in the order of the config */
	shale_id core_subspace;
	uint32_t order;
	struct shale_monitor *home; /* the one that it goes back to, or NULL */
	struct shale_monitor *monitor, *came_from;
	struct shale_subspace *prev;
	struct shale_subspace *next;
	bool beside;	     /* shown next to monitor->subspace: both are of one workspace */
	bool drawn;	     /* its windows are visible */
	struct wlr_box area; /* its part of the monitor, or empty: all of it */
};

/* One subspace, from a workspace() line of the config. */
struct shale_subspace_line {
	char workspace[SHALE_NAME_SIZE];

	/* Names, ports or identities, best first, or "any". The rest is empty. */
	char monitors[SHALE_PREFERENCES_MAX][SHALE_MONITOR_IDENTITY_SIZE];

	bool each_external; /* one for each external monitor that no line names */
	uint32_t key;	    /* set by shale_placement_set_lines */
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

	/* The last xdg parent, and the count of user_actions when the client took it away. */
	struct {
		uint32_t id, lost;
	} parent;

	struct shale_floating_entry *floating_entry;

	enum shale_node_state state; /* these five last from the map to the unmap */
	enum shale_layer layer;
	unsigned int flags;	    /* enum shale_node_flag bitmask */
	bool fullscreen_from_tiled; /* and whether that is its place in the tree */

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

	/* The window moves with its workspace in a swipe, so far to the right of its place. One
	 * that comes in is hidden for all but the picture. */
	struct {
		int x;
		bool active, comes_in;
	} slide;

	struct shale_curve animation_curve_override;
	struct shale_rule_effects rule_effects;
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

/* A Wayland message is at most 4096 bytes and libwayland disconnects a client that would get a
 * longer one. X11 titles have no limit, so foreign-toplevel events carry at most 2048 bytes (room
 * for the event header), cut at a UTF-8 character start. IPC keeps the full string. */
#define SHALE_PROTOCOL_STRING_MAX 2048

#define BORDER_WIDTH 2

/* A number of px, or a part of the room there is. */
struct shale_length {
	int value;
	bool percent;
};

/* What a window gets that asks for the focus. */
enum shale_activation { SHALE_ACTIVATION_OFF, SHALE_ACTIVATION_URGENT, SHALE_ACTIVATION_FOCUS };

/* content.c */
/* Call after the window moved or changed its size. In an animation the lookup waits for the end. */
void shale_pointer_geometry_changed(struct shale_toplevel *toplevel);
bool shale_toplevel_scale_animating(const struct shale_toplevel *toplevel);
/* Whether the window will have the point, but still moves or its client has not drawn its size. */
bool shale_toplevel_settles_at(struct shale_toplevel *top, double x, double y);
/* Whether an animation moves the window and its content covers the point at the end. */
bool shale_toplevel_slides_to(struct shale_toplevel *top, double x, double y);
/* The surface point at x, y once the window has drawn its size. */
struct shale_dpoint shale_toplevel_rest_point(struct shale_toplevel *top, double x, double y);
void shale_toplevel_place_content(struct shale_toplevel *toplevel, struct wlr_box content);
void shale_toplevel_sync_content(struct shale_toplevel *toplevel, int dest_w, int dest_h,
				 bool keep_pad);

/* map.c */
void shale_toplevel_map(struct shale_toplevel *toplevel);
/* Takes the window out of the layout; the close animation starts from its last picture. */
void shale_toplevel_unmap(struct shale_toplevel *toplevel);
void shale_toplevel_scene_destroy(struct shale_toplevel *toplevel);
void shale_toplevel_capture_destroy(struct shale_toplevel *toplevel);
void shale_toplevel_request_attention(struct shale_toplevel *top, const char *reason);
bool shale_toplevel_has_fixed_size(struct shale_toplevel *toplevel);
enum shale_activation shale_toplevel_find_activation(struct shale_toplevel *toplevel, bool allowed);
void shale_toplevel_apply_activation(struct shale_toplevel *toplevel,
				     enum shale_activation activation, const char *reason);
bool shale_toplevel_activate_visible(struct shale_toplevel *toplevel);
bool shale_toplevel_rule_bool(struct shale_server *server, struct shale_toplevel *toplevel,
			      const char *key, bool *out);
bool shale_toplevel_geometry_size(struct shale_toplevel *toplevel, struct shale_isize *size);
void shale_toplevel_apply_requested_fullscreen(struct shale_toplevel *toplevel);
void shale_toplevel_ask_dialog_size(struct shale_toplevel *toplevel);
void shale_toplevel_configure_first(struct shale_toplevel *toplevel);
void shale_toplevel_unmanage(struct shale_toplevel *toplevel);

/* model_check.c */
/* Log the first broken monitor, subspace, node or window link and return false. */
bool shale_model_check(struct shale_server *server);

/* placement.c */
void shale_placement_init(struct shale_server *server);
/* Frees the monitors and subspaces, but no window or tree. */
void shale_placement_finish(struct shale_server *server);
/* The lines of the config, or none: then the workspaces 1 to 9 and 0 are for any monitor. The next
 * shale_placement_update applies them. */
void shale_placement_set_lines(struct shale_server *server, const struct shale_subspace_line *lines,
			       size_t count);
/* Both give the same subspace, which keeps its windows on a reload. */
bool shale_subspace_line_same(const struct shale_subspace_line *a,
			      const struct shale_subspace_line *b);
bool shale_placement_has_line(const struct shale_server *server, const char *workspace);
/* The monitor for an output with the identity, connector and box of `seen`: its old one, or new. */
struct shale_monitor *shale_placement_connect(struct shale_server *server,
					      struct shale_monitor *seen);
/* Before a change of its subspace or its state: core keeps the box that a floating window has. */
void shale_placement_tell(struct shale_toplevel *toplevel);
/* After it: the window takes the box that core gives it there. */
void shale_placement_place(struct shale_toplevel *toplevel);
struct wlr_box shale_placement_box(const struct shale_toplevel *toplevel);
/* Core gave this box to a floating window, or took it. */
void shale_placement_note(struct shale_toplevel *toplevel, struct wlr_box box);
/* The same as shale_placement_tell for a window that goes to d, or stays there. */
void shale_placement_tell_on(struct shale_toplevel *toplevel, struct shale_subspace *d);
/* Core gets a new tiled window. False: it floats, because no cell has room for two. */
bool shale_placement_open_window(struct shale_toplevel *toplevel, struct shale_subspace *d);
void shale_placement_close_window(struct shale_toplevel *toplevel);
/* NULL for no window or an old id. */
struct shale_toplevel *shale_placement_window(const struct shale_server *server, shale_id id);
struct shale_monitor *shale_placement_monitor(struct shale_server *server, shale_id core_monitor);
struct wlr_box shale_placement_node_box(const struct shale_server *server, shale_id node);
/* A pseudo-tiled window has its own size, in the middle of its cell. */
struct wlr_box shale_placement_fit(struct shale_toplevel *toplevel, struct wlr_box cell);
void shale_placement_move_monitor(struct shale_server *server, struct shale_monitor *m,
				  struct wlr_box rect);
void shale_placement_disconnect(struct shale_server *server, struct shale_monitor *m);
/* After a change of the lines, or of the names or places of monitors. */
void shale_placement_update(struct shale_server *server);
/* False: there is no such workspace. */
bool shale_placement_show_workspace(struct shale_server *server, const char *name);
/* The subspace of the workspace on the focused monitor, else on another one, else a parked one. */
struct shale_subspace *shale_placement_find(struct shale_server *server, const char *name);
/* Nobody used it so far, so it is on no monitor, and opens on the focused one. */
bool shale_placement_is_unopened(const struct shale_server *server, const struct shale_subspace *d);
/* Before a window goes to d: an unopened one opens, but no monitor shows it yet. */
void shale_placement_open(struct shale_server *server, struct shale_subspace *d);
uint32_t shale_subspace_workspace(const struct shale_server *server,
				  const struct shale_subspace *d);
/* The subspace for a new window on m. A blank one opens a workspace that no monitor shows. */
struct shale_subspace *shale_placement_open_blank(struct shale_server *server,
						  struct shale_monitor *m);
/* d, or for monitor->blank a workspace that opens there. */
struct shale_subspace *shale_placement_target(struct shale_server *server,
					      struct shale_subspace *d);
/* Before a layout: core gets the free part of m and the settings of its subspaces, and those that m
 * shows side by side get their part of it. */
void shale_placement_measure(struct shale_server *server, struct shale_monitor *m);
/* The ones that had the focus before, or NULL. */
struct shale_monitor *shale_placement_last_monitor(struct shale_server *server);
struct shale_subspace *shale_placement_last_subspace(struct shale_server *server);
/* The monitor and the subspace that have the focus in core. NULL: no monitor has an output. */
struct shale_monitor *shale_placement_focused(struct shale_server *server);
struct shale_subspace *shale_placement_focused_subspace(struct shale_server *server);
/* Core gives the focus to it, and it shows. The keyboard comes after that, in focus.c. */
void shale_placement_focus_subspace(struct shale_server *server, struct shale_subspace *d);
void shale_placement_focus_window(struct shale_toplevel *toplevel);
void shale_placement_tell_parent(struct shale_toplevel *toplevel);
/* A new window, or one that leaves its subspace, is in the scratchpad now. */
void shale_placement_make_scratch(struct shale_toplevel *toplevel);
bool shale_placement_is_scratch(const struct shale_toplevel *toplevel);
/* Core shows it on a monitor. Another window can cover it. */
bool shale_placement_is_visible(const struct shale_toplevel *toplevel);
bool shale_placement_check(struct shale_server *server);

/* popup.c */
bool shale_popups_sync(struct shale_server *server);
void shale_popup_unconstrain(struct shale_server *server, struct wlr_xdg_popup *popup);
void shale_popup_handle_new(struct wl_listener *listener, void *data);

/* rule.c */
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

/* scratchpad.c */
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
/* After each change of the focus: a scratchpad window is drawn exactly while core shows it. */
void shale_scratchpad_update(struct shale_server *server);
/* After each change of the layout: one that is drawn is where it belongs on the focused monitor. */
void shale_scratchpad_place(struct shale_server *server);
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

/* toplevel.c */
struct wlr_surface *shale_toplevel_surface(struct shale_toplevel *toplevel);
const char *shale_toplevel_app_id(struct shale_toplevel *toplevel);
const char *shale_toplevel_instance(struct shale_toplevel *toplevel);
const char *shale_toplevel_title(struct shale_toplevel *toplevel);
void shale_toplevel_set_size(struct shale_toplevel *toplevel, int width, int height);
void shale_toplevel_set_activated(struct shale_toplevel *toplevel, bool activated);
void shale_toplevel_set_fullscreen(struct shale_toplevel *toplevel, bool fullscreen);
bool shale_toplevel_close(struct shale_toplevel *toplevel); /* false: it is locked */
void shale_toplevel_kill(struct shale_toplevel *toplevel);
bool shale_toplevel_hiding(struct shale_toplevel *toplevel);
void shale_toplevel_set_visible(struct shale_toplevel *toplevel, bool visible);
/* On the monitor now, also while the animation of its hide runs. */
bool shale_toplevel_is_visible(const struct shale_toplevel *toplevel);
/* Shows or hides the window in the scene at once, without an animation. */
void shale_toplevel_set_enabled(struct shale_toplevel *toplevel, bool enabled);
/* Tell the client, the bars and the popups what changed. The events module calls them at the end of
 * a turn for what was marked. True: something was behind. */
bool shale_toplevel_sync(struct shale_toplevel *toplevel);
void shale_toplevel_cancel_close_timeout(struct shale_toplevel *toplevel);

/* tree.c: what the user does with tiled windows. Core decides, and the rest follows. */
bool shale_is_leaf(const struct shale_node *n);
struct shale_node *shale_first_extrema(struct shale_node *n);
struct shale_node *shale_second_extrema(struct shale_node *n);
struct shale_node *shale_next_leaf(struct shale_node *n, const struct shale_node *r);
struct shale_node *shale_prev_leaf(struct shale_node *n, const struct shale_node *r);
enum shale_direction shale_direction_of(enum shale_dir dir);
void shale_tree_insert_toplevel(struct shale_server *server, struct shale_toplevel *toplevel);
/* The content box that the window would get in the tree of d now. */
struct wlr_box shale_tree_next_box(struct shale_server *server, struct shale_toplevel *toplevel,
				   struct shale_subspace *d);
void shale_tree_insert_toplevel_on_subspace(struct shale_server *server,
					    struct shale_toplevel *toplevel,
					    struct shale_subspace *d);
void shale_tree_remove_toplevel(struct shale_server *server, struct shale_toplevel *toplevel);
struct shale_node *shale_tree_find_node(struct shale_server *server, uint32_t id);
/* NULL for a window out of the tree. */
struct shale_subspace *shale_node_owning_subspace(struct shale_server *server,
						  struct shale_node *n);
void shale_tree_for_each_leaf(struct shale_node *root, void (*fn)(struct shale_node *n, void *data),
			      void *data);
double shale_tree_leaf_area(struct shale_node *n);
/* A floating window goes into the tree of its own subspace, any other of the focused one. */
bool shale_tree_reattach_toplevel(struct shale_server *server, struct shale_toplevel *toplevel);
/* An empty cell counts as tiled. */
bool shale_node_is_tiled(const struct shale_node *n);
/* A window is drawn when a monitor shows its subspace and it has no hidden flag. */
bool shale_node_drawn(const struct shale_subspace *d, const struct shale_node *n);
bool shale_tree_reattach_toplevel_on_subspace(struct shale_server *server,
					      struct shale_toplevel *toplevel,
					      struct shale_subspace *subspace);
bool shale_tree_move_toplevel_to_subspace(struct shale_server *server,
					  struct shale_toplevel *toplevel,
					  struct shale_subspace *dest);
bool shale_tree_float_toplevel(struct shale_server *server, struct shale_toplevel *toplevel);
bool shale_tree_add_floating_toplevel_on_subspace(struct shale_server *server,
						  struct shale_toplevel *toplevel,
						  struct shale_subspace *d, struct wlr_box box,
						  bool log_overflow);
void shale_tree_remove_floating_toplevel(struct shale_server *server,
					 struct shale_toplevel *toplevel);
/* An empty cell for the next window, beside the focused one. False: there is no room for two. */
bool shale_tree_insert_receptacle(struct shale_server *server);
/* An empty cell that stays, beside target, or on d beside its focused cell when target is NULL. */
bool shale_tree_insert_void(struct shale_server *server, struct shale_subspace *d,
			    struct shale_node *target);
bool shale_tree_split_leaf_even(struct shale_server *server, enum shale_dir dir,
				struct shale_node *target, int count);
/* Keeps space beside the cell. NULL keeps the side or the ratio that it has. */
void shale_tree_preselect(struct shale_server *server, struct shale_node *n,
			  const enum shale_dir *dir, const double *ratio);
void shale_tree_set_fullscreen(struct shale_server *server, struct shale_toplevel *toplevel,
			       bool enable);
void shale_tree_set_layer(struct shale_toplevel *toplevel, enum shale_layer layer);
void shale_tree_set_flag(struct shale_toplevel *toplevel, unsigned int bit, bool value);
/* False: no split borders the node on that side. */
bool shale_tree_resize_tiled(struct shale_server *server, enum shale_dir dir, struct shale_node *n,
			     int delta);
void shale_tree_swap_clients(struct shale_server *server, struct shale_node *a,
			     struct shale_node *b);
/* Into the preselected space of target, else on its longer side. False: no room for two. */
bool shale_tree_move_toplevel_next_to(struct shale_server *server, struct shale_toplevel *toplevel,
				      struct shale_node *target);
bool shale_tree_can_move_toplevel_to_edge(struct shale_server *server,
					  struct shale_toplevel *toplevel,
					  struct shale_node *target,
					  enum shale_tiled_drop_zone zone);
/* Pointer-drop semantics shared by drags and IPC: CENTER swaps with the
 * target, an edge zone reinserts beside it on that side. */
bool shale_tree_drop_toplevel(struct shale_server *server, struct shale_toplevel *toplevel,
			      struct shale_node *target, enum shale_tiled_drop_zone zone);
/* Keyboard move: drop onto the neighbour's facing edge (swap when that order
 * already holds), else cross to the adjacent monitor's subspace. */
bool shale_tree_move_toplevel_dir(struct shale_server *server, struct shale_toplevel *toplevel,
				  enum shale_dir dir);
/* Where pointer travel in `dir` would land: the nearest tiled window on this monitor, else on the
 * adjacent one. An empty adjacent subspace is returned through `empty` with a NULL result. */
struct shale_node *shale_tree_drop_target_toward(struct shale_server *server,
						 struct shale_toplevel *toplevel,
						 enum shale_dir dir, struct shale_subspace **empty);
/* From a color of the config to one for a scene rect, which is premultiplied. Once for a color. */
void scene_rect_color_apply_opacity(float color[4], double opacity);
double subspace_effective_opacity(struct shale_server *server, struct shale_subspace *d);

/* tree_copy.c */
/* After a change of core: the nodes and the links are those of core. */
void shale_tree_sync(struct shale_server *server);
void shale_tree_finish(struct shale_server *server);
/* For shale_model_check. */
bool shale_tree_is_synced(struct shale_server *server, const struct shale_subspace *d);
struct shale_node *shale_make_node(struct shale_server *server);
void shale_tree_free_node(struct shale_node *n);

/* tree_floating.c */
void shale_toplevel_apply_outer_box(struct shale_toplevel *toplevel, struct wlr_box box);
void shale_toplevel_apply_outer_box_immediate(struct shale_toplevel *toplevel, struct wlr_box box);
/* The border has another width: the content makes room for it. */
void shale_toplevel_apply_border_width(struct shale_toplevel *toplevel);
void shale_floating_update_subspace(struct shale_toplevel *toplevel);
bool shale_size_parse(const char *text, struct shale_length size[2]);
bool shale_position_parse(const char *text, struct shale_length position[2]);
bool shale_rule_get_size(struct shale_toplevel *toplevel, struct shale_length size[2]);
bool shale_rule_get_position(struct shale_toplevel *toplevel, struct shale_length position[2]);
/* The box of a window that floats or is a scratchpad, after its rules. No rule: as it is. */
struct wlr_box shale_rule_place(struct shale_toplevel *toplevel, struct wlr_box box,
				struct wlr_box bounds);
struct wlr_box fit_box_to_bounds(struct wlr_box box, struct wlr_box bounds);
struct wlr_box default_floating_box(struct shale_server *server, struct shale_toplevel *toplevel,
				    struct shale_subspace *d);

/* tree_layout.c */
/* Every monitor, for a global change. A change of one node or subspace takes the ones below. */
void shale_tree_relayout(struct shale_server *server);
void shale_tree_relayout_monitor(struct shale_server *server, struct shale_monitor *m);
void shale_tree_relayout_node(struct shale_server *server, struct shale_node *n);
void shale_scene_restack(struct shale_server *server);
/* The fullscreen window in front of toplevel on its subspace, or NULL. */
struct shale_toplevel *shale_toplevel_covered_by(struct shale_server *server,
						 struct shale_toplevel *toplevel);
/* A box of core in d with its gaps. `area` is the box of the whole subspace. */
struct wlr_box shale_layout_cell(struct shale_server *server, struct shale_subspace *d,
				 struct wlr_box area, struct wlr_box box);
void shale_subspace_feedback_set_visible(struct shale_subspace *d, bool visible);
/* Draws feedback in box, on top, and shows it when d is on the monitor. */
void shale_feedback_draw(struct shale_server *server, struct shale_subspace *d,
			 struct shale_feedback *feedback, struct wlr_box box);
/* The window that it is a dialog of, or NULL. */
struct shale_toplevel *shale_toplevel_parent(const struct shale_toplevel *toplevel);
/* Whether toplevel is top, or a dialog of it, or a dialog of a dialog of it. NULL is not. */
bool shale_toplevel_in_family_of(struct shale_toplevel *toplevel, struct shale_toplevel *top);

/* window_state.c */
/* The subspace of a floating or tiled window; NULL for one in the scratchpad. */
struct shale_subspace *shale_toplevel_subspace(struct shale_toplevel *toplevel);
void shale_toplevel_set_maximized(struct shale_toplevel *toplevel, bool maximized);
void shale_toplevel_request_maximized(struct shale_toplevel *toplevel, bool maximized);
void shale_toplevel_set_minimized(struct shale_toplevel *toplevel, bool minimized);
bool shale_toplevel_update_window_state(struct shale_toplevel *toplevel);
void shale_toplevel_demand(struct shale_toplevel *toplevel, int change);
void shale_toplevel_request_fullscreen(struct shale_toplevel *toplevel, bool enabled,
				       struct wlr_output *output);

/* xdg_toplevel.c */
void shale_surface_init(struct shale_server *server);
void shale_surface_finish(struct shale_server *server);

/* xwayland.c */
bool shale_xwayland_update(struct shale_server *server);
void shale_xwayland_set_root_cursor(struct shale_server *server);
void shale_xwayland_finish(struct shale_server *server);
struct xcb_connection_t;
/* False: the socket is full, and nothing is sent. */
bool shale_xwayland_send_wake(struct shale_server *server, struct xcb_connection_t *connection);

/* xwayland_hold.c */
void shale_xwayland_hold_press(struct shale_server *server);
void shale_xwayland_end_hold(struct shale_server *server);

/* xwayland_order.c */
/* In the coordinates of the layout. */
void shale_xwayland_configure(struct shale_toplevel *top, int x, int y, int width, int height);
/* In X coordinates. */
void shale_xwayland_configure_surface(struct shale_server *server,
				      struct wlr_xwayland_surface *surface, int x, int y, int width,
				      int height);
/* Call after a change of the window order or of which windows show. When the current event is done,
 * X gets the order of the scene; nothing is sent when it has it. */
void shale_xwayland_restack(struct shale_server *server);
/* data: the server. An idle event calls it. */
void shale_xwayland_restack_now(void *data);
/* Whether X may not have done a move or restack yet. */
bool shale_xwayland_behind(struct shale_server *server);

/* xwayland_surface.c */
bool shale_xwayland_wants_focus(struct shale_toplevel *top);
void shale_xwayland_set_activated(struct shale_toplevel *top, bool activated);
void shale_xwayland_reconfigure_decorations(struct shale_toplevel *top);
void shale_xwayland_constrain_size(struct shale_toplevel *top, struct wlr_box *box);
void shale_xwayland_frame_extents(struct shale_toplevel *top, int border);
void shale_xwayland_new_surface(struct wl_listener *listener, void *data);

#endif /* SHALE_WINDOW_WINDOW_H */
