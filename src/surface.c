#include <assert.h>
#include <math.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <wayland-util.h>
#include <scenefx/types/fx/clipped_region.h>
#include <scenefx/types/wlr_scene.h>
#include <wlr/types/wlr_alpha_modifier_v1.h>
#include <wlr/types/wlr_buffer.h>
#include <wlr/types/wlr_compositor.h>
#include <wlr/types/wlr_ext_foreign_toplevel_list_v1.h>
#include <wlr/types/wlr_foreign_toplevel_management_v1.h>
#include <wlr/types/wlr_layer_shell_v1.h>
#include <wlr/types/wlr_output.h>
#include <wlr/types/wlr_xdg_activation_v1.h>
#include <wlr/types/wlr_xdg_shell.h>

#include "shale.h"

struct opacity_ctx {
	struct shale_toplevel *toplevel;
	float opacity;
	int corner_radius;
	bool blur;
};

struct animation_tick_ctx {
	uint32_t now;
	bool any_active;
};

static struct shale_desktop *
config_desktop_for_toplevel(struct shale_toplevel *toplevel);
static int effect_border_width(struct shale_toplevel *toplevel);
static void shale_blur_update(struct shale_toplevel *toplevel, bool enabled,
			      int corner_radius, struct wlr_box box);
static void unmanage_toplevel(struct shale_toplevel *toplevel);
static void animation_schedule(struct shale_server *server);
static int clamp_corner_radius(int radius, int width, int height);
static struct wlr_box effect_outer_box(struct shale_toplevel *toplevel);
void shale_foreign_toplevel_update(struct shale_toplevel *toplevel);

static void set_buffer_opacity(struct wlr_scene_buffer *buffer, int sx, int sy,
			       void *data) {
	struct opacity_ctx *ctx = data;
	(void)sx;
	(void)sy;

	struct wlr_scene_surface *scene_surface =
	    wlr_scene_surface_try_from_buffer(buffer);

	float opacity = ctx->opacity;
	if (scene_surface != NULL) {
		const struct wlr_alpha_modifier_surface_v1_state *alpha_state =
		    wlr_alpha_modifier_v1_get_surface_state(
			scene_surface->surface);
		if (alpha_state != NULL) {
			opacity *= (float)alpha_state->multiplier;
		}
	}
	wlr_scene_buffer_set_opacity(buffer, opacity);

	/* Popups (dropdowns/tooltips/context menus) are children of the same
	 * scene_tree as their parent toplevel but must not inherit its corner
	 * rounding. */
	bool is_popup = scene_surface != NULL &&
			wlr_xdg_popup_try_from_wlr_surface(
			    scene_surface->surface) != NULL;
	if (!is_popup) {
		wlr_scene_buffer_set_corner_radii(buffer,
						  corner_radii_all(ctx->corner_radius));
	}
	if (ctx->blur && ctx->toplevel != NULL && ctx->toplevel->blur != NULL &&
	    shale_toplevel_effective_blur_ignore_transparent(ctx->toplevel)) {
		if (scene_surface != NULL &&
		    scene_surface->surface ==
			shale_toplevel_surface(ctx->toplevel)) {
			wlr_scene_blur_set_transparency_mask_source(
			    ctx->toplevel->blur, buffer);
		}
	}
}

struct content_crop_ctx {
	struct wlr_surface *surface;
	struct wlr_fbox src_box;
	bool has_crop;
	int offset_x;
	int offset_y;
	int dest_w;
	int dest_h;
};

static void apply_content_crop(struct wlr_scene_buffer *buffer, int sx,
				int sy, void *data) {
	struct content_crop_ctx *ctx = data;
	(void)sx;
	(void)sy;
	struct wlr_scene_surface *scene_surface =
	    wlr_scene_surface_try_from_buffer(buffer);
	if (ctx->has_crop && scene_surface != NULL &&
	    scene_surface->surface == ctx->surface) {
		wlr_scene_buffer_set_source_box(buffer, &ctx->src_box);
		wlr_scene_node_set_position(&buffer->node, ctx->offset_x,
					    ctx->offset_y);
	}
	/* dest_size must always be set explicitly alongside any src_box crop:
	 * per wlroots' render math, an unset dest_size with a crop in effect
	 * scales the *cropped* region up to the buffer's full natural size,
	 * not 1:1 -- for a margin-padded client that means the (correctly
	 * cropped) visible content gets stretched past the intended box by
	 * roughly the margin fraction the instant dest_size isn't freshly
	 * driven by an active scale animation (e.g. a static dialog, or any
	 * window between animations), overshooting the border/gap on the
	 * bottom/right. Always pairing dest_size with the crop here, from a
	 * single call site, avoids that gap ever opening up again. */
	wlr_scene_buffer_set_dest_size(buffer, ctx->dest_w, ctx->dest_h);
}

/* A GTK4/libadwaita client's natural buffer includes an invisible CSD
 * drop-shadow margin around its actual content -- xdg_surface.geometry
 * declares the content-only rect within that padded buffer (a plain client
 * like Alacritty has no margin, so geometry == the whole buffer for it).
 * wlr_scene_xdg_surface_create() shifts the surface's scene subtree by
 * (-geometry.x, -geometry.y) so the *unscaled* buffer's visible content
 * aligns with the toplevel's own origin, but says nothing about the
 * buffer's own box for sizing (wlr_scene_buffer_set_dest_size()) or corner-
 * radius rounding (wlr_scene_buffer_set_corner_radius()) purposes -- both
 * of those operate on the buffer's own full (margin-included) box, so a
 * margin-padded client permanently under-fills its target box slightly
 * (the margin gets scaled/counted as if it were content) and rounds its
 * corners out in the invisible padding instead of at the visible edge.
 * Cropping the buffer to exactly the geometry rect via
 * wlr_scene_buffer_set_source_box() removes the margin from consideration
 * entirely: dest_size and corner-radius calls elsewhere then operate on
 * what's actually visible, and the position only needs a fixed correction
 * (+geometry.x, +geometry.y, canceling wlroots' own offset) rather than a
 * scale-dependent one. Must be reapplied on every commit (not just once):
 * a client commit resets this node's position back to wlroots' raw
 * unscaled offset on its own, via wlroots' internal clip handling.
 *
 * dest_w/dest_h is the target *content* size (border already excluded, same
 * convention as animation_apply_box's width/height) for whatever's calling
 * this right now -- crop and size are set together, from this one call
 * site, so they can never disagree about what "correct" looks like. */
static void sync_toplevel_content_crop(struct shale_toplevel *toplevel,
				       int dest_w, int dest_h) {
	if (toplevel == NULL || toplevel->scene_tree == NULL) {
		return;
	}
	struct content_crop_ctx ctx = {
	    .surface = shale_toplevel_surface(toplevel),
	    .dest_w = dest_w,
	    .dest_h = dest_h,
	};
	if (toplevel->xdg_toplevel != NULL) {
		struct wlr_box geo = toplevel->xdg_toplevel->base->geometry;
		if (geo.width > 0 && geo.height > 0) {
			ctx.has_crop = true;
			ctx.src_box = (struct wlr_fbox){.x = geo.x,
							.y = geo.y,
							.width = geo.width,
							.height = geo.height};
			ctx.offset_x = geo.x;
			ctx.offset_y = geo.y;
		}
	}
	wlr_scene_node_for_each_buffer(&toplevel->scene_tree->node,
				       apply_content_crop, &ctx);
}

static bool surface_is_fully_opaque(struct wlr_surface *surface) {
	if (surface == NULL || surface->current.width <= 0 ||
	    surface->current.height <= 0) {
		return false;
	}
	pixman_box32_t full_surface = {
	    .x1 = 0,
	    .y1 = 0,
	    .x2 = surface->current.width,
	    .y2 = surface->current.height,
	};
	return pixman_region32_contains_rectangle(
		   &surface->opaque_region, &full_surface) == PIXMAN_REGION_IN;
}

static bool toplevel_blur_can_be_seen(struct shale_toplevel *toplevel,
				      int corner_radius) {
	return corner_radius > 0 ||
	       shale_toplevel_render_opacity(toplevel) < 1.0 ||
	       !surface_is_fully_opaque(shale_toplevel_surface(toplevel));
}

/* A tiled toplevel that isn't mid-animation can never have anything but the
 * output background under it -- tiling is mutually exclusive by definition,
 * so it's safe to blur only the bottom layer instead of the live composited
 * scene. Floating/scratchpad toplevels and anything mid-animation can
 * transiently overlap other content, so they need the full live blur. */
static bool toplevel_could_overlap(struct shale_toplevel *toplevel) {
	if (toplevel->floating_entry != NULL ||
	    toplevel->scratchpad_entry != NULL) {
		return true;
	}
	return toplevel->anim.active;
}

static bool animation_equal(struct shale_animation_effect a,
			    struct shale_animation_effect b) {
	return a.window_open == b.window_open &&
	       a.window_close == b.window_close && a.move == b.move &&
	       a.resize == b.resize && a.workspace == b.workspace;
}

static uint32_t now_msec(void) {
	struct timespec ts;
	clock_gettime(CLOCK_MONOTONIC, &ts);
	return (uint32_t)(ts.tv_sec * 1000u + ts.tv_nsec / 1000000u);
}

static double anim_state_progress(const struct shale_animation_state *anim,
				  uint32_t now) {
	if (anim == NULL || !anim->active || anim->duration_ms == 0) {
		return 1.0;
	}
	uint32_t elapsed = now - anim->start_ms;
	if (elapsed >= anim->duration_ms) {
		return 1.0;
	}
	return (double)elapsed / (double)anim->duration_ms;
}

static double lerp(double a, double b, double t) { return a + (b - a) * t; }

static struct wlr_box lerp_box(struct wlr_box a, struct wlr_box b, double t) {
	return (struct wlr_box){
	    .x = (int)lround(lerp(a.x, b.x, t)),
	    .y = (int)lround(lerp(a.y, b.y, t)),
	    .width = (int)lround(lerp(a.width, b.width, t)),
	    .height = (int)lround(lerp(a.height, b.height, t)),
	};
}

struct wlr_box shale_toplevel_current_animated_box(struct shale_toplevel *toplevel,
						   struct wlr_box fallback) {
	if (toplevel == NULL || !toplevel->anim.active ||
	    !(toplevel->anim.tracks & SHALE_ANIM_TRACK_SCALE)) {
		return fallback;
	}
	const struct shale_animation_state *anim = &toplevel->anim;
	double raw_t = anim_state_progress(anim, now_msec());
	if (raw_t >= 1.0) {
		return anim->box_to;
	}
	double eased = shale_curve_eval(anim->curve, raw_t);
	return lerp_box(anim->box_from, anim->box_to, eased);
}

static double anim_opacity_at(const struct shale_animation_state *anim,
			      double eased) {
	double opacity = lerp(anim->opacity_from, anim->opacity_to, eased);
	double lo = fmin(anim->opacity_from, anim->opacity_to);
	double hi = fmax(anim->opacity_from, anim->opacity_to);
	if (opacity < lo)
		opacity = lo;
	if (opacity > hi)
		opacity = hi;
	if (opacity < 0.0)
		opacity = 0.0;
	if (opacity > 1.0)
		opacity = 1.0;
	return opacity;
}

double shale_toplevel_render_opacity(struct shale_toplevel *toplevel) {
	double target = shale_toplevel_effective_opacity(toplevel);
	if (toplevel == NULL || !toplevel->anim.active ||
	    !(toplevel->anim.tracks & SHALE_ANIM_TRACK_OPACITY)) {
		return target;
	}
	double eased =
	    shale_curve_eval(toplevel->anim.curve,
			     anim_state_progress(&toplevel->anim, now_msec()));
	return anim_opacity_at(&toplevel->anim, eased);
}

static void schedule_effect_frame(struct shale_server *server) {
	if (server == NULL) {
		return;
	}
	struct shale_output *output;
	wl_list_for_each(output, &server->outputs, link) {
		wlr_output_schedule_frame(output->wlr_output);
	}
}

static void animation_apply_box(struct shale_toplevel *toplevel,
				struct wlr_box box) {
	if (toplevel == NULL || toplevel->scene_tree == NULL) {
		return;
	}
	int bw = effect_border_width(toplevel);
	int width = 1;
	if (box.width > bw * 2) {
		width = box.width - bw * 2;
	}
	int height = 1;
	if (box.height > bw * 2) {
		height = box.height - bw * 2;
	}
	wlr_scene_node_set_position(&toplevel->scene_tree->node, box.x + bw,
				    box.y + bw);
	sync_toplevel_content_crop(toplevel, width, height);
	bool focused = shale_toplevel_is_focused(toplevel->server, toplevel);
	shale_border_update_box(toplevel, box, focused, false, bw == 0);
	shale_blur_update(toplevel, shale_toplevel_effective_blur(toplevel),
			  shale_toplevel_effective_corner_radius(toplevel),
			  box);
	schedule_effect_frame(toplevel->server);
}

