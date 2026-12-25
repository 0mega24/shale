// SPDX-License-Identifier: BSD-2-Clause
/* What a frame has to draw for its blurs, before wlroots builds it.
 *
 * Each blur on an output keeps its picture. Before a frame we compare the visible nodes with those
 * of the last frame. A change below a blur makes a part of its picture old, as far as the kernel
 * reaches. That part is drawn again once all that is below the blur is on the screen, and before
 * what is above it. So the pixels around it, which the kernel looks at, are damaged too, and nodes
 * that an opaque window hides there are drawn for this frame. A blur that no output shows keeps
 * nothing. */
#include <math.h>
#include <stdlib.h>
#include <string.h>
#include <wlr/interfaces/wlr_output.h>
#include <wlr/render/gles2.h>
#include <wlr/types/wlr_compositor.h>
#include <wlr/render/swapchain.h>
#include <wlr/types/wlr_damage_ring.h>
#include <wlr/util/region.h>
#include <wlr/util/transform.h>

#include "base/geometry.h"
#include "render/fx/fx.h"
#include "shale.h"

struct fx_output *fx_current;
static struct wl_list outputs = {&outputs, &outputs};
static struct wl_array dead = {0}; /* struct fx_texture, for the next pass */
static struct blur_data kernel;

/* --- textures */
bool fx_texture_resize(struct fx_texture *texture, int width, int height) {
	if (texture->texture != 0 && texture->width == width && texture->height == height) {
		return true;
	}
	fx_texture_drop(texture);
	glGenTextures(1, &texture->texture);
	glBindTexture(GL_TEXTURE_2D, texture->texture);
	glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
	glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
	glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
	/* shortcut: 8 bits for each color, 10 when an output shows 10 of them. */
	glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA, width, height, 0, GL_RGBA, GL_UNSIGNED_BYTE, NULL);
	glBindTexture(GL_TEXTURE_2D, 0);
	glGenFramebuffers(1, &texture->framebuffer);
	glBindFramebuffer(GL_FRAMEBUFFER, texture->framebuffer);
	glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D,
			       texture->texture, 0);
	texture->width = width;
	texture->height = height;
	if (glCheckFramebufferStatus(GL_FRAMEBUFFER) != GL_FRAMEBUFFER_COMPLETE) {
		shale_log_error("cannot create a %dx%d texture for a blur", width, height);
		fx_texture_drop(texture);
		return false;
	}
	return true;
}

void fx_texture_drop(struct fx_texture *texture) {
	if (texture->texture != 0) {
		struct fx_texture *entry = wl_array_add(&dead, sizeof(*entry));
		if (entry != NULL) {
			*entry = *texture;
		}
	}
	*texture = (struct fx_texture){0};
}

void fx_textures_collect(void) {
	struct fx_texture *texture;
	wl_array_for_each(texture, &dead) {
		glDeleteFramebuffers(1, &texture->framebuffer);
		glDeleteTextures(1, &texture->texture);
	}
	wl_array_release(&dead);
	wl_array_init(&dead);
}

/* --- kept blurs */
static void kept_destroy(struct fx_kept *kept) {
	fx_texture_drop(&kept->blurred);
	fx_texture_drop(&kept->plain);
	pixman_region32_fini(&kept->valid);
	pixman_region32_fini(&kept->pending);
	wl_list_remove(&kept->link);
	free(kept);
}

static struct fx_kept *kept_find(struct fx_output *output, const struct fx_rect *owner) {
	struct fx_kept *kept;
	wl_list_for_each(kept, &output->kept, link) {
		if (kept->owner == owner) {
			return kept;
		}
	}
	return NULL;
}

void fx_kept_forget(const struct fx_rect *fx) {
	struct fx_output *output;
	wl_list_for_each(output, &outputs, link) {
		struct fx_kept *kept = kept_find(output, fx);
		if (kept != NULL) {
			kept_destroy(kept);
		}
	}
}

static void output_drop_blurs(struct fx_output *output) {
	struct fx_kept *kept, *next;
	wl_list_for_each_safe(kept, next, &output->kept, link) {
		kept_destroy(kept);
	}
	for (int i = 0; i < FX_MAX_PASSES; i++) {
		fx_texture_drop(&output->levels[i]);
	}
	output->nodes.size = 0;
	pixman_region32_clear(&output->region);
}

void fx_textures_lost(void) {
	struct fx_output *output;
	wl_list_for_each(output, &outputs, link) {
		output_drop_blurs(output);
	}
	wl_array_release(&dead);
	wl_array_init(&dead);
}

size_t fx_blur_memory(void) {
	size_t pixels = 0;
	const struct fx_output *output;
	wl_list_for_each(output, &outputs, link) {
		const struct fx_kept *kept;
		wl_list_for_each(kept, &output->kept, link) {
			pixels += (size_t)kept->blurred.width * (size_t)kept->blurred.height;
			pixels += (size_t)kept->plain.width * (size_t)kept->plain.height;
		}
		for (int i = 0; i < FX_MAX_PASSES; i++) {
			pixels +=
			    (size_t)output->levels[i].width * (size_t)output->levels[i].height;
		}
	}
	return pixels * 4;
}

/* For the blurs of windows. The background of an output is not in it: it is always needed. */
static size_t limit = (size_t)128 << 20;

void fx_blur_set_limit(size_t bytes) { limit = bytes; }

/* The blur that was drawn longest ago goes first. It is made again when its window is drawn, so
 * with too many of them the picture stays right and a frame costs more. */
