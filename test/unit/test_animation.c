// SPDX-License-Identifier: BSD-2-Clause
#include <math.h>
#include <stddef.h>
#include <stdio.h>

#include "shale.h"

static int failures = 0;

#define CHECK(cond)                                                                                \
	do {                                                                                       \
		if (!(cond)) {                                                                     \
			fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond);            \
			failures++;                                                                \
		}                                                                                  \
	} while (0)

#define CHECK_NEAR(a, b, eps) CHECK(fabs((a) - (b)) < (eps))

static void test_linear(void) {
	struct shale_curve c = {.kind = SHALE_CURVE_LINEAR};
	CHECK_NEAR(shale_curve_eval(c, 0.0), 0.0, 1e-9);
	CHECK_NEAR(shale_curve_eval(c, 0.5), 0.5, 1e-9);
	CHECK_NEAR(shale_curve_eval(c, 1.0), 1.0, 1e-9);
}

static void test_ease_out_smoothstep(void) {
	struct shale_curve c = {.kind = SHALE_CURVE_EASE_OUT_SMOOTHSTEP};
	CHECK_NEAR(shale_curve_eval(c, 0.0), 0.0, 1e-9);
	CHECK_NEAR(shale_curve_eval(c, 1.0), 1.0, 1e-9);
	CHECK_NEAR(shale_curve_eval(c, 0.5), 0.5, 1e-9); /* smoothstep is symmetric about 0.5 */
	CHECK(shale_curve_eval(c, 0.25) < shale_curve_eval(c, 0.75));
}

static void test_cubic_bezier_endpoints(void) {
	struct shale_curve open_curve = {
	    .kind = SHALE_CURVE_CUBIC_BEZIER,
	    .x1 = 0.75,
	    .y1 = 1.5,
	    .x2 = 0.25,
	    .y2 = 1.0,
	};
	struct shale_curve close_curve = {
	    .kind = SHALE_CURVE_CUBIC_BEZIER,
	    .x1 = 0.5,
	    .y1 = 1.25,
	    .x2 = 0.75,
	    .y2 = 0.9,
	};
	CHECK_NEAR(shale_curve_eval(open_curve, 0.0), 0.0, 1e-6);
	CHECK_NEAR(shale_curve_eval(open_curve, 1.0), 1.0, 1e-6);
	CHECK_NEAR(shale_curve_eval(close_curve, 0.0), 0.0, 1e-6);
	CHECK_NEAR(shale_curve_eval(close_curve, 1.0), 1.0, 1e-6);
	/* control point y1=1.5 means the curve should overshoot above 1.0
	 * somewhere mid-run */
	bool overshoots = false;
	for (int i = 1; i < 20; i++) {
		if (shale_curve_eval(open_curve, i / 20.0) > 1.0) {
			overshoots = true;
			break;
		}
	}
	CHECK(overshoots);
}

static void test_bezier_x_solver_monotonic(void) {
	struct shale_curve c = {
	    .kind = SHALE_CURVE_CUBIC_BEZIER,
	    .x1 = 0.17,
	    .y1 = 0.67,
	    .x2 = 0.83,
	    .y2 = 0.67,
	};
	for (int i = 0; i <= 20; i++) {
		double t = i / 20.0;
		/* not asserting y is monotonic (bezier can overshoot/bounce),
		 * just that evaluation stays finite across the range */
		CHECK(isfinite(shale_curve_eval(c, t)));
	}
}

static void test_curve_parse_named(void) {
	struct shale_curve c;
	CHECK(shale_curve_parse("linear", &c));
	CHECK(c.kind == SHALE_CURVE_LINEAR);
	CHECK(shale_curve_parse("ease-out", &c));
	CHECK(c.kind == SHALE_CURVE_EASE_OUT_SMOOTHSTEP);
}

