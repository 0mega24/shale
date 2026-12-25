// SPDX-License-Identifier: BSD-2-Clause
#ifndef SHALE_RENDER_RENDER_H
#define SHALE_RENDER_RENDER_H

#include <pixman.h>
#include <math.h>
#include <wlr/util/box.h>

#include "base/geometry.h"
#include "render/fx/scene.h"

struct shale_feedback;
struct shale_layer_surface;
struct shale_output;
struct shale_server;
struct shale_toplevel;
struct wlr_output;
struct wlr_scene_buffer;
struct wlr_scene_node;
struct wlr_scene_rect;
struct wlr_scene_tree;

/* box without a border of this width; at least 1x1. */
static inline struct wlr_box box_inset(struct wlr_box box, int by) {
	return (struct wlr_box){box.x + by, box.y + by, positive_or_one(box.width - by * 2),
				positive_or_one(box.height - by * 2)};
}

static inline struct wlr_box box_center_in(struct wlr_box box, struct wlr_box bounds) {
	box.x = bounds.x + (bounds.width - box.width) / 2;
	box.y = bounds.y + (bounds.height - box.height) / 2;
	return box;
}

static inline struct wlr_box lerp_box(struct wlr_box a, struct wlr_box b, double t) {
	return (struct wlr_box){
	    .x = (int)lround(lerp(a.x, b.x, t)),
	    .y = (int)lround(lerp(a.y, b.y, t)),
	    .width = (int)lround(lerp(a.width, b.width, t)),
	    .height = (int)lround(lerp(a.height, b.height, t)),
	};
}

/* How a blur node gets its backdrop on the most recent frame.  Cached paths
 * show the kept blur of the background; live paths blur what is below the
 * window again whenever something changes within the kernel's reach. */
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

/* Layers of the scene in bottom-to-top order. Parentage defines effect
 * ordering because backdrop blur samples at its scene position. */
enum shale_fx_layer {
	SHALE_FX_BACKGROUND,
	SHALE_FX_TABS,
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
	SHALE_FX_MODAL, /* overview; below TOP and OVERLAY while it is open */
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
	struct shale_isize full; /* the box of a window that comes or goes; else empty: no zoom */
	bool covers;		 /* the content at box_to is drawn larger, and covers the box */
	struct shale_isize last; /* the picture that the window had before, if it covers */

	void (*on_complete)(struct shale_toplevel *toplevel, void *user_data);
	void *on_complete_data;
};

/* Fingers that move something. All zero but the distance at its start, and `open`. */
struct shale_swipe {
	double distance;		     /* what the fingers go from 0 to 1 */
	bool open;			     /* there is something to go to */
	bool goes;			     /* since the release: to 1, else back to 0 */
	double moved, speed;		     /* the speed is progress in a ms */
	uint32_t time;			     /* of the last movement */
	struct shale_animation_state settle; /* from the release on */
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

/* Pixels that clients gave the renderer since it last let go of its context (context.c). */
struct shale_uploads {
	struct wl_listener new_surface;
	struct wl_event_source *idle;
	size_t bytes;

