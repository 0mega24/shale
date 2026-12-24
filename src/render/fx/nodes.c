// SPDX-License-Identifier: BSD-2-Clause
/* The parts that shale adds to the scene of wlroots, and where they lie on an output. */
#include <math.h>
#include <stdlib.h>
#include <string.h>
#include <wlr/util/region.h>
#include <wlr/util/transform.h>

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

void wlr_scene_rect_set_corner_radii(struct wlr_scene_rect *rect, struct fx_corner_radii corners) {
	struct fx_rect *fx = rect_take(rect);
	if (!fx_corner_radii_eq(fx->corners, corners)) {
		fx->corners = corners;
		fx_rect_hand_over(fx);
	}
}

void wlr_scene_rect_set_corner_radius(struct wlr_scene_rect *rect, int radius) {
	wlr_scene_rect_set_corner_radii(rect, corner_radii_all(radius));
}

void wlr_scene_rect_set_clipped_region(struct wlr_scene_rect *rect, struct clipped_region hole) {
	struct fx_rect *fx = rect_take(rect);
	if (!wlr_box_equal(&fx->hole.area, &hole.area) ||
	    !fx_corner_radii_eq(fx->hole.corners, hole.corners)) {
		fx->hole = hole;
		fx_rect_hand_over(fx);
	}
}

void fx_rect_ignore_input(struct wlr_scene_rect *rect) { rect_take(rect)->ignores_input = true; }

/* NOLINTBEGIN(bugprone-easily-swappable-parameters): each caller names them. */
struct wlr_scene_shadow *wlr_scene_shadow_create(struct wlr_scene_tree *parent, int width,
						 int height, int radius, float sigma,
						 const float color[static 4]) {
	/* NOLINTEND(bugprone-easily-swappable-parameters) */
	struct wlr_scene_shadow *shadow =
	    create(parent, (struct wlr_box){.width = width, .height = height}, FX_SHADOW, color);
	if (shadow != NULL) {
		wlr_scene_shadow_set_corner_radius(shadow, radius);
		wlr_scene_shadow_set_blur_sigma(shadow, sigma);
	}
	return shadow;
}

void wlr_scene_shadow_set_corner_radius(struct wlr_scene_shadow *shadow, int radius) {
	wlr_scene_rect_set_corner_radius(shadow, radius);
}

void wlr_scene_shadow_set_blur_sigma(struct wlr_scene_shadow *shadow, float sigma) {
	struct fx_rect *fx = rect_take(shadow);
	if (fx->sigma != sigma) {
		fx->sigma = sigma;
		fx_rect_hand_over(fx);
	}
}

void wlr_scene_shadow_set_color(struct wlr_scene_shadow *shadow, const float color[static 4]) {
	fx_rect_set_color(shadow, color);
}

void wlr_scene_shadow_set_clipped_region(struct wlr_scene_shadow *shadow,
					 struct clipped_region hole) {
	wlr_scene_rect_set_clipped_region(shadow, hole);
}

struct wlr_scene_blur *wlr_scene_blur_create(struct wlr_scene_tree *parent, int width, int height) {
	return create(parent, (struct wlr_box){.width = width, .height = height}, FX_BLUR,
		      (float[4]){0, 0, 0, 1});
}

void wlr_scene_blur_set_size(struct wlr_scene_blur *blur, int width, int height) {
	wlr_scene_rect_set_size(blur, width, height);
}

void wlr_scene_blur_set_corner_radius(struct wlr_scene_blur *blur, int radius) {
	wlr_scene_rect_set_corner_radius(blur, radius);
}

void wlr_scene_blur_set_corner_radii(struct wlr_scene_blur *blur, struct fx_corner_radii corners) {
	wlr_scene_rect_set_corner_radii(blur, corners);
}

