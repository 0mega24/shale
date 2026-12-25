// SPDX-License-Identifier: BSD-2-Clause
/* How the scene of wlroots hands our parts to our render pass. All that relies on how wlroots
 * works inside, and not on what it promises, is in this file:
 *
 * 1. A rectangle. The scene copies its color into wlr_render_rect_options and changes nothing. So
 *    a color with MARK, which no color has, carries the number of the rectangle.
 * 2. A window buffer. The scene gives the opacity as a pointer into its wlr_scene_buffer, so the
 *    pointer says which node it is, also when two nodes show the same texture.
 * 3. Two private fields of wlr_scene_buffer, for a window with round corners, after each commit.
 *    buffer_is_opaque: true makes the scene ignore the opaque region, and then nothing is drawn
 *    under a corner. is_single_pixel_buffer: true makes it draw a rectangle, not the buffer.
 * 4. wlr_scene_node.visible, private: what an opaque window hides is not in it. A blur takes in
 *    what is hidden beside it, so these parts are added for one frame and taken away after it. The
 *    scene leaves out what is black and opaque, so that has another color in such a frame.
 * 5. A picture without a window: its node is off for one frame, without a word to the scene, which
 *    would tell the client and redraw the monitor. One that is black in it is, for that frame, a
 *    buffer of one pixel: then the scene draws a rectangle and does not touch its content. Our
 *    pass cuts the corners of that.
 * 6. Two private fields: what of a node is visible, and what an output has to draw. A border that
 *    gets another color or turns damages only its own pixels. Told of a color, the scene draws all
 *    that the border goes around.
 * 7. The buffers of wlr_damage_ring, private. The scene clears its background where nothing opaque
 *    lies, but it rounds what is opaque to the outside, and a window at its edges. So our pass
 *    clears it, and has to know what the frame draws: the same as wlr_damage_ring_rotate_buffer
 *    says right after.
 *
 * Private too: the texture and the size of a buffer that the scene has let go, what a client waits
 * for, and which outputs show a buffer (shapes.c, draw.c, blur_frame.c).
 *
 * fx_handover_check() tries 1, 2 and 7 before the first frame. When 1 or 2 does not hold, or the
 * shaders do not compile, the log says it once and the windows are drawn without these parts.
 * Without 7 our pass clears only what it looked at itself: old pixels can stay at an uneven scale,
 * but it never clears what the scene does not draw again.
 * test/unit/test_fx.c checks the first four and 7, test/contract/private.py the fifth and
 * test/contract/border_colors.py the sixth. */
#include <drm_fourcc.h>
#include <stdlib.h>
#include <string.h>
#include <wlr/interfaces/wlr_buffer.h>
#include <wlr/types/wlr_output.h>

#include "render/fx/fx.h"
#include "shale.h"

#define MARK 4096.0f
#define SERIALS (1u << 20) /* a float holds each of them */

bool fx_handover_holds = true, fx_damage_holds = true;
static bool checked;
static struct wl_array slots; /* struct fx_rect *; NULL: free */

/* --- 1. rectangles */
static struct fx_rect **slot_at(size_t i) { return (struct fx_rect **)slots.data + i; }

static size_t slot_count(void) { return slots.size / sizeof(struct fx_rect *); }

void fx_rect_register(struct fx_rect *fx) {
	static uint32_t serial;
	size_t i = 0;
	while (i < slot_count() && *slot_at(i) != NULL) {
		i++;
	}
	if (i == slot_count() && wl_array_add(&slots, sizeof(struct fx_rect *)) == NULL) {
		abort();
	}
	*slot_at(i) = fx;
	fx->slot = (uint32_t)i;
	serial = (serial + 997) % SERIALS; /* a new rectangle in an old slot is another one */
	fx->serial = serial;
}

void fx_rect_unregister(struct fx_rect *fx) { *slot_at(fx->slot) = NULL; }

static bool is_plain(const struct fx_rect *fx) {
	return fx->kind == FX_BOX && fx->paint.count < 2 &&
	       fx_corner_radii_eq(fx->corners, (struct fx_corner_radii){0}) &&
	       wlr_box_empty(&fx->hole.area);
}

