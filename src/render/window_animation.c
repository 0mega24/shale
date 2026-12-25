// SPDX-License-Identifier: BSD-2-Clause
#include <math.h>
#include <stdlib.h>
#include <time.h>

#include "base/geometry.h"
#include "shale.h"

struct animation_tick_ctx {
	uint32_t now;
	bool any_active;
};

static uint32_t now_msec(void) {
	struct timespec ts;
	clock_gettime(CLOCK_MONOTONIC, &ts);
	return (uint32_t)(ts.tv_sec * 1000u + ts.tv_nsec / 1000000u);
}

/* Eased t of the frame at now; done once the raw progress reaches the end. */
static double anim_eased(const struct shale_animation_state *anim, uint32_t now, bool *done) {
	double raw_t = shale_animation_progress(anim, now);
	*done = raw_t >= 1.0;
	return shale_curve_eval(anim->curve, raw_t);
}

/* The last frame lands exactly on the target values. */
static struct wlr_box anim_frame_box(const struct shale_animation_state *anim, double eased,
				     bool done) {
	return done ? anim->box_to : lerp_box(anim->box_from, anim->box_to, eased);
}

struct wlr_box shale_toplevel_current_animated_box(struct shale_toplevel *toplevel,
						   struct wlr_box fallback) {
	if (toplevel == NULL || !shale_toplevel_scale_animating(toplevel)) {
		return fallback;
	}
	bool done;
	double eased = anim_eased(&toplevel->anim, now_msec(), &done);
	return anim_frame_box(&toplevel->anim, eased, done);
}

static double anim_opacity_at(const struct shale_animation_state *anim, double eased) {
	double opacity = lerp(anim->opacity_from, anim->opacity_to, eased);
	double lo = fmin(anim->opacity_from, anim->opacity_to);
	double hi = fmax(anim->opacity_from, anim->opacity_to);
	if (opacity < lo) {
		opacity = lo;
	}
	if (opacity > hi) {
		opacity = hi;
	}
	if (opacity < 0.0) {
		opacity = 0.0;
	}
	if (opacity > 1.0) {
		opacity = 1.0;
	}
	return opacity;
}

/* The last frame lands on the target too, and a profile can set that outside 0 to 1. */
static double anim_frame_opacity(const struct shale_animation_state *anim, double eased,
				 bool done) {
	return anim_opacity_at(anim, done ? 1.0 : eased);
}

double shale_toplevel_render_opacity(struct shale_toplevel *toplevel) {
	double target = shale_toplevel_effective_opacity(toplevel);
	if (toplevel == NULL || !toplevel->anim.active ||
	    !(toplevel->anim.tracks & SHALE_ANIM_TRACK_OPACITY)) {
		return target;
	}
	double eased = shale_curve_eval(toplevel->anim.curve,
					shale_animation_progress(&toplevel->anim, now_msec()));
	return anim_opacity_at(&toplevel->anim, eased);
}

/* Where a window waits while it takes its new size: it moves first along an axis on which it grows,
 * and last along one on which it shrinks. So it never reaches over its old and its new box, which
 * would draw a frame on the monitor beside it. */
static struct shale_ipoint resize_position(const struct shale_animation_state *anim,
					   struct shale_ipoint from, struct shale_ipoint to) {
	return (struct shale_ipoint){anim->box_to.width < anim->box_from.width ? from.x : to.x,
				     anim->box_to.height < anim->box_from.height ? from.y : to.y};
}

void shale_toplevel_apply_animated_box(struct shale_toplevel *toplevel, struct wlr_box box) {
	if (toplevel->scene_tree == NULL) {
		return;
	}
	int bw = shale_toplevel_border_width(toplevel);
	int width = 1;
	if (box.width > bw * 2) {
		width = box.width - bw * 2;
	}
	int height = 1;
	if (box.height > bw * 2) {
		height = box.height - bw * 2;
	}
	const struct wlr_scene_node *node = &toplevel->scene_tree->node;
	struct shale_ipoint from = {node->x - toplevel->slide.x, node->y - toplevel->slide.y};
	struct shale_ipoint to = {box.x + bw, box.y + bw};
	struct shale_ipoint first = resize_position(&toplevel->anim, from, to);
	shale_toplevel_set_position(toplevel, first.x, first.y);
	shale_toplevel_apply_content_for(toplevel, to, width, height);
	bool focused = shale_toplevel_is_focused(toplevel->server, toplevel);
	shale_border_update_box(toplevel, box, focused,
				shale_toplevel_subspace(toplevel) &&
				    (toplevel->flags & SHALE_WINDOW_FLAG_URGENT),
				bw == 0);
	shale_fx_blur_toplevel_update_box(toplevel, box);
	shale_toplevel_set_position(toplevel, to.x, to.y);
}