static void keep_below_limit(void) {
	while (true) {
		size_t pixels = 0;
		struct fx_kept *oldest = NULL;
		const struct fx_output *output;
		wl_list_for_each(output, &outputs, link) {
			struct fx_kept *kept;
			wl_list_for_each(kept, &output->kept, link) {
				if (kept->owner->kind != FX_BLUR || kept->blurred.texture == 0) {
					continue;
				}
				pixels +=
				    (size_t)kept->blurred.width * (size_t)kept->blurred.height;
				if (oldest == NULL || kept->drawn < oldest->drawn) {
					oldest = kept;
				}
			}
		}
		if (oldest == NULL || pixels * 4 <= limit) {
			return;
		}
		kept_destroy(oldest);
	}
}

/* --- the kernel */
int blur_data_calc_size(const struct blur_data *data) {
	return (int)((float)(1 << (data->num_passes + 1)) * data->radius);
}

struct blur_data *fx_blur_kernel(void) { return &kernel; }

void fx_blur_set_kernel(struct blur_data data) {
	data.num_passes = clamp_int(data.num_passes, 0, FX_MAX_PASSES);
	kernel = data;
	struct fx_output *output;
	wl_list_for_each(output, &outputs, link) {
		wlr_damage_ring_add_whole(&output->scene_output->damage_ring);
		wlr_output_update_needs_frame(output->scene_output->output);
	}
}

static bool kernel_blurs(const struct blur_data *data) {
	return data->num_passes > 0 && data->radius > 0;
}

static float mix(float a, float b, float at) { return a * (1.0f - at) + b * at; }

struct blur_data fx_blur_strength(const struct blur_data *data, float strength) {
	struct blur_data out = *data;
	if (strength >= 1.0f || !kernel_blurs(data)) {
		return out;
	}
	strength = fmaxf(strength, 0);
	int size = (int)((float)blur_data_calc_size(data) * strength);
	int passes = size > 0 ? (int)ceilf(log2f((float)size / data->radius)) : 0;
	out.num_passes = clamp_int(passes, 0, data->num_passes);
	out.radius = fminf(data->radius, (float)size / (float)(1 << (out.num_passes + 1)));
	out.brightness = mix(1.0f, data->brightness, strength);
	out.contrast = mix(1.0f, data->contrast, strength);
	out.saturation = mix(1.0f, data->saturation, strength);
	out.noise = mix(0.0f, data->noise, strength);
	return out;
}

/* --- outputs */
/* Drawing: the hardware does not show a window by itself. */
static void set_drawing(struct fx_output *output, bool drawing) {
	if (output->drawing != drawing) {
		output->drawing = drawing;
		wlr_output_lock_attach_render(output->scene_output->output, drawing);
	}
}

static struct fx_output *output_find(const struct wlr_scene_output *scene_output, bool picture) {
	struct fx_output *output;
	wl_list_for_each(output, &outputs, link) {
		if (output->scene_output == scene_output && output->picture == picture) {
			return output;
		}
	}
	return NULL;
}

bool fx_scene_output_holds_lock(const struct wlr_scene_output *scene_output) {
	const struct fx_output *output = output_find(scene_output, false);
	return output != NULL && output->drawing;
}

static void output_destroy(struct fx_output *output) {
	set_drawing(output, false);
	output_drop_blurs(output);
	wl_array_release(&output->nodes);
	pixman_region32_fini(&output->damage);
	pixman_region32_fini(&output->sampled);
	pixman_region32_fini(&output->region);
	wl_list_remove(&output->destroy.link);
	wl_list_remove(&output->link);
	free(output);
}

static void handle_output_destroy(struct wl_listener *listener, void *data) {
	(void)data;
	struct fx_output *output = wl_container_of(listener, output, destroy);
	output_destroy(output);
}

static struct fx_output *output_get(struct wlr_scene_output *scene_output, bool picture) {
	struct fx_output *output = output_find(scene_output, picture);
	if (output == NULL) {
		output = shale_xcalloc(1, sizeof(*output));
		output->scene_output = scene_output;
		output->picture = picture;
		wl_list_init(&output->kept);
		wl_array_init(&output->nodes);
		pixman_region32_init(&output->damage);
		pixman_region32_init(&output->sampled);
		pixman_region32_init(&output->region);
		output->destroy.notify = handle_output_destroy;
		wl_signal_add(&scene_output->events.destroy, &output->destroy);
		wl_list_insert(&outputs, &output->link);
	}
	return output;
}

void fx_picture_forget(struct wlr_scene_output *scene_output) {
	struct fx_output *output = output_find(scene_output, true);
	if (output != NULL) {
		output_destroy(output);
	}
}

void fx_blur_forget(struct wlr_scene_output *scene_output) {
	fx_picture_forget(scene_output);
	struct fx_output *output = output_find(scene_output, false);
	if (output != NULL) {
		output_drop_blurs(output);
	}
}

static struct fx_view view_of(const struct wlr_scene_output *scene_output,
			      const struct wlr_output_state *state) {
	const struct wlr_output *wo = scene_output->output;
	struct fx_view view = {.x = scene_output->x,
			       .y = scene_output->y,
			       .width = wo->width,
			       .height = wo->height,
			       .scale = wo->scale,
			       .transform = wo->transform};
	if ((state->committed & WLR_OUTPUT_STATE_MODE) != 0) {
		bool fixed = state->mode_type == WLR_OUTPUT_STATE_MODE_FIXED;
		view.width = fixed ? state->mode->width : state->custom_mode.width;
		view.height = fixed ? state->mode->height : state->custom_mode.height;
	}
	if ((state->committed & WLR_OUTPUT_STATE_SCALE) != 0) {
		view.scale = state->scale;
	}
	if ((state->committed & WLR_OUTPUT_STATE_TRANSFORM) != 0) {
		view.transform = state->transform;
	}
	view.turned_width = view.width;
	view.turned_height = view.height;
	wlr_output_transform_coords(view.transform, &view.turned_width, &view.turned_height);
	return view;
}