void fx_rect_hand_over(struct fx_rect *fx) {
	bool square = is_plain(fx) ||
		      (!fx_handover_holds && fx->kind == FX_BOX && wlr_box_empty(&fx->hole.area));
	if (square) {
		wlr_scene_rect_set_color(fx->rect, fx->color);
		return;
	}
	float alpha = fx->kind == FX_BLUR ? fx->alpha : fx->color[3];
	if (alpha <= 0 || !fx_handover_holds) {
		wlr_scene_rect_set_color(fx->rect, (float[4]){0, 0, 0, 0});
		return;
	}
	fx->serial = (fx->serial + 1) % SERIALS;
	/* Neither opaque nor invisible for the scene. */
	wlr_scene_rect_set_color(fx->rect,
				 (float[4]){MARK, (float)fx->slot, (float)fx->serial, 0.5f});
}

bool fx_color_is_ours(const struct wlr_render_color *color) { return color->r == MARK; }

struct fx_rect *fx_rect_from_color(const struct wlr_render_color *color) {
	if (color->r != MARK) {
		return NULL;
	}
	size_t i = (size_t)color->g;
	struct fx_rect *fx = i < slot_count() ? *slot_at(i) : NULL;
	return fx != NULL && (float)fx->serial == color->b ? fx : NULL;
}

/* --- 2. and 3. window buffers */
struct fx_buffer *fx_buffer_from_alpha(const float *alpha) {
	struct fx_buffer *fx;
	if (alpha != NULL && fx_handover_holds) {
		wl_list_for_each(fx, &fx_buffers, link) {
			if (&fx->buffer->opacity == alpha) {
				return fx;
			}
		}
	}
	return NULL;
}

struct fx_buffer *fx_buffer_from_color(const struct wlr_render_color *color) {
	struct fx_buffer *fx;
	wl_list_for_each(fx, &fx_buffers, link) {
		if (fx->cut && fx->buffer->WLR_PRIVATE.is_single_pixel_buffer &&
		    color->g == (float)fx->serial / (float)UINT32_MAX) {
			return fx;
		}
	}
	return NULL;
}

static void subtract(pixman_region32_t *region, int x, int y, int size) {
	pixman_region32_t corner;
	pixman_region32_init_rect(&corner, x, y, (unsigned)size, (unsigned)size);
	pixman_region32_subtract(region, region, &corner);
	pixman_region32_fini(&corner);
}

void fx_buffer_cut_corners(struct fx_buffer *fx, const pixman_region32_t *opaque) {
	struct wlr_scene_buffer *buffer = fx->buffer;
	int width, height;
	fx_node_size(&buffer->node, &width, &height);
	if (buffer->WLR_PRIVATE.buffer_is_opaque) {
		pixman_region32_fini(&fx->opaque);
		pixman_region32_init_rect(&fx->opaque, 0, 0, (unsigned)width, (unsigned)height);
	} else if (opaque != NULL || !fx->cut) {
		pixman_region32_copy(&fx->opaque, opaque != NULL ? opaque : &buffer->opaque_region);
	}
	pixman_box32_t all = {.x2 = width, .y2 = height};
	fx->all_opaque = pixman_region32_contains_rectangle(&fx->opaque, &all) == PIXMAN_REGION_IN;
	const struct fx_corner_radii *r = &fx->corners;
	bool was_cut = fx->cut;
	fx->cut = !fx_corner_radii_eq(*r, (struct fx_corner_radii){0}) && fx_handover_holds;
	pixman_region32_t rest;
	pixman_region32_init(&rest);
	pixman_region32_copy(&rest, &fx->opaque);
	if (fx->cut) {
		int left = -fx->outside.left, right = width + fx->outside.right;
		int top = -fx->outside.top, bottom = height + fx->outside.bottom;
		subtract(&rest, left, top, r->top_left);
		subtract(&rest, right - r->top_right, top, r->top_right);
		subtract(&rest, right - r->bottom_right, bottom - r->bottom_right, r->bottom_right);
		subtract(&rest, left, bottom - r->bottom_left, r->bottom_left);
		/* wlroots would draw a buffer of one pixel as a rectangle of its own. */
		buffer->WLR_PRIVATE.is_single_pixel_buffer = false;
		if (!was_cut && buffer->WLR_PRIVATE.buffer_is_opaque &&
		    pixman_region32_equal(&rest, &buffer->opaque_region)) {
			/* Else the setter would not see that the scene has to look again. */
			pixman_region32_clear(&buffer->opaque_region);
		}
		buffer->WLR_PRIVATE.buffer_is_opaque = false;
	}
	wlr_scene_buffer_set_opaque_region(buffer, &rest);
	pixman_region32_fini(&rest);
}

