// SPDX-License-Identifier: BSD-2-Clause
#ifndef SHALE_OUTPUT_OUTPUT_H
#define SHALE_OUTPUT_OUTPUT_H

#include <wlr/types/wlr_output_layout.h>

#include "window/window.h"
#include "render/fx/scene.h"

struct wlr_backend_output_state;
struct wlr_drm_lease_request_v1;

/* A value that goes to another one in a time. */
struct shale_ramp {
	double from, to;
	uint32_t start_ms, duration_ms;
	struct shale_curve curve;
};

/* A value that something pulls. */
struct shale_spring {
	double at, speed; /* in a ms */
};

/* It stays when its output leaves, with its id and its settings. */
struct shale_monitor {
	struct shale_server *server;
	shale_id id; /* of core */
	char connector[64];
	char make[64];
	char model[64];
	char serial[64];
	char identity[SHALE_MONITOR_IDENTITY_SIZE];

	struct wlr_box rectangle;
	struct wlr_box usable_rectangle;
	struct shale_output *output; /* NULL: it is away, or the console shows another session */

	struct wl_list known; /* server->known_monitors */
};

enum shale_vrr {
	SHALE_VRR_OFF,
	SHALE_VRR_ON,
	SHALE_VRR_FULLSCREEN, /* while a fullscreen window is on the monitor */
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
	char name[SHALE_NAME_SIZE];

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

	/* What a client that takes a picture gets while a private window is on the output. */
	struct wlr_swapchain *private_swapchain;

	struct wlr_buffer *private_picture;
	struct wlr_output_state private_state;
	struct wlr_damage_ring private_ring; /* what each picture lacks */
	pixman_region32_t private_region;    /* what is black in the last picture */
	bool private_shown;		     /* the last frame has private pixels */
	struct wl_listener private_commit;