struct fx_view fx_view_of(const struct wlr_scene_output *output) {
	return view_of(output, &(struct wlr_output_state){0});
}

static bool same_view(const struct fx_view *a, const struct fx_view *b) {
	return a->x == b->x && a->y == b->y && a->width == b->width && a->height == b->height &&
	       a->scale == b->scale && a->transform == b->transform;
}

/* --- what is on the output */
struct seen_node {
	struct wlr_scene_node *node;
	struct wlr_box place;	      /* in the layout */
	struct wlr_box box;	      /* on the screen */
	const struct fx_rect *blur;   /* FX_BLUR and FX_BACKGROUND */
	const struct fx_rect *border; /* FX_BOX */
	uint32_t painted;

	float color[4];
	float opacity;
	struct fx_corner_radii corners;
	struct wlr_fbox src;
	enum wl_output_transform transform;
	enum wlr_scale_filter_mode filter;

	const struct wlr_buffer *buffer;
	uint32_t commit;
	bool has_commit;
	bool shown; /* in the picture without some windows */
};

static bool same_look(const struct seen_node *a, const struct seen_node *b) {
	return a->node == b->node && wlr_box_equal(&a->place, &b->place) && a->blur == b->blur &&
	       fx_same_color(a->color, b->color) && a->opacity == b->opacity &&
	       fx_corner_radii_eq(a->corners, b->corners) && wlr_fbox_equal(&a->src, &b->src) &&
	       a->transform == b->transform && a->filter == b->filter;
}

static void collect(const struct fx_view *view, struct wlr_scene_node *node, int x, int y,
		    struct wl_array *nodes) {
	if (!node->enabled) {
		return;
	}
	x += node->x;
	y += node->y;
	if (node->type == WLR_SCENE_NODE_TREE) {
		struct wlr_scene_node *child;
		wl_list_for_each(child, &wlr_scene_tree_from_node(node)->children, link) {
			collect(view, child, x, y, nodes);
		}
		return;
	}
	struct seen_node seen = {.node = node, .place = {.x = x, .y = y}};
	fx_node_size(node, &seen.place.width, &seen.place.height);
	/* At an uneven scale one on the next monitor reaches into the last pixel, and the scene
	 * does not draw it here: a blur would wait for that in each frame. */
	struct wlr_box logical = fx_view_logical(view), part;
	if (!wlr_box_intersection(&part, &seen.place, &logical)) {
		return;
	}
	if (node->type == WLR_SCENE_NODE_RECT) {
		struct wlr_scene_rect *rect = wlr_scene_rect_from_node(node);
		const struct fx_rect *fx = fx_rect_get(rect);
		if (rect->color[3] == 0) {
			return;
		}
		memcpy(seen.color, rect->color, sizeof(seen.color));
		if (fx != NULL && (fx->kind == FX_BLUR || fx->kind == FX_BACKGROUND)) {
			seen.blur = fx;
		} else if (fx != NULL && fx->kind == FX_BOX) {
			seen.border = fx;
			seen.painted = fx->painted;
		}
	} else {
		struct wlr_scene_buffer *buffer = wlr_scene_buffer_from_node(node);
		if (fx_buffer_is_empty(buffer) || buffer->opacity == 0) {
			return;
		}
		struct wlr_scene_surface *surface = wlr_scene_surface_try_from_buffer(buffer);
		seen.opacity = buffer->opacity;
		seen.corners = fx_buffer_corners(buffer);
		seen.src = buffer->src_box;
		seen.transform = buffer->transform;
		seen.filter = buffer->filter_mode;
		if (buffer->WLR_PRIVATE.is_single_pixel_buffer) { /* also fx_block_out */
			const uint32_t *color = buffer->WLR_PRIVATE.single_pixel_buffer_color;
			for (int i = 0; i < 4; i++) {
				seen.color[i] = (float)color[i] / (float)UINT32_MAX;
			}
		} else {
			seen.buffer = buffer->buffer;
			seen.has_commit = surface != NULL;
			seen.commit = surface != NULL ? surface->surface->current.seq : 0;
		}
	}
	seen.box = fx_view_box(view, seen.place);
	struct wlr_box screen = {0, 0, view->width, view->height};
	if (!wlr_box_intersection(&part, &seen.box, &screen)) {
		return;
	}
	struct seen_node *entry = wl_array_add(nodes, sizeof(*entry));
	if (entry != NULL) {
		*entry = seen;
	}
}

/* --- regions of the screen */
static void add_box(pixman_region32_t *region, const struct wlr_box *box) {
	pixman_region32_union_rect(region, region, box->x, box->y,
				   (unsigned)positive_or_zero(box->width),
				   (unsigned)positive_or_zero(box->height));
}

static void meet_box(pixman_region32_t *out, const pixman_region32_t *region,
		     const struct wlr_box *box) {
	pixman_region32_intersect_rect(out, region, box->x, box->y,
				       (unsigned)positive_or_zero(box->width),
				       (unsigned)positive_or_zero(box->height));
}

static void clip_to_target(const struct fx_view *view, pixman_region32_t *region) {
	meet_box(region, region, &(struct wlr_box){0, 0, view->width, view->height});
}

/* A border can cut the content one pixel larger than its box. */
static struct wlr_box with_edge(const struct fx_view *view, struct wlr_box box) {
	if (floorf(view->scale) != view->scale) {
		box = (struct wlr_box){box.x - 1, box.y - 1, box.width + 2, box.height + 2};
	}
	return box;
}