void shale_toplevel_finish_animation(struct shale_toplevel *toplevel) {
	/* Nothing else would end the wait. First, as a held commit can change the animation. */
	shale_resize_cancel(toplevel);
	struct shale_animation_state *anim = &toplevel->anim;
	void (*on_complete)(struct shale_toplevel *, void *) = anim->on_complete;
	void *on_complete_data = anim->on_complete_data;
	anim->active = false;
	anim->tracks = 0;
	anim->on_complete = NULL;
	anim->on_complete_data = NULL;
	if (on_complete != NULL) {
		on_complete(toplevel, on_complete_data);
	}
}

void shale_toplevel_end_scale(struct shale_toplevel *toplevel) {
	toplevel->anim.tracks &= ~SHALE_ANIM_TRACK_SCALE;
	if (toplevel->anim.tracks == 0) {
		shale_toplevel_finish_animation(toplevel);
	}
}

/* It is in a tree, floating or in the scratchpad: not closed, and not an X11 popup. */
bool shale_toplevel_is_managed(const struct shale_toplevel *toplevel) { return toplevel->id != 0; }

/* The maximized window that it goes behind does not fill the monitor yet. */
static bool stands_behind(const struct shale_toplevel *toplevel) {
	struct shale_server *server = toplevel->server;
	struct shale_toplevel *front;
	if (!toplevel->behind) {
		return false;
	}
	wl_list_for_each(front, &server->capture_toplevels, capture_link) {
		if (front->anim.active && !shale_toplevel_hiding(front) &&
		    shale_toplevel_is_maximized(front) && shale_toplevel_is_tiled(front) &&
		    shale_toplevel_monitor(server, front) ==
			shale_toplevel_monitor(server, toplevel)) {
			return true;
		}
	}
	return false;
}

static void animation_apply_one(struct shale_toplevel *toplevel, uint32_t now, bool *any_active) {
	if (toplevel->scene_tree == NULL || !toplevel->anim.active) {
		return;
	}
	struct shale_animation_state *anim = &toplevel->anim;
	bool done;
	double eased = anim_eased(anim, now, &done);
	const bool stands = done && stands_behind(toplevel);

	if (anim->tracks & SHALE_ANIM_TRACK_OPACITY) {
		struct shale_opacity ctx = {
		    .opacity = (float)anim_frame_opacity(anim, eased, done),
		};
		wlr_scene_node_for_each_buffer(&toplevel->scene_tree->node,
					       shale_opacity_set_buffer, &ctx);
		shale_fx_blur_toplevel_update(toplevel);
		if (anim->tracks & SHALE_ANIM_TRACK_SCALE) {
			/* The box below brings the border too. */
		} else {
			shale_border_apply(toplevel);
		}
	}
	if (anim->tracks & (SHALE_ANIM_TRACK_SCALE)) {
		struct wlr_box box = anim_frame_box(anim, eased, done);
		if (done && toplevel->resize.waits) { /* it stands there until the others start */
			anim->tracks = SHALE_ANIM_TRACK_SCALE;
			anim->box_from = anim->box_to;
			shale_toplevel_apply_animated_box(toplevel, box);
			return;
		}
		if (done && !stands) {
			anim->active = false; /* the last frame draws the content at rest */
		}
		shale_toplevel_apply_animated_box(toplevel, box);
	}

	if (stands) { /* on the way to a new box its picture stays where it is */
		anim->tracks &= SHALE_ANIM_TRACK_SCALE;
		anim->box_from = anim->box_to;
		*any_active = true;
	} else if (done) {
		shale_toplevel_finish_animation(toplevel);
		shale_pointer_schedule_lookup_if_due(toplevel->server);
	} else {
		*any_active = true;
	}
}

/* The scene surface helper installs one hook on every surface buffer. */
static wlr_scene_buffer_point_accepts_input_func_t layer_surface_accepts_input;

/* The scene hit-tests in the scaled dest box; map back to surface space as
 * content_accepts_input does for toplevels. */
static bool layer_buffer_accepts_input(struct wlr_scene_buffer *buffer, double *sx, double *sy) {
	struct wlr_surface *surface = wlr_scene_surface_try_from_buffer(buffer)->surface;
	if (buffer->dst_width > 0 && buffer->dst_height > 0) {
		*sx *= (double)surface->current.width / buffer->dst_width;
		*sy *= (double)surface->current.height / buffer->dst_height;
	}
	return layer_surface_accepts_input(buffer, sx, sy);
}

