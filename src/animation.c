#include <ctype.h>
#include <math.h>
#include <stdio.h>
#include <string.h>

#include "shale.h"

/* Cubic bezier with control points (0,0), (x1,y1), (x2,y2), (1,1) — same
 * convention as CSS/picom. X(u) must be monotonic for control points in the
 * normal [0,1] x-range, so solving X(u) = t for u is well-defined even
 * though Y(u) may overshoot outside [0,1] (the intended "bounce" look). */
static double bezier_component(double p1, double p2, double u) {
	double one_minus_u = 1.0 - u;
	return 3.0 * one_minus_u * one_minus_u * u * p1 +
	       3.0 * one_minus_u * u * u * p2 + u * u * u;
}

static double bezier_component_deriv(double p1, double p2, double u) {
	double one_minus_u = 1.0 - u;
	return 3.0 * one_minus_u * one_minus_u * p1 +
	       6.0 * one_minus_u * u * (p2 - p1) + 3.0 * u * u * (1.0 - p2);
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
	/* Newton-Raphson didn't converge (can happen near flat derivatives with
	 * overshoot control points) — fall back to bisection, which always
	 * converges for a monotonic X(u). */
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
		/* cheap, monotonic, close to picom's non-linear appear feel */
		return t * t * (3.0 - 2.0 * t);
	case SHALE_CURVE_CUBIC_BEZIER:
		return eval_cubic_bezier(curve, t);
	}
	return t;
}

/* Accepts "linear", "ease-out", or "cubic-bezier(x1,y1,x2,y2)". */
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
		*out = (struct shale_curve){
		    .kind = SHALE_CURVE_EASE_OUT_SMOOTHSTEP};
		return true;
	}
	double x1, y1, x2, y2;
	if (sscanf(text, "cubic-bezier(%lf,%lf,%lf,%lf)", &x1, &y1, &x2, &y2) ==
		4 ||
	    sscanf(text, "cubic-bezier( %lf , %lf , %lf , %lf )", &x1, &y1, &x2,
		   &y2) == 4) {
		if (x1 < 0.0 || x1 > 1.0 || x2 < 0.0 || x2 > 1.0) {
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
