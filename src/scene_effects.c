/* Shale-owned effects; no extensions to SceneFX structs or renderer code. */
#include <math.h>
#include <stdlib.h>
#include <wlr/types/wlr_alpha_modifier_v1.h>
#include <wlr/types/wlr_compositor.h>
#include <wlr/types/wlr_output.h>
#include <wlr/util/transform.h>
#include "shale.h"

struct buffer_effects {
	struct wlr_addon addon;
	struct wl_listener commit;
	struct wlr_scene_buffer *buffer;
	float opacity;
	struct wlr_box clip, original_box, crop;
	struct wlr_fbox source;
	struct fx_corner_radii corners;
	pixman_region32_t opaque;
	bool cropped, hidden;
};

static void effects_destroy(struct wlr_addon *addon) {
	struct buffer_effects *effects = wl_container_of(addon, effects, addon);
	wl_list_remove(&effects->commit.link);
	pixman_region32_fini(&effects->opaque);
	wlr_addon_finish(addon);
	free(effects);
}

static const struct wlr_addon_interface effects_impl = {
    .name = "shale-buffer-effects",
    .destroy = effects_destroy,
};

static void update_opacity(struct buffer_effects *effects) {
	float client_alpha = 1.0f;
	struct wlr_scene_surface *surface =
	    wlr_scene_surface_try_from_buffer(effects->buffer);
	if (surface != NULL) {
		const struct wlr_alpha_modifier_surface_v1_state *alpha =
		    wlr_alpha_modifier_v1_get_surface_state(surface->surface);
		if (alpha != NULL) {
			client_alpha = (float)alpha->multiplier;
		}
	}
	wlr_scene_buffer_set_opacity(effects->buffer,
				     effects->opacity * client_alpha);
}

static void effects_committed(struct wl_listener *listener, void *data) {
	(void)data;
	struct buffer_effects *effects =
	    wl_container_of(listener, effects, commit);
	/* The wlroots scene helper has just replaced source/destination state.
	 */
	effects->cropped = false;
	if (effects->hidden) {
		wlr_scene_node_set_enabled(&effects->buffer->node, true);
		effects->hidden = false;
	}
	update_opacity(effects);
}

static struct buffer_effects *get_effects(struct wlr_scene_buffer *buffer) {
	struct wlr_addon *addon =
	    wlr_addon_find(&buffer->node.addons, NULL, &effects_impl);
	if (addon != NULL) {
		struct buffer_effects *effects =
		    wl_container_of(addon, effects, addon);
		return effects;
	}
	struct buffer_effects *effects = shale_xcalloc(1, sizeof(*effects));
	effects->buffer = buffer;
	effects->opacity = 1.0f;
	pixman_region32_init(&effects->opaque);
	wl_list_init(&effects->commit.link);
	/* The buffer addon owns this state and removes its surface listener. */
	wlr_addon_init(&effects->addon, &buffer->node.addons, NULL,
		       &effects_impl);
	struct wlr_scene_surface *surface =
	    wlr_scene_surface_try_from_buffer(buffer);
	if (surface != NULL) {
		effects->commit.notify = effects_committed;
		wl_signal_add(&surface->surface->events.commit,
			      &effects->commit);
	}
	return effects;
}

void shale_scene_buffer_set_opacity(struct wlr_scene_buffer *buffer,
				    float opacity) {
	struct buffer_effects *effects = get_effects(buffer);
	effects->opacity = opacity;
	update_opacity(effects);
}

struct wlr_box
shale_scene_buffer_get_corner_clip(struct wlr_scene_buffer *buffer) {
	return get_effects(buffer)->clip;
}

void shale_scene_buffer_unclip_point(struct wlr_scene_buffer *buffer,
				     struct shale_dpoint *point) {
	struct buffer_effects *effects = get_effects(buffer);
	if (effects->cropped) {
		point->x += effects->crop.x;
		point->y += effects->crop.y;
	}
}

