// SPDX-License-Identifier: BSD-2-Clause
/* The last pass of a monitor. The zoom shows a part of the picture larger, the tilt turns all of
 * it a little, for a tube that stands crooked, and HDR makes another signal of it (hdr.c). The
 * scene is drawn as always, into a picture of our own, and that one fills the frame. The cursor is
 * part of the picture, so it stays at the place that it points at. A client that takes a picture
 * and a mirror get the one before the turn and before HDR. */
#include <math.h>
#include <stdlib.h>
#include <wlr/interfaces/wlr_output.h>
#include <wlr/render/pass.h>
#include <wlr/render/swapchain.h>
#include <wlr/render/wlr_renderer.h>
#include <wlr/render/wlr_texture.h>
#include <wlr/util/transform.h>

#include "render/fx/scene.h"
#include "shale.h"

void shale_last_pass_update(struct shale_output *output) {
	struct wlr_output *wo = output->wlr_output;
	bool zooms = shale_zoom_shows(output);
	bool holds = zooms || output->tilt != 0 ||
		     (output->hdr && (!output->hdr_bits || shale_hdr_night_light(output) != NULL));
	/* The frame that leaves HDR is one of the last pass too. */
	bool on = holds || output->hdr || wo->image_description != NULL;
	if (on != output->last_pass) {
		output->last_pass = on;
		wlr_output_lock_software_cursors(wo, on);
	}
	if (holds != output->last_pass_holds) {
		output->last_pass_holds = holds;
		wlr_output_lock_attach_render(wo, holds); /* no window goes around the pass */
	}
	if (!on) {
		wlr_swapchain_destroy(output->last_pass_swapchain);
		output->last_pass_swapchain = NULL;
	}
	if (!zooms || (output->tilt == 0 && !output->hdr)) {
		wlr_swapchain_destroy(output->straight_swapchain);
		output->straight_swapchain = NULL;
	}
	if (!output->hdr) {
		wlr_swapchain_destroy(output->hdr_swapchain);
		output->hdr_swapchain = NULL;
	}
	wlr_output_update_needs_frame(wo);
}

void shale_tilt_configure(struct shale_output *output) {
	const char *value =
	    output->monitor != 0
		? shale_config_get_for_monitor(output->server, output->monitor, "tilt")
		: NULL;
	double tilt = value != NULL ? strtod(value, NULL) : 0;
	if (tilt == output->tilt) {
		return;
	}
	if (fx_get_renderer(output->wlr_output->renderer) == NULL) {
		shale_log_error("monitor %s: tilt needs the GLES2 renderer",
				output->wlr_output->name);
		return;
	}
	output->tilt = tilt;
	shale_output_redraw(output); /* the buffers of the monitor have the old angle */
	shale_last_pass_update(output);
}

/* A point turned clockwise around the middle of a box at 0, 0. */
static struct shale_dpoint turn(struct shale_dpoint at, struct shale_dpoint size, double degrees) {
	double angle = degrees * M_PI / 180, x = at.x - size.x / 2, y = at.y - size.y / 2;
	return (struct shale_dpoint){size.x / 2 + x * cos(angle) - y * sin(angle),
				     size.y / 2 + x * sin(angle) + y * cos(angle)};
}

bool shale_tilt_point(const struct shale_output *output, struct shale_dpoint *at) {
	if (output->tilt == 0) {
		return true;
	}
	int width, height;
	wlr_output_transformed_resolution(output->wlr_output, &width, &height);
	double scale = output->wlr_output->scale;
	struct shale_dpoint size = {width / scale, height / scale};
	*at = turn(*at, size, -output->tilt);
	return at->x >= 0 && at->y >= 0 && at->x < size.x && at->y < size.y;
}

/* Clockwise in the buffer: a flipped monitor shows it the other way around. */
static double buffer_tilt(const struct shale_output *output) {
	bool flipped = (output->wlr_output->transform & WL_OUTPUT_TRANSFORM_FLIPPED) != 0;
	return flipped ? -output->tilt : output->tilt;
}

