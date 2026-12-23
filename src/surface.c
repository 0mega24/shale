// SPDX-License-Identifier: BSD-2-Clause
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
#include <wlr/types/wlr_buffer.h>
#include <wlr/types/wlr_compositor.h>
#include <wlr/types/wlr_ext_foreign_toplevel_list_v1.h>
#include <wlr/types/wlr_foreign_toplevel_management_v1.h>
#include <wlr/types/wlr_layer_shell_v1.h>
#include <wlr/types/wlr_output.h>
#include <wlr/types/wlr_xdg_activation_v1.h>
#include <wlr/types/wlr_xdg_shell.h>
#include <wlr/util/region.h>

#include <wlr/types/wlr_xdg_dialog_v1.h>
#include <wlr/types/wlr_xdg_toplevel_icon_v1.h>
#include "geometry.h"
#include "shale.h"

struct shale_popup {
	struct shale_server *server;
	struct wl_list link;
	struct wl_listener reposition;
	struct wlr_box last_constraint;
	bool have_constraint;
	struct wlr_xdg_popup *xdg_popup;

	/* Toplevel popups live in SHALE_FX_POPUP so sibling windows cannot
	 * cover them; tree follows the parent's content tree. */
	struct wlr_scene_tree *tree;

	struct wlr_scene_tree *relative;
	struct wl_listener relative_destroy;
	struct wl_listener commit;
	struct wl_listener destroy;
};

struct opacity_ctx {
	float opacity;
};

struct animation_tick_ctx {
	uint32_t now;
	bool any_active;
};

static int clamp_corner_radius(int radius, struct shale_isize size);
static struct wlr_box effect_outer_box(struct shale_toplevel *toplevel);

static void set_buffer_opacity(struct wlr_scene_buffer *buffer, int sx, int sy, void *data) {
	struct opacity_ctx *ctx = data;
	(void)sx;
	(void)sy;

	/* Keep compositor opacity separate from client alpha in our state: the
	 * scene helper resets the public buffer opacity on commits. */
	shale_scene_buffer_set_opacity(buffer, ctx->opacity);
}

/* Scene helpers own source boxes (viewport, buffer scale and transform). Keep
 * those intact and clip all content against one window boundary instead. */
struct content_surface {
	struct wlr_addon addon;
	struct wl_listener commit;
	struct shale_toplevel *toplevel;
	struct wlr_scene_buffer *buffer;
	wlr_scene_buffer_point_accepts_input_func_t accepts_input;
	double scale_x, scale_y;
	int radius;
	bool transform_valid;
	struct wlr_box transform_box, clip;
	struct shale_ipoint placed; /* the node, after the crop */
	struct wlr_fbox source;
	enum wl_output_transform transform;
};

static void content_surface_destroy(struct wlr_addon *addon) {
	struct content_surface *content = wl_container_of(addon, content, addon);
	wl_list_remove(&content->commit.link);
	wlr_addon_finish(addon);
	free(content);
}

static const struct wlr_addon_interface content_surface_impl = {
    .name = "shale-content",
    .destroy = content_surface_destroy,
};

bool shale_toplevel_scale_animating(const struct shale_toplevel *toplevel) {
	return toplevel->anim.active && (toplevel->anim.tracks & SHALE_ANIM_TRACK_SCALE);
}

static struct wlr_box content_geometry(struct shale_toplevel *toplevel,
				       struct wlr_surface *surface) {
	if (toplevel->xdg_toplevel != NULL) {
		return toplevel->xdg_toplevel->base->geometry;
	}
	return (struct wlr_box){.width = surface->current.width, .height = surface->current.height};
}

/* At rest a smaller client is centered in its tile, never stretched. */
static int rest_pad(int geo, int dest) { return geo >= dest ? 0 : (dest - geo) / 2; }

/* Reject the transparent portions of the common rounded boundary. */
static bool rounded_box_contains(struct wlr_box box, double radius, struct shale_dpoint point) {
	if (!wlr_box_contains_point(&box, point.x, point.y)) {
		return false;
	}
	double x = point.x - box.x, y = point.y - box.y;
	double dx = fmax(radius - x, fmax(x - (box.width - radius), 0));
	double dy = fmax(radius - y, fmax(y - (box.height - radius), 0));
	return dx * dx + dy * dy <= radius * radius;
}

/* The content box of the window at rest, in the layout. */
static struct wlr_box rest_content_box(struct shale_toplevel *toplevel) {
	struct wlr_box rest = shale_toplevel_rest_box(toplevel);
	int bw = shale_toplevel_border_width(toplevel);
	struct wlr_scene_node *tree = &toplevel->scene_tree->node;
	int tree_x, tree_y;
	wlr_scene_node_coords(tree, &tree_x, &tree_y);
	/* The rest box shares the parent space of the tree, which may itself move. */
	return (struct wlr_box){
	    .x = tree_x - tree->x + rest.x + bw,
	    .y = tree_y - tree->y + rest.y + bw,
	    .width = rest.width > bw * 2 ? rest.width - bw * 2 : 1,
	    .height = rest.height > bw * 2 ? rest.height - bw * 2 : 1,
	};
}

static bool awaits_size(struct shale_toplevel *toplevel, struct wlr_surface *surface);

/* The part of the content box that the window fills at rest. X has the new size at once. A Wayland
 * client can keep its own size, so only what it has drawn is sure. */
static struct wlr_box rest_filled_box(struct shale_toplevel *toplevel,
				      struct wlr_surface *surface) {
	struct wlr_box box = rest_content_box(toplevel);
	if (toplevel->xwayland_surface != NULL && awaits_size(toplevel, surface)) {
		return box;
	}
	struct wlr_box geo = content_geometry(toplevel, surface);
	return (struct wlr_box){
	    .x = box.x + rest_pad(geo.width, box.width),
	    .y = box.y + rest_pad(geo.height, box.height),
	    .width = geo.width < box.width ? geo.width : box.width,
	    .height = geo.height < box.height ? geo.height : box.height,
	};
}

/* A scale animation stretches the buffer over the moving tile. Accept only points the content
 * covers at rest, so a pointer that enters now still hits it when the animation ends. */
static bool rest_contains(struct shale_toplevel *toplevel, double x, double y) {
	struct wlr_surface *surface = shale_toplevel_surface(toplevel);
	if (surface == NULL) {
		return false;
	}
	struct wlr_box filled = rest_filled_box(toplevel, surface);
	struct wlr_box dest = rest_content_box(toplevel);
	int radius = clamp_corner_radius(shale_toplevel_effective_corner_radius(toplevel),
					 (struct shale_isize){dest.width, dest.height});
	return wlr_box_contains_point(&filled, x, y) &&
	       rounded_box_contains(dest, radius, (struct shale_dpoint){x, y});
}

static bool is_swiped(struct shale_toplevel *toplevel) {
	const struct shale_desktop *d = shale_toplevel_desktop(toplevel);
	return d != NULL && d->swiped;
}

static bool content_accepts_input(struct wlr_scene_buffer *buffer, double *sx, double *sy) {
	struct wlr_addon *addon = wlr_addon_find(&buffer->node.addons, NULL, &content_surface_impl);
	struct content_surface *content = wl_container_of(addon, content, addon);
	struct shale_dpoint point = {*sx, *sy};
	int x, y;
	wlr_scene_node_coords(&buffer->node, &x, &y);
	/* The pointer rests while the fingers swipe, and what passes below it gets nothing. */
	if (shale_toplevel_hiding(content->toplevel) || is_swiped(content->toplevel) ||
	    (shale_toplevel_scale_animating(content->toplevel) &&
	     !rest_contains(content->toplevel, x + point.x, y + point.y))) {
		return false;
	}
	shale_scene_buffer_unclip_point(buffer, &point);
	*sx = point.x;
	*sy = point.y;
	if (!rounded_box_contains(shale_scene_buffer_get_corner_clip(buffer), content->radius,
				  point)) {
		return false;
	}
	*sx /= content->scale_x;
	*sy /= content->scale_y;
	return content->accepts_input == NULL || content->accepts_input(buffer, sx, sy);
}

void shale_pointer_geometry_changed(struct shale_toplevel *toplevel) {
	if (shale_toplevel_scale_animating(toplevel)) {
		toplevel->server->pointer_rebase_due = true;
	} else {
		shale_pointer_rebase(toplevel->server);
	}
}

/* Whether the client still has to draw at the size that it was told. */
static bool awaits_size(struct shale_toplevel *toplevel, struct wlr_surface *surface) {
	if (toplevel->xdg_toplevel != NULL) {
		struct wlr_xdg_surface *xdg = toplevel->xdg_toplevel->base;
		struct wlr_xdg_toplevel_configure *want = &toplevel->xdg_toplevel->scheduled;
		return xdg->scheduled_serial != xdg->current.configure_serial && want->width > 0 &&
		       (want->width != xdg->geometry.width || want->height != xdg->geometry.height);
	}
	return surface->current.width != toplevel->xwayland_surface->width ||
	       surface->current.height != toplevel->xwayland_surface->height;
}

bool shale_toplevel_settles_at(struct shale_toplevel *top, double x, double y) {
	struct wlr_surface *surface = shale_toplevel_surface(top);
	struct wlr_box box = rest_content_box(top);
	return surface != NULL && wlr_box_contains_point(&box, x, y) &&
	       (shale_toplevel_scale_animating(top) || awaits_size(top, surface));
}

bool shale_toplevel_slides_to(struct shale_toplevel *top, double x, double y) {
	return shale_toplevel_scale_animating(top) && rest_contains(top, x, y);
}

struct shale_dpoint shale_toplevel_rest_point(struct shale_toplevel *top, double x, double y) {
	struct wlr_surface *surface = shale_toplevel_surface(top);
	struct wlr_box box = rest_content_box(top);
	struct wlr_box geo = content_geometry(top, surface);
	if (rest_contains(top, x, y)) {
		box = rest_filled_box(top, surface);
	}
	return (struct shale_dpoint){x - box.x + geo.x, y - box.y + geo.y};
}

/* Whether the content is where shale_effects_apply_toplevel would put it. */
static bool content_is_placed(struct shale_toplevel *toplevel) {
	if (shale_toplevel_scale_animating(toplevel)) {
		return false;
	}
	struct wlr_box geometry = content_geometry(toplevel, shale_toplevel_surface(toplevel));
	struct wlr_box box =
	    box_inset(effect_outer_box(toplevel), shale_toplevel_border_width(toplevel));
	return wlr_box_equal(&geometry, &toplevel->placed.geometry) &&
	       box.width == toplevel->placed.box.width && box.height == toplevel->placed.box.height;
}

static void content_committed(struct wl_listener *listener, void *data) {
	const struct wlr_surface_state *now = &((struct wlr_surface *)data)->current;
	struct content_surface *content = wl_container_of(listener, content, commit);
	/* Registered after the scene helper: restore effects after it resets
	 * the destination size and position, including on desynchronized
	 * children. */
	struct shale_toplevel *toplevel = content->toplevel;
	bool kept = content->transform_valid && shale_scene_buffer_kept(content->buffer);
	content->transform_valid = kept;
	/* New pixels in the same form need no effects again. A subsurface can be new or moved, and
	 * wlroots puts the buffer of one back to 0,0 of its tree at each commit. */
	const struct wlr_scene_node *node = &content->buffer->node;
	bool moved = node->x != content->placed.x || node->y != content->placed.y;
	if (!kept || moved || !wl_list_empty(&now->subsurfaces_above) ||
	    !wl_list_empty(&now->subsurfaces_below) || !content_is_placed(toplevel)) {
		shale_effects_apply_toplevel(toplevel);
	}
	if (toplevel->node != NULL) {
		shale_overview_mark_dirty(toplevel->server, toplevel->node->id);
	}
	shale_pointer_rebase_if_due(toplevel->server);
}

struct content_transform_ctx {
	struct shale_toplevel *toplevel;
	struct wlr_surface *surface;
	struct wlr_scene_buffer *buffer;
	int origin_x, origin_y;
	int offset_x, offset_y;
	int dest_w, dest_h;
	int pad_x, pad_y;
	double scale_x, scale_y;
	int radius;
};

static struct content_surface *content_surface_get(struct shale_toplevel *toplevel,
						   struct wlr_scene_buffer *buffer,
						   struct wlr_surface *surface) {
	struct wlr_addon *addon = wlr_addon_find(&buffer->node.addons, NULL, &content_surface_impl);
	struct content_surface *content;
	if (addon != NULL) {
		return wl_container_of(addon, content, addon);
	}
	/* Crop state must reset before the content commit listener runs. */
	shale_scene_buffer_restore_clip(buffer);
	content = shale_xcalloc(1, sizeof(*content));
	content->toplevel = toplevel;
	content->buffer = buffer;
	content->accepts_input = buffer->point_accepts_input;
	wlr_addon_init(&content->addon, &buffer->node.addons, NULL, &content_surface_impl);
	content->commit.notify = content_committed;
	wl_signal_add(&surface->events.commit, &content->commit);
	buffer->point_accepts_input = content_accepts_input;
	return content;
}

/* The iterators of wlroots skip a subsurface that is not mapped yet. Its first commit maps it, and
 * that commit needs the listener too. */
static void attach_content(struct shale_toplevel *toplevel, struct wlr_surface *root,
			   struct wlr_scene_node *node) {
	if (node->type == WLR_SCENE_NODE_TREE) {
		struct wlr_scene_node *child;
		wl_list_for_each(child, &wlr_scene_tree_from_node(node)->children, link) {
			attach_content(toplevel, root, child);
		}
	} else if (node->type == WLR_SCENE_NODE_BUFFER) {
		struct wlr_scene_buffer *buffer = wlr_scene_buffer_from_node(node);
		struct wlr_scene_surface *scene = wlr_scene_surface_try_from_buffer(buffer);
		if (scene != NULL && wlr_surface_get_root_surface(scene->surface) == root) {
			content_surface_get(toplevel, buffer, scene->surface);
		}
	}
}