static void anim_finish(struct shale_toplevel *toplevel) {
	struct shale_animation_state *anim = &toplevel->anim;
	void (*on_complete)(struct shale_toplevel *, void *) =
	    anim->on_complete;
	void *on_complete_data = anim->on_complete_data;
	anim->active = false;
	anim->tracks = 0;
	anim->on_complete = NULL;
	anim->on_complete_data = NULL;
	if (on_complete != NULL) {
		on_complete(toplevel, on_complete_data);
	}
}

static void animation_apply_one(struct shale_toplevel *toplevel, uint32_t now,
				bool *any_active) {
	if (toplevel == NULL || toplevel->scene_tree == NULL ||
	    !toplevel->anim.active) {
		return;
	}
	struct shale_animation_state *anim = &toplevel->anim;
	double raw_t = anim_state_progress(anim, now);
	double eased = shale_curve_eval(anim->curve, raw_t);
	bool done = raw_t >= 1.0;

	if (anim->tracks & SHALE_ANIM_TRACK_OPACITY) {
		double opacity = anim_opacity_at(anim, eased);
		if (done) {
			opacity = anim->opacity_to;
		}
		int corner_radius =
		    shale_toplevel_effective_corner_radius(toplevel);
		bool blur = shale_toplevel_effective_blur(toplevel);
		struct wlr_box outer_box = effect_outer_box(toplevel);
		corner_radius = clamp_corner_radius(corner_radius,
						    outer_box.width,
						    outer_box.height);
		struct opacity_ctx ctx = {
		    .toplevel = toplevel,
		    .opacity = (float)opacity,
		    .corner_radius = corner_radius,
		    .blur = blur,
		};
		wlr_scene_node_for_each_buffer(&toplevel->scene_tree->node,
					       set_buffer_opacity, &ctx);
		/* Keep the blur node's alpha fading in lockstep with opacity
		 * so a blur-only backdrop doesn't stay at full strength while
		 * the content has already faded, then pop off abruptly when
		 * the animation completes. */
		shale_blur_update(toplevel, blur, corner_radius, outer_box);
		if (toplevel->blur != NULL) {
			wlr_scene_blur_set_alpha(toplevel->blur, (float)opacity);
		}
		if (toplevel->node != NULL) {
			shale_border_update(toplevel,
					    shale_toplevel_is_focused(
						toplevel->server, toplevel));
		} else if (toplevel->scratchpad_entry != NULL) {
			shale_border_update_box(toplevel,
						toplevel->scratchpad_box,
						shale_toplevel_is_focused(
						    toplevel->server, toplevel),
						false, false);
		}
	}
	if (anim->tracks & (SHALE_ANIM_TRACK_SCALE)) {
		struct wlr_box box =
		    lerp_box(anim->box_from, anim->box_to, eased);
		if (done) {
			box = anim->box_to;
		}
		animation_apply_box(toplevel, box);
	}

	if (done) {
		anim_finish(toplevel);
	} else {
		*any_active = true;
	}
}

static void animation_apply_leaf(struct shale_node *n, void *data) {
	if (n->client == NULL) {
		return;
	}
	struct animation_tick_ctx *ctx = data;
	animation_apply_one(n->client, ctx->now, &ctx->any_active);
}

static void set_layer_buffer_opacity(struct wlr_scene_buffer *buffer, int sx,
				     int sy, void *data) {
	(void)sx;
	(void)sy;
	wlr_scene_buffer_set_opacity(buffer, *(float *)data);
}

static void set_layer_buffer_dest_size(struct wlr_scene_buffer *buffer, int sx,
				       int sy, void *data) {
	(void)sx;
	(void)sy;
	struct wlr_box *box = data;
	wlr_scene_buffer_set_dest_size(buffer, box->width, box->height);
}

static void layer_animation_apply_one(struct shale_layer_surface *surface,
				      uint32_t now, bool *any_active) {
	if (surface == NULL || !surface->anim.active ||
	    surface->scene_layer_surface == NULL ||
	    surface->scene_layer_surface->tree == NULL) {
		return;
	}
	struct shale_animation_state *anim = &surface->anim;
	double raw_t = anim_state_progress(anim, now);
	bool done = raw_t >= 1.0;
	if (anim->tracks & SHALE_ANIM_TRACK_OPACITY) {
		double eased = shale_curve_eval(anim->curve, raw_t);
		float opacity = (float)anim_opacity_at(anim, eased);
		if (done) {
			opacity = (float)anim->opacity_to;
		}
		wlr_scene_node_for_each_buffer(
		    &surface->scene_layer_surface->tree->node,
		    set_layer_buffer_opacity, &opacity);
	}
	if (anim->tracks & SHALE_ANIM_TRACK_SCALE) {
		struct wlr_box box = anim->box_to;
		if (!done) {
			double eased = shale_curve_eval(anim->curve, raw_t);
			box = lerp_box(anim->box_from, anim->box_to, eased);
		}
		wlr_scene_node_set_position(
		    &surface->scene_layer_surface->tree->node, box.x, box.y);
		/* Zero dest size means "use the buffer's natural size" (see
		 * wlr_scene_buffer_set_dest_size) -- release the pin once the
		 * animation reaches box_to instead of leaving a stale forced
		 * size that would mismatch a later natural resize. */
		struct wlr_box dest_box = done ? (struct wlr_box){0} : box;
		wlr_scene_node_for_each_buffer(
		    &surface->scene_layer_surface->tree->node,
		    set_layer_buffer_dest_size, &dest_box);
	}
	if (done) {
		anim->active = false;
		anim->tracks = 0;
	} else {
		*any_active = true;
	}
}

/* Retained-buffer close/fade animation: captures every buffer under a scene
 * node into an independent snapshot tree (mirrors SwayFX's
 * view_save_buffer()/view_save_buffer_iterator(), tree/view.c) so the
 * animation runs on content the client can no longer touch, instead of on
 * the live client (which would otherwise stay focused/interactive and keep
 * committing frames for the whole animation). */
#define SHALE_CLOSE_SNAPSHOT_MAX_BUFFERS 16

struct shale_close_snapshot_buffer {
	struct wlr_scene_buffer *node;
	/* Position/size captured at snapshot time, relative to snap->tree.
	 * Re-derived every tick from the SCALE track's current box so a
	 * multi-buffer surface (subsurfaces) shrinks as one unit instead of
	 * just sliding its wrapper tree around. */
	struct wlr_box orig;
};

struct shale_close_snapshot {
	struct wl_list link; /* server->close_snapshots */
	struct wlr_scene_tree *tree;
	struct wlr_box orig_box; /* == anim.box_from; the box `orig` above is relative to */
	int buffer_count;
	struct shale_close_snapshot_buffer buffers[SHALE_CLOSE_SNAPSHOT_MAX_BUFFERS];
	struct shale_animation_state anim;
};

struct close_snapshot_capture_ctx {
	struct shale_close_snapshot *snap;
};

static void close_snapshot_capture_buffer(struct wlr_scene_buffer *buffer,
					  int sx, int sy, void *data) {
	struct close_snapshot_capture_ctx *ctx = data;
	struct shale_close_snapshot *snap = ctx->snap;
	if (buffer->buffer == NULL ||
	    snap->buffer_count >= SHALE_CLOSE_SNAPSHOT_MAX_BUFFERS) {
		return;
	}
	struct wlr_scene_buffer *copy = wlr_scene_buffer_create(snap->tree, NULL);
	if (copy == NULL) {
		return;
	}
	int dst_w = buffer->dst_width > 0 ? buffer->dst_width : buffer->buffer->width;
	int dst_h = buffer->dst_height > 0 ? buffer->dst_height
					   : buffer->buffer->height;
	wlr_scene_buffer_set_dest_size(copy, dst_w, dst_h);
	wlr_scene_buffer_set_opaque_region(copy, &buffer->opaque_region);
	wlr_scene_buffer_set_opacity(copy, buffer->opacity);
	wlr_scene_buffer_set_filter_mode(copy, buffer->filter_mode);
	wlr_scene_buffer_set_transfer_function(copy, buffer->transfer_function);
	wlr_scene_buffer_set_primaries(copy, buffer->primaries);
	wlr_scene_buffer_set_source_box(copy, &buffer->src_box);
	wlr_scene_node_set_position(&copy->node, sx, sy);
	wlr_scene_buffer_set_transform(copy, buffer->transform);
	wlr_scene_buffer_set_buffer(copy, buffer->buffer);
	wlr_scene_buffer_set_corner_radii(copy, buffer->corners);

	struct shale_close_snapshot_buffer *rec =
	    &snap->buffers[snap->buffer_count++];
	rec->node = copy;
	rec->orig = (struct wlr_box){
	    .x = sx, .y = sy, .width = dst_w, .height = dst_h};
}

static void close_snapshot_apply_opacity(struct wlr_scene_buffer *buffer,
					 int sx, int sy, void *data) {
	(void)sx;
	(void)sy;
	wlr_scene_buffer_set_opacity(buffer, *(float *)data);
}

void shale_scene_start_close_snapshot(struct shale_server *server,
				      struct wlr_scene_tree *parent,
				      struct wlr_scene_node *source_root,
				      struct wlr_box box_from,
				      struct wlr_box box_to, uint32_t tracks,
				      double opacity_from, double opacity_to,
				      uint32_t duration_ms,
				      struct shale_curve curve) {
	if (server == NULL || parent == NULL || source_root == NULL ||
	    tracks == 0 || duration_ms == 0) {
		return;
	}
	struct shale_close_snapshot *snap = shale_xcalloc(1, sizeof(*snap));
	if (snap == NULL) {
		return;
	}
	snap->tree = wlr_scene_tree_create(parent);
	if (snap->tree == NULL) {
		free(snap);
		return;
	}
	struct close_snapshot_capture_ctx capture_ctx = {.snap = snap};
	wlr_scene_node_for_each_buffer(source_root, close_snapshot_capture_buffer,
				       &capture_ctx);
	if (snap->buffer_count == 0) {
		/* Nothing was ever committed (e.g. closed before its first
		 * commit) -- nothing to animate. */
		wlr_scene_node_destroy(&snap->tree->node);
		free(snap);
		return;
	}
	snap->orig_box = box_from;
	wlr_scene_node_set_position(&snap->tree->node, box_from.x, box_from.y);
	snap->anim = (struct shale_animation_state){
	    .active = true,
	    .tracks = tracks,
	    .start_ms = now_msec(),
	    .duration_ms = duration_ms,
	    .curve = curve,
	    .opacity_from = opacity_from,
	    .opacity_to = opacity_to,
	    .box_from = box_from,
	    .box_to = box_to,
	};
	wl_list_insert(&server->close_snapshots, &snap->link);
	animation_schedule(server);
}

static void close_snapshot_destroy(struct shale_close_snapshot *snap) {
	wl_list_remove(&snap->link);
	wlr_scene_node_destroy(&snap->tree->node);
	free(snap);
}

static void close_snapshot_tick(struct shale_close_snapshot *snap,
				uint32_t now, bool *any_active) {
	struct shale_animation_state *anim = &snap->anim;
	double raw_t = anim_state_progress(anim, now);
	bool done = raw_t >= 1.0;
	double eased = shale_curve_eval(anim->curve, raw_t);

	if (anim->tracks & SHALE_ANIM_TRACK_OPACITY) {
		float opacity =
		    done ? (float)anim->opacity_to
			 : (float)anim_opacity_at(anim, eased);
		wlr_scene_node_for_each_buffer(&snap->tree->node,
					       close_snapshot_apply_opacity,
					       &opacity);
	}
	if (anim->tracks & SHALE_ANIM_TRACK_SCALE) {
		struct wlr_box box =
		    done ? anim->box_to : lerp_box(anim->box_from, anim->box_to, eased);
		wlr_scene_node_set_position(&snap->tree->node, box.x, box.y);
		/* Scale every captured buffer's position/size in lockstep so
		 * a multi-buffer surface shrinks/grows as one rigid unit
		 * around snap->orig_box, matching animation_apply_box()'s
		 * treatment of a live toplevel's content. */
		double scale_x = snap->orig_box.width > 0
				     ? (double)box.width / snap->orig_box.width
				     : 1.0;
		double scale_y = snap->orig_box.height > 0
				     ? (double)box.height / snap->orig_box.height
				     : 1.0;
		for (int i = 0; i < snap->buffer_count; i++) {
			struct shale_close_snapshot_buffer *rec =
			    &snap->buffers[i];
			int x = (int)lround(rec->orig.x * scale_x);
			int y = (int)lround(rec->orig.y * scale_y);
			int w = (int)lround(rec->orig.width * scale_x);
			int h = (int)lround(rec->orig.height * scale_y);
			if (w < 1) {
				w = 1;
			}
			if (h < 1) {
				h = 1;
			}
			wlr_scene_node_set_position(&rec->node->node, x, y);
			wlr_scene_buffer_set_dest_size(rec->node, w, h);
		}
	}
	if (done) {
		close_snapshot_destroy(snap);
	} else {
		*any_active = true;
	}
}

