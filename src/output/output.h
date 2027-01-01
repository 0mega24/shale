// SPDX-License-Identifier: BSD-2-Clause
#ifndef SHALE_OUTPUT_OUTPUT_H
#define SHALE_OUTPUT_OUTPUT_H

#include <wlr/types/wlr_output_layout.h>

#include "window/window.h"
#include "render/fx/scene.h"

struct wlr_backend_output_state;
struct wlr_drm_lease_request_v1;
struct wlr_ext_image_copy_capture_session_v1;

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

/* Of all monitors together. */
struct shale_zoom {
	double level, to; /* how much larger a part of the desktop shows, 1 for not; the goal */
	struct shale_ramp ramp;	  /* of the logarithm of the level: each step looks the same */
	struct shale_spring x, y; /* top left corner of the part, in the layout */
	bool moves;
	uint32_t ms; /* of the last step */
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
	struct fx_optimized_blur *optimized_blur;

	/* Frames rendered, and those that rebuilt the blurred background. */
	uint64_t blur_frames, blur_cache_rebuilds;

	shale_id monitor; /* 0: it is off, or a mirror */
	shale_id showed;  /* its subspace after the last change */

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
	struct wl_listener precommit, present; /* for shale_output_log_busy */
	struct timespec last_flip;
	uint64_t refused_due_ns; /* when a refused frame had to show, 0: none is */
	uint32_t commits_refused, refreshes_missed;
	uint32_t mirror_frame_seq;

	/* While it is a mirror or off, and so not in the layout: where it was, or a place that it
	 * got since. It returns there when somebody chose the place, else to an automatic one. */
	int place_x, place_y;

	bool place_chosen;

	bool mirror_from_config; /* started by a mirror.<name> key */
	bool mirror_showing;	 /* last mirror frame showed the source */
	bool mirror_region;	 /* it lies over its source and shows only that part */
	bool mirror_stale;	 /* the mirror must draw at its next frame */
	struct wl_listener mirror_commit;

	/* What a client that takes a picture gets while a private window is on the output. */
	struct wlr_swapchain *private_swapchain;

	struct wlr_swapchain *behind_swapchain; /* the second drawing, without these windows */
	struct wlr_buffer *private_picture;
	struct wlr_output_state private_state;
	pixman_region32_t private_damage;
	struct wlr_damage_ring private_ring; /* what each picture lacks */
	pixman_region32_t private_region;    /* where the last picture is not the frame */
	bool private_black;		     /* and it is black there: the second drawing failed */
	bool private_shown;		     /* the last frame has private pixels */
	struct wl_listener private_commit;

	bool zoom_frame;		 /* the commit that runs has the large picture */
	struct wlr_fbox zoom_shown;	 /* the part of the desktop in the last frame, or empty */
	pixman_region32_t zoom_damage;	 /* of the frame before it was made larger */
	struct wlr_buffer *zoom_picture; /* that one: the other monitors show parts of it */
	pixman_region32_t zoom_private;	 /* the pixels of private windows in it */
	pixman_region32_t zoom_news;	 /* what other pictures changed in the next frame */

	double tilt;					/* degrees, clockwise on the glass */
	bool hdr;					/* the setting, if the monitor can */
	double sdr_brightness;				/* the nits of white in HDR */
	bool last_pass;					/* the zoom, the tilt or HDR is on */
	bool last_pass_holds;				/* its lock: no window goes around it */
	struct wlr_swapchain *last_pass_swapchain;	/* the picture before the pass */
	struct wlr_swapchain *straight_swapchain;	/* larger, and not finished yet */
	struct wlr_swapchain *hdr_swapchain;		/* the buffers of the monitor in HDR */
	bool hdr_bits;					/* the cable has 10 bit */
	struct wlr_output_image_description hdr_signal; /* what the monitor was last asked for */
	struct wlr_damage_ring tilt_ring;		/* what each finished frame lacks */
	struct wlr_buffer *straight; /* while a finished frame is committed, what others get */
	pixman_region32_t straight_damage;
	struct wlr_output_state straight_state;
	struct wl_listener last_pass_commit;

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
	bool sleeps_until_input;
	bool wake_failed; /* it should be on: the next input tries again, and a new renderer */
	uint32_t wake_tried_ms;