static void apply_content_surface(struct wlr_surface *surface, int sx, int sy, void *data) {
	struct content_transform_ctx *ctx = data;
	struct wlr_scene_buffer *buffer = ctx->buffer;
	struct wlr_scene_surface *scene_surface = wlr_scene_surface_try_from_buffer(buffer);
	if (scene_surface == NULL || scene_surface->surface != surface) {
		return;
	}
	struct content_surface *content = content_surface_get(ctx->toplevel, buffer, surface);
	/* Round shared edges, so adjacent child surfaces cannot develop gaps.
	 */
	int x = (int)lround((sx - ctx->offset_x) * ctx->scale_x);
	int y = (int)lround((sy - ctx->offset_y) * ctx->scale_y);
	int width = (int)lround((sx - ctx->offset_x + surface->current.width) * ctx->scale_x) - x;
	int height = (int)lround((sy - ctx->offset_y + surface->current.height) * ctx->scale_y) - y;
	if (width < 1) {
		width = 1;
	}
	if (height < 1) {
		height = 1;
	}
	x += ctx->pad_x;
	y += ctx->pad_y;
	content->scale_x =
	    surface->current.width > 0 ? (double)width / surface->current.width : 1.0;
	content->scale_y =
	    surface->current.height > 0 ? (double)height / surface->current.height : 1.0;
	int parent_x, parent_y;
	wlr_scene_node_coords(&buffer->node.parent->node, &parent_x, &parent_y);
	struct wlr_box box = {ctx->origin_x + x - parent_x, ctx->origin_y + y - parent_y, width,
			      height};
	struct wlr_box clip = {-x, -y, ctx->dest_w, ctx->dest_h};
	struct wlr_fbox source;
	wlr_surface_get_buffer_source_box(surface, &source);
	/* Focus and animation updates also visit unchanged siblings. Restoring
	 * and reapplying a crop damages the entire buffer even when its final
	 * state is identical. A client commit invalidates this cache because
	 * the scene helper restores native geometry before our listener runs.
	 */
	if (content->transform_valid && buffer->node.x == content->placed.x &&
	    buffer->node.y == content->placed.y && wlr_box_equal(&content->transform_box, &box) &&
	    wlr_box_equal(&content->clip, &clip) && wlr_fbox_equal(&content->source, &source) &&
	    content->transform == surface->current.transform && content->radius == ctx->radius) {
		return;
	}
	if (!wlr_box_equal(&content->transform_box, &box) ||
	    !wlr_box_equal(&content->clip, &clip)) {
		shale_pointer_geometry_changed(ctx->toplevel);
	}
	shale_scene_buffer_restore_clip(buffer);
	content->transform_valid = true;
	content->transform_box = box;
	content->clip = clip;
	content->source = source;
	content->transform = surface->current.transform;
	content->radius = ctx->radius;
	wlr_scene_buffer_set_source_box(buffer, &source);
	wlr_scene_buffer_set_transform(buffer, surface->current.transform);
	wlr_scene_node_set_position(&buffer->node, box.x, box.y);
	wlr_scene_buffer_set_dest_size(buffer, width, height);
	pixman_region32_t opaque;
	pixman_region32_init(&opaque);
	wlr_region_scale_xy(&opaque, &surface->opaque_region, (float)content->scale_x,
			    (float)content->scale_y);
	wlr_scene_buffer_set_opaque_region(buffer, &opaque);
	pixman_region32_fini(&opaque);
	shale_scene_buffer_set_corner_clip(buffer, &clip, corner_radii_all(ctx->radius));
	content->placed = (struct shale_ipoint){buffer->node.x, buffer->node.y};
}

static void sync_content_buffer(struct wlr_scene_buffer *buffer, int sx, int sy, void *data) {
	(void)sx;
	(void)sy;
	struct content_transform_ctx *ctx = data;
	ctx->buffer = buffer;
	/* Popups have separate root surfaces and remain outside this transform.
	 */
	wlr_surface_for_each_surface(ctx->surface, apply_content_surface, ctx);
}

/* keep_pad: old content that waits for the client does not jump to the middle of a larger box. */
static void sync_toplevel_content(struct shale_toplevel *toplevel, int dest_w, int dest_h,
				  bool keep_pad) {
	if (toplevel == NULL || toplevel->scene_tree == NULL) {
		return;
	}
	struct wlr_surface *surface = shale_toplevel_surface(toplevel);
	if (surface == NULL) {
		return;
	}
	struct wlr_box geo = content_geometry(toplevel, surface);
	if (geo.width <= 0 || geo.height <= 0) {
		return;
	}
	/* Scale only inside a scale animation; at rest a client that keeps its own size is drawn
	 * at native size, centered when smaller and clipped when larger, never stretched. */
	bool animating = shale_toplevel_scale_animating(toplevel);
	struct content_transform_ctx ctx = {
	    .toplevel = toplevel,
	    .surface = surface,
	    .offset_x = geo.x,
	    .offset_y = geo.y,
	    .dest_w = dest_w,
	    .dest_h = dest_h,
	    .pad_x = animating ? 0 : rest_pad(geo.width, dest_w),
	    .pad_y = animating ? 0 : rest_pad(geo.height, dest_h),
	    .scale_x = animating ? (double)dest_w / geo.width : 1.0,
	    .scale_y = animating ? (double)dest_h / geo.height : 1.0,
	    .radius = clamp_corner_radius(shale_toplevel_effective_corner_radius(toplevel),
					  (struct shale_isize){dest_w, dest_h}),
	};
	bool held = false;
	if (keep_pad && ctx.pad_x > toplevel->content_pad_x) {
		ctx.pad_x = toplevel->content_pad_x;
		held = true;
	}
	if (keep_pad && ctx.pad_y > toplevel->content_pad_y) {
		ctx.pad_y = toplevel->content_pad_y;
		held = true;
	}
	toplevel->placed.geometry = geo;
	toplevel->placed.box =
	    animating || held ? (struct shale_isize){0} : (struct shale_isize){dest_w, dest_h};
	toplevel->content_pad_x = ctx.pad_x;
	toplevel->content_pad_y = ctx.pad_y;
	wlr_scene_node_coords(&toplevel->scene_tree->node, &ctx.origin_x, &ctx.origin_y);
	/* At each commit wlroots puts the buffer of the window at 0,0 of its tree, and that tree at
	 * the negative offset of the geometry. So the padding is up here, and the buffer stays
	 * there. */
	if (toplevel->content_tree != NULL) {
		int x = ctx.pad_x - (int)lround(geo.x * ctx.scale_x);
		int y = ctx.pad_y - (int)lround(geo.y * ctx.scale_y);
		wlr_scene_node_set_position(&toplevel->content_tree->node, geo.x + (x > 0 ? x : 0),
					    geo.y + (y > 0 ? y : 0));
	}
	attach_content(toplevel, surface, &toplevel->scene_tree->node);
	wlr_scene_node_for_each_buffer(&toplevel->scene_tree->node, sync_content_buffer, &ctx);
	shale_popups_sync(toplevel->server);
	shale_input_method_update_popups(toplevel->server);
}

/* Clips the content to its new box at once: the client can take a while to draw the new size. */
void shale_toplevel_place_content(struct shale_toplevel *toplevel, struct wlr_box content) {
	shale_toplevel_set_position(toplevel, content.x, content.y);
	if (!shale_toplevel_scale_animating(toplevel)) {
		sync_toplevel_content(toplevel, content.width, content.height, true);
	}
}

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
 * would draw a frame on the screen beside it. */
static struct shale_ipoint resize_position(const struct shale_animation_state *anim,
					   struct shale_ipoint from, struct shale_ipoint to) {
	return (struct shale_ipoint){anim->box_to.width < anim->box_from.width ? from.x : to.x,
				     anim->box_to.height < anim->box_from.height ? from.y : to.y};
}