bool shale_animation_tick(struct shale_server *server) {
	if (server == NULL) {
		return false;
	}
	uint32_t now = now_msec();
	if (server->animation_tick_valid && server->animation_tick_ms == now) {
		return server->animation_tick_any_active;
	}
	struct animation_tick_ctx ctx = {
	    .now = now,
	    .any_active = false,
	};
	for (struct shale_monitor *m = server->mon_head; m != NULL;
	     m = m->next) {
		for (struct shale_desktop *d = m->desk_head; d != NULL;
		     d = d->next) {
			shale_tree_for_each_leaf(d->root, animation_apply_leaf,
						 &ctx);
		}
	}
	struct shale_floating_entry *entry;
	wl_list_for_each(entry, &server->floating.entries, link) {
		animation_apply_one(entry->toplevel, ctx.now, &ctx.any_active);
	}
	struct shale_scratchpad_entry *scratch;
	wl_list_for_each(scratch, &server->scratchpad.entries, link) {
		animation_apply_one(scratch->toplevel, ctx.now,
				    &ctx.any_active);
	}
	struct shale_layer_surface *layer_surface;
	wl_list_for_each(layer_surface, &server->layer_surfaces, link) {
		layer_animation_apply_one(layer_surface, ctx.now,
					  &ctx.any_active);
	}
	struct shale_close_snapshot *snap, *snap_tmp;
	wl_list_for_each_safe(snap, snap_tmp, &server->close_snapshots, link) {
		close_snapshot_tick(snap, ctx.now, &ctx.any_active);
	}
	server->animation_tick_valid = true;
	server->animation_tick_ms = now;
	server->animation_tick_any_active = ctx.any_active;
	return ctx.any_active;
}

#define SHALE_ANIMATION_WATCHDOG_MS 200

static int animation_timer_cb(void *data) {
	struct shale_server *server = data;
	bool any_active = shale_animation_tick(server);
	schedule_effect_frame(server);
	if (any_active) {
		wl_event_source_timer_update(server->animation_timer,
					     SHALE_ANIMATION_WATCHDOG_MS);
	}
	return 0;
}

void shale_animation_init(struct shale_server *server) {
	struct wl_event_loop *loop =
	    wl_display_get_event_loop(server->wl_display);
	server->animation_timer =
	    wl_event_loop_add_timer(loop, animation_timer_cb, server);
	wl_list_init(&server->close_snapshots);
}

static void animation_schedule(struct shale_server *server) {
	schedule_effect_frame(server);
	if (server != NULL && server->animation_timer != NULL) {
		wl_event_source_timer_update(server->animation_timer,
					     SHALE_ANIMATION_WATCHDOG_MS);
	}
}

void shale_animation_defer_watchdog(struct shale_server *server,
				    bool any_active) {
	if (server == NULL || server->animation_timer == NULL) {
		return;
	}
	int timeout = 0;
	if (any_active) {
		timeout = SHALE_ANIMATION_WATCHDOG_MS;
	}
	wl_event_source_timer_update(server->animation_timer, timeout);
}

uint32_t shale_now_msec(void) { return now_msec(); }

void shale_animation_kick(struct shale_server *server) {
	animation_schedule(server);
}

struct shale_desktop *
shale_toplevel_config_desktop(struct shale_toplevel *toplevel) {
	return config_desktop_for_toplevel(toplevel);
}

static struct wlr_box toplevel_current_box(struct shale_toplevel *toplevel,
					   bool *ok) {
	if (toplevel->node != NULL) {
		*ok = toplevel->has_outer_box;
		return toplevel->last_outer_box;
	}
	*ok = toplevel->scratchpad_entry != NULL;
	return toplevel->scratchpad_box;
}

struct wlr_box
shale_anim_scaled_offset_box(struct wlr_box target,
			     const struct shale_anim_kind_spec *spec) {
	double scale = spec->scale_from;
	if (scale <= 0.0 || scale > 1.0) {
		scale = 1.0;
	}
	int shrink_w = (int)lround(target.width * (1.0 - scale) / 2.0);
	int shrink_h = (int)lround(target.height * (1.0 - scale) / 2.0);
	struct wlr_box box = {
	    .x = target.x + shrink_w + spec->offset_dx,
	    .y = target.y + shrink_h + spec->offset_dy,
	    .width = 1,
	    .height = 1,
	};
	if (target.width > shrink_w * 2) {
		box.width = target.width - shrink_w * 2;
	}
	if (target.height > shrink_h * 2) {
		box.height = target.height - shrink_h * 2;
	}
	return box;
}

static struct shale_anim_kind_spec
toplevel_resolve_kind(struct shale_toplevel *toplevel,
		      enum shale_anim_kind kind) {
	struct shale_animation_effect legacy = toplevel->applied_animation;
	if (toplevel->node != NULL) {
		legacy = shale_node_effective_animation(toplevel->server,
							toplevel->node);
	}
	int legacy_dur = legacy.window_close;
	if (kind == SHALE_ANIM_KIND_OPEN || kind == SHALE_ANIM_KIND_SHOW) {
		legacy_dur = legacy.window_open;
	}
	return shale_animation_resolve(toplevel, kind, legacy_dur);
}

/* Shared by open/show (both structurally identical per the profile table)
 * and by scratchpad/workspace show. */
static void toplevel_start_enter_animation(struct shale_toplevel *toplevel,
					   enum shale_anim_kind kind) {
	if (toplevel == NULL || toplevel->scene_tree == NULL) {
		return;
	}
	struct shale_anim_kind_spec spec =
	    toplevel_resolve_kind(toplevel, kind);
	uint32_t tracks = spec.tracks;
	bool have_box;
	struct wlr_box target = toplevel_current_box(toplevel, &have_box);
	if (!have_box) {
		tracks &= ~SHALE_ANIM_TRACK_SCALE;
	}
	if (spec.duration_ms == 0 || tracks == 0) {
		return;
	}
	struct shale_animation_state *anim = &toplevel->anim;
	*anim = (struct shale_animation_state){
	    .active = true,
	    .tracks = tracks,
	    .start_ms = now_msec(),
	    .duration_ms = spec.duration_ms,
	    .curve = spec.curve,
	};
	if (tracks & SHALE_ANIM_TRACK_OPACITY) {
		anim->opacity_from = spec.opacity_from;
		anim->opacity_to = shale_toplevel_effective_opacity(toplevel);
	}
	if (tracks & SHALE_ANIM_TRACK_SCALE) {
		anim->box_from = shale_anim_scaled_offset_box(target, &spec);
		anim->box_to = target;
	}
	animation_schedule(toplevel->server);
}

static void toplevel_start_open_animation(struct shale_toplevel *toplevel) {
	toplevel_start_enter_animation(toplevel, SHALE_ANIM_KIND_OPEN);
}

void shale_toplevel_start_show_animation(struct shale_toplevel *toplevel) {
	toplevel_start_enter_animation(toplevel, SHALE_ANIM_KIND_SHOW);
}

void shale_toplevel_start_geometry_animation(struct shale_toplevel *toplevel,
					     struct wlr_box from,
					     struct wlr_box to,
					     uint32_t duration_ms,
					     struct shale_curve curve) {
	if (toplevel == NULL || duration_ms == 0) {
		return;
	}
	struct shale_animation_state *anim = &toplevel->anim;
	*anim = (struct shale_animation_state){
	    .active = true,
	    .tracks = SHALE_ANIM_TRACK_SCALE,
	    .start_ms = now_msec(),
	    .duration_ms = duration_ms,
	    .curve = curve,
	    .box_from = from,
	    .box_to = to,
	};
	animation_schedule(toplevel->server);
}

/* Called from the real unmap handler (client unmapped its surface, whether
 * because the compositor asked it to close/die or the client quit on its
 * own -- SwayFX and Mango both key their close/fade-out animation off the
 * real unmap for exactly this reason, not off who requested it). Snapshots
 * whatever content was still live into an independent, self-animating scene
 * subtree, so the animation runs on retained pixels instead of the (by this
 * point already-gone-or-going) live client. Must run before any tree/focus
 * teardown so the content is still there to capture. */
void shale_toplevel_start_close_snapshot(struct shale_toplevel *toplevel) {
	if (toplevel->scene_tree == NULL) {
		return;
	}
	struct shale_anim_kind_spec spec =
	    toplevel_resolve_kind(toplevel, SHALE_ANIM_KIND_CLOSE);
	if (spec.duration_ms == 0 || spec.tracks == 0) {
		return;
	}
	uint32_t tracks = spec.tracks;
	bool have_box;
	struct wlr_box outer_from = toplevel_current_box(toplevel, &have_box);
	if (!have_box) {
		tracks &= ~SHALE_ANIM_TRACK_SCALE;
	}
	int bw = effect_border_width(toplevel);
	struct wlr_box content_from = {
	    .x = outer_from.x + bw,
	    .y = outer_from.y + bw,
	    .width = outer_from.width > bw * 2 ? outer_from.width - bw * 2 : 1,
	    .height = outer_from.height > bw * 2 ? outer_from.height - bw * 2 : 1,
	};
	struct wlr_box content_to =
	    (tracks & SHALE_ANIM_TRACK_SCALE)
		? shale_anim_scaled_offset_box(content_from, &spec)
		: content_from;
	double opacity_from = shale_toplevel_effective_opacity(toplevel);
	shale_scene_start_close_snapshot(
	    toplevel->server,
	    shale_fx_layer(toplevel->server, SHALE_FX_FADE),
	    &toplevel->scene_tree->node, content_from, content_to, tracks,
	    opacity_from, spec.opacity_to, spec.duration_ms, spec.curve);
}

static void corner_masks_clear(struct shale_toplevel *toplevel) {
	if (!toplevel->corner_masks_initialized) {
		return;
	}
	struct shale_corner_mask *mask, *tmp;
	wl_list_for_each_safe(mask, tmp, &toplevel->corner_masks, link) {
		wl_list_remove(&mask->link);
		wlr_scene_node_destroy(&mask->rect->node);
		free(mask);
	}
}

static int effect_border_width(struct shale_toplevel *toplevel) {
	if (toplevel == NULL) {
		return 0;
	}
	struct shale_node *n = toplevel->node;
	if (n == NULL) {
		struct shale_desktop *d =
		    shale_focused_desktop(toplevel->server);
		int bw = shale_config_get_int_for_desktop(toplevel->server, d,
							  "border_width", 2);
		if (bw > 0) {
			return bw;
		}
		return 0;
	}
	struct shale_desktop *d =
	    shale_node_owning_desktop(toplevel->server, n);
	bool hide = (d != NULL && d->layout == DESKTOP_MONOCLE &&
		     shale_config_get_bool_for_desktop(
			 toplevel->server, d, "borderless_monocle", true)) ||
		    n->state == NODE_FULLSCREEN ||
		    (n->flags & NODE_FLAG_BORDERLESS) != 0;
	if (hide) {
		return 0;
	}
	int bw = shale_config_get_int_for_desktop(toplevel->server, d,
						  "border_width", 2);
	if (bw > 0) {
		return bw;
	}
	return 0;
}

static struct shale_desktop *
config_desktop_for_toplevel(struct shale_toplevel *toplevel) {
	if (toplevel == NULL) {
		return NULL;
	}
	if (toplevel->node != NULL) {
		return shale_node_owning_desktop(toplevel->server,
						 toplevel->node);
	}
	return shale_focused_desktop(toplevel->server);
}