static void test_curve_parse_bezier(void) {
	struct shale_curve c;
	CHECK(shale_curve_parse("cubic-bezier(0.75,1.5,0.25,1.0)", &c));
	CHECK(c.kind == SHALE_CURVE_CUBIC_BEZIER);
	CHECK_NEAR(c.x1, 0.75, 1e-9);
	CHECK_NEAR(c.y1, 1.5, 1e-9);
	CHECK_NEAR(c.x2, 0.25, 1e-9);
	CHECK_NEAR(c.y2, 1.0, 1e-9);

	CHECK(shale_curve_parse("cubic-bezier( 0.5 , 1.25 , 0.75 , 0.9 )", &c));
	CHECK_NEAR(c.x1, 0.5, 1e-9);
}

static void test_curve_parse_rejects_malformed(void) {
	struct shale_curve c;
	CHECK(!shale_curve_parse("not-a-curve", &c));
	CHECK(!shale_curve_parse("cubic-bezier(2.0,0,0,0)", &c));   /* x1 out of [0,1] */
	CHECK(!shale_curve_parse("cubic-bezier(0.1,0.2,0.3)", &c)); /* too few args */
	CHECK(!shale_curve_parse("cubic-bezier(nan,0,1,1)", &c));
	CHECK(!shale_curve_parse("cubic-bezier(0,inf,1,1)", &c));
	CHECK(!shale_curve_parse("cubic-bezier(0,0,1,1", &c));
	CHECK(!shale_curve_parse("cubic-bezier(0,0,1,1)junk", &c));
	CHECK(!shale_curve_parse(NULL, &c));
}

static void test_profile_store_seeds_builtins(struct shale_server *server) {
	const struct shale_anim_kind_spec *bogus =
	    shale_anim_profile_resolve_kind(server, "bogus", SHALE_ANIM_KIND_OPEN);
	const struct shale_anim_kind_spec *def =
	    shale_anim_profile_resolve_kind(server, "default", SHALE_ANIM_KIND_OPEN);
	CHECK(bogus->duration_ms == def->duration_ms);
}

static void test_profile_none_disables_every_kind(struct shale_server *server) {
	enum shale_anim_kind kinds[] = {
	    SHALE_ANIM_KIND_OPEN,  SHALE_ANIM_KIND_SHOW,     SHALE_ANIM_KIND_HIDE,
	    SHALE_ANIM_KIND_CLOSE, SHALE_ANIM_KIND_GEOMETRY,
	};
	for (size_t i = 0; i < sizeof(kinds) / sizeof(kinds[0]); i++) {
		const struct shale_anim_kind_spec *spec =
		    shale_anim_profile_resolve_kind(server, "none", kinds[i]);
		CHECK(spec->tracks == 0);
		CHECK(spec->duration_ms == 0);
	}
}

static void test_profile_default_matches_spec_numbers(struct shale_server *server) {
	const struct shale_anim_kind_spec *open =
	    shale_anim_profile_resolve_kind(server, "default", SHALE_ANIM_KIND_OPEN);
	CHECK(open->duration_ms == 400);
	CHECK(open->tracks & SHALE_ANIM_TRACK_OPACITY);
	CHECK(open->tracks & SHALE_ANIM_TRACK_SCALE);
	CHECK_NEAR(open->scale_from, 0.6, 1e-9);
	CHECK(open->curve.kind == SHALE_CURVE_CUBIC_BEZIER);

	const struct shale_anim_kind_spec *hide =
	    shale_anim_profile_resolve_kind(server, "default", SHALE_ANIM_KIND_HIDE);
	CHECK(hide->duration_ms == 200);

	const struct shale_anim_kind_spec *geometry =
	    shale_anim_profile_resolve_kind(server, "default", SHALE_ANIM_KIND_GEOMETRY);
	CHECK(geometry->duration_ms == 200);
}

static void test_profile_appear_has_no_geometry_track(struct shale_server *server) {
	const struct shale_anim_kind_spec *geometry =
	    shale_anim_profile_resolve_kind(server, "appear", SHALE_ANIM_KIND_GEOMETRY);
	CHECK(geometry->tracks == 0);
}