void shale_scene_buffer_restore_clip(struct wlr_scene_buffer *buffer) {
	struct buffer_effects *effects = get_effects(buffer);
	if (effects->hidden) {
		wlr_scene_node_set_enabled(&buffer->node, true);
		effects->hidden = false;
	}
	if (!effects->cropped) {
		return;
	}
	wlr_scene_node_set_position(&buffer->node, effects->original_box.x,
				    effects->original_box.y);
	wlr_scene_buffer_set_dest_size(buffer, effects->original_box.width,
				       effects->original_box.height);
	wlr_scene_buffer_set_source_box(buffer, &effects->source);
	wlr_scene_buffer_set_opaque_region(buffer, &effects->opaque);
	wlr_scene_buffer_set_corner_radii(buffer, effects->corners);
	effects->cropped = false;
}

void shale_scene_buffer_set_corner_clip(struct wlr_scene_buffer *buffer,
					const struct wlr_box *clip) {
	struct buffer_effects *effects = get_effects(buffer);
	shale_scene_buffer_restore_clip(buffer);
	effects->clip = clip ? *clip : (struct wlr_box){0};
	if (wlr_box_empty(&effects->clip) || buffer->buffer == NULL) {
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
	/* A fully contained buffer needs only corner radii, not a source crop.
	 * Preserve the helper's native source/destination state so ordinary
	 * commits and effect refreshes don't toggle it and damage the buffer.
	 */
	bool needs_crop = !wlr_box_equal(&crop, &bounds);
	effects->original_box =
	    (struct wlr_box){buffer->node.x, buffer->node.y, width, height};
	effects->source = buffer->src_box;
	effects->corners = buffer->corners;
	effects->crop = crop;
	pixman_region32_copy(&effects->opaque, &buffer->opaque_region);
	struct wlr_fbox source = buffer->src_box;
	if (wlr_fbox_empty(&source)) {
		source = (struct wlr_fbox){0, 0, buffer->buffer->width,
					   buffer->buffer->height};
	}
	struct wlr_fbox normalized = {
	    (double)crop.x / width, (double)crop.y / height,
	    (double)crop.width / width, (double)crop.height / height};
	wlr_fbox_transform(&normalized, &normalized,
			   wlr_output_transform_invert(buffer->transform), 1,
			   1);
	struct wlr_fbox cropped_source = {
	    source.x + normalized.x * source.width,
	    source.y + normalized.y * source.height,
	    normalized.width * source.width, normalized.height * source.height};
	wlr_scene_node_set_position(&buffer->node, buffer->node.x + crop.x,
				    buffer->node.y + crop.y);
	wlr_scene_buffer_set_dest_size(buffer, crop.width, crop.height);
	if (needs_crop) {
		wlr_scene_buffer_set_source_box(buffer, &cropped_source);
	}
	pixman_region32_t opaque;
	pixman_region32_init(&opaque);
	pixman_region32_intersect_rect(&opaque, &effects->opaque, crop.x,
				       crop.y, crop.width, crop.height);
	pixman_region32_translate(&opaque, -crop.x, -crop.y);
	wlr_scene_buffer_set_opaque_region(buffer, &opaque);
	pixman_region32_fini(&opaque);
	/* Upstream rounds buffers, not arbitrary shared boundaries. Only round
	 * a corner when the buffer contains the complete window corner; partial
	 * corner intersections stay square rather than rounding internal seams.
	 */
	const struct wlr_box *bounds_clip = &effects->clip;
	bool left = crop.x == bounds_clip->x, top = crop.y == bounds_clip->y;
	bool right = crop.x + crop.width == bounds_clip->x + bounds_clip->width;
	bool bottom =
	    crop.y + crop.height == bounds_clip->y + bounds_clip->height;
	wlr_scene_buffer_set_corner_radii(
	    buffer,
	    corner_radii_new(
		left && top && crop.width >= effects->corners.top_left &&
			crop.height >= effects->corners.top_left
		    ? effects->corners.top_left
		    : 0,
		right && top && crop.width >= effects->corners.top_right &&
			crop.height >= effects->corners.top_right
		    ? effects->corners.top_right
		    : 0,
		right && bottom &&
			crop.width >= effects->corners.bottom_right &&
			crop.height >= effects->corners.bottom_right
		    ? effects->corners.bottom_right
		    : 0,
		left && bottom && crop.width >= effects->corners.bottom_left &&
			crop.height >= effects->corners.bottom_left
		    ? effects->corners.bottom_left
		    : 0));
	/* Even without a source crop, restore the pre-clip corner selection. */
	effects->cropped = true;
}