	struct wl_list surfaces; /* struct uploading_surface.link */
	struct wl_listener lost;
	struct wl_event_source *shaders;  /* runs until all are made */
	struct wl_event_source *recovery; /* runs while there is no renderer that works */
	uint32_t recovery_ms;		  /* of the last try */
	unsigned refusals;
	bool asks_to_draw; /* the renderer is there; until the timer ends clients draw again */
};

/* One operation on the four edges and four corners of a border; NULL slots are skipped.
 * DESTROY also sets each slot to NULL. */
enum shale_rects_op {
	SHALE_RECTS_SHOW,
	SHALE_RECTS_HIDE,
	SHALE_RECTS_DESTROY,
};

struct shale_opacity {
	float opacity;
};

/* animation.c */
double shale_curve_eval(struct shale_curve curve, double t);
bool shale_curve_parse(const char *text, struct shale_curve *out);
/* 0 also for a start a little after now: a step takes its time once, and things can start in it. */
uint32_t shale_ms_since(uint32_t start, uint32_t now);
/* Raw progress 0..1: 1.0 once the duration ends, and for an inactive or zero-length state. */
double shale_animation_progress(const struct shale_animation_state *anim, uint32_t now);
/* An active state that starts now; the caller sets the from/to values of its tracks. */
struct shale_animation_state shale_animation_begin(uint32_t tracks, uint32_t duration_ms,
						   struct shale_curve curve);
double shale_animation_opacity_at(struct shale_animation_state *animation, uint32_t now);

/* swipe.c */
void shale_swipe_move(struct shale_swipe *swipe, double by, uint32_t time);
/* The fingers let go: `goes` says where to, and it settles there from now on.
 * `time` is that of the event: a device can have a clock of its own. */
void shale_swipe_release(struct shale_swipe *swipe, uint32_t time, uint32_t now);
/* It goes to its end from now on, with this speed at first, in max_ms at most. */
void shale_swipe_settle(struct shale_swipe *swipe, double speed, uint32_t max_ms, uint32_t now);
/* The speed of one that settles. */
double shale_swipe_settle_speed(const struct shale_swipe *swipe, uint32_t now);
/* The progress at which it would come to rest by its speed, if the fingers let go now. */
double shale_swipe_heading(const struct shale_swipe *swipe, uint32_t time);
/* From 0 to 1, and a little more where it gives. */
double shale_swipe_progress(const struct shale_swipe *swipe, uint32_t now);
bool shale_swipe_settles(const struct shale_swipe *swipe, uint32_t now);

/* animation.workspace_change: how the picture follows a change of the workspace. */
enum shale_workspace_effect {
	SHALE_WORKSPACE_PLAIN, /* each window by its own profile */
	SHALE_WORKSPACE_FADE,
	SHALE_WORKSPACE_SLIDE,
};

/* workspace_change.c: a workspace that the fingers pull in (gestures.follow_fingers), or that
 * slides in after a command */
struct shale_workspace_change {
	bool active;
	bool by_command; /* the workspace changed before, and there is no target */
	bool lands;	 /* the change is the end of a swipe */
	enum shale_workspace_effect changes; /* not plain: shale shows and hides the windows now */
	bool forward;			     /* the other one comes in from the right */
	bool cuts; /* there are other monitors: a window ends at the edge of its own */
	uint32_t monitor;
	uint32_t target; /* a subspace; 0 = there is none, and the picture only gives a little */
	uint32_t row;	 /* not 0: only the windows of this subspace move, in its view */
	bool pans;	 /* it is a canvas: they go with the fingers, both ways, and stay there */
	double x, y;	 /* pans: so far to the right and down */
	struct shale_swipe fingers;
};
/* The monitor with the focus shows a canvas with windows, so a swipe goes up and down too. */
bool shale_workspace_change_pans(const struct shale_server *server);
void shale_workspace_change_start(struct shale_server *server, bool forward);
/* The fingers went so far to the right and down. */
void shale_workspace_change_move(struct shale_server *server, struct shale_dpoint by,
				 uint32_t time);
void shale_workspace_change_release(struct shale_server *server, uint32_t time);
/* All goes back to its place at once: something else decides what the monitors show. */
void shale_workspace_change_stop(struct shale_server *server);
/* The fingers let go before: it is at its end at once, for what the user does next. */
void shale_workspace_change_finish(struct shale_server *server);
/* A press is for what stands still: a workspace that slides in after a command is there at once. */
void shale_workspace_change_land(struct shale_server *server);
/* Around each change of what the monitors show. animates: the user asked for it. */
void shale_workspace_change_before(struct shale_server *server, bool animates);
void shale_workspace_change_after(struct shale_server *server);
/* True while it moves by the clock. */
bool shale_workspace_change_tick(struct shale_server *server, uint32_t now);

/* animation_profile.c */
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
						    struct shale_toplevel *toplevel);