static void visible_of(const struct fx_view *view, const struct seen_node *seen,
		       pixman_region32_t *out) {
	/* What hangs over the edge is not drawn here, and the rounding would reach in again. */
	struct wlr_box box = fx_view_logical(view);
	meet_box(out, &seen->node->WLR_PRIVATE.visible, &box);
	fx_view_region(view, out);
	box = with_edge(view, seen->box);
	meet_box(out, out, &box);
}

/* --- before a frame */
struct frame_plan {
	struct fx_output *output;
	const struct fx_view *view;
	struct seen_node *now;
	int count;
	struct fx_kept *background;
	bool wants_plain;
	const pixman_region32_t *limit; /* a picture: what else is on the screen is not shown */
};

/* The part of the node that has other content than in the last frame. */
static void content_change(const struct frame_plan *plan, const struct seen_node *old,
			   const struct seen_node *now, pixman_region32_t *changed) {
	bool other = old->buffer != now->buffer || old->commit != now->commit;
	if (now->border != NULL && now->painted != old->painted) {
		pixman_region32_t part;
		pixman_region32_init(&part);
		add_box(&part, &now->box);
		fx_draw_keep_box(plan->view, now->border, &part);
		pixman_region32_union(changed, changed, &part);
		pixman_region32_fini(&part);
		return;
	}
	if (now->blur != NULL || (now->buffer == NULL) || (now->has_commit && !other)) {
		return;
	}
	struct wlr_box box = with_edge(plan->view, now->box);
	pixman_region32_t part;
	pixman_region32_init(&part);
	meet_box(&part, &plan->output->scene_output->damage_ring.current, &box);
	pixman_region32_union(changed, changed, &part);
	if (other) { /* the scene tells nothing about what it hides */
		visible_of(plan->view, now, &part);
		pixman_region32_t hidden;
		pixman_region32_init(&hidden);
		add_box(&hidden, &box);
		pixman_region32_subtract(&hidden, &hidden, &part);
		pixman_region32_union(changed, changed, &hidden);
		pixman_region32_fini(&hidden);
	}
	pixman_region32_fini(&part);
}

static struct blur_data kernel_for(const struct fx_rect *fx) {
	return fx->kind == FX_BLUR ? fx_blur_strength(&kernel, fx->strength) : kernel;
}

static bool same_kernel(const struct blur_data *a, const struct blur_data *b) {
	return a->num_passes == b->num_passes && a->radius == b->radius && a->noise == b->noise &&
	       a->brightness == b->brightness && a->contrast == b->contrast &&
	       a->saturation == b->saturation;
}

static struct fx_kept *kept_take(struct fx_output *output, const struct fx_rect *fx,
				 struct wlr_box box) {
	struct fx_kept *kept = kept_find(output, fx);
	if (kept == NULL) {
		kept = shale_xcalloc(1, sizeof(*kept));
		kept->owner = fx;
		pixman_region32_init(&kept->valid);
		pixman_region32_init(&kept->pending);
		wl_list_insert(&output->kept, &kept->link);
	}
	struct blur_data wanted = kernel_for(fx);
	if (!wlr_box_equal(&kept->box, &box) || !same_kernel(&kept->kernel, &wanted)) {
		pixman_region32_clear(&kept->valid);
	}
	kept->box = box;
	kept->kernel = wanted;
	kept->used = false;
	pixman_region32_clear(&kept->pending);
	return kept;
}

static struct wlr_box kept_box(const struct fx_view *view, const struct fx_rect *fx) {
	struct wlr_box box =
	    fx->kind == FX_BLUR ? fx_blur_shape(view, fx).part : fx_rect_shape(view, fx).part;
	struct wlr_box screen = {0, 0, view->width, view->height}, part = {0};
	wlr_box_intersection(&part, &box, &screen);
	return part;
}

static void make_old(struct fx_kept *kept, const pixman_region32_t *change) {
	pixman_region32_t reached;
	pixman_region32_init(&reached);
	pixman_region32_copy(&reached, change);
	fx_expand(&reached, fx_blur_reach(&kept->kernel));
	pixman_region32_subtract(&kept->valid, &kept->valid, &reached);
	pixman_region32_fini(&reached);
}

static void add_gone(const struct fx_view *view, const struct seen_node *old, int count,
		     pixman_region32_t *changed) {
	for (int i = 0; i < count; i++) {
		struct wlr_box box = with_edge(view, old[i].box);
		add_box(changed, &box);
	}
}

