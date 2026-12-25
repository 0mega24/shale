// SPDX-License-Identifier: BSD-2-Clause
#ifndef SHALE_SHELL_SHELL_H
#define SHALE_SHELL_SHELL_H

#include <wlr/types/wlr_layer_shell_v1.h>

#include "input/input.h"
#include "render/fx/scene.h"

struct shale_overview_options {
	const char *style;
	const char *filter;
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
	char style[16];	  /* workspaces, windows or switcher */
	bool style_given; /* by the command, and not by the setting */
	char filter[32];
	char app_id[256];
	char search[256]; /* a part of the title or app_id of each card; empty: no search */
	struct wlr_scene_tree *scene_tree;
	struct fx_blur *blur;
	struct wlr_scene_rect *dim;
	struct wl_list cards;	   /* shale_overview_card.link */
	struct wl_list thumbnails; /* shale_overview_thumbnail.link; switcher: none */
	double shown; /* 0: the desktop, 1: the Overview; between them while it moves */
	struct shale_overview_card *pressed; /* the button is down on it */
	bool dragging;			     /* and it is on the pointer */
	struct shale_dpoint press_point;
	struct wlr_box press_box;
	double scroll;	    /* since the last step */
	shale_id chosen_id; /* flies to its place, and the others fade */
	struct wlr_scene_tree *backdrop_tree, *thumbnail_tree;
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
	bool reverse;
	xkb_keysym_t release_key;
	xkb_keysym_t suppress_release;
};

#define SHALE_MAX_IDLE_ENTRIES 16

/* When a stage counts. */
enum shale_idle_power { SHALE_IDLE_ANY_POWER, SHALE_IDLE_ON_BATTERY, SHALE_IDLE_PLUGGED_IN };

struct shale_idle_entry {
	uint32_t timeout_ms;
	enum shale_idle_power power;
	char action[256];
};

struct shale_idle_state {
	struct shale_idle_entry entries[SHALE_MAX_IDLE_ENTRIES];
	int entry_count;
	int current_stage;   /* -1 = active, no stage entered */
	uint32_t ran;	     /* the stages of this idle time, as bits */
	uint32_t reached_ms; /* the timeout of the last one */
	struct wl_event_source *timer;
	bool dim_active;
	struct wlr_scene_rect *dim_overlay;
	struct shale_animation_state dim_animation;
	float dim_color[4];
};

struct shale_battery {
	struct udev_monitor *monitor;
	struct wl_event_source *source;
	bool in_use; /* nothing is plugged in */
};

struct shale_layer_surface {
	struct wl_list link;
	struct shale_server *server;
	struct wlr_layer_surface_v1 *layer_surface;
	struct wlr_scene_layer_surface_v1 *scene_layer_surface;
	struct fx_blur *blur;
	struct shale_blur_stats blur_stats;

	/* blur_xray = "auto": xray while only the background lies under the
	 * surface's bounds, live blur once another client's content does. */
	bool blur_xray_auto, blur_xray;

	struct shale_animation_state anim;
	char animation_profile_override[64];
	bool unmapping;
	struct wlr_box covered;
	bool waits; /* its client set something, and gets a size as the answer */
	bool arrangement_cached;
	struct wlr_layer_surface_v1_state cached_arrangement;
	struct wlr_output *cached_output;
	struct wl_listener commit;
	struct wl_listener map;
	struct wl_listener unmap;
	struct wl_listener new_popup;
	struct wl_listener destroy;
};

/* foreign_toplevel.c */
const char *shale_protocol_string(const char *s, char buf[SHALE_PROTOCOL_STRING_MAX + 1]);
/* Puts the window in the lists that taskbars read, once. */
void shale_foreign_toplevel_create(struct shale_toplevel *toplevel);
bool shale_foreign_toplevel_update(struct shale_toplevel *toplevel);
void shale_foreign_toplevel_destroy(struct shale_toplevel *toplevel);

/* global_filter.c */
void shale_global_filter_init(struct shale_server *server);

/* idle.c */
void shale_idle_init(struct shale_server *server);
void shale_idle_finish(struct shale_server *server);
void shale_idle_set_entries(struct shale_server *server, const struct shale_idle_entry *entries,
			    int entry_count);
void shale_idle_notify_activity(struct shale_server *server);
void shale_idle_power_changed(struct shale_server *server);
bool shale_idle_tick(struct shale_server *server, uint32_t now);

/* battery.c */
void shale_battery_init(struct shale_server *server);
void shale_battery_finish(struct shale_server *server);

