// SPDX-License-Identifier: BSD-2-Clause
/* The zoom: all monitors together show a part of the desktop larger, and the part follows the
 * pointer. Each monitor draws its scene as always and keeps that picture, and the last pass
 * (last_pass.c) fills each frame from the pictures of the monitors whose desktop it shows. */
#include <math.h>
#include <string.h>
#include <wlr/interfaces/wlr_output.h>
#include <wlr/types/wlr_cursor.h>
#include <wlr/util/region.h>
#include <wlr/util/transform.h>

#include "shale.h"

#define ZOOM_STEP 0.5
#define ZOOM_EDGE 0.2	  /* of the view: a pointer closer to its edge moves the view */
#define ZOOM_LEAST 1.0001 /* less than a pixel larger */
#define ZOOM_INSIDE 0.05  /* the pointer never comes closer to its edge */

static struct wlr_box layout_box(struct shale_server *server) {
	struct wlr_box all;
	wlr_output_layout_get_box(server->output_layout, NULL, &all);
	return all;
}

static struct shale_dpoint pointer_of(const struct shale_server *server) {
	return (struct shale_dpoint){server->cursor->x, server->cursor->y};
}

/* The part of the desktop that shows, when it is to start here: it ends at the edges. */
static struct wlr_fbox view_from(struct shale_server *server, struct shale_dpoint start) {
	const struct wlr_box all = layout_box(server);
	struct wlr_fbox view = {.width = all.width / server->zoom.level,
				.height = all.height / server->zoom.level};
	view.x = all.x + fmax(0, fmin(start.x - all.x, all.width - view.width));
	view.y = all.y + fmax(0, fmin(start.y - all.y, all.height - view.height));
	return view;
}

static struct wlr_fbox view_of(struct shale_server *server) {
	return view_from(server, (struct shale_dpoint){server->zoom.x.at, server->zoom.y.at});
}

/* The monitor in the layout, where a fractional scale leaves a part of a pixel at the end. */
static struct wlr_fbox box_of(const struct shale_output *output) {
	struct wlr_box box;
	int width, height;
	wlr_output_layout_get_box(output->server->output_layout, output->wlr_output, &box);
	wlr_output_transformed_resolution(output->wlr_output, &width, &height);
	return (struct wlr_fbox){box.x, box.y, (double)width / output->wlr_output->scale,
				 (double)height / output->wlr_output->scale};
}

/* What of the desktop is on the glass of this monitor. */
static struct wlr_fbox part_of(struct shale_output *output) {
	const double level = output->server->zoom.level;
	const struct wlr_box all = layout_box(output->server);
	const struct wlr_fbox view = view_of(output->server), box = box_of(output);
	return (struct wlr_fbox){view.x + (box.x - all.x) / level, view.y + (box.y - all.y) / level,
				 box.width / level, box.height / level};
}

bool shale_zoom_shows(const struct shale_output *output) {
	return output->server->zoom.level > 1 && output->scene_output != NULL &&
	       output->mirror_source == NULL &&
	       wlr_output_layout_get(output->server->output_layout, output->wlr_output) != NULL;
}

/* One axis of a tile. The ends are at whole pixels of the frame, and the source follows them. */
struct tile_span {
	int start, end;	 /* in the frame */
	double from, to; /* in the picture */
};

struct tile_axis {
	double part, box; /* where the glass and the other monitor start, in the layout */
	double out, in;	  /* pixels of the frame and of the picture in a pixel of the layout */
	int frame, picture;
};

static struct tile_span cut_axis(struct tile_axis a) {
	const double offset = a.part - a.box;
	struct tile_span span = {
	    .start = (int)lround(fmax(0, fmin(-offset * a.out, a.frame))),
	    .end = (int)lround(fmax(0, fmin((a.picture / a.in - offset) * a.out, a.frame))),
	};
	span.from = fmax(0, fmin((offset + span.start / a.out) * a.in, a.picture));
	span.to = fmax(0, fmin((offset + span.end / a.out) * a.in, a.picture));
	return span;
}

