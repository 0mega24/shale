// SPDX-License-Identifier: BSD-2-Clause
#ifndef SHALE_WINDOW_WINDOW_H
#define SHALE_WINDOW_WINDOW_H

#include <wlr/types/wlr_xdg_shell.h>
#include <wlr/util/addon.h>

#include "config/config.h"

#include "core/model.h"
#include "render/fx/scene.h"

/* The sides are those of enum shale_direction, one higher. */
enum shale_tiled_drop_zone {
	SHALE_DROP_CENTER,
	SHALE_DROP_NORTH = 1 + SHALE_NORTH,
	SHALE_DROP_EAST = 1 + SHALE_EAST,
	SHALE_DROP_SOUTH = 1 + SHALE_SOUTH,
	SHALE_DROP_WEST = 1 + SHALE_WEST,
	SHALE_DROP_TABS, /* into the row of tabs */
};
#define SHALE_DROP_ZONES 6

enum shale_level {
	SHALE_LEVEL_BELOW,
	SHALE_LEVEL_NORMAL,
	SHALE_LEVEL_ABOVE,
};

enum shale_window_flag {
	SHALE_WINDOW_FLAG_MINIMIZED = 1 << 0,
	SHALE_WINDOW_FLAG_STICKY = 1 << 1,
	SHALE_WINDOW_FLAG_PROTECTED = 1 << 2,
	SHALE_WINDOW_FLAG_MARKED = 1 << 3,
	SHALE_WINDOW_FLAG_URGENT = 1 << 4,
	SHALE_WINDOW_FLAG_BORDERLESS = 1 << 5,
};

/* The coloured frame on a place that takes the next window: an empty cell that waits for it, or a
 * preselected space. */
struct shale_feedback {
	shale_id id; /* of the empty cell, or of the space */
	struct wlr_scene_rect *fill;
	struct wlr_scene_rect *edge[4];	  /* north, south, west, east */
	struct wlr_scene_rect *corner[4]; /* nw, ne, se, sw */
	struct wl_list link;		  /* server->feedbacks */
};

/* One subspace, from a workspace() line of the config. */
struct shale_subspace_line {
	char workspace[SHALE_NAME_SIZE];

	/* Names, connectors or identities, best first, or "any". The rest is empty. */
	char monitors[SHALE_PREFERENCES_MAX][SHALE_MONITOR_IDENTITY_SIZE];

	bool each_external; /* one for each external monitor that no line names */
	uint32_t key;	    /* set by shale_placement_set_lines */
};

struct shale_scratchpad {
	struct wl_list windows; /* shale_toplevel.scratchpad_link, the newest one first */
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
	double dim_unfocused;
	int corner_radius;
	bool opacity_set, dim_unfocused_set, corner_radius_set;
	bool blur;
	bool blur_xray, blur_xray_set;
	bool blur_ignore_transparent, blur_ignore_transparent_set;
	struct fx_paint border_color[SHALE_BORDER_COLORS]; /* no color: this state shows none */
	bool border_color_set[SHALE_BORDER_COLORS];
};

/* What a picture of the monitor shows in place of a window: the rule option capture. */
enum shale_privacy {
	SHALE_PRIVATE_NO,
	SHALE_PRIVATE_HIDE,  /* what is behind it */
	SHALE_PRIVATE_BLACK, /* black; the strictest */
};

/* For a copy of a window outside its own tree. */
struct shale_private_mark {
	struct wlr_addon addon;
	enum shale_privacy privacy;
};

/* What the border and the event stream tell beside the flags. */
enum shale_shown_state {
	SHALE_SHOWN_RECORDING = 1 << 0,
	SHALE_SHOWN_PRIVATE = 1 << 1,
	SHALE_SHOWN_KEYBOARD_GRABBED = 1 << 2,
	SHALE_SHOWN_MAXIMIZED = 1 << 3,
	SHALE_SHOWN_KEEPS_AWAKE = 1 << 4,
	SHALE_SHOWN_MONITOR_FOCUSED = 1 << 5,
	SHALE_SHOWN_UNRESPONSIVE = 1 << 6,
};

/* A number of px, or a part of the room there is. */
struct shale_length {
	int value;
	bool percent;
};

struct shale_toplevel {
	struct wlr_xdg_toplevel_icon_v1 *icon;
	struct wl_list capture_link;
	struct shale_server *server;
	shale_id id; /* in core, from the map to the unmap; 0 = it is not mapped */
	bool events_marked;
	struct wlr_box box; /* what is drawn, with the border. Core has the one it should have */
	struct wl_list scratchpad_link; /* server->scratchpad.windows, while it is in there */
	shale_id scratchpad_focus;	/* in there: which of its family had the keyboard last */
	shale_id scratchpad_monitor;	/* where it shows, or did last */
	shale_id hidden_with; /* a dialog: the id of its hidden scratchpad window; 0 = none */

	/* The last xdg parent, and the count of user_actions when the client took it away. */
	struct {
		shale_id id;
		uint32_t lost;
	} parent;

	enum shale_level level; /* these two last from the map to the unmap */
	unsigned int flags;	/* enum shale_window_flag, but core has hidden and sticky */

	struct wlr_xdg_toplevel *xdg_toplevel;
	struct wlr_xwayland_surface *xwayland_surface;
	struct wlr_foreign_toplevel_handle_v1 *foreign_handle;
	struct wlr_ext_foreign_toplevel_handle_v1 *ext_foreign_handle;
	struct wlr_scene_tree *scene_tree;
	struct wlr_scene_tree *content_tree;
	struct shale_close_snapshot *old_picture[2]; /* right of it and below; one: over it */

	/* A compositor-decoration-free scene used exclusively for portal window
	 * capture. Keeping it separate from scene_tree prevents overlapping
	 * windows and shell surfaces from leaking into a toplevel capture. */
	struct wlr_scene *image_capture_scene;