/* --- 4. hidden parts */
struct shown_node {
	struct wlr_scene_node *node;
	pixman_region32_t visible; /* before */
	bool black, left_out, blocked;
	bool single; /* blocked: these three as they were */
	uint32_t color[4];
	float opacity;
};
static struct wl_array shown = {0};

/* The scene does not draw what is black and opaque, because the background is black. With other
 * things drawn below it, it has to: with this it is as good as black. */
static bool set_almost_black(struct wlr_scene_node *node, bool almost) {
	if (node->type == WLR_SCENE_NODE_RECT) {
		struct wlr_scene_rect *rect = wlr_scene_rect_from_node(node);
		const float *c = rect->color, black = almost ? 0 : 1e-6f;
		if (c[0] == black && c[1] == 0 && c[2] == 0 && c[3] == 1) {
			rect->color[0] = almost ? 1e-6f : 0;
			return true;
		}
	} else if (node->type == WLR_SCENE_NODE_BUFFER) {
		struct wlr_scene_buffer *buffer = wlr_scene_buffer_from_node(node);
		uint32_t *c = buffer->WLR_PRIVATE.single_pixel_buffer_color;
		if (buffer->WLR_PRIVATE.is_single_pixel_buffer && c[0] == (almost ? 0 : 1) &&
		    c[1] == 0 && c[2] == 0 && c[3] == UINT32_MAX) {
			c[0] = almost ? 1 : 0;
			return true;
		}
	}
	return false;
}

static struct shown_node *remember(struct wlr_scene_node *node) {
	struct shown_node *entry = wl_array_add(&shown, sizeof(*entry));
	if (entry != NULL) {
		*entry = (struct shown_node){.node = node};
		pixman_region32_init(&entry->visible);
		pixman_region32_copy(&entry->visible, &node->WLR_PRIVATE.visible);
	}
	return entry;
}

void fx_show_hidden(struct wlr_scene_node *node, const pixman_region32_t *region) {
	pixman_region32_t *visible = &node->WLR_PRIVATE.visible;
	if (remember(node) != NULL) {
		pixman_region32_union(visible, visible, region);
	}
}

void fx_show_black(struct wlr_scene_node *node) {
	struct shown_node *entry = set_almost_black(node, true) ? remember(node) : NULL;
	if (entry != NULL) {
		entry->black = true;
	}
}

/* Private content must not stay because of a missing entry. */
static struct shown_node *must_remember(struct wlr_scene_node *node) {
	struct shown_node *entry = remember(node);
	if (entry == NULL) {
		abort();
	}
	return entry;
}

void fx_leave_out(struct wlr_scene_node *node) {
	must_remember(node)->left_out = true;
	node->enabled = false;
}

void fx_block_out(struct wlr_scene_buffer *buffer) {
	if (fx_buffer_is_empty(buffer)) {
		return;
	}
	struct shown_node *entry = must_remember(&buffer->node);
	uint32_t *color = buffer->WLR_PRIVATE.single_pixel_buffer_color;
	entry->blocked = true;
	entry->single = buffer->WLR_PRIVATE.is_single_pixel_buffer;
	entry->opacity = buffer->opacity;
	memcpy(entry->color, color, sizeof(entry->color));
	buffer->WLR_PRIVATE.is_single_pixel_buffer = true;
	buffer->opacity = 1;
	/* Almost black, see set_almost_black. The green tells our pass which corners to cut. */
	const struct fx_buffer *fx = fx_buffer_from_alpha(&buffer->opacity);
	memcpy(color, (uint32_t[4]){1, fx != NULL ? fx->serial : 0, 0, UINT32_MAX},
	       sizeof(entry->color));
}