/* How long a workspace takes to come. */
const struct shale_anim_kind_spec *shale_workspace_show_spec(struct shale_server *server);
/* If a window with this profile moves, fades or grows at all. */
bool shale_anim_profile_is_animated(struct shale_server *server, const char *name);

/* blur.c */
/* What the scene blurs with now. */
struct blur_data *shale_fx_blur_kernel(struct shale_server *server);
void shale_fx_blur_configure(struct shale_server *server);
float shale_fx_blur_node_strength(struct shale_server *server, shale_id subspace);
bool shale_fx_blur_toplevel_create(struct shale_toplevel *toplevel);
void shale_fx_blur_toplevel_update(struct shale_toplevel *toplevel);
void shale_fx_blur_toplevel_update_box(struct shale_toplevel *toplevel, struct wlr_box outer);
/* The blur of the window for a picture of it at this scale; content: its copy, or NULL. The caller
 * gives the box and the corners. */
void shale_fx_blur_picture_update(struct fx_blur *blur, struct shale_toplevel *toplevel,
				  struct wlr_scene_buffer *content, double scale, double opacity);
void shale_fx_blur_layer_update(struct shale_layer_surface *surface);
/* Gives a new monitor a cursor plane where wlroots cannot use the one of the card, before the
 * pointer shows on it. */
void shale_fx_cursor_plane(struct wlr_output *output);
void shale_fx_blur_output_create(struct shale_output *output);
void shale_fx_blur_output_update(struct shale_output *output);
void shale_fx_blur_output_destroy(struct shale_output *output);
void shale_fx_blur_output_dirty(struct shale_output *output);

/* blur_path.c */
const char *shale_blur_path_name(enum shale_blur_path path);
bool shale_blur_path_is_live(enum shale_blur_path path);
void shale_fx_blur_describe_blocker(struct shale_server *server,
				    const struct shale_blur_stats *stats, char *out, size_t len);
void shale_fx_blur_prepare_output(struct shale_output *output);

/* context.c */
void shale_context_init(struct shale_server *server);
void shale_context_finish(struct shale_server *server);
void shale_context_keep(struct shale_server *server);
/* False: the GPU was reset, and what was drawn last may be lost. */
bool shale_context_works(struct wlr_output *output);

/* scene.c */
bool shale_scene_init(struct shale_server *server);
/* What windows can say about their colors. After the config, before the first client. */
bool shale_scene_colors_init(struct shale_server *server);
void shale_scene_finish(struct shale_server *server);
bool shale_fx_scene_init(struct shale_server *server);
struct wlr_scene_tree *shale_fx_layer(struct shale_server *server, enum shale_fx_layer layer);
/* Puts the bars and other shell surfaces above the Overview, or back. */
void shale_fx_raise_shell(struct shale_server *server, bool above_modal);

/* scene_effects.c */
void shale_scene_buffer_set_opacity(struct wlr_scene_buffer *buffer, float opacity);
struct wlr_box shale_scene_buffer_get_corner_clip(struct wlr_scene_buffer *buffer);
/* A box of a picture of this size, in the buffer that holds the picture turned. Never beside it:
 * rounding does that, and wlroots stops then. */
struct wlr_fbox shale_box_in_buffer(const struct wlr_fbox *box, enum wl_output_transform transform,
				    double width, double height);
/* clip: the box with the corners. limits: what of it shows; NULL: all. */
void shale_scene_buffer_set_corner_clip(struct wlr_scene_buffer *buffer, const struct wlr_box *clip,
					const struct wlr_box *limits,
					struct fx_corner_radii corners);
/* What the buffer shows without limits. */
struct shale_whole_buffer {
	struct wlr_box box; /* in its tree */
	struct wlr_fbox source;
	struct fx_corner_radii corners;
};
/* Puts the buffer there with the clip of its corners. One that is cut stays so on the way, so that
 * only what shows is drawn again. */