bool shale_zoom_find_tile(struct shale_output *output, struct shale_output *source,
			  struct shale_zoom_tile *tile) {
	struct wlr_output *to = output->wlr_output, *from = source->wlr_output;
	if (!shale_zoom_shows(source) || !from->enabled) {
		return false;
	}
	const struct wlr_fbox part = part_of(output), box = box_of(source);
	const double out = output->server->zoom.level * to->scale;
	int width, height, source_width, source_height;
	wlr_output_transformed_resolution(to, &width, &height);
	wlr_output_transformed_resolution(from, &source_width, &source_height);
	const struct tile_span x =
	    cut_axis((struct tile_axis){part.x, box.x, out, from->scale, width, source_width});
	const struct tile_span y =
	    cut_axis((struct tile_axis){part.y, box.y, out, from->scale, height, source_height});
	if (x.end <= x.start || y.end <= y.start || x.to <= x.from || y.to <= y.from) {
		return false;
	}
	const struct wlr_fbox src = {x.from, y.from, x.to - x.from, y.to - y.from};
	const struct wlr_box dst = {x.start, y.start, x.end - x.start, y.end - y.start};
	tile->src = shale_box_in_buffer(&src, from->transform, source_width, source_height);
	wlr_box_transform(&tile->dst, &dst, wlr_output_transform_invert(to->transform), width,
			  height);
	return true;
}

void shale_zoom_region(struct shale_output *output, struct shale_output *source,
		       pixman_region32_t *region) {
	struct wlr_output *to = output->wlr_output, *from = source->wlr_output;
	struct shale_zoom_tile tile;
	if (!pixman_region32_not_empty(region) || !shale_zoom_find_tile(output, source, &tile)) {
		pixman_region32_clear(region);
		return;
	}
	const struct wlr_fbox part = part_of(output), box = box_of(source);
	const double out = output->server->zoom.level * to->scale, larger = out / from->scale;
	int width, height;
	wlr_region_transform(region, region, from->transform, from->width, from->height);
	wlr_region_scale(region, region, (float)larger);
	pixman_region32_translate(region, (int)ceil((box.x - part.x) * out),
				  (int)ceil((box.y - part.y) * out));
	wlr_output_transformed_resolution(to, &width, &height);
	wlr_region_transform(region, region, wlr_output_transform_invert(to->transform), width,
			     height);
	/* The filter carries a pixel half its size further, and one more for the rounding. */
	wlr_region_expand(region, region, (int)ceil(larger / 2) + 1);
	pixman_region32_intersect_rect(region, region, tile.dst.x, tile.dst.y,
				       (unsigned)tile.dst.width, (unsigned)tile.dst.height);
}

static void redraw_all(struct shale_server *server) {
	struct shale_output *output;
	wl_list_for_each(output, &server->outputs, link) {
		if (shale_zoom_shows(output)) {
			wlr_output_update_needs_frame(output->wlr_output);
		}
	}
}

static void drop_picture(struct shale_output *output) {
	wlr_buffer_unlock(output->zoom_picture);
	output->zoom_picture = NULL;
	output->zoom_shown = (struct wlr_fbox){0};
}

void shale_zoom_renew(struct shale_server *server) {
	struct shale_output *output;
	wl_list_for_each(output, &server->outputs, link) {
		drop_picture(output);
	}
	redraw_all(server);
}

void shale_zoom_keep_picture(struct shale_output *output, struct wlr_buffer *picture,
			     const pixman_region32_t *damage) {
	const bool first = output->zoom_picture == NULL;
	wlr_buffer_unlock(output->zoom_picture);
	output->zoom_picture = wlr_buffer_lock(picture);
	shale_private_find_pixels(output, picture, &output->zoom_private);
	struct shale_output *other;
	wl_list_for_each(other, &output->server->outputs, link) {
		if (other == output || !shale_zoom_shows(other)) {
			continue;
		}
		pixman_region32_t news;
		pixman_region32_init(&news);
		if (first) {
			pixman_region32_union_rect(&news, &news, 0, 0, (unsigned)picture->width,
						   (unsigned)picture->height);
		} else {
			pixman_region32_copy(&news, damage);
		}
		shale_zoom_region(other, output, &news);
		if (pixman_region32_not_empty(&news)) {
			pixman_region32_union(&other->zoom_news, &other->zoom_news, &news);
			wlr_output_update_needs_frame(other->wlr_output);
			wlr_output_schedule_frame(other->wlr_output); /* it can wait for this one */
		}
		pixman_region32_fini(&news);
	}
}

