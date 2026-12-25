// SPDX-License-Identifier: BSD-2-Clause
/* The crop, the opacity and the corners of a window buffer, over what its client sets. */
#include <math.h>
#include <stdlib.h>
#include <wlr/types/wlr_alpha_modifier_v1.h>
#include <wlr/types/wlr_compositor.h>
#include <wlr/types/wlr_output.h>
#include <wlr/util/transform.h>
#include "base/geometry.h"
#include "render/fx/scene.h"
#include "shale.h"

/* What the scene helper of wlroots takes from a surface at each commit. */
struct surface_form {
	int width, height;
	struct wlr_fbox source;
	enum wl_output_transform transform;
	float alpha;
	pixman_region32_t opaque;
};

/* What is on the monitor. */
struct shown_form {
	int x, y, width, height;
	struct wlr_fbox source;
	float opacity;
	pixman_region32_t opaque;
};

struct buffer_effects {
	struct wlr_addon addon;
	struct wl_listener before_commit, after_commit, after_tree;
	struct surface_form form;
	struct shown_form shown;
	bool form_valid, kept, is_leaf;
	bool had_no_alpha; /* the buffer before this commit */
	struct wlr_scene_buffer *buffer;
	float opacity;
	struct wlr_box clip, original_box, crop;
	struct wlr_fbox source;
	struct fx_corner_radii corners;
	pixman_region32_t opaque;
	struct shale_whole_buffer whole;
	bool cropped, hidden, limited;
};

static void effects_destroy(struct wlr_addon *addon) {
	struct buffer_effects *effects = wl_container_of(addon, effects, addon);
	wl_list_remove(&effects->before_commit.link);
	wl_list_remove(&effects->after_commit.link);
	wl_list_remove(&effects->after_tree.link);
	pixman_region32_fini(&effects->opaque);
	pixman_region32_fini(&effects->form.opaque);
	pixman_region32_fini(&effects->shown.opaque);
	wlr_addon_finish(addon);
	free(effects);
}

static const struct wlr_addon_interface effects_impl = {
    .name = "shale-buffer-effects",
    .destroy = effects_destroy,
};

static float surface_alpha(struct wlr_surface *surface) {
	const struct wlr_alpha_modifier_surface_v1_state *alpha =
	    wlr_alpha_modifier_v1_get_surface_state(surface);
	return alpha != NULL ? (float)alpha->multiplier : 1.0f;
}

static void update_opacity(struct buffer_effects *effects) {
	struct wlr_scene_surface *surface = wlr_scene_surface_try_from_buffer(effects->buffer);
	float client_alpha = surface != NULL ? surface_alpha(surface->surface) : 1.0f;
	wlr_scene_buffer_set_opacity(effects->buffer, effects->opacity * client_alpha);
}

/* Takes the form of the surface. Returns whether it is the same as at the last commit. */
static bool take_form(struct surface_form *form, struct wlr_surface *surface) {
	struct wlr_fbox source;
	wlr_surface_get_buffer_source_box(surface, &source);
	const struct wlr_surface_state *now = &surface->current;
	float alpha = surface_alpha(surface);
	bool same = form->width == now->width && form->height == now->height &&
		    form->transform == now->transform && form->alpha == alpha &&
		    wlr_fbox_equal(&form->source, &source) &&
		    pixman_region32_equal(&form->opaque, &surface->opaque_region);
	form->width = now->width;
	form->height = now->height;
	form->transform = now->transform;
	form->alpha = alpha;
	form->source = source;
	pixman_region32_copy(&form->opaque, &surface->opaque_region);
	return same;
}

/* At each commit the scene helper of wlroots puts back the size, the crop and the opacity of the
 * client, and shale sets its own again. Each of these steps redraws the whole window, also when
 * only a cursor blinks. So when the client keeps its form, the helper finds its own values here and
 * changes nothing but the pixels, and after_commit puts back what is on the monitor. That writes
 * the fields and not the setters: the setters are what redraws. */