void fx_hide_again(void) {
	/* Backwards: a node can be in it twice. */
	for (size_t i = shown.size / sizeof(struct shown_node); i-- > 0;) {
		struct shown_node *entry = (struct shown_node *)shown.data + i;
		pixman_region32_copy(&entry->node->WLR_PRIVATE.visible, &entry->visible);
		pixman_region32_fini(&entry->visible);
		if (entry->black) {
			set_almost_black(entry->node, false);
		}
		if (entry->left_out) {
			entry->node->enabled = true;
		}
		if (entry->blocked) {
			struct wlr_scene_buffer *buffer = wlr_scene_buffer_from_node(entry->node);
			buffer->WLR_PRIVATE.is_single_pixel_buffer = entry->single;
			memcpy(buffer->WLR_PRIVATE.single_pixel_buffer_color, entry->color,
			       sizeof(entry->color));
			buffer->opacity = entry->opacity;
		}
	}
	shown.size = 0;
}

void fx_node_opaque(struct wlr_scene_node *node, int x, int y, pixman_region32_t *opaque) {
	int width, height;
	fx_node_size(node, &width, &height);
	pixman_region32_clear(opaque);
	bool all = false;
	if (node->type == WLR_SCENE_NODE_RECT) {
		all = wlr_scene_rect_from_node(node)->color[3] == 1;
	} else if (node->type == WLR_SCENE_NODE_BUFFER) {
		const struct wlr_scene_buffer *buffer = wlr_scene_buffer_from_node(node);
		if (fx_buffer_is_empty(buffer) || buffer->opacity != 1) {
			return;
		}
		all = buffer->WLR_PRIVATE.buffer_is_opaque;
		pixman_region32_intersect_rect(opaque, &buffer->opaque_region, 0, 0,
					       (unsigned)width, (unsigned)height);
	}
	if (all) {
		pixman_region32_union_rect(opaque, opaque, 0, 0, (unsigned)width, (unsigned)height);
	}
	pixman_region32_translate(opaque, x, y);
}

/* --- 6. borders */
static struct wlr_scene *scene_of(const struct wlr_scene_node *node) {
	struct wlr_scene_tree *tree = node->parent;
	while (tree->node.parent != NULL) {
		tree = tree->node.parent;
	}
	return wl_container_of(tree, (struct wlr_scene *)NULL, tree);
}

/* The pixels of the rectangle that nothing hides, on the screen. */
static bool find_shown(const struct wlr_scene_output *output, const struct fx_rect *fx,
		       pixman_region32_t *pixels) {
	const struct fx_view view = fx_view_of(output);
	pixman_region32_copy(pixels, &fx->rect->node.WLR_PRIVATE.visible);
	fx_view_region(&view, pixels);
	fx_draw_keep_box(&view, fx, pixels);
	return output->output->enabled && pixman_region32_not_empty(pixels);
}

bool fx_rect_is_seen(const struct wlr_scene_rect *rect) {
	const struct fx_rect *fx = fx_rect_get(rect);
	int x, y;
	if (fx == NULL || fx->color[3] <= 0 ||
	    !wlr_scene_node_coords((struct wlr_scene_node *)&rect->node, &x, &y)) {
		return false;
	}
	pixman_region32_t pixels;
	pixman_region32_init(&pixels);
	bool seen = false;
	const struct wlr_scene_output *output;
	const struct wlr_scene *scene = scene_of(&rect->node);
	wl_list_for_each(output, &scene->outputs, link) {
		seen = seen || find_shown(output, fx, &pixels);
	}
	pixman_region32_fini(&pixels);
	return seen;
}

void fx_rect_repaint(struct fx_rect *fx) {
	if (fx->rect->color[0] != MARK) { /* the scene draws it, or nobody does */
		fx_rect_hand_over(fx);
		return;
	}
	fx->painted++;
	int x, y;
	if (!wlr_scene_node_coords(&fx->rect->node, &x, &y)) {
		return;
	}
	pixman_region32_t pixels;
	pixman_region32_init(&pixels);
	struct wlr_scene_output *output;
	wl_list_for_each(output, &scene_of(&fx->rect->node)->outputs, link) {
		if (find_shown(output, fx, &pixels)) {
			pixman_region32_t *pending = &output->WLR_PRIVATE.pending_commit_damage;
			wlr_damage_ring_add(&output->damage_ring, &pixels);
			pixman_region32_union(pending, pending, &pixels);
			wlr_output_schedule_frame(output->output);
		}
	}
	pixman_region32_fini(&pixels);
}