static int clamp_corner_radius(int radius, int width, int height) {
	if (radius < 0) {
		return 0;
	}
	if (radius > width / 2) {
		radius = width / 2;
	}
	if (radius > height / 2) {
		radius = height / 2;
	}
	return radius;
}

static struct wlr_box effect_outer_box(struct shale_toplevel *toplevel) {
	if (toplevel->node != NULL) {
		return toplevel->node->rectangle;
	}
	return toplevel->scratchpad_box;
}

/* SceneFX renders siblings in list order (bottom to top).  Keep the complete
 * window effect stack explicit so later-created decoration nodes cannot move
 * in front of content, and a focus/restack operation cannot move blur to the
 * wrong sampling point. */
static void restack_toplevel_effects(struct shale_toplevel *toplevel) {
	struct wlr_scene_node *anchor = NULL;
	if (toplevel->shadow != NULL) {
		wlr_scene_node_lower_to_bottom(&toplevel->shadow->node);
		anchor = &toplevel->shadow->node;
	}
	if (toplevel->blur != NULL) {
		if (anchor != NULL) {
			wlr_scene_node_place_above(&toplevel->blur->node, anchor);
		} else {
			wlr_scene_node_lower_to_bottom(&toplevel->blur->node);
		}
		anchor = &toplevel->blur->node;
	}
	for (int i = 0; i < 4; i++) {
		struct wlr_scene_node *nodes[] = {
		    toplevel->border[i] != NULL ? &toplevel->border[i]->node : NULL,
		    toplevel->border_corner[i] != NULL
			? &toplevel->border_corner[i]->node
			: NULL,
		};
		for (size_t j = 0; j < sizeof(nodes) / sizeof(nodes[0]); j++) {
			if (nodes[j] == NULL) {
				continue;
			}
			if (anchor != NULL) {
				wlr_scene_node_place_above(nodes[j], anchor);
			} else {
				wlr_scene_node_lower_to_bottom(nodes[j]);
			}
			anchor = nodes[j];
		}
	}
	if (toplevel->dim_overlay != NULL) {
		wlr_scene_node_raise_to_top(&toplevel->dim_overlay->node);
	}
	if (toplevel->corner_masks_initialized) {
		struct shale_corner_mask *mask;
		wl_list_for_each(mask, &toplevel->corner_masks, link) {
			wlr_scene_node_raise_to_top(&mask->rect->node);
		}
	}
}

void shale_corner_update(struct shale_toplevel *toplevel) {
	if (toplevel == NULL) {
		return;
	}
	corner_masks_clear(toplevel);
}

static void shale_blur_update(struct shale_toplevel *toplevel, bool enabled,
			      int corner_radius, struct wlr_box box) {
	if (toplevel == NULL || toplevel->scene_tree == NULL) {
		if (toplevel != NULL && toplevel->blur != NULL) {
			wlr_scene_node_set_enabled(&toplevel->blur->node,
						   false);
		}
		return;
	}
	bool visible = enabled && toplevel->scene_tree->node.enabled &&
		       toplevel_blur_can_be_seen(toplevel, corner_radius);
	if (!visible) {
		if (toplevel->blur != NULL) {
			wlr_scene_node_set_enabled(&toplevel->blur->node,
						   false);
		}
		return;
	}
	if (toplevel->blur == NULL) {
		toplevel->blur =
		    wlr_scene_blur_create(toplevel->scene_tree, 1, 1);
		wlr_scene_node_lower_to_bottom(&toplevel->blur->node);
	}
	int bw = effect_border_width(toplevel);
	int width = 1;
	if (box.width > bw * 2) {
		width = box.width - bw * 2;
	}
	int height = 1;
	if (box.height > bw * 2) {
		height = box.height - bw * 2;
	}
	corner_radius = clamp_corner_radius(corner_radius, width, height);
	struct shale_desktop *d = config_desktop_for_toplevel(toplevel);
	int configured_strength = shale_config_get_int_for_desktop(
	    toplevel->server, d, "blur.strength", -1);
	float strength = 1.0f;
	if (configured_strength >= 0) {
		strength = (float)configured_strength / 10.0f;
	}
	if (strength > 1.0f) {
		strength = 1.0f;
	}
	if (strength < 0.0f) {
		strength = 0.0f;
	}
	wlr_scene_blur_set_size(toplevel->blur, width, height);
	wlr_scene_blur_set_corner_radii(toplevel->blur,
					corner_radii_all(corner_radius));
	wlr_scene_blur_set_strength(toplevel->blur, strength);
	wlr_scene_blur_set_alpha(toplevel->blur, 1.0f);
	struct shale_node *xray_node = toplevel->node;
	bool xray_explicit = xray_node != NULL
				 ? xray_node->blur_xray_override
				 : toplevel->blur_xray_override;
	bool xray = shale_toplevel_effective_blur_xray(toplevel);
	if (!xray_explicit) {
		xray = xray || !toplevel_could_overlap(toplevel);
	}
	wlr_scene_blur_set_should_only_blur_bottom_layer(toplevel->blur, xray);
	wlr_scene_node_set_position(&toplevel->blur->node, 0, 0);
	wlr_scene_node_set_enabled(&toplevel->blur->node, true);
	restack_toplevel_effects(toplevel);
}

void shale_effects_apply_toplevel(struct shale_toplevel *toplevel) {
	if (toplevel == NULL || toplevel->scene_tree == NULL) {
		return;
	}
	struct shale_node *n = toplevel->node;
	double opacity = shale_toplevel_effective_opacity(toplevel);
	int corner_radius = shale_toplevel_effective_corner_radius(toplevel);
	bool blur = shale_toplevel_effective_blur(toplevel);
	struct shale_animation_effect animation = toplevel->applied_animation;
	bool initialized = toplevel->effects_initialized;
	double applied_opacity = toplevel->applied_opacity;
	int applied_corner_radius = toplevel->applied_corner_radius;
	bool applied_blur = toplevel->applied_blur;
	struct shale_animation_effect applied_animation =
	    toplevel->applied_animation;
	if (n != NULL) {
		animation = shale_node_effective_animation(toplevel->server, n);
		initialized = n->effects_initialized;
		applied_opacity = n->applied_opacity;
		applied_corner_radius = n->applied_corner_radius;
		applied_blur = n->applied_blur;
		applied_animation = n->applied_animation;
	}
	bool opacity_dirty = !initialized || applied_opacity != opacity;
	bool corner_dirty =
	    !initialized || applied_corner_radius != corner_radius;
	bool blur_dirty = !initialized || applied_blur != blur;
	bool animation_dirty =
	    !initialized || !animation_equal(applied_animation, animation);
	struct wlr_box outer_for_clamp = effect_outer_box(toplevel);
	shale_blur_update(toplevel, blur, corner_radius, outer_for_clamp);
	struct opacity_ctx ctx = {
	    .toplevel = toplevel,
	    .opacity = (float)shale_toplevel_render_opacity(toplevel),
	    .corner_radius = clamp_corner_radius(corner_radius,
						 outer_for_clamp.width,
						 outer_for_clamp.height),
	    .blur = blur,
	};
	if (toplevel->blur != NULL) {
		/* SceneFX stores a linked mask buffer.  Clear it before discovery so
		 * disabling ignore-transparent or replacing the client's main buffer
		 * cannot leave a stale linked node behind. */
		wlr_scene_blur_set_transparency_mask_source(toplevel->blur, NULL);
	}
	wlr_scene_node_for_each_buffer(&toplevel->scene_tree->node,
				       set_buffer_opacity, &ctx);
	struct wlr_box outer = effect_outer_box(toplevel);
	int crop_bw = effect_border_width(toplevel);
	int crop_w = outer.width > crop_bw * 2 ? outer.width - crop_bw * 2 : 1;
	int crop_h = outer.height > crop_bw * 2 ? outer.height - crop_bw * 2 : 1;
	sync_toplevel_content_crop(toplevel, crop_w, crop_h);
	if (opacity_dirty || corner_dirty || blur_dirty || animation_dirty) {
		schedule_effect_frame(toplevel->server);
	}
	if (n != NULL) {
		n->effects_initialized = true;
		n->applied_opacity = opacity;
		n->applied_corner_radius = corner_radius;
		n->applied_blur = blur;
		n->applied_animation = animation;
	} else {
		toplevel->effects_initialized = true;
		toplevel->applied_opacity = opacity;
		toplevel->applied_corner_radius = corner_radius;
		toplevel->applied_blur = blur;
		toplevel->applied_animation = animation;
	}
	shale_corner_update(toplevel);
	restack_toplevel_effects(toplevel);
}

static void apply_effects_leaf(struct shale_node *n, void *data) {
	(void)data;
	if (n->client != NULL) {
		shale_effects_apply_toplevel(n->client);
	}
}

void shale_effects_apply_all(struct shale_server *server) {
	shale_blur_apply_scene_data(server);
	for (struct shale_monitor *m = server->mon_head; m != NULL;
	     m = m->next) {
		for (struct shale_desktop *d = m->desk_head; d != NULL;
		     d = d->next) {
			shale_tree_for_each_leaf(d->root, apply_effects_leaf,
						 NULL);
		}
	}
	struct shale_floating_entry *entry;
	wl_list_for_each(entry, &server->floating.entries, link) {
		shale_effects_apply_toplevel(entry->toplevel);
	}
	struct shale_scratchpad_entry *scratch;
	wl_list_for_each(scratch, &server->scratchpad.entries, link) {
		shale_effects_apply_toplevel(scratch->toplevel);
	}
}

struct wlr_surface *shale_toplevel_surface(struct shale_toplevel *toplevel) {
	if (toplevel == NULL) {
		return NULL;
	}
	if (toplevel->xdg_toplevel != NULL) {
		return toplevel->xdg_toplevel->base->surface;
	}
	if (toplevel->xwayland_surface != NULL) {
		return toplevel->xwayland_surface->surface;
	}
	return NULL;
}

const char *shale_toplevel_app_id(struct shale_toplevel *toplevel) {
	if (toplevel == NULL) {
		return NULL;
	}
	if (toplevel->xdg_toplevel != NULL) {
		return toplevel->xdg_toplevel->app_id;
	}
	if (toplevel->xwayland_surface != NULL) {
		return toplevel->xwayland_surface->class;
	}
	return NULL;
}

const char *shale_toplevel_instance(struct shale_toplevel *toplevel) {
	if (toplevel != NULL && toplevel->xwayland_surface != NULL) {
		return toplevel->xwayland_surface->instance;
	}
	return "";
}

const char *shale_toplevel_title(struct shale_toplevel *toplevel) {
	if (toplevel == NULL) {
		return NULL;
	}
	if (toplevel->xdg_toplevel != NULL) {
		return toplevel->xdg_toplevel->title;
	}
	if (toplevel->xwayland_surface != NULL) {
		return toplevel->xwayland_surface->title;
	}
	return NULL;
}

void shale_toplevel_set_size(struct shale_toplevel *toplevel, int width,
			     int height) {
	if (width < 1)
		width = 1;
	if (height < 1)
		height = 1;
	if (toplevel->xdg_toplevel != NULL) {
		wlr_xdg_toplevel_set_size(toplevel->xdg_toplevel, width,
					  height);
	} else if (toplevel->xwayland_surface != NULL) {
		wlr_xwayland_surface_configure(
		    toplevel->xwayland_surface, toplevel->scene_tree->node.x,
		    toplevel->scene_tree->node.y, width, height);
	}
}

void shale_toplevel_set_activated(struct shale_toplevel *toplevel,
				  bool activated) {
	if (toplevel == NULL) {
		return;
	}
	if (toplevel->xdg_toplevel != NULL) {
		wlr_xdg_toplevel_set_activated(toplevel->xdg_toplevel,
					       activated);
	} else if (toplevel->xwayland_surface != NULL) {
		wlr_xwayland_surface_activate(toplevel->xwayland_surface,
					      activated);
	}
	if (toplevel->foreign_handle != NULL) {
		wlr_foreign_toplevel_handle_v1_set_activated(
		    toplevel->foreign_handle, activated);
	}
}

void shale_toplevel_set_fullscreen(struct shale_toplevel *toplevel,
				   bool fullscreen) {
	if (toplevel->xdg_toplevel != NULL) {
		wlr_xdg_toplevel_set_fullscreen(toplevel->xdg_toplevel,
						fullscreen);
	} else if (toplevel->xwayland_surface != NULL) {
		wlr_xwayland_surface_set_fullscreen(toplevel->xwayland_surface,
						    fullscreen);
	}
	if (toplevel->foreign_handle != NULL) {
		wlr_foreign_toplevel_handle_v1_set_fullscreen(
		    toplevel->foreign_handle, fullscreen);
	}
}