void shale_scene_buffer_place(struct wlr_scene_buffer *buffer,
			      const struct shale_whole_buffer *whole,
			      const pixman_region32_t *opaque, const struct wlr_box *clip,
			      const struct wlr_box *limits);
/* False: no limit crops it. */
bool shale_scene_buffer_get_whole(struct wlr_scene_buffer *buffer,
				  struct shale_whole_buffer *whole);
bool shale_scene_buffer_kept(struct wlr_scene_buffer *buffer);
/* For wlr_scene_node_for_each_buffer, with the server: emits outputs_update again when several
 * monitors show the buffer. wlroots does so only when that changes. */
void shale_scene_buffer_tell_outputs(struct wlr_scene_buffer *buffer, int x, int y, void *data);
void shale_scene_buffer_restore_clip(struct wlr_scene_buffer *buffer);
/* share: the hold of this copy on its buffer does not count. */
void shale_scene_buffer_share_texture(struct wlr_scene_buffer *copy, bool share);
void shale_scene_buffer_unclip_point(struct wlr_scene_buffer *buffer, struct shale_dpoint *point);

/* syncobj.c */
bool shale_syncobj_output_allowed(struct shale_server *server, struct wlr_output *output);
bool shale_syncobj_init(struct shale_server *server);
void shale_syncobj_finish(struct shale_server *server);
void shale_syncobj_track_scene(struct shale_server *server);
/* damage: what is new, in pixels of the buffer; NULL: all. */
void shale_scene_buffer_copy_buffer(struct wlr_scene_buffer *copy, struct wlr_scene_buffer *source,
				    const pixman_region32_t *damage);

/* tree_effects.c */
/* Where a window takes its settings from; a scratchpad window shows on the focused subspace. */
shale_id shale_toplevel_config_subspace(struct shale_toplevel *toplevel);
double shale_toplevel_effective_opacity(struct shale_toplevel *toplevel);
int shale_toplevel_effective_corner_radius(struct shale_toplevel *toplevel);
bool shale_toplevel_effective_blur(struct shale_toplevel *toplevel);
bool shale_toplevel_effective_blur_xray(struct shale_toplevel *toplevel);
bool shale_toplevel_effective_blur_ignore_transparent(struct shale_toplevel *toplevel);
bool shale_toplevel_effective_shadow(struct shale_toplevel *toplevel);
bool shale_toplevel_server_decorations(struct shale_toplevel *toplevel);
struct fx_corner_radii shale_toplevel_content_corners(const struct shale_toplevel *toplevel,
						      int radius);
int shale_toplevel_border_width(struct shale_toplevel *toplevel);
/* The one that it would have there. */
int shale_toplevel_border_width_on(struct shale_toplevel *toplevel, shale_id d);
void shale_toplevel_dim_color(struct shale_toplevel *toplevel, bool focused, bool urgent,
			      float color[4]);
/* The shadow of the window for a picture of it at this scale. outer: with the border, in the tree
 * of the shadow. */
void shale_toplevel_place_shadow(struct shale_toplevel *toplevel, struct fx_shadow *shadow,
				 struct wlr_box outer, struct fx_corner_radii corners, double scale,
				 double opacity);
void shale_border_update_box(struct shale_toplevel *toplevel, struct wlr_box box, bool focused,
			     bool urgent, bool hide);
void shale_border_update(struct shale_toplevel *toplevel, bool focused);
/* The border, the shadow and the dimming of a window that stays where it is, also in the
 * scratchpad. */
void shale_border_apply(struct shale_toplevel *toplevel);
/* The black around a small fullscreen client fades with its window. */
void shale_toplevel_fade_backdrop(struct shale_toplevel *toplevel);
void shale_border_rects_apply(struct wlr_scene_rect *edges[4], struct wlr_scene_rect *corners[4],
			      enum shale_rects_op op);