struct layer_scale {
	struct wlr_scene_node *root;
	double x, y;
};

/* Scale each surface of the layer tree, subsurfaces and popups too, from its own place and size. */
static void scale_layer_buffer(struct wlr_scene_buffer *buffer, int lx, int ly, void *data) {
	struct wlr_scene_surface *scene_surface = wlr_scene_surface_try_from_buffer(buffer);
	if (scene_surface == NULL) {
		return;
	}
	const struct layer_scale *scale = data;
	struct wlr_scene_node *node = &buffer->node;
	/* The trees stay where the scene helpers put them; only the buffer node moves. */
	int at_x = lx - node->x - scale->root->x, at_y = ly - node->y - scale->root->y;
	int x = (int)lround(at_x * scale->x), y = (int)lround(at_y * scale->y);
	const struct wlr_surface_state *state = &scene_surface->surface->current;
	/* Round the edges, not the size: surfaces that touch still touch. */
	int width = (int)lround((at_x + state->width) * scale->x) - x;
	int height = (int)lround((at_y + state->height) * scale->y) - y;
	wlr_scene_node_set_position(node, x - at_x, y - at_y);
	wlr_scene_buffer_set_dest_size(buffer, width > 1 ? width : 1, height > 1 ? height : 1);
	if (buffer->point_accepts_input != layer_buffer_accepts_input) {
		layer_surface_accepts_input = buffer->point_accepts_input;
		buffer->point_accepts_input = layer_buffer_accepts_input;
	}
}

static void layer_animation_apply_one(struct shale_layer_surface *surface, uint32_t now,
				      bool *any_active) {
	if (surface == NULL || !surface->anim.active || surface->scene_layer_surface == NULL ||
	    surface->scene_layer_surface->tree == NULL) {
		return;
	}
	struct shale_animation_state *anim = &surface->anim;
	bool done;
	double eased = anim_eased(anim, now, &done);
	if (anim->tracks & SHALE_ANIM_TRACK_OPACITY) {
		struct shale_opacity ctx = {
		    .opacity = (float)anim_frame_opacity(anim, eased, done),
		};
		wlr_scene_node_for_each_buffer(&surface->scene_layer_surface->tree->node,
					       shale_opacity_set_buffer, &ctx);
	}
	if (anim->tracks & SHALE_ANIM_TRACK_SCALE) {
		struct wlr_box box = anim_frame_box(anim, eased, done);
		wlr_scene_node_set_position(&surface->scene_layer_surface->tree->node, box.x,
					    box.y);
		struct layer_scale scale = {
		    .root = &surface->scene_layer_surface->tree->node,
		    .x = anim->box_to.width > 0 ? (double)box.width / anim->box_to.width : 1.0,
		    .y = anim->box_to.height > 0 ? (double)box.height / anim->box_to.height : 1.0,
		};
		wlr_scene_node_for_each_buffer(scale.root, scale_layer_buffer, &scale);
		surface->server->pointer_lookup_due = true;
	}
	if (done) {
		anim->active = false;
		anim->tracks = 0;
		shale_pointer_schedule_lookup_if_due(surface->server);
	} else {
		*any_active = true;
	}
}

void shale_layer_animation_apply(struct shale_layer_surface *surface) {
	if (!surface->anim.active) {
		return;
	}
	bool any_active = false;
	layer_animation_apply_one(surface, now_msec(), &any_active);
	shale_popups_update(surface->server);
	shale_input_method_update_popups(surface->server);
}

/* Retained close snapshots animate independently of client-owned surfaces. */
#define SHALE_CLOSE_SNAPSHOT_MAX_BUFFERS 16

struct shale_close_snapshot_buffer {
	struct wlr_scene_buffer *node;
	struct wlr_box orig; /* snapshot-relative geometry */
	struct wlr_fbox source;
	float opacity; /* at the start, with the alpha of the client */
};

struct shale_close_snapshot {
	struct wl_list link; /* server->close_snapshots */
	struct wlr_scene_tree *tree;
	struct wlr_box orig_box; /* == anim.box_from; buffers' orig base */
	int buffer_count;
	struct shale_close_snapshot_buffer buffers[SHALE_CLOSE_SNAPSHOT_MAX_BUFFERS];
	struct shale_animation_state anim;
	struct shale_private_mark private_mark;
};