static void shale_toplevel_send_close_now(struct shale_toplevel *toplevel) {
	if (toplevel->xdg_toplevel != NULL) {
		wlr_xdg_toplevel_send_close(toplevel->xdg_toplevel);
	} else if (toplevel->xwayland_surface != NULL) {
		wlr_xwayland_surface_close(toplevel->xwayland_surface);
	}
}

static void foreign_toplevel_update_output(struct shale_toplevel *toplevel) {
	if (toplevel == NULL || toplevel->foreign_handle == NULL) {
		return;
	}
	struct shale_monitor *m =
	    shale_toplevel_monitor(toplevel->server, toplevel);
	struct wlr_output *output = NULL;
	if (m != NULL && m->output != NULL) {
		output = m->output->wlr_output;
	}
	if (output == toplevel->foreign_output) {
		return;
	}
	if (toplevel->foreign_output != NULL) {
		wlr_foreign_toplevel_handle_v1_output_leave(
		    toplevel->foreign_handle, toplevel->foreign_output);
	}
	toplevel->foreign_output = output;
	if (output != NULL) {
		wlr_foreign_toplevel_handle_v1_output_enter(
		    toplevel->foreign_handle, output);
	}
}

void shale_foreign_toplevel_update(struct shale_toplevel *toplevel) {
	if (toplevel == NULL) {
		return;
	}
	const char *title = shale_toplevel_title(toplevel);
	const char *app_id = shale_toplevel_app_id(toplevel);
	const char *safe_title = "";
	if (title != NULL) {
		safe_title = title;
	}
	const char *safe_app_id = "";
	if (app_id != NULL) {
		safe_app_id = app_id;
	}
	if (toplevel->foreign_handle != NULL) {
		wlr_foreign_toplevel_handle_v1_set_title(
		    toplevel->foreign_handle, safe_title);
		wlr_foreign_toplevel_handle_v1_set_app_id(
		    toplevel->foreign_handle, safe_app_id);
		wlr_foreign_toplevel_handle_v1_set_activated(
		    toplevel->foreign_handle,
		    shale_toplevel_is_focused(toplevel->server, toplevel));
		wlr_foreign_toplevel_handle_v1_set_fullscreen(
		    toplevel->foreign_handle,
		    toplevel->node != NULL &&
			toplevel->node->state == NODE_FULLSCREEN);
		foreign_toplevel_update_output(toplevel);
	}
	if (toplevel->ext_foreign_handle != NULL) {
		struct wlr_ext_foreign_toplevel_handle_v1_state state = {
		    .title = safe_title,
		    .app_id = safe_app_id,
		};
		wlr_ext_foreign_toplevel_handle_v1_update_state(
		    toplevel->ext_foreign_handle, &state);
	}
}

static void foreign_unlink_listeners(struct shale_toplevel *toplevel) {
	wl_list_remove(&toplevel->foreign_request_activate.link);
	wl_list_remove(&toplevel->foreign_request_close.link);
	wl_list_remove(&toplevel->foreign_request_fullscreen.link);
	wl_list_remove(&toplevel->foreign_request_maximize.link);
	wl_list_remove(&toplevel->foreign_request_minimize.link);
	wl_list_remove(&toplevel->foreign_handle_destroy.link);
}

static void ext_foreign_unlink_listener(struct shale_toplevel *toplevel) {
	wl_list_remove(&toplevel->ext_foreign_handle_destroy.link);
}

void shale_foreign_toplevel_destroy(struct shale_toplevel *toplevel) {
	if (toplevel == NULL) {
		return;
	}
	if (toplevel->foreign_handle != NULL) {
		foreign_unlink_listeners(toplevel);
		toplevel->foreign_output = NULL;
		wlr_foreign_toplevel_handle_v1_destroy(
		    toplevel->foreign_handle);
		toplevel->foreign_handle = NULL;
	}
	if (toplevel->ext_foreign_handle != NULL) {
		ext_foreign_unlink_listener(toplevel);
		wlr_ext_foreign_toplevel_handle_v1_destroy(
		    toplevel->ext_foreign_handle);
		toplevel->ext_foreign_handle = NULL;
	}
}

static void foreign_handle_destroy(struct wl_listener *listener, void *data) {
	(void)data;
	struct shale_toplevel *toplevel =
	    wl_container_of(listener, toplevel, foreign_handle_destroy);
	foreign_unlink_listeners(toplevel);
	toplevel->foreign_handle = NULL;
	toplevel->foreign_output = NULL;
}

static void ext_foreign_handle_destroy(struct wl_listener *listener,
				       void *data) {
	(void)data;
	struct shale_toplevel *toplevel =
	    wl_container_of(listener, toplevel, ext_foreign_handle_destroy);
	ext_foreign_unlink_listener(toplevel);
	toplevel->ext_foreign_handle = NULL;
}

static void foreign_request_activate(struct wl_listener *listener, void *data) {
	(void)data;
	struct shale_toplevel *toplevel =
	    wl_container_of(listener, toplevel, foreign_request_activate);
	if (toplevel->node != NULL && toplevel->floating_entry == NULL) {
		struct shale_desktop *d =
		    shale_node_owning_desktop(toplevel->server, toplevel->node);
		if (d != NULL && d->monitor != NULL && d->monitor->desk != d) {
			shale_desktop_focus(toplevel->server, d);
		}
	}
	if (toplevel->scene_tree != NULL) {
		wlr_scene_node_set_enabled(&toplevel->scene_tree->node, true);
	}
	shale_focus_toplevel(toplevel, shale_toplevel_surface(toplevel));
	shale_foreign_toplevel_update(toplevel);
}

static void foreign_request_close(struct wl_listener *listener, void *data) {
	(void)data;
	struct shale_toplevel *toplevel =
	    wl_container_of(listener, toplevel, foreign_request_close);
	shale_toplevel_close(toplevel);
}

static void foreign_request_fullscreen(struct wl_listener *listener,
				       void *data) {
	struct shale_toplevel *toplevel =
	    wl_container_of(listener, toplevel, foreign_request_fullscreen);
	struct wlr_foreign_toplevel_handle_v1_fullscreen_event *event = data;
	shale_tree_set_fullscreen(toplevel->server, toplevel,
				  event->fullscreen);
	shale_foreign_toplevel_update(toplevel);
}

static void foreign_request_maximize(struct wl_listener *listener, void *data) {
	(void)data;
	struct shale_toplevel *toplevel =
	    wl_container_of(listener, toplevel, foreign_request_maximize);
	if (toplevel->foreign_handle != NULL) {
		wlr_foreign_toplevel_handle_v1_set_maximized(
		    toplevel->foreign_handle, false);
	}
}

static void foreign_request_minimize(struct wl_listener *listener, void *data) {
	(void)data;
	struct shale_toplevel *toplevel =
	    wl_container_of(listener, toplevel, foreign_request_minimize);
	if (toplevel->foreign_handle != NULL) {
		wlr_foreign_toplevel_handle_v1_set_minimized(
		    toplevel->foreign_handle, false);
	}
}

void shale_foreign_toplevel_create(struct shale_toplevel *toplevel) {
	if (toplevel == NULL) {
		return;
	}
	if (toplevel->foreign_handle == NULL &&
	    toplevel->server->foreign_toplevel_manager != NULL) {
		toplevel->foreign_handle =
		    wlr_foreign_toplevel_handle_v1_create(
			toplevel->server->foreign_toplevel_manager);
		if (toplevel->foreign_handle != NULL) {
			toplevel->foreign_handle->data = toplevel;

			toplevel->foreign_request_activate.notify =
			    foreign_request_activate;
			wl_signal_add(
			    &toplevel->foreign_handle->events.request_activate,
			    &toplevel->foreign_request_activate);
			toplevel->foreign_request_close.notify =
			    foreign_request_close;
			wl_signal_add(
			    &toplevel->foreign_handle->events.request_close,
			    &toplevel->foreign_request_close);
			toplevel->foreign_request_fullscreen.notify =
			    foreign_request_fullscreen;
			wl_signal_add(&toplevel->foreign_handle->events
					   .request_fullscreen,
				      &toplevel->foreign_request_fullscreen);
			toplevel->foreign_request_maximize.notify =
			    foreign_request_maximize;
			wl_signal_add(
			    &toplevel->foreign_handle->events.request_maximize,
			    &toplevel->foreign_request_maximize);
			toplevel->foreign_request_minimize.notify =
			    foreign_request_minimize;
			wl_signal_add(
			    &toplevel->foreign_handle->events.request_minimize,
			    &toplevel->foreign_request_minimize);
			toplevel->foreign_handle_destroy.notify =
			    foreign_handle_destroy;
			wl_signal_add(&toplevel->foreign_handle->events.destroy,
				      &toplevel->foreign_handle_destroy);
		}
	}
	if (toplevel->ext_foreign_handle == NULL &&
	    toplevel->server->ext_foreign_toplevel_list != NULL) {
		const char *title = shale_toplevel_title(toplevel);
		const char *app_id = shale_toplevel_app_id(toplevel);
		if (title == NULL) {
			title = "";
		}
		if (app_id == NULL) {
			app_id = "";
		}
		struct wlr_ext_foreign_toplevel_handle_v1_state state = {
		    .title = title,
		    .app_id = app_id,
		};
		toplevel->ext_foreign_handle =
		    wlr_ext_foreign_toplevel_handle_v1_create(
			toplevel->server->ext_foreign_toplevel_list, &state);
		if (toplevel->ext_foreign_handle != NULL) {
			toplevel->ext_foreign_handle->data = toplevel;
			toplevel->ext_foreign_handle_destroy.notify =
			    ext_foreign_handle_destroy;
			wl_signal_add(
			    &toplevel->ext_foreign_handle->events.destroy,
			    &toplevel->ext_foreign_handle_destroy);
		}
	}

	shale_foreign_toplevel_update(toplevel);
}

pid_t shale_toplevel_pid(struct shale_toplevel *toplevel) {
	if (toplevel->xdg_toplevel != NULL) {
		pid_t pid = 0;
		struct wl_client *client = wl_resource_get_client(
		    toplevel->xdg_toplevel->base->resource);
		wl_client_get_credentials(client, &pid, NULL, NULL);
		return pid;
	}
	if (toplevel->xwayland_surface != NULL) {
		return toplevel->xwayland_surface->pid;
	}
	return 0;
}

static void shale_toplevel_kill_now(struct shale_toplevel *toplevel) {
	pid_t pid = shale_toplevel_pid(toplevel);
	if (pid > 0) {
		kill(pid, SIGKILL);
	}
}

static void cancel_close_timeout(struct shale_toplevel *toplevel) {
	if (toplevel->close_timeout_timer != NULL) {
		wl_event_source_remove(toplevel->close_timeout_timer);
		toplevel->close_timeout_timer = NULL;
	}
}

static int close_safety_timeout_cb(void *data) {
	struct shale_toplevel *toplevel = data;
	toplevel->close_timeout_timer = NULL;
	unmanage_toplevel(toplevel);
	return 0;
}

#define SHALE_CLOSE_SAFETY_TIMEOUT_MS 2000

/* Grace period for the client to actually honor the close/kill request and
 * unmap. Independent of the close animation's duration now: we no longer
 * wait for an animation before sending the request (see
 * shale_toplevel_close()/_kill()), so this is purely "the client is
 * unresponsive," not "the animation plus the client's response time." */
static void arm_close_safety_timeout(struct shale_toplevel *toplevel) {
	struct wl_event_loop *loop =
	    wl_display_get_event_loop(toplevel->server->wl_display);
	toplevel->close_timeout_timer =
	    wl_event_loop_add_timer(loop, close_safety_timeout_cb, toplevel);
	wl_event_source_timer_update(toplevel->close_timeout_timer,
				     SHALE_CLOSE_SAFETY_TIMEOUT_MS);
}

