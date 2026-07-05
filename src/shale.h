#ifndef SHALE_H
#define SHALE_H

#include <wayland-server-core.h>
#include <wlr/types/wlr_cursor.h>
#include <wlr/types/wlr_output_layout.h>
#include <wlr/types/wlr_scene.h>
#include <wlr/types/wlr_seat.h>
#include <wlr/types/wlr_xcursor_manager.h>
#include <wlr/types/wlr_xdg_shell.h>

enum shale_cursor_mode {
	SHALE_CURSOR_PASSTHROUGH,
	SHALE_CURSOR_MOVE,
	SHALE_CURSOR_RESIZE,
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
	struct wl_list toplevels;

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
	struct wl_list link;
	struct shale_server *server;
	struct wlr_xdg_toplevel *xdg_toplevel;
	struct wlr_scene_tree *scene_tree;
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

#endif /* SHALE_H */