/* From the bottom: which part of each blur is old. all: gets what is not as in the last frame. */
static void find_old_parts(struct frame_plan *plan, pixman_region32_t *all) {
	struct fx_output *output = plan->output;
	const struct seen_node *old = output->nodes.data;
	int old_count = (int)(output->nodes.size / sizeof(*old)), first = 0, last = 0;
	int shorter = plan->count < old_count ? plan->count : old_count;
	while (first < shorter && old[first].node == plan->now[first].node) {
		first++;
	}
	while (last < shorter - first &&
	       old[old_count - 1 - last].node == plan->now[plan->count - 1 - last].node) {
		last++;
	}
	pixman_region32_t changed, below_background;
	pixman_region32_init(&changed);
	pixman_region32_init(&below_background);
	for (int i = 0; i < plan->count; i++) {
		struct seen_node *now = &plan->now[i];
		if (i == first) { /* what came, went or has another place in the order */
			add_gone(plan->view, &old[first], old_count - last - first, &changed);
		}
		struct wlr_box box = with_edge(plan->view, now->box);
		const struct seen_node *before = i < first ? &old[i]
						 : i >= plan->count - last
						     ? &old[old_count - (plan->count - i)]
						     : NULL;
		const struct fx_rect *fx = now->blur;
		if (fx != NULL && fx->kind == FX_BACKGROUND) {
			struct fx_kept *kept = kept_take(output, fx, kept_box(plan->view, fx));
			plan->background = kept;
			pixman_region32_copy(&below_background, &changed);
			make_old(kept, &changed);
			continue;
		}
		if (fx != NULL) {
			struct fx_kept *source = plan->background;
			struct blur_data own = kernel_for(fx);
			/* A bar below the background comes before it, so it cannot show it. */
			bool shares = fx->background_only && fx->strength >= 1.0f && source != NULL;
			fx_rect_get(fx->rect)->shares = shares;
			const pixman_region32_t *change =
			    fx->background_only && source != NULL ? &below_background : &changed;
			if (!shares && kernel_blurs(&own)) {
				struct fx_kept *kept =
				    kept_take(output, fx, kept_box(plan->view, fx));
				bool from_background = fx->background_only && source != NULL;
				if (kept->from_background != from_background) {
					kept->from_background = from_background;
					pixman_region32_clear(&kept->valid);
				}
				make_old(kept, change);
				plan->wants_plain |= from_background;
			} else if (kept_find(output, fx) != NULL) {
				kept_destroy(kept_find(output, fx));
			}
			pixman_region32_t shown;
			pixman_region32_init(&shown);
			pixman_region32_copy(&shown, change);
			fx_expand(&shown, fx_blur_reach(&own));
			meet_box(&shown, &shown, &box);
			pixman_region32_union(&changed, &changed, &shown);
			pixman_region32_fini(&shown);
		}
		if (before == NULL) {
			add_box(&changed, &box);
		} else if (!same_look(before, now)) {
			struct wlr_box old_box = with_edge(plan->view, before->box);
			add_box(&changed, &old_box);
			add_box(&changed, &box);
		} else {
			content_change(plan, before, now, &changed);
		}
	}
	if (first == plan->count) { /* what went was above all the others */
		add_gone(plan->view, &old[first], old_count - first, &changed);
	}
	if (all != NULL) {
		pixman_region32_copy(all, &changed);
	}
	pixman_region32_fini(&changed);
	pixman_region32_fini(&below_background);
}

/* The part of the blur that has to be drawn, and what the kernel looks at for it. */
static void plan_blur(const struct frame_plan *plan, struct fx_kept *kept,
		      const pixman_region32_t *shown, pixman_region32_t *looks_at) {
	pixman_region32_t need;
	pixman_region32_init(&need);
	meet_box(&need, shown, &kept->box);
	pixman_region32_subtract(&need, &need, &kept->valid);
	pixman_region32_union(&kept->pending, &kept->pending, &need);
	fx_expand(&need, fx_blur_reach(&kept->kernel));
	clip_to_target(plan->view, &need);
	pixman_region32_union(looks_at, looks_at, &need);
	pixman_region32_fini(&need);
}

/* From the top: what of the old parts is seen, and so what has to be on the screen below. */
static void find_needs(struct frame_plan *plan) {
	struct fx_output *output = plan->output;
	pixman_region32_t looks_at, background, shown, opaque;
	pixman_region32_init(&looks_at);
	pixman_region32_init(&background);
	pixman_region32_init(&shown);
	pixman_region32_init(&opaque);
	for (int i = plan->count - 1; i >= 0; i--) {
		struct seen_node *now = &plan->now[i];
		const struct fx_rect *fx = now->blur;
		struct wlr_box box = with_edge(plan->view, now->box);
		meet_box(&shown, &looks_at, &box);
		if (pixman_region32_not_empty(&shown)) {
			pixman_region32_t layout;
			pixman_region32_init(&layout);
			pixman_region32_copy(&layout, &shown);
			fx_view_layout(plan->view, &layout);
			meet_box(&layout, &layout, &now->place);
			fx_show_hidden(now->node, &layout);
			pixman_region32_fini(&layout);
			fx_node_opaque(now->node, now->place.x, now->place.y, &opaque);
			if (pixman_region32_not_empty(&opaque)) {
				fx_view_covered(plan->view,
						&(struct seen_place){now->place, now->box},
						&opaque);
				pixman_region32_union(&output->sampled, &output->sampled,
						      &looks_at);
				pixman_region32_subtract(&looks_at, &looks_at, &opaque);
			}
		}
		if (fx == NULL) {
			continue;
		}
		if (fx->kind == FX_BACKGROUND) {
			struct fx_kept *kept = plan->background;
			if (pixman_region32_not_empty(&background)) {
				kept->used = true;
				kept->wants_plain = plan->wants_plain;
				if (kept->wants_plain && kept->plain.texture == 0) {
					pixman_region32_clear(&kept->valid);
				}
				plan_blur(plan, kept, &background, &looks_at);
				pixman_region32_t layout;
				pixman_region32_init(&layout);
				pixman_region32_copy(&layout, &kept->pending);
				fx_view_layout(plan->view, &layout);
				meet_box(&layout, &layout, &now->place);
				fx_show_hidden(now->node, &layout);
				pixman_region32_fini(&layout);
			}
			continue;
		}
		pixman_region32_t seen;
		pixman_region32_init(&seen);
		visible_of(plan->view, now, &seen);
		if (plan->limit != NULL) {
			pixman_region32_intersect(&seen, &seen, plan->limit);
		}
		pixman_region32_union(&seen, &seen, &shown);
		if (fx->shares) {
			pixman_region32_union(&background, &background, &seen);
		} else {
			struct fx_kept *kept = kept_find(output, fx);
			if (kept != NULL && pixman_region32_not_empty(&seen)) {
				kept->used = true;
				plan_blur(plan, kept, &seen,
					  kept->from_background ? &background : &looks_at);
				/* The result has to come to the screen in any case. */
				pixman_region32_union(&output->sampled, &output->sampled,
						      &kept->pending);
			}
		}
		pixman_region32_fini(&seen);
	}
	pixman_region32_union(&output->sampled, &output->sampled, &looks_at);
	for (int i = 0; i < plan->count; i++) {
		meet_box(&shown, &output->sampled, &plan->now[i].box);
		if (pixman_region32_not_empty(&shown)) {
			fx_show_black(plan->now[i].node);
		}
	}
	pixman_region32_fini(&looks_at);
	pixman_region32_fini(&background);
	pixman_region32_fini(&shown);
	pixman_region32_fini(&opaque);
}

