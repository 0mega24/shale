// SPDX-License-Identifier: BSD-2-Clause
/* The parts that shale adds to the scene of wlroots. shapes.c has where they lie on an output. */
#include <math.h>
#include <stdlib.h>
#include <string.h>

#include "base/geometry.h"
#include "render/fx/fx.h"
#include "shale.h"

struct wl_list fx_buffers = {&fx_buffers, &fx_buffers};

/* Of a tree. */
struct fx_frame {
	struct wlr_addon addon;
	struct fx_rect *rect; /* NULL: it is gone, or there was none */
	bool limited;
	struct wlr_box limits;
};

/* --- rectangles */
static void drop_mask(struct fx_rect *fx) {
	if (fx->mask != NULL) {
		wlr_addon_finish(&fx->mask_addon);
		fx->mask = NULL;
	}
}

static void rect_destroyed(struct wlr_addon *addon) {
	struct fx_rect *fx = wl_container_of(addon, fx, addon);
	drop_mask(fx);
	if (fx->frame != NULL) {
		fx->frame->rect = NULL;
	}
	fx_kept_forget(fx);
	fx_rect_unregister(fx);
	wlr_addon_finish(addon);
	free(fx);
}

static const struct wlr_addon_interface rect_impl = {
    .name = "shale-fx-rect",
    .destroy = rect_destroyed,
};

struct fx_rect *fx_rect_get(const struct wlr_scene_rect *rect) {
	struct wlr_addon_set *addons = (struct wlr_addon_set *)&rect->node.addons;
	struct wlr_addon *addon = wlr_addon_find(addons, NULL, &rect_impl);
	struct fx_rect *fx = NULL;
	return addon != NULL ? wl_container_of(addon, fx, addon) : NULL;
}

static struct fx_rect *rect_take(struct wlr_scene_rect *rect) {
	struct fx_rect *fx = fx_rect_get(rect);
	if (fx == NULL) {
		fx = shale_xcalloc(1, sizeof(*fx));
		fx->rect = rect;
		fx->strength = fx->alpha = 1.0f;
		memcpy(fx->color, rect->color, sizeof(fx->color));
		wlr_addon_init(&fx->addon, &rect->node.addons, NULL, &rect_impl);
		fx_rect_register(fx);
	}
	return fx;
}

static struct wlr_scene_rect *create(struct wlr_scene_tree *parent, struct wlr_box size,
				     enum fx_kind kind, const float color[static 4]) {
	struct wlr_scene_rect *rect =
	    wlr_scene_rect_create(parent, size.width, size.height, (float[4]){0, 0, 0, 0});
	if (rect == NULL) {
		return NULL;
	}
	struct fx_rect *fx = rect_take(rect);
	fx->kind = kind;
	fx->ignores_input = true;
	memcpy(fx->color, color, sizeof(fx->color));
	fx_rect_hand_over(fx);
	return rect;
}

float fx_rect_alpha(const struct wlr_scene_rect *rect) {
	const struct fx_rect *fx = fx_rect_get(rect);
	if (fx == NULL) {
		return rect->color[3];
	}
	return fx->kind == FX_BLUR ? fx->alpha : fx->kind == FX_BACKGROUND ? 0.0f : fx->color[3];
}

void fx_rect_set_color(struct wlr_scene_rect *rect, const float color[static 4]) {
	struct fx_rect *fx = fx_rect_get(rect);
	if (fx == NULL) {
		wlr_scene_rect_set_color(rect, color);
	} else if (!fx_same_color(fx->color, color) || fx->paint.count > 1) {
		memcpy(fx->color, color, sizeof(fx->color));
		fx->paint.count = 0;
		fx_rect_hand_over(fx);
	}
}

static bool same_colors(const struct fx_paint *a, const struct fx_paint *b) {
	for (int i = 0; i < a->count; i++) {
		if (!fx_same_color(a->colors[i], b->colors[i])) {
			return false;
		}
	}
	return a->count == b->count;
}