struct close_snapshot_capture_ctx {
	struct shale_close_snapshot *snap;
	int origin_x;
	int origin_y;
};

/* The window is gone: the pointer belongs to what is below its fading picture. */
static bool close_snapshot_accepts_input(struct wlr_scene_buffer *buffer, double *sx, double *sy) {
	(void)buffer;
	(void)sx;
	(void)sy;
	return false;
}

static void close_snapshot_capture_buffer(struct wlr_scene_buffer *buffer, int sx, int sy,
					  void *data) {
	struct close_snapshot_capture_ctx *ctx = data;
	struct shale_close_snapshot *snap = ctx->snap;
	if (buffer->buffer == NULL || snap->buffer_count >= SHALE_CLOSE_SNAPSHOT_MAX_BUFFERS) {
		return;
	}
	struct wlr_scene_buffer *copy = wlr_scene_buffer_create(snap->tree, NULL);
	if (copy == NULL) {
		return;
	}
	copy->point_accepts_input = close_snapshot_accepts_input;
	int dst_w = buffer->dst_width > 0 ? buffer->dst_width : buffer->buffer->width;
	int dst_h = buffer->dst_height > 0 ? buffer->dst_height : buffer->buffer->height;
	wlr_scene_buffer_set_dest_size(copy, dst_w, dst_h);
	wlr_scene_buffer_set_opaque_region(copy, fx_buffer_opaque(buffer));
	wlr_scene_buffer_set_opacity(copy, buffer->opacity);
	wlr_scene_buffer_set_filter_mode(copy, buffer->filter_mode);
	wlr_scene_buffer_set_transfer_function(copy, buffer->transfer_function);
	wlr_scene_buffer_set_primaries(copy, buffer->primaries);
	wlr_scene_buffer_set_source_box(copy, &buffer->src_box);
	int relative_x = sx - ctx->origin_x;
	int relative_y = sy - ctx->origin_y;
	wlr_scene_node_set_position(&copy->node, relative_x, relative_y);
	wlr_scene_buffer_set_transform(copy, buffer->transform);
	shale_scene_buffer_copy_buffer(copy, buffer, NULL);
	fx_buffer_set_corner_radii(copy, fx_buffer_corners(buffer));
	fx_buffer_set_outside(copy, fx_buffer_outside(buffer));

	struct shale_close_snapshot_buffer *rec = &snap->buffers[snap->buffer_count++];
	rec->node = copy;
	rec->opacity = buffer->opacity;
	rec->source = buffer->src_box;
	rec->orig = (struct wlr_box){
	    .x = relative_x,
	    .y = relative_y,
	    .width = dst_w,
	    .height = dst_h,
	};
}

/* NULL: a surface that closes before its first commit has no picture. */
static struct shale_close_snapshot *capture_snapshot(struct wlr_scene_tree *parent,
						     struct wlr_scene_node *source_root,
						     struct shale_ipoint origin) {
	struct shale_close_snapshot *snap = shale_xcalloc(1, sizeof(*snap));
	snap->tree = wlr_scene_tree_create(parent);
	if (snap->tree == NULL) {
		free(snap);
		return NULL;
	}
	struct close_snapshot_capture_ctx capture_ctx = {snap, origin.x, origin.y};
	wlr_scene_node_for_each_buffer(source_root, close_snapshot_capture_buffer, &capture_ctx);
	if (snap->buffer_count == 0) {
		wlr_scene_node_destroy(&snap->tree->node);
		free(snap);
		return NULL;
	}
	return snap;
}

/* The from/to pairs keep the field order of struct shale_animation_state. */
/* NOLINTBEGIN(bugprone-easily-swappable-parameters) */
bool shale_scene_start_close_snapshot(struct shale_server *server, struct wlr_scene_tree *parent,
				      struct wlr_scene_node *source_root, struct wlr_box box_from,
				      struct wlr_box box_to, uint32_t tracks, double opacity_from,
				      double opacity_to, uint32_t duration_ms,
				      struct shale_curve curve) {
	if (server == NULL || parent == NULL || source_root == NULL || tracks == 0 ||
	    duration_ms == 0 || opacity_from <= 0) {
		return false;
	}
	struct shale_close_snapshot *snap =
	    capture_snapshot(parent, source_root, (struct shale_ipoint){box_from.x, box_from.y});
	if (snap == NULL) {
		return false;
	}
	struct shale_toplevel *toplevel = source_root->data;
	shale_private_mark(&snap->private_mark, &snap->tree->node,
			   toplevel != NULL ? toplevel->privacy : SHALE_PRIVATE_NO);
	snap->orig_box = box_from;
	wlr_scene_node_set_position(&snap->tree->node, box_from.x, box_from.y);
	snap->anim = shale_animation_begin(tracks, duration_ms, curve);
	snap->anim.opacity_from = opacity_from;
	snap->anim.opacity_to = opacity_to;
	snap->anim.box_from = box_from;
	snap->anim.box_to = box_to;
	wl_list_insert(&server->close_snapshots, &snap->link);
	shale_log_debug("close snapshot: captured %d buffer%s at %d,%d %dx%d", snap->buffer_count,
			snap->buffer_count == 1 ? "" : "s", box_from.x, box_from.y, box_from.width,
			box_from.height);
	shale_animation_schedule(server);
	return true;
}
/* NOLINTEND(bugprone-easily-swappable-parameters) */