static void test_profile_store_set_overrides_and_resets(struct shale_server *server) {
	struct shale_anim_profile_def custom = {0};
	custom.open.duration_ms = 999;
	custom.open.tracks = SHALE_ANIM_TRACK_OPACITY;
	shale_anim_profile_store_set(server, "my-custom", &custom, true);
	const struct shale_anim_kind_spec *open =
	    shale_anim_profile_resolve_kind(server, "my-custom", SHALE_ANIM_KIND_OPEN);
	CHECK(open->duration_ms == 999);

	struct shale_anim_profile_def def;
	CHECK(shale_anim_profile_store_get(server, "default", &def));
	def.open.duration_ms = 111;
	shale_anim_profile_store_set(server, "default", &def, true);
	open = shale_anim_profile_resolve_kind(server, "default", SHALE_ANIM_KIND_OPEN);
	CHECK(open->duration_ms == 111);

	shale_anim_profile_store_reset(server);
	CHECK(!shale_anim_profile_store_get(server, "my-custom", &def));
	open = shale_anim_profile_resolve_kind(server, "default", SHALE_ANIM_KIND_OPEN);
	CHECK(open->duration_ms == 400);
}

static void test_geometry_kind_exempt_from_fullscreen_scale_guard(struct shale_server *server) {
	/* shale_animation_resolve()'s fullscreen guard strips
	 * SHALE_ANIM_TRACK_SCALE for OPEN/SHOW/HIDE/CLOSE while a window is
	 * fullscreen (no built-in profile opts in -- scale-animating a
	 * box the size of the whole output tends to look broken). GEOMETRY
	 * is a different kind: it's the resize tween that plays *while
	 * transitioning* into/out of fullscreen
	 * (shale_toplevel_apply_outer_box(), src/window/tree_floating.c), which is exactly what
	 * a smooth fullscreen transition needs -- it must stay exempt, or
	 * fullscreen can never animate at all. */
	wl_list_init(&server->outputs);
	shale_placement_init(server);
	struct shale_toplevel toplevel = {.server = server};
	shale_placement_open_window(&toplevel, shale_focused_subspace(server), SHALE_WINDOW_TILED);
	shale_window_set_fullscreen(&server->model, toplevel.id, true);

	struct shale_anim_kind_spec geometry =
	    shale_animation_resolve(SHALE_ANIM_KIND_GEOMETRY, &toplevel);
	CHECK(geometry.tracks & SHALE_ANIM_TRACK_SCALE);

	struct shale_anim_kind_spec open = shale_animation_resolve(SHALE_ANIM_KIND_OPEN, &toplevel);
	CHECK(!(open.tracks & SHALE_ANIM_TRACK_SCALE));
	shale_placement_finish(server);
}

struct swipe_case {
	const char *name;
	double steps[4]; /* what the fingers move, in 10 ms each, of a distance of 100 */
	uint32_t rest;	 /* ms from the last step to the release */
	bool closed;
	bool goes;
};