/* layer.c */
void shale_layer_shell_init(struct shale_server *server);
void shale_layer_shell_finish(struct shale_server *server);
void shale_layer_configure_all(struct shale_server *server);
struct wlr_box shale_layer_box(struct shale_layer_surface *surface); /* where it rests */
/* The monitor that shows it, 0 for none. */
shale_id shale_layer_monitor(const struct shale_layer_surface *surface);
bool shale_layer_rule_bool(struct shale_layer_surface *surface, const char *key, bool *value);
void shale_layer_forget_toplevel(struct shale_server *server, struct shale_toplevel *toplevel);
void shale_layer_effects_apply_all(struct shale_server *server);
/* Sends `closed` to every layer surface on `output`. */
void shale_layer_close_output(struct shale_server *server, struct wlr_output *output);
bool shale_layer_focus_exclusive(struct shale_server *server);
/* A launcher or a menu that takes all keys has them. */
bool shale_layer_takes_keyboard(struct shale_server *server);
bool shale_layer_has_keyboard(struct shale_server *server);
bool shale_layer_defer_activation(struct shale_toplevel *toplevel);
/* The user asked for another subspace or monitor: when the exclusive layer lets go, a window of
 * that one gets the focus. */
void shale_layer_forget_focus(struct shale_server *server);
bool shale_layer_focus_surface(struct shale_server *server, struct wlr_surface *surface);

/* overview.c */
void shale_overview_init(struct shale_server *server);
void shale_overview_finish(struct shale_server *server);
bool shale_overview_open_with_options(struct shale_server *server,
				      const struct shale_overview_options *options, char *err,
				      size_t errlen);
void shale_overview_close(struct shale_server *server);
void shale_overview_abort(struct shale_server *server);
bool shale_overview_tick(struct shale_server *server, uint32_t now);
void shale_overview_forget_window(struct shale_toplevel *toplevel);
void shale_overview_mark_dirty(struct shale_server *server, shale_id window_id);
/* The window has new content in this buffer. */
void shale_overview_mark_drawn(struct shale_server *server, shale_id window_id,
			       const struct wlr_scene_buffer *source,
			       const pixman_region32_t *damage);
void shale_overview_request_rebuild(struct shale_server *server);
void shale_overview_handle_title(struct shale_server *server); /* or an app_id: of any window */
/* What the state records have of it. It is open until it starts to close. A card has the id of its
 * window and the place where it rests, a thumbnail that of its workspace on this monitor. */
bool shale_overview_is_open(const struct shale_server *server);
uint32_t shale_overview_get_selected(struct shale_server *server); /* 0 = none */
void shale_overview_for_each_card(struct shale_server *server,
				  void (*call)(uint32_t window, const struct wlr_box *box,
					       bool found, void *data),
				  void *data);
void shale_overview_for_each_thumbnail(struct shale_server *server,
				       void (*call)(uint32_t subspace, const struct wlr_box *box,
						    const struct wlr_box *label, void *data),
				       void *data);

/* overview_cards.c */
void shale_overview_mark_private(struct shale_server *server, struct shale_toplevel *toplevel);
void shale_overview_send_frame_done(struct shale_output *output);
bool shale_overview_shows(struct shale_server *server, struct wlr_surface *surface);

/* overview_input.c */
bool shale_overview_handle_key(struct shale_server *server, const struct shale_overview_key *key);
bool shale_overview_handle_motion(struct shale_server *server);
bool shale_overview_handle_button(struct shale_server *server, uint32_t button, bool pressed);
/* The press ends and chooses nothing; a card that it took goes back. */
void shale_overview_cancel_press(struct shale_server *server);
/* True: the Overview used the wheel or the fingers. */
bool shale_overview_handle_axis(struct shale_server *server,
				const struct wlr_pointer_axis_event *event);
bool shale_overview_select(struct shale_server *server, shale_id window_id, char *err,
			   size_t errlen);
bool shale_overview_set_search(struct shale_server *server, const char *search, char *err,
			       size_t errlen);

/* session_lock.c */
void shale_session_lock_init(struct shale_server *server);
void shale_session_lock_finish(struct shale_server *server);
void shale_session_lock_restack(struct shale_server *server);
void shale_session_lock_leave_out_windows(struct shale_server *server, bool out);
/* Each surface gets its size once more, also when it has it. */
void shale_session_lock_configure_all(struct shale_server *server);
void shale_session_lock_output_update(struct shale_output *output);
/* Gives lock keyboard focus to the primary output's lock surface, else any
 * mapped lock surface. */
void shale_session_lock_focus_primary(struct shale_server *server);
void shale_session_lock_default_cursor(struct shale_server *server);
void shale_session_lock_output_init(struct shale_output *output);
void shale_session_lock_output_finish(struct shale_output *output);
void shale_session_lock_maybe_acknowledge(struct shale_server *server);
bool shale_session_lock_surface_allowed(struct shale_server *server, struct wlr_surface *surface);

/* workspace_protocol.c */
bool shale_workspaces_init(struct shale_server *server);
void shale_workspaces_finish(struct shale_server *server);
void shale_workspaces_schedule(struct shale_server *server);

#endif /* SHALE_SHELL_SHELL_H */