/* All pixels of the turned picture that this region of the straight one changes. */
static void turn_region(pixman_region32_t *turned, const pixman_region32_t *region,
			const struct wlr_buffer *frame, double degrees) {
	struct shale_dpoint size = {frame->width, frame->height};
	int count;
	const pixman_box32_t *rects = pixman_region32_rectangles(region, &count);
	for (int i = 0; i < count; i++) {
		const pixman_box32_t *r = &rects[i];
		const struct shale_dpoint corners[] = {
		    turn((struct shale_dpoint){r->x1, r->y1}, size, degrees),
		    turn((struct shale_dpoint){r->x2, r->y1}, size, degrees),
		    turn((struct shale_dpoint){r->x1, r->y2}, size, degrees),
		    turn((struct shale_dpoint){r->x2, r->y2}, size, degrees),
		};
		double x1 = INFINITY, y1 = INFINITY, x2 = -INFINITY, y2 = -INFINITY;
		for (int k = 0; k < 4; k++) {
			x1 = fmin(x1, corners[k].x);
			y1 = fmin(y1, corners[k].y);
			x2 = fmax(x2, corners[k].x);
			y2 = fmax(y2, corners[k].y);
		}
		/* The filter carries a pixel half its size further. */
		int left = (int)floor(x1) - 1, top = (int)floor(y1) - 1;
		pixman_region32_union_rect(turned, turned, left, top,
					   (unsigned)((int)ceil(x2) + 1 - left),
					   (unsigned)((int)ceil(y2) + 1 - top));
	}
	pixman_region32_intersect_rect(turned, turned, 0, 0, (unsigned)frame->width,
				       (unsigned)frame->height);
}

/* The parts of all pictures that are on this glass, and black where the layout has a gap. Each
 * texture stays until the pass is done. */
static void draw_tiles(struct shale_output *output, struct wlr_render_pass *pass,
		       const struct wlr_buffer *frame, struct wl_array *textures) {
	wlr_render_pass_add_rect(pass, &(struct wlr_render_rect_options){
					   .box = {0, 0, frame->width, frame->height},
					   .color = {0, 0, 0, 1},
					   .blend_mode = WLR_RENDER_BLEND_MODE_NONE,
				       });
	struct shale_output *source;
	wl_list_for_each(source, &output->server->outputs, link) {
		struct shale_zoom_tile tile;
		if (source->zoom_picture == NULL || !shale_zoom_find_tile(output, source, &tile)) {
			continue;
		}
		struct wlr_texture *texture =
		    wlr_texture_from_buffer(output->wlr_output->renderer, source->zoom_picture);
		struct wlr_texture **kept = texture != NULL
						? (struct wlr_texture **)wl_array_add(
						      textures, sizeof(struct wlr_texture *))
						: NULL;
		if (kept == NULL) {
			wlr_texture_destroy(texture);
			continue;
		}
		*kept = texture;
		wlr_render_pass_add_texture(
		    pass, &(struct wlr_render_texture_options){
			      .texture = texture,
			      .src_box = tile.src,
			      .dst_box = tile.dst,
			      .transform = wlr_output_transform_compose(
				  wlr_output_transform_invert(source->wlr_output->transform),
				  output->wlr_output->transform),
			      .filter_mode = WLR_SCALE_FILTER_BILINEAR,
			      .blend_mode = WLR_RENDER_BLEND_MODE_NONE,
			  });
	}
}

static bool draw(struct shale_output *output, const struct wlr_output_state *state,
		 struct wlr_buffer *frame, uint64_t point, const pixman_region32_t *finished) {
	struct wlr_output *wo = output->wlr_output;
	struct wlr_texture *texture = wlr_texture_from_buffer(wo->renderer, state->buffer);
	if (texture == NULL) {
		return false;
	}
	struct wlr_buffer_pass_options options = {
	    .signal_timeline = output->scene_output->WLR_PRIVATE.in_timeline,
	    .signal_point = point,
	};
	struct wlr_render_pass *pass =
	    wlr_renderer_begin_buffer_pass(wo->renderer, frame, &options);
	struct wl_array textures;
	wl_array_init(&textures);
	if (pass != NULL && finished == NULL) {
		draw_tiles(output, pass, frame, &textures);
	} else if (pass != NULL &&
		   /* Without our shaders the picture stays straight. */
		   !fx_pass_add_finished(pass, texture, finished, buffer_tilt(output), output->hdr,
					 output->hdr ? shale_hdr_night_light(output) : NULL)) {
		wlr_render_pass_add_texture(pass,
					    &(struct wlr_render_texture_options){
						.texture = texture,
						.dst_box = {0, 0, frame->width, frame->height},
						.filter_mode = WLR_SCALE_FILTER_BILINEAR,
						.blend_mode = WLR_RENDER_BLEND_MODE_NONE,
					    });
	}
	bool ok = pass != NULL && wlr_render_pass_submit(pass);
	struct wlr_texture **used;
	wl_array_for_each(used, &textures) {
		wlr_texture_destroy(*used);
	}
	wl_array_release(&textures);
	wlr_texture_destroy(texture);
	return ok;
}