static void animation_apply_box(struct shale_toplevel *toplevel, struct wlr_box box) {
	if (toplevel == NULL || toplevel->scene_tree == NULL) {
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
	struct shale_ipoint to = {box.x + bw, box.y + bw};
	struct shale_ipoint first =
	    resize_position(&toplevel->anim, toplevel->place, to);
	shale_toplevel_set_position(toplevel, first.x, first.y);
	sync_toplevel_content(toplevel, width, height, false);
	bool focused = shale_toplevel_is_focused(toplevel->server, toplevel);
	shale_border_update_box(toplevel, box, focused,
				toplevel->node && (toplevel->flags & NODE_FLAG_URGENT), bw == 0);
	shale_fx_blur_toplevel_update_box(toplevel, box);
	shale_toplevel_set_position(toplevel, to.x, to.y);
}

void shale_toplevel_finish_animation(struct shale_toplevel *toplevel) {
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

/* It is in a tree, floating or in the scratchpad: not closed, and not an X11 popup. */
static bool toplevel_is_managed(const struct shale_toplevel *toplevel) {
	return toplevel->node != NULL || toplevel->scratchpad_entry != NULL;
}

static void animation_apply_one(struct shale_toplevel *toplevel, uint32_t now, bool *any_active) {
	if (toplevel == NULL || toplevel->scene_tree == NULL || !toplevel->anim.active) {
		return;
	}
	struct shale_animation_state *anim = &toplevel->anim;
	bool done;
	double eased = anim_eased(anim, now, &done);

	if (anim->tracks & SHALE_ANIM_TRACK_OPACITY) {
		struct opacity_ctx ctx = {
		    .opacity = (float)anim_frame_opacity(anim, eased, done),
		};
		wlr_scene_node_for_each_buffer(&toplevel->scene_tree->node, set_buffer_opacity,
					       &ctx);
		shale_fx_blur_toplevel_update(toplevel);
		if (anim->tracks & SHALE_ANIM_TRACK_SCALE) {
			/* The box below brings the border too. */
		} else if (toplevel->node != NULL) {
			shale_border_update(toplevel,
					    shale_toplevel_is_focused(toplevel->server, toplevel));
		} else if (toplevel->scratchpad_entry != NULL) {
			shale_border_update_box(
			    toplevel, toplevel->scratchpad_box,
			    shale_toplevel_is_focused(toplevel->server, toplevel), false, false);
		}
	}
	if (anim->tracks & (SHALE_ANIM_TRACK_SCALE)) {
		struct wlr_box box = anim_frame_box(anim, eased, done);
		if (done) {
			anim->active = false; /* the last frame draws the content at rest */
		}
		animation_apply_box(toplevel, box);
	}

	if (done) {
		shale_toplevel_finish_animation(toplevel);
		shale_pointer_rebase_if_due(toplevel->server);
	} else {
		*any_active = true;
	}
}

static void set_layer_buffer_opacity(struct wlr_scene_buffer *buffer, int sx, int sy, void *data) {
	(void)sx;
	(void)sy;
	wlr_scene_buffer_set_opacity(buffer, *(float *)data);
}

/* The scene surface helper installs one hook on every surface buffer. */
static wlr_scene_buffer_point_accepts_input_func_t layer_surface_accepts_input;

/* SceneFX hit-tests in the scaled dest box; map back to surface space as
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
		float opacity = (float)anim_frame_opacity(anim, eased, done);
		wlr_scene_node_for_each_buffer(&surface->scene_layer_surface->tree->node,
					       set_layer_buffer_opacity, &opacity);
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
	}
	if (done) {
		anim->active = false;
		anim->tracks = 0;
	} else {
		*any_active = true;
	}
}

void shale_layer_animation_apply(struct shale_layer_surface *surface) {
	bool any_active = false;
	layer_animation_apply_one(surface, now_msec(), &any_active);
}

/* Retained close snapshots animate independently of client-owned surfaces. */
#define SHALE_CLOSE_SNAPSHOT_MAX_BUFFERS 16

struct shale_close_snapshot_buffer {
	struct wlr_scene_buffer *node;
	struct wlr_box orig; /* snapshot-relative geometry */
};

struct shale_close_snapshot {
	struct wl_list link; /* server->close_snapshots */
	struct wlr_scene_tree *tree;
	struct wlr_box orig_box; /* == anim.box_from; buffers' orig base */
	int buffer_count;
	struct shale_close_snapshot_buffer buffers[SHALE_CLOSE_SNAPSHOT_MAX_BUFFERS];
	struct shale_animation_state anim;
	struct wlr_addon private_mark;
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
	wlr_scene_buffer_set_opaque_region(copy, &buffer->opaque_region);
	wlr_scene_buffer_set_opacity(copy, buffer->opacity);
	wlr_scene_buffer_set_filter_mode(copy, buffer->filter_mode);
	wlr_scene_buffer_set_transfer_function(copy, buffer->transfer_function);
	wlr_scene_buffer_set_primaries(copy, buffer->primaries);
	wlr_scene_buffer_set_source_box(copy, &buffer->src_box);
	int relative_x = sx - ctx->origin_x;
	int relative_y = sy - ctx->origin_y;
	wlr_scene_node_set_position(&copy->node, relative_x, relative_y);
	wlr_scene_buffer_set_transform(copy, buffer->transform);
	shale_scene_buffer_copy_buffer(copy, buffer);
	wlr_scene_buffer_set_corner_radii(copy, buffer->corners);

	struct shale_close_snapshot_buffer *rec = &snap->buffers[snap->buffer_count++];
	rec->node = copy;
	rec->orig = (struct wlr_box){
	    .x = relative_x,
	    .y = relative_y,
	    .width = dst_w,
	    .height = dst_h,
	};
}

/* The from/to pairs keep the field order of struct shale_animation_state. */
/* NOLINTBEGIN(bugprone-easily-swappable-parameters) */
bool shale_scene_start_close_snapshot(struct shale_server *server, struct wlr_scene_tree *parent,
				      struct wlr_scene_node *source_root, struct wlr_box box_from,
				      struct wlr_box box_to, uint32_t tracks, double opacity_from,
				      double opacity_to, uint32_t duration_ms,
				      struct shale_curve curve) {
	if (server == NULL || parent == NULL || source_root == NULL || tracks == 0 ||
	    duration_ms == 0) {
		return false;
	}
	struct shale_close_snapshot *snap = shale_xcalloc(1, sizeof(*snap));
	snap->tree = wlr_scene_tree_create(parent);
	if (snap->tree == NULL) {
		free(snap);
		return false;
	}
	struct close_snapshot_capture_ctx capture_ctx = {
	    .snap = snap,
	    .origin_x = box_from.x,
	    .origin_y = box_from.y,
	};
	wlr_scene_node_for_each_buffer(source_root, close_snapshot_capture_buffer, &capture_ctx);
	if (snap->buffer_count == 0) {
		/* A surface closed before its first commit has no snapshot. */
		wlr_scene_node_destroy(&snap->tree->node);
		free(snap);
		return false;
	}
	struct shale_toplevel *toplevel = source_root->data;
	shale_private_mark(&snap->private_mark, &snap->tree->node,
			   toplevel != NULL && toplevel->is_private);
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
	shale_animation_kick(server);
	return true;
}
/* NOLINTEND(bugprone-easily-swappable-parameters) */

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
		float opacity = (float)anim_frame_opacity(anim, eased, done);
		wlr_scene_node_for_each_buffer(&snap->tree->node, set_layer_buffer_opacity,
					       &opacity);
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

bool shale_animation_tick(struct shale_server *server) {
	if (server == NULL) {
		return false;
	}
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
	struct shale_toplevel *top, *top_tmp;
	wl_list_for_each_safe(top, top_tmp, &server->capture_toplevels, capture_link) {
		if (toplevel_is_managed(top)) {
			animation_apply_one(top, ctx.now, &ctx.any_active);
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
	if (shale_tiled_move_preview_tick(server, ctx.now)) {
		ctx.any_active = true;
	}
	if (shale_workspace_swipe_tick(server, ctx.now)) {
		ctx.any_active = true;
	}
	if (shale_overview_tick(server, ctx.now)) {
		ctx.any_active = true;
	}
	shale_popups_sync(server);
	shale_input_method_update_popups(server);
	server->animation_tick_any_active = ctx.any_active;
	return ctx.any_active;
}

#define SHALE_ANIMATION_WATCHDOG_MS 200
#define SHALE_ANIMATION_STEP_MS 4

/* A step of an animation damages the screens that it is on, and each frame brings the next step. A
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
void shale_animation_kick(struct shale_server *server) {
	if (server == NULL) {
		return;
	}
	server->animation_tick_valid = false;
	if (server->animation_timer != NULL) {
		wl_event_source_timer_update(server->animation_timer, 1);
	}
}

uint32_t shale_now_msec(void) { return now_msec(); }

static struct wlr_box toplevel_current_box(struct shale_toplevel *toplevel, bool *ok) {
	if (toplevel->node != NULL) {
		*ok = toplevel->has_outer_box;
		return toplevel->last_outer_box;
	}
	*ok = toplevel->scratchpad_entry != NULL;
	return toplevel->scratchpad_box;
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

static struct shale_anim_kind_spec toplevel_resolve_kind(struct shale_toplevel *toplevel,
							 enum shale_anim_kind kind) {
	struct shale_animation_effect legacy = toplevel->applied_effects.animation;
	if (toplevel->node != NULL) {
		legacy = shale_node_effective_animation(toplevel->server, toplevel->node);
	}
	int legacy_dur = legacy.window_close;
	if (kind == SHALE_ANIM_KIND_OPEN || kind == SHALE_ANIM_KIND_SHOW) {
		legacy_dur = legacy.window_open;
	}
	return shale_animation_resolve(kind, toplevel, legacy_dur);
}

/* Starts an enter or hide animation of the window with this box. A running animation that it
 * replaces has not placed the window in the box yet, and one without the scale track never will. */
static struct shale_animation_state *replace_animation(struct shale_toplevel *toplevel,
						       const struct shale_anim_kind_spec *spec,
						       uint32_t tracks, struct wlr_box box) {
	bool unplaced =
	    shale_toplevel_scale_animating(toplevel) && !(tracks & SHALE_ANIM_TRACK_SCALE);
	toplevel->anim = shale_animation_begin(tracks, spec->duration_ms, spec->curve);
	if (unplaced) {
		animation_apply_box(toplevel, box);
	}
	return &toplevel->anim;
}

/* Shared entry animation for map, scratchpad, and workspace visibility. */
static void toplevel_start_enter_animation(struct shale_toplevel *toplevel,
					   enum shale_anim_kind kind) {
	if (toplevel == NULL || toplevel->scene_tree == NULL) {
		return;
	}
	struct shale_anim_kind_spec spec = toplevel_resolve_kind(toplevel, kind);
	uint32_t tracks = spec.tracks;
	bool have_box;
	struct wlr_box target = toplevel_current_box(toplevel, &have_box);
	if (!have_box) {
		tracks &= ~SHALE_ANIM_TRACK_SCALE;
	}
	if (spec.duration_ms == 0 || tracks == 0) {
		return;
	}
	struct shale_animation_state *anim = replace_animation(toplevel, &spec, tracks, target);
	if (tracks & SHALE_ANIM_TRACK_OPACITY) {
		anim->opacity_from = spec.opacity_from;
		anim->opacity_to = shale_toplevel_effective_opacity(toplevel);
	}
	if (tracks & SHALE_ANIM_TRACK_SCALE) {
		anim->box_from = shale_anim_scaled_offset_box(target, &spec);
		anim->box_to = target;
	}
	shale_animation_kick(toplevel->server);
}

static void toplevel_start_open_animation(struct shale_toplevel *toplevel) {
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
	if (toplevel == NULL || duration_ms == 0) {
		return;
	}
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
	shale_animation_kick(toplevel->server);
}
/* NOLINTEND(bugprone-easily-swappable-parameters) */

/* Capture retained content before unmap tears down the live scene. */
static bool toplevel_start_close_snapshot(struct shale_toplevel *toplevel) {
	if (toplevel->scene_tree == NULL || is_swiped(toplevel)) {
		return false; /* its picture would stand still in the swipe */
	}
	struct shale_anim_kind_spec spec = toplevel_resolve_kind(toplevel, SHALE_ANIM_KIND_CLOSE);
	if (spec.duration_ms == 0 || spec.tracks == 0) {
		return false;
	}
	uint32_t tracks = spec.tracks;
	bool have_box;
	struct wlr_box outer_from = toplevel_current_box(toplevel, &have_box);
	if (!have_box) {
		tracks &= ~SHALE_ANIM_TRACK_SCALE;
	}
	struct wlr_box content_from = box_inset(outer_from, shale_toplevel_border_width(toplevel));
	struct wlr_box content_to = (tracks & SHALE_ANIM_TRACK_SCALE)
					? shale_anim_scaled_offset_box(content_from, &spec)
					: content_from;
	double opacity_from = shale_toplevel_effective_opacity(toplevel);
	return shale_scene_start_close_snapshot(
	    toplevel->server, shale_fx_layer(toplevel->server, SHALE_FX_FADE),
	    &toplevel->scene_tree->node, content_from, content_to, tracks, opacity_from,
	    spec.opacity_to, spec.duration_ms, spec.curve);
}

static int clamp_corner_radius(int radius, struct shale_isize size) {
	if (radius < 0) {
		return 0;
	}
	if (radius > size.width / 2) {
		radius = size.width / 2;
	}
	if (radius > size.height / 2) {
		radius = size.height / 2;
	}
	return radius;
}

struct wlr_box shale_toplevel_rest_box(struct shale_toplevel *toplevel) {
	return toplevel->node != NULL ? toplevel->node->rectangle : toplevel->scratchpad_box;
}

static struct wlr_box effect_outer_box(struct shale_toplevel *toplevel) {
	return shale_toplevel_current_animated_box(toplevel, shale_toplevel_rest_box(toplevel));
}

/* Keep effect siblings in explicit bottom-to-top SceneFX order. */
static void restack_toplevel_effects(struct shale_toplevel *toplevel) {
	struct wlr_scene_node *anchor = NULL;
	if (toplevel->blur != NULL) {
		wlr_scene_node_lower_to_bottom(&toplevel->blur->node);
		anchor = &toplevel->blur->node;
	}
	if (toplevel->shadow != NULL) {
		if (anchor != NULL) {
			wlr_scene_node_place_above(&toplevel->shadow->node, anchor);
		} else {
			wlr_scene_node_lower_to_bottom(&toplevel->shadow->node);
		}
		anchor = &toplevel->shadow->node;
	}
	if (toplevel->content_tree != NULL) {
		if (anchor != NULL) {
			wlr_scene_node_place_above(&toplevel->content_tree->node, anchor);
		} else {
			wlr_scene_node_lower_to_bottom(&toplevel->content_tree->node);
		}
		anchor = &toplevel->content_tree->node;
	}
	/* Above the content: SceneFX rounds buffers 0.25 px further out than rects, so content on
	 * top would eat into the inside of the border arc. */
	for (int i = 0; i < 4; i++) {
		struct wlr_scene_node *nodes[] = {
		    toplevel->border[i] != NULL ? &toplevel->border[i]->node : NULL,
		    toplevel->border_corner[i] != NULL ? &toplevel->border_corner[i]->node : NULL,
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
}

void shale_effects_apply_toplevel(struct shale_toplevel *toplevel) {
	if (toplevel == NULL || toplevel->scene_tree == NULL) {
		return;
	}
	/* Override-redirect surfaces (menus and capture overlays) have no
	 * managed node or scratchpad geometry. Applying managed effects on
	 * focus would resize their root buffer to the empty fallback box,
	 * collapsing it to 1x1. Leave their client-owned content untouched. */
	if (toplevel->xwayland_surface != NULL && toplevel->xwayland_surface->override_redirect) {
		return;
	}
	struct shale_applied_effects *applied = &toplevel->applied_effects;
	struct shale_applied_effects now = {
	    .initialized = true,
	    .blur = shale_toplevel_effective_blur(toplevel),
	    .opacity = shale_toplevel_effective_opacity(toplevel),
	    .corner_radius = shale_toplevel_effective_corner_radius(toplevel),
	    .animation = toplevel->node != NULL
			     ? shale_node_effective_animation(toplevel->server, toplevel->node)
			     : applied->animation,
	};
	struct opacity_ctx ctx = {
	    .opacity = (float)shale_toplevel_render_opacity(toplevel),
	};
	wlr_scene_node_for_each_buffer(&toplevel->scene_tree->node, set_buffer_opacity, &ctx);
	shale_fx_blur_toplevel_update(toplevel);
	struct wlr_box content =
	    box_inset(effect_outer_box(toplevel), shale_toplevel_border_width(toplevel));
	sync_toplevel_content(toplevel, content.width, content.height, false);
	*applied = now;
	restack_toplevel_effects(toplevel);
}

void shale_effects_apply_all(struct shale_server *server) {
	struct shale_toplevel *top;
	wl_list_for_each(top, &server->capture_toplevels, capture_link) {
		if (toplevel_is_managed(top)) {
			shale_effects_apply_toplevel(top);
		}
	}
	shale_layer_effects_reapply_all(server);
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

void shale_toplevel_set_size(struct shale_toplevel *toplevel, int width, int height) {
	if (width < 1) {
		width = 1;
	}
	if (height < 1) {
		height = 1;
	}
	if (toplevel->xdg_toplevel != NULL) {
		struct wlr_xdg_toplevel *xdg = toplevel->xdg_toplevel;
		const struct wlr_box *now = &xdg->base->geometry;
		const struct shale_isize *answer = &toplevel->answer.size;
		/* wlroots sends each call to the client, and many clients answer with a frame. A
		 * client can answer with another size, as a terminal with its cells; only one that
		 * left its answer by itself is asked again. */
		if (xdg->scheduled.width != width || xdg->scheduled.height != height ||
		    now->width != answer->width || now->height != answer->height) {
			wlr_xdg_toplevel_set_size(xdg, width, height);
		}
	} else if (toplevel->xwayland_surface != NULL) {
		int bw = shale_toplevel_border_width(toplevel);
		int x = toplevel->node ? toplevel->node->rectangle.x + bw
				       : toplevel->scene_tree->node.x;
		int y = toplevel->node ? toplevel->node->rectangle.y + bw
				       : toplevel->scene_tree->node.y;
		shale_xwayland_configure(toplevel, x, y, width, height);
	}
}

void shale_toplevel_set_activated(struct shale_toplevel *toplevel, bool activated) {
	if (toplevel == NULL) {
		return;
	}
	activated = activated || shale_transient_seats_focuses(toplevel->server, toplevel);
	if (toplevel->xdg_toplevel != NULL) {
		/* wlroots sends each call to the client, and many clients answer with a frame. */
		if (toplevel->xdg_toplevel->scheduled.activated != activated) {
			wlr_xdg_toplevel_set_activated(toplevel->xdg_toplevel, activated);
		}
	} else if (toplevel->xwayland_surface != NULL) {
		shale_xwayland_set_activated(toplevel, activated);
	}
	if (toplevel->foreign_handle != NULL) {
		wlr_foreign_toplevel_handle_v1_set_activated(toplevel->foreign_handle, activated);
	}
	shale_events_mark_window(toplevel);
}

void shale_toplevel_set_fullscreen(struct shale_toplevel *toplevel, bool fullscreen) {
	if (toplevel->xdg_toplevel != NULL) {
		wlr_xdg_toplevel_set_fullscreen(toplevel->xdg_toplevel, fullscreen);
	} else if (toplevel->xwayland_surface != NULL) {
		wlr_xwayland_surface_set_fullscreen(toplevel->xwayland_surface, fullscreen);
	}
	if (toplevel->foreign_handle != NULL) {
		wlr_foreign_toplevel_handle_v1_set_fullscreen(toplevel->foreign_handle, fullscreen);
	}
}

static void shale_toplevel_send_close_now(struct shale_toplevel *toplevel) {
	if (toplevel->xdg_toplevel != NULL) {
		wlr_xdg_toplevel_send_close(toplevel->xdg_toplevel);
	} else if (toplevel->xwayland_surface != NULL) {
		wlr_xwayland_surface_close(toplevel->xwayland_surface);
	}
}

static bool foreign_toplevel_update_output(struct shale_toplevel *toplevel) {
	if (toplevel == NULL || toplevel->foreign_handle == NULL) {
		return false;
	}
	bool changed = false;
	struct wlr_foreign_toplevel_handle_v1 *handle = toplevel->foreign_handle;
	struct wlr_foreign_toplevel_handle_v1_output *entry, *tmp;
	struct wlr_box box = toplevel->node ? toplevel->node->rectangle : (struct wlr_box){0};
	bool visible = shale_toplevel_is_shown(toplevel);
	wl_list_for_each_safe(entry, tmp, &handle->outputs, link) {
		struct wlr_box ob, intersection;
		wlr_output_layout_get_box(toplevel->server->output_layout, entry->output, &ob);
		if (!visible || !wlr_box_intersection(&intersection, &box, &ob)) {
			wlr_foreign_toplevel_handle_v1_output_leave(handle, entry->output);
			changed = true;
		}
	}
	for (struct shale_monitor *m = toplevel->server->mon_head; visible && m; m = m->next) {
		struct wlr_box intersection;
		if (m->output && wlr_box_intersection(&intersection, &box, &m->rectangle)) {
			int entered = wl_list_length(&handle->outputs);
			wlr_foreign_toplevel_handle_v1_output_enter(handle, m->output->wlr_output);
			changed |= wl_list_length(&handle->outputs) != entered;
		}
	}
	return changed;
}

const char *shale_protocol_string(const char *s, char buf[SHALE_PROTOCOL_STRING_MAX + 1]) {
	if (s == NULL) {
		return "";
	}
	size_t len = strnlen(s, SHALE_PROTOCOL_STRING_MAX + 1);
	if (len <= SHALE_PROTOCOL_STRING_MAX) {
		return s;
	}
	len = SHALE_PROTOCOL_STRING_MAX;
	/* A continuation byte at s[len] means a character straddles the cut. */
	while (len > 0 && ((unsigned char)s[len] & 0xC0) == 0x80) {
		len--;
	}
	memcpy(buf, s, len);
	buf[len] = '\0';
	return buf;
}

static bool foreign_str_changed(const char *current, const char *next) {
	return current == NULL || strcmp(current, next) != 0;
}

/* wlroots sends title and app_id again whenever they are set, so set them only on a change. The
 * other setters ignore unchanged state. */
bool shale_foreign_toplevel_update(struct shale_toplevel *toplevel) {
	if (toplevel == NULL) {
		return false;
	}
	bool changed = false;
	char title_buf[SHALE_PROTOCOL_STRING_MAX + 1];
	char app_id_buf[SHALE_PROTOCOL_STRING_MAX + 1];
	const char *safe_title = shale_protocol_string(shale_toplevel_title(toplevel), title_buf);
	const char *safe_app_id =
	    shale_protocol_string(shale_toplevel_app_id(toplevel), app_id_buf);
	if (toplevel->foreign_handle != NULL) {
		uint32_t state = toplevel->foreign_handle->state;
		struct wlr_foreign_toplevel_handle_v1 *old_parent =
		    toplevel->foreign_handle->parent;
		if (foreign_str_changed(toplevel->foreign_handle->title, safe_title)) {
			changed = true;
			wlr_foreign_toplevel_handle_v1_set_title(toplevel->foreign_handle,
								 safe_title);
		}
		if (foreign_str_changed(toplevel->foreign_handle->app_id, safe_app_id)) {
			changed = true;
			wlr_foreign_toplevel_handle_v1_set_app_id(toplevel->foreign_handle,
								  safe_app_id);
		}
		wlr_foreign_toplevel_handle_v1_set_activated(
		    toplevel->foreign_handle,
		    shale_toplevel_is_focused(toplevel->server, toplevel));
		wlr_foreign_toplevel_handle_v1_set_fullscreen(
		    toplevel->foreign_handle,
		    toplevel->node != NULL && toplevel->state == NODE_FULLSCREEN);
		wlr_foreign_toplevel_handle_v1_set_maximized(toplevel->foreign_handle,
							     toplevel->maximized);
		wlr_foreign_toplevel_handle_v1_set_minimized(toplevel->foreign_handle,
							     toplevel->minimized);
		struct shale_toplevel *parent = NULL;
		if (toplevel->xdg_toplevel && toplevel->xdg_toplevel->parent) {
			struct wlr_scene_tree *tree = toplevel->xdg_toplevel->parent->base->data;
			if (tree) {
				parent = tree->node.data;
			}
		} else if (toplevel->xwayland_surface && toplevel->xwayland_surface->parent) {
			parent = toplevel->xwayland_surface->parent->data;
		}
		wlr_foreign_toplevel_handle_v1_set_parent(toplevel->foreign_handle,
							  parent ? parent->foreign_handle : NULL);
		changed |= foreign_toplevel_update_output(toplevel);
		changed |= toplevel->foreign_handle->state != state ||
			   toplevel->foreign_handle->parent != old_parent;
	}
	if (toplevel->ext_foreign_handle != NULL &&
	    (foreign_str_changed(toplevel->ext_foreign_handle->title, safe_title) ||
	     foreign_str_changed(toplevel->ext_foreign_handle->app_id, safe_app_id))) {
		struct wlr_ext_foreign_toplevel_handle_v1_state state = {
		    .title = safe_title,
		    .app_id = safe_app_id,
		};
		wlr_ext_foreign_toplevel_handle_v1_update_state(toplevel->ext_foreign_handle,
								&state);
		changed = true;
	}
	return changed;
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

static void foreign_toplevel_destroy(struct shale_toplevel *toplevel) {
	if (toplevel == NULL) {
		return;
	}
	/* Detach listeners before handle destruction emits a signal. */
	if (toplevel->foreign_handle != NULL) {
		foreign_unlink_listeners(toplevel);
		wlr_foreign_toplevel_handle_v1_destroy(toplevel->foreign_handle);
		toplevel->foreign_handle = NULL;
	}
	if (toplevel->ext_foreign_handle != NULL) {
		ext_foreign_unlink_listener(toplevel);
		wlr_ext_foreign_toplevel_handle_v1_destroy(toplevel->ext_foreign_handle);
		toplevel->ext_foreign_handle = NULL;
	}
}

static void foreign_handle_destroy(struct wl_listener *listener, void *data) {
	(void)data;
	struct shale_toplevel *toplevel =
	    wl_container_of(listener, toplevel, foreign_handle_destroy);
	foreign_unlink_listeners(toplevel);
	toplevel->foreign_handle = NULL;
}

static void ext_foreign_handle_destroy(struct wl_listener *listener, void *data) {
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
	struct wlr_foreign_toplevel_handle_v1_activated_event *event = data;
	if (event->seat == toplevel->server->seat) {
		shale_toplevel_activate_visible(toplevel);
	}
	shale_foreign_toplevel_update(toplevel);
}

static void foreign_request_close(struct wl_listener *listener, void *data) {
	(void)data;
	struct shale_toplevel *toplevel =
	    wl_container_of(listener, toplevel, foreign_request_close);
	if (!toplevel->server->session_locked) {
		shale_toplevel_close(toplevel);
	}
}

static void foreign_request_fullscreen(struct wl_listener *listener, void *data) {
	struct shale_toplevel *toplevel =
	    wl_container_of(listener, toplevel, foreign_request_fullscreen);
	struct wlr_foreign_toplevel_handle_v1_fullscreen_event *event = data;
	if (!toplevel->server->session_locked) {
		shale_toplevel_request_fullscreen(toplevel, event->fullscreen, event->output);
	}
	shale_foreign_toplevel_update(toplevel);
}

static void foreign_request_maximize(struct wl_listener *listener, void *data) {
	struct shale_toplevel *toplevel =
	    wl_container_of(listener, toplevel, foreign_request_maximize);
	struct wlr_foreign_toplevel_handle_v1_maximized_event *event = data;
	if (!toplevel->server->session_locked) {
		shale_toplevel_set_maximized(toplevel, event->maximized);
	}
}

static void foreign_request_minimize(struct wl_listener *listener, void *data) {
	struct shale_toplevel *toplevel =
	    wl_container_of(listener, toplevel, foreign_request_minimize);
	struct wlr_foreign_toplevel_handle_v1_minimized_event *event = data;
	if (!toplevel->server->session_locked) {
		shale_toplevel_set_minimized(toplevel, event->minimized);
	}
}

void shale_foreign_toplevel_create(struct shale_toplevel *toplevel) {
	if (toplevel == NULL) {
		return;
	}
	if (toplevel->foreign_handle == NULL &&
	    toplevel->server->foreign_toplevel_manager != NULL) {
		toplevel->foreign_handle = wlr_foreign_toplevel_handle_v1_create(
		    toplevel->server->foreign_toplevel_manager);
		if (toplevel->foreign_handle != NULL) {
			toplevel->foreign_handle->data = toplevel;

			toplevel->foreign_request_activate.notify = foreign_request_activate;
			wl_signal_add(&toplevel->foreign_handle->events.request_activate,
				      &toplevel->foreign_request_activate);
			toplevel->foreign_request_close.notify = foreign_request_close;
			wl_signal_add(&toplevel->foreign_handle->events.request_close,
				      &toplevel->foreign_request_close);
			toplevel->foreign_request_fullscreen.notify = foreign_request_fullscreen;
			wl_signal_add(&toplevel->foreign_handle->events.request_fullscreen,
				      &toplevel->foreign_request_fullscreen);
			toplevel->foreign_request_maximize.notify = foreign_request_maximize;
			wl_signal_add(&toplevel->foreign_handle->events.request_maximize,
				      &toplevel->foreign_request_maximize);
			toplevel->foreign_request_minimize.notify = foreign_request_minimize;
			wl_signal_add(&toplevel->foreign_handle->events.request_minimize,
				      &toplevel->foreign_request_minimize);
			toplevel->foreign_handle_destroy.notify = foreign_handle_destroy;
			wl_signal_add(&toplevel->foreign_handle->events.destroy,
				      &toplevel->foreign_handle_destroy);
		}
	}
	if (toplevel->ext_foreign_handle == NULL &&
	    toplevel->server->ext_foreign_toplevel_list != NULL) {
		char title_buf[SHALE_PROTOCOL_STRING_MAX + 1];
		char app_id_buf[SHALE_PROTOCOL_STRING_MAX + 1];
		struct wlr_ext_foreign_toplevel_handle_v1_state state = {
		    .title = shale_protocol_string(shale_toplevel_title(toplevel), title_buf),
		    .app_id = shale_protocol_string(shale_toplevel_app_id(toplevel), app_id_buf),
		};
		toplevel->ext_foreign_handle = wlr_ext_foreign_toplevel_handle_v1_create(
		    toplevel->server->ext_foreign_toplevel_list, &state);
		if (toplevel->ext_foreign_handle != NULL) {
			toplevel->ext_foreign_handle->data = toplevel;
			toplevel->ext_foreign_handle_destroy.notify = ext_foreign_handle_destroy;
			wl_signal_add(&toplevel->ext_foreign_handle->events.destroy,
				      &toplevel->ext_foreign_handle_destroy);
		}
	}

	shale_foreign_toplevel_update(toplevel);
}

static pid_t shale_toplevel_pid(struct shale_toplevel *toplevel) {
	if (toplevel->xdg_toplevel != NULL) {
		pid_t pid = 0;
		struct wl_client *client =
		    wl_resource_get_client(toplevel->xdg_toplevel->base->resource);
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

void shale_toplevel_start_hide_animation(struct shale_toplevel *toplevel,
					 void (*on_complete)(struct shale_toplevel *toplevel,
							     void *user_data),
					 void *user_data) {
	if (toplevel == NULL) {
		return;
	}
	struct shale_anim_kind_spec spec = toplevel_resolve_kind(toplevel, SHALE_ANIM_KIND_HIDE);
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
	struct shale_animation_state *anim = replace_animation(toplevel, &spec, tracks, target);
	anim->on_complete = on_complete;
	anim->on_complete_data = user_data;
	if (tracks & SHALE_ANIM_TRACK_OPACITY) {
		anim->opacity_from = shale_toplevel_effective_opacity(toplevel);
		anim->opacity_to = spec.opacity_to;
	}
	if (tracks & SHALE_ANIM_TRACK_SCALE) {
		anim->box_from = target;
		anim->box_to = shale_anim_scaled_offset_box(target, &spec);
	}
	shale_animation_kick(toplevel->server);
}

static void disable_toplevel_scene(struct shale_toplevel *toplevel, void *data) {
	(void)data;
	if (toplevel->scene_tree == NULL) {
		return;
	}
	shale_toplevel_set_enabled(toplevel, false);
	shale_effects_apply_toplevel(toplevel);
	shale_pointer_rebase(toplevel->server);
}

/* True while the fade of shale_toplevel_set_visible(toplevel, false) runs. */
bool shale_toplevel_hiding(struct shale_toplevel *toplevel) {
	return toplevel->anim.active && toplevel->anim.on_complete == disable_toplevel_scene;
}

bool shale_toplevel_is_shown(struct shale_toplevel *toplevel) {
	return toplevel->scene_tree != NULL && toplevel->scene_tree->node.enabled &&
	       (!is_swiped(toplevel) || shale_desktop_shown(shale_toplevel_desktop(toplevel)));
}

void shale_toplevel_set_enabled(struct shale_toplevel *toplevel, bool enabled) {
	bool entering = enabled && !toplevel->scene_tree->node.enabled;
	if (enabled && shale_toplevel_hiding(toplevel)) {
		/* The end of the hide would disable the window. Undo its partial shrink. */
		toplevel->anim = (struct shale_animation_state){0};
		bool have_box;
		struct wlr_box box = toplevel_current_box(toplevel, &have_box);
		if (have_box) {
			animation_apply_box(toplevel, box);
		}
		entering = true;
	}
	wlr_scene_node_set_enabled(&toplevel->scene_tree->node, enabled);
	shale_events_mark_window(toplevel);
	if (entering) {
		/* Undo the partial fade of a hide: SceneFX skips a disabled window. */
		shale_effects_apply_toplevel(toplevel);
	}
	shale_xwayland_restack(toplevel->server);
}

/* Only a change of state animates: a visible window does not restart its show animation,
 * and a hidden or hiding one does not restart its fade. Borders stay with the border rule. */
void shale_toplevel_set_visible(struct shale_toplevel *toplevel, bool visible) {
	if (toplevel->scene_tree == NULL) {
		return;
	}
	bool entering = !toplevel->scene_tree->node.enabled || shale_toplevel_hiding(toplevel);
	if (visible) {
		shale_toplevel_set_enabled(toplevel, true);
		shale_effects_apply_toplevel(toplevel);
		if (entering && !is_swiped(toplevel)) {
			shale_toplevel_start_show_animation(toplevel);
		}
		return;
	}
	if (entering) {
		return;
	}
	if (is_swiped(toplevel)) {
		disable_toplevel_scene(toplevel, NULL); /* the fingers moved it out */
	} else {
		shale_toplevel_start_hide_animation(toplevel, disable_toplevel_scene, NULL);
	}
	shale_events_mark_window(toplevel); /* it leaves the stack of its screen */
	shale_xwayland_restack(toplevel->server);
	shale_pointer_rebase(toplevel->server);
}

/* Send close immediately; retained animation begins when unmap occurs. The locked flag stops each
 * request to close, from a command and from a taskbar. A kill passes. */
bool shale_toplevel_close(struct shale_toplevel *toplevel) {
	if (toplevel->flags & NODE_FLAG_LOCKED) {
		shale_log_info("window %u is locked and stays open", toplevel->id);
		return false;
	}
	/* A close request may open a save dialog or be cancelled. Keep the
	 * live window visible and managed; unmap owns the closing snapshot. */
	shale_toplevel_send_close_now(toplevel);
	return true;
}

void shale_toplevel_kill(struct shale_toplevel *toplevel) {
	if (toplevel->close_pending) {
		return;
	}
	toplevel->close_pending = true;
	toplevel->close_snapshot_started = toplevel_start_close_snapshot(toplevel);
	if (toplevel->close_snapshot_started && toplevel->scene_tree != NULL) {
		shale_toplevel_set_enabled(toplevel, false);
	}
	shale_toplevel_kill_now(toplevel);
}

static bool rule_bool(struct shale_server *server, struct shale_toplevel *toplevel, const char *key,
		      bool *out) {
	char value[32];
	if (!shale_rule_match_option(server, toplevel, key, value, sizeof(value))) {
		return false;
	}
	return shale_config_parse_bool(value, out);
}

static void apply_rule_flag(struct shale_toplevel *toplevel, const char *key, unsigned int bit) {
	bool value;
	if (rule_bool(toplevel->server, toplevel, key, &value)) {
		shale_tree_set_flag(toplevel, bit, value);
	}
}

static void apply_rule_center(struct shale_toplevel *toplevel, struct shale_desktop *dest) {
	struct shale_length position[2];
	bool value;
	if (!rule_bool(toplevel->server, toplevel, "center", &value) || !value ||
	    shale_rule_get_position(toplevel, position) || toplevel->node == NULL ||
	    toplevel->state != NODE_FLOATING) {
		return;
	}

	shale_toplevel_apply_outer_box(
	    toplevel, box_center_in(toplevel->node->rectangle, shale_desktop_layout_rect(dest)));
	shale_border_update(toplevel, false);
}

void shale_toplevel_apply_rule_effects(struct shale_toplevel *toplevel) {
	if (toplevel == NULL) {
		return;
	}
	struct shale_rule_effects *effects = &toplevel->rule_effects;

	bool border = true;
	rule_bool(toplevel->server, toplevel, "border", &border);
	shale_tree_set_flag(toplevel, NODE_FLAG_BORDERLESS, !border);
	char value[64];
	if (shale_rule_match_option(toplevel->server, toplevel, "opacity", value, sizeof(value)) &&
	    sscanf(value, "%lf", &effects->opacity) == 1) {
		effects->opacity_set = true;
	}
	if (shale_rule_match_option(toplevel->server, toplevel, "corner", value, sizeof(value)) &&
	    sscanf(value, "%d", &effects->corner_radius) == 1) {
		effects->corner_radius_set = true;
	}
	if (shale_rule_match_option(toplevel->server, toplevel, "dim_inactive", value,
				    sizeof(value)) &&
	    sscanf(value, "%lf", &effects->dim_inactive) == 1) {
		effects->dim_inactive_set = true;
	}
	rule_bool(toplevel->server, toplevel, "blur", &effects->blur);
	if (rule_bool(toplevel->server, toplevel, "blur_xray", &effects->blur_xray)) {
		effects->blur_xray_set = true;
	}
	if (rule_bool(toplevel->server, toplevel, "blur_ignore_transparent",
		      &effects->blur_ignore_transparent)) {
		effects->blur_ignore_transparent_set = true;
	}
	if (shale_rule_match_option(toplevel->server, toplevel, "animation", value,
				    sizeof(value))) {
		snprintf(toplevel->animation_profile_override,
			 sizeof(toplevel->animation_profile_override), "%s", value);
	}
	if (shale_rule_match_option(toplevel->server, toplevel, "animation_curve", value,
				    sizeof(value))) {
		struct shale_curve curve;
		if (shale_curve_parse(value, &curve)) {
			toplevel->animation_curve_override = curve;
			toplevel->animation_curve_override_set = true;
		}
	}
	shale_effects_apply_toplevel(toplevel);
}

static void toplevel_reset_animation_rule_overrides(struct shale_toplevel *toplevel) {
	toplevel->animation_profile_override[0] = '\0';
	toplevel->animation_curve_override_set = false;
}

static void reapply_rule_effects_toplevel(struct shale_toplevel *toplevel) {
	if (toplevel == NULL) {
		return;
	}
	toplevel->rule_effects = (struct shale_rule_effects){0};
	toplevel_reset_animation_rule_overrides(toplevel);
	shale_toplevel_apply_rule_effects(toplevel);
	/* The border, the shadow and the dimming take the opacity, corner and dim values too. */
	shale_border_update(toplevel, shale_toplevel_is_focused(toplevel->server, toplevel));
}

void shale_rule_effects_reapply_all(struct shale_server *server) {
	struct shale_toplevel *top;
	wl_list_for_each(top, &server->capture_toplevels, capture_link) {
		if (toplevel_is_managed(top)) {
			reapply_rule_effects_toplevel(top);
		}
		shale_xwayland_reconfigure_decorations(top);
	}
	shale_layer_effects_reapply_all(server);
	shale_private_update(server);
	shale_protocols_update_idle(server);
}

static struct shale_desktop *rule_desktop(struct shale_server *server, const char *value) {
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
	return shale_placement_find(server, value);
}

static bool toplevel_is_transient(struct shale_toplevel *toplevel) {
	if (toplevel->xdg_toplevel != NULL) {
		struct wlr_xdg_dialog_v1 *dialog =
		    wlr_xdg_dialog_v1_try_from_wlr_xdg_toplevel(toplevel->xdg_toplevel);
		/* Toolkits can construct this optional object for ordinary
		 * windows. Its existence is not a request to leave the BSP
		 * tree. */
		return toplevel->xdg_toplevel->parent != NULL || (dialog != NULL && dialog->modal);
	}
	if (toplevel->xwayland_surface != NULL) {
		struct wlr_xwayland_surface *xsurface = toplevel->xwayland_surface;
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

bool shale_toplevel_has_fixed_size(struct shale_toplevel *toplevel) {
	if (toplevel->xwayland_surface && toplevel->xwayland_surface->size_hints) {
		xcb_size_hints_t *h = toplevel->xwayland_surface->size_hints;
		return h->min_width > 0 && h->min_height > 0 && h->min_width == h->max_width &&
		       h->min_height == h->max_height;
	}
	if (toplevel->xdg_toplevel == NULL) {
		return false;
	}
	struct wlr_xdg_toplevel_state *state = &toplevel->xdg_toplevel->current;
	return state->min_width > 0 && state->min_width == state->max_width &&
	       state->min_height > 0 && state->min_height == state->max_height;
}

static struct wlr_box center_box_in_desktop(struct wlr_box box, struct shale_desktop *d) {
	box.width = positive_or_one(box.width);
	box.height = positive_or_one(box.height);
	return box_center_in(box, shale_desktop_layout_rect(d));
}

static bool toplevel_geometry_size(struct shale_toplevel *toplevel, struct shale_isize *size) {
	if (toplevel->xdg_toplevel != NULL && toplevel->xdg_toplevel->base != NULL) {
		struct wlr_box *geo = &toplevel->xdg_toplevel->base->geometry;
		if (geo->width > 0 && geo->height > 0) {
			size->width = geo->width;
			size->height = geo->height;
			return true;
		}
	}
	return false;
}

static struct wlr_box transient_floating_box(struct shale_toplevel *toplevel,
					     struct shale_desktop *d) {
	struct wlr_surface *surface = shale_toplevel_surface(toplevel);
	struct wlr_box box = {0};
	struct shale_isize geometry;
	if (toplevel_geometry_size(toplevel, &geometry)) {
		box.width = geometry.width;
		box.height = geometry.height;
	} else if (surface != NULL && surface->current.width > 0 && surface->current.height > 0) {
		box.width = surface->current.width;
		box.height = surface->current.height;
	} else if (toplevel->xwayland_surface != NULL && toplevel->xwayland_surface->width > 0 &&
		   toplevel->xwayland_surface->height > 0) {
		box.width = toplevel->xwayland_surface->width;
		box.height = toplevel->xwayland_surface->height;
	} else {
		struct wlr_box bounds = shale_desktop_layout_rect(d);
		box.width = bounds.width / 3;
		box.height = bounds.height / 3;
	}
	shale_xwayland_constrain_size(toplevel, &box);
	int bw = shale_desktop_border_width(toplevel->server, d);
	if (shale_toplevel_server_decorations(toplevel)) {
		box.width += bw * 2;
		box.height += bw * 2;
	}
	return shale_rule_place(toplevel, center_box_in_desktop(box, d),
				shale_desktop_layout_rect(d));
}

static struct shale_monitor *rule_monitor(struct shale_server *server, const char *value) {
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
	for (struct shale_monitor *m = server->mon_head; m != NULL; m = m->next) {
		if (strcmp(value, m->name) == 0) {
			return m;
		}
	}
	return NULL;
}

static void apply_requested_fullscreen(struct shale_toplevel *toplevel) {
	struct wlr_xdg_toplevel *xdg = toplevel->xdg_toplevel;
	if (xdg == NULL || toplevel->node == NULL) {
		return;
	}
	shale_toplevel_request_fullscreen(toplevel, xdg->requested.fullscreen,
					  xdg->requested.fullscreen_output);
}

void shale_toplevel_request_attention(struct shale_toplevel *top, const char *reason) {
	if (!top || !top->node) {
		return;
	}
	struct wlr_surface *focused =
	    top->server->seat ? top->server->seat->keyboard_state.focused_surface : NULL;
	struct shale_desktop *owner = shale_toplevel_desktop(top);
	bool visible = shale_desktop_shown(owner);
	bool acknowledged = visible && focused &&
			    wlr_surface_get_root_surface(focused) == shale_toplevel_surface(top) &&
			    top->scene_tree && top->scene_tree->node.enabled &&
			    !top->server->session_locked;
	bool urgent = !acknowledged;
	shale_log_debug("attention: node=0x%x app=%s reason=%s urgent=%s", top->node->id,
			shale_toplevel_app_id(top) ? shale_toplevel_app_id(top) : "", reason,
			urgent ? "true" : "false");
	shale_tree_set_flag(top, NODE_FLAG_URGENT, urgent);
}

bool shale_toplevel_activate_visible(struct shale_toplevel *top) {
	struct shale_server *s = top->server;
	bool shown_scratch = top->scratchpad_entry != NULL && top->scene_tree->node.enabled &&
			     !shale_toplevel_hiding(top);
	if (s->session_locked || (top->node == NULL && !shown_scratch) ||
	    !shale_toplevel_surface(top)->mapped || !shale_toplevel_has_screen(top)) {
		return false;
	}
	if (!shale_toplevel_show_for_focus(top)) {
		return true;
	}
	struct shale_desktop *d = shale_toplevel_desktop(top);
	/* Re-activating the window that already holds keyboard focus is a
	 * no-op. Qt's X11 modal dialogs re-send _NET_ACTIVE_WINDOW whenever
	 * focus events arrive; acting on each repeat livelocks the compositor.
	 */
	struct wlr_surface *kb = s->seat->keyboard_state.focused_surface;
	if (s->focused_toplevel == top && kb &&
	    wlr_surface_get_root_surface(kb) == shale_toplevel_surface(top) && top->scene_tree &&
	    top->scene_tree->node.enabled && (!d || !d->monitor || shale_desktop_shown(d))) {
		return true;
	}
	/* Not shale_desktop_focus(): it gives the keyboard to the last window of the desktop first.
	 * For a floating X11 modal that is its parent, which makes Qt request the modal again,
	 * forever. */
	shale_desktop_show(s, d);
	if (top->scene_tree) {
		shale_toplevel_set_enabled(top, true);
	}
	shale_focus_toplevel(top, shale_toplevel_surface(top));
	shale_tree_set_flag(top, NODE_FLAG_URGENT, false);
	return true;
}

/* The rule of the window decides, else what the server allows. A rule takes no focus from a drag or
 * from what holds all input. */
enum shale_activation shale_toplevel_find_activation(struct shale_toplevel *toplevel,
						     bool allowed) {
	struct shale_server *server = toplevel->server;
	char value[16];
	if (shale_rule_match_option(server, toplevel, "activation", value, sizeof(value))) {
		if (strcmp(value, "off") == 0) {
			return SHALE_ACTIVATION_OFF;
		}
		if (strcmp(value, "urgent") == 0) {
			return SHALE_ACTIVATION_URGENT;
		}
		allowed =
		    allowed || (strcmp(value, "focus") == 0 && !shale_input_is_modal(server) &&
				server->cursor_mode == SHALE_CURSOR_PASSTHROUGH);
	}
	return allowed ? SHALE_ACTIVATION_FOCUS : SHALE_ACTIVATION_URGENT;
}

void shale_toplevel_apply_activation(struct shale_toplevel *toplevel,
				     enum shale_activation activation, const char *reason) {
	if (activation == SHALE_ACTIVATION_OFF ||
	    (activation == SHALE_ACTIVATION_FOCUS && shale_toplevel_activate_visible(toplevel))) {
		return;
	}
	shale_toplevel_request_attention(toplevel, reason);
}

static void apply_rule_layer_and_flags(struct shale_toplevel *toplevel) {
	char layer[32];
	if (shale_rule_match_option(toplevel->server, toplevel, "layer", layer, sizeof(layer))) {
		if (strcmp(layer, "below") == 0) {
			shale_tree_set_layer(toplevel, LAYER_BELOW);
		} else if (strcmp(layer, "above") == 0) {
			shale_tree_set_layer(toplevel, LAYER_ABOVE);
		} else if (strcmp(layer, "normal") == 0) {
			shale_tree_set_layer(toplevel, LAYER_NORMAL);
		}
	}
	apply_rule_flag(toplevel, "sticky", NODE_FLAG_STICKY);
	apply_rule_flag(toplevel, "locked", NODE_FLAG_LOCKED);
	apply_rule_flag(toplevel, "marked", NODE_FLAG_MARKED);
	apply_rule_flag(toplevel, "urgent", NODE_FLAG_URGENT);
	apply_rule_flag(toplevel, "hidden", NODE_FLAG_HIDDEN);
}

static struct shale_monitor *map_monitor(struct shale_toplevel *toplevel) {
	char monitor[128];
	if (shale_rule_match_option(toplevel->server, toplevel, "monitor", monitor,
				    sizeof(monitor))) {
		struct shale_monitor *m = rule_monitor(toplevel->server, monitor);
		if (m != NULL) {
			return m;
		}
	}
	return shale_focused_monitor(toplevel->server);
}

/* The desktop where the window opens. NULL on a blank screen. */
static struct shale_desktop *map_desktop(struct shale_toplevel *toplevel) {
	const struct shale_monitor *m = map_monitor(toplevel);
	struct shale_desktop *dest = m != NULL ? m->desk : NULL;
	char desktop[128];
	if (shale_rule_match_option(toplevel->server, toplevel, "desktop", desktop,
				    sizeof(desktop))) {
		struct shale_desktop *rule_dest = rule_desktop(toplevel->server, desktop);
		if (rule_dest != NULL) {
			dest = rule_dest;
		}
	}
	shale_placement_open(toplevel->server, dest);
	return dest;
}

/* A window that shows late that it is a dialog drew at the size of a tile: it chooses its own, and
 * the box follows. Not if a rule has the size. */
static void ask_dialog_size(struct shale_toplevel *toplevel) {
	struct shale_length size[2];
	if (!shale_rule_get_size(toplevel, size)) {
		wlr_xdg_toplevel_set_size(toplevel->xdg_toplevel, 0, 0);
	}
}

/* A window that maps again starts from nothing. */
static void toplevel_reset_state(struct shale_toplevel *toplevel) {
	toplevel->state = NODE_TILED;
	toplevel->layer = LAYER_NORMAL;
	toplevel->flags = 0;
	toplevel->hidden_with = 0;
}

/* The first configure has the size of the place that the window will get, so its first frame fits.
 * A dialog, and a window that shale places by its own size, chooses. */
static void toplevel_configure_first(struct shale_toplevel *toplevel) {
	struct shale_server *server = toplevel->server;
	struct wlr_xdg_toplevel *xdg = toplevel->xdg_toplevel;
	struct shale_desktop *d = map_desktop(toplevel);
	struct wlr_box box = {0};
	bool border = true;
	rule_bool(server, toplevel, "border", &border);
	toplevel_reset_state(toplevel);
	if (d != NULL && shale_rule_match_state(server, toplevel, "scratch")) {
		box = box_inset(shale_scratchpad_box(toplevel),
				shale_toplevel_border_width(toplevel));
	} else if (d == NULL || toplevel_is_transient(toplevel) ||
		   shale_toplevel_has_fixed_size(toplevel)) {
		/* box stays empty */
	} else if (xdg->requested.fullscreen ||
		   shale_rule_match_state(server, toplevel, "fullscreen")) {
		box = shale_desktop_full_rect(d);
		wlr_xdg_toplevel_set_fullscreen(xdg, true);
	} else if (!shale_rule_match_state(server, toplevel, "floating")) {
		if (!border) {
			toplevel->flags = NODE_FLAG_BORDERLESS;
		}
		box = shale_tree_next_box(server, toplevel, d);
		toplevel->last_tiled_edges_sent =
		    WLR_EDGE_TOP | WLR_EDGE_BOTTOM | WLR_EDGE_LEFT | WLR_EDGE_RIGHT;
		wlr_xdg_toplevel_set_tiled(xdg, (uint32_t)toplevel->last_tiled_edges_sent);
	} else if (!xdg->requested.maximized) {
		box = default_floating_box(server, toplevel, d);
		if (border) {
			box = box_inset(box, shale_desktop_border_width(server, d));
		}
	}
	wlr_xdg_toplevel_set_size(xdg, box.width, box.height);
}

void shale_toplevel_map(struct shale_toplevel *toplevel) {
	toplevel_reset_state(toplevel);
	shale_private_update(toplevel->server);
	if (shale_rule_match_state(toplevel->server, toplevel, "scratch")) {
		shale_scratchpad_add(toplevel->server, toplevel);
		apply_rule_layer_and_flags(toplevel);
		return;
	}

	struct shale_desktop *mapped_from = shale_focused_desktop(toplevel->server);
	struct shale_desktop *dest = map_desktop(toplevel);
	if (dest == NULL) {
		struct shale_monitor *blank = map_monitor(toplevel);
		dest = shale_placement_open_blank(toplevel->server, blank);
		if (blank == shale_focused_monitor(toplevel->server)) {
			mapped_from = dest;
		}
	}
	bool floating = shale_rule_match_state(toplevel->server, toplevel, "floating");
	bool transient = toplevel_is_transient(toplevel) || shale_toplevel_has_fixed_size(toplevel);
	bool allow_focus = true;
	bool follow = false;
	bool animate = true;
	rule_bool(toplevel->server, toplevel, "follow", &follow);
	if (dest != mapped_from) {
		allow_focus = false;
	}
	if (transient) {
		bool had_tile = toplevel->last_tiled_edges_sent != WLR_EDGE_NONE;
		struct wlr_box box = transient_floating_box(toplevel, dest);
		if (shale_tree_add_floating_toplevel_on_desktop(toplevel->server, toplevel, dest,
								box, false)) {
			animate = false;
			if (had_tile && toplevel->xdg_toplevel != NULL) {
				ask_dialog_size(toplevel);
			}
		} else {
			shale_tree_insert_toplevel_on_desktop(toplevel->server, toplevel, dest);
		}
	} else {
		toplevel->opened.box = transient_floating_box(toplevel, dest);
		shale_tree_insert_toplevel_on_desktop(toplevel->server, toplevel, dest);
		toplevel->opened.tile = toplevel->node->rectangle;
		toplevel->opened.msec = shale_now_msec();
	}
	shale_toplevel_set_enabled(toplevel, shale_node_drawn(dest, toplevel->node));
	if (floating && !transient) {
		shale_tree_float_toplevel(toplevel->server, toplevel);
		apply_rule_center(toplevel, dest);
	} else if (shale_rule_match_state(toplevel->server, toplevel, "fullscreen")) {
		shale_tree_set_fullscreen(toplevel->server, toplevel, true);
	}
	struct wlr_xwayland_surface *x = toplevel->xwayland_surface;
	toplevel->maximized = false;
	if (x != NULL
		? x->maximized_horz || x->maximized_vert
		: toplevel->xdg_toplevel != NULL && toplevel->xdg_toplevel->requested.maximized) {
		shale_toplevel_request_maximized(toplevel, !floating); /* the rule decides */
	}
	if (toplevel->xdg_toplevel != NULL && toplevel->xdg_toplevel->requested.fullscreen) {
		apply_requested_fullscreen(toplevel);
	}
	apply_rule_layer_and_flags(toplevel);
	if (shale_scratchpad_hide_dialog(toplevel)) {
		toplevel->activation_urgent = true;
	}
	shale_toplevel_apply_rule_effects(toplevel);
	shale_foreign_toplevel_create(toplevel);
	if (animate) {
		toplevel_start_open_animation(toplevel);
	}
	shale_effects_apply_toplevel(toplevel);
	struct shale_desktop *owner = shale_node_owning_desktop(toplevel->server, toplevel->node);
	if (!allow_focus && follow && owner != NULL) {
		shale_desktop_focus(toplevel->server, owner);
		allow_focus = true;
	}
	/* Under a fullscreen window, or hidden, nobody sees it: it waits there, also
	 * when a launcher gave it an activation token. */
	bool unseen = toplevel->node != NULL &&
		      ((toplevel->flags & NODE_FLAG_HIDDEN) ||
		       shale_toplevel_covered_by(toplevel->server, toplevel) != NULL);
	if (allow_focus && !unseen &&
	    (owner == NULL || owner->monitor == NULL || shale_desktop_shown(owner)) &&
	    !shale_layer_defer_activation(toplevel)) {
		shale_focus_toplevel(toplevel, shale_toplevel_surface(toplevel));
	}
	if (toplevel->activation_pending || toplevel->activation_urgent) {
		enum shale_activation activation =
		    shale_toplevel_find_activation(toplevel, toplevel->activation_pending);
		if (unseen && activation == SHALE_ACTIVATION_FOCUS) {
			activation = SHALE_ACTIVATION_URGENT;
		}
		toplevel->activation_pending = toplevel->activation_urgent = false;
		shale_toplevel_apply_activation(toplevel, activation, "xdg-initial-activation");
	}
	shale_overview_request_rebuild(toplevel->server);
}

static void toplevel_map(struct wl_listener *listener, void *data) {
	struct shale_toplevel *toplevel = wl_container_of(listener, toplevel, map);
	(void)data;
	shale_toplevel_map(toplevel);
}

static void toplevel_reset_animation_state(struct shale_toplevel *toplevel) {
	cancel_close_timeout(toplevel);
	toplevel->close_pending = false;
	toplevel->close_snapshot_started = false;
	toplevel->anim.active = false;
	toplevel->anim.tracks = 0;
	toplevel->anim.on_complete = NULL;
}

static void toplevel_unmanage(struct shale_toplevel *toplevel) {
	foreign_toplevel_destroy(toplevel);
	toplevel_reset_animation_state(toplevel);
	if (toplevel == toplevel->server->grabbed_toplevel) {
		shale_reset_cursor_mode(toplevel->server);
	}
	shale_layer_forget_toplevel(toplevel->server, toplevel);
	/* A new window can get this address, and must still count as a focus change. */
	if (toplevel->server->pointer_follow_toplevel == toplevel) {
		toplevel->server->pointer_follow_toplevel = NULL;
	}
	if (toplevel->node != NULL && toplevel->server->move_chord.node_id == toplevel->node->id) {
		shale_move_chord_cancel(toplevel->server);
	}
	/* Tiled removal refocuses through the tree; floating, fullscreen and
	 * scratchpad windows have no sibling to inherit focus. */
	if (toplevel->scratchpad_entry != NULL || toplevel->floating_entry != NULL) {
		shale_focus_fallback(toplevel->server, toplevel);
	}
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
	shale_overview_request_rebuild(toplevel->server);
	shale_pointer_rebase(toplevel->server);
}

void shale_toplevel_scene_destroy(struct shale_toplevel *toplevel) {
	if (toplevel->scene_tree == NULL) {
		return;
	}
	wlr_scene_node_destroy(&toplevel->scene_tree->node);
	toplevel->scene_tree = NULL;
	toplevel->content_tree = NULL;
	toplevel->blur = NULL;
	for (int i = 0; i < 4; i++) {
		toplevel->border[i] = NULL;
		toplevel->border_corner[i] = NULL;
	}
	toplevel->dim_overlay = NULL;
	toplevel->shadow = NULL;
}

void shale_toplevel_capture_destroy(struct shale_toplevel *toplevel) {
	if (toplevel->image_capture_scene == NULL) {
		return;
	}
	wlr_scene_node_destroy(&toplevel->image_capture_scene->tree.node);
	toplevel->image_capture_scene = NULL;
	toplevel->image_capture_tree = NULL;
	toplevel->image_capture_source = NULL;
}

void shale_toplevel_unmap(struct shale_toplevel *toplevel) {
	/* The picture needs the scene, the place and the layer that the window still has. */
	if (!toplevel->close_snapshot_started) {
		toplevel->close_snapshot_started = toplevel_start_close_snapshot(toplevel);
	}
	toplevel_unmanage(toplevel);
}

static void xdg_toplevel_unmap(struct wl_listener *listener, void *data) {
	(void)data;
	struct shale_toplevel *toplevel = wl_container_of(listener, toplevel, unmap);
	shale_toplevel_unmap(toplevel);
}

/* The size that the client gave its window, else the size of its surface. */
static bool toplevel_content_size(struct shale_toplevel *toplevel, struct shale_isize *size) {
	if (toplevel_geometry_size(toplevel, size)) {
		return true;
	}
	struct wlr_surface *surface = shale_toplevel_surface(toplevel);
	if (surface == NULL || surface->current.width <= 0 || surface->current.height <= 0) {
		return false;
	}
	*size = (struct shale_isize){surface->current.width, surface->current.height};
	return true;
}

static void resync_floating_box_to_surface_size(struct shale_toplevel *toplevel) {
	struct shale_node *n = toplevel->node;
	struct wlr_xdg_toplevel *xdg = toplevel->xdg_toplevel;
	/* An answer to an old size is no wish of the client: the next one is on its way. */
	if (xdg->scheduled.width != xdg->current.width ||
	    xdg->scheduled.height != xdg->current.height) {
		return;
	}
	struct shale_isize current;
	if (!toplevel_content_size(toplevel, &current)) {
		return;
	}
	bool changed = current.width != toplevel->last_synced_content_w ||
		       current.height != toplevel->last_synced_content_h;
	toplevel->last_synced_content_w = current.width;
	toplevel->last_synced_content_h = current.height;
	if (!changed) {
		return;
	}
	int bw = shale_toplevel_border_width(toplevel);
	int want_w = current.width + bw * 2;
	int want_h = current.height + bw * 2;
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
	/* A window that grows itself gets the limit of its map: the buttons of a dialog are often
	 * at its edges. A window that the user made larger stays so. */
	struct wlr_box bounds = shale_desktop_layout_rect(
	    toplevel->floating_entry != NULL ? toplevel->floating_entry->desktop : NULL);
	if (bounds.width > 0 && ((want_w > bounds.width && want_w > n->rectangle.width) ||
				 (want_h > bounds.height && want_h > n->rectangle.height))) {
		box = fit_box_to_bounds(box, bounds);
		if (wlr_box_equal(&box, &n->rectangle)) {
			/* Ask once; a client that cannot be so small answers with the same size. */
			wlr_xdg_toplevel_set_size(xdg, box.width - bw * 2, box.height - bw * 2);
			return;
		}
	}
	shale_toplevel_apply_outer_box(toplevel, box);
	shale_border_update(toplevel, shale_toplevel_is_focused(toplevel->server, toplevel));
}

static void xdg_toplevel_commit(struct wl_listener *listener, void *data) {
	(void)data;
	struct shale_toplevel *toplevel = wl_container_of(listener, toplevel, commit);
	if (toplevel->node != NULL) {
		shale_overview_mark_dirty(toplevel->server, toplevel->node->id);
	}

	struct wlr_xdg_surface *xdg = toplevel->xdg_toplevel->base;
	if (toplevel->answer.serial != xdg->current.configure_serial) {
		toplevel->answer = (struct shale_answer){
		    .serial = xdg->current.configure_serial,
		    .size = {xdg->geometry.width, xdg->geometry.height},
		};
	}
	if (xdg->initial_commit) {
		wlr_xdg_toplevel_set_wm_capabilities(
		    toplevel->xdg_toplevel, WLR_XDG_TOPLEVEL_WM_CAPABILITIES_MAXIMIZE |
						WLR_XDG_TOPLEVEL_WM_CAPABILITIES_FULLSCREEN |
						WLR_XDG_TOPLEVEL_WM_CAPABILITIES_MINIMIZE);
		toplevel_configure_first(toplevel);
	} else if (toplevel->node != NULL && toplevel->state == NODE_FLOATING &&
		   !toplevel->maximized) {
		resync_floating_box_to_surface_size(toplevel); /* before content_committed */
	}
}

static void xdg_toplevel_set_title(struct wl_listener *listener, void *data) {
	(void)data;
	struct shale_toplevel *toplevel = wl_container_of(listener, toplevel, set_title);
	shale_private_update(toplevel->server);
	shale_events_mark_window(toplevel);
	shale_overview_handle_title(toplevel->server);
	shale_foreign_toplevel_update(toplevel);
}

static void xdg_toplevel_set_app_id(struct wl_listener *listener, void *data) {
	(void)data;
	struct shale_toplevel *toplevel = wl_container_of(listener, toplevel, set_app_id);
	shale_private_update(toplevel->server);
	shale_events_mark_window(toplevel);
	shale_overview_handle_title(toplevel->server);
	shale_foreign_toplevel_update(toplevel);
}

static void xdg_toplevel_set_parent(struct wl_listener *listener, void *data) {
	(void)data;
	struct shale_toplevel *top = wl_container_of(listener, top, set_parent);
	/* GTK gives a parent of another process some time after the first frame. A window that is
	 * still as it opened, with no press or key since then, is placed as at its map. */
	struct shale_server *server = top->server;
	if (top->xdg_toplevel->parent != NULL && top->node != NULL && top->state == NODE_TILED &&
	    !wlr_box_empty(&top->opened.box) &&
	    wlr_box_equal(&top->node->rectangle, &top->opened.tile) &&
	    (!server->has_user_action ||
	     (int32_t)(server->last_user_action_msec - top->opened.msec) <= 0)) {
		struct shale_desktop *d = shale_node_owning_desktop(server, top->node);
		struct wlr_box box =
		    fit_box_to_bounds(top->opened.box, shale_desktop_layout_rect(d));
		shale_tree_float_toplevel(server, top);
		shale_toplevel_apply_outer_box_immediate(top, box);
		ask_dialog_size(top);
		shale_border_update(top, shale_toplevel_is_focused(server, top));
	}
	shale_foreign_toplevel_update(top);
}

static void xdg_toplevel_destroy(struct wl_listener *listener, void *data) {
	(void)data;
	struct shale_toplevel *toplevel = wl_container_of(listener, toplevel, destroy);
	toplevel_unmanage(toplevel);
	/* The xdg_surface, and what a client made for it, can outlive the window. */
	toplevel->xdg_toplevel->base->data = NULL;
	wlr_xdg_toplevel_icon_v1_unref(toplevel->icon);
	toplevel->icon = NULL;

	wl_list_remove(&toplevel->capture_link);
	shale_toplevel_scene_destroy(toplevel);
	shale_toplevel_capture_destroy(toplevel);

	wl_list_remove(&toplevel->map.link);
	wl_list_remove(&toplevel->unmap.link);
	wl_list_remove(&toplevel->commit.link);
	wl_list_remove(&toplevel->destroy.link);
	wl_list_remove(&toplevel->set_title.link);
	wl_list_remove(&toplevel->set_app_id.link);
	wl_list_remove(&toplevel->set_parent.link);
	wl_list_remove(&toplevel->request_move.link);
	wl_list_remove(&toplevel->request_resize.link);
	wl_list_remove(&toplevel->request_maximize.link);
	wl_list_remove(&toplevel->request_minimize.link);
	wl_list_remove(&toplevel->request_fullscreen.link);

	shale_events_forget_window(toplevel);
	free(toplevel);
}

static void xdg_toplevel_request_move(struct wl_listener *listener, void *data) {
	struct shale_toplevel *toplevel = wl_container_of(listener, toplevel, request_move);
	struct wlr_xdg_toplevel_move_event *event = data;
	shale_client_interactive(SHALE_CURSOR_MOVE, toplevel, 0, event->seat, event->serial);
}

static void xdg_toplevel_request_resize(struct wl_listener *listener, void *data) {
	struct shale_toplevel *toplevel = wl_container_of(listener, toplevel, request_resize);
	struct wlr_xdg_toplevel_resize_event *event = data;
	shale_client_interactive(SHALE_CURSOR_RESIZE, toplevel, event->edges, event->seat,
				 event->serial);
}

static void xdg_toplevel_request_maximize(struct wl_listener *listener, void *data) {
	(void)data;
	struct shale_toplevel *top = wl_container_of(listener, top, request_maximize);
	shale_toplevel_request_maximized(top, top->xdg_toplevel->requested.maximized);
	if (top->xdg_toplevel->base->initialized) {
		wlr_xdg_surface_schedule_configure(top->xdg_toplevel->base);
	}
}
static void xdg_toplevel_request_minimize(struct wl_listener *listener, void *data) {
	(void)data;
	struct shale_toplevel *top = wl_container_of(listener, top, request_minimize);
	shale_toplevel_set_minimized(top, true);
}

static void xdg_toplevel_request_fullscreen(struct wl_listener *listener, void *data) {
	(void)data;
	struct shale_toplevel *toplevel = wl_container_of(listener, toplevel, request_fullscreen);
	apply_requested_fullscreen(toplevel);
	if (toplevel->xdg_toplevel->base->initialized) {
		wlr_xdg_surface_schedule_configure(toplevel->xdg_toplevel->base);
	}
}

struct wlr_scene *shale_capture_scene_create(void) {
	struct wlr_scene *scene = wlr_scene_create();
	if (scene != NULL) {
		scene->restack_xwayland_surfaces = false; /* a capture must not raise the window */
	}
	return scene;
}

bool shale_capture_answers(struct wlr_surface *surface, struct wlr_output *capture) {
	struct wlr_surface_output *shown;
	wl_list_for_each(shown, &surface->current_outputs, link) {
		if (shown->output != capture && !shown->WLR_PRIVATE.suspended) {
			return false; /* the next frame of that screen answers */
		}
	}
	return true;
}

struct waiting_ctx {
	struct shale_server *server;
	struct wlr_output *capture;
};

static void schedule_waiting_surface(struct wlr_scene_buffer *buffer, int sx, int sy, void *data) {
	(void)sx;
	(void)sy;
	struct waiting_ctx *ctx = data;
	struct wlr_scene_surface *scene_surface = wlr_scene_surface_try_from_buffer(buffer);
	if (scene_surface == NULL) {
		return;
	}
	struct wlr_surface *surface = scene_surface->surface;
	if ((!wl_list_empty(&surface->current.frame_callback_list) ||
	     shale_pacing_waits(ctx->server, surface)) &&
	    shale_capture_answers(surface, ctx->capture)) {
		wlr_output_schedule_frame(ctx->capture);
	}
}

/* wlroots schedules the answer to a frame callback at the commit, on the screen that shows the
 * surface then. When no screen shows it any more, the capture has to answer, also a FIFO client.
 * Each frame has to ask, as test/contract/random_session.py proves (check_recorded). */
void shale_capture_answer_waiting(struct shale_server *server) {
	if (server->demand == 0) {
		return;
	}
	struct shale_toplevel *toplevel;
	wl_list_for_each(toplevel, &server->capture_toplevels, capture_link) {
		if (toplevel->demand == 0 || toplevel->image_capture_scene == NULL) {
			continue;
		}
		struct wlr_scene_output *capture;
		wl_list_for_each(capture, &toplevel->image_capture_scene->outputs, link) {
			struct waiting_ctx ctx = {server, capture->output};
			wlr_scene_node_for_each_buffer(&toplevel->image_capture_scene->tree.node,
						       schedule_waiting_surface, &ctx);
		}
	}
}

bool shale_toplevel_capture_create(struct shale_toplevel *toplevel) {
	/* A persistent X11 menu XID can be temporarily dissociated from its
	 * wl_surface. Restore its capture scene on associate, not on unlock. */
	if (toplevel->server->session_locked || toplevel->is_private ||
	    !shale_toplevel_surface(toplevel)) {
		return true;
	}
	toplevel->image_capture_scene = shale_capture_scene_create();
	if (toplevel->image_capture_scene == NULL) {
		return false;
	}
	if (toplevel->xdg_toplevel) {
		toplevel->image_capture_tree = wlr_scene_xdg_surface_create(
		    &toplevel->image_capture_scene->tree, toplevel->xdg_toplevel->base);
	} else {
		toplevel->image_capture_tree = wlr_scene_subsurface_tree_create(
		    &toplevel->image_capture_scene->tree, shale_toplevel_surface(toplevel));
	}
	if (toplevel->image_capture_tree == NULL) {
		wlr_scene_node_destroy(&toplevel->image_capture_scene->tree.node);
		toplevel->image_capture_scene = NULL;
		return false;
	}
	return true;
}

void shale_toplevel_capture_set_locked(struct shale_server *server, bool locked) {
	struct shale_toplevel *toplevel;
	wl_list_for_each(toplevel, &server->capture_toplevels, capture_link) {
		if (locked) {
			shale_toplevel_capture_destroy(toplevel);
		} else if (toplevel->image_capture_scene == NULL) {
			if (!shale_toplevel_capture_create(toplevel)) {
				shale_log_error("failed to restore window capture scene");
			}
		}
	}
}

static void server_new_xdg_toplevel(struct wl_listener *listener, void *data) {
	struct shale_server *server = wl_container_of(listener, server, new_xdg_toplevel);
	struct wlr_xdg_toplevel *xdg_toplevel = data;

	struct shale_toplevel *toplevel = shale_xcalloc(1, sizeof(*toplevel));
	toplevel->id = ++server->next_window_id;
	toplevel->server = server;
	toplevel->xdg_toplevel = xdg_toplevel;
	toplevel->scene_tree =
	    wlr_scene_tree_create(shale_fx_layer(toplevel->server, SHALE_FX_TILED_NORMAL));
	if (toplevel->scene_tree == NULL || !shale_fx_blur_toplevel_create(toplevel)) {
		if (toplevel->scene_tree != NULL) {
			wlr_scene_node_destroy(&toplevel->scene_tree->node);
		}
		free(toplevel);
		return;
	}
	/* The restack brings it up to its place, and the windows above that stay. */
	wlr_scene_node_lower_to_bottom(&toplevel->scene_tree->node);
	/* Capture snapshots on unmap before scene helper teardown. */
	toplevel->unmap.notify = xdg_toplevel_unmap;
	wl_signal_add(&xdg_toplevel->base->surface->events.unmap, &toplevel->unmap);
	toplevel->content_tree =
	    wlr_scene_xdg_surface_create(toplevel->scene_tree, xdg_toplevel->base);
	if (toplevel->content_tree == NULL) {
		wl_list_remove(&toplevel->unmap.link);
		wlr_scene_node_destroy(&toplevel->scene_tree->node);
		free(toplevel);
		return;
	}
	if (!shale_toplevel_capture_create(toplevel)) {
		wl_list_remove(&toplevel->unmap.link);
		wlr_scene_node_destroy(&toplevel->scene_tree->node);
		free(toplevel);
		return;
	}
	wl_list_insert(&server->capture_toplevels, &toplevel->capture_link);
	toplevel->scene_tree->node.data = toplevel;
	toplevel->content_tree->node.data = toplevel;
	xdg_toplevel->base->data = toplevel->content_tree;

	toplevel->map.notify = toplevel_map;
	wl_signal_add(&xdg_toplevel->base->surface->events.map, &toplevel->map);
	toplevel->commit.notify = xdg_toplevel_commit;
	wl_signal_add(&xdg_toplevel->base->surface->events.commit, &toplevel->commit);

	toplevel->destroy.notify = xdg_toplevel_destroy;
	wl_signal_add(&xdg_toplevel->events.destroy, &toplevel->destroy);
	toplevel->set_title.notify = xdg_toplevel_set_title;
	wl_signal_add(&xdg_toplevel->events.set_title, &toplevel->set_title);
	toplevel->set_parent.notify = xdg_toplevel_set_parent;
	wl_signal_add(&xdg_toplevel->events.set_parent, &toplevel->set_parent);
	toplevel->set_app_id.notify = xdg_toplevel_set_app_id;
	wl_signal_add(&xdg_toplevel->events.set_app_id, &toplevel->set_app_id);

	toplevel->request_move.notify = xdg_toplevel_request_move;
	wl_signal_add(&xdg_toplevel->events.request_move, &toplevel->request_move);
	toplevel->request_resize.notify = xdg_toplevel_request_resize;
	wl_signal_add(&xdg_toplevel->events.request_resize, &toplevel->request_resize);
	toplevel->request_maximize.notify = xdg_toplevel_request_maximize;
	wl_signal_add(&xdg_toplevel->events.request_maximize, &toplevel->request_maximize);
	toplevel->request_minimize.notify = xdg_toplevel_request_minimize;
	wl_signal_add(&xdg_toplevel->events.request_minimize, &toplevel->request_minimize);
	wlr_xdg_surface_ping(xdg_toplevel->base);
	toplevel->request_fullscreen.notify = xdg_toplevel_request_fullscreen;
	wl_signal_add(&xdg_toplevel->events.request_fullscreen, &toplevel->request_fullscreen);
}

/* Where the content of the window starts, whatever its size in the tile. */
static void content_origin(const struct shale_toplevel *toplevel, int *x, int *y) {
	wlr_scene_node_coords(&toplevel->scene_tree->node, x, y);
	*x += toplevel->content_pad_x;
	*y += toplevel->content_pad_y;
}

static bool popup_constraint(struct shale_server *s, struct wlr_xdg_popup *popup,
			     struct wlr_box *box) {
	struct wlr_surface *root = popup->parent;
	struct wlr_xdg_surface *xdg = NULL;
	while (root && (xdg = wlr_xdg_surface_try_from_wlr_surface(root)) &&
	       xdg->role == WLR_XDG_SURFACE_ROLE_POPUP) {
		if (!xdg->popup) {
			return false;
		}
		root = xdg->popup->parent;
	}
	if (!root) {
		return false;
	}
	xdg = wlr_xdg_surface_try_from_wlr_surface(root);
	struct wlr_scene_tree *tree = xdg ? xdg->data : root->data;
	if (!tree) {
		return false;
	}
	int x, y;
	wlr_scene_node_coords(&tree->node, &x, &y);
	if (xdg) {
		content_origin(tree->node.data, &x, &y);
		x -= xdg->geometry.x;
		y -= xdg->geometry.y;
	}
	struct wlr_output *output = wlr_output_layout_output_at(
	    s->output_layout, x + root->current.width / 2.0, y + root->current.height / 2.0);
	if (!output) {
		struct shale_monitor *m = shale_focused_monitor(s);
		if (m && m->output) {
			output = m->output->wlr_output;
		}
	}
	if (!output) {
		return false;
	}
	wlr_output_layout_get_box(s->output_layout, output, box);
	box->x -= x;
	box->y -= y;
	return true;
}
void shale_popup_unconstrain(struct shale_server *s, struct wlr_xdg_popup *popup) {
	if (!popup->base->initialized) {
		return;
	}
	struct wlr_box box;
	if (!popup_constraint(s, popup, &box)) {
		return;
	}
	wlr_xdg_popup_unconstrain_from_box(popup, &box);
	struct shale_popup *entry;
	wl_list_for_each(entry, &s->popups, link) {
		if (entry->xdg_popup == popup) {
			entry->last_constraint = box;
			entry->have_constraint = true;
			break;
		}
	}
}
static bool popup_sync_tree(struct shale_popup *popup) {
	if (popup->tree == NULL) {
		return false;
	}
	struct wlr_scene_node was = popup->tree->node;
	int x = 0, y = 0;
	bool visible =
	    popup->relative != NULL && wlr_scene_node_coords(&popup->relative->node, &x, &y);
	wlr_scene_node_set_enabled(&popup->tree->node, visible);
	if (visible) {
		struct shale_toplevel *toplevel = popup->tree->node.data;
		if (toplevel != NULL) {
			content_origin(toplevel, &x, &y);
		}
		wlr_scene_node_set_position(&popup->tree->node, x, y);
	}
	const struct wlr_scene_node *now = &popup->tree->node;
	return now->enabled != was.enabled || now->x != was.x || now->y != was.y;
}
bool shale_toplevel_sync(struct shale_toplevel *top) {
	bool changed = shale_toplevel_update_window_state(top);
	return shale_foreign_toplevel_update(top) || changed;
}
bool shale_popups_sync(struct shale_server *s) {
	bool changed = false;
	struct shale_popup *popup;
	wl_list_for_each(popup, &s->popups, link) {
		changed |= popup_sync_tree(popup);
		struct wlr_box box;
		struct shale_toplevel *toplevel = popup->tree != NULL ? popup->tree->node.data : NULL;
		if (toplevel != NULL && is_swiped(toplevel)) {
			continue; /* its client does not place it again for each step */
		}
		if (popup->xdg_popup->base->initialized &&
		    popup_constraint(s, popup->xdg_popup, &box) &&
		    (!popup->have_constraint ||
		     memcmp(&box, &popup->last_constraint, sizeof(box)) != 0)) {
			shale_popup_unconstrain(s, popup->xdg_popup);
			changed = true;
		}
	}
	return changed;
}
static void popup_repositioned(struct wl_listener *listener, void *data) {
	(void)data;
	struct shale_popup *popup = wl_container_of(listener, popup, reposition);
	shale_popup_unconstrain(popup->server, popup->xdg_popup);
}

static void xdg_popup_commit(struct wl_listener *listener, void *data) {
	(void)data;
	struct shale_popup *popup = wl_container_of(listener, popup, commit);

	popup_sync_tree(popup);
	if (popup->xdg_popup->base->initial_commit) {
		shale_popup_unconstrain(popup->server, popup->xdg_popup);
		wlr_xdg_surface_schedule_configure(popup->xdg_popup->base);
	}
}

static void popup_relative_destroy(struct wl_listener *listener, void *data) {
	(void)data;
	struct shale_popup *popup = wl_container_of(listener, popup, relative_destroy);
	wl_list_remove(&popup->relative_destroy.link);
	wl_list_init(&popup->relative_destroy.link);
	popup->relative = NULL;
	if (popup->tree == NULL) {
		popup->xdg_popup->base->data =
		    NULL; /* a nested popup goes with the parent's tree */
	}
	popup_sync_tree(popup);
}

static void xdg_popup_destroy(struct wl_listener *listener, void *data) {
	(void)data;
	struct shale_popup *popup = wl_container_of(listener, popup, destroy);

	wl_list_remove(&popup->commit.link);
	wl_list_remove(&popup->destroy.link);
	wl_list_remove(&popup->reposition.link);
	wl_list_remove(&popup->relative_destroy.link);
	wl_list_remove(&popup->link);
	/* The xdg_surface outlives the popup, and can get a new one. */
	struct wlr_scene_tree *tree =
	    popup->tree != NULL ? popup->tree : popup->xdg_popup->base->data;
	if (tree != NULL) {
		wlr_scene_node_destroy(&tree->node);
	}
	popup->xdg_popup->base->data = NULL;

	free(popup);
}

static void server_new_xdg_popup(struct wl_listener *listener, void *data) {
	struct shale_server *server = wl_container_of(listener, server, new_xdg_popup);
	struct wlr_xdg_popup *xdg_popup = data;

	struct shale_popup *popup = shale_xcalloc(1, sizeof(*popup));
	popup->xdg_popup = xdg_popup;
	popup->server = server;
	wl_list_insert(&server->popups, &popup->link);
	popup->reposition.notify = popup_repositioned;
	wl_signal_add(&xdg_popup->events.reposition, &popup->reposition);
	wl_list_init(&popup->relative_destroy.link);

	/* A layer-shell popup has no parent until get_popup assigns one. */
	struct wlr_xdg_surface *parent =
	    xdg_popup->parent != NULL ? wlr_xdg_surface_try_from_wlr_surface(xdg_popup->parent)
				      : NULL;
	struct wlr_scene_tree *parent_tree = NULL;
	if (parent != NULL) {
		parent_tree = parent->data;
	}
	if (parent_tree != NULL) {
		popup->relative = parent_tree;
		popup->relative_destroy.notify = popup_relative_destroy;
		wl_signal_add(&parent_tree->node.events.destroy, &popup->relative_destroy);
	}
	/* Nested popups already sit inside their parent's popup tree. A tree
	 * tagged with a toplevel keeps pointer lookup resolving to it. */
	if (parent_tree != NULL && parent->role == WLR_XDG_SURFACE_ROLE_TOPLEVEL) {
		popup->tree = wlr_scene_tree_create(shale_fx_layer(server, SHALE_FX_POPUP));
		if (popup->tree != NULL) {
			popup->tree->node.data = parent_tree->node.data;
			parent_tree = popup->tree;
			popup_sync_tree(popup);
		}
	}
	if (parent_tree == NULL && xdg_popup->parent != NULL) {
		struct wlr_layer_surface_v1 *layer_surface =
		    wlr_layer_surface_v1_try_from_wlr_surface(xdg_popup->parent);
		if (layer_surface != NULL) {
			parent_tree = layer_surface->surface->data;
		}
	}
	if (parent_tree != NULL && xdg_popup->base->data == NULL) {
		xdg_popup->base->data = wlr_scene_xdg_surface_create(parent_tree, xdg_popup->base);
	}

	popup->commit.notify = xdg_popup_commit;
	wl_signal_add(&xdg_popup->base->surface->events.commit, &popup->commit);

	popup->destroy.notify = xdg_popup_destroy;
	wl_signal_add(&xdg_popup->events.destroy, &popup->destroy);
}

struct shale_decoration {
	struct wlr_xdg_toplevel_decoration_v1 *deco;
	struct wl_listener request_mode;
	struct wl_listener destroy;
};

static void decoration_request_mode(struct wl_listener *listener, void *data) {
	(void)data;
	struct shale_decoration *decoration = wl_container_of(listener, decoration, request_mode);
	if (decoration->deco->toplevel->base->initialized) {
		wlr_xdg_toplevel_decoration_v1_set_mode(
		    decoration->deco, WLR_XDG_TOPLEVEL_DECORATION_V1_MODE_SERVER_SIDE);
	}
}

static void decoration_destroy(struct wl_listener *listener, void *data) {
	(void)data;
	struct shale_decoration *decoration = wl_container_of(listener, decoration, destroy);
	wl_list_remove(&decoration->request_mode.link);
	wl_list_remove(&decoration->destroy.link);
	free(decoration);
}

static void server_new_toplevel_decoration(struct wl_listener *listener, void *data) {
	(void)listener;
	struct wlr_xdg_toplevel_decoration_v1 *deco = data;
	/* The first configure sends it, also when the client asks for no mode. */
	deco->scheduled_mode = WLR_XDG_TOPLEVEL_DECORATION_V1_MODE_SERVER_SIDE;

	struct shale_decoration *decoration = shale_xcalloc(1, sizeof(*decoration));
	decoration->deco = deco;

	decoration->request_mode.notify = decoration_request_mode;
	wl_signal_add(&deco->events.request_mode, &decoration->request_mode);
	decoration->destroy.notify = decoration_destroy;
	wl_signal_add(&deco->events.destroy, &decoration->destroy);
}

struct activation_evidence {
	struct wl_listener destroy;
	bool allowed;
};
static void activation_token_destroyed(struct wl_listener *listener, void *data) {
	(void)data;
	struct activation_evidence *evidence = wl_container_of(listener, evidence, destroy);
	wl_list_remove(&evidence->destroy.link);
	free(evidence);
}
static void activation_new_token(struct wl_listener *listener, void *data) {
	struct shale_server *s = wl_container_of(listener, s, xdg_activation_new_token);
	struct wlr_xdg_activation_token_v1 *token = data;
	struct activation_evidence *evidence = shale_xcalloc(1, sizeof(*evidence));
	bool recent =
	    s->has_user_action && (uint32_t)(shale_now_msec() - s->last_user_action_msec) <= 5000;
	if (!shale_input_is_modal(s) && recent && token->seat == s->seat &&
	    s->cursor_mode == SHALE_CURSOR_PASSTHROUGH) {
		struct wlr_seat_client *keyboard = s->seat->keyboard_state.focused_client;
		struct wlr_seat_client *pointer = s->seat->pointer_state.focused_client;
		evidence->allowed =
		    (keyboard && wlr_seat_client_validate_event_serial(keyboard, token->serial)) ||
		    (pointer && wlr_seat_client_validate_event_serial(pointer, token->serial));
	}
	token->data = evidence;
	evidence->destroy.notify = activation_token_destroyed;
	wl_signal_add(&token->events.destroy, &evidence->destroy);
}
static void xdg_activation_request_activate(struct wl_listener *listener, void *data) {
	struct shale_server *s = wl_container_of(listener, s, xdg_activation_request_activate);
	struct wlr_xdg_activation_v1_request_activate_event *event = data;
	struct wlr_xdg_toplevel *xdg = wlr_xdg_toplevel_try_from_wlr_surface(event->surface);
	if (!xdg || !xdg->base->data) {
		return;
	}
	struct wlr_scene_tree *tree = xdg->base->data;
	struct shale_toplevel *top = tree->node.data;
	if (!top) {
		return;
	}
	/* Tokens created through the compositor-side API have no client
	 * evidence. Client tokens always pass through activation_new_token
	 * above. */
	struct activation_evidence *evidence = event->token->data;
	bool allowed = !shale_input_is_modal(s) && s->cursor_mode == SHALE_CURSOR_PASSTHROUGH &&
		       (!evidence || evidence->allowed);
	if (!event->surface->mapped || !top->node) {
		top->activation_pending = allowed;
		top->activation_urgent = !allowed;
	} else {
		shale_toplevel_apply_activation(top, shale_toplevel_find_activation(top, allowed),
						"xdg-activation");
	}
}

void shale_surface_init(struct shale_server *server) {
	wl_list_init(&server->popups);
	/* Advertise the legacy server-decoration protocol for GTK clients that
	 * use it instead of xdg-decoration. */
	server->server_decoration_manager =
	    wlr_server_decoration_manager_create(server->wl_display);
	if (server->server_decoration_manager != NULL) {
		/* Only the default: GTK 3 asks again after each answer that is not its wish. */
		wlr_server_decoration_manager_set_default_mode(
		    server->server_decoration_manager, WLR_SERVER_DECORATION_MANAGER_MODE_SERVER);
	}

	server->xdg_shell = wlr_xdg_shell_create(server->wl_display, 6);
	server->new_xdg_toplevel.notify = server_new_xdg_toplevel;
	wl_signal_add(&server->xdg_shell->events.new_toplevel, &server->new_xdg_toplevel);
	server->new_xdg_popup.notify = server_new_xdg_popup;
	wl_signal_add(&server->xdg_shell->events.new_popup, &server->new_xdg_popup);

	server->xdg_decoration_manager = wlr_xdg_decoration_manager_v1_create(server->wl_display);
	server->new_toplevel_decoration.notify = server_new_toplevel_decoration;
	wl_signal_add(&server->xdg_decoration_manager->events.new_toplevel_decoration,
		      &server->new_toplevel_decoration);

	server->xdg_activation = wlr_xdg_activation_v1_create(server->wl_display);
	server->xdg_activation->token_timeout_msec = 5000;
	server->xdg_activation_new_token.notify = activation_new_token;
	wl_signal_add(&server->xdg_activation->events.new_token, &server->xdg_activation_new_token);
	server->xdg_activation_request_activate.notify = xdg_activation_request_activate;
	wl_signal_add(&server->xdg_activation->events.request_activate,
		      &server->xdg_activation_request_activate);
}

void shale_surface_finish(struct shale_server *server) {
	wl_list_remove(&server->new_xdg_toplevel.link);
	wl_list_remove(&server->new_xdg_popup.link);
	wl_list_remove(&server->new_toplevel_decoration.link);
	wl_list_remove(&server->xdg_activation_request_activate.link);
	wl_list_remove(&server->xdg_activation_new_token.link);
}