/* The picture that a window leaves when its box gets smaller: what its new content does not cover
 * is a part on the right and a part below. It is no part of the content, so a window that is
 * see-through does not show the old one through the new one. */
void shale_toplevel_leave_picture(struct shale_toplevel *toplevel) {
	for (int i = 0; toplevel->content_tree != NULL && i < 2; i++) {
		if (toplevel->old_picture[i] != NULL) {
			return; /* its first one is as large as any box on the way */
		}
		struct shale_close_snapshot *part = capture_snapshot(
		    toplevel->scene_tree, &toplevel->content_tree->node, (struct shale_ipoint){0});
		if (part == NULL) {
			return;
		}
		for (int k = 0; k < part->buffer_count;
		     k++) { /* no window behind it gets the pointer */
			part->buffers[k].node->point_accepts_input = NULL;
		}
		wlr_scene_node_set_enabled(&part->tree->node,
					   false); /* the content is still whole */
		wlr_scene_node_place_below(&part->tree->node, &toplevel->content_tree->node);
		toplevel->old_picture[i] = part;
	}
}

void shale_toplevel_drop_picture(struct shale_toplevel *toplevel) {
	for (int i = 0; i < 2; i++) {
		if (toplevel->old_picture[i] != NULL) {
			wlr_scene_node_destroy(&toplevel->old_picture[i]->tree->node);
			free(toplevel->old_picture[i]);
			toplevel->old_picture[i] = NULL;
		}
	}
}

/* It is never whole on the way: that would draw a frame on the monitor beside it. */
static void place_picture(struct shale_close_snapshot *part, struct wlr_box box,
			  const struct wlr_box *limits, struct fx_corner_radii corners) {
	pixman_region32_t opaque;
	pixman_region32_init(&opaque);
	for (int i = 0; i < part->buffer_count; i++) {
		const struct shale_close_snapshot_buffer *rec = &part->buffers[i];
		const struct wlr_box *at = &rec->orig;
		const struct wlr_box clip = {box.x - at->x, box.y - at->y, box.width, box.height};
		struct wlr_box limit = {0};
		if (limits != NULL) {
			limit = (struct wlr_box){limits->x - at->x, limits->y - at->y,
						 limits->width, limits->height};
		}
		shale_scene_buffer_place(rec->node,
					 &(struct shale_whole_buffer){
					     .box = *at, .source = rec->source, .corners = corners},
					 &opaque, &clip, limits != NULL ? &limit : NULL);
	}
	pixman_region32_fini(&opaque);
	wlr_scene_node_set_enabled(&part->tree->node, !wlr_box_empty(&box));
}

/* content: the right and the lower end of what the window has drawn in its box. */
void shale_toplevel_place_picture(struct shale_toplevel *toplevel, struct shale_isize box,
				  struct shale_isize content, const struct wlr_box *limits,
				  int radius) {
	if (toplevel->old_picture[0] == NULL || toplevel->old_picture[1] == NULL) {
		return;
	}
	const int right = min_int(content.width, box.width);
	const int lower = min_int(content.height, box.height);
	place_picture(toplevel->old_picture[0],
		      (struct wlr_box){right, 0, box.width - right, lower}, limits,
		      corner_radii_new(0, radius, lower == box.height ? radius : 0, 0));
	place_picture(toplevel->old_picture[1],
		      (struct wlr_box){0, lower, box.width, box.height - lower}, limits,
		      corner_radii_new(0, 0, radius, radius));
}

static void close_snapshot_destroy(struct shale_close_snapshot *snap) {
	wl_list_remove(&snap->link);
	wlr_scene_node_destroy(&snap->tree->node);
	free(snap);
}