void shale_toplevel_start_hide_animation(
    struct shale_toplevel *toplevel,
    void (*on_complete)(struct shale_toplevel *toplevel, void *user_data),
    void *user_data) {
	if (toplevel == NULL) {
		return;
	}
	struct shale_anim_kind_spec spec =
	    toplevel_resolve_kind(toplevel, SHALE_ANIM_KIND_HIDE);
	uint32_t tracks = spec.tracks;
	bool have_box;
	struct wlr_box target = toplevel_current_box(toplevel, &have_box);
	if (!have_box) {
		tracks &= ~SHALE_ANIM_TRACK_SCALE;
	}
	if (spec.duration_ms == 0 || tracks == 0) {
		if (on_complete != NULL) {
			on_complete(toplevel, user_data);
		}
		return;
	}
	struct shale_animation_state *anim = &toplevel->anim;
	*anim = (struct shale_animation_state){
	    .active = true,
	    .tracks = tracks,
	    .start_ms = now_msec(),
	    .duration_ms = spec.duration_ms,
	    .curve = spec.curve,
	    .on_complete = on_complete,
	    .on_complete_data = user_data,
	};
	if (tracks & SHALE_ANIM_TRACK_OPACITY) {
		anim->opacity_from = shale_toplevel_effective_opacity(toplevel);
		anim->opacity_to = spec.opacity_to;
	}
	if (tracks & SHALE_ANIM_TRACK_SCALE) {
		anim->box_from = target;
		anim->box_to = shale_anim_scaled_offset_box(target, &spec);
	}
	animation_schedule(toplevel->server);
}

/* Sends the close/kill request immediately -- no pre-animation here. The
 * fade/shrink-out animation happens later, automatically, from the real
 * unmap handler once the client actually goes away (see
 * shale_toplevel_start_close_snapshot()), whether that's a prompt response to this
 * request or the client quitting on its own. This also means the window
 * never stays focused/interactive for an extra animation-duration window
 * after a close was requested -- it's exactly as long as the client itself
 * takes to respond, same as any other compositor. */
void shale_toplevel_close(struct shale_toplevel *toplevel) {
	if (toplevel->close_pending) {
		return;
	}
	toplevel->close_pending = true;
	shale_toplevel_send_close_now(toplevel);
	arm_close_safety_timeout(toplevel);
}

void shale_toplevel_kill(struct shale_toplevel *toplevel) {
	if (toplevel->close_pending) {
		return;
	}
	toplevel->close_pending = true;
	shale_toplevel_kill_now(toplevel);
}

static bool rule_bool(struct shale_server *server,
		      struct shale_toplevel *toplevel, const char *key,
		      bool *out) {
	char value[32];
	if (!shale_rule_match_option(server, toplevel, key, value,
				     sizeof(value))) {
		return false;
	}
	if (strcmp(value, "on") == 0 || strcmp(value, "true") == 0) {
		*out = true;
		return true;
	}
	if (strcmp(value, "off") == 0 || strcmp(value, "false") == 0) {
		*out = false;
		return true;
	}
	return false;
}

static void apply_rule_flag(struct shale_toplevel *toplevel, const char *key,
			    unsigned int bit) {
	bool value;
	if (rule_bool(toplevel->server, toplevel, key, &value)) {
		shale_tree_set_flag(toplevel, bit, value);
	}
}

static void apply_rule_border(struct shale_toplevel *toplevel) {
	bool value;
	if (rule_bool(toplevel->server, toplevel, "border", &value)) {
		shale_tree_set_flag(toplevel, NODE_FLAG_BORDERLESS, !value);
	}
}

static void apply_rule_center(struct shale_toplevel *toplevel,
			      struct shale_desktop *dest) {
	bool value;
	if (!rule_bool(toplevel->server, toplevel, "center", &value) ||
	    !value || toplevel->node == NULL ||
	    toplevel->node->state != NODE_FLOATING) {
		return;
	}

	struct wlr_box layout = shale_desktop_layout_rect(dest);
	struct wlr_box box = toplevel->node->rectangle;
	box.x = layout.x + (layout.width - box.width) / 2;
	box.y = layout.y + (layout.height - box.height) / 2;
	shale_toplevel_apply_outer_box(toplevel, box);
	shale_border_update(toplevel, false);
}

void shale_toplevel_apply_rule_effects(struct shale_toplevel *toplevel) {
	if (toplevel == NULL) {
		return;
	}
	struct shale_node *n = toplevel->node;

	char value[64];
	if (shale_rule_match_option(toplevel->server, toplevel, "opacity",
				    value, sizeof(value))) {
		double opacity = 1.0;
		if (sscanf(value, "%lf", &opacity) == 1) {
			if (opacity < 0.0)
				opacity = 0.0;
			if (opacity > 1.0)
				opacity = 1.0;
			if (n != NULL) {
				n->opacity = opacity;
				n->opacity_override = true;
			} else {
				toplevel->opacity = opacity;
				toplevel->opacity_override = true;
			}
		}
	}
	if (shale_rule_match_option(toplevel->server, toplevel, "corner", value,
				    sizeof(value))) {
		int radius = 0;
		if (sscanf(value, "%d", &radius) == 1) {
			if (radius < 0) {
				radius = 0;
			}
			if (n != NULL) {
				n->corner_radius = radius;
				n->corner_radius_override = true;
			} else {
				toplevel->corner_radius = radius;
				toplevel->corner_radius_override = true;
			}
		}
	}
	bool blur;
	if (rule_bool(toplevel->server, toplevel, "blur", &blur)) {
		if (n != NULL) {
			n->blur = blur;
		} else {
			toplevel->blur_override = blur;
		}
	}
	bool blur_xray;
	if (rule_bool(toplevel->server, toplevel, "blur_xray", &blur_xray)) {
		if (n != NULL) {
			n->blur_xray = blur_xray;
			n->blur_xray_override = true;
		} else {
			toplevel->blur_xray = blur_xray;
			toplevel->blur_xray_override = true;
		}
	}
	bool blur_ignore_transparent;
	if (rule_bool(toplevel->server, toplevel, "blur_ignore_transparent",
		     &blur_ignore_transparent)) {
		if (n != NULL) {
			n->blur_ignore_transparent = blur_ignore_transparent;
			n->blur_ignore_transparent_override = true;
		} else {
			toplevel->blur_ignore_transparent =
			    blur_ignore_transparent;
			toplevel->blur_ignore_transparent_override = true;
		}
	}
	if (shale_rule_match_option(toplevel->server, toplevel, "dim_inactive",
				    value, sizeof(value))) {
		double dim = 0.0;
		if (sscanf(value, "%lf", &dim) == 1) {
			if (dim < 0.0) {
				dim = 0.0;
			}
			if (dim > 1.0) {
				dim = 1.0;
			}
			if (n != NULL) {
				n->dim_inactive = dim;
				n->dim_inactive_override = true;
			} else {
				toplevel->dim_inactive = dim;
				toplevel->dim_inactive_override = true;
			}
		}
	}
	if (shale_rule_match_option(toplevel->server, toplevel, "animation",
				    value, sizeof(value))) {
		snprintf(toplevel->animation_profile_override,
			 sizeof(toplevel->animation_profile_override), "%s",
			 value);
	}
	if (shale_rule_match_option(toplevel->server, toplevel,
				    "animation_curve", value, sizeof(value))) {
		struct shale_curve curve;
		if (shale_curve_parse(value, &curve)) {
			toplevel->animation_curve_override = curve;
			toplevel->animation_curve_override_set = true;
		}
	}
	shale_effects_apply_toplevel(toplevel);
}

static void shale_node_reset_rule_effects(struct shale_node *n) {
	n->opacity = 1.0;
	n->opacity_override = false;
	n->corner_radius = 0;
	n->corner_radius_override = false;
	n->blur = false;
	n->blur_xray = false;
	n->blur_xray_override = false;
	n->blur_ignore_transparent = false;
	n->blur_ignore_transparent_override = false;
	n->dim_inactive = 0.0;
	n->dim_inactive_override = false;
}

static void
toplevel_reset_animation_rule_overrides(struct shale_toplevel *toplevel) {
	toplevel->animation_profile_override[0] = '\0';
	toplevel->animation_curve_override_set = false;
}

static void reapply_rule_effects_leaf(struct shale_node *n, void *data) {
	(void)data;
	if (n->client != NULL) {
		shale_node_reset_rule_effects(n);
		toplevel_reset_animation_rule_overrides(n->client);
		shale_toplevel_apply_rule_effects(n->client);
	}
}

static void reapply_rule_effects_toplevel(struct shale_toplevel *toplevel) {
	if (toplevel == NULL) {
		return;
	}
	struct shale_node *n = toplevel->node;
	if (n != NULL) {
		shale_node_reset_rule_effects(n);
	} else {
		toplevel->opacity = 1.0;
		toplevel->opacity_override = false;
		toplevel->corner_radius = 0;
		toplevel->corner_radius_override = false;
		toplevel->blur_override = false;
		toplevel->blur_xray = false;
		toplevel->blur_xray_override = false;
		toplevel->blur_ignore_transparent = false;
		toplevel->blur_ignore_transparent_override = false;
		toplevel->dim_inactive = 0.0;
		toplevel->dim_inactive_override = false;
	}
	toplevel_reset_animation_rule_overrides(toplevel);
	shale_toplevel_apply_rule_effects(toplevel);
}

void shale_rule_effects_reapply_all(struct shale_server *server) {
	for (struct shale_monitor *m = server->mon_head; m != NULL;
	     m = m->next) {
		for (struct shale_desktop *d = m->desk_head; d != NULL;
		     d = d->next) {
			shale_tree_for_each_leaf(
			    d->root, reapply_rule_effects_leaf, NULL);
		}
	}
	struct shale_floating_entry *entry;
	wl_list_for_each(entry, &server->floating.entries, link) {
		reapply_rule_effects_toplevel(entry->toplevel);
	}
	struct shale_scratchpad_entry *scratch;
	wl_list_for_each(scratch, &server->scratchpad.entries, link) {
		reapply_rule_effects_toplevel(scratch->toplevel);
	}
}

static struct shale_desktop *rule_desktop(struct shale_server *server,
					  const char *value) {
	struct shale_monitor *m = shale_focused_monitor(server);
	if (strcmp(value, "focused") == 0 || strcmp(value, "last") == 0 ||
	    strcmp(value, "newest") == 0) {
		return shale_focused_desktop(server);
	}
	if (strcmp(value, "next") == 0) {
		if (m->desk != NULL && m->desk->next != NULL) {
			return m->desk->next;
		}
		return m->desk_head;
	}
	if (strcmp(value, "prev") == 0) {
		if (m->desk != NULL && m->desk->prev != NULL) {
			return m->desk->prev;
		}
		return m->desk_tail;
	}
	for (struct shale_monitor *mon = server->mon_head; mon != NULL;
	     mon = mon->next) {
		for (struct shale_desktop *d = mon->desk_head; d != NULL;
		     d = d->next) {
			if (strcmp(value, d->name) == 0) {
				return d;
			}
		}
	}
	return NULL;
}

static bool toplevel_is_transient(struct shale_toplevel *toplevel) {
	if (toplevel->xdg_toplevel != NULL) {
		return toplevel->xdg_toplevel->parent != NULL;
	}
	if (toplevel->xwayland_surface != NULL) {
		struct wlr_xwayland_surface *xsurface =
		    toplevel->xwayland_surface;
		return xsurface->parent != NULL || xsurface->modal ||
		       wlr_xwayland_surface_has_window_type(
			   xsurface, WLR_XWAYLAND_NET_WM_WINDOW_TYPE_DIALOG) ||
		       wlr_xwayland_surface_has_window_type(
			   xsurface, WLR_XWAYLAND_NET_WM_WINDOW_TYPE_SPLASH) ||
		       wlr_xwayland_surface_has_window_type(
			   xsurface, WLR_XWAYLAND_NET_WM_WINDOW_TYPE_UTILITY);
	}
	return false;
}

static bool toplevel_has_fixed_size(struct shale_toplevel *toplevel) {
	if (toplevel->xdg_toplevel == NULL) {
		return false;
	}
	struct wlr_xdg_toplevel_state *state = &toplevel->xdg_toplevel->current;
	return state->min_width > 0 && state->min_width == state->max_width &&
	       state->min_height > 0 && state->min_height == state->max_height;
}

static struct wlr_box center_box_in_desktop(struct wlr_box box,
					    struct shale_desktop *d) {
	struct wlr_box bounds = shale_desktop_layout_rect(d);
	if (box.width < 1) {
		box.width = 1;
	}
	if (box.height < 1) {
		box.height = 1;
	}
	box.x = bounds.x + (bounds.width - box.width) / 2;
	box.y = bounds.y + (bounds.height - box.height) / 2;
	return box;
}

static bool toplevel_geometry_size(struct shale_toplevel *toplevel, int *w,
				   int *h) {
	if (toplevel->xdg_toplevel != NULL &&
	    toplevel->xdg_toplevel->base != NULL) {
		struct wlr_box *geo = &toplevel->xdg_toplevel->base->geometry;
		if (geo->width > 0 && geo->height > 0) {
			*w = geo->width;
			*h = geo->height;
			return true;
		}
	}
	return false;
}

