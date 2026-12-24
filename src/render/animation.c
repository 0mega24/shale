// SPDX-License-Identifier: BSD-2-Clause
#include <ctype.h>
#include <math.h>
#include <stdio.h>
#include <string.h>

#include "shale.h"

static double bezier_component(double p1, double p2, double u) {
	double one_minus_u = 1.0 - u;
	return 3.0 * one_minus_u * one_minus_u * u * p1 + 3.0 * one_minus_u * u * u * p2 +
	       u * u * u;
}

static double bezier_component_deriv(double p1, double p2, double u) {
	double one_minus_u = 1.0 - u;
	return 3.0 * one_minus_u * one_minus_u * p1 + 6.0 * one_minus_u * u * (p2 - p1) +
	       3.0 * u * u * (1.0 - p2);
}

static double solve_bezier_u_for_x(double x1, double x2, double x) {
	if (x <= 0.0) {
		return 0.0;
	}
	if (x >= 1.0) {
		return 1.0;
	}
	double u = x;
	for (int i = 0; i < 8; i++) {
		double fx = bezier_component(x1, x2, u) - x;
		double dfx = bezier_component_deriv(x1, x2, u);
		if (fabs(dfx) < 1e-6) {
			break;
		}
		double next = u - fx / dfx;
		if (!isfinite(next) || next < 0.0 || next > 1.0) {
			break;
		}
		u = next;
		if (fabs(fx) < 1e-6) {
			return u;
		}
	}
	/* Bisection fallback for flat derivatives or overshoot control points.
	 */
	double lo = 0.0, hi = 1.0;
	for (int i = 0; i < 30; i++) {
		u = (lo + hi) / 2.0;
		double fx = bezier_component(x1, x2, u);
		if (fx < x) {
			lo = u;
		} else {
			hi = u;
		}
	}
	return u;
}

static double eval_cubic_bezier(struct shale_curve curve, double t) {
	double u = solve_bezier_u_for_x(curve.x1, curve.x2, t);
	return bezier_component(curve.y1, curve.y2, u);
}

double shale_curve_eval(struct shale_curve curve, double t) {
	if (t <= 0.0) {
		t = 0.0;
	} else if (t >= 1.0) {
		t = 1.0;
	}
	switch (curve.kind) {
	case SHALE_CURVE_LINEAR:
		return t;
	case SHALE_CURVE_EASE_OUT_SMOOTHSTEP:
		return t * t * (3.0 - 2.0 * t);
	case SHALE_CURVE_CUBIC_BEZIER:
		return eval_cubic_bezier(curve, t);
	}
	return t;
}

bool shale_curve_parse(const char *text, struct shale_curve *out) {
	if (text == NULL || out == NULL) {
		return false;
	}
	while (isspace((unsigned char)*text)) {
		text++;
	}
	if (strcmp(text, "linear") == 0) {
		*out = (struct shale_curve){.kind = SHALE_CURVE_LINEAR};
		return true;
	}
	if (strcmp(text, "ease-out") == 0) {
		*out = (struct shale_curve){.kind = SHALE_CURVE_EASE_OUT_SMOOTHSTEP};
		return true;
	}
	double x1, y1, x2, y2;
	int end = 0; /* set only when the ")" is there */
	if (sscanf(text, "cubic-bezier( %lf , %lf , %lf , %lf ) %n", &x1, &y1, &x2, &y2, &end) ==
		4 &&
	    end > 0 && text[end] == '\0') {
		if (!(x1 >= 0.0 && x1 <= 1.0 && x2 >= 0.0 && x2 <= 1.0) || !isfinite(y1) ||
		    !isfinite(y2)) {
			return false;
		}
		*out = (struct shale_curve){
		    .kind = SHALE_CURVE_CUBIC_BEZIER,
		    .x1 = x1,
		    .y1 = y1,
		    .x2 = x2,
		    .y2 = y2,
		};
		return true;
	}
	return false;
}

#define LATER_MS 10000 /* far longer than a step takes */

uint32_t shale_ms_since(uint32_t start, uint32_t now) {
	return start - now < LATER_MS ? 0 : now - start; /* unsigned: the clock wraps */
}

double shale_animation_progress(const struct shale_animation_state *anim, uint32_t now) {
	if (anim == NULL || !anim->active || anim->duration_ms == 0) {
		return 1.0;
	}
	uint32_t elapsed = shale_ms_since(anim->start_ms, now);
	if (elapsed >= anim->duration_ms) {
		return 1.0;
	}
	return (double)elapsed / (double)anim->duration_ms;
}

struct shale_animation_state shale_animation_begin(uint32_t tracks, uint32_t duration_ms,
						   struct shale_curve curve) {
	return (struct shale_animation_state){
	    .active = true,
	    .tracks = tracks,
	    .start_ms = shale_now_msec(),
	    .duration_ms = duration_ms,
	    .curve = curve,
	};
}

double shale_animation_opacity_at(struct shale_animation_state *animation, uint32_t now) {
	double progress = shale_animation_progress(animation, now);
	if (progress >= 1.0) {
		animation->active = false;
		return animation->opacity_to;
	}
	double eased = shale_curve_eval(animation->curve, progress);
	return animation->opacity_from + (animation->opacity_to - animation->opacity_from) * eased;
}