/* Draws the picture in the state larger, or turned and as HDR, and gives the state that instead. */
static bool redraw(struct shale_output *output, struct wlr_output_state *state,
		   struct wlr_swapchain *target, bool finishes) {
	struct wlr_scene_output *so = output->scene_output;
	struct wlr_buffer *frame = wlr_swapchain_acquire(target);
	if (frame == NULL) {
		return false;
	}
	pixman_region32_t changed, stale;
	pixman_region32_init(&changed);
	pixman_region32_init(&stale);
	if (finishes) {
		if (output->tilt != 0) {
			turn_region(&changed, &state->damage, frame, buffer_tilt(output));
		} else {
			pixman_region32_copy(&changed, &state->damage);
		}
		wlr_damage_ring_add(&output->tilt_ring, &changed);
		wlr_damage_ring_rotate_buffer(&output->tilt_ring, frame, &stale);
	} else {
		/* Another part is all new. The same one has only the changes of the scene: a client
		 * that waits for a change asks for a frame, and with more it would never end. */
		pixman_region32_union_rect(&changed, &changed, 0, 0, (unsigned)frame->width,
					   (unsigned)frame->height);
		if (!shale_zoom_is_new(output)) {
			pixman_region32_t part;
			pixman_region32_init(&part);
			pixman_region32_copy(&part, &state->damage);
			shale_zoom_region(output, output, &part);
			pixman_region32_union(&part, &part, &output->zoom_news);
			pixman_region32_intersect(&changed, &changed, &part);
			pixman_region32_fini(&part);
		}
	}
	struct wlr_drm_syncobj_timeline *timeline = so->WLR_PRIVATE.in_timeline;
	uint64_t point = timeline != NULL ? ++so->WLR_PRIVATE.in_point : 0;
	bool ok = draw(output, state, frame, point, finishes ? &stale : NULL);
	if (ok) {
		wlr_output_state_set_buffer(state, frame);
		wlr_output_state_set_damage(state, &changed);
		if (timeline != NULL) {
			wlr_output_state_set_wait_timeline(state, timeline, point);
		}
	} else if (finishes) {
		wlr_damage_ring_add_whole(&output->tilt_ring);
	}
	pixman_region32_fini(&changed);
	pixman_region32_fini(&stale);
	wlr_buffer_unlock(frame);
	return ok;
}

/* A client that takes pictures gets them in the format that it was told, in 8 bit, and light above
 * white is cut there. */
static void copy_for_capture(struct shale_output *output) {
	struct wlr_output *wo = output->wlr_output;
	if (!wlr_output_configure_primary_swapchain(wo, NULL, &wo->swapchain)) {
		return;
	}
	struct wlr_buffer *copy = wlr_swapchain_acquire(wo->swapchain);
	struct wlr_texture *texture = wlr_texture_from_buffer(wo->renderer, output->straight);
	struct wlr_render_pass *pass =
	    copy != NULL && texture != NULL
		? wlr_renderer_begin_buffer_pass(wo->renderer, copy, NULL)
		: NULL;
	bool ok = false;
	if (pass != NULL) {
		wlr_render_pass_add_texture(pass, &(struct wlr_render_texture_options){
						      .texture = texture,
						      .blend_mode = WLR_RENDER_BLEND_MODE_NONE,
						  });
		ok = wlr_render_pass_submit(pass);
	}
	if (texture != NULL) {
		wlr_texture_destroy(texture);
	}
	if (ok) {
		wlr_buffer_unlock(output->straight);
		output->straight = copy;
	} else if (copy != NULL) {
		wlr_buffer_unlock(copy);
	}
}