static struct wlr_box transient_floating_box(struct shale_toplevel *toplevel,
					     struct shale_desktop *d) {
	struct wlr_surface *surface = shale_toplevel_surface(toplevel);
	struct wlr_box box = {0};
	int gw, gh;
	if (toplevel_geometry_size(toplevel, &gw, &gh)) {
		box.width = gw;
		box.height = gh;
	} else if (surface != NULL && surface->current.width > 0 &&
		   surface->current.height > 0) {
		box.width = surface->current.width;
		box.height = surface->current.height;
	} else if (toplevel->xwayland_surface != NULL &&
		   toplevel->xwayland_surface->width > 0 &&
		   toplevel->xwayland_surface->height > 0) {
		box.width = toplevel->xwayland_surface->width;
		box.height = toplevel->xwayland_surface->height;
	} else {
		struct wlr_box bounds = shale_desktop_layout_rect(d);
		box.width = bounds.width / 3;
		box.height = bounds.height / 3;
	}
	int bw = shale_config_get_int_for_desktop(toplevel->server, d,
						  "border_width", 2);
	if (bw > 0) {
		box.width += bw * 2;
		box.height += bw * 2;
	}
	return center_box_in_desktop(box, d);
}

static struct shale_monitor *rule_monitor(struct shale_server *server,
					  const char *value) {
	if (strcmp(value, "focused") == 0 || strcmp(value, "last") == 0 ||
	    strcmp(value, "newest") == 0) {
		return shale_focused_monitor(server);
	}
	if (strcmp(value, "next") == 0) {
		if (server->mon != NULL && server->mon->next != NULL) {
			return server->mon->next;
		}
		return server->mon_head;
	}
	if (strcmp(value, "prev") == 0) {
		if (server->mon != NULL && server->mon->prev != NULL) {
			return server->mon->prev;
		}
		return server->mon_tail;
	}
	for (struct shale_monitor *m = server->mon_head; m != NULL;
	     m = m->next) {
		if (strcmp(value, m->name) == 0) {
			return m;
		}
	}
	return NULL;
}

void shale_toplevel_map(struct shale_toplevel *toplevel) {
	if (shale_rule_match_state(toplevel->server, toplevel, "scratch")) {
		shale_scratchpad_add(toplevel->server, toplevel);
		return;
	}

	struct shale_desktop *mapped_from =
	    shale_focused_desktop(toplevel->server);
	struct shale_desktop *dest = mapped_from;
	bool floating =
	    shale_rule_match_state(toplevel->server, toplevel, "floating");
	bool transient = toplevel_is_transient(toplevel) ||
			 toplevel_has_fixed_size(toplevel);
	bool allow_focus = true;
	bool follow = false;
	rule_bool(toplevel->server, toplevel, "follow", &follow);
	char monitor[128];
	if (shale_rule_match_option(toplevel->server, toplevel, "monitor",
				    monitor, sizeof(monitor))) {
		struct shale_monitor *dest_m =
		    rule_monitor(toplevel->server, monitor);
		if (dest_m != NULL && dest_m->desk != NULL) {
			dest = dest_m->desk;
		}
	}
	char desktop[128];
	if (shale_rule_match_option(toplevel->server, toplevel, "desktop",
				    desktop, sizeof(desktop))) {
		struct shale_desktop *rule_dest =
		    rule_desktop(toplevel->server, desktop);
		if (rule_dest != NULL) {
			dest = rule_dest;
		}
	}
	if (dest != mapped_from) {
		allow_focus = false;
	}
	if (transient) {
		struct wlr_box box = transient_floating_box(toplevel, dest);
		if (shale_tree_add_floating_toplevel_on_desktop(
			toplevel->server, toplevel, dest, box, false)) {
			toplevel->node->skip_open_animation = true;
		} else {
			shale_tree_insert_toplevel_on_desktop(toplevel->server,
							      toplevel, dest);
		}
	} else {
		shale_tree_insert_toplevel_on_desktop(toplevel->server,
						      toplevel, dest);
	}
	bool visible = dest->monitor != NULL && dest->monitor->desk == dest;
	wlr_scene_node_set_enabled(&toplevel->scene_tree->node, visible);
	if (floating && !transient) {
		shale_tree_float_toplevel(toplevel->server, toplevel);
		apply_rule_center(toplevel, dest);
	} else if (shale_rule_match_state(toplevel->server, toplevel,
					  "fullscreen")) {
		shale_tree_set_fullscreen(toplevel->server, toplevel, true);
	}
	char layer[32];
	if (shale_rule_match_option(toplevel->server, toplevel, "layer", layer,
				    sizeof(layer))) {
		if (strcmp(layer, "below") == 0) {
			shale_tree_set_layer(toplevel, LAYER_BELOW);
		} else if (strcmp(layer, "above") == 0) {
			shale_tree_set_layer(toplevel, LAYER_ABOVE);
		} else if (strcmp(layer, "normal") == 0) {
			shale_tree_set_layer(toplevel, LAYER_NORMAL);
		}
	}
	apply_rule_flag(toplevel, "sticky", NODE_FLAG_STICKY);
	apply_rule_flag(toplevel, "private", NODE_FLAG_PRIVATE);
	apply_rule_flag(toplevel, "locked", NODE_FLAG_LOCKED);
	apply_rule_flag(toplevel, "marked", NODE_FLAG_MARKED);
	apply_rule_flag(toplevel, "urgent", NODE_FLAG_URGENT);
	apply_rule_flag(toplevel, "hidden", NODE_FLAG_HIDDEN);
	apply_rule_border(toplevel);
	shale_toplevel_apply_rule_effects(toplevel);
	shale_foreign_toplevel_create(toplevel);
	if (toplevel->node == NULL || !toplevel->node->skip_open_animation) {
		toplevel_start_open_animation(toplevel);
	}
	shale_effects_apply_toplevel(toplevel);
	struct shale_desktop *owner =
	    shale_node_owning_desktop(toplevel->server, toplevel->node);
	if (!allow_focus && follow && owner != NULL) {
		shale_desktop_focus(toplevel->server, owner);
		allow_focus = true;
	}
	if (allow_focus && (owner == NULL || owner->monitor == NULL ||
			    owner->monitor->desk == owner)) {
		shale_focus_toplevel(toplevel,
				     shale_toplevel_surface(toplevel));
	}
}

static void toplevel_map(struct wl_listener *listener, void *data) {
	struct shale_toplevel *toplevel =
	    wl_container_of(listener, toplevel, map);
	(void)data;
	shale_toplevel_map(toplevel);
}

void shale_toplevel_reset_animation_state(struct shale_toplevel *toplevel) {
	cancel_close_timeout(toplevel);
	toplevel->close_pending = false;
	toplevel->anim.active = false;
	toplevel->anim.tracks = 0;
	toplevel->anim.on_complete = NULL;
}

static void unmanage_toplevel(struct shale_toplevel *toplevel) {
	shale_foreign_toplevel_destroy(toplevel);
	shale_toplevel_reset_animation_state(toplevel);
	if (toplevel == toplevel->server->grabbed_toplevel) {
		shale_reset_cursor_mode(toplevel->server);
	}
	shale_layer_forget_toplevel(toplevel->server, toplevel);
	if (toplevel == toplevel->server->focused_toplevel) {
		toplevel->server->focused_toplevel = NULL;
	}

	if (toplevel->scratchpad_entry != NULL) {
		shale_scratchpad_remove(toplevel);
	} else if (toplevel->floating_entry != NULL) {
		shale_tree_remove_floating_toplevel(toplevel->server, toplevel);
	} else {
		shale_tree_remove_toplevel(toplevel->server, toplevel);
	}
	if (toplevel->blur != NULL) {
		wlr_scene_node_set_enabled(&toplevel->blur->node, false);
	}
	corner_masks_clear(toplevel);
}

static void xdg_toplevel_unmap(struct wl_listener *listener, void *data) {
	(void)data;
	struct shale_toplevel *toplevel =
	    wl_container_of(listener, toplevel, unmap);
	shale_toplevel_start_close_snapshot(toplevel);
	unmanage_toplevel(toplevel);
}

static void
resync_floating_box_to_surface_size(struct shale_toplevel *toplevel) {
	struct shale_node *n = toplevel->node;
	int cur_w, cur_h;
	if (!toplevel_geometry_size(toplevel, &cur_w, &cur_h)) {
		struct wlr_surface *surface = shale_toplevel_surface(toplevel);
		if (surface == NULL || surface->current.width <= 0 ||
		    surface->current.height <= 0) {
			return;
		}
		cur_w = surface->current.width;
		cur_h = surface->current.height;
	}
	bool changed = cur_w != toplevel->last_synced_content_w ||
		       cur_h != toplevel->last_synced_content_h;
	toplevel->last_synced_content_w = cur_w;
	toplevel->last_synced_content_h = cur_h;
	if (!changed) {
		return;
	}
	int bw = effect_border_width(toplevel);
	int want_w = cur_w + bw * 2;
	int want_h = cur_h + bw * 2;
	if (want_w == n->rectangle.width && want_h == n->rectangle.height) {
		return;
	}
	int cx = n->rectangle.x + n->rectangle.width / 2;
	int cy = n->rectangle.y + n->rectangle.height / 2;
	struct wlr_box box = {
	    .x = cx - want_w / 2,
	    .y = cy - want_h / 2,
	    .width = want_w,
	    .height = want_h,
	};
	shale_toplevel_apply_outer_box(toplevel, box);
	shale_border_update(
	    toplevel, shale_toplevel_is_focused(toplevel->server, toplevel));
}

void shale_toplevel_request_tiled_size(struct shale_toplevel *toplevel,
				       int width, int height) {
	bool changed = width != toplevel->last_requested_tiled_w ||
		       height != toplevel->last_requested_tiled_h;
	toplevel->last_requested_tiled_w = width;
	toplevel->last_requested_tiled_h = height;
	toplevel->last_reasserted_tiled_w = width;
	toplevel->last_reasserted_tiled_h = height;
	if (!changed) {
		toplevel->tiled_wiggle_pending = false;
		shale_toplevel_set_size(toplevel, width, height);
		return;
	}
	toplevel->tiled_wiggle_pending = true;
	int wiggle_w = width + 1;
	if (width > 1) {
		wiggle_w = width - 1;
	}
	shale_toplevel_set_size(toplevel, wiggle_w, height);
}

static void reassert_tiled_size_if_undersized(struct shale_toplevel *toplevel) {
	if (toplevel->last_requested_tiled_w <= 0 ||
	    toplevel->last_requested_tiled_h <= 0) {
		return;
	}
	int cur_w, cur_h;
	if (!toplevel_geometry_size(toplevel, &cur_w, &cur_h)) {
		struct wlr_surface *surface = shale_toplevel_surface(toplevel);
		if (surface == NULL || surface->current.width <= 0 ||
		    surface->current.height <= 0) {
			return;
		}
		cur_w = surface->current.width;
		cur_h = surface->current.height;
	}
	if (toplevel->tiled_wiggle_pending) {
		toplevel->tiled_wiggle_pending = false;
		if (cur_w == toplevel->last_requested_tiled_w &&
		    cur_h == toplevel->last_requested_tiled_h) {
			return;
		}
		shale_toplevel_set_size(toplevel,
					toplevel->last_requested_tiled_w,
					toplevel->last_requested_tiled_h);
		return;
	}
	if (cur_w == toplevel->last_requested_tiled_w &&
	    cur_h == toplevel->last_requested_tiled_h) {
		return;
	}
	if (toplevel->last_reasserted_tiled_w ==
		toplevel->last_requested_tiled_w &&
	    toplevel->last_reasserted_tiled_h ==
		toplevel->last_requested_tiled_h) {
		return;
	}
	toplevel->last_reasserted_tiled_w = toplevel->last_requested_tiled_w;
	toplevel->last_reasserted_tiled_h = toplevel->last_requested_tiled_h;
	toplevel->tiled_wiggle_pending = true;
	int wiggle_w = toplevel->last_requested_tiled_w + 1;
	if (toplevel->last_requested_tiled_w > 1) {
		wiggle_w = toplevel->last_requested_tiled_w - 1;
	}
	shale_toplevel_set_size(toplevel, wiggle_w,
				toplevel->last_requested_tiled_h);
}

