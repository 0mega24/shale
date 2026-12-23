// SPDX-License-Identifier: BSD-2-Clause
/* The zoom: a monitor shows a part of itself larger, and the part follows the pointer. The scene is
 * drawn as always, into a picture of our own, and a crop of it fills the frame. The cursor is part
 * of the picture, so it stays at the place that it points at. */
#include <math.h>
#include <wlr/interfaces/wlr_output.h>
#include <wlr/render/pass.h>
#include <wlr/render/swapchain.h>
#include <wlr/render/wlr_renderer.h>
#include <wlr/render/wlr_texture.h>
#include <wlr/types/wlr_cursor.h>
#include <wlr/util/region.h>
#include <wlr/util/transform.h>

#include "shale.h"

#define ZOOM_STEP 0.5
#define ZOOM_EDGE 0.2 /* of the view: a pointer closer to its edge moves the view */

/* The part of the monitor that shows, in its logical pixels. */
static struct wlr_fbox view_of(struct shale_output *output) {
	int width, height;
	wlr_output_transformed_resolution(output->wlr_output, &width, &height);
	double full_width = (double)width / output->wlr_output->scale;
	double full_height = (double)height / output->wlr_output->scale;
	struct wlr_fbox view = {.width = full_width / output->zoom,
				.height = full_height / output->zoom};
	view.x = fmax(0, fmin(output->zoom_corner.x, full_width - view.width));
	view.y = fmax(0, fmin(output->zoom_corner.y, full_height - view.height));
	return view;
}

/* The same part in the buffer of the monitor. */
static struct wlr_fbox crop_of(struct shale_output *output) {
	struct wlr_output *wo = output->wlr_output;
	struct wlr_fbox crop = view_of(output);
	int width, height;
	wlr_output_transformed_resolution(wo, &width, &height);
	crop.x *= wo->scale;
	crop.y *= wo->scale;
	crop.width *= wo->scale;
	crop.height *= wo->scale;
	wlr_fbox_transform(&crop, &crop, wlr_output_transform_invert(wo->transform), width, height);
	return crop;
}

/* The pointer in the logical pixels of the monitor, or false when it is on another one. */
static bool pointer_on(struct shale_output *output, struct shale_dpoint *at) {
	struct wlr_box box;
	wlr_output_layout_get_box(output->server->output_layout, output->wlr_output, &box);
	at->x = output->server->cursor->x - box.x;
	at->y = output->server->cursor->y - box.y;
	return at->x >= 0 && at->y >= 0 && at->x < box.width && at->y < box.height;
}

static double follow_axis(double start, double size, double at) {
	double edge = size * ZOOM_EDGE;
	return fmin(at - edge, fmax(at - size + edge, start));
}

void shale_zoom_follow(struct shale_server *server) {
	struct shale_output *output;
	wl_list_for_each(output, &server->outputs, link) {
		struct shale_dpoint at;
		if (output->zoom <= 1 || !pointer_on(output, &at)) {
			continue;
		}
		struct wlr_fbox old = view_of(output);
		output->zoom_corner.x = follow_axis(old.x, old.width, at.x);
		output->zoom_corner.y = follow_axis(old.y, old.height, at.y);
		struct wlr_fbox new = view_of(output);
		if (new.x != old.x || new.y != old.y) {
			wlr_output_update_needs_frame(output->wlr_output);
		}
	}
}

static void set_level(struct shale_output *output, double level) {
	struct shale_server *server = output->server;
	struct wlr_output *wo = output->wlr_output;
	if (level == output->zoom) {
		return;
	}
	bool was_on = output->zoom > 1, on = level > 1;
	struct wlr_fbox old = view_of(output);
	/* What is under the pointer stays there. */
	struct shale_dpoint at;
	if (!pointer_on(output, &at)) {
		at = (struct shale_dpoint){old.x + old.width / 2, old.y + old.height / 2};
	}
	output->zoom_corner.x = at.x - (at.x - old.x) * output->zoom / level;
	output->zoom_corner.y = at.y - (at.y - old.y) * output->zoom / level;
	output->zoom = level;
	if (was_on != on) {
		wlr_output_lock_attach_render(wo, on); /* a window on the monitor has no crop */
		wlr_output_lock_software_cursors(wo, on);
	}
	if (!on) {
		wlr_swapchain_destroy(output->zoom_swapchain);
		output->zoom_swapchain = NULL;
		/* The buffers of the monitor have the large picture. */
		shale_output_redraw(output);
	}
	wlr_output_update_needs_frame(wo);
	shale_events_mark(server, SHALE_EVENTS_MONITORS);
}