bool fx_paint_same(const struct fx_paint *a, const struct fx_paint *b) {
	return same_colors(a, b) && (a->count < 2 || a->degrees == b->degrees);
}

/* shortcut: the soft edge of what lies under the border counts with this one alpha. A gradient
 * between a clear and a solid color needs that of each pixel. */
static void mean_color(const struct fx_paint *paint, float mean[static 4]) {
	for (int i = 0; i < 4; i++) {
		mean[i] = 0;
		for (int k = 0; k < paint->count; k++) {
			mean[i] += paint->colors[k][i] / (float)paint->count;
		}
	}
}

void fx_rect_set_paint(struct wlr_scene_rect *rect, const struct fx_paint *paint) {
	struct fx_rect *fx = rect_take(rect);
	if (fx_paint_same(&fx->paint, paint)) {
		return;
	}
	bool was_drawn = fx->color[3] > 0;
	fx->paint = *paint;
	mean_color(paint, fx->color);
	if (was_drawn && fx->color[3] > 0 && !wlr_box_empty(&fx->hole.area)) {
		fx_rect_repaint(fx);
	} else {
		fx_rect_hand_over(fx);
	}
}

void fx_rect_set_corner_radii(struct wlr_scene_rect *rect, struct fx_corner_radii corners) {
	struct fx_rect *fx = rect_take(rect);
	if (!fx_corner_radii_eq(fx->corners, corners)) {
		fx->corners = corners;
		fx_rect_hand_over(fx);
	}
}

void fx_rect_set_corner_radius(struct wlr_scene_rect *rect, int radius) {
	fx_rect_set_corner_radii(rect, corner_radii_all(radius));
}

void fx_rect_set_clipped_region(struct wlr_scene_rect *rect, struct clipped_region hole) {
	struct fx_rect *fx = rect_take(rect);
	if (!wlr_box_equal(&fx->hole.area, &hole.area) ||
	    !fx_corner_radii_eq(fx->hole.corners, hole.corners)) {
		fx->hole = hole;
		fx_rect_hand_over(fx);
	}
}

void fx_rect_ignore_input(struct wlr_scene_rect *rect) { rect_take(rect)->ignores_input = true; }

/* NOLINTBEGIN(bugprone-easily-swappable-parameters): each caller names them. */
struct fx_shadow *fx_shadow_create(struct wlr_scene_tree *parent, int width, int height, int radius,
				   float sigma, const float color[static 4]) {
	/* NOLINTEND(bugprone-easily-swappable-parameters) */
	struct fx_shadow *shadow =
	    create(parent, (struct wlr_box){.width = width, .height = height}, FX_SHADOW, color);
	if (shadow != NULL) {
		fx_shadow_set_corner_radius(shadow, radius);
		fx_shadow_set_blur_sigma(shadow, sigma);
	}
	return shadow;
}

void fx_shadow_set_corner_radius(struct fx_shadow *shadow, int radius) {
	fx_rect_set_corner_radius(shadow, radius);
}

void fx_shadow_set_blur_sigma(struct fx_shadow *shadow, float sigma) {
	struct fx_rect *fx = rect_take(shadow);
	if (fx->sigma != sigma) {
		fx->sigma = sigma;
		fx_rect_hand_over(fx);
	}
}

void fx_shadow_set_color(struct fx_shadow *shadow, const float color[static 4]) {
	fx_rect_set_color(shadow, color);
}

void fx_shadow_set_clipped_region(struct fx_shadow *shadow, struct clipped_region hole) {
	fx_rect_set_clipped_region(shadow, hole);
}

struct fx_blur *fx_blur_create(struct wlr_scene_tree *parent, int width, int height) {
	return create(parent, (struct wlr_box){.width = width, .height = height}, FX_BLUR,
		      (float[4]){0, 0, 0, 1});
}

void fx_blur_set_size(struct fx_blur *blur, int width, int height) {
	wlr_scene_rect_set_size(blur, width, height);
}

void fx_blur_set_corner_radius(struct fx_blur *blur, int radius) {
	fx_rect_set_corner_radius(blur, radius);
}