static void end_plan(struct fx_output *output, struct wl_array nodes) {
	struct fx_kept *kept, *next;
	wl_list_for_each_safe(kept, next, &output->kept, link) {
		if (!kept->used) {
			kept_destroy(kept);
		} else if (!kept->wants_plain) {
			fx_texture_drop(&kept->plain);
		}
	}
	wl_array_release(&output->nodes);
	output->nodes = nodes;
}

static void prepare(struct fx_output *output) {
	const struct fx_view *view = &output->view;
	struct fx_kept *kept;
	wl_list_for_each(kept, &output->kept, link) {
		kept->used = false;
	}
	struct wl_array nodes;
	wl_array_init(&nodes);
	if (fx_handover_holds && kernel_blurs(&kernel)) {
		collect(view, &output->scene_output->scene->tree.node, 0, 0, &nodes);
	}
	struct frame_plan plan = {.output = output,
				  .view = view,
				  .now = nodes.data,
				  .count = (int)(nodes.size / sizeof(struct seen_node))};
	bool blurs = false;
	for (int i = 0; i < plan.count; i++) {
		blurs |= plan.now[i].blur != NULL && plan.now[i].blur->kind == FX_BLUR;
	}
	if (!blurs) {
		wl_array_release(&nodes);
		output_drop_blurs(output);
		return;
	}
	find_old_parts(&plan, NULL);
	find_needs(&plan);
	end_plan(output, nodes);
}

/* --- in the frame */
static struct fx_kept *background_of(struct fx_output *output) {
	struct fx_kept *kept;
	wl_list_for_each(kept, &output->kept, link) {
		if (kept->owner->kind == FX_BACKGROUND) {
			return kept;
		}
	}
	return NULL;
}

/* The screen as it is now, as a texture, or 0. */
static GLuint target_texture(struct fx_pass *pass) {
	if (pass->texture == NULL) {
		pass->texture = wlr_texture_from_buffer(pass->renderer->inner, pass->buffer);
	}
	struct wlr_gles2_texture_attribs attribs = {0};
	if (pass->texture != NULL) {
		wlr_gles2_texture_get_attribs(pass->texture, &attribs);
	}
	return attribs.target == GL_TEXTURE_2D ? attribs.tex : 0;
}

struct fx_kept *fx_kept_draw(struct fx_pass *pass, const struct fx_rect *fx) {
	struct fx_output *output = pass->output;
	struct fx_kept *background = background_of(output);
	struct fx_kept *kept = fx->shares ? background : kept_find(output, fx);
	if (kept == NULL) {
		return NULL;
	}
	static uint64_t draws;
	kept->drawn = ++draws;
	if (pixman_region32_not_empty(&kept->pending)) {
		struct fx_blur_job job = {
		    .region = &kept->pending,
		    .source_box = {0, 0, output->view.width, output->view.height},
		    .target = &kept->blurred,
		    .target_box = kept->box,
		    .width = output->view.width,
		    .height = output->view.height,
		    .kernel = kept->kernel,
		    .levels = output->levels};
		if (kept->from_background) {
			job.source = background != NULL ? background->plain.texture : 0;
			job.source_box = background != NULL ? background->box : kept->box;
		} else {
			job.source = target_texture(pass);
		}
		if (job.source == 0 ||
		    !fx_texture_resize(&kept->blurred, kept->box.width, kept->box.height)) {
			return NULL;
		}
		if (kept->wants_plain) {
			if (!fx_texture_resize(&kept->plain, kept->box.width, kept->box.height)) {
				return NULL;
			}
			job.target = &kept->plain;
			fx_draw_copy(&job);
			job.target = &kept->blurred;
		}
		if (!fx_draw_blur(&job)) {
			return NULL;
		}
		pixman_region32_union(&kept->valid, &kept->valid, &kept->pending);
		pixman_region32_clear(&kept->pending);
	}
	return kept->blurred.texture != 0 ? kept : NULL;
}

/* --- the frame */
/* A round window alone on the screen: the hardware would show it with its corners. */
static bool needs_drawing(const struct wlr_scene_output *scene_output) {
	const uint64_t on = UINT64_C(1) << scene_output->WLR_PRIVATE.index;
	const struct fx_buffer *fx;
	wl_list_for_each(fx, &fx_buffers, link) {
		if (fx->cut && (fx->buffer->WLR_PRIVATE.active_outputs & on) != 0) {
			return true;
		}
	}
	return false;
}

void fx_scene_output_widen_damage(struct wlr_scene_output *scene_output) {
	const struct fx_view view = fx_view_of(scene_output);
	if (floorf(view.scale) == view.scale) {
		return;
	}
	pixman_region32_t *damage = &scene_output->WLR_PRIVATE.pending_commit_damage;
	fx_expand(damage, 1);
	clip_to_target(&view, damage);
	wlr_damage_ring_add(&scene_output->damage_ring, damage);
}