bool shale_zoom_waits(struct shale_output *output) {
	struct shale_output *other;
	struct shale_zoom_tile tile;
	wl_list_for_each(other, &output->server->outputs, link) {
		if (other->zoom_picture == NULL && other->commit_failures == 0 &&
		    shale_zoom_find_tile(output, other, &tile)) {
			return true;
		}
	}
	return false;
}

bool shale_zoom_is_new(struct shale_output *output) {
	const struct wlr_fbox part = part_of(output);
	return !wlr_fbox_equal(&part, &output->zoom_shown);
}

void shale_zoom_shown(struct shale_output *output) {
	output->zoom_shown = part_of(output);
	pixman_region32_clear(&output->zoom_news);
}

/* Where the start of the view goes along one axis, for a pointer at this place. */
static double keep_inside(double start, double size, double at, double edge) {
	return fmin(at - size * edge, fmax(at - size * (1 - edge), start));
}

/* The middle of the monitor that is nearest to the middle of the desktop, or of the primary one of
 * several, as a part of the desktop: the middle itself can be between two monitors. */
static struct shale_dpoint center_of(struct shale_server *server) {
	const struct wlr_box all = layout_box(server);
	struct shale_dpoint center = {0.5, 0.5};
	double nearest = INFINITY;
	struct shale_output *output;
	wl_list_for_each(output, &server->outputs, link) {
		if (!shale_zoom_shows(output)) {
			continue;
		}
		const struct wlr_fbox box = box_of(output);
		const double x = box.x + box.width / 2 - all.x, y = box.y + box.height / 2 - all.y;
		const double way = hypot(x - all.width / 2.0, y - all.height / 2.0);
		if (way < nearest - 1 || (way < nearest + 1 && output->monitor != 0 &&
					  output->monitor == shale_primary_monitor(server))) {
			nearest = way;
			center = (struct shale_dpoint){x / all.width, y / all.height};
		}
	}
	return center;
}

/* How far along the way to `to` this axis comes into the monitor, and out of it again. */
/* NOLINTNEXTLINE(bugprone-easily-swappable-parameters) */
static void clip_way(double from, double to, double start, double size, double *in, double *out) {
	const double way = to - from, last = start + size - 1; /* the last pixel shows a bit */
	if (way == 0) {
		*in = from >= start && from <= last ? *in : INFINITY;
		return;
	}
	*in = fmax(*in, fmin((start - from) / way, (last - from) / way));
	*out = fmin(*out, fmax((start - from) / way, (last - from) / way));
}

/* The view with the pointer on a monitor: where the layout has a gap, it would show nowhere. Each
 * point between there and the place of the pointer without a zoom is possible. */
static struct wlr_fbox leave_gap(struct shale_server *server, struct wlr_fbox view) {
	const struct wlr_box all = layout_box(server);
	const struct shale_dpoint at = pointer_of(server);
	const double level = server->zoom.level;
	const struct shale_dpoint glass = {all.x + (at.x - view.x) * level,
					   all.y + (at.y - view.y) * level};
	double nearest = 1;
	struct shale_output *output;
	wl_list_for_each(output, &server->outputs, link) {
		if (!shale_zoom_shows(output)) {
			continue;
		}
		const struct wlr_fbox box = box_of(output);
		double in = 0, out = 1;
		clip_way(glass.x, at.x, box.x, box.width, &in, &out);
		clip_way(glass.y, at.y, box.y, box.height, &in, &out);
		nearest = in <= out ? fmin(nearest, in) : nearest;
	}
	if (nearest == 0) {
		return view;
	}
	return view_from(server,
			 (struct shale_dpoint){view.x - nearest * (at.x - glass.x) / level,
					       view.y - nearest * (at.y - glass.y) / level});
}