void fx_blur_set_corner_radii(struct fx_blur *blur, struct fx_corner_radii corners) {
	fx_rect_set_corner_radii(blur, corners);
}

void fx_blur_set_strength(struct fx_blur *blur, float strength) {
	struct fx_rect *fx = rect_take(blur);
	if (fx->strength != strength) {
		fx->strength = strength;
		fx_rect_hand_over(fx);
	}
}

void fx_blur_set_alpha(struct fx_blur *blur, float alpha) {
	struct fx_rect *fx = rect_take(blur);
	if (fx->alpha != alpha) {
		fx->alpha = alpha;
		fx_rect_hand_over(fx);
	}
}

void fx_blur_set_should_only_blur_bottom_layer(struct fx_blur *blur, bool only) {
	struct fx_rect *fx = rect_take(blur);
	if (fx->background_only != only) {
		fx->background_only = only;
		fx_rect_hand_over(fx);
	}
}

static void mask_destroyed(struct wlr_addon *addon) {
	struct fx_rect *fx = wl_container_of(addon, fx, mask_addon);
	drop_mask(fx);
	fx_rect_hand_over(fx);
}

static const struct wlr_addon_interface mask_impl = {
    .name = "shale-fx-mask",
    .destroy = mask_destroyed,
};

void fx_blur_set_transparency_mask_source(struct fx_blur *blur, struct wlr_scene_buffer *mask) {
	struct fx_rect *fx = rect_take(blur);
	if (fx->mask == mask) {
		return;
	}
	drop_mask(fx);
	fx->mask = mask;
	if (mask != NULL) {
		wlr_addon_init(&fx->mask_addon, &mask->node.addons, fx, &mask_impl);
	}
	fx_rect_hand_over(fx);
}

struct fx_optimized_blur *fx_optimized_blur_create(struct wlr_scene_tree *parent, int width,
						   int height) {
	return create(parent, (struct wlr_box){.width = width, .height = height}, FX_BACKGROUND,
		      (float[4]){0, 0, 0, 1});
}

void fx_optimized_blur_set_size(struct fx_optimized_blur *blur, int width, int height) {
	if (blur->width != width || blur->height != height) {
		wlr_scene_rect_set_size(blur, width, height);
		fx_optimized_blur_mark_dirty(blur);
	}
}

/* Only a mark for the counters: blur_frame.c finds by itself what changed. */
void fx_optimized_blur_mark_dirty(struct fx_optimized_blur *blur) {
	if (blur != NULL && blur->node.enabled) {
		rect_take(blur)->dirty = true;
	}
}

/* --- frames */
static void frame_destroyed(struct wlr_addon *addon) {
	struct fx_frame *frame = wl_container_of(addon, frame, addon);
	if (frame->rect != NULL) {
		frame->rect->frame = NULL;
	}
	wlr_addon_finish(addon);
	free(frame);
}

static const struct wlr_addon_interface frame_impl = {
    .name = "shale-fx-frame",
    .destroy = frame_destroyed,
};

static struct fx_frame *frame_find(struct wlr_scene_tree *tree) {
	struct wlr_addon *addon = wlr_addon_find(&tree->node.addons, NULL, &frame_impl);
	struct fx_frame *frame = NULL;
	return addon != NULL ? wl_container_of(addon, frame, addon) : NULL;
}

static struct fx_frame *frame_take(struct wlr_scene_tree *tree) {
	struct fx_frame *frame = frame_find(tree);
	if (frame == NULL) {
		frame = shale_xcalloc(1, sizeof(*frame));
		wlr_addon_init(&frame->addon, &tree->node.addons, NULL, &frame_impl);
	}
	return frame;
}

void fx_tree_set_frame(struct wlr_scene_tree *tree, struct wlr_scene_rect *rect) {
	struct fx_frame *frame = frame_take(tree);
	if (frame->rect != NULL) {
		frame->rect->frame = NULL;
	}
	frame->rect = rect_take(rect);
	frame->rect->frame = frame;
}