/* Where a swipe goes, and that it gets there without a jump, a step back or a way past the end. */
static void test_swipe(void) {
	static const struct swipe_case cases[] = {
	    {"slow, more than half", {20, 20, 20, 1}, 100, false, true},
	    {"slow, less than half", {20, 10, 10, 1}, 100, false, false},
	    {"short and fast", {2, 4, 8, 8}, 0, false, true},
	    {"short and fast, in two events", {0, 0, 2, 4}, 0, false, true},
	    {"far, and fast back", {80, -10, -10, -10}, 0, false, false},
	    {"short, fast, and then at rest", {2, 4, 8, 8}, 100, false, false},
	    {"past the end", {60, 60, 60, 1}, 0, false, true},
	    {"back past the start", {-20, -20, -20, -20}, 0, false, false},
	    {"far where nothing is", {40, 40, 40, 40}, 0, true, false},
	    {"a jerk where nothing is", {0, 0, 0, 1000}, 0, true, false},
	};
	for (size_t i = 0; i < sizeof(cases) / sizeof(cases[0]); i++) {
		const struct swipe_case *c = &cases[i];
		struct shale_swipe swipe = {.distance = 100, .open = !c->closed};
		uint32_t now = UINT32_MAX - 20; /* the clock wraps in the swipe */
		double moved = 0;
		for (int k = 0; k < 4; k++) {
			shale_swipe_move(&swipe, c->steps[k], now += 10);
			moved += c->steps[k] / 100;
			double at = shale_swipe_progress(&swipe, now);
			CHECK(at > -0.1 && at < 1.1);
			if (!c->closed && moved >= 0 && moved <= 1) {
				CHECK_NEAR(at, moved, 1e-9); /* one to one */
			}
		}
		double before = shale_swipe_progress(&swipe, now);
		double speed = c->rest == 0 ? swipe.speed : 0;
		now += c->rest;
		shale_swipe_release(&swipe, now, now);
		if (swipe.goes != c->goes) {
			fprintf(stderr, "FAIL %s: it goes %s\n", c->name,
				swipe.goes ? "on" : "back");
			failures++;
		}
		double end = swipe.goes ? 1 : 0, last = before;
		CHECK_NEAR(shale_swipe_progress(&swipe, now), before, 1e-9);
		if (speed * (end - before) >
		    0.0015 * fabs(end - before)) { /* on with the same speed */
			CHECK_NEAR(shale_swipe_progress(&swipe, now + 1) - before, speed,
				   fabs(speed) / 10);
		}
		int ms = 0;
		for (; shale_swipe_settles(&swipe, now + (uint32_t)ms); ms++) {
			double at = shale_swipe_progress(&swipe, now + (uint32_t)ms);
			CHECK(fabs(end - at) <= fabs(end - last) + 1e-6);
			CHECK((end - at) * (end - before) >= -1e-6);
			last = at;
		}
		CHECK(ms >= 40 && ms <= 250);
		CHECK_NEAR(shale_swipe_progress(&swipe, now + (uint32_t)ms), end, 1e-9);
	}
}

struct opacity_timing_case {
	const char *name;
	double want;
	uint32_t start_ms, duration_ms, now;
	bool active, want_active;
};

/* Pins the timing rule for the raw progress and for the linear 0 -> 1 opacity, the end frame and
 * later give opacity_to and clear active, and elapsed time is uint32 so a clock wrap keeps counting
 * forward. */
static void test_opacity_at_timing(void) {
	static const struct opacity_timing_case cases[] = {
	    {"start", 0.0, 1000, 200, 1000, true, true},
	    {"half", 0.5, 1000, 200, 1100, true, true},
	    {"started after now was taken", 0.0, 1000, 200, 999, true, true},
	    {"the same over a wrap", 0.0, 1, 200, UINT32_MAX, true, true},
	    {"last frame before end", 199.0 / 200.0, 1000, 200, 1199, true, true},
	    {"end", 1.0, 1000, 200, 1200, true, false},
	    {"after end", 1.0, 1000, 200, 5000, true, false},
	    {"wrap half", 0.5, UINT32_MAX - 49, 200, 50, true, true},
	    {"wrap end", 1.0, UINT32_MAX - 49, 200, 150, true, false},
	    {"zero duration", 1.0, 1000, 0, 1000, true, false},
	    {"inactive", 1.0, 1000, 200, 1100, false, false},
	};
	for (size_t i = 0; i < sizeof(cases) / sizeof(cases[0]); i++) {
		const struct opacity_timing_case *c = &cases[i];
		struct shale_animation_state anim = {
		    .active = c->active,
		    .start_ms = c->start_ms,
		    .duration_ms = c->duration_ms,
		    .curve = {.kind = SHALE_CURVE_LINEAR},
		    .opacity_from = 0.0,
		    .opacity_to = 1.0,
		};
		double progress = shale_animation_progress(&anim, c->now);
		double got = shale_animation_opacity_at(&anim, c->now);
		if (fabs(progress - c->want) >= 1e-9 || fabs(got - c->want) >= 1e-9 ||
		    anim.active != c->want_active) {
			fprintf(stderr, "FAIL timing %s: progress %f opacity %f active %d\n",
				c->name, progress, got, anim.active);
			failures++;
		}
	}
}

