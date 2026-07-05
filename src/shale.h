#ifndef SHALE_H
#define SHALE_H

#include <stdbool.h>
#include <wayland-server-core.h>
#include <wlr/types/wlr_cursor.h>
#include <wlr/types/wlr_output_layout.h>
#include <wlr/types/wlr_scene.h>
#include <wlr/types/wlr_seat.h>
#include <wlr/types/wlr_xcursor_manager.h>
#include <wlr/types/wlr_xdg_decoration_v1.h>
#include <wlr/types/wlr_xdg_shell.h>

enum shale_cursor_mode {
	SHALE_CURSOR_PASSTHROUGH,
	SHALE_CURSOR_MOVE,
	SHALE_CURSOR_RESIZE,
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

enum shale_flip {
	FLIP_HORIZONTAL,
	FLIP_VERTICAL,
};

enum shale_circulate_dir {
	CIRCULATE_FORWARD,
	CIRCULATE_BACKWARD,
};

struct shale_presel {
	double split_ratio;
	enum shale_dir split_dir;
};

struct shale_node {
	enum shale_split_type split_type;
	double split_ratio;
	struct shale_presel *presel;
	struct wlr_box rectangle;
	struct shale_node *first_child;
	struct shale_node *second_child;
	struct shale_node *parent;
	struct shale_toplevel *client;
};

struct shale_history {
	struct shale_node *node;
	struct shale_history *prev;
	struct shale_history *next;
};

struct shale_desktop {
	struct shale_node *root;
	struct shale_node *focus;
};

/*
 * Scratchpad windows never enter the BSP tree at all: they live in this
 * list instead, floating, centered, sized as a ratio of the layout box.
 * A shale_node is a tiling slot; a scratchpad entry is not one.
 */
struct shale_scratchpad_entry {
	struct shale_toplevel *toplevel;
	char profile[64];
	struct wl_list link;
};

struct shale_scratchpad {
	struct wl_list entries; /* shale_scratchpad_entry.link */
	struct shale_toplevel *last_shown;
};

struct shale_server {
	struct wl_display *wl_display;
	struct wlr_backend *backend;
	struct wlr_renderer *renderer;
	struct wlr_allocator *allocator;
	struct wlr_scene *scene;
	struct wlr_scene_output_layout *scene_layout;

	struct wlr_xdg_shell *xdg_shell;
	struct wl_listener new_xdg_toplevel;
	struct wl_listener new_xdg_popup;

	struct wlr_xdg_decoration_manager_v1 *xdg_decoration_manager;
	struct wl_listener new_toplevel_decoration;

	struct shale_desktop desktop;
	struct wlr_box layout_box;
	struct shale_scratchpad scratchpad;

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
	enum shale_cursor_mode cursor_mode;
	struct shale_toplevel *grabbed_toplevel;
	double grab_x, grab_y;
	struct wlr_box grab_geobox;
	uint32_t resize_edges;

	struct wlr_output_layout *output_layout;
	struct wl_list outputs;
	struct wl_listener new_output;
};

struct shale_output {
	struct wl_list link;
	struct shale_server *server;
	struct wlr_output *wlr_output;
	struct wl_listener frame;
	struct wl_listener request_state;
	struct wl_listener destroy;
};

struct shale_toplevel {
	struct shale_server *server;
	struct shale_node *node;
	struct shale_scratchpad_entry *scratchpad_entry;
	struct wlr_xdg_toplevel *xdg_toplevel;
	struct wlr_xdg_toplevel_decoration_v1 *xdg_decoration;
	struct wlr_scene_tree *scene_tree;
	struct wlr_scene_rect *border[4]; /* north, south, west, east */
	struct wl_listener map;
	struct wl_listener unmap;
	struct wl_listener commit;
	struct wl_listener destroy;
	struct wl_listener request_move;
	struct wl_listener request_resize;
	struct wl_listener request_maximize;
	struct wl_listener request_fullscreen;
};

struct shale_popup {
	struct wlr_xdg_popup *xdg_popup;
	struct wl_listener commit;
	struct wl_listener destroy;
};

struct shale_keyboard {
	struct wl_list link;
	struct shale_server *server;
	struct wlr_keyboard *wlr_keyboard;