bool fx_tree_get_limits(struct wlr_scene_tree *tree, struct wlr_box *limits) {
	const struct fx_frame *frame = frame_find(tree);
	if (frame == NULL || !frame->limited) {
		return false;
	}
	*limits = frame->limits;
	return true;
}

static bool same_sides(struct fx_sides a, struct fx_sides b) {
	return a.left == b.left && a.top == b.top && a.right == b.right && a.bottom == b.bottom;
}

struct wlr_box fx_box_grow(struct wlr_box box, struct fx_sides sides) {
	return (struct wlr_box){box.x - sides.left, box.y - sides.top,
				box.width + sides.left + sides.right,
				box.height + sides.top + sides.bottom};
}

void fx_rect_place(struct wlr_scene_rect *rect, struct wlr_box box) {
	struct wlr_box limits, part = box;
	if (fx_tree_get_limits(rect->node.parent, &limits) &&
	    !wlr_box_intersection(&part, &box, &limits)) {
		part = (struct wlr_box){box.x, box.y, 0, 0};
	}
	struct fx_rect *fx = rect_take(rect);
	const struct fx_sides outside = {part.x - box.x, part.y - box.y,
					 box.x + box.width - part.x - part.width,
					 box.y + box.height - part.y - part.height};
	if (!same_sides(fx->outside, outside)) {
		fx->outside = outside;
		fx_rect_hand_over(fx); /* its form is at another place in the node */
	}
	wlr_scene_node_set_position(&rect->node, part.x, part.y);
	wlr_scene_rect_set_size(rect, part.width, part.height);
}

bool fx_tree_set_limits(struct wlr_scene_tree *tree, const struct wlr_box *limits) {
	struct wlr_box old;
	bool limited = fx_tree_get_limits(tree, &old);
	if (limits == NULL ? !limited : limited && wlr_box_equal(&old, limits)) {
		return false;
	}
	struct fx_frame *frame = frame_take(tree);
	frame->limited = limits != NULL;
	frame->limits = limits != NULL ? *limits : (struct wlr_box){0};
	struct wlr_scene_node *node;
	wl_list_for_each(node, &tree->children, link) {
		if (node->type != WLR_SCENE_NODE_RECT) {
			continue;
		}
		struct wlr_scene_rect *rect = wlr_scene_rect_from_node(node);
		const struct wlr_box part = {node->x, node->y, rect->width, rect->height};
		const struct fx_rect *fx = fx_rect_get(rect);
		fx_rect_place(rect, fx != NULL ? fx_box_grow(part, fx->outside) : part);
	}
	return true;
}

const struct fx_rect *fx_node_frame(const struct wlr_scene_node *node) {
	for (struct wlr_scene_tree *tree = node->parent; tree != NULL; tree = tree->node.parent) {
		const struct fx_frame *frame = frame_find(tree);
		if (frame == NULL) {
			continue;
		}
		const struct fx_rect *fx = frame->rect;
		bool drawn = fx != NULL && fx->rect->node.enabled && fx->color[3] > 0 &&
			     !wlr_box_empty(&fx->hole.area) && fx_handover_holds;
		return drawn ? fx : NULL;
	}
	return NULL;
}

/* --- window buffers */
static void buffer_destroyed(struct wlr_addon *addon) {
	struct fx_buffer *fx = wl_container_of(addon, fx, addon);
	wl_list_remove(&fx->link);
	pixman_region32_fini(&fx->opaque);
	wlr_addon_finish(addon);
	free(fx);
}

static const struct wlr_addon_interface buffer_impl = {
    .name = "shale-fx-buffer",
    .destroy = buffer_destroyed,
};

struct fx_buffer *fx_buffer_get(struct wlr_scene_buffer *buffer) {
	struct wlr_addon *addon = wlr_addon_find(&buffer->node.addons, NULL, &buffer_impl);
	struct fx_buffer *fx = NULL;
	return addon != NULL ? wl_container_of(addon, fx, addon) : NULL;
}