static void before_commit(struct wl_listener *listener, void *data) {
	(void)data;
	struct buffer_effects *effects = wl_container_of(listener, effects, before_commit);
	struct wlr_scene_buffer *buffer = effects->buffer;
	struct wlr_surface *surface = wlr_scene_surface_try_from_buffer(buffer)->surface;
	struct surface_form *form = &effects->form;
	bool same = take_form(form, surface) && effects->form_valid;
	effects->form_valid = true;
	struct wlr_box uncropped = {buffer->node.x, buffer->node.y, buffer->dst_width,
				    buffer->dst_height};
	if (effects->cropped) {
		uncropped = effects->original_box;
	}
	/* A scaled window is in an animation and is drawn again anyway. A hidden buffer gets its
	 * crop again: wlroots enables it at each commit. */
	effects->kept = same && !effects->hidden && buffer->buffer != NULL &&
			surface->buffer != NULL && uncropped.width == form->width &&
			uncropped.height == form->height;
	effects->is_leaf = wl_list_empty(&surface->current.subsurfaces_above) &&
			   wl_list_empty(&surface->current.subsurfaces_below);
	effects->had_no_alpha = buffer->WLR_PRIVATE.buffer_is_opaque;
	if (!effects->kept) {
		return;
	}
	struct shown_form *shown = &effects->shown;
	shown->x = buffer->node.x;
	shown->y = buffer->node.y;
	shown->width = buffer->dst_width;
	shown->height = buffer->dst_height;
	shown->source = buffer->src_box;
	shown->opacity = buffer->opacity;
	pixman_region32_copy(&shown->opaque, &buffer->opaque_region);
	buffer->node.x = uncropped.x;
	buffer->node.y = uncropped.y;
	buffer->dst_width = form->width;
	buffer->dst_height = form->height;
	buffer->src_box = form->source;
	buffer->opacity = form->alpha;
	pixman_region32_copy(&buffer->opaque_region, &form->opaque);
}

static void crop_region(pixman_region32_t *region, const struct wlr_box *crop) {
	pixman_region32_intersect_rect(region, region, crop->x, crop->y, crop->width, crop->height);
	pixman_region32_translate(region, -crop->x, -crop->y);
}

static void after_commit(struct wl_listener *listener, void *data) {
	(void)data;
	struct buffer_effects *effects = wl_container_of(listener, effects, after_commit);
	if (effects->kept) {
		struct wlr_scene_buffer *buffer = effects->buffer;
		const struct shown_form *shown = &effects->shown;
		buffer->node.x = effects->is_leaf ? 0 : shown->x; /* for after_tree */
		buffer->node.y = effects->is_leaf ? 0 : shown->y;
		buffer->dst_width = shown->width;
		buffer->dst_height = shown->height;
		buffer->src_box = shown->source;
		buffer->opacity = shown->opacity;
		pixman_region32_copy(&buffer->opaque_region, &shown->opaque);
		pixman_region32_t opaque;
		pixman_region32_init(&opaque);
		pixman_region32_copy(&opaque, &effects->form.opaque);
		if (effects->cropped) {
			crop_region(&opaque, &effects->crop);
		}
		fx_buffer_set_opaque(buffer, &opaque);
		pixman_region32_fini(&opaque);
		return;
	}
	effects->cropped = false;
	if (effects->had_no_alpha && !effects->buffer->WLR_PRIVATE.buffer_is_opaque) {
		/* The helper looked at what is behind the window before it took the new buffer.
		 * With another region in the field the setter looks again. */
		pixman_region32_t *region = &effects->buffer->opaque_region;
		pixman_region32_fini(region);
		pixman_region32_init_rect(region, 0, 0, (unsigned)effects->form.width,
					  (unsigned)effects->form.height);
	}
	fx_buffer_set_opaque(effects->buffer, &effects->form.opaque);
	if (effects->hidden) {
		wlr_scene_node_set_enabled(&effects->buffer->node, true);
		effects->hidden = false;
	}
	update_opacity(effects);
}

/* After the helper the tree of the subsurfaces puts the buffer at 0,0, and finds it there. Only
 * when it does nothing else: it orders and moves the children by the place of the buffer. */
static void after_tree(struct wl_listener *listener, void *data) {
	(void)data;
	struct buffer_effects *effects = wl_container_of(listener, effects, after_tree);
	if (effects->kept && effects->is_leaf) {
		effects->buffer->node.x = effects->shown.x;
		effects->buffer->node.y = effects->shown.y;
	}
}