	struct wl_listener modifiers;
	struct wl_listener key;
	struct wl_listener destroy;
};

/* output.c */
void shale_output_init(struct shale_server *server);

/* surface.c */
void shale_surface_init(struct shale_server *server);

/* input.c */
void shale_input_init(struct shale_server *server);

/* seat.c */
void shale_seat_init(struct shale_server *server);
void shale_focus_toplevel(struct shale_toplevel *toplevel, struct wlr_surface *surface);
void shale_reset_cursor_mode(struct shale_server *server);
struct shale_toplevel *shale_desktop_toplevel_at(struct shale_server *server,
	double lx, double ly, struct wlr_surface **surface, double *sx, double *sy);
void shale_begin_interactive(struct shale_toplevel *toplevel,
	enum shale_cursor_mode mode, uint32_t edges);

/* tree.c */
bool shale_is_leaf(struct shale_node *n);
bool shale_is_first_child(struct shale_node *n);
bool shale_is_second_child(struct shale_node *n);
struct shale_node *shale_brother_tree(struct shale_node *n);
struct shale_node *shale_first_extrema(struct shale_node *n);
struct shale_node *shale_second_extrema(struct shale_node *n);
struct shale_node *shale_next_leaf(struct shale_node *n, struct shale_node *r);
struct shale_node *shale_prev_leaf(struct shale_node *n, struct shale_node *r);
void shale_rotate_tree(struct shale_node *n, int deg);
void shale_flip_tree(struct shale_node *n, enum shale_flip flp);
void shale_equalize_tree(struct shale_node *n);
int shale_balance_tree(struct shale_node *n);
void shale_circulate_leaves(struct shale_desktop *d, enum shale_circulate_dir dir);
void shale_apply_layout(struct shale_node *n, struct wlr_box rect);
void shale_tree_relayout(struct shale_server *server);
void shale_tree_insert_toplevel(struct shale_server *server, struct shale_toplevel *toplevel);
void shale_tree_remove_toplevel(struct shale_server *server, struct shale_toplevel *toplevel);
void shale_tree_focus_cycle(struct shale_server *server, bool forward);
void shale_tree_rotate(struct shale_server *server, int deg);
void shale_tree_flip(struct shale_server *server, enum shale_flip flp);
void shale_tree_equalize(struct shale_server *server);
void shale_tree_balance(struct shale_server *server);
void shale_tree_circulate(struct shale_server *server, enum shale_circulate_dir dir);

/* history.c */
void shale_history_add(struct shale_node *n);
void shale_history_remove(struct shale_node *n);
struct shale_node *shale_history_last_node(struct shale_node *exclude);
void shale_border_update(struct shale_toplevel *toplevel, bool focused);

/* scratchpad.c */
void shale_scratchpad_init(struct shale_server *server);
bool shale_scratchpad_should_capture(struct wlr_xdg_toplevel *xdg_toplevel);
void shale_scratchpad_add(struct shale_server *server, struct shale_toplevel *toplevel);
void shale_scratchpad_remove(struct shale_toplevel *toplevel);
void shale_scratchpad_toggle(struct shale_server *server, const char *profile);
void shale_scratchpad_toggle_last(struct shale_server *server);
void shale_scratchpad_hide_all(struct shale_server *server, const char *profile);
void shale_scratchpad_hide_focused(struct shale_server *server);
void shale_scratchpad_cycle(struct shale_server *server);
void shale_scratchpad_keep_on_top(struct shale_server *server);
void shale_scratchpad_blur(struct shale_server *server, struct wlr_surface *prev_surface);

#endif /* SHALE_H */