void wlr_scene_blur_set_strength(struct wlr_scene_blur *blur, float strength) {
	struct fx_rect *fx = rect_take(blur);
	if (fx->strength != strength) {
		fx->strength = strength;
		fx_rect_hand_over(fx);
	}
}

void wlr_scene_blur_set_alpha(struct wlr_scene_blur *blur, float alpha) {
	struct fx_rect *fx = rect_take(blur);
	if (fx->alpha != alpha) {
		fx->alpha = alpha;
		fx_rect_hand_over(fx);
	}
}

void wlr_scene_blur_set_should_only_blur_bottom_layer(struct wlr_scene_blur *blur, bool only) {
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

void wlr_scene_blur_set_transparency_mask_source(struct wlr_scene_blur *blur,
						 struct wlr_scene_buffer *mask) {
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

struct wlr_scene_buffer *
wlr_scene_blur_get_transparency_mask_source(const struct wlr_scene_blur *blur) {
	const struct fx_rect *fx = fx_rect_get(blur);
	return fx != NULL ? fx->mask : NULL;
}

struct wlr_scene_optimized_blur *wlr_scene_optimized_blur_create(struct wlr_scene_tree *parent,
								 int width, int height) {
	return create(parent, (struct wlr_box){.width = width, .height = height}, FX_BACKGROUND,
		      (float[4]){0, 0, 0, 1});
}

void wlr_scene_optimized_blur_set_size(struct wlr_scene_optimized_blur *blur, int width,
				       int height) {
	if (blur->width != width || blur->height != height) {
		wlr_scene_rect_set_size(blur, width, height);
		wlr_scene_optimized_blur_mark_dirty(blur);
	}
}

/* Only a mark for the counters: frame.c finds by itself what changed. */
void wlr_scene_optimized_blur_mark_dirty(struct wlr_scene_optimized_blur *blur) {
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

static struct wlr_box grow(struct wlr_box box, struct fx_sides sides) {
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
		fx_rect_place(rect, fx != NULL ? grow(part, fx->outside) : part);
	}
	return true;
}

/* The border that is drawn around this node, or NULL. */
static const struct fx_rect *frame_of(const struct wlr_scene_node *node) {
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

static struct fx_buffer *buffer_get(struct wlr_scene_buffer *buffer) {
	struct wlr_addon *addon = wlr_addon_find(&buffer->node.addons, NULL, &buffer_impl);
	struct fx_buffer *fx = NULL;
	return addon != NULL ? wl_container_of(addon, fx, addon) : NULL;
}

void wlr_scene_buffer_set_corner_radii(struct wlr_scene_buffer *buffer,
				       struct fx_corner_radii corners) {
	struct fx_buffer *fx = buffer_get(buffer);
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
	const struct fx_buffer *fx = buffer_get(buffer);
	return fx != NULL ? fx->corners : (struct fx_corner_radii){0};
}

void fx_buffer_set_outside(struct wlr_scene_buffer *buffer, struct fx_sides outside) {
	struct fx_buffer *fx = buffer_get(buffer);
	if (fx != NULL && !same_sides(fx->outside, outside)) {
		fx->outside = outside;
		fx_buffer_cut_corners(fx, NULL);
	}
}

struct fx_sides fx_buffer_outside(struct wlr_scene_buffer *buffer) {
	const struct fx_buffer *fx = buffer_get(buffer);
	return fx != NULL ? fx->outside : (struct fx_sides){0};
}

void fx_buffer_set_opaque(struct wlr_scene_buffer *buffer, const pixman_region32_t *opaque) {
	struct fx_buffer *fx = buffer_get(buffer);
	if (fx != NULL) {
		fx_buffer_cut_corners(fx, opaque);
	} else {
		wlr_scene_buffer_set_opaque_region(buffer, opaque);
	}
}

const pixman_region32_t *fx_buffer_opaque(struct wlr_scene_buffer *buffer) {
	const struct fx_buffer *fx = buffer_get(buffer);
	return fx != NULL && fx->cut ? &fx->opaque : &buffer->opaque_region;
}

/* --- places on an output */
void fx_node_size(struct wlr_scene_node *node, int *width, int *height) {
	*width = *height = 0;
	if (node->type == WLR_SCENE_NODE_RECT) {
		const struct wlr_scene_rect *rect = wlr_scene_rect_from_node(node);
		*width = rect->width;
		*height = rect->height;
	} else if (node->type == WLR_SCENE_NODE_BUFFER) {
		const struct wlr_scene_buffer *buffer = wlr_scene_buffer_from_node(node);
		*width = buffer->dst_width;
		*height = buffer->dst_height;
		if (*width == 0 || *height == 0) {
			/* buffer->buffer can be gone: the scene keeps the texture. */
			*width = buffer->WLR_PRIVATE.buffer_width;
			*height = buffer->WLR_PRIVATE.buffer_height;
			wlr_output_transform_coords(buffer->transform, width, height);
		}
	}
}

bool fx_buffer_is_empty(const struct wlr_scene_buffer *buffer) {
	return buffer->buffer == NULL && buffer->WLR_PRIVATE.texture == NULL;
}

/* The edges round apart, as wlroots does it, so two boxes that touch still do. */
static struct wlr_box scale_box(const struct fx_view *view, struct wlr_box box) {
	int x1 = (int)round((float)(box.x - view->x) * view->scale);
	int y1 = (int)round((float)(box.y - view->y) * view->scale);
	int x2 = (int)round((float)(box.x - view->x + box.width) * view->scale);
	int y2 = (int)round((float)(box.y - view->y + box.height) * view->scale);
	return (struct wlr_box){x1, y1, x2 - x1, y2 - y1};
}

static struct wlr_box turn_box(const struct fx_view *view, struct wlr_box box) {
	wlr_box_transform(&box, &box, wlr_output_transform_invert(view->transform),
			  view->turned_width, view->turned_height);
	return box;
}

struct wlr_box fx_view_box(const struct fx_view *view, struct wlr_box box) {
	return turn_box(view, scale_box(view, box));
}

void fx_view_region(const struct fx_view *view, pixman_region32_t *region) {
	pixman_region32_translate(region, -view->x, -view->y);
	wlr_region_scale(region, region, view->scale);
	if (floorf(view->scale) != view->scale) {
		wlr_region_expand(region, region, 1);
	}
	wlr_region_transform(region, region, wlr_output_transform_invert(view->transform),
			     view->turned_width, view->turned_height);
	pixman_region32_intersect_rect(region, region, 0, 0, (unsigned)view->width,
				       (unsigned)view->height);
}

void fx_view_layout(const struct fx_view *view, pixman_region32_t *region) {
	wlr_region_transform(region, region, view->transform, view->width, view->height);
	wlr_region_scale(region, region, 1.0f / view->scale);
	if (floorf(view->scale) != view->scale) {
		wlr_region_expand(region, region, 1);
	}
	pixman_region32_translate(region, view->x, view->y);
}

struct wlr_box fx_view_logical(const struct fx_view *view) {
	return (struct wlr_box){view->x, view->y, (int)((float)view->turned_width / view->scale),
				(int)((float)view->turned_height / view->scale)};
}

void fx_view_rest(const struct fx_view *view, pixman_region32_t *region) {
	struct wlr_box box = fx_view_box(view, fx_view_logical(view));
	pixman_region32_t all;
	pixman_region32_init_rect(&all, 0, 0, (unsigned)view->width, (unsigned)view->height);
	pixman_region32_clear(region);
	pixman_region32_union_rect(region, region, box.x, box.y, (unsigned)box.width,
				   (unsigned)box.height);
	pixman_region32_subtract(region, &all, region);
	pixman_region32_fini(&all);
}

void fx_view_covered(const struct fx_view *view, const struct seen_place *seen,
		     pixman_region32_t *region) {
	pixman_region32_t open;
	pixman_region32_init_rect(&open, seen->place.x, seen->place.y, (unsigned)seen->place.width,
				  (unsigned)seen->place.height);
	pixman_region32_subtract(&open, &open, region);
	fx_view_region(view, &open);
	pixman_region32_clear(region);
	pixman_region32_union_rect(region, region, seen->box.x, seen->box.y,
				   (unsigned)positive_or_zero(seen->box.width),
				   (unsigned)positive_or_zero(seen->box.height));
	pixman_region32_subtract(region, region, &open);
	pixman_region32_fini(&open);
}

/* From a box that is not turned yet, with its radii. */
static struct fx_shape turn_shape(const struct fx_view *view, struct wlr_box box,
				  const float radii[4]) {
	struct fx_shape shape = {.box = turn_box(view, box)};
	shape.part = shape.box;
	const struct wlr_box corners[4] = {
	    {box.x, box.y, 1, 1},
	    {box.x + box.width - 1, box.y, 1, 1},
	    {box.x + box.width - 1, box.y + box.height - 1, 1, 1},
	    {box.x, box.y + box.height - 1, 1, 1},
	};
	for (int i = 0; i < 4; i++) {
		struct wlr_box corner = turn_box(view, corners[i]);
		bool left = corner.x == shape.box.x, top = corner.y == shape.box.y;
		shape.radii[top ? (left ? 0 : 1) : (left ? 3 : 2)] = radii[i];
	}
	return shape;
}

static struct wlr_box layout_box(struct wlr_scene_node *node) {
	struct wlr_box box = {0};
	wlr_scene_node_coords(node, &box.x, &box.y);
	fx_node_size(node, &box.width, &box.height);
	return box;
}

static struct wlr_box whole_box(const struct fx_rect *fx) {
	return grow(layout_box(&fx->rect->node), fx->outside);
}

/* What of a box on the screen is inside of the limits. On a side without them the box can end a
 * pixel beside the node, as the border around it wants it. */
static struct wlr_box inside_of(const struct fx_view *view, struct wlr_scene_node *node,
				struct fx_sides outside, struct wlr_box box) {
	const struct wlr_box shown = scale_box(view, layout_box(node));
	int x1 = box.x, y1 = box.y, x2 = box.x + box.width, y2 = box.y + box.height;
	x1 = outside.left > 0 ? max_int(x1, shown.x) : x1;
	y1 = outside.top > 0 ? max_int(y1, shown.y) : y1;
	x2 = outside.right > 0 ? min_int(x2, shown.x + shown.width) : x2;
	y2 = outside.bottom > 0 ? min_int(y2, shown.y + shown.height) : y2;
	return (struct wlr_box){x1, y1, positive_or_zero(x2 - x1), positive_or_zero(y2 - y1)};
}

static void scale_radii(struct fx_corner_radii corners, float scale, float out[4]) {
	out[0] = (float)corners.top_left * scale;
	out[1] = (float)corners.top_right * scale;
	out[2] = (float)corners.bottom_right * scale;
	out[3] = (float)corners.bottom_left * scale;
}

struct fx_shape fx_rect_shape(const struct fx_view *view, const struct fx_rect *fx) {
	float radii[4];
	scale_radii(fx->corners, view->scale, radii);
	const struct wlr_box box = scale_box(view, whole_box(fx));
	struct fx_shape shape = turn_shape(view, box, radii);
	shape.part = turn_box(view, inside_of(view, &fx->rect->node, fx->outside, box));
	return shape;
}

/* What a border leaves free, not turned yet. Its sides are rounded and not its edges: then the
 * same width gives the same number of pixels on each side. The arc inside has the center of the
 * one outside. */
static struct wlr_box frame_hole(const struct fx_view *view, const struct fx_rect *fx,
				 float radii[4]) {
	struct wlr_box outer = whole_box(fx), box = scale_box(view, outer);
	const struct wlr_box *area = &fx->hole.area;
	const int sides[4] = {area->x, area->y, outer.width - area->x - area->width,
			      outer.height - area->y - area->height};
	int width[4];
	for (int i = 0; i < 4; i++) {
		width[i] = (int)round((float)sides[i] * view->scale);
	}
	scale_radii(fx->hole.corners, view->scale, radii);
	for (int i = 0; i < 4; i++) {
		int side = i == 1 || i == 2 ? 2 : 0; /* the one to the left or to the right */
		float rest = (float)sides[side] * view->scale - (float)width[side];
		radii[i] = radii[i] > 0 ? fmaxf(radii[i] + rest, 0) : 0;
	}
	box.x += width[0];
	box.y += width[1];
	box.width = positive_or_zero(box.width - width[0] - width[2]);
	box.height = positive_or_zero(box.height - width[1] - width[3]);
	return box;
}

bool fx_rect_hole(const struct fx_view *view, const struct fx_rect *fx, struct fx_shape *hole) {
	if (wlr_box_empty(&fx->hole.area)) {
		return false;
	}
	float radii[4];
	struct wlr_box box;
	if (fx->kind == FX_SHADOW) { /* the window has a place of its own */
		struct wlr_box area = fx->hole.area, outer = whole_box(fx);
		area.x += outer.x;
		area.y += outer.y;
		box = scale_box(view, area);
		scale_radii(fx->hole.corners, view->scale, radii);
	} else {
		box = frame_hole(view, fx, radii);
	}
	*hole = turn_shape(view, box, radii);
	const struct fx_rect *frame = fx->kind == FX_SHADOW ? frame_of(&fx->rect->node) : NULL;
	hole->framed = frame != NULL ? frame->color[3] : 0;
	return !wlr_box_empty(&hole->box);
}

/* Where the node touches the border around it, it ends at the pixel where that begins. */
static struct fx_shape framed_shape(const struct fx_view *view, struct wlr_scene_node *node,
				    struct fx_sides outside, struct fx_corner_radii corners) {
	struct wlr_box place = grow(layout_box(node), outside), box = scale_box(view, place);
	float radii[4];
	scale_radii(corners, view->scale, radii);
	const struct fx_rect *frame = frame_of(node);
	float framed = 0;
	if (frame != NULL) {
		struct wlr_box hole = frame->hole.area, outer = whole_box(frame);
		hole.x += outer.x;
		hole.y += outer.y;
		float hole_radii[4];
		struct wlr_box free_box = frame_hole(view, frame, hole_radii);
		int x1 = box.x, y1 = box.y, x2 = box.x + box.width, y2 = box.y + box.height;
		bool left = place.x == hole.x, top = place.y == hole.y;
		bool right = place.x + place.width == hole.x + hole.width;
		bool bottom = place.y + place.height == hole.y + hole.height;
		x1 = left ? free_box.x : x1;
		y1 = top ? free_box.y : y1;
		x2 = right ? free_box.x + free_box.width : x2;
		y2 = bottom ? free_box.y + free_box.height : y2;
		box =
		    (struct wlr_box){x1, y1, positive_or_zero(x2 - x1), positive_or_zero(y2 - y1)};
		const bool at[4] = {left && top, right && top, right && bottom, left && bottom};
		for (int i = 0; i < 4; i++) {
			if (at[i] && radii[i] > 0) {
				radii[i] = hole_radii[i];
				framed = frame->color[3];
			}
		}
	}
	struct fx_shape shape = turn_shape(view, box, radii);
	shape.part = turn_box(view, inside_of(view, node, outside, box));
	shape.framed = framed;
	return shape;
}

struct fx_shape fx_buffer_shape(const struct fx_view *view, const struct fx_buffer *fx) {
	return framed_shape(view, &fx->buffer->node, fx->outside, fx->corners);
}

struct fx_shape fx_blur_shape(const struct fx_view *view, const struct fx_rect *fx) {
	return framed_shape(view, &fx->rect->node, fx->outside, fx->corners);
}

/* The scene can leave out what is black: the background is it already. */
static bool is_black(const struct wlr_scene_node *node) {
	if (node->type == WLR_SCENE_NODE_RECT) {
		const float *color = wlr_scene_rect_from_node((struct wlr_scene_node *)node)->color;
		return color[0] == 0 && color[1] == 0 && color[2] == 0;
	}
	const struct wlr_scene_buffer *buffer =
	    wlr_scene_buffer_from_node((struct wlr_scene_node *)node);
	const uint32_t *color = buffer->WLR_PRIVATE.single_pixel_buffer_color;
	return buffer->WLR_PRIVATE.is_single_pixel_buffer && color[0] == 0 && color[1] == 0 &&
	       color[2] == 0;
}

/* near: around the open region, in the layout. */
static void take_covered(const struct fx_view *view, struct wlr_scene_node *node, int x, int y,
			 const pixman_box32_t *near, pixman_region32_t *open) {
	if (!node->enabled || !pixman_region32_not_empty(open)) {
		return;
	}
	x += node->x;
	y += node->y;
	if (node->type == WLR_SCENE_NODE_TREE) {
		struct wlr_scene_node *child;
		wl_list_for_each_reverse(child, &wlr_scene_tree_from_node(node)->children, link) {
			take_covered(view, child, x, y, near, open);
		}
		return;
	}
	struct seen_place seen = {.place = {.x = x, .y = y}};
	fx_node_size(node, &seen.place.width, &seen.place.height);
	if (x >= near->x2 || y >= near->y2 || x + seen.place.width <= near->x1 ||
	    y + seen.place.height <= near->y1 || is_black(node)) {
		return;
	}
	const struct fx_buffer *fx = node->type == WLR_SCENE_NODE_BUFFER
					 ? buffer_get(wlr_scene_buffer_from_node(node))
					 : NULL;
	seen.box =
	    fx != NULL && fx->cut ? fx_buffer_shape(view, fx).part : fx_view_box(view, seen.place);
	const struct wlr_box *box = &seen.box;
	const pixman_box32_t area = {box->x, box->y, box->x + box->width, box->y + box->height};
	if (wlr_box_empty(box) ||
	    pixman_region32_contains_rectangle(open, &area) == PIXMAN_REGION_OUT) {
		return;
	}
	pixman_region32_t covered;
	pixman_region32_init(&covered);
	fx_node_opaque(node, x, y, &covered);
	pixman_region32_intersect(&covered, &covered, &node->WLR_PRIVATE.visible);
	if (pixman_region32_not_empty(&covered)) {
		fx_view_covered(view, &seen, &covered);
		pixman_region32_subtract(open, open, &covered);
	}
	pixman_region32_fini(&covered);
}

void fx_view_open(const struct fx_view *view, const struct wlr_scene *scene,
		  pixman_region32_t *region) {
	if (floorf(view->scale) == view->scale) { /* nothing is rounded */
		pixman_region32_t rest;
		pixman_region32_init(&rest);
		fx_view_rest(view, &rest);
		pixman_region32_intersect(region, region, &rest);
		pixman_region32_fini(&rest);
		return;
	}
	pixman_region32_t near;
	pixman_region32_init(&near);
	pixman_region32_copy(&near, region);
	fx_view_layout(view, &near);
	take_covered(view, (struct wlr_scene_node *)&scene->tree.node, 0, 0,
		     pixman_region32_extents(&near), region);
	pixman_region32_fini(&near);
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
		if (fx != NULL &&
		    (fx->ignores_input || wlr_box_contains_point(&fx->hole.area, lx - x, ly - y))) {
			return NULL;
		}
	}
	return wlr_scene_node_at(node, lx, ly, nx, ny);
}