	double zoom, zoom_to;	     /* how much larger a part shows now, 1 for not; the goal */
	struct shale_ramp zoom_ramp; /* of the logarithm of the level: each step looks the same */
	struct shale_spring zoom_x, zoom_y; /* top left corner of the part, in logical pixels */
	bool zoom_moves;
	uint32_t zoom_ms;		      /* of the last step */
	struct wlr_swapchain *zoom_swapchain; /* the picture before it is larger */
	bool zoom_frame;		      /* the commit that runs has the large picture */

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

/* src/output/vrr.c */
struct shale_vrr_state {
	bool supported, active;
	uint8_t setting; /* enum shale_vrr: a part of a stream record can have no padding */
};
_Static_assert(sizeof(struct shale_vrr_state) == 3, "padding");

struct shale_monitor_identity {
	const char *make;
	const char *model;
	const char *serial;
};

/* One monitor() field; field picks the members that hold its value. */
enum shale_monitor_profile_field {
	MON_PROFILE_POS,
	MON_PROFILE_MODE,
	MON_PROFILE_SCALE,
	MON_PROFILE_TRANSFORM,
	MON_PROFILE_VRR,
	MON_PROFILE_ENABLED,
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
	char name[SHALE_NAME_SIZE];
	char key[128];
	char value[256];
};

/* capture.c */
/* True without a scene when no capture is allowed now: locked, private or without a surface. */
bool shale_toplevel_capture_create(struct shale_toplevel *toplevel);
void shale_toplevel_capture_set_locked(struct shale_server *server, bool locked);
struct wlr_scene *shale_capture_scene_create(void);
/* Call after a frame of a monitor, and when a monitor stops having frames. */
void shale_capture_answer_waiting(struct shale_server *server);
bool shale_capture_answers(struct wlr_surface *surface, struct wlr_output *capture);
void shale_capture_init(struct shale_server *server);
void shale_capture_finish(struct shale_server *server);

/* configure.c */
bool shale_output_configure(struct shale_server *server, struct shale_output *output,
			    const struct shale_output_config *config, char *err, size_t errlen);
bool shale_output_configure_many(struct shale_server *server, struct shale_output **outputs,
				 const struct shale_output_config *configs, size_t count, char *err,
				 size_t errlen);
bool shale_output_commit_states(struct shale_server *server,
				struct wlr_backend_output_state *states, size_t count,
				bool test_only);
void shale_output_sync_configuration(struct shale_server *server, struct shale_output *output,
				     bool enabled, bool has_position, int x, int y);
/* The mode of config in the state: one that the output offers, or a custom one. */
void shale_output_set_mode(struct wlr_output_state *state, struct wlr_output *output,
			   const struct shale_output_config *config);

/* drm_lease.c */
void shale_drm_lease_init(struct shale_server *server);
void shale_drm_lease_finish(struct shale_server *server);
void shale_drm_lease_lock(struct shale_server *server);
bool shale_drm_lease_offer(struct shale_server *server, struct wlr_output *output);
bool shale_drm_lease_allowed(struct shale_server *server, struct wlr_drm_lease_request_v1 *request);

/* frame.c */
void shale_output_frame_init(struct shale_output *output);
void shale_output_frame_finish(struct shale_output *output);
void shale_output_schedule_all_frames(struct shale_server *server);
/* Reschedules a frame after a rejected commit, backing off up to 1s so a
 * lost DRM master or a rejected state cannot spin the compositor. */
void shale_output_retry_frame(struct shale_output *output);
void shale_output_commit_succeeded(struct shale_output *output);
/* Draws the whole monitor again, for its viewers too. */
void shale_output_redraw(struct shale_output *output);
/* A swapchain of this size with buffers like those of the monitor. */
bool shale_output_match_swapchain(struct wlr_output *output, struct wlr_swapchain **chain,
				  int width, int height);

/* headless.c */
void shale_headless_init(struct shale_server *server);
void shale_headless_start(struct shale_server *server); /* after the backend */

/* mirror.c */
void shale_mirror_output_init(struct shale_output *output);
void shale_mirror_output_finish(struct shale_output *output);
bool shale_output_mirror(struct shale_server *server, struct shale_output *output,
			 struct shale_output *source, char *err, size_t errlen);
void shale_output_unmirror(struct shale_server *server, struct shale_output *output);
void shale_mirror_render(struct shale_output *output);
/* Applies `mirror.<connector|identity>` = `primary` or a source monitor
 * name/connector/identity to every connected output. */
void shale_mirror_reconcile(struct shale_server *server);
/* Turns each enabled output that overlaps a larger one into a region mirror
 * of it, and restores region mirrors that no longer overlap. */
void shale_mirror_overlap_reconcile(struct shale_server *server);

/* monitor.c */
struct shale_monitor *shale_focused_monitor(struct shale_server *server);
shale_id shale_focused_subspace(struct shale_server *server);
struct shale_monitor *shale_monitor_in_direction(struct shale_server *server,
						 struct shale_monitor *from, enum shale_dir dir);
/* It is connected, or a subspace waits for it. */
bool shale_monitor_has_place(const struct shale_monitor *m);
/* The ones that have a place, from the top left one on. After NULL comes the first one, or the last
 * one on the way back. */
struct shale_monitor *shale_monitor_next(struct shale_server *server,
					 const struct shale_monitor *after, bool forward);
/* Those on m, or that wait for it: first its own ones, then the guests. NULL: those that have no
 * monitor to go back to. */
shale_id shale_subspace_next(const struct shale_server *server, const struct shale_monitor *m,
			     shale_id after, bool forward);
/* NOLINTBEGIN(bugprone-macro-parentheses): a declared name */
#define shale_for_each_monitor(m, server)                                                          \
	for (struct shale_monitor *m = shale_monitor_next(server, NULL, true); (m) != NULL;        \
	     (m) = shale_monitor_next(server, m, true))
#define shale_for_each_subspace(d, server, m)                                                      \
	for (shale_id d = shale_subspace_next(server, m, 0, true); (d) != 0;                       \
	     (d) = shale_subspace_next(server, m, d, true))
/* NOLINTEND(bugprone-macro-parentheses) */
struct shale_monitor *shale_monitor_at(struct shale_server *server, double lx, double ly);
void shale_monitor_press(struct shale_server *server, double lx, double ly);
/* A box with no part on a monitor moves onto home. */
void shale_monitor_keep_reachable(struct shale_server *server, const struct shale_monitor *home,
				  struct wlr_box *box);
struct shale_monitor *shale_toplevel_monitor(struct shale_server *server,
					     struct shale_toplevel *toplevel);
/* A monitor shows it now, maybe beside another one. */
bool shale_subspace_shown(const struct shale_server *server, shale_id d);
/* Where a window goes that is sent to the monitor. 0: it is blank. */
shale_id shale_monitor_subspace(const struct shale_monitor *m);
/* What panels leave free of it. */
void shale_monitor_set_usable(struct shale_monitor *m, struct wlr_box usable);
/* The next or the previous one of its monitor, or 0. After the last one, and after 0, comes
 * the first one that is not open yet. */
shale_id shale_subspace_neighbour(struct shale_server *server, shale_id d, bool forward);
/* The shown subspace at the point, or 0. */
shale_id shale_subspace_at(struct shale_server *server, double lx, double ly);
struct wlr_box shale_subspace_layout_rect(const struct shale_server *server, shale_id d);
/* The part of the monitor that panels leave free. */
struct wlr_box shale_monitor_free_rect(struct shale_monitor *m);
struct wlr_box shale_monitor_content_rect(struct shale_monitor *m);
struct wlr_box shale_subspace_full_rect(const struct shale_server *server, shale_id d);
/* An output came. It gets its old monitor back, which shows nothing until shale_monitor_place. */
struct shale_monitor *shale_monitor_attach_output(struct shale_server *server,
						  struct shale_output *output, const char *name,
						  struct wlr_box rect);
/* With the size and the name from the config: it gets its subspaces. */
void shale_monitor_place(struct shale_server *server);
/* Both. */
struct shale_monitor *shale_monitor_bind_output(struct shale_server *server,
						struct shale_output *output, const char *name,
						struct wlr_box rect);
void shale_monitor_unbind_output(struct shale_server *server, struct shale_monitor *m);
bool shale_monitor_live(const struct shale_monitor *m);
/* The live monitor that shows t, or NULL. */
struct shale_monitor *shale_monitor_showing(struct shale_server *server, struct shale_toplevel *t);
bool shale_monitor_focus(struct shale_server *server, struct shale_monitor *m);
/* The windows of a subspace, not its borders in the tree. */
void shale_subspace_set_visible(struct shale_server *server, shale_id d, bool visible);
void shale_monitor_set_rect(struct shale_server *server, struct shale_monitor *m,
			    struct wlr_box rect);
const char *shale_monitor_connector(struct shale_monitor *m);
/* The first connected one of the list in monitor.primary, or NULL. */
struct shale_monitor *shale_listed_primary(struct shale_server *server);
/* That one, else the top-left one. */
struct shale_monitor *shale_primary_monitor(struct shale_server *server);
void shale_monitor_make_primary(struct shale_server *server, struct shale_monitor *m);
/* What the user calls it, or its port. */
const char *shale_monitor_name(const struct shale_monitor *m);
void shale_monitor_set_name(struct shale_monitor *m, const char *name);
bool shale_monitor_matches_name(struct shale_monitor *m, const char *name);
struct shale_monitor *shale_monitor_find(struct shale_server *server, const char *name);
struct shale_monitor_identity shale_monitor_identity_parts(struct shale_monitor *m);
void shale_monitor_identity_string(struct shale_monitor *m, char *out, size_t outlen);
bool shale_string_is_monitor_identity(const char *s);
/* Puts the subspace on its monitor, and new windows go there. The keyboard stays where it is, for a
 * caller that gives it to a window. False: the monitor is away. */
bool shale_subspace_show(struct shale_server *server, shale_id d);
/* The same, and the last window of the subspace gets the keyboard. */
bool shale_subspace_focus(struct shale_server *server, shale_id d);
bool shale_subspace_swap(struct shale_server *server, shale_id a, shale_id b, char *err,
			 size_t errlen);
/* Each monitor that has a subspace of the workspace shows it. The focus stays on its monitor.
 * False: there is no such workspace. */
bool shale_workspace_show_all(struct shale_server *server, const char *name);

/* monitor_profile.c */
void shale_monitor_profile_store_init(struct shale_server *server);
void shale_monitor_profile_store_clear(struct shale_server *server);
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
bool shale_monitor_profile_output_config(struct shale_server *server, struct shale_output *output,
					 struct shale_output_config *config);

/* output.c */
void shale_output_init(struct shale_server *server);
/* Makes the primary monitor the first wl_output. A program that cannot tell where its window is,
 * such as Minecraft, takes that one for fullscreen. Only before the first client: it takes the
 * other outputs away and gives them again. */
void shale_output_put_primary_first(struct shale_server *server);
void shale_output_finish(struct shale_server *server);
void shale_output_reconcile_session_resume(struct shale_server *server);
bool shale_output_in_use(const struct shale_output *output);
struct shale_output *shale_output_from_wlr(struct shale_server *server,
					   const struct wlr_output *wlr_output);
/* Its place or its size in the layout is new: the monitor and all on it follow. */
void shale_output_update_monitor_rect(struct shale_server *server, struct shale_output *output);

/* output_management.c */
void shale_output_management_init(struct shale_server *server);
void shale_output_management_update(struct shale_server *server);

/* pacing.c */
bool shale_pacing_init(struct shale_server *server);
void shale_pacing_finish(struct shale_server *server);
void shale_pacing_latched(struct shale_server *server, struct wlr_output *output);
bool shale_pacing_waits(struct shale_server *server, struct wlr_surface *surface);
/* The Overview closed: what waited for it goes on. */
void shale_pacing_wake(struct shale_server *server);
/* A surface that is on no monitor was shown in another way. */
void shale_pacing_shown(struct shale_server *server, struct wlr_surface *surface);

/* power.c */
void shale_output_set_power(struct shale_output *output, bool enabled);
void shale_output_forget_power(struct shale_output *output);
bool shale_output_power_tick(struct shale_output *output, uint32_t now);

/* private.c */
void shale_private_output_init(struct shale_output *output);
void shale_private_output_finish(struct shale_output *output);
/* After a change of the rules, or of what they match: a title, class, parent or new window. */
void shale_private_update(struct shale_server *server);
/* A client takes a picture of a monitor, and this blur would carry a private pixel into it. */
bool shale_private_in_reach(struct shale_server *server, struct wlr_scene_blur *blur);
void shale_private_finish(struct shale_server *server);
/* The surface belongs to a private window or to a popup of it. */
bool shale_private_surface(struct shale_server *server, struct wlr_surface *surface);
/* For a copy of a window outside its own tree. The mark ends with the node. */
void shale_private_mark(struct wlr_addon *mark, struct wlr_scene_node *node, bool is_private);

/* text.c */
/* "WxH", "WxH@RATE" or "WxH@RATEHz". On failure config is not changed. */
bool shale_output_parse_mode(const char *text, struct shale_output_config *config);
bool shale_output_transform_parse(const char *value, enum wl_output_transform *transform);
const char *shale_output_transform_name(enum wl_output_transform transform);
struct shale_monitor_identity shale_output_identity_parts(const struct wlr_output *output);
void shale_output_identity_string(const struct wlr_output *output, char *out, size_t outlen);

/* vrr.c */
/* All zero for NULL. */
struct shale_vrr_state shale_vrr_get_state(const struct shale_output *output);
bool shale_vrr_is_active(const struct shale_output *output);
/* The next frame changes the rate. */
bool shale_vrr_update(struct shale_output *output);
/* The commit of a frame, with the change. When the monitor refuses that, without it. */
bool shale_vrr_commit(struct shale_output *output, struct wlr_output_state *state);
void shale_vrr_set(struct shale_output *output, enum shale_vrr setting);

/* zoom_motion.c */
bool shale_ramp_runs(const struct shale_ramp *ramp, uint32_t now);
double shale_ramp_at(const struct shale_ramp *ramp, uint32_t now);
/* Goes to another value from where it is now, with the speed that it has. */
void shale_ramp_turn(struct shale_ramp *ramp, double to, uint32_t now, uint32_t duration_ms,
		     struct shale_curve curve);
/* Critically damped: from rest it does 95 % of the way in settle_ms, and does not swing. */
void shale_spring_step(struct shale_spring *spring, double to, double settle_ms, double ms);

/* zoom.c */
/* Both say what is wrong, or NULL. */
const char *shale_zoom_set(struct shale_output *output, double level);
const char *shale_zoom_step(struct shale_output *output, int steps);
void shale_zoom_off(struct shale_output *output);
void shale_zoom_configure(struct shale_server *server);
/* The pointer moved: the view goes along. */
void shale_zoom_follow(struct shale_server *server);
/* The next step of the level and the view; true while one of them moves. */
bool shale_zoom_tick(struct shale_server *server, uint32_t now);
/* From a place on the glass to the one that shows there, both in the logical pixels of the monitor.
 */
struct shale_dpoint shale_zoom_point(struct shale_output *output, struct shale_dpoint glass);
/* From the pixels of the scene to those of the frame that is committed now. */
void shale_zoom_region(struct shale_output *output, pixman_region32_t *region);
bool shale_zoom_commit(struct shale_output *output);

#endif /* SHALE_OUTPUT_OUTPUT_H */