/* --- 7. what a frame draws */
void fx_frame_damage(const struct wlr_damage_ring *ring, const struct wlr_buffer *buffer,
		     pixman_region32_t *damage) {
	const int most = 20; /* WLR_DAMAGE_RING_MAX_RECTS */
	pixman_region32_copy(damage, &ring->current);
	const struct wlr_damage_ring_buffer *entry;
	wl_list_for_each(entry, &ring->WLR_PRIVATE.buffers, link) {
		if (entry->buffer != buffer) {
			pixman_region32_union(damage, damage, &entry->damage);
			continue;
		}
		pixman_region32_intersect_rect(damage, damage, 0, 0, (unsigned)buffer->width,
					       (unsigned)buffer->height);
		if (pixman_region32_n_rects(damage) > most) {
			const pixman_box32_t all = *pixman_region32_extents(damage);
			pixman_region32_union_rect(damage, damage, all.x1, all.y1,
						   (unsigned)(all.x2 - all.x1),
						   (unsigned)(all.y2 - all.y1));
		}
		return;
	}
	pixman_region32_clear(damage);
	pixman_region32_union_rect(damage, damage, 0, 0, (unsigned)buffer->width,
				   (unsigned)buffer->height);
}

/* --- the check */
void fx_handover_give_up(void) {
	fx_handover_holds = false;
	for (size_t i = 0; i < slot_count(); i++) {
		if (*slot_at(i) != NULL) {
			fx_rect_hand_over(*slot_at(i));
		}
	}
	struct fx_buffer *fx;
	wl_list_for_each(fx, &fx_buffers, link) {
		fx_buffer_cut_corners(fx, NULL);
	}
}

struct check_pass {
	struct wlr_render_pass base;
	const struct fx_rect *rect;
	const struct wlr_scene_buffer *buffer;
	const struct wlr_damage_ring *ring;
	struct wlr_box place;
	bool rect_arrived, buffer_arrived, damage_comes;
};
static struct check_pass *checking;

static bool check_submit(struct wlr_render_pass *pass) {
	(void)pass;
	return true;
}

static void check_texture(struct wlr_render_pass *pass,
			  const struct wlr_render_texture_options *options) {
	struct check_pass *check = wl_container_of(pass, check, base);
	check->buffer_arrived |= options->alpha == &check->buffer->opacity;
}

static void check_rect(struct wlr_render_pass *pass,
		       const struct wlr_render_rect_options *options) {
	struct check_pass *check = wl_container_of(pass, check, base);
	check->rect_arrived |= fx_rect_from_color(&options->color) == check->rect &&
			       options->box.width == check->place.width &&
			       options->box.height == check->place.height;
}

static const struct wlr_render_pass_impl check_impl = {
    .submit = check_submit,
    .add_texture = check_texture,
    .add_rect = check_rect,
};

struct wlr_render_pass *fx_handover_pass(void) {
	if (checking == NULL) {
		return NULL;
	}
	checking->damage_comes = wl_list_empty(&checking->ring->WLR_PRIVATE.buffers);
	return &checking->base;
}

struct check_buffer {
	struct wlr_buffer base;
	uint32_t pixels[4];
};

static void check_buffer_destroy(struct wlr_buffer *base) {
	struct check_buffer *buffer = wl_container_of(base, buffer, base);
	wlr_buffer_finish(base);
	free(buffer);
}

static bool check_buffer_access(struct wlr_buffer *base, uint32_t flags, void **data,
				uint32_t *format, size_t *stride) {
	struct check_buffer *buffer = wl_container_of(base, buffer, base);
	*data = buffer->pixels;
	*format = DRM_FORMAT_ARGB8888;
	*stride = 2 * sizeof(uint32_t);
	return (flags & WLR_BUFFER_DATA_PTR_ACCESS_WRITE) == 0;
}

static void check_buffer_access_end(struct wlr_buffer *base) { (void)base; }

