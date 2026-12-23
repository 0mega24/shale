// SPDX-License-Identifier: BSD-2-Clause
/* The zoom: a monitor shows a part of itself larger, and the part follows the pointer. The scene is
 * drawn as always, into a picture of our own, and a crop of it fills the frame. The cursor is part
 * of the picture, so it stays at the place that it points at. */
#include <math.h>
#include <string.h>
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
#define ZOOM_EDGE 0.2	  /* of the view: a pointer closer to its edge moves the view */
#define ZOOM_LEAST 1.0001 /* less than a pixel larger */
#define ZOOM_INSIDE 0.05  /* the pointer never comes closer to its edge */

/* The part of the monitor that shows, in its logical pixels. */
static struct wlr_fbox view_of(struct shale_output *output) {
	int width, height;
	wlr_output_transformed_resolution(output->wlr_output, &width, &height);
	double full_width = (double)width / output->wlr_output->scale;
	double full_height = (double)height / output->wlr_output->scale;
	struct wlr_fbox view = {.width = full_width / output->zoom,
				.height = full_height / output->zoom};
	view.x = fmax(0, fmin(output->zoom_x.at, full_width - view.width));
	view.y = fmax(0, fmin(output->zoom_y.at, full_height - view.height));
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

/* Where the start of the view goes along one axis, for a pointer at this place. */
static double keep_inside(double start, double size, double at, double edge) {
	return fmin(at - size * edge, fmax(at - size * (1 - edge), start));
}

static double follow_axis(struct shale_output *output, double start, double size, double at) {
	bool center = strcmp(shale_config_get(output->server, "zoom.follow"), "center") == 0;
	return keep_inside(start, size, at, center ? 0.5 : ZOOM_EDGE);
}

/* The view that the pointer asks for: the one that is, when it is on another monitor. */
static struct wlr_fbox wanted_view(struct shale_output *output) {
	struct wlr_fbox now = view_of(output);
	struct shale_dpoint at;
	if (!pointer_on(output, &at)) {
		return now;
	}
	struct shale_spring x = output->zoom_x, y = output->zoom_y;
	output->zoom_x.at = follow_axis(output, now.x, now.width, at.x);
	output->zoom_y.at = follow_axis(output, now.y, now.height, at.y);
	struct wlr_fbox wanted = view_of(output); /* not over the edge of the monitor */
	output->zoom_x = x;
	output->zoom_y = y;
	return wanted;
}

static void set_view(struct shale_output *output, struct shale_dpoint start) {
	struct wlr_fbox old = view_of(output);
	output->zoom_x.at = start.x;
	output->zoom_y.at = start.y;
	struct wlr_fbox new = view_of(output);
	if (new.x != old.x || new.y != old.y) {
		wlr_output_update_needs_frame(output->wlr_output);
	}
}

static void start_moving(struct shale_output *output) {
	if (!output->zoom_moves) {
		output->zoom_moves = true;
		output->zoom_ms = shale_now_msec();
		shale_animation_kick(output->server);
	}
}

void shale_zoom_follow(struct shale_server *server) {
	int smoothing = shale_config_get_int(server, "zoom.smoothing", 0);
	struct shale_output *output;
	wl_list_for_each(output, &server->outputs, link) {
		if (output->zoom <= 1) {
			continue;
		}
		struct wlr_fbox old = view_of(output), wanted = wanted_view(output);
		if (smoothing == 0) {
			set_view(output, (struct shale_dpoint){wanted.x, wanted.y});
		} else if (wanted.x != old.x || wanted.y != old.y) {
			start_moving(output);
		}
	}
}

/* The next step of the spring. False: it is where the pointer wants it. */
static bool glide(struct shale_output *output, int smoothing, uint32_t ms) {
	struct wlr_fbox old = view_of(output), wanted = wanted_view(output);
	struct shale_spring x = {old.x, output->zoom_x.speed}, y = {old.y, output->zoom_y.speed};
	shale_spring_step(&x, wanted.x, smoothing, ms);
	shale_spring_step(&y, wanted.y, smoothing, ms);
	/* Less than a quarter of a pixel is left, and it would not go further in a frame. */
	double pixel = 0.25 / (output->zoom * output->wlr_output->scale);
	if (fabs(x.at - wanted.x) < pixel && fabs(y.at - wanted.y) < pixel &&
	    fabs(x.speed) * smoothing < pixel && fabs(y.speed) * smoothing < pixel) {
		output->zoom_x.speed = output->zoom_y.speed = 0;
		set_view(output, (struct shale_dpoint){wanted.x, wanted.y});
		return false;
	}
	struct shale_dpoint at;
	if (pointer_on(output, &at)) {
		x.at = keep_inside(x.at, old.width, at.x, ZOOM_INSIDE);
		y.at = keep_inside(y.at, old.height, at.y, ZOOM_INSIDE);
	}
	set_view(output, (struct shale_dpoint){x.at, y.at});
	output->zoom_x.speed = x.speed;
	output->zoom_y.speed = y.speed;
	return true;
}

/* Shows this level. What is under the pointer stays there. */
static void show_level(struct shale_output *output, double level) {
	struct wlr_output *wo = output->wlr_output;
	if (level == output->zoom) {
		return;
	}
	bool was_on = output->zoom > 1, on = level > 1;
	struct wlr_fbox old = view_of(output);
	struct shale_dpoint at;
	if (!pointer_on(output, &at)) {
		at = (struct shale_dpoint){old.x + old.width / 2, old.y + old.height / 2};
	}
	output->zoom_x.at = at.x - (at.x - old.x) * output->zoom / level;
	output->zoom_y.at = at.y - (at.y - old.y) * output->zoom / level;
	output->zoom = level;
	if (was_on != on) {
		wlr_output_lock_attach_render(wo, on); /* a window on the monitor has no crop */
		wlr_output_lock_software_cursors(wo, on);
	}
	if (!on) {
		wlr_swapchain_destroy(output->zoom_swapchain);
		output->zoom_swapchain = NULL;
		output->zoom_x.speed = output->zoom_y.speed = 0;
		/* The buffers of the monitor have the large picture. */
		shale_output_redraw(output);
	}
	wlr_output_update_needs_frame(wo);
}

static bool step_output(struct shale_output *output, uint32_t now) {
	struct shale_server *server = output->server;
	uint32_t ms = now - output->zoom_ms;
	output->zoom_ms = now;
	bool runs = shale_ramp_runs(&output->zoom_ramp, now);
	/* A move can go past its ends on its way. The zoom stays on until the end of the move, and
	 * is above zoom.max only on the way down from there. */
	double most =
	    fmax(shale_config_get_double(server, "zoom.max", 1), exp(output->zoom_ramp.from));
	double level = exp(shale_ramp_at(&output->zoom_ramp, now));
	show_level(output, runs ? fmax(ZOOM_LEAST, fmin(level, most)) : output->zoom_to);
	if (output->zoom <= 1) {
		return runs;
	}
	int smoothing = shale_config_get_int(server, "zoom.smoothing", 0);
	if (smoothing > 0) {
		return glide(output, smoothing, ms) || runs;
	}
	if (strcmp(shale_config_get(server, "zoom.follow"), "center") == 0) {
		struct wlr_fbox wanted = wanted_view(output);
		set_view(output, (struct shale_dpoint){wanted.x, wanted.y});
	}
	return runs;
}

bool shale_zoom_tick(struct shale_server *server, uint32_t now) {
	bool any = false;
	struct shale_output *output;
	wl_list_for_each(output, &server->outputs, link) {
		output->zoom_moves = output->zoom_moves && step_output(output, now);
		any |= output->zoom_moves;
	}
	return any;
}

static void set_level(struct shale_output *output, double level, int duration_ms) {
	struct shale_server *server = output->server;
	if (level == output->zoom_to && (duration_ms > 0 || !output->zoom_moves)) {
		return; /* it is there, or on its way */
	}
	struct shale_curve curve = {.kind = SHALE_CURVE_EASE_OUT_SMOOTHSTEP};
	shale_curve_parse(shale_config_get(server, "zoom.curve"), &curve);
	uint32_t now = shale_now_msec();
	if (!shale_ramp_runs(&output->zoom_ramp, now)) {
		output->zoom_ramp = (struct shale_ramp){.to = log(output->zoom)};
	}
	shale_ramp_turn(&output->zoom_ramp, log(level), now, (uint32_t)duration_ms, curve);
	if (level != output->zoom_to) {
		output->zoom_to = level;
		shale_events_mark(server, SHALE_EVENTS_MONITORS);
	}
	start_moving(output);
	if (duration_ms == 0) {
		output->zoom_moves = step_output(output, now);
	}
}

static int duration(struct shale_output *output) {
	return shale_config_get_int(output->server, "zoom.duration_ms", 0);
}

const char *shale_zoom_set(struct shale_output *output, double level) {
	double max = shale_config_get_double(output->server, "zoom.max", 1);
	if (level > 1 && output->server->session_locked) {
		return "the session is locked";
	}
	if (level > max) {
		return max > 1 ? "more than zoom.max" : "the zoom is off: set zoom.max";
	}
	set_level(output, level, duration(output));
	return NULL;
}

const char *shale_zoom_step(struct shale_output *output, int steps) {
	double max = shale_config_get_double(output->server, "zoom.max", 1);
	double level = output->zoom_to + steps * ZOOM_STEP;
	return shale_zoom_set(output, fmax(1, max > 1 ? fmin(level, max) : level));
}

void shale_zoom_off(struct shale_output *output) { set_level(output, 1, 0); }

void shale_zoom_configure(struct shale_server *server) {
	double max = shale_config_get_double(server, "zoom.max", 1);
	struct shale_output *output;
	wl_list_for_each(output, &server->outputs, link) {
		set_level(output, fmin(output->zoom_to, max), duration(output));
	}
	shale_zoom_follow(server);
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