void shale_scene_close_snapshots_finish(struct shale_server *server) {
	struct shale_close_snapshot *snap, *tmp;
	wl_list_for_each_safe(snap, tmp, &server->close_snapshots, link) {
		close_snapshot_destroy(snap);
	}
}

static void close_snapshot_tick(struct shale_close_snapshot *snap, uint32_t now, bool *any_active) {
	struct shale_animation_state *anim = &snap->anim;
	bool done;
	double eased = anim_eased(anim, now, &done);

	if (anim->tracks & SHALE_ANIM_TRACK_OPACITY) {
		double part = anim_frame_opacity(anim, eased, done) / anim->opacity_from;
		for (int i = 0; i < snap->buffer_count; i++) {
			struct shale_close_snapshot_buffer *rec = &snap->buffers[i];
			wlr_scene_buffer_set_opacity(
			    rec->node, (float)clamp_double(rec->opacity * part, 0.0, 1.0));
		}
	}
	if (anim->tracks & SHALE_ANIM_TRACK_SCALE) {
		struct wlr_box box = anim_frame_box(anim, eased, done);
		struct shale_ipoint first = resize_position(
		    anim, (struct shale_ipoint){snap->tree->node.x, snap->tree->node.y},
		    (struct shale_ipoint){box.x, box.y});
		wlr_scene_node_set_position(&snap->tree->node, first.x, first.y);
		/* Scale all captured buffers around the snapshot's original
		 * box. */
		double scale_x =
		    snap->orig_box.width > 0 ? (double)box.width / snap->orig_box.width : 1.0;
		double scale_y =
		    snap->orig_box.height > 0 ? (double)box.height / snap->orig_box.height : 1.0;
		for (int i = 0; i < snap->buffer_count; i++) {
			struct shale_close_snapshot_buffer *rec = &snap->buffers[i];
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
			shale_scene_buffer_restore_clip(rec->node);
			wlr_scene_node_set_position(&rec->node->node, x, y);
			wlr_scene_buffer_set_dest_size(rec->node, w, h);
		}
		wlr_scene_node_set_position(&snap->tree->node, box.x, box.y);
	}
	if (done) {
		close_snapshot_destroy(snap);
	} else {
		*any_active = true;
	}
}

void shale_animation_finish(struct shale_server *server) {
	shale_resizes_end(server);
	struct shale_toplevel *top, *tmp;
	wl_list_for_each_safe(top, tmp, &server->capture_toplevels, capture_link) {
		if (shale_toplevel_is_managed(top) && top->anim.active) {
			bool runs = false;
			animation_apply_one(top, top->anim.start_ms + top->anim.duration_ms, &runs);
		}
	}
}

bool shale_animation_tick(struct shale_server *server) {
	uint32_t now = now_msec();
	bool runs = server->animation_tick_any_active || server->overview.active;
	if (server->animation_tick_valid && (!runs || server->animation_tick_ms == now)) {
		return server->animation_tick_any_active;
	}
	/* First: the end of an animation can start another one. */
	server->animation_tick_valid = true;
	server->animation_tick_ms = now;
	struct animation_tick_ctx ctx = {
	    .now = now,
	    .any_active = false,
	};
	/* Before the windows: it moves their places, and one that still animates is drawn from its
	 * new place then. */
	if (shale_tile_drag_scroll_tick(server, ctx.now)) {
		ctx.any_active = true;
	}
	struct shale_toplevel *top, *top_tmp;
	wl_list_for_each_safe(top, top_tmp, &server->capture_toplevels, capture_link) {
		if (shale_toplevel_is_managed(top)) {
			animation_apply_one(top, ctx.now, &ctx.any_active);
			ctx.any_active |= shale_toplevel_fade_tick(top);
		}
	}
	struct shale_layer_surface *layer_surface;
	wl_list_for_each(layer_surface, &server->layer_surfaces, link) {
		layer_animation_apply_one(layer_surface, ctx.now, &ctx.any_active);
	}
	struct shale_close_snapshot *snap, *snap_tmp;
	wl_list_for_each_safe(snap, snap_tmp, &server->close_snapshots, link) {
		close_snapshot_tick(snap, ctx.now, &ctx.any_active);
	}
	if (shale_drop_preview_tick(server, ctx.now)) {
		ctx.any_active = true;
	}
	if (shale_workspace_change_tick(server, ctx.now)) {
		ctx.any_active = true;
	}
	if (shale_zoom_tick(server, ctx.now)) {
		ctx.any_active = true;
	}
	if (shale_overview_tick(server, ctx.now)) {
		ctx.any_active = true;
	}
	shale_popups_update(server);
	shale_input_method_update_popups(server);
	server->animation_tick_any_active = ctx.any_active;
	return ctx.any_active;
}