	/* The mode that an output gets when it wakes. Without a width there is none. */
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

/* For each side of the place of an output: far more than any desk, and no sum of places overflows.
 */
#define SHALE_OUTPUT_PLACE_MAX 1000000

static inline bool shale_output_place_valid(long x, long y) {
	return x >= -SHALE_OUTPUT_PLACE_MAX && x <= SHALE_OUTPUT_PLACE_MAX &&
	       y >= -SHALE_OUTPUT_PLACE_MAX && y <= SHALE_OUTPUT_PLACE_MAX;
}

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
/* Takes the settings that more has. Returns false when it has none. */
bool shale_output_config_merge(struct shale_output_config *config,
			       const struct shale_output_config *more);
bool shale_output_config_same(const struct shale_output_config *a,
			      const struct shale_output_config *b);
/* Sets what a new output has for each setting of file that the output still has. Returns false
 * when there is none: then a command set another value, and that stays. */
bool shale_output_config_drop(struct shale_output *output, const struct shale_output_config *file,
			      struct shale_output_config *config);
bool shale_output_configure(struct shale_server *server, struct shale_output *output,
			    const struct shale_output_config *config, char *err, size_t errlen);
bool shale_output_configure_many(struct shale_server *server, struct shale_output **outputs,
				 const struct shale_output_config *configs, size_t count, char *err,
				 size_t errlen);
bool shale_output_commit_states(struct shale_server *server,
				struct wlr_backend_output_state *states, size_t count,
				bool test_only);
void shale_output_apply_configuration(struct shale_server *server, struct shale_output *output,
				      bool enabled, bool has_position, int x, int y);
/* Its monitor is gone then: the output is disabled, or becomes a mirror. */
void shale_output_leave_layout(struct shale_server *server, struct shale_output *output);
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
/* wlroots just said that the kernel refused a commit as busy: which one, for the log. */
void shale_output_log_busy(void);
void shale_output_commit_succeeded(struct shale_output *output);
/* Draws the whole monitor again, for its viewers too. */
void shale_output_redraw(struct shale_output *output);
/* A swapchain of this size with buffers like those of the monitor. */
bool shale_output_match_swapchain(struct wlr_output *output, struct wlr_swapchain **chain,
				  int width, int height, const struct wlr_drm_format *format);

/* headless.c */
void shale_headless_init(struct shale_server *server);
void shale_headless_start(struct shale_server *server); /* after the backend */

/* mirror.c */
void shale_mirror_output_init(struct shale_output *output);
void shale_mirror_output_finish(struct shale_output *output);
/* The output goes: it is no mirror any more, and what mirrors it is a monitor again. */
void shale_mirror_end(struct shale_output *output);
bool shale_output_mirror(struct shale_server *server, struct shale_output *output,
			 struct shale_output *source, char *err, size_t errlen);
void shale_output_unmirror(struct shale_server *server, struct shale_output *output);
void shale_mirror_render(struct shale_output *output);
/* Applies `mirror.<connector|identity>` = `primary` or a source monitor
 * name/connector/identity to every connected output. */
void shale_mirror_update_all(struct shale_server *server);
/* Turns each enabled output that overlaps a larger one into a region mirror
 * of it, and restores region mirrors that no longer overlap. */
void shale_mirror_update_overlap(struct shale_server *server);

/* monitor.c */
struct wlr_box shale_box_from_core(struct shale_box box);
/* NULL: the monitor is away, or the console shows another session. */
struct shale_output *shale_monitor_output(const struct shale_server *server, shale_id m);
shale_id shale_focused_monitor(struct shale_server *server);
/* It is connected, or a subspace waits for it, or all are away and it had the focus last. */
bool shale_monitor_has_place(const struct shale_server *server, shale_id m);
/* The ones that have a place, from the top left one on. After 0 comes the first one, or the last
 * one on the way back. */
shale_id shale_monitor_next_placed(struct shale_server *server, shale_id after, bool forward);
/* NOLINTBEGIN(bugprone-macro-parentheses): a declared name */
#define shale_for_each_monitor(m, server)                                                          \
	for (shale_id m = shale_monitor_next_placed(server, 0, true); (m) != 0;                    \
	     (m) = shale_monitor_next_placed(server, m, true))
/* NOLINTEND(bugprone-macro-parentheses) */
shale_id shale_monitor_at(struct shale_server *server, double lx, double ly);
void shale_monitor_press(struct shale_server *server, double lx, double ly);
/* The part of the box on home, also while that is away, or else on the first monitor that has one.
 * Empty: on none. */
struct wlr_box shale_monitor_visible_part(struct shale_server *server, shale_id home,
					  struct wlr_box box);
/* A box with no part on m moves onto it. */
void shale_monitor_keep_on(struct shale_server *server, shale_id m, struct wlr_box *box);
/* A box with no part on a monitor moves onto home. */
void shale_monitor_keep_reachable(struct shale_server *server, shale_id home, struct wlr_box *box);
shale_id shale_toplevel_monitor(const struct shale_server *server,
				const struct shale_toplevel *toplevel);
/* Where a window goes that is sent to the monitor. 0: it is blank. */
shale_id shale_monitor_subspace(const struct shale_server *server, shale_id m);
/* All of it. Empty for 0, and before it has a size. */
struct wlr_box shale_monitor_box(const struct shale_server *server, shale_id m);
/* The part that bars leave free. */
struct wlr_box shale_monitor_free_rect(const struct shale_server *server, shale_id m);
/* Without the edges that the display does not show. */
struct wlr_box shale_monitor_content_rect(const struct shale_server *server, shale_id m);
/* An output came. It gets its old monitor back, which shows nothing until shale_monitors_place. */
shale_id shale_monitor_attach_output(struct shale_server *server, struct shale_output *output,
				     const char *name, struct wlr_box rect);
/* With the size and the name from the config: it gets its subspaces. */
void shale_monitors_place(struct shale_server *server);
void shale_monitor_unbind_output(struct shale_server *server, shale_id m);
bool shale_monitor_live(const struct shale_server *server, shale_id m);
/* The live monitor that shows t, or 0. */
shale_id shale_monitor_showing(struct shale_server *server, struct shale_toplevel *t);
bool shale_focus_monitor(struct shale_server *server, shale_id m);
const char *shale_monitor_connector(const struct shale_server *server, shale_id m);
const char *shale_monitor_identity(const struct shale_server *server, shale_id m);
/* The first connected one of the list in monitor.primary, or 0. */
shale_id shale_listed_primary(struct shale_server *server);
/* That one, else the top-left one. */
shale_id shale_primary_monitor(struct shale_server *server);
void shale_monitor_make_primary(struct shale_server *server, shale_id m);
/* What the user calls it, or its connector. */
const char *shale_monitor_label(const struct shale_server *server, shale_id m);
void shale_monitor_rename(struct shale_server *server, shale_id m, const char *name);
bool shale_monitor_matches_name(const struct shale_server *server, shale_id m, const char *name);
shale_id shale_monitor_by_name(struct shale_server *server, const char *name);
bool shale_string_is_monitor_identity(const char *s);

/* output.c */
void shale_output_init(struct shale_server *server);
/* Makes the primary monitor the first wl_output. A program that cannot tell where its window is,
 * such as Minecraft, takes that one for fullscreen. Only before the first client: it takes the
 * other outputs away and gives them again. */
void shale_output_put_primary_first(struct shale_server *server);
void shale_output_finish(struct shale_server *server);
void shale_output_handle_session_resume(struct shale_server *server);
bool shale_output_in_use(const struct shale_output *output);
/* At the start, in a window of another session: none of them can show a picture. */
bool shale_output_none_draws(const struct shale_server *server);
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
/* Off until the next input, and all of these on again. */
void shale_output_sleep(struct shale_output *output);
void shale_output_wake_all(struct shale_server *server);
void shale_output_forget_power(struct shale_output *output);
/* Lights up what should be on and could not, when its last try is so long ago. */
void shale_output_wake_again(struct shale_server *server, uint32_t pause_ms);
bool shale_output_power_tick(struct shale_output *output, uint32_t now);

/* private.c */
void shale_private_output_init(struct shale_output *output);
void shale_private_output_finish(struct shale_output *output);
/* Where a picture of the scene that the monitor draws now shows something of private windows. */
void shale_private_find_pixels(struct shale_output *output, const struct wlr_buffer *picture,
			       pixman_region32_t *region);
/* A client takes pictures of the monitor now, or records it. */
bool shale_output_is_captured(const struct shale_output *output);
/* After a change of the rules, or of what they match: a title, class, parent or new window. */
void shale_private_update(struct shale_server *server);
void shale_private_surface_committed(struct shale_server *server);
void shale_private_end_turn(struct shale_server *server);
/* Of the window that the surface or its popup belongs to. */
enum shale_privacy shale_private_surface(struct shale_server *server, struct wlr_surface *surface);
/* For a copy of a window outside its own tree. The mark ends with the node. */
void shale_private_mark(struct shale_private_mark *mark, struct wlr_scene_node *node,
			enum shale_privacy privacy);

/* text.c */
/* "WxH", "WxH@RATE" or "WxH@RATEHz". On failure config is not changed. */
bool shale_output_parse_mode(const char *text, struct shale_output_config *config);
bool shale_output_transform_parse(const char *value, enum wl_output_transform *transform);
const char *shale_output_transform_name(enum wl_output_transform transform);
void shale_output_identity_string(const struct wlr_output *output, char *out, size_t outlen);

/* vrr.c */
/* All zero for NULL. */
struct shale_vrr_state shale_vrr_get_state(const struct shale_output *output);
bool shale_vrr_is_active(const struct shale_output *output);
/* The fullscreen window in front on the monitor, or NULL, also in the Overview and while locked. */
struct shale_toplevel *shale_output_fullscreen(const struct shale_output *output);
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

/* recording.c */
/* A program can record this now. toplevel: the window, or NULL for the monitor. */
void shale_recording_watch(struct shale_server *server,
			   struct wlr_ext_image_copy_capture_session_v1 *session,
			   struct wlr_output *output, struct shale_toplevel *toplevel);
/* Before each commit of a monitor. */
void shale_recording_precommit(struct shale_output *output);
void shale_recording_output_finish(struct shale_output *output);
/* A program records the window, or a monitor where a picture shows it. */
bool shale_toplevel_is_recorded(struct shale_toplevel *toplevel);

/* zoom.c */
/* Both say what is wrong, or NULL. */
const char *shale_zoom_set(struct shale_server *server, double level);
const char *shale_zoom_step(struct shale_server *server, int steps);
void shale_zoom_off(struct shale_server *server);
void shale_zoom_configure(struct shale_server *server);
/* The pointer moved: the view goes along. */
void shale_zoom_follow(struct shale_server *server);
/* The next step of the level and the view; true while one of them moves. */
bool shale_zoom_tick(struct shale_server *server, uint32_t now);
/* One came, went, moved, slept or woke. */
void shale_zoom_monitors_changed(struct shale_server *server);
/* From a place on the glass to the one that shows there, both in the logical pixels of the monitor:
 * it can be on another one. False: a gap between the monitors is there. */
bool shale_zoom_point(struct shale_output *output, struct shale_dpoint *at);
/* The zoom is on, and this monitor is a part of the desktop. */
bool shale_zoom_shows(const struct shale_output *output);
/* What a frame has of the picture of a monitor, itself or another one. False: nothing. */
struct shale_zoom_tile {
	struct wlr_fbox src; /* in the picture */
	struct wlr_box dst;  /* in the frame */
};
bool shale_zoom_find_tile(struct shale_output *output, struct shale_output *source,
			  struct shale_zoom_tile *tile);
/* From the pixels of the picture of `source` to those of the frame, before its tilt. */
void shale_zoom_region(struct shale_output *output, struct shale_output *source,
		       pixman_region32_t *region);
/* The monitor has drawn its scene, with this damage. */
void shale_zoom_keep_picture(struct shale_output *output, struct wlr_buffer *picture,
			     const pixman_region32_t *damage);
/* No picture may show any more: each monitor draws a new one. */
void shale_zoom_renew(struct shale_server *server);
/* A monitor that is to show in the frame has no picture yet, and draws one soon. */
bool shale_zoom_waits(struct shale_output *output);
/* The frame has another part than the one before. */
bool shale_zoom_is_new(struct shale_output *output);
void shale_zoom_shown(struct shale_output *output);

/* last_pass.c */
void shale_last_pass_init(struct shale_output *output);
void shale_last_pass_finish(struct shale_output *output);
/* The zoom, the tilt or HDR changed. */
void shale_last_pass_update(struct shale_output *output);
bool shale_last_pass_commit(struct shale_output *output);
/* Reads the setting. */
void shale_tilt_configure(struct shale_output *output);
/* From a place on the glass to the one in the straight picture, both in the logical pixels of the
 * monitor. False: a black corner is there. */
bool shale_tilt_point(const struct shale_output *output, struct shale_dpoint *at);

/* hdr.c */
/* Reads the setting. */
void shale_hdr_configure(struct shale_output *output);
/* The gamma table that a client set for this monitor, or NULL. */
struct wlr_gamma_control_v1 *shale_hdr_night_light(const struct shale_output *output);
/* Puts the change to HDR or back into the state of the next frame. False: there is none. How bright
 * a film says that it is goes there too. */
bool shale_hdr_switch(struct shale_output *output, struct wlr_output_state *state);
/* Makes the buffers of the monitor in 10 bit. The swapchain and the format of the wlr_output stay
 * as they are, in 8 bit: they are what a client that takes pictures is told and gets. */
bool shale_hdr_make_buffers(struct shale_output *output, struct wlr_output_state *state);
/* Off until the setting is read again. */
void shale_hdr_refuse(struct shale_output *output);

#endif /* SHALE_OUTPUT_OUTPUT_H */
