// SPDX-License-Identifier: BSD-2-Clause
/* Where the nodes of the scene lie on an output, with their corners and holes, in its pixels. */
#include <math.h>
#include <wlr/util/region.h>
#include <wlr/util/transform.h>

#include "base/geometry.h"
#include "render/fx/fx.h"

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
	return fx_box_grow(layout_box(&fx->rect->node), fx->outside);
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
	const struct fx_rect *frame = fx->kind == FX_SHADOW ? fx_node_frame(&fx->rect->node) : NULL;
	hole->framed = frame != NULL ? frame->color[3] : 0;
	return !wlr_box_empty(&hole->box);
}

/* Where the node touches the border around it, it ends at the pixel where that begins. */
static struct fx_shape framed_shape(const struct fx_view *view, struct wlr_scene_node *node,
				    struct fx_sides outside, struct fx_corner_radii corners) {
	struct wlr_box place = fx_box_grow(layout_box(node), outside), box = scale_box(view, place);
	float radii[4];
	scale_radii(corners, view->scale, radii);
	const struct fx_rect *frame = fx_node_frame(node);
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
					 ? fx_buffer_get(wlr_scene_buffer_from_node(node))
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
