#include <math.h>
#include <stddef.h>
#include <stdio.h>

#include "shale.h"

static int failures = 0;

#define CHECK(cond)                                                            \
	do {                                                                   \
		if (!(cond)) {                                                 \
			fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__,          \
				__LINE__, #cond);                              \
			failures++;                                            \
		}                                                              \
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
	CHECK_NEAR(shale_curve_eval(c, 0.5), 0.5,
		   1e-9); /* smoothstep is symmetric about 0.5 */
	/* monotonic */
	CHECK(shale_curve_eval(c, 0.25) < shale_curve_eval(c, 0.75));
}

static void test_cubic_bezier_endpoints(void) {
	/* the two picom curves named in the spec */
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
	CHECK(!shale_curve_parse("cubic-bezier(2.0,0,0,0)",
				 &c)); /* x1 out of [0,1] */
	CHECK(!shale_curve_parse("cubic-bezier(0.1,0.2,0.3)",
				 &c)); /* too few args */
	CHECK(!shale_curve_parse(NULL, &c));
}

static void test_profile_store_seeds_builtins(struct shale_server *server) {
	/* unknown names fall back to "default" rather than erroring */
	const struct shale_anim_kind_spec *bogus =
	    shale_anim_profile_resolve_kind(server, "bogus",
					    SHALE_ANIM_KIND_OPEN);
	const struct shale_anim_kind_spec *def =
	    shale_anim_profile_resolve_kind(server, "default",
					    SHALE_ANIM_KIND_OPEN);
	CHECK(bogus->duration_ms == def->duration_ms);
}

static void test_profile_none_disables_every_kind(struct shale_server *server) {
	enum shale_anim_kind kinds[] = {
	    SHALE_ANIM_KIND_OPEN,     SHALE_ANIM_KIND_SHOW,
	    SHALE_ANIM_KIND_HIDE,     SHALE_ANIM_KIND_CLOSE,
	    SHALE_ANIM_KIND_GEOMETRY,
	};
	for (size_t i = 0; i < sizeof(kinds) / sizeof(kinds[0]); i++) {
		const struct shale_anim_kind_spec *spec =
		    shale_anim_profile_resolve_kind(server, "none", kinds[i]);
		CHECK(spec->tracks == 0);
		CHECK(spec->duration_ms == 0);
	}
}

static void
test_profile_default_matches_spec_numbers(struct shale_server *server) {
	/* the only numbers the user's spec gives directly */
	const struct shale_anim_kind_spec *open =
	    shale_anim_profile_resolve_kind(server, "default",
					    SHALE_ANIM_KIND_OPEN);
	CHECK(open->duration_ms == 400);
	CHECK(open->tracks & SHALE_ANIM_TRACK_OPACITY);
	CHECK(open->tracks & SHALE_ANIM_TRACK_SCALE);
	CHECK_NEAR(open->scale_from, 0.6, 1e-9);
	CHECK(open->curve.kind == SHALE_CURVE_CUBIC_BEZIER);

	const struct shale_anim_kind_spec *hide =
	    shale_anim_profile_resolve_kind(server, "default",
					    SHALE_ANIM_KIND_HIDE);
	CHECK(hide->duration_ms == 200);

	const struct shale_anim_kind_spec *geometry =
	    shale_anim_profile_resolve_kind(server, "default",
					    SHALE_ANIM_KIND_GEOMETRY);
	CHECK(geometry->duration_ms == 200);
}

static void
test_profile_appear_has_no_geometry_track(struct shale_server *server) {
	/* appear (Polybar/i3lock-style) must never tween position */
	const struct shale_anim_kind_spec *geometry =
	    shale_anim_profile_resolve_kind(server, "appear",
					    SHALE_ANIM_KIND_GEOMETRY);
	CHECK(geometry->tracks == 0);
}

static void
test_profile_store_set_overrides_and_resets(struct shale_server *server) {
	struct shale_anim_profile_def custom = {0};
	custom.open.duration_ms = 999;
	custom.open.tracks = SHALE_ANIM_TRACK_OPACITY;
	shale_anim_profile_store_set(server, "my-custom", &custom, true);
	const struct shale_anim_kind_spec *open =
	    shale_anim_profile_resolve_kind(server, "my-custom",
					    SHALE_ANIM_KIND_OPEN);
	CHECK(open->duration_ms == 999);

	/* overriding a builtin by name replaces it in place */
	struct shale_anim_profile_def def;
	CHECK(shale_anim_profile_store_get(server, "default", &def));
	def.open.duration_ms = 111;
	shale_anim_profile_store_set(server, "default", &def, true);
	open = shale_anim_profile_resolve_kind(server, "default",
					       SHALE_ANIM_KIND_OPEN);
	CHECK(open->duration_ms == 111);

	/* reset drops the custom profile and restores builtins */
	shale_anim_profile_store_reset(server);
	CHECK(!shale_anim_profile_store_get(server, "my-custom", &def));
	open = shale_anim_profile_resolve_kind(server, "default",
					       SHALE_ANIM_KIND_OPEN);
	CHECK(open->duration_ms == 400);
}

int main(void) {
	test_linear();
	test_ease_out_smoothstep();
	test_cubic_bezier_endpoints();
	test_bezier_x_solver_monotonic();
	test_curve_parse_named();
	test_curve_parse_bezier();
	test_curve_parse_rejects_malformed();

	struct shale_server server = {0};
	shale_anim_profile_store_init(&server);
	test_profile_store_seeds_builtins(&server);
	test_profile_none_disables_every_kind(&server);
	test_profile_default_matches_spec_numbers(&server);
	test_profile_appear_has_no_geometry_track(&server);
	test_profile_store_set_overrides_and_resets(&server);

	if (failures > 0) {
		fprintf(stderr, "%d failure(s)\n", failures);
		return 1;
	}
	printf("test_animation: all tests passed\n");
	return 0;
}