/* Before the next frame of this monitor: another one shows a part of it now. Its damage stays, so
 * that frame draws the same again. */
static void draw_picture(struct shale_output *output) {
	struct wlr_output *wo = output->wlr_output;
	const struct wlr_drm_format *format = output->hdr ? fx_light_format(wo->renderer) : NULL;
	/* The table of a night light is for its own frame. */
	bool *new_table = &output->scene_output->WLR_PRIVATE.gamma_lut_changed;
	const bool recolors = *new_table;
	*new_table = false;
	struct wlr_output_state state;
	wlr_output_state_init(&state);
	shale_fx_blur_prepare_output(output);
	fx_white = output->hdr ? (float)output->sdr_brightness : FX_WHITE;
	if ((!output->hdr || format != NULL) &&
	    shale_output_match_swapchain(wo, &output->last_pass_swapchain, wo->width, wo->height,
					 format) &&
	    wlr_scene_output_build_state(output->scene_output, &state,
					 &(struct wlr_scene_output_state_options){
					     .swapchain = output->last_pass_swapchain}) &&
	    state.buffer != NULL) {
		shale_zoom_keep_picture(output, state.buffer, &state.damage);
	}
	fx_white = FX_WHITE;
	*new_table = recolors;
	wlr_output_state_finish(&state);
}

static void draw_missing_pictures(struct shale_output *output) {
	struct shale_output *other;
	wl_list_for_each(other, &output->server->outputs, link) {
		struct shale_zoom_tile tile;
		if (other != output && other->zoom_picture == NULL &&
		    shale_zoom_find_tile(output, other, &tile)) {
			draw_picture(other);
		}
	}
}

bool shale_last_pass_commit(struct shale_output *output) {
	struct wlr_output *wo = output->wlr_output;
	if (!wlr_scene_output_needs_frame(output->scene_output)) {
		return true;
	}
	/* In HDR the scene must not give the table of a night light to the kernel. */
	bool *new_table = &output->scene_output->WLR_PRIVATE.gamma_lut_changed;
	bool recolors = output->hdr && *new_table;
	if (recolors) {
		*new_table = false;
		shale_last_pass_update(output);
	}
	bool zooms = shale_zoom_shows(output), finishes = output->tilt != 0 || output->hdr;
	if (zooms) {
		draw_missing_pictures(output);
	}
	const struct wlr_drm_format *format = output->hdr ? fx_light_format(wo->renderer) : NULL;
	struct wlr_swapchain **larger = finishes ? &output->straight_swapchain : &wo->swapchain;
	struct wlr_output_state state;
	wlr_output_state_init(&state);
	output->zoom_frame = zooms;
	fx_white = output->hdr ? (float)output->sdr_brightness : FX_WHITE;
	bool switches = shale_hdr_switch(output, &state);
	bool can =
	    (output->hdr ? format != NULL && shale_hdr_make_buffers(output, &state)
			 : wlr_output_configure_primary_swapchain(wo, &state, &wo->swapchain)) &&
	    shale_output_match_swapchain(wo, &output->last_pass_swapchain, wo->width, wo->height,
					 format);
	bool ok =
	    can && wlr_scene_output_build_state(output->scene_output, &state,
						&(struct wlr_scene_output_state_options){
						    .swapchain = output->last_pass_swapchain});
	/* The scene takes the damage of a commit from what waits for one, and with the zoom that
	 * has other places. */
	pixman_region32_t *waits = &output->scene_output->WLR_PRIVATE.pending_commit_damage, before;
	pixman_region32_init(&before);
	pixman_region32_copy(&before, waits);
	if (ok) {
		pixman_region32_subtract(waits, waits, &state.damage);
		pixman_region32_copy(&output->zoom_damage, &state.damage);
	}
	if (ok && zooms) {
		shale_zoom_keep_picture(output, state.buffer, &state.damage);
	}
	/* A window with the signal of the monitor can be the frame as it is. */
	bool drawn = ok && wlr_swapchain_has_buffer(output->last_pass_swapchain, state.buffer);
	if (zooms) {
		ok = ok &&
		     (!finishes ||
		      shale_output_match_swapchain(wo, larger, wo->width, wo->height, format)) &&
		     redraw(output, &state, *larger, false);
	}
	if (ok && finishes && !drawn) {
		wlr_damage_ring_add_whole(&output->tilt_ring);
	} else if (ok && finishes) {
		output->straight = wlr_buffer_lock(state.buffer);
		pixman_region32_copy(&output->straight_damage, &state.damage);
		if (recolors) {
			pixman_region32_union_rect(&state.damage, &state.damage, 0, 0,
						   (unsigned)wo->width, (unsigned)wo->height);
		}
		if (output->hdr && shale_output_is_captured(output)) {
			copy_for_capture(output);
		}
		ok = redraw(output, &state, output->hdr ? output->hdr_swapchain : wo->swapchain,
			    true);
	}
	/* wlroots takes the bits of the cable from the buffer of a change like this one. */
	bool widens = output->hdr && !output->hdr_bits;
	state.allow_reconfiguration |= widens;
	ok = ok && shale_vrr_commit(output, &state);
	output->zoom_frame = false;
	fx_white = FX_WHITE;
	if (!ok) {
		pixman_region32_union(waits, waits, &before);
		*new_table |= recolors;
	} else if (zooms) {
		shale_zoom_shown(output);
	}
	pixman_region32_fini(&before);
	wlr_buffer_unlock(output->straight);
	output->straight = NULL;
	wlr_output_state_finish(&state);
	/* The kernel can be busy for a moment: that is no refusal. */
	if (!ok && output->hdr && (!can || (switches && output->commit_failures > 1))) {
		shale_hdr_refuse(output);
	} else if (ok && (switches || widens)) {
		shale_last_pass_update(output);
	}
	return ok;
}