void fx_scene_output_add_drawn(const struct wlr_scene_output *scene_output,
			       pixman_region32_t *region) {
	const struct fx_output *output = output_find(scene_output, false);
	if (output != NULL) {
		pixman_region32_union(region, region, &output->sampled);
	}
}

/* The rest of the screen belongs to what lies at its last logical pixels: when those are drawn, so
 * is the rest. */
static void draw_rest(struct fx_output *output, const pixman_region32_t *damage) {
	pixman_region32_t rest, touched;
	pixman_region32_init(&rest);
	pixman_region32_init(&touched);
	fx_view_rest(&output->view, &rest);
	pixman_region32_copy(&touched, &rest);
	fx_expand(&touched, 1);
	pixman_region32_intersect(&touched, &touched, damage);
	if (pixman_region32_not_empty(&touched)) {
		pixman_region32_union(&output->sampled, &output->sampled, &rest);
	}
	pixman_region32_fini(&rest);
	pixman_region32_fini(&touched);
}

bool fx_scene_output_build_state(struct wlr_scene_output *scene_output,
				 struct wlr_output_state *state,
				 const struct wlr_scene_output_state_options *options) {
	bool off = (state->committed & WLR_OUTPUT_STATE_ENABLED) != 0 && !state->enabled;
	if (off || fx_get_renderer(scene_output->output->renderer) == NULL) {
		return wlr_scene_output_build_state(scene_output, state, options);
	}
	fx_handover_check(scene_output);
	struct fx_output *output = output_get(scene_output, false);
	struct fx_view view = view_of(scene_output, state);
	if (!same_view(&view, &output->view)) {
		output_drop_blurs(output);
		output->view = view;
	}
	pixman_region32_clear(&output->sampled);
	prepare(output);
	struct wlr_damage_ring *ring = &scene_output->damage_ring;
	draw_rest(output, &ring->current);
	wlr_damage_ring_add(ring, &output->sampled);
	set_drawing(output, needs_drawing(scene_output));
	fx_current = output;
	bool ok = wlr_scene_output_build_state(scene_output, state, options);
	fx_current = NULL;
	fx_hide_again();
	if (fx_handover_holds && fx_draw_failed) {
		fx_handover_give_up(); /* the next frame is right */
	}
	if (ok && pixman_region32_not_empty(&output->sampled) &&
	    (state->committed & WLR_OUTPUT_STATE_DAMAGE) != 0) {
		pixman_region32_union(&state->damage, &state->damage, &output->sampled);
	}
	struct fx_kept *background = background_of(output);
	if (ok && background != NULL) {
		fx_rect_get(background->owner->rect)->dirty = false;
	}
	keep_below_limit();
	return ok;
}

/* --- a picture without some windows */
static void collect_picture(const struct fx_output *output, struct wl_array *nodes) {
	wl_array_init(nodes);
	collect(&output->view, &output->scene_output->scene->tree.node, 0, 0, nodes);
	struct seen_node *seen;
	wl_array_for_each(seen, nodes) {
		seen->blur = kernel_blurs(&kernel) ? seen->blur : NULL;
	}
}

/* Finds what the region shows. draws: also what the scene does not draw there because a window hid
 * it. */
static void show_region(const struct frame_plan *plan, const pixman_region32_t *region,
			bool draws) {
	pixman_region32_t open, part;
	pixman_region32_init(&open);
	pixman_region32_init(&part);
	pixman_region32_copy(&open, region);
	for (int i = plan->count - 1; i >= 0 && pixman_region32_not_empty(&open); i--) {
		struct seen_node *now = &plan->now[i];
		meet_box(&part, &open, &now->place);
		now->shown = pixman_region32_not_empty(&part);
		if (now->shown) {
			if (draws) {
				fx_show_hidden(now->node, &part);
				fx_show_black(now->node);
			}
			fx_node_opaque(now->node, now->place.x, now->place.y, &part);
			pixman_region32_subtract(&open, &open, &part);
		}
	}
	pixman_region32_fini(&open);
	pixman_region32_fini(&part);
}

/* The damage ring of the scene has the damage of the frame, and gets what is to draw. */
static void prepare_picture(struct fx_output *output, const struct fx_picture *picture) {
	struct wlr_damage_ring *ring = &output->scene_output->damage_ring;
	struct fx_kept *kept;
	wl_list_for_each(kept, &output->kept, link) {
		kept->used = false;
	}
	struct wl_array nodes;
	collect_picture(output, &nodes);
	pixman_region32_t region, *changed = picture->changed;
	pixman_region32_init(&region);
	pixman_region32_copy(&region, picture->region);
	fx_view_region(&output->view, &region);
	clip_to_target(&output->view, &region);
	struct frame_plan plan = {.output = output,
				  .view = &output->view,
				  .now = nodes.data,
				  .count = (int)(nodes.size / sizeof(struct seen_node)),
				  .limit = &region};
	find_old_parts(&plan, changed);
	show_region(&plan, picture->region, true);
	find_needs(&plan);
	pixman_region32_union(changed, changed, &ring->current);
	/* A new setting makes a blur other than it was, and nothing below it changed. */
	wl_list_for_each(kept, &output->kept, link) {
		pixman_region32_union(changed, changed, &kept->pending);
	}
	pixman_region32_intersect(changed, changed, &region);
	pixman_region32_subtract(&output->region, &region, &output->region);
	pixman_region32_union(changed, changed, &output->region);
	pixman_region32_copy(&output->region, &region);
	pixman_region32_union(&output->sampled, &output->sampled, changed);
	draw_rest(output, changed);
	pixman_region32_copy(&ring->current, &output->sampled);
	pixman_region32_fini(&region);
	end_plan(output, nodes);
}