/* box is the outside of the border, in the coordinates of the parent of the rects. */
void shale_border_rects_place(struct wlr_scene_rect *edges[4], struct wlr_scene_rect *corners[4],
			      struct wlr_box box, int bw, int radius, const struct fx_paint *paint);
void shale_feedback_apply(struct shale_feedback *feedback, enum shale_rects_op op);
bool shale_toplevel_is_focused(struct shale_server *server, struct shale_toplevel *toplevel);

/* border_paint.c */
enum shale_border_color {
	SHALE_BORDER_FOCUSED,
	SHALE_BORDER_NORMAL,
	SHALE_BORDER_URGENT,
	SHALE_BORDER_MARKED,
	SHALE_BORDER_PROTECTED,
	SHALE_BORDER_STICKY,
	SHALE_BORDER_FLOATING,
	SHALE_BORDER_RECORDING,
	SHALE_BORDER_PRIVATE,
	SHALE_BORDER_KEYBOARD_GRABBED,
	SHALE_BORDER_MAXIMIZED,
	SHALE_BORDER_KEEPS_AWAKE,
	SHALE_BORDER_MONITOR_FOCUSED,
	SHALE_BORDER_UNRESPONSIVE,
	SHALE_BORDER_COLORS,
};

/* What the border of a window shows, or its dimming: that is one color and does not turn. */
struct shale_border_paint {
	struct fx_paint from, to; /* to: what it has when no fade runs */
	uint32_t start_ms, duration_ms;
	bool fades;
	float turned; /* degrees, while it has the focus */
};

struct shale_border_turn {
	struct wl_event_source *timer;
	uint32_t last_ms;
	bool runs;
};

/* Takes the colors that the rules have for the window. */
void shale_border_read_rules(struct shale_toplevel *toplevel);
/* The color of the focus alone, without the states. */
struct fx_paint shale_toplevel_focus_paint(struct shale_toplevel *toplevel, bool focused,
					   bool urgent);
/* The colors that the border should have, multiplied by their alpha, without the opacity of the
 * window. */
struct fx_paint shale_toplevel_border_paint(struct shale_toplevel *toplevel, bool focused,
					    bool urgent);
void shale_paint_apply_opacity(struct fx_paint *paint, double opacity);
/* Starts the fade to this paint if it is another one, and returns what to show now. */
struct fx_paint shale_border_fade_to(struct shale_toplevel *toplevel, const struct fx_paint *paint,
				     bool at_once);
/* The same for the dimming, whose color it changes to what to show now. */
void shale_dim_fade_to(struct shale_toplevel *toplevel, float color[static 4]);
/* False: no fade runs. */
bool shale_toplevel_fade_tick(struct shale_toplevel *toplevel);
/* The border of the focused window turns if it should and somebody sees it. It stops by itself. */
void shale_border_turn_start(struct shale_server *server);

/* window_animation.c */
/* Each window is at the end of its animation now. */
void shale_animation_finish(struct shale_server *server);
/* The window is in its box at once, and a fade goes on. */
void shale_toplevel_end_scale(struct shale_toplevel *toplevel);
struct wlr_box shale_anim_scaled_offset_box(struct wlr_box target,
					    const struct shale_anim_kind_spec *spec);
/* Starts a retained close snapshot before unmap tears down live content. */
void shale_toplevel_start_geometry_animation(struct shale_toplevel *toplevel, struct wlr_box from,
					     struct wlr_box to, uint32_t duration_ms,
					     struct shale_curve curve);
/* Returns current animated geometry, or fallback when no geometry track is
 * active. Use it as the origin when retargeting an animation. */
struct wlr_box shale_toplevel_current_animated_box(struct shale_toplevel *toplevel,
						   struct wlr_box fallback);
void shale_toplevel_start_show_animation(struct shale_toplevel *toplevel);
void shale_toplevel_start_hide_animation(struct shale_toplevel *toplevel,
					 void (*on_complete)(struct shale_toplevel *toplevel,
							     void *user_data),
					 void *user_data);