static struct buffer_effects *get_effects(struct wlr_scene_buffer *buffer) {
	struct wlr_addon *addon = wlr_addon_find(&buffer->node.addons, NULL, &effects_impl);
	if (addon != NULL) {
		struct buffer_effects *effects = wl_container_of(addon, effects, addon);
		return effects;
	}
	struct buffer_effects *effects = shale_xcalloc(1, sizeof(*effects));
	effects->buffer = buffer;
	effects->opacity = 1.0f;
	pixman_region32_init(&effects->opaque);
	pixman_region32_init(&effects->form.opaque);
	pixman_region32_init(&effects->shown.opaque);
	wl_list_init(&effects->before_commit.link);
	wl_list_init(&effects->after_commit.link);
	wl_list_init(&effects->after_tree.link);
	/* The buffer addon owns this state and removes its surface listener. */
	wlr_addon_init(&effects->addon, &buffer->node.addons, NULL, &effects_impl);
	struct wlr_scene_surface *surface = wlr_scene_surface_try_from_buffer(buffer);
	if (surface != NULL) {
		struct wl_list *helper = &surface->WLR_PRIVATE.surface_commit.link;
		effects->before_commit.notify = before_commit;
		wl_list_insert(helper->prev, &effects->before_commit.link);
		/* The tree adds its listener right after the one of the helper. */
		effects->after_tree.notify = after_tree;
		wl_list_insert(helper->next, &effects->after_tree.link);
		effects->after_commit.notify = after_commit;
		wl_list_insert(helper, &effects->after_commit.link);
	}
	return effects;
}

/* NOLINTNEXTLINE(bugprone-easily-swappable-parameters): the callback of wlroots */
void shale_scene_buffer_tell_outputs(struct wlr_scene_buffer *buffer, int x, int y, void *data) {
	(void)x;
	(void)y;
	const struct shale_server *server = data;
	struct wlr_scene_output *active[64];
	struct wlr_scene_outputs_update_event event = {.active = active};
	const struct shale_output *output;
	wl_list_for_each(output, &server->outputs, link) {
		const struct wlr_scene_output *scene = output->scene_output;
		if (scene != NULL && (buffer->WLR_PRIVATE.active_outputs &
				      (1ull << scene->WLR_PRIVATE.index)) != 0) {
			active[event.size++] = output->scene_output;
		}
	}
	if (event.size > 1) {
		wl_signal_emit_mutable(&buffer->events.outputs_update, &event);
	}
}

/* Whether the last commit left the form of the window on the monitor as it was. */
bool shale_scene_buffer_kept(struct wlr_scene_buffer *buffer) { return get_effects(buffer)->kept; }

void shale_scene_buffer_set_opacity(struct wlr_scene_buffer *buffer, float opacity) {
	struct buffer_effects *effects = get_effects(buffer);
	effects->opacity = opacity;
	update_opacity(effects);
}

struct wlr_box shale_scene_buffer_get_corner_clip(struct wlr_scene_buffer *buffer) {
	return get_effects(buffer)->clip;
}

void shale_scene_buffer_unclip_point(struct wlr_scene_buffer *buffer, struct shale_dpoint *point) {
	struct buffer_effects *effects = get_effects(buffer);
	if (effects->cropped) {
		point->x += effects->crop.x;
		point->y += effects->crop.y;
	}
}

void shale_scene_buffer_restore_clip(struct wlr_scene_buffer *buffer) {
	struct buffer_effects *effects = get_effects(buffer);
	effects->limited = false;
	if (effects->hidden) {
		wlr_scene_node_set_enabled(&buffer->node, true);
		effects->hidden = false;
	}
	fx_buffer_set_outside(buffer, (struct fx_sides){0});
	if (!effects->cropped) {
		return;
	}
	wlr_scene_node_set_position(&buffer->node, effects->original_box.x,
				    effects->original_box.y);
	wlr_scene_buffer_set_dest_size(buffer, effects->original_box.width,
				       effects->original_box.height);
	wlr_scene_buffer_set_source_box(buffer, &effects->source);
	fx_buffer_set_opaque(buffer, &effects->opaque);
	wlr_scene_buffer_set_corner_radii(buffer, effects->corners);
	effects->cropped = false;
}