#define SHALE_ANIMATION_WATCHDOG_MS 200
#define SHALE_ANIMATION_STEP_MS 4

/* A step of an animation damages the monitors that it is on, and each frame brings the next step. A
 * step that changes no pixel brings no frame: then this timer makes the next one. */
void shale_animation_defer_watchdog(struct shale_server *server, bool any_active) {
	if (server->animation_timer == NULL) {
		return;
	}
	int timeout = any_active ? SHALE_ANIMATION_STEP_MS : 0;
	struct shale_output *output;
	wl_list_for_each(output, &server->outputs, link) {
		if (any_active && output->wlr_output->enabled &&
		    (output->wlr_output->needs_frame || output->wlr_output->frame_pending)) {
			timeout = SHALE_ANIMATION_WATCHDOG_MS;
		}
	}
	wl_event_source_timer_update(server->animation_timer, timeout);
}

static int animation_timer_cb(void *data) {
	struct shale_server *server = data;
	shale_animation_defer_watchdog(server, shale_animation_tick(server));
	return 0;
}

void shale_animation_init(struct shale_server *server) {
	struct wl_event_loop *loop = wl_display_get_event_loop(server->wl_display);
	server->animation_timer = wl_event_loop_add_timer(loop, animation_timer_cb, server);
	wl_list_init(&server->close_snapshots);
}

/* Each start of an animation calls it: a frame looks for animations only after this, or while one
 * runs. */
void shale_animation_schedule(struct shale_server *server) {
	server->animation_tick_valid = false;
	if (server->animation_timer != NULL) {
		wl_event_source_timer_update(server->animation_timer, 1);
	}
}

uint32_t shale_now_msec(void) { return now_msec(); }

struct wlr_box shale_toplevel_current_box(struct shale_toplevel *toplevel, bool *ok) {
	*ok = shale_toplevel_is_managed(toplevel) && toplevel->has_outer_box;
	return toplevel->box;
}