static struct wlr_surface *surface_of(const struct seen_node *seen) {
	return seen->has_commit
		   ? wlr_scene_surface_try_from_buffer(wlr_scene_buffer_from_node(seen->node))
			 ->surface
		   : NULL;
}

/* A client that only the picture shows waits for it as for a monitor. */
static struct wlr_surface *waiting_surface(const struct seen_node *seen) {
	struct wlr_surface *surface = seen->shown ? surface_of(seen) : NULL;
	if (surface == NULL) {
		return NULL;
	}
	bool waits = !wl_list_empty(&surface->current.frame_callback_list);
	return waits && shale_capture_answers(surface, NULL) ? surface : NULL;
}

/* A commit with nothing new makes no picture old. */
static bool same_commit(struct seen_node *old, const struct seen_node *now) {
	if (now->has_commit && now->commit == old->commit + 1 && old->buffer == now->buffer &&
	    pixman_region32_empty(&surface_of(now)->buffer_damage)) {
		old->commit = now->commit;
	}
	return old->buffer == now->buffer && old->commit == now->commit;
}

bool fx_picture_is_old(const struct wlr_scene_output *scene_output, const pixman_region32_t *region,
		       pixman_region32_t *changed) {
	const struct fx_output *output = output_find(scene_output, true);
	if (output == NULL) {
		return false;
	}
	struct wl_array nodes;
	collect_picture(output, &nodes);
	const struct frame_plan plan = {.now = nodes.data,
					.count = (int)(nodes.size / sizeof(struct seen_node))};
	show_region(&plan, region, false);
	struct seen_node *old = output->nodes.data, *end;
	wl_array_for_each(end, &output->nodes) {
	}
	const struct seen_node *now = plan.now, *now_end = now + plan.count;
	bool waits = false;
	while (true) { /* the nodes that each of them shows, in their order */
		for (; now < now_end && !now->shown; now++) {
		}
		for (; old < end && !old->shown; old++) {
		}
		if (now == now_end && old == end) {
			break;
		}
		if (now == now_end || old == end || !same_look(old, now) ||
		    !same_commit(old, now) || old->painted != now->painted) {
			add_gone(&output->view, old, old < end ? 1 : 0, changed);
			add_gone(&output->view, now, now < now_end ? 1 : 0, changed);
		}
		waits |= now < now_end && waiting_surface(now) != NULL;
		now += now < now_end ? 1 : 0;
		old += old < end ? 1 : 0;
	}
	clip_to_target(&output->view, changed);
	wl_array_release(&nodes);
	return waits || pixman_region32_not_empty(changed);
}

/* wlroots draws what the damage ring of the output says, and that ring belongs to the monitor. So
 * it gets another one for this time, which knows only this buffer. */
bool fx_scene_output_build_picture(struct wlr_scene_output *scene_output,
				   const struct fx_picture *picture,
				   struct wlr_output_state *state) {
	struct wlr_buffer *buffer =
	    fx_handover_holds && fx_get_renderer(scene_output->output->renderer) != NULL
		? wlr_swapchain_acquire(picture->swapchain)
		: NULL;
	if (buffer == NULL) {
		return false;
	}
	wlr_buffer_unlock(buffer); /* the scene takes the first free one: this */
	struct fx_output *output = output_get(scene_output, true);
	struct fx_view view = view_of(scene_output, state);
	if (!same_view(&view, &output->view)) {
		output_drop_blurs(output);
		output->view = view;
	}
	if (output->buffer != buffer) {
		output->buffer = buffer;
		pixman_region32_clear(&output->region);
	}
	pixman_region32_clear(&output->sampled);

	struct wlr_damage_ring *ring = &scene_output->damage_ring;
	pixman_region32_t current = ring->current, scratch;
	struct wl_list buffers;
	wl_list_init(&buffers);
	wl_list_insert_list(&buffers, &ring->WLR_PRIVATE.buffers);
	wlr_damage_ring_init(ring);
	pixman_region32_init(&scratch);
	wlr_damage_ring_rotate_buffer(ring, buffer, &scratch);
	pixman_region32_fini(&scratch);
	wlr_damage_ring_add(ring, picture->damage);

	prepare_picture(output, picture);
	fx_current = output;
	bool ok = wlr_scene_output_build_state(
	    scene_output, state,
	    &(struct wlr_scene_output_state_options){.swapchain = picture->swapchain});
	fx_current = NULL;
	wlr_damage_ring_finish(ring);
	ring->current = current;
	wl_list_init(&ring->WLR_PRIVATE.buffers);
	wl_list_insert_list(&ring->WLR_PRIVATE.buffers, &buffers);
	ok = ok && state->buffer == buffer && !fx_draw_failed;
	const struct seen_node *seen;
	wl_array_for_each(seen, &output->nodes) {
		struct wlr_surface *surface = ok ? waiting_surface(seen) : NULL;
		if (surface != NULL) {
			struct timespec now;
			clock_gettime(CLOCK_MONOTONIC, &now);
			wlr_surface_send_frame_done(surface, &now);
		}
	}
	if (!ok) {
		output_destroy(output);
	}
	keep_below_limit();
	return ok;
}

bool fx_scene_output_commit(struct wlr_scene_output *scene_output,
			    const struct wlr_scene_output_state_options *options) {
	if (!wlr_scene_output_needs_frame(scene_output)) {
		return true;
	}
	struct wlr_output_state state;
	wlr_output_state_init(&state);
	bool ok = fx_scene_output_build_state(scene_output, &state, options) &&
		  wlr_output_commit_state(scene_output->output, &state);
	wlr_output_state_finish(&state);
	return ok;
}