static const struct shale_curve curves[] = {
    {.kind = SHALE_CURVE_LINEAR},
    {.kind = SHALE_CURVE_EASE_OUT_SMOOTHSTEP},
    {.kind = SHALE_CURVE_CUBIC_BEZIER, .x1 = 0.25, .y1 = 0.1, .x2 = 0.25, .y2 = 1},
};

static double ramp_speed_at(const struct shale_ramp *ramp, uint32_t now) {
	return shale_ramp_at(ramp, now + 1) - shale_ramp_at(ramp, now);
}

/* A held key: each target comes while the last one is on its way. */
static void test_ramp_turn_keeps_place_and_speed(void) {
	for (size_t i = 0; i < sizeof(curves) / sizeof(curves[0]); i++) {
		struct shale_ramp ramp = {0};
		shale_ramp_turn(&ramp, 1, 1000, 200, curves[i]);
		CHECK_NEAR(shale_ramp_at(&ramp, 1000), 0, 1e-9);
		CHECK_NEAR(shale_ramp_at(&ramp, 1200), 1, 1e-9);
		CHECK(shale_ramp_runs(&ramp, 1199) && !shale_ramp_runs(&ramp, 1200));
		uint32_t now = 1000;
		for (int step = 2; step < 12; step++) {
			now += 60;
			double place = shale_ramp_at(&ramp, now), speed = ramp_speed_at(&ramp, now);
			shale_ramp_turn(&ramp, step, now, 200, curves[i]);
			CHECK_NEAR(shale_ramp_at(&ramp, now), place, 1e-6);
			CHECK_NEAR(ramp_speed_at(&ramp, now), speed, 0.002);
		}
		CHECK_NEAR(shale_ramp_at(&ramp, now + 200), 11, 1e-9);
	}
}

static void test_ramp_never_passes_its_end(void) {
	static const double ends[] = {0.51, 0.6, 1, 3, 0.4, 0, -2};
	for (size_t i = 0; i < sizeof(curves) / sizeof(curves[0]); i++) {
		for (size_t e = 0; e < sizeof(ends) / sizeof(ends[0]); e++) {
			struct shale_ramp ramp = {0};
			shale_ramp_turn(&ramp, 1, 0, 200, curves[i]);
			shale_ramp_turn(&ramp, ends[e], 100, 200, curves[i]);
			CHECK_NEAR(shale_ramp_at(&ramp, 300), ends[e], 1e-9);
			double from = shale_ramp_at(&ramp, 100);
			for (uint32_t now = 100; now <= 300; now++) {
				double at = shale_ramp_at(&ramp, now);
				if (ends[e] > from) {
					CHECK(at <= ends[e] + 1e-6);
				} else { /* it turns around, and goes on a little before that */
					CHECK(at >= ends[e] - 1e-6 && at < 1);
				}
			}
		}
	}
}

static void test_ramp_at_its_start(void) {
	struct shale_ramp ramp = {.to = 1};
	shale_ramp_turn(&ramp, 2, 500, 0, curves[0]);
	CHECK(!shale_ramp_runs(&ramp, 500));
	CHECK(shale_ramp_at(&ramp, 500) == 2);
	shale_ramp_turn(&ramp, 3, 500, 200, curves[0]);
	CHECK(shale_ramp_runs(&ramp, 499) && shale_ramp_at(&ramp, 499) == 2);
}