struct wlr_fbox shale_box_in_buffer(const struct wlr_fbox *box, enum wl_output_transform transform,
				    double width, double height) {
	struct wlr_fbox in;
	wlr_fbox_transform(&in, box, wlr_output_transform_invert(transform), width, height);
	bool turned = transform & WL_OUTPUT_TRANSFORM_90;
	double right = turned ? height : width, bottom = turned ? width : height;
	in.x = clamp_double(in.x, 0, right);
	in.y = clamp_double(in.y, 0, bottom);
	in.width = fmin(in.width, right - in.x);
	in.height = fmin(in.height, bottom - in.y);
	return in;
}

bool shale_scene_buffer_get_whole(struct wlr_scene_buffer *buffer,
				  struct shale_whole_buffer *whole) {
	struct wlr_addon *addon = wlr_addon_find(&buffer->node.addons, NULL, &effects_impl);
	const struct buffer_effects *effects = wl_container_of(addon, effects, addon);
	if (addon == NULL || !effects->limited) {
		return false;
	}
	*whole = effects->whole;
	return true;
}

/* The part of the source that is in this part of a buffer of the size. */
static struct wlr_fbox crop_source(const struct wlr_scene_buffer *buffer, struct wlr_fbox source,
				   struct wlr_box size, struct wlr_box crop) {
	struct wlr_fbox part = {(double)crop.x / size.width, (double)crop.y / size.height,
				(double)crop.width / size.width, (double)crop.height / size.height};
	struct wlr_fbox normalized = shale_box_in_buffer(&part, buffer->transform, 1, 1);
	return (struct wlr_fbox){
	    source.x + normalized.x * source.width, source.y + normalized.y * source.height,
	    normalized.width * source.width, normalized.height * source.height};
}

/* Upstream rounds buffers, not arbitrary shared boundaries. Only round a corner when the buffer
 * contains the complete window corner; partial corner intersections stay square rather than
 * rounding internal seams. */
static struct fx_corner_radii corners_in(struct wlr_box crop, struct wlr_box clip,
					 struct fx_corner_radii r) {
	bool left = crop.x == clip.x, top = crop.y == clip.y;
	bool right = crop.x + crop.width == clip.x + clip.width;
	bool bottom = crop.y + crop.height == clip.y + clip.height;
	const int fits = min_int(crop.width, crop.height);
	return corner_radii_new(left && top && fits >= r.top_left ? r.top_left : 0,
				right && top && fits >= r.top_right ? r.top_right : 0,
				right && bottom && fits >= r.bottom_right ? r.bottom_right : 0,
				left && bottom && fits >= r.bottom_left ? r.bottom_left : 0);
}

/* From a whole buffer at this place to the part of it that the clip and the limits leave. */
static void cut_buffer(struct buffer_effects *effects, const struct shale_whole_buffer *whole,
		       const pixman_region32_t *opaque_part, struct wlr_box crop,
		       const struct wlr_box *limits) {
	struct wlr_scene_buffer *buffer = effects->buffer;
	const struct wlr_box bounds = {.width = whole->box.width, .height = whole->box.height};
	struct wlr_fbox source = whole->source;
	if (wlr_fbox_empty(&source)) {
		source = (struct wlr_fbox){0, 0, buffer->buffer->width, buffer->buffer->height};
	}
	const struct wlr_box all = crop;
	const struct fx_corner_radii corners = corners_in(crop, effects->clip, whole->corners);
	effects->corners = whole->corners;
	bool shows = limits == NULL || wlr_box_intersection(&crop, &all, limits);
	effects->limited = !shows || !wlr_box_equal(&crop, &all);
	if (effects->limited) {
		effects->whole = (struct shale_whole_buffer){
		    .box = {whole->box.x + all.x, whole->box.y + all.y, all.width, all.height},
		    .source = crop_source(buffer, source, bounds, all),
		    .corners = corners,
		};
	}
	if (!shows) {
		effects->hidden = buffer->node.enabled;
		wlr_scene_node_set_enabled(&buffer->node, false);
		return;
	}
	effects->original_box = whole->box;
	effects->source = whole->source;
	effects->crop = crop;
	pixman_region32_copy(&effects->opaque, opaque_part);
	wlr_scene_node_set_position(&buffer->node, whole->box.x + crop.x, whole->box.y + crop.y);
	wlr_scene_buffer_set_dest_size(buffer, crop.width, crop.height);
	/* A fully contained buffer needs only corner radii, not a source crop.
	 * Preserve the helper's native source/destination state so ordinary
	 * commits and effect refreshes don't toggle it and damage the buffer.
	 */
	const struct wlr_fbox part = wlr_box_equal(&crop, &bounds)
					 ? whole->source
					 : crop_source(buffer, source, bounds, crop);
	wlr_scene_buffer_set_source_box(buffer, &part);
	pixman_region32_t opaque;
	pixman_region32_init(&opaque);
	pixman_region32_copy(&opaque, &effects->opaque);
	crop_region(&opaque, &crop);
	fx_buffer_set_opaque(buffer, &opaque);
	pixman_region32_fini(&opaque);
	wlr_scene_buffer_set_corner_radii(buffer, corners);
	fx_buffer_set_outside(buffer, (struct fx_sides){crop.x - all.x, crop.y - all.y,
							all.x + all.width - crop.x - crop.width,
							all.y + all.height - crop.y - crop.height});
	/* Even without a source crop, restore the pre-clip corner selection. */
	effects->cropped = true;
}

