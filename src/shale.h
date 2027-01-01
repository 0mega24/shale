// SPDX-License-Identifier: BSD-2-Clause
#ifndef SHALE_H
#define SHALE_H

#include "base/geometry.h"
#include "base/log.h"
#include "base/process.h"
#include "config/config.h"
#include "events/changed.h"
#include "input/input.h"
#include "ipc/server.h"
#include "output/output.h"
#include "render/render.h"
#include "shell/shell.h"
#include "window/window.h"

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

	/* How often shale gave the context of the renderer back after its uploads. */
	uint64_t context_returns;

	uint64_t commit_ns_total;
	uint64_t commit_ns_max;
	uint64_t window_start_ns;
	uint64_t window_frames;
	uint64_t window_commit_ns_total;
	uint64_t window_commit_ns_max;
};

struct shale_server {
	struct shale_gestures *gestures;
	struct shale_workspace_change workspace_change;
	struct shale_zoom zoom;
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
	bool hooks_off;	  /* --no-hooks */
	bool check_model; /* SHALE_CHECK_MODEL=1: abort on a broken model after each command */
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

	uint32_t xwayland_frame_extents_atom, xwayland_wm_state_atom, xwayland_ping_atom;
	const struct shale_toplevel *x11_focus; /* only compared */

	/* An empty window: it has the X focus when no other one has it. */
	struct wlr_xwayland_surface *x11_no_focus;

	struct wl_listener x11_no_focus_destroy;
	uint32_t x11_no_focus_id;
	struct wlr_xwayland *xwayland;
	struct wl_listener new_xwayland_surface;
	struct wl_listener xwayland_ready;
	struct wl_event_source *xwm_wake;
	struct wl_event_source *xwayland_restack_idle;
	uint64_t xwm_read;	       /* bytes that xcb had read at the last wake */
	uint32_t wake_sent, wake_read; /* numbers of the last wake events */
	uint32_t x11_change; /* the wake event that comes after the last move or restack */
	struct shale_x11_hold x11_hold;
	uint32_t x11_hangs;			   /* how many X servers shale ended */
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
	uint32_t user_actions; /* how many there were; 0 = none yet */
	bool session_locked;   /* independent of the lock client lifetime */
	bool mirror_overlap_reconciling;
	bool session_lock_acknowledged;

	/* Had a pointer lock at the session lock, until the pointer moves. Only compared. */
	const struct wlr_surface *locked_from;

	struct shale_dpoint locked_from_place; /* its pointer at that time */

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

	/* XDG and Xwayland, also unmapped. The last one is in front of the others of its layer. */
	struct wl_list capture_toplevels;

	struct wl_list recordings, copiers;	/* recording.c */
	struct wl_protocol_logger *pong_logger; /* ping.c */

	struct shale_scratchpad scratchpad;
	struct wl_list feedbacks; /* shale_feedback.link */

	/* The monitor where the user is. In the middle of a command core can be ahead of it. While
	 * all monitors are away it stays. */
	shale_id focused_monitor;

	struct shale_model model;	 /* only src/window/placement.c and tree.c change it */
	struct shale_toplevel **windows; /* by the row of the core window; placement.c */
	uint32_t window_count;
	struct shale_subspace_line *lines;
	size_t line_count;
	uint32_t next_line_key;
	uint32_t animation_tick_ms;
	bool animation_tick_valid;
	bool animation_tick_any_active;
	struct shale_config_errors config_errors; /* for the event stream */
	uint32_t config_loads;			  /* with or without errors */
	uint32_t config_call_errors;		  /* since the start, beside those of the loads */
	bool session_listener_attached;

	struct shale_config config;
	struct shale_rule_store rules;
	bool private_rules; /* a rule has the option capture */
	struct shale_binds binds;
	struct shale_pick_place pick_place;
	struct shale_overview overview;
	struct wl_event_source *animation_timer;
	struct shale_resizes resizes;
	struct shale_border_turn border_turn;
	struct wl_list close_snapshots;

	struct wl_list anim_profiles;
	struct shale_lua_pending
	    *lua_applied; /* the items of init.lua that the last load applied */

	struct shale_idle_state idle;
	struct shale_battery battery;
	bool lid_closed, tablet_mode;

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

	/* The last window that was asked for while an exclusive layer has the keyboard. It gets it
	 * when that lets go. */
	struct shale_toplevel *pending_activation;

	struct shale_toplevel *grabbed_toplevel;
	double grab_x, grab_y;
	struct wlr_box grab_geobox;
	shale_id pressed_tab; /* until the release, or until the pointer drags it */
	struct shale_dpoint pressed_at;
	struct shale_tiled_resize tiled_resize;

	const struct wlr_xdg_popup *press_menu; /* the open menu at the press; only compared */
	struct shale_dpoint hold_told; /* the place of the pointer that a held surface knows */
	struct {
		struct shale_dpoint told, cursor; /* and where the pointer was after it */
	} absolute;				  /* the last place that a device told */
	struct wl_event_source *pointer_lookup_idle;
	bool pointer_lookup_due;
	bool pointer_was_locked; /* until the next motion or press: the keyboard left the lock */
	bool cursor_hidden;
	struct wl_event_source *pointer_follow_idle;
	const struct shale_toplevel *pointer_follow_toplevel;
	uint32_t pointer_follow_monitor_id;
	bool pointer_follow_by_pointer;

	struct wlr_scene_rect *drop_preview;
	struct shale_animation_state drop_preview_anim;
	struct shale_animation_state drop_preview_fade_anim;
	struct wlr_box drop_preview_box;
	float drop_preview_color[4];
	shale_id tile_drag_target_id;	   /* a window */
	int tile_drag_target_place;	   /* in its row of tabs, or -1 */
	shale_id tile_drag_target_monitor; /* a drop there, where no tile is */
	shale_id tile_drag_target_canvas;  /* a subspace: a drop there, where the pointer is */
	uint32_t tile_drag_scrolled_ms;	   /* when the view last moved for it; 0 = it rests */
	enum shale_tiled_drop_zone tile_drag_target_zone;
	struct shale_half snap; /* what the floating window fills that the user moves */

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
	struct shale_child *children;

	struct shale_perf_stats perf;
	struct shale_uploads uploads;
};

#endif /* SHALE_H */