/* The view that the pointer asks for. */
static struct wlr_fbox wanted_view(struct shale_server *server) {
	const struct wlr_fbox now = view_of(server);
	const struct shale_dpoint at = pointer_of(server);
	struct shale_dpoint start = {keep_inside(now.x, now.width, at.x, ZOOM_EDGE),
				     keep_inside(now.y, now.height, at.y, ZOOM_EDGE)};
	if (strcmp(shale_config_get(server, "zoom.follow"), "center") == 0) {
		const struct shale_dpoint center = center_of(server);
		start = (struct shale_dpoint){at.x - center.x * now.width,
					      at.y - center.y * now.height};
	}
	return leave_gap(server, view_from(server, start));
}

static void set_view(struct shale_server *server, struct shale_dpoint start) {
	struct wlr_fbox old = view_of(server);
	server->zoom.x.at = start.x;
	server->zoom.y.at = start.y;
	struct wlr_fbox new = view_of(server);
	if (new.x != old.x || new.y != old.y) {
		redraw_all(server);
	}
}

static void start_moving(struct shale_server *server) {
	if (!server->zoom.moves) {
		server->zoom.moves = true;
		server->zoom.ms = shale_now_msec();
		shale_animation_schedule(server);
	}
}

void shale_zoom_follow(struct shale_server *server) {
	if (server->zoom.level <= 1) {
		return;
	}
	struct wlr_fbox old = view_of(server), wanted = wanted_view(server);
	if (shale_config_get_int(server, "zoom.smoothing", 0) == 0) {
		set_view(server, (struct shale_dpoint){wanted.x, wanted.y});
	} else if (wanted.x != old.x || wanted.y != old.y) {
		start_moving(server);
	}
}

/* A quarter of the smallest pixel. */
static double least_step(const struct shale_server *server) {
	double scale = 1;
	const struct shale_output *output;
	wl_list_for_each(output, &server->outputs, link) {
		scale = fmax(scale, output->wlr_output->scale);
	}
	return 0.25 / (server->zoom.level * scale);
}

/* The next step of the spring. False: it is where the pointer wants it. */
static bool glide(struct shale_server *server, int smoothing, uint32_t ms) {
	struct shale_zoom *zoom = &server->zoom;
	struct wlr_fbox old = view_of(server), wanted = wanted_view(server);
	struct shale_spring x = {old.x, zoom->x.speed}, y = {old.y, zoom->y.speed};
	shale_spring_step(&x, wanted.x, smoothing, ms);
	shale_spring_step(&y, wanted.y, smoothing, ms);
	/* Less than that is left, and it would not go further in a frame. */
	double pixel = least_step(server);
	if (fabs(x.at - wanted.x) < pixel && fabs(y.at - wanted.y) < pixel &&
	    fabs(x.speed) * smoothing < pixel && fabs(y.speed) * smoothing < pixel) {
		zoom->x.speed = zoom->y.speed = 0;
		set_view(server, (struct shale_dpoint){wanted.x, wanted.y});
		return false;
	}
	const struct shale_dpoint at = pointer_of(server);
	x.at = keep_inside(x.at, old.width, at.x, ZOOM_INSIDE);
	y.at = keep_inside(y.at, old.height, at.y, ZOOM_INSIDE);
	set_view(server, (struct shale_dpoint){x.at, y.at});
	zoom->x.speed = x.speed;
	zoom->y.speed = y.speed;
	return true;
}

/* Shows this level. What is under the pointer stays there. */
static void show_level(struct shale_server *server, double level) {
	struct shale_zoom *zoom = &server->zoom;
	if (level == zoom->level) {
		return;
	}
	const struct wlr_fbox old = view_of(server);
	const struct shale_dpoint at = pointer_of(server);
	const double was = zoom->level;
	zoom->level = level;
	const struct wlr_fbox view = leave_gap(
	    server, view_from(server, (struct shale_dpoint){at.x - (at.x - old.x) * was / level,
							    at.y - (at.y - old.y) * was / level}));
	zoom->x.at = view.x;
	zoom->y.at = view.y;
	if (level <= 1) {
		zoom->x.speed = zoom->y.speed = 0;
	}
	struct shale_output *output;
	wl_list_for_each(output, &server->outputs, link) {
		if (level <= 1) {
			drop_picture(output);
			/* The buffers of the monitor have the large picture. */
			shale_output_redraw(output);
		}
		shale_last_pass_update(output);
	}
}