const char *shale_zoom_set(struct shale_output *output, double level) {
	double max = shale_config_get_double(output->server, "zoom.max", 1);
	if (level > 1 && output->server->session_locked) {
		return "the session is locked";
	}
	if (level > max) {
		return max > 1 ? "more than zoom.max" : "the zoom is off: set zoom.max";
	}
	set_level(output, level);
	return NULL;
}

const char *shale_zoom_step(struct shale_output *output, int steps) {
	double max = shale_config_get_double(output->server, "zoom.max", 1);
	double level = output->zoom + steps * ZOOM_STEP;
	return shale_zoom_set(output, fmax(1, max > 1 ? fmin(level, max) : level));
}

void shale_zoom_off(struct shale_output *output) { set_level(output, 1); }

void shale_zoom_configure(struct shale_server *server) {
	double max = shale_config_get_double(server, "zoom.max", 1);
	struct shale_output *output;
	wl_list_for_each(output, &server->outputs, link) {
		set_level(output, fmin(output->zoom, max));
	}
}

struct shale_dpoint shale_zoom_point(struct shale_output *output, struct shale_dpoint glass) {
	struct wlr_fbox view = view_of(output);
	return (struct shale_dpoint){view.x + glass.x / output->zoom,
				     view.y + glass.y / output->zoom};
}

void shale_zoom_region(struct shale_output *output, pixman_region32_t *region) {
	if (!output->zoom_frame) {
		return;
	}
	struct wlr_fbox crop = crop_of(output);
	wlr_region_scale(region, region, (float)output->zoom);
	pixman_region32_translate(region, -(int)floor(crop.x * output->zoom),
				  -(int)floor(crop.y * output->zoom));
	/* The filter carries a pixel half its size further, and one more for the rounding. */
	wlr_region_expand(region, region, (int)ceil(output->zoom / 2) + 1);
}

/* Draws the crop of the picture in the state, and gives the state that instead. */
static bool enlarge(struct shale_output *output, struct wlr_output_state *state) {
	struct wlr_output *wo = output->wlr_output;
	struct wlr_scene_output *so = output->scene_output;
	struct wlr_drm_syncobj_timeline *timeline = so->WLR_PRIVATE.in_timeline;
	struct wlr_buffer *frame = wlr_swapchain_acquire(wo->swapchain);
	struct wlr_texture *texture = wlr_texture_from_buffer(wo->renderer, state->buffer);
	struct wlr_render_pass *pass = NULL;
	if (frame != NULL && texture != NULL) {
		struct wlr_buffer_pass_options options = {.signal_timeline = timeline};
		if (timeline != NULL) {
			options.signal_point = ++so->WLR_PRIVATE.in_point;
		}
		pass = wlr_renderer_begin_buffer_pass(wo->renderer, frame, &options);
	}
	bool ok = false;
	if (pass != NULL) {
		wlr_render_pass_add_texture(pass,
					    &(struct wlr_render_texture_options){
						.texture = texture,
						.src_box = crop_of(output),
						.dst_box = {0, 0, frame->width, frame->height},
						.filter_mode = WLR_SCALE_FILTER_BILINEAR,
						.blend_mode = WLR_RENDER_BLEND_MODE_NONE,
					    });
		ok = wlr_render_pass_submit(pass);
	}
	if (ok) {
		pixman_region32_t whole;
		pixman_region32_init_rect(&whole, 0, 0, (unsigned)frame->width,
					  (unsigned)frame->height);
		wlr_output_state_set_buffer(state, frame);
		wlr_output_state_set_damage(state, &whole);
		pixman_region32_fini(&whole);
		if (timeline != NULL) {
			wlr_output_state_set_wait_timeline(state, timeline,
							   so->WLR_PRIVATE.in_point);
		}
	}
	if (texture != NULL) {
		wlr_texture_destroy(texture);
	}
	if (frame != NULL) {
		wlr_buffer_unlock(frame);
	}
	return ok;
}

bool shale_zoom_commit(struct shale_output *output) {
	struct wlr_output *wo = output->wlr_output;
	if (!wlr_scene_output_needs_frame(output->scene_output)) {
		return true;
	}
	struct wlr_output_state state;
	wlr_output_state_init(&state);
	bool ok =
	    wlr_output_configure_primary_swapchain(wo, &state, &wo->swapchain) &&
	    shale_output_match_swapchain(wo, &output->zoom_swapchain, wo->width, wo->height) &&
	    wlr_scene_output_build_state(
		output->scene_output, &state,
		&(struct wlr_scene_output_state_options){.swapchain = output->zoom_swapchain}) &&
	    enlarge(output, &state);
	output->zoom_frame = true;
	ok = ok && shale_vrr_commit(output, &state);
	output->zoom_frame = false;
	wlr_output_state_finish(&state);
	return ok;
}