/* Of all listeners this one comes first: the others get the straight picture. */
static void handle_commit(struct wl_listener *listener, void *data) {
	struct shale_output *output = wl_container_of(listener, output, last_pass_commit);
	struct wlr_output_event_commit *event = data;
	if (event->state->committed & WLR_OUTPUT_STATE_ENABLED) {
		shale_zoom_monitors_changed(output->server);
	}
	if (event->state->allow_reconfiguration) {
		output->hdr_bits =
		    (event->state->committed & WLR_OUTPUT_STATE_BUFFER) &&
		    output->hdr_swapchain != NULL &&
		    wlr_swapchain_has_buffer(output->hdr_swapchain, event->state->buffer);
		if (output->hdr && !output->hdr_bits) {
			shale_last_pass_update(output); /* the next frame has to be ours */
		}
	}
	if (output->straight != NULL) {
		output->straight_state = *event->state;
		output->straight_state.buffer = output->straight;
		output->straight_state.damage = output->straight_damage;
		event->state = &output->straight_state;
	}
}

void shale_last_pass_init(struct shale_output *output) {
	wlr_damage_ring_init(&output->tilt_ring);
	pixman_region32_init(&output->straight_damage);
	pixman_region32_init(&output->zoom_damage);
	pixman_region32_init(&output->zoom_private);
	pixman_region32_init(&output->zoom_news);
	output->last_pass_commit.notify = handle_commit;
	wl_signal_add(&output->wlr_output->events.commit, &output->last_pass_commit);
}

void shale_last_pass_finish(struct shale_output *output) {
	wl_list_remove(&output->last_pass_commit.link);
	wlr_swapchain_destroy(output->last_pass_swapchain);
	wlr_swapchain_destroy(output->straight_swapchain);
	wlr_swapchain_destroy(output->hdr_swapchain);
	wlr_damage_ring_finish(&output->tilt_ring);
	pixman_region32_fini(&output->straight_damage);
	pixman_region32_fini(&output->zoom_damage);
	pixman_region32_fini(&output->zoom_private);
	pixman_region32_fini(&output->zoom_news);
	wlr_buffer_unlock(output->zoom_picture);
	output->zoom_picture = NULL;
}