/* 24, 60 and 144 pictures a second show the same way, and none of them swings. */
static void test_spring_is_the_same_at_each_rate(void) {
	static const int rates[] = {24, 60, 144, 1000};
	for (size_t i = 0; i < sizeof(rates) / sizeof(rates[0]); i++) {
		struct shale_spring spring = {0};
		double last = 0;
		for (int frame = 1; frame <= rates[i]; frame++) {
			shale_spring_step(&spring, 100, 500, 1000.0 / rates[i]);
			CHECK(spring.at >= last && spring.at <= 100);
			last = spring.at;
			if (frame * 2 == rates[i]) {
				CHECK_NEAR(spring.at, 95, 0.1);
			}
		}
		CHECK_NEAR(spring.at, 99.92, 0.01);
	}
}

/* In place of the one of libwayland: the test reads the time that shale asks for, and needs no
 * clock. */
static int timer_ms;

int wl_event_source_timer_update(struct wl_event_source *source, int ms_delay) {
	(void)source;
	timer_ms = ms_delay;
	return 0;
}

/* A step that changes no pixel brings no frame, and then the timer makes the next step in time for
 * the next frame. With a frame on its way it only looks after it, and that is much later. */
static void test_timer_follows_the_frames(void) {
	static const struct {
		const char *what;
		bool runs, enabled, needs_frame, frame_pending;
		int least, most;
	} rows[] = {
	    {"no frame comes", true, true, false, false, 1, 8},
	    {"a frame is asked for", true, true, true, false, 100, 1000},
	    {"a frame is on its way", true, true, false, true, 100, 1000},
	    {"only of a monitor that is off", true, false, true, true, 1, 8},
	    {"nothing runs", false, true, true, true, 0, 0},
	};
	for (size_t i = 0; i < sizeof(rows) / sizeof(rows[0]); i++) {
		int timer; /* nobody looks into it */
		struct wlr_output monitors[2] = {{.enabled = true},
						 {.enabled = rows[i].enabled,
						  .needs_frame = rows[i].needs_frame,
						  .frame_pending = rows[i].frame_pending}};
		struct shale_output outputs[2] = {{.wlr_output = &monitors[0]},
						  {.wlr_output = &monitors[1]}};
		struct shale_server server = {.animation_timer = (void *)&timer};
		wl_list_init(&server.outputs);
		wl_list_insert(&server.outputs, &outputs[0].link);
		wl_list_insert(&server.outputs, &outputs[1].link);
		timer_ms = -1;
		shale_animation_defer_watchdog(&server, rows[i].runs);
		if (timer_ms < rows[i].least || timer_ms > rows[i].most) {
			fprintf(stderr, "FAIL %s: the timer is at %d ms, not %d to %d\n",
				rows[i].what, timer_ms, rows[i].least, rows[i].most);
			failures++;
		}
	}
}

int main(void) {
	test_timer_follows_the_frames();
	test_ramp_turn_keeps_place_and_speed();
	test_ramp_never_passes_its_end();
	test_ramp_at_its_start();
	test_spring_is_the_same_at_each_rate();
	test_linear();
	test_swipe();
	test_ease_out_smoothstep();
	test_cubic_bezier_endpoints();
	test_bezier_x_solver_monotonic();
	test_curve_parse_named();
	test_curve_parse_bezier();
	test_curve_parse_rejects_malformed();
	test_opacity_at_timing();

	struct shale_server server = {0};
	wl_list_init(&server.config.entries);
	shale_anim_profile_store_init(&server);
	test_profile_store_seeds_builtins(&server);
	test_profile_none_disables_every_kind(&server);
	test_profile_default_matches_spec_numbers(&server);
	test_profile_appear_has_no_geometry_track(&server);
	test_profile_store_set_overrides_and_resets(&server);
	test_geometry_kind_exempt_from_fullscreen_scale_guard(&server);
	shale_anim_profile_store_finish(&server);

	if (failures > 0) {
		fprintf(stderr, "%d failure(s)\n", failures);
		return 1;
	}
	printf("test_animation: all tests passed\n");
	return 0;
}
