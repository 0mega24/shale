// SPDX-License-Identifier: BSD-2-Clause
/* The pictures of a window that shale keeps: of one that has closed, and what a window that gets
 * smaller leaves beside its new content. */
#include <math.h>
#include <stdlib.h>

#include "base/geometry.h"
#include "shale.h"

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
	double eased = shale_anim_eased(anim, now, &done);

	if (anim->tracks & SHALE_ANIM_TRACK_OPACITY) {
		double part = shale_anim_frame_opacity(anim, eased, done) / anim->opacity_from;
		for (int i = 0; i < snap->buffer_count; i++) {
			struct shale_close_snapshot_buffer *rec = &snap->buffers[i];
			wlr_scene_buffer_set_opacity(
			    rec->node, (float)clamp_double(rec->opacity * part, 0.0, 1.0));
		}
	}
	if (anim->tracks & SHALE_ANIM_TRACK_SCALE) {
		struct wlr_box box = shale_anim_frame_box(anim, eased, done);
		struct shale_ipoint first = shale_anim_resize_position(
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

bool shale_close_snapshots_tick(struct shale_server *server, uint32_t now) {
	bool any_active = false;
	struct shale_close_snapshot *snap, *tmp;
	wl_list_for_each_safe(snap, tmp, &server->close_snapshots, link) {
		close_snapshot_tick(snap, now, &any_active);
	}
	return any_active;
}