void shale_toplevel_finish_animation(struct shale_toplevel *toplevel);
uint32_t shale_now_msec(void);
void shale_animation_schedule(struct shale_server *server);
/* Applies the current layer animation frame now, so input matches it from map on. */
void shale_layer_animation_apply(struct shale_layer_surface *surface);
double shale_toplevel_render_opacity(struct shale_toplevel *toplevel);
void shale_animation_init(struct shale_server *server);
bool shale_animation_tick(struct shale_server *server);
void shale_animation_defer_watchdog(struct shale_server *server, bool any_active);
void shale_toplevel_apply_animated_box(struct shale_toplevel *toplevel, struct wlr_box box);
bool shale_toplevel_is_managed(const struct shale_toplevel *toplevel);
struct wlr_box shale_toplevel_current_box(struct shale_toplevel *toplevel, bool *ok);
void shale_toplevel_start_open_animation(struct shale_toplevel *toplevel);
void shale_toplevel_start_close_snapshot(struct shale_toplevel *toplevel);

/* What window_picture.c needs of an animation. The frame at a time: how far it is, with its curve,
 * and done at the end, which is exactly at the target. An opacity stays within 0 and 1, also when
 * the target of a profile does not. */
double shale_anim_eased(const struct shale_animation_state *anim, uint32_t now, bool *done);
struct wlr_box shale_anim_frame_box(const struct shale_animation_state *anim, double eased,
				    bool done);
double shale_anim_frame_opacity(const struct shale_animation_state *anim, double eased, bool done);
/* Where a window waits while it takes its new size: it moves first along an axis on which it grows,
 * and last along one on which it shrinks. So it never reaches over its old and its new box, which
 * would draw a frame on the monitor beside it. */
struct shale_ipoint shale_anim_resize_position(const struct shale_animation_state *anim,
					       struct shale_ipoint from, struct shale_ipoint to);

/* window_picture.c */
/* Animates a retained buffer snapshot in parent-relative coordinates. The
 * snapshot self-destructs. False: there is none, as with zero tracks or duration. */
bool shale_scene_start_close_snapshot(struct shale_server *server, struct wlr_scene_tree *parent,
				      struct wlr_scene_node *source_root, struct wlr_box box_from,
				      struct wlr_box box_to, uint32_t tracks, double opacity_from,
				      double opacity_to, uint32_t duration_ms,
				      struct shale_curve curve);
/* A window has one old picture at most, to the end of the change of its box. */
void shale_toplevel_leave_picture(struct shale_toplevel *toplevel);
void shale_toplevel_drop_picture(struct shale_toplevel *toplevel);
void shale_toplevel_leave_cover(struct shale_toplevel *toplevel);
void shale_toplevel_drop_cover(struct shale_toplevel *toplevel);
void shale_toplevel_place_cover(struct shale_toplevel *toplevel, struct shale_isize box, bool fades,
				const struct wlr_box *limits, int radius);
void shale_toplevel_place_picture(struct shale_toplevel *toplevel, struct shale_isize box,
				  struct shale_isize content, const struct wlr_box *limits,
				  int radius);
void shale_scene_close_snapshots_finish(struct shale_server *server);
/* False: none is there any more. */
bool shale_close_snapshots_tick(struct shale_server *server, uint32_t now);

/* window_effects.c */
void shale_effects_apply_toplevel(struct shale_toplevel *toplevel);
void shale_effects_apply_all(struct shale_server *server);
void shale_toplevel_apply_rule_effects(struct shale_toplevel *toplevel);
void shale_rule_effects_apply_all(struct shale_server *server);
void shale_opacity_set_buffer(struct wlr_scene_buffer *buffer, int sx, int sy, void *data);
struct wlr_box shale_toplevel_effect_box(struct shale_toplevel *toplevel);

#endif /* SHALE_RENDER_RENDER_H */