/* False: it is at its end. */
static bool step(struct shale_server *server, uint32_t now) {
	struct shale_zoom *zoom = &server->zoom;
	uint32_t ms = shale_ms_since(zoom->ms, now);
	zoom->ms = now;
	bool runs = shale_ramp_runs(&zoom->ramp, now);
	/* A move can go past its ends on its way. The zoom stays on until the end of the move, and
	 * is above zoom.max only on the way down from there. */
	double most = fmax(shale_config_get_double(server, "zoom.max", 1), exp(zoom->ramp.from));
	double level = exp(shale_ramp_at(&zoom->ramp, now));
	show_level(server, runs ? fmax(ZOOM_LEAST, fmin(level, most)) : zoom->to);
	if (zoom->level <= 1) {
		return runs;
	}
	int smoothing = shale_config_get_int(server, "zoom.smoothing", 0);
	if (smoothing > 0) {
		return glide(server, smoothing, ms) || runs;
	}
	if (strcmp(shale_config_get(server, "zoom.follow"), "center") == 0) {
		struct wlr_fbox wanted = wanted_view(server);
		set_view(server, (struct shale_dpoint){wanted.x, wanted.y});
	}
	return runs;
}

bool shale_zoom_tick(struct shale_server *server, uint32_t now) {
	server->zoom.moves = server->zoom.moves && step(server, now);
	return server->zoom.moves;
}

static void set_level(struct shale_server *server, double level, int duration_ms) {
	struct shale_zoom *zoom = &server->zoom;
	if (level == zoom->to && (duration_ms > 0 || !zoom->moves)) {
		return; /* it is there, or on its way */
	}
	struct shale_curve curve = {.kind = SHALE_CURVE_EASE_OUT_SMOOTHSTEP};
	shale_curve_parse(shale_config_get(server, "zoom.curve"), &curve);
	uint32_t now = shale_now_msec();
	if (!shale_ramp_runs(&zoom->ramp, now)) {
		zoom->ramp = (struct shale_ramp){.to = log(zoom->level)};
	}
	shale_ramp_turn(&zoom->ramp, log(level), now, (uint32_t)duration_ms, curve);
	if (level != zoom->to) {
		zoom->to = level;
		shale_events_changed(server, SHALE_EVENTS_MONITORS);
	}
	start_moving(server);
	if (duration_ms == 0) {
		zoom->moves = step(server, now);
	}
}

static int duration(struct shale_server *server) {
	return shale_config_get_int(server, "zoom.duration_ms", 0);
}

const char *shale_zoom_set(struct shale_server *server, double level) {
	double max = shale_config_get_double(server, "zoom.max", 1);
	if (level > 1 && server->session_locked) {
		return "the session is locked";
	}
	if (level > max) {
		return max > 1 ? "more than zoom.max" : "the zoom is off: set zoom.max";
	}
	set_level(server, level, duration(server));
	return NULL;
}

const char *shale_zoom_step(struct shale_server *server, int steps) {
	double max = shale_config_get_double(server, "zoom.max", 1);
	double level = server->zoom.to + steps * ZOOM_STEP;
	return shale_zoom_set(server, fmax(1, max > 1 ? fmin(level, max) : level));
}

void shale_zoom_off(struct shale_server *server) { set_level(server, 1, 0); }

void shale_zoom_configure(struct shale_server *server) {
	double max = shale_config_get_double(server, "zoom.max", 1);
	set_level(server, fmin(server->zoom.to, max), duration(server));
	shale_zoom_follow(server);
}

void shale_zoom_monitors_changed(struct shale_server *server) {
	if (server->zoom.level <= 1) {
		return;
	}
	struct shale_output *output;
	wl_list_for_each(output, &server->outputs, link) {
		shale_last_pass_update(output);
	}
	shale_zoom_renew(server);
	shale_zoom_follow(server);
}

bool shale_zoom_point(struct shale_output *output, struct shale_dpoint *at) {
	if (!shale_zoom_shows(output)) {
		return true;
	}
	const double level = output->server->zoom.level;
	const struct wlr_fbox part = part_of(output), box = box_of(output);
	at->x = part.x - box.x + at->x / level;
	at->y = part.y - box.y + at->y / level;
	return wlr_output_layout_output_at(output->server->output_layout, box.x + at->x,
					   box.y + at->y) != NULL;
}