void fx_buffer_set_corner_radii(struct wlr_scene_buffer *buffer, struct fx_corner_radii corners) {
	struct fx_buffer *fx = fx_buffer_get(buffer);
	if (fx == NULL) {
		fx = shale_xcalloc(1, sizeof(*fx));
		static uint32_t serial;
		fx->buffer = buffer;
		fx->serial = serial = serial % 0xfffff + 1; /* as a color this is black */
		pixman_region32_init(&fx->opaque);
		wl_list_insert(&fx_buffers, &fx->link);
		wlr_addon_init(&fx->addon, &buffer->node.addons, NULL, &buffer_impl);
	}
	bool same = fx_corner_radii_eq(fx->corners, corners);
	fx->corners = corners;
	fx_buffer_cut_corners(fx, NULL);
	if (!same) { /* two changes that damage the node and tell the client nothing */
		enum wlr_scale_filter_mode mode = buffer->filter_mode;
		wlr_scene_buffer_set_filter_mode(buffer, mode == WLR_SCALE_FILTER_NEAREST
							     ? WLR_SCALE_FILTER_BILINEAR
							     : WLR_SCALE_FILTER_NEAREST);
		wlr_scene_buffer_set_filter_mode(buffer, mode);
	}
}

struct fx_corner_radii fx_buffer_corners(struct wlr_scene_buffer *buffer) {
	const struct fx_buffer *fx = fx_buffer_get(buffer);
	return fx != NULL ? fx->corners : (struct fx_corner_radii){0};
}

void fx_buffer_set_outside(struct wlr_scene_buffer *buffer, struct fx_sides outside) {
	struct fx_buffer *fx = fx_buffer_get(buffer);
	if (fx != NULL && !same_sides(fx->outside, outside)) {
		fx->outside = outside;
		fx_buffer_cut_corners(fx, NULL);
	}
}

struct fx_sides fx_buffer_outside(struct wlr_scene_buffer *buffer) {
	const struct fx_buffer *fx = fx_buffer_get(buffer);
	return fx != NULL ? fx->outside : (struct fx_sides){0};
}

void fx_buffer_set_opaque(struct wlr_scene_buffer *buffer, const pixman_region32_t *opaque) {
	struct fx_buffer *fx = fx_buffer_get(buffer);
	if (fx != NULL) {
		fx_buffer_cut_corners(fx, opaque);
	} else {
		wlr_scene_buffer_set_opaque_region(buffer, opaque);
	}
}

const pixman_region32_t *fx_buffer_opaque(struct wlr_scene_buffer *buffer) {
	const struct fx_buffer *fx = fx_buffer_get(buffer);
	return fx != NULL && fx->cut ? &fx->opaque : &buffer->opaque_region;
}

/* --- input */
struct wlr_scene_node *fx_scene_node_at(struct wlr_scene_node *node, double lx, double ly,
					double *nx, double *ny) {
	if (!node->enabled) {
		return NULL;
	}
	int x, y, width, height;
	wlr_scene_node_coords(node, &x, &y);
	if (node->type == WLR_SCENE_NODE_TREE) {
		struct wlr_scene_node *child;
		wl_list_for_each_reverse(child, &wlr_scene_tree_from_node(node)->children, link) {
			struct wlr_scene_node *found = fx_scene_node_at(child, lx, ly, nx, ny);
			if (found != NULL) {
				return found;
			}
		}
		return NULL;
	}
	fx_node_size(node, &width, &height);
	/* The pixel of the point, as wlroots takes it. */
	double left = floor(lx) - x, top = floor(ly) - y;
	if (left < 0 || top < 0 || left >= width || top >= height) {
		return NULL;
	}
	if (node->type == WLR_SCENE_NODE_RECT) {
		const struct fx_rect *fx = fx_rect_get(wlr_scene_rect_from_node(node));
		if (fx != NULL && (fx->ignores_input ||
				   wlr_box_contains_point(&fx->hole.area, lx - x + fx->outside.left,
							  ly - y + fx->outside.top))) {
			return NULL;
		}
	}
	return wlr_scene_node_at(node, lx, ly, nx, ny);
}