	enum shale_privacy privacy;
	struct wlr_scene_tree *image_capture_tree;
	struct wlr_ext_image_capture_source_v1 *image_capture_source;
	struct fx_blur *blur;
	struct fx_shadow *shadow;
	struct wlr_scene_rect *backdrop;	 /* black, around a small fullscreen client */
	struct wlr_scene_rect *border[4];	 /* north, south, west, east */
	struct wlr_scene_rect *border_corner[4]; /* nw, ne, se, sw */
	struct wlr_scene_rect *dim_overlay;
	struct shale_border_paint border_paint, dim_paint;
	int tabs_height; /* of the row in its cell, above its box */
	struct wlr_scene_tree *tab_row;

	/* Reconciled from the backdrop before rendering. */
	struct shale_blur_stats blur_stats;

	struct shale_animation_state anim;

	/* The window moves with its workspace in a swipe, so far to the right of its place and
	 * below it. One that comes in is hidden for all but the picture, and after a command one
	 * that leaves. */
	struct {
		int x, y;
		bool active, comes_in;
		int from, way;	  /* after a command: x at the start, and what comes to it */
		bool seen, moved; /* before the command: it was in the picture, in a slide */
		shale_id monitor; /* where that place is */

		/* The monitor that the column leaves with the workspace, while its row stays on
		 * another one. 0 once it is hidden, or in view again. */
		shale_id leaves;
	} slide;

	struct shale_rule_effects rule_effects;
	int demand; /* who asks for frames while it is hidden: recordings, Overview cards */

	char *overrides; /* KEY=VALUE with a space between them, NULL for none */

	/* The profile stays outside of the scratchpad, so the window keeps its key. */
	char scratchpad_profile[64];

	struct shale_length scratchpad_place[4]; /* node --place in there, once it is set */
	bool scratchpad_placed;

	pid_t launch; /* the program of a scratchpad whose token it brought; 0 = none */
	bool scratchpad_by_toggle; /* it is one without a rule, also when it maps again */

	char animation_profile_override[64];

	/* Offset of native-size content centered in its box; popups follow it. */
	int content_pad_x, content_pad_y;

	/* The client's geometry and the content box when the content was placed; no box: place it
	 * again at the next commit. */
	struct shale_placed_content {
		struct wlr_box geometry;
		struct shale_isize box;
	} placed;

	/* The count of user_actions then, and of a window that opened in a tile: that tile and its
	 * own box. */
	struct shale_opened {
		struct wlr_box tile, box;
		uint32_t actions;
	} opened;

	int last_bounds_width, last_bounds_height;
	int applied_border_width;
	int last_synced_content_w;
	int last_synced_content_h;

	/* The size that the client drew when it answered a configure, and the one asked for. */
	struct shale_answer {
		uint32_t serial;
		struct shale_isize size, asked;
	} answer;

	/* The box that it was given last, and that its client is asked to fill. A client can draw
	 * less, as a terminal with its cells: then `box` is the part that it fills. */
	struct wlr_box given;

	/* What the client drew for the largest size that it answered so. The sizes are of the
	 * content. */
	struct {
		struct shale_isize asked, got;
		uint32_t edges; /* that the last resize of the user moves: the others stay */
		bool cells;	/* at rest it filled less than its box, as a terminal */
	} rounded;

	/* A new size that is not on the monitor yet, see resize.c. */
	struct shale_resize {
		bool waits;    /* `box` is new, and the picture stands where it was */
		bool is_new;   /* since this turn */
		bool answers;  /* the others wait for its client, which still has to draw */
		bool answered; /* its client has drawn the size, or the commit is held */
		bool full;     /* its client goes on to commit while one is held */
		bool late;     /* its client was not in time, and has not answered since then */
		uint32_t serial;
	} resize;