static const struct wlr_buffer_impl check_buffer_impl = {
    .destroy = check_buffer_destroy,
    .begin_data_ptr_access = check_buffer_access,
    .end_data_ptr_access = check_buffer_access_end,
};

/* Buffers that come new, again, at once and late, with little damage, with much and outside. */
static bool same_damage(void) {
	static const int order[] = {0, 1, 0, 0, 2, 1, 2, 0, 1, 1, 2};
	static const struct wlr_buffer_impl impl = {.destroy = wlr_buffer_finish};
	struct wlr_buffer buffers[3];
	for (int i = 0; i < 3; i++) {
		wlr_buffer_init(&buffers[i], &impl, 64, 64);
	}
	struct wlr_damage_ring ring;
	wlr_damage_ring_init(&ring);
	pixman_region32_t ours, theirs;
	pixman_region32_init(&ours);
	pixman_region32_init(&theirs);
	bool same = true;
	for (int turn = 0; turn < (int)(sizeof(order) / sizeof(order[0])); turn++) {
		for (int i = turn == 6 ? 30 : 1; i > 0; i--) {
			wlr_damage_ring_add_box(
			    &ring, &(struct wlr_box){6 * turn - 4 + 2 * i, 2 * i, 1, 1});
		}
		struct wlr_buffer *next = &buffers[order[turn]];
		fx_frame_damage(&ring, next, &ours);
		wlr_damage_ring_rotate_buffer(&ring, next, &theirs);
		same = same && pixman_region32_equal(&ours, &theirs);
	}
	pixman_region32_fini(&ours);
	pixman_region32_fini(&theirs);
	wlr_damage_ring_finish(&ring);
	for (int i = 0; i < 3; i++) {
		wlr_buffer_drop(&buffers[i]);
	}
	return same;
}

void fx_handover_forget_check(void) { checked = false; }

/* A scene of its own, with one part of each kind, goes to a pass that only looks. */
void fx_handover_check(struct wlr_scene_output *output) {
	if (checked) {
		return;
	}
	checked = true;
	struct wlr_scene *scene = wlr_scene_create();
	struct check_buffer *buffer = shale_xcalloc(1, sizeof(*buffer));
	wlr_buffer_init(&buffer->base, &check_buffer_impl, 2, 2);
	struct wlr_scene_rect *rect =
	    wlr_scene_rect_create(&scene->tree, 16, 16, (float[4]){0, 0, 0, 1});
	fx_rect_set_corner_radius(rect, 4);
	struct wlr_scene_buffer *node = wlr_scene_buffer_create(&scene->tree, &buffer->base);
	struct wlr_scene_output *view = wlr_scene_output_create(scene, output->output);
	struct check_pass check = {
	    .rect = fx_rect_get(rect), .buffer = node, .ring = &view->damage_ring};
	const struct fx_view scale = {.scale = output->output->scale};
	check.place = fx_view_box(&scale, (struct wlr_box){0, 0, 16, 16});
	if (output->output->transform % 2 != 0) {
		check.place = (struct wlr_box){0, 0, check.place.height, check.place.width};
	}
	wlr_render_pass_init(&check.base, &check_impl);
	struct wlr_output_state state;
	wlr_output_state_init(&state);
	checking = &check;
	bool built = wlr_scene_output_build_state(view, &state, NULL);
	checking = NULL;
	fx_damage_holds = check.damage_comes &&
			  !wl_list_empty(&view->damage_ring.WLR_PRIVATE.buffers) && same_damage();
	wlr_output_state_finish(&state);
	wlr_scene_node_destroy(&scene->tree.node);
	wlr_buffer_drop(&buffer->base);
	if (!built) {
		checked = false; /* the output cannot show anything now: look at the next frame */
		return;
	}
	if (!fx_damage_holds) {
		shale_log_error(
		    "this wlroots version draws different parts of a frame than expected: "
		    "at a fractional scale, stale pixels can remain at a window's edge");
	}
	if (check.rect_arrived && check.buffer_arrived) {
		return;
	}
	shale_log_error("this wlroots does not hand over %s: windows are drawn without "
			"rounded corners, borders, shadows or blur",
			!check.rect_arrived ? "rectangles" : "buffers");
	fx_handover_give_up();
}