struct wlr_box shale_anim_scaled_offset_box(struct wlr_box target,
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

/* Starts an enter or hide animation of the window with this box. A running animation that it
 * replaces has not placed the window in the box yet, and one without the scale track never will. */
static struct shale_animation_state *replace_animation(struct shale_toplevel *toplevel,
						       const struct shale_anim_kind_spec *spec,
						       uint32_t tracks, struct wlr_box box) {
	shale_resize_cancel(toplevel);
	bool unplaced =
	    shale_toplevel_scale_animating(toplevel) && !(tracks & SHALE_ANIM_TRACK_SCALE);
	toplevel->anim = shale_animation_begin(tracks, spec->duration_ms, spec->curve);
	if (unplaced) {
		shale_toplevel_apply_animated_box(toplevel, box);
	}
	toplevel->anim.full = (struct shale_isize){box.width, box.height};
	return &toplevel->anim;
}

/* Shared entry animation for map, scratchpad, and workspace visibility. */
static void toplevel_start_enter_animation(struct shale_toplevel *toplevel,
					   enum shale_anim_kind kind) {
	if (toplevel->scene_tree == NULL) {
		return;
	}
	struct shale_anim_kind_spec spec = shale_animation_resolve(kind, toplevel);
	uint32_t tracks = spec.tracks;
	bool have_box;
	struct wlr_box target = shale_toplevel_current_box(toplevel, &have_box);
	if (!have_box) {
		tracks &= ~SHALE_ANIM_TRACK_SCALE;
	}
	if (spec.duration_ms == 0 || tracks == 0) {
		return;
	}
	bool returns = shale_toplevel_hiding(toplevel); /* it goes on from what is drawn */
	double opacity = returns ? shale_toplevel_render_opacity(toplevel) : spec.opacity_from;
	struct wlr_box box = returns ? shale_toplevel_current_animated_box(toplevel, target)
				     : shale_anim_scaled_offset_box(target, &spec);
	struct shale_animation_state *anim = replace_animation(toplevel, &spec, tracks, target);
	if (tracks & SHALE_ANIM_TRACK_OPACITY) {
		anim->opacity_from = opacity;
		anim->opacity_to = shale_toplevel_effective_opacity(toplevel);
	}
	if (tracks & SHALE_ANIM_TRACK_SCALE) {
		anim->box_from = box;
		anim->box_to = target;
	}
	shale_animation_schedule(toplevel->server);
}

void shale_toplevel_start_open_animation(struct shale_toplevel *toplevel) {
	toplevel_start_enter_animation(toplevel, SHALE_ANIM_KIND_OPEN);
}

void shale_toplevel_start_show_animation(struct shale_toplevel *toplevel) {
	toplevel_start_enter_animation(toplevel, SHALE_ANIM_KIND_SHOW);
}

/* The from/to pairs keep the field order of struct shale_animation_state. */
/* NOLINTBEGIN(bugprone-easily-swappable-parameters) */
void shale_toplevel_start_geometry_animation(struct shale_toplevel *toplevel, struct wlr_box from,
					     struct wlr_box to, uint32_t duration_ms,
					     struct shale_curve curve) {
	struct shale_animation_state *anim = &toplevel->anim;
	if (shale_toplevel_hiding(toplevel)) {
		/* Not continued: a client that resizes all the time would never be hidden. */
		shale_toplevel_finish_animation(toplevel);
	}
	/* A running fade goes on in the new animation: nothing else sets the full opacity. */
	uint32_t fade = anim->active ? anim->tracks & SHALE_ANIM_TRACK_OPACITY : 0;
	double opacity = shale_toplevel_render_opacity(toplevel);
	*anim = shale_animation_begin(SHALE_ANIM_TRACK_SCALE | fade, duration_ms, curve);
	anim->opacity_from = opacity;
	anim->opacity_to = shale_toplevel_effective_opacity(toplevel);
	anim->box_from = from;
	anim->box_to = to;
	shale_animation_schedule(toplevel->server);
}
/* NOLINTEND(bugprone-easily-swappable-parameters) */

/* Capture retained content before unmap tears down the live scene. */
void shale_toplevel_start_close_snapshot(struct shale_toplevel *toplevel) {
	if (toplevel->scene_tree == NULL || toplevel->slide.active) {
		return; /* its picture would stand still in the swipe */
	}
	struct shale_anim_kind_spec spec = shale_animation_resolve(SHALE_ANIM_KIND_CLOSE, toplevel);
	if (spec.duration_ms == 0 || spec.tracks == 0) {
		return;
	}
	uint32_t tracks = spec.tracks;
	bool have_box;
	struct wlr_box outer_from = shale_toplevel_current_box(toplevel, &have_box);
	if (!have_box) {
		tracks &= ~SHALE_ANIM_TRACK_SCALE;
	}
	struct wlr_box content_from = box_inset(outer_from, shale_toplevel_border_width(toplevel));
	struct wlr_box content_to = (tracks & SHALE_ANIM_TRACK_SCALE)
					? shale_anim_scaled_offset_box(content_from, &spec)
					: content_from;
	double opacity_from = shale_toplevel_render_opacity(toplevel);
	shale_scene_start_close_snapshot(
	    toplevel->server, shale_fx_layer(toplevel->server, SHALE_FX_FADE),
	    &toplevel->scene_tree->node, content_from, content_to, tracks, opacity_from,
	    spec.opacity_to, spec.duration_ms, spec.curve);
}

void shale_toplevel_start_hide_animation(struct shale_toplevel *toplevel,
					 void (*on_complete)(struct shale_toplevel *toplevel,
							     void *user_data),
					 void *user_data) {
	if (toplevel == NULL) {
		return;
	}
	struct shale_anim_kind_spec spec = shale_animation_resolve(SHALE_ANIM_KIND_HIDE, toplevel);
	uint32_t tracks = spec.tracks;
	bool have_box;
	struct wlr_box target = shale_toplevel_current_box(toplevel, &have_box);
	if (!have_box) {
		tracks &= ~SHALE_ANIM_TRACK_SCALE;
	}
	if (spec.duration_ms == 0 || tracks == 0) {
		if (on_complete != NULL) {
			on_complete(toplevel, user_data);
		}
		return;
	}
	double opacity = shale_toplevel_render_opacity(toplevel);
	struct wlr_box box = shale_toplevel_current_animated_box(toplevel, target);
	struct shale_animation_state *anim = replace_animation(toplevel, &spec, tracks, target);
	anim->on_complete = on_complete;
	anim->on_complete_data = user_data;
	if (tracks & SHALE_ANIM_TRACK_OPACITY) {
		anim->opacity_from = opacity;
		anim->opacity_to = spec.opacity_to;
	}
	if (tracks & SHALE_ANIM_TRACK_SCALE) {
		anim->box_from = box;
		anim->box_to = shale_anim_scaled_offset_box(target, &spec);
	}
	shale_animation_schedule(toplevel->server);
}