/* NOLINTNEXTLINE(bugprone-easily-swappable-parameters) */
void shale_scene_buffer_set_corner_clip(struct wlr_scene_buffer *buffer, const struct wlr_box *clip,
					const struct wlr_box *limits,
					struct fx_corner_radii corners) {
	struct buffer_effects *effects = get_effects(buffer);
	shale_scene_buffer_restore_clip(buffer);
	effects->clip = clip ? *clip : (struct wlr_box){0};
	if (wlr_box_empty(&effects->clip) || buffer->buffer == NULL) {
		wlr_scene_buffer_set_corner_radii(buffer, corners);
		return;
	}
	int width = buffer->dst_width, height = buffer->dst_height;
	if (width == 0 || height == 0) {
		width = buffer->buffer->width;
		height = buffer->buffer->height;
		if (buffer->transform & WL_OUTPUT_TRANSFORM_90) {
			int swap = width;
			width = height;
			height = swap;
		}
	}
	struct wlr_box bounds = {.width = width, .height = height}, crop;
	if (!wlr_box_intersection(&crop, &bounds, &effects->clip)) {
		effects->hidden = buffer->node.enabled;
		wlr_scene_node_set_enabled(&buffer->node, false);
		return;
	}
	cut_buffer(
	    effects,
	    &(struct shale_whole_buffer){.box = {buffer->node.x, buffer->node.y, width, height},
					 .source = buffer->src_box,
					 .corners = corners},
	    fx_buffer_opaque(buffer), crop, limits);
}

void shale_scene_buffer_place(struct wlr_scene_buffer *buffer,
			      const struct shale_whole_buffer *whole,
			      const pixman_region32_t *opaque, const struct wlr_box *clip,
			      const struct wlr_box *limits) {
	struct buffer_effects *effects = get_effects(buffer);
	const struct wlr_box bounds = {.width = whole->box.width, .height = whole->box.height};
	struct wlr_box crop;
	if (effects->cropped && buffer->buffer != NULL &&
	    wlr_box_intersection(&crop, &bounds, clip)) {
		effects->clip = *clip;
		effects->cropped = false;
		cut_buffer(effects, whole, opaque, crop, limits);
		return;
	}
	shale_scene_buffer_restore_clip(buffer);
	wlr_scene_buffer_set_source_box(buffer, &whole->source);
	wlr_scene_node_set_position(&buffer->node, whole->box.x, whole->box.y);
	wlr_scene_buffer_set_dest_size(buffer, whole->box.width, whole->box.height);
	fx_buffer_set_opaque(buffer, opaque);
	shale_scene_buffer_set_corner_clip(buffer, clip, limits, whole->corners);
}

/* wlroots writes new content of a shm client into the texture that is there, unless somebody else
 * holds the buffer: then each frame gets a new texture. A card shows the content of now, so its
 * hold does not count, as that of the window itself. */
void shale_scene_buffer_share_texture(struct wlr_scene_buffer *copy, bool share) {
	struct wlr_client_buffer *client =
	    copy->buffer != NULL ? wlr_client_buffer_get(copy->buffer) : NULL;
	/* wlroots takes back a mark from a single-pixel buffer that it never marked. */
	if (client != NULL && !copy->WLR_PRIVATE.is_single_pixel_buffer) {
		client->WLR_PRIVATE.n_ignore_locks += share ? 1 : -1;
	}
}