	int32_t last_tiled_edges_sent;
	bool blur_automatic_cache;
	bool activation_pending, activation_urgent;
	bool minimized, last_suspended;
	bool told_maximized;	 /* what its client and the taskbars know */
	bool behind;		 /* off, or on the way out, below a maximized tile or another tab */
	bool shrinks;		 /* it was maximized, and is on the way back to its tile */
	bool scrolled_out;	 /* off, or on the way out, because its column is not in view */
	shale_id told_monitor;	 /* the scale and the frames of its client are of this one */
	bool in_row, leaves_row; /* has its place in a row, or moves from there to another one */
	bool has_outer_box;	 /* its picture is at box, or on its way there */
	int filled; /* its picture is, or goes to, 2: fullscreen, 1: maximized, 0: less */
	bool xwayland_frame_extents_set;
	bool changes_role;	   /* it unmaps and maps at once: no close animation */
	bool unresponsive;	   /* its program has not answered a ping */
	unsigned int shown_states; /* enum shale_shown_state, as of the last turn */
	struct wl_listener ping_timeout;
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

/* What a window gets that asks for the focus. */
enum shale_activation { SHALE_ACTIVATION_OFF, SHALE_ACTIVATION_URGENT, SHALE_ACTIVATION_FOCUS };

/* content.c */
/* Call after the window moved or changed its size. In an animation the lookup waits for the end. */
void shale_pointer_geometry_changed(struct shale_toplevel *toplevel);
bool shale_toplevel_scale_animating(const struct shale_toplevel *toplevel);
struct wlr_box shale_toplevel_content_geometry(struct shale_toplevel *toplevel,
					       struct wlr_surface *surface);
/* Whether the client still has to draw at the size that it was told. */
bool shale_toplevel_awaits_size(struct shale_toplevel *toplevel, struct wlr_surface *surface);
/* Whether the window will have the point, but still moves or its client has not drawn its size. */
bool shale_toplevel_settles_at(struct shale_toplevel *top, double x, double y);
/* Whether an animation moves the window and its content covers the point at the end. */
bool shale_toplevel_slides_to(struct shale_toplevel *top, double x, double y);
/* The surface point at x, y once the window has drawn its size. */
struct shale_dpoint shale_toplevel_rest_point(struct shale_toplevel *top, double x, double y);
/* The place stays, and the picture is so far to the right of it. */
void shale_toplevel_set_slide(struct shale_toplevel *toplevel, int x, int y);
bool shale_toplevel_find_limits(const struct shale_toplevel *toplevel, struct wlr_box *limits);
/* Whether the window has this point, but is not drawn there. */
bool shale_toplevel_is_cut_at(const struct shale_toplevel *toplevel, double x, double y);
/* The box of the window without what is cut off; empty: all of it. */
struct wlr_box shale_toplevel_shown_box(const struct shale_toplevel *toplevel);
void shale_toplevel_place_content(struct shale_toplevel *toplevel, struct wlr_box content);
void shale_toplevel_apply_content(struct shale_toplevel *toplevel, int dest_w, int dest_h,
				  bool keep_pad);
/* Before the window moves to this position: it is cut for there. */
void shale_toplevel_apply_content_for(struct shale_toplevel *toplevel, struct shale_ipoint position,
				      int dest_w, int dest_h);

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
/* The monitor of the output: its old one, or a new one. */
shale_id shale_placement_connect(struct shale_server *server, const struct wlr_output *output,
				 struct wlr_box rect);
/* After a command on it: a window outside the tree is drawn where core has it now. */
void shale_placement_place(struct shale_toplevel *toplevel);
struct wlr_box shale_placement_box(const struct shale_toplevel *toplevel);
/* The box of a window that floats, on the monitor where it is. Empty when it never had one. */
struct wlr_box shale_placement_floating_box(struct shale_toplevel *toplevel);
/* A client may ask for any number as its least size. X11 has no larger window than this. */
static inline int shale_least_length(int hint) { return min_int(hint, 32767); }
struct wlr_box shale_placement_limit_size(struct shale_toplevel *toplevel, struct wlr_box box,
					  struct wlr_box bounds);
/* The client drew this for the size that it was asked for last. */
void shale_placement_learn_drawn(struct shale_toplevel *toplevel, struct shale_isize drawn);
/* The part of this box that the client fills. The edges that the user does not move stay. */
struct wlr_box shale_placement_drawn_box(struct shale_toplevel *toplevel, struct wlr_box box);
/* The box that a resize of these edges starts from. Small steps add up, also below a cell of a
 * terminal, until the pointer grabs an edge anew. */
struct wlr_box shale_placement_start_resize(struct shale_toplevel *toplevel, uint32_t edges,
					    bool grab);
/* The box to give a window whose drawn part is to be at this corner. */
struct wlr_box shale_placement_move(const struct shale_toplevel *toplevel, struct wlr_box corner);
/* The user or the client gave a floating window this box. A maximized one keeps the old one. */
void shale_placement_set_box(struct shale_toplevel *toplevel, struct wlr_box box);
/* The client gave it this size, around the same middle. */
void shale_placement_take_size(struct shale_toplevel *toplevel, struct wlr_box box);
/* The box of a window whose client draws this size for it: around its middle, and one that grows is
 * not larger than the subspace. */
struct wlr_box shale_placement_resize(struct shale_toplevel *toplevel, struct wlr_box box,
				      struct shale_isize size);
/* The state of the window in core. NULL: it is not mapped. */
const struct shale_window *shale_toplevel_window(const struct shale_toplevel *toplevel);
/* In the tree or floating now, so not when it is fullscreen. */
bool shale_toplevel_is_tiled(const struct shale_toplevel *toplevel);
bool shale_toplevel_is_floating(const struct shale_toplevel *toplevel);
bool shale_toplevel_is_fullscreen(const struct shale_toplevel *toplevel);
bool shale_toplevel_is_minimized(const struct shale_toplevel *toplevel);
/* It fills the area of its monitor, or will after fullscreen. A tile keeps its place in the tree.
 */
bool shale_toplevel_is_maximized(const struct shale_toplevel *toplevel);
struct shale_half {
	shale_id monitor; /* 0 = none */
	enum shale_direction side;
};
/* It floats, and fills a half of the area of its monitor, or will after fullscreen. */
bool shale_toplevel_is_snapped(const struct shale_toplevel *toplevel);
/* A tile that does not show, because of a maximized one or of another tab of its cell. */
bool shale_toplevel_is_behind(const struct shale_toplevel *toplevel);
/* All enum shale_window_flag of it, also those of core. */
unsigned int shale_toplevel_flags(const struct shale_toplevel *toplevel);
/* In front of the other windows of its layer. */
void shale_toplevel_raise(struct shale_toplevel *toplevel);
/* Core gets a new window. False: it floats, also because no cell has room for two. */
bool shale_placement_open_window(struct shale_toplevel *toplevel, shale_id d,
				 enum shale_window_state state);
void shale_placement_close_window(struct shale_toplevel *toplevel);
/* Where the user sees the window. 0: in the scratchpad, or not managed. */
shale_id shale_toplevel_subspace(const struct shale_toplevel *toplevel);
/* The subspace that has the place where it is. In a row over several monitors that can be another
 * one than its own. */
shale_id shale_toplevel_place(const struct shale_toplevel *toplevel);
/* NULL for no window or an old id. */
struct shale_toplevel *shale_placement_window(const struct shale_server *server, shale_id id);
/* Where the subspace is, or else its home. 0: it has none. */
shale_id shale_subspace_monitor(const struct shale_server *server, shale_id d);
/* That of its workspace. */
const char *shale_subspace_name(const struct shale_server *server, shale_id d);
/* A pseudo-tiled window has its own size, in the middle of its cell. */
struct wlr_box shale_placement_fit(struct shale_toplevel *toplevel, struct wlr_box cell);
void shale_placement_move_monitor(struct shale_server *server, shale_id m, struct wlr_box rect);
void shale_placement_disconnect(struct shale_server *server, shale_id m);
/* After a change of the lines, or of the names or places of monitors. */
void shale_placement_update(struct shale_server *server);
/* After a change of a setting or a layout. Then a window can be on another monitor, or hidden with
 * its subspace, as one row over several monitors is one no more. */
void shale_placement_relayout(struct shale_server *server);
/* After the user changed a monitor that stays, by a command or with a display tool. A reload and a
 * monitor that comes give the focus again, and that joins the canvases too. */
void shale_placement_take_monitors(struct shale_server *server);
/* False: there is no such workspace. */
bool shale_placement_show_workspace(struct shale_server *server, const char *name);
/* The subspace of the workspace on the focused monitor, else on another one, else a parked one. */
shale_id shale_placement_find(struct shale_server *server, const char *name);
/* The workspace after or before the focused one in the order of the config, round the end. NULL:
 * there is no other one. */
const char *shale_workspace_name_beside(struct shale_server *server, bool forward);
/* Nobody used it so far, so it is on no monitor, and opens on the focused one. */
bool shale_placement_is_unopened(const struct shale_server *server, shale_id d);
/* Before a window goes to d: an unopened one opens, but no monitor shows it yet. */
void shale_placement_open(struct shale_server *server, shale_id d);
uint32_t shale_subspace_workspace(const struct shale_server *server, shale_id d);
/* The subspace for a new window on m. A blank one opens a workspace that no monitor shows. */
shale_id shale_placement_open_blank(struct shale_server *server, shale_id m);
/* What bars leave free of m. */
void shale_placement_set_area(struct shale_server *server, shale_id m, struct wlr_box area);
/* Before a layout: core gets the settings of the subspaces of m. */
void shale_placement_measure(struct shale_server *server, shale_id m);
/* The ones that had the focus before, or 0. */
shale_id shale_placement_last_monitor(struct shale_server *server);
shale_id shale_placement_last_subspace(struct shale_server *server);
/* The monitor that has the focus in core. 0: no monitor has an output. */
shale_id shale_placement_focused(struct shale_server *server);
/* Core gives the focus to it, and it shows. The keyboard comes after that, in focus.c. */
void shale_placement_focus_subspace(struct shale_server *server, shale_id d);
/* in_place: a row of columns stays where it is, also when a part of the window is out of view. */
void shale_placement_focus_window(struct shale_toplevel *toplevel, bool in_place);
void shale_placement_tell_parent(struct shale_toplevel *toplevel);
/* A new window, or one that leaves its subspace, is in the scratchpad now. */
void shale_placement_make_scratch(struct shale_toplevel *toplevel);
bool shale_placement_is_scratchpad(const struct shale_toplevel *toplevel);
/* Core shows it on a monitor. Another window can cover it. */
bool shale_placement_is_visible(const struct shale_toplevel *toplevel);

/* ping.c */
void shale_toplevel_ping_init(struct shale_toplevel *toplevel);
void shale_toplevel_ping_finish(struct shale_toplevel *toplevel);
/* The user turns to the window of this surface. NULL, or not of a window: nothing. */
void shale_ping_surface(struct shale_server *server, struct wlr_surface *surface);
void shale_ping_x11_answered(struct shale_server *server, uint32_t window);
/* At the end of a turn. */
void shale_ping_update_logger(struct shale_server *server);
void shale_ping_finish(struct shale_server *server);

/* shown_states.c */
/* At the end of a turn. True: something changed. */
bool shale_shown_states_update(struct shale_server *server);

/* popup.c */
bool shale_popups_update(struct shale_server *server);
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
/* KEY=VALUE for this window alone. It wins over the rules. False: no room for one more. */
bool shale_rule_set_override(struct shale_toplevel *toplevel, const char *option);
/* key NULL: all of them. False: there is none. */
bool shale_rule_clear_override(struct shale_toplevel *toplevel, const char *key);
bool shale_rule_match_layer_option(struct shale_server *server, const char *namespace,
				   const char *key, char *out, size_t out_len);

/* scratchpad.c */
void shale_scratchpad_init(struct shale_server *server);
struct wlr_box shale_scratchpad_box(struct shale_toplevel *toplevel);
/* The client draws this when it is asked for a size: the border fits it. */
void shale_scratchpad_take_answer(struct shale_toplevel *toplevel, struct shale_isize drawn);
/* Whether a toggle started its program, and this is the first window of that. */
bool shale_scratchpad_started(struct shale_toplevel *toplevel);
void shale_scratchpad_add(struct shale_server *server, struct shale_toplevel *toplevel);
/* Before the window maps: whether a toggle gave this token to the program that it started. */
bool shale_scratchpad_take_token(struct shale_toplevel *toplevel, const char *token);
void shale_scratchpad_remove(struct shale_toplevel *toplevel);
void shale_scratchpad_toggle(struct shale_server *server, const char *profile);
void shale_scratchpad_toggle_last(struct shale_server *server);
void shale_scratchpad_hide_all(struct shale_server *server, const char *profile);
void shale_scratchpad_cycle(struct shale_server *server);
/* False: the session is locked. */
bool shale_scratchpad_show(struct shale_toplevel *toplevel);
/* It becomes a window of the subspace. The focus stays where it is, if it is not in this window. */
void shale_scratchpad_take_out(struct shale_toplevel *toplevel, shale_id d);
/* It keeps this place in the scratchpad, on each monitor. */
void shale_scratchpad_set_place(struct shale_toplevel *toplevel,
				const struct shale_length place[4]);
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
/* The one in front goes to the focused subspace. Without one, the focused window goes in. */
bool shale_scratchpad_move(struct shale_server *server, const char *profile, char *err,
			   size_t errlen);

/* subspace.c */
/* Those on m, or that wait for it: first its own ones, then the guests. 0: those that have no
 * monitor to go back to. */
shale_id shale_subspace_next(const struct shale_server *server, shale_id m, shale_id after,
			     bool forward);
/* NOLINTBEGIN(bugprone-macro-parentheses): a declared name */
#define shale_for_each_subspace(d, server, m)                                                      \
	for (shale_id d = shale_subspace_next(server, m, 0, true); (d) != 0;                       \
	     (d) = shale_subspace_next(server, m, d, true))
/* NOLINTEND(bugprone-macro-parentheses) */
shale_id shale_focused_subspace(struct shale_server *server);
/* A monitor shows it now, maybe beside another one. */
bool shale_subspace_shown(const struct shale_server *server, shale_id d);
/* The same for one window: its monitor shows its workspace, but it can be hidden or out of view. */
bool shale_toplevel_workspace_shown(const struct shale_toplevel *toplevel);
/* The next or the previous one of its monitor, or 0. After the last one, and after 0, comes
 * the first one that is not open yet. */
shale_id shale_subspace_neighbour(struct shale_server *server, shale_id d, bool forward);
/* The shown subspace at the point, or 0. */
shale_id shale_subspace_at(struct shale_server *server, double lx, double ly);
struct wlr_box shale_subspace_layout_rect(const struct shale_server *server, shale_id d);
struct wlr_box shale_subspace_full_rect(const struct shale_server *server, shale_id d);
/* Puts the subspace on its monitor, and new windows go there. The keyboard stays where it is, for a
 * caller that gives it to a window. False: the monitor is away. */
bool shale_subspace_show(struct shale_server *server, shale_id d);
/* The same, and the last window of the subspace gets the keyboard. */
bool shale_focus_subspace(struct shale_server *server, shale_id d);
/* Each monitor that has a subspace of the workspace shows it. The focus stays on its monitor.
 * False: there is no such workspace. */
bool shale_workspace_show_all(struct shale_server *server, const char *name);
bool shale_swap_subspaces(struct shale_server *server, shale_id a, shale_id b, char *err,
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
/* False: an X11 window whose process cannot be reached. */
bool shale_toplevel_kill(struct shale_toplevel *toplevel);
pid_t shale_toplevel_pid(struct shale_toplevel *toplevel);
bool shale_toplevel_hiding(struct shale_toplevel *toplevel);
void shale_toplevel_set_visible(struct shale_toplevel *toplevel, bool visible);
/* On the monitor now, also while the animation of its hide runs. */
/* With its row of columns: it slides in from the box that it has, or it is off once it slid out. */
void shale_toplevel_come_in_view(struct shale_toplevel *toplevel);
void shale_toplevel_leave_row(struct shale_toplevel *toplevel);
void shale_toplevel_leave_view(struct shale_toplevel *toplevel);
/* It takes no input any more, stands below the maximized window that comes, and is off when that
 * fills the monitor. */
void shale_toplevel_go_behind(struct shale_toplevel *toplevel);
bool shale_toplevel_is_visible(const struct shale_toplevel *toplevel);
/* Shows or hides the window in the scene at once, without an animation. */
void shale_toplevel_set_enabled(struct shale_toplevel *toplevel, bool enabled);
/* Tell the client, the bars and the popups what changed. The events module calls them at the end of
 * a turn for what was marked. True: something was behind. */
bool shale_toplevel_update(struct shale_toplevel *toplevel);

/* tree.c: what the user does with tiled windows. Core decides, and the rest follows. */
/* The leaves of the tree of d that show: tiled windows, empty cells and preselected spaces. */
#define shale_for_each_part(part, server, d)                                                       \
	for (struct shale_node_ref part = shale_subspace_next_part(&(server)->model, d, 0);        \
	     (part).id != 0; (part) = shale_subspace_next_part(&(server)->model, d, (part).id))
struct shale_node_ref shale_toplevel_part(const struct shale_toplevel *toplevel);
shale_id shale_node_ref_subspace(struct shale_server *server, struct shale_node_ref part);
/* The box that it has on the screen, with its gaps. That of a split has none. */
struct wlr_box shale_node_ref_rect(struct shale_server *server, struct shale_node_ref part);
/* Where it is: in a row over several monitors that is the one of its column. */
shale_id shale_node_ref_monitor(struct shale_server *server, struct shale_node_ref part);
/* It has a tile, or its row has one. */
bool shale_subspace_shows_tiles(const struct shale_server *server, shale_id d);
bool shale_subspace_is_monocle(const struct shale_server *server, shale_id d);
/* It shows a part of its windows: of a row of columns, or of a canvas. */
bool shale_subspace_pans(const struct shale_server *server, shale_id d);
/* What of the layout the row shows from this monitor on. It goes on over the monitors that touch,
 * and a canvas has only its own. */
struct wlr_box shale_columns_view(const struct shale_server *server, shale_id d, shale_id m);
bool shale_subspace_is_canvas(const struct shale_server *server, shale_id d);
/* The word of shale for its layout, or the name in the layout() of the config. */
const char *shale_subspace_layout_name(const struct shale_server *server, shale_id d);
/* The content box that the window would get in the tree of d now. */
struct wlr_box shale_tree_next_box(struct shale_server *server, struct shale_toplevel *toplevel,
				   shale_id d);
void shale_tree_insert_toplevel_on_subspace(struct shale_server *server,
					    struct shale_toplevel *toplevel, shale_id d);
void shale_tree_remove_toplevel(struct shale_server *server, struct shale_toplevel *toplevel,
				bool to_scratchpad);
/* The window goes into the tree of its subspace: tiled or pseudo-tiled. */
void shale_tree_tile_toplevel(struct shale_server *server, struct shale_toplevel *toplevel,
			      enum shale_window_state state);
/* A monitor shows its subspace, it has no hidden flag, and no maximized tile fills the monitor. */
bool shale_toplevel_drawn(const struct shale_toplevel *toplevel);
/* Its subspace is shown, but the row of columns there stands so that it is not in view. */
bool shale_toplevel_out_of_view(const struct shale_toplevel *toplevel);
/* After core gave a column its place: it can have another monitor now. */
void shale_toplevel_tell_monitor(struct shale_toplevel *toplevel);
bool shale_tree_move_toplevel_to_subspace(struct shale_server *server,
					  struct shale_toplevel *toplevel, shale_id dest);
bool shale_tree_float_toplevel(struct shale_server *server, struct shale_toplevel *toplevel);
void shale_tree_add_floating_toplevel_on_subspace(struct shale_server *server,
						  struct shale_toplevel *toplevel, shale_id d,
						  struct wlr_box box, bool log_overflow);
/* An empty cell on d for the next window, beside that node, or with 0 beside the focused cell of d.
 * False: there is no room for two. */
bool shale_tree_insert_slot(struct shale_server *server, shale_id d, shale_id beside);
/* An empty cell that stays, beside target. No target: on d beside its focused cell. */
bool shale_tree_insert_spacer(struct shale_server *server, shale_id d,
			      struct shale_node_ref target);
bool shale_tree_split_cell_even(struct shale_server *server, enum shale_direction dir,
				struct shale_node_ref target, int count);
/* Keeps space beside the cell. NULL keeps the side or the ratio that it has. */
void shale_tree_preselect(struct shale_server *server, struct shale_node_ref target,
			  const enum shale_direction *dir, const double *ratio);
void shale_tree_set_fullscreen(struct shale_server *server, struct shale_toplevel *toplevel,
			       bool enable);
void shale_tree_set_level(struct shale_toplevel *toplevel, enum shale_level level);
void shale_tree_set_flag(struct shale_toplevel *toplevel, unsigned int bit, bool value);
/* False: no split borders it on that side. */
/* The width of its column takes the next step of columns.widths. False: it is in no column. */
bool shale_tree_step_width(struct shale_server *server, struct shale_node_ref target, bool forward);
/* Numbers and fractions above 0 and up to 1, with spaces between them. 0: it is no such list. */
#define SHALE_WIDTHS_MAX 16
int shale_widths_parse(const char *text, double widths[SHALE_WIDTHS_MAX]);
bool shale_tree_resize_tiled(struct shale_server *server, enum shale_direction dir,
			     struct shale_node_ref target, int delta);
void shale_tree_swap(struct shale_server *server, struct shale_node_ref a, struct shale_node_ref b);
/* Into the preselected space of target, else on its longer side. False: no room for two. */
bool shale_tree_move_toplevel_next_to(struct shale_server *server, struct shale_toplevel *toplevel,
				      struct shale_node_ref target);
/* As shale_window_move_to_tabs. */
bool shale_tree_move_toplevel_to_tabs(struct shale_server *server, struct shale_toplevel *toplevel,
				      shale_id target, int place);
bool shale_tree_can_move_toplevel_to_edge(struct shale_server *server,
					  struct shale_toplevel *toplevel,
					  struct shale_toplevel *target,
					  enum shale_tiled_drop_zone zone);
/* Pointer-drop semantics shared by drags and IPC: CENTER swaps with the
 * target, an edge zone reinserts beside it on that side. */
bool shale_tree_drop_toplevel(struct shale_server *server, struct shale_toplevel *toplevel,
			      struct shale_toplevel *target, enum shale_tiled_drop_zone zone);
/* Keyboard move: drop onto the neighbour's facing edge (swap when that order
 * already holds), else cross to the adjacent monitor's subspace. */
bool shale_tree_move_toplevel_dir(struct shale_server *server, struct shale_toplevel *toplevel,
				  enum shale_direction dir);
/* Where pointer travel in `dir` would land: the nearest tiled window on this monitor, else on the
 * adjacent one. An adjacent monitor without a tile is returned through `empty` with a NULL result.
 */
struct shale_toplevel *shale_tree_drop_target_toward(struct shale_server *server,
						     struct shale_toplevel *toplevel,
						     enum shale_direction dir, shale_id *empty);
/* The subspace of the window is a canvas where it can have any place. */
bool shale_toplevel_is_placed_freely(struct shale_toplevel *toplevel);
/* There: it moves so far, or gets this box. An occupied place gives the nearest free one. */
enum shale_put shale_tree_shift_on_canvas(struct shale_server *server,
					  struct shale_toplevel *toplevel, struct shale_ipoint by);
enum shale_put shale_tree_place_on_canvas(struct shale_server *server,
					  struct shale_toplevel *toplevel, struct wlr_box box);
/* On a canvas: a drop of this box, at the nearest free place. */
bool shale_tree_drop_on_canvas(struct shale_server *server, struct shale_toplevel *toplevel,
			       shale_id d, struct wlr_box box);
/* Where that is, with its gaps. */
bool shale_tree_find_canvas_drop(struct shale_server *server, struct shale_toplevel *toplevel,
				 shale_id d, struct wlr_box box, struct wlr_box *drop);
/* Shows another part of a canvas, in pixels to the right and down. At once: the pointer or the
 * fingers move it, so it has no animation of its own. False: it does not move. */
bool shale_tree_move_view(struct shale_server *server, shale_id d, struct shale_ipoint way,
			  bool at_once);
/* The window counts as if it stood so far from where it is, and a relayout takes it on from there.
 */
void shale_toplevel_shift(struct shale_toplevel *toplevel, struct shale_ipoint by);
/* The window goes to the subspace that m shows, or to a new one there. When m is away, to the one
 * that waits for it. False: a tile is there now, or m is away and none waits. */
bool shale_tree_drop_on_monitor(struct shale_server *server, struct shale_toplevel *toplevel,
				shale_id m);
/* From a color of the config to one for a scene rect, which is premultiplied. Once for a color. */
void scene_rect_color_apply_opacity(float color[4], double opacity);
double subspace_effective_opacity(struct shale_server *server, shale_id d);

/* resize.c */
struct shale_resizes {
	struct wl_list held; /* held_commit.link */
	struct wl_event_source *idle, *limit;
	bool runs;  /* the limit */
	bool opens; /* a window opened in this turn */
};

void shale_resizes_init(struct shale_server *server);
void shale_resizes_finish(struct shale_server *server);
/* The end of the turn: what waits for no client starts. */
void shale_resizes_settle(struct shale_server *server);
/* All that waits starts now, and no commit is held any more. */
void shale_resizes_end(struct shale_server *server);
/* Before the box changes. False: the picture goes with the box at once, as under the pointer. */
bool shale_resize_wait(struct shale_toplevel *toplevel);
/* The picture has the state of the window now, unless a change waits. Returns the last one. */
int shale_resize_update_filled(struct shale_toplevel *toplevel);
void shale_resize_asked(struct shale_toplevel *toplevel); /* after the client was asked */
void shale_resize_cancel(struct shale_toplevel *toplevel);
void shale_resize_forget(struct shale_toplevel *toplevel); /* it unmaps */
/* A client commits this surface of the window. */
void shale_resize_handle_commit(struct shale_toplevel *toplevel, struct wlr_surface *surface);

/* tree_floating.c */
void shale_toplevel_apply_outer_box(struct shale_toplevel *toplevel, struct wlr_box box);
void shale_toplevel_apply_outer_box_immediate(struct shale_toplevel *toplevel, struct wlr_box box);
/* The border has another width: the content makes room for it. */
void shale_toplevel_apply_border_width(struct shale_toplevel *toplevel);
/* This box, or one beside it whose drawn part is on a monitor. */
struct wlr_box shale_floating_keep_reachable(struct shale_toplevel *toplevel, struct wlr_box box);
/* The user gives a floating window this box, without an animation. */
void shale_floating_set_box(struct shale_toplevel *toplevel, struct wlr_box box);
/* It fills this half of the monitor from now on. Its own box waits until it is moved away. */
void shale_floating_snap(struct shale_toplevel *toplevel, struct shale_half half);
void shale_floating_end_snap(struct shale_toplevel *toplevel);
/* It goes to the subspace under its middle. While that is on no monitor it stays, or goes to one
 * that shows a part of it. */
void shale_floating_update_subspace(struct shale_toplevel *toplevel);
bool shale_size_parse(const char *text, struct shale_length size[2]);
bool shale_position_parse(const char *text, struct shale_length position[2]);
/* In the middle of bounds. A larger one is cut to them. */
struct wlr_box shale_box_resize(struct wlr_box box, const struct shale_length size[2],
				struct wlr_box bounds);
struct wlr_box shale_box_move(struct wlr_box box, const struct shale_length position[2],
			      struct wlr_box bounds);
/* X,Y,WIDTHxHEIGHT: the position and then the size. */
bool shale_place_parse(const char *text, struct shale_length place[4]);
/* As the options size and position of a rule, but it can reach over the edge of the room. */
struct wlr_box shale_floating_resolve_place(struct shale_toplevel *toplevel,
					    const struct shale_length place[4],
					    struct wlr_box room);
bool shale_rule_get_size(struct shale_toplevel *toplevel, struct shale_length size[2]);
bool shale_rule_get_position(struct shale_toplevel *toplevel, struct shale_length position[2]);
/* The box of a window that floats or is a scratchpad, after its rules. No rule: as it is. */
struct wlr_box shale_rule_place(struct shale_toplevel *toplevel, struct wlr_box box,
				struct wlr_box bounds);
struct wlr_box fit_box_to_bounds(struct wlr_box box, struct wlr_box bounds);
struct wlr_box default_floating_box(struct shale_server *server, struct shale_toplevel *toplevel,
				    shale_id d);

/* tabs.c */
enum { SHALE_TAB_ORDER_MAX = 65535 };

bool shale_subspace_has_tabs(const struct shale_server *server, shale_id d);
bool shale_toplevel_is_tab_with(const struct shale_toplevel *a, const struct shale_toplevel *b);
/* The tabs of its cell. order: its own place from 0, or -1. */
int shale_toplevel_count_tabs(const struct shale_toplevel *toplevel, int *order);
/* From 0. -1: it is alone in its cell, floats, is minimized or is NULL. */
int shale_toplevel_tab_order(const struct shale_toplevel *toplevel);
/* It goes round. 0: there is no other one. */
shale_id shale_toplevel_next_tab(const struct shale_toplevel *toplevel, bool forward);
/* Takes the row off the top of the box of its cell and returns the height. */
int shale_toplevel_cut_tabs(const struct shale_toplevel *toplevel, struct wlr_box *box);
/* It is the tab that shows, on a monitor and not maximized. Its row can have the height 0. */
bool shale_toplevel_shows_tabs(const struct shale_toplevel *toplevel);
/* 0 where the window has no row: also while it is maximized or fullscreen. */
int shale_toplevel_tabs_height(const struct shale_toplevel *toplevel);
/* The row above a window with this outer box, inside its border. */
struct wlr_box shale_toplevel_tabs_box(struct shale_toplevel *toplevel, struct wlr_box window);
struct wlr_box shale_tab_box(struct wlr_box row, int order, int count);
/* Where a drop makes the window a tab of the other one: its row, or without one the top of this box
 * of it. Empty: no tabs there, or it is one already. */
struct wlr_box shale_tabs_drop_box(const struct shale_toplevel *moving,
				   struct shale_toplevel *other, struct wlr_box box);
/* window: the outer box, on its way too. radius: that of the content. */
void shale_tab_row_draw(struct shale_toplevel *toplevel, struct wlr_box window, int radius);
/* After its scene tree moved, or was switched on or off. */
void shale_tab_row_follow(struct shale_toplevel *toplevel);
void shale_tab_row_destroy(struct shale_toplevel *toplevel);
/* The window below the row that is at this place at rest, or NULL. order: of the tab there. The
 * caller knows that nothing lies over it. */
struct shale_toplevel *shale_tab_row_at(struct shale_server *server, struct shale_dpoint at,
					int *order);
struct shale_toplevel *shale_tab_at(struct shale_server *server, struct shale_dpoint at);

/* tree_layout.c */
/* Every monitor, for a global change. A change of one node or subspace takes the ones below. */
void shale_tree_relayout(struct shale_server *server);
void shale_tree_relayout_monitor(struct shale_server *server, shale_id m);
/* The monitor that lays it out: another one of its row while its own is away or not known. */
shale_id shale_tree_layout_monitor(struct shale_server *server, shale_id d);
/* All that a change of it can move. 0: what has no monitor. */
void shale_tree_relayout_subspace(struct shale_server *server, shale_id d);
/* Hides the tiles behind a maximized one or another tab, and shows them when that ends or they
 * leave the tree.
 * True: there were some. */
bool shale_tree_follow_fill(struct shale_server *server);
/* After a floating window went from one subspace to another one: it takes its cell along, and a row
 * can have other columns then. */
void shale_tree_relayout_rows(struct shale_server *server, shale_id from, shale_id to);
void shale_tree_relayout_part(struct shale_server *server, struct shale_node_ref part);
void shale_scene_restack(struct shale_server *server);
/* The fullscreen window in front of toplevel in the subspace d, or NULL. */
struct shale_toplevel *shale_toplevel_covered_by(struct shale_toplevel *toplevel, shale_id d);
/* A box of core in d with its gaps. `area` is the box of the whole subspace. */
struct wlr_box shale_layout_cell(struct shale_server *server, shale_id d, struct wlr_box area,
				 struct wlr_box box);
/* The other way, on a canvas: the box for core of a window with this box. */
struct wlr_box shale_canvas_cell_around(struct shale_server *server, shale_id d,
					struct wlr_box box);
/* The box of a tile, with its gaps, also while it is maximized. */
struct wlr_box shale_toplevel_tile_box(struct shale_toplevel *toplevel);
/* What a maximized window gets in d. */
struct wlr_box shale_maximized_rect(struct shale_server *server, shale_id d);
/* What a window gets that snaps there. */
struct wlr_box shale_snapped_rect(struct shale_server *server, struct shale_half half);
/* After a change of core: draws the feedback of the subspaces that show, and drops the rest. */
void shale_feedback_update(struct shale_server *server);
/* At the end of shale, when the scene is gone. */
void shale_feedback_finish(struct shale_server *server);
/* The window that it is a dialog of, or NULL. */
struct shale_toplevel *shale_toplevel_parent(const struct shale_toplevel *toplevel);
/* Whether toplevel is top, or a dialog of it, or a dialog of a dialog of it. NULL is not. */
bool shale_toplevel_in_family_of(struct shale_toplevel *toplevel, struct shale_toplevel *top);

/* window_state.c */
void shale_toplevel_set_maximized(struct shale_toplevel *toplevel, bool maximized);
/* Before the user moves or resizes the window: also one that hides it goes back to its place.
 * Returns the maximized window as it was, or one without an id. */
struct shale_window shale_toplevel_end_maximized(struct shale_toplevel *toplevel);
/* Undoes that, when nothing else has changed since. */
void shale_toplevel_restore_maximized(struct shale_server *server,
				      const struct shale_window *before);
/* The client asks. A tile gets it only when the user pressed something in the window. */
void shale_toplevel_request_maximized(struct shale_toplevel *toplevel, bool maximized);
/* Before its new size, so that its client hears both at once. False: it knows. */
bool shale_toplevel_tell_maximized(struct shale_toplevel *toplevel);
void shale_toplevel_set_minimized(struct shale_toplevel *toplevel, bool minimized);
bool shale_toplevel_update_bounds(struct shale_toplevel *top, shale_id d);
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
bool shale_xwayland_intern_atom(struct xcb_connection_t *connection, const char *name,
				uint32_t *atom);

/* For a window whose picture shale has lost. The program does not notice. */
void shale_xwayland_new_buffer(struct shale_server *server, struct wlr_xwayland_surface *surface);

/* xwayland_hold.c */
void shale_xwayland_hold_press(struct shale_server *server);
void shale_xwayland_end_hold(struct shale_server *server);

/* xwayland_watch.c */
void shale_xwayland_watch(struct shale_server *server);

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
/* The pointer is over another surface. */
void shale_xwayland_order_for_pointer(struct shale_server *server);
/* data: the server. An idle event calls it. */
void shale_xwayland_restack_now(void *data);
/* Whether X may not have done a move or restack yet. */
bool shale_xwayland_behind(struct shale_server *server);

/* xwayland_surface.c */
bool shale_xwayland_wants_focus(struct shale_toplevel *top);
void shale_xwayland_set_activated(struct shale_toplevel *top, bool activated);
void shale_xwayland_apply_decorations(struct shale_toplevel *top);
void shale_xwayland_constrain_size(struct shale_toplevel *top, struct wlr_box *box);
void shale_xwayland_constrain_box(struct shale_toplevel *top, struct wlr_box *box);
void shale_xwayland_frame_extents(struct shale_toplevel *top, int border);
void shale_xwayland_new_surface(struct wl_listener *listener, void *data);

#endif /* SHALE_WINDOW_WINDOW_H */