static void xdg_toplevel_commit(struct wl_listener *listener, void *data) {
	(void)data;
	struct shale_toplevel *toplevel =
	    wl_container_of(listener, toplevel, commit);

	if (toplevel->xdg_toplevel->base->initial_commit) {
		wlr_xdg_toplevel_set_size(toplevel->xdg_toplevel, 0, 0);
		if (toplevel->xdg_decoration != NULL) {
			wlr_xdg_toplevel_decoration_v1_set_mode(
			    toplevel->xdg_decoration,
			    WLR_XDG_TOPLEVEL_DECORATION_V1_MODE_SERVER_SIDE);
		}
	} else if (toplevel->node != NULL) {
		if (toplevel->node->state == NODE_FLOATING) {
			resync_floating_box_to_surface_size(toplevel);
		} else if (toplevel->node->state == NODE_TILED ||
			   toplevel->node->state == NODE_PSEUDO_TILED ||
			   toplevel->node->state == NODE_FULLSCREEN) {
			reassert_tiled_size_if_undersized(toplevel);
		}
		shale_effects_apply_toplevel(toplevel);
	}
}

static void xdg_toplevel_set_title(struct wl_listener *listener, void *data) {
	(void)data;
	struct shale_toplevel *toplevel =
	    wl_container_of(listener, toplevel, set_title);
	shale_foreign_toplevel_update(toplevel);
}

static void xdg_toplevel_set_app_id(struct wl_listener *listener, void *data) {
	(void)data;
	struct shale_toplevel *toplevel =
	    wl_container_of(listener, toplevel, set_app_id);
	shale_foreign_toplevel_update(toplevel);
}

static void xdg_toplevel_destroy(struct wl_listener *listener, void *data) {
	(void)data;
	struct shale_toplevel *toplevel =
	    wl_container_of(listener, toplevel, destroy);
	unmanage_toplevel(toplevel);

	for (int i = 0; i < 4; i++) {
		if (toplevel->border[i] != NULL) {
			wlr_scene_node_destroy(&toplevel->border[i]->node);
		}
		if (toplevel->border_corner[i] != NULL) {
			wlr_scene_node_destroy(
			    &toplevel->border_corner[i]->node);
		}
	}
	if (toplevel->blur != NULL) {
		wlr_scene_node_destroy(&toplevel->blur->node);
	}
	if (toplevel->shadow != NULL) {
		wlr_scene_node_destroy(&toplevel->shadow->node);
	}
	if (toplevel->dim_overlay != NULL) {
		wlr_scene_node_destroy(&toplevel->dim_overlay->node);
	}
	corner_masks_clear(toplevel);

	wl_list_remove(&toplevel->map.link);
	wl_list_remove(&toplevel->unmap.link);
	wl_list_remove(&toplevel->commit.link);
	wl_list_remove(&toplevel->destroy.link);
	wl_list_remove(&toplevel->set_title.link);
	wl_list_remove(&toplevel->set_app_id.link);
	wl_list_remove(&toplevel->request_move.link);
	wl_list_remove(&toplevel->request_resize.link);
	wl_list_remove(&toplevel->request_maximize.link);
	wl_list_remove(&toplevel->request_fullscreen.link);

	free(toplevel);
}

static void xdg_toplevel_request_move(struct wl_listener *listener,
				      void *data) {
	(void)listener;
	(void)data;
}

static void xdg_toplevel_request_resize(struct wl_listener *listener,
					void *data) {
	(void)listener;
	(void)data;
}

static void xdg_toplevel_request_maximize(struct wl_listener *listener,
					  void *data) {
	(void)data;
	struct shale_toplevel *toplevel =
	    wl_container_of(listener, toplevel, request_maximize);
	if (toplevel->xdg_toplevel->base->initialized) {
		wlr_xdg_surface_schedule_configure(
		    toplevel->xdg_toplevel->base);
	}
}

static void xdg_toplevel_request_fullscreen(struct wl_listener *listener,
					    void *data) {
	(void)data;
	struct shale_toplevel *toplevel =
	    wl_container_of(listener, toplevel, request_fullscreen);
	if (toplevel->xdg_toplevel->base->initialized) {
		wlr_xdg_surface_schedule_configure(
		    toplevel->xdg_toplevel->base);
	}
}

static void server_new_xdg_toplevel(struct wl_listener *listener, void *data) {
	struct shale_server *server =
	    wl_container_of(listener, server, new_xdg_toplevel);
	struct wlr_xdg_toplevel *xdg_toplevel = data;

	struct shale_toplevel *toplevel = shale_xcalloc(1, sizeof(*toplevel));
	toplevel->server = server;
	toplevel->xdg_toplevel = xdg_toplevel;
	toplevel->scene_tree = wlr_scene_xdg_surface_create(
	    shale_fx_layer(toplevel->server, SHALE_FX_TILED_NORMAL),
	    xdg_toplevel->base);
	toplevel->scene_tree->node.data = toplevel;
	xdg_toplevel->base->data = toplevel->scene_tree;
	wl_list_init(&toplevel->corner_masks);
	toplevel->corner_masks_initialized = true;

	toplevel->map.notify = toplevel_map;
	wl_signal_add(&xdg_toplevel->base->surface->events.map, &toplevel->map);
	toplevel->unmap.notify = xdg_toplevel_unmap;
	wl_signal_add(&xdg_toplevel->base->surface->events.unmap,
		      &toplevel->unmap);
	toplevel->commit.notify = xdg_toplevel_commit;
	wl_signal_add(&xdg_toplevel->base->surface->events.commit,
		      &toplevel->commit);

	toplevel->destroy.notify = xdg_toplevel_destroy;
	wl_signal_add(&xdg_toplevel->events.destroy, &toplevel->destroy);
	toplevel->set_title.notify = xdg_toplevel_set_title;
	wl_signal_add(&xdg_toplevel->events.set_title, &toplevel->set_title);
	toplevel->set_app_id.notify = xdg_toplevel_set_app_id;
	wl_signal_add(&xdg_toplevel->events.set_app_id, &toplevel->set_app_id);

	toplevel->request_move.notify = xdg_toplevel_request_move;
	wl_signal_add(&xdg_toplevel->events.request_move,
		      &toplevel->request_move);
	toplevel->request_resize.notify = xdg_toplevel_request_resize;
	wl_signal_add(&xdg_toplevel->events.request_resize,
		      &toplevel->request_resize);
	toplevel->request_maximize.notify = xdg_toplevel_request_maximize;
	wl_signal_add(&xdg_toplevel->events.request_maximize,
		      &toplevel->request_maximize);
	toplevel->request_fullscreen.notify = xdg_toplevel_request_fullscreen;
	wl_signal_add(&xdg_toplevel->events.request_fullscreen,
		      &toplevel->request_fullscreen);
}

static void xdg_popup_commit(struct wl_listener *listener, void *data) {
	(void)data;
	struct shale_popup *popup = wl_container_of(listener, popup, commit);

	if (popup->xdg_popup->base->initial_commit) {
		wlr_xdg_surface_schedule_configure(popup->xdg_popup->base);
	}
}

static void xdg_popup_destroy(struct wl_listener *listener, void *data) {
	(void)data;
	struct shale_popup *popup = wl_container_of(listener, popup, destroy);

	wl_list_remove(&popup->commit.link);
	wl_list_remove(&popup->destroy.link);

	free(popup);
}

static void server_new_xdg_popup(struct wl_listener *listener, void *data) {
	(void)listener;
	struct wlr_xdg_popup *xdg_popup = data;

	struct shale_popup *popup = shale_xcalloc(1, sizeof(*popup));
	popup->xdg_popup = xdg_popup;

	struct wlr_xdg_surface *parent =
	    wlr_xdg_surface_try_from_wlr_surface(xdg_popup->parent);
	struct wlr_scene_tree *parent_tree = NULL;
	if (parent != NULL) {
		parent_tree = parent->data;
	}
	if (parent_tree == NULL) {
		struct wlr_layer_surface_v1 *layer_surface =
		    wlr_layer_surface_v1_try_from_wlr_surface(
			xdg_popup->parent);
		if (layer_surface != NULL) {
			parent_tree = layer_surface->surface->data;
		}
	}
	if (parent_tree != NULL && xdg_popup->base->data == NULL) {
		xdg_popup->base->data =
		    wlr_scene_xdg_surface_create(parent_tree, xdg_popup->base);
	}

	popup->commit.notify = xdg_popup_commit;
	wl_signal_add(&xdg_popup->base->surface->events.commit, &popup->commit);

	popup->destroy.notify = xdg_popup_destroy;
	wl_signal_add(&xdg_popup->events.destroy, &popup->destroy);
}

struct shale_decoration {
	struct wlr_xdg_toplevel_decoration_v1 *deco;
	struct shale_toplevel *toplevel;
	struct wl_listener request_mode;
	struct wl_listener destroy;
};

static void decoration_request_mode(struct wl_listener *listener, void *data) {
	(void)data;
	struct shale_decoration *decoration =
	    wl_container_of(listener, decoration, request_mode);
	if (decoration->deco->toplevel->base->initialized) {
		wlr_xdg_toplevel_decoration_v1_set_mode(
		    decoration->deco,
		    WLR_XDG_TOPLEVEL_DECORATION_V1_MODE_SERVER_SIDE);
	}
}

static void decoration_destroy(struct wl_listener *listener, void *data) {
	(void)data;
	struct shale_decoration *decoration =
	    wl_container_of(listener, decoration, destroy);
	if (decoration->toplevel != NULL) {
		decoration->toplevel->xdg_decoration = NULL;
	}
	wl_list_remove(&decoration->request_mode.link);
	wl_list_remove(&decoration->destroy.link);
	free(decoration);
}

static void server_new_toplevel_decoration(struct wl_listener *listener,
					   void *data) {
	(void)listener;
	struct wlr_xdg_toplevel_decoration_v1 *deco = data;
	struct wlr_scene_tree *tree = deco->toplevel->base->data;
	struct shale_toplevel *toplevel = tree->node.data;

	struct shale_decoration *decoration =
	    shale_xcalloc(1, sizeof(*decoration));
	decoration->deco = deco;
	decoration->toplevel = toplevel;
	toplevel->xdg_decoration = deco;

	decoration->request_mode.notify = decoration_request_mode;
	wl_signal_add(&deco->events.request_mode, &decoration->request_mode);
	decoration->destroy.notify = decoration_destroy;
	wl_signal_add(&deco->events.destroy, &decoration->destroy);
}

static void xdg_activation_request_activate(struct wl_listener *listener,
					    void *data) {
	struct shale_server *server =
	    wl_container_of(listener, server, xdg_activation_request_activate);
	struct wlr_xdg_activation_v1_request_activate_event *event = data;

	struct wlr_xdg_toplevel *xdg_toplevel =
	    wlr_xdg_toplevel_try_from_wlr_surface(event->surface);
	if (xdg_toplevel == NULL || xdg_toplevel->base->data == NULL) {
		return;
	}
	struct wlr_scene_tree *tree = xdg_toplevel->base->data;
	struct shale_toplevel *toplevel = tree->node.data;
	if (toplevel != NULL) {
		shale_focus_toplevel(toplevel, event->surface);
	}
}

void shale_surface_init(struct shale_server *server) {
	server->xdg_shell = wlr_xdg_shell_create(server->wl_display, 3);
	server->new_xdg_toplevel.notify = server_new_xdg_toplevel;
	wl_signal_add(&server->xdg_shell->events.new_toplevel,
		      &server->new_xdg_toplevel);
	server->new_xdg_popup.notify = server_new_xdg_popup;
	wl_signal_add(&server->xdg_shell->events.new_popup,
		      &server->new_xdg_popup);

	server->xdg_decoration_manager =
	    wlr_xdg_decoration_manager_v1_create(server->wl_display);
	server->new_toplevel_decoration.notify = server_new_toplevel_decoration;
	wl_signal_add(
	    &server->xdg_decoration_manager->events.new_toplevel_decoration,
	    &server->new_toplevel_decoration);

	server->xdg_activation =
	    wlr_xdg_activation_v1_create(server->wl_display);
	server->xdg_activation_request_activate.notify =
	    xdg_activation_request_activate;
	wl_signal_add(&server->xdg_activation->events.request_activate,
		      &server->xdg_activation_request_activate);
}

void shale_surface_finish(struct shale_server *server) {
	wl_list_remove(&server->new_xdg_toplevel.link);
	wl_list_remove(&server->new_xdg_popup.link);
	wl_list_remove(&server->new_toplevel_decoration.link);
	wl_list_remove(&server->xdg_activation_request_activate.link);
}
