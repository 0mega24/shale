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
	/* shale_animation_resolve()'s allow_scale_fullscreen guard strips
	 * SHALE_ANIM_TRACK_SCALE for OPEN/SHOW/HIDE/CLOSE while a node is
	 * NODE_FULLSCREEN (no built-in profile opts in -- scale-animating a
	 * box the size of the whole output tends to look broken). GEOMETRY
	 * is a different kind: it's the resize tween that plays *while
	 * transitioning* into/out of fullscreen
	 * (apply_outer_box_with_border(), src/tree_floating.c), which is exactly what
	 * a smooth fullscreen transition needs -- it must stay exempt, or
	 * fullscreen can never animate at all. */
	struct shale_node node = {.state = NODE_FULLSCREEN};
	struct shale_toplevel toplevel = {.server = server, .node = &node};

	struct shale_anim_kind_spec geometry =
	    shale_animation_resolve(SHALE_ANIM_KIND_GEOMETRY, &toplevel, 0);
	CHECK(geometry.tracks & SHALE_ANIM_TRACK_SCALE);

	struct shale_anim_kind_spec open =
	    shale_animation_resolve(SHALE_ANIM_KIND_OPEN, &toplevel, 0);
	CHECK(!(open.tracks & SHALE_ANIM_TRACK_SCALE));
}

struct opacity_timing_case {
	const char *name;
	bool active;
	uint32_t start_ms, duration_ms, now;
	double want;
	bool want_active;
};

/* Pins the timing rule for the raw progress and for the linear 0 -> 1 opacity, the end frame and
 * later give opacity_to and clear active, and elapsed time is uint32 so a clock wrap keeps counting
 * forward. */
static void test_opacity_at_timing(void) {
	static const struct opacity_timing_case cases[] = {
	    {"start", true, 1000, 200, 1000, 0.0, true},
	    {"half", true, 1000, 200, 1100, 0.5, true},
	    {"last frame before end", true, 1000, 200, 1199, 199.0 / 200.0, true},
	    {"end", true, 1000, 200, 1200, 1.0, false},
	    {"after end", true, 1000, 200, 5000, 1.0, false},
	    {"wrap half", true, UINT32_MAX - 49, 200, 50, 0.5, true},
	    {"wrap end", true, UINT32_MAX - 49, 200, 150, 1.0, false},
	    {"zero duration", true, 1000, 0, 1000, 1.0, false},
	    {"inactive", false, 1000, 200, 1100, 1.0, false},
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

/* A layer and a toplevel animation started in the same frame with the same duration end in the
 * same frame. */
static void test_begin_shared_by_layer_and_toplevel(void) {
	struct shale_curve curve = {.kind = SHALE_CURVE_EASE_OUT_SMOOTHSTEP};
	struct shale_animation_state toplevel =
	    shale_animation_begin(SHALE_ANIM_TRACK_OPACITY | SHALE_ANIM_TRACK_SCALE, 200, curve);
	struct shale_animation_state layer =
	    shale_animation_begin(SHALE_ANIM_TRACK_OPACITY, 200, curve);
	CHECK(toplevel.active && layer.active);
	CHECK(toplevel.tracks == (SHALE_ANIM_TRACK_OPACITY | SHALE_ANIM_TRACK_SCALE));
	CHECK(toplevel.duration_ms == 200 && toplevel.curve.kind == curve.kind);
	CHECK(toplevel.on_complete == NULL);
	uint32_t start = toplevel.start_ms;
	layer.start_ms = start; /* the clock can tick between the two calls */
	CHECK(shale_animation_progress(&toplevel, start + 199) < 1.0);
	CHECK(shale_animation_progress(&layer, start + 199) < 1.0);
	CHECK(shale_animation_progress(&toplevel, start + 200) == 1.0);
	CHECK(shale_animation_progress(&layer, start + 200) == 1.0);
}

int main(void) {
	test_linear();
	test_ease_out_smoothstep();
	test_cubic_bezier_endpoints();
	test_bezier_x_solver_monotonic();
	test_curve_parse_named();
	test_curve_parse_bezier();
	test_curve_parse_rejects_malformed();
	test_opacity_at_timing();
	test_begin_shared_by_layer_and_toplevel();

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
