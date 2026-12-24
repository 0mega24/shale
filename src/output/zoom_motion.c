// SPDX-License-Identifier: BSD-2-Clause
/* How the zoom moves: a ramp for the level and a spring for the view. Both know where they are at
 * each time, so the way is the same at each refresh rate. */
#include <math.h>

#include "shale.h"

#define SPRING_DONE 4.74 /* a critically damped spring has 5 % of its way left at this phase */

static double ramp_progress(const struct shale_ramp *ramp, uint32_t now) {
	uint32_t ms = shale_ms_since(ramp->start_ms, now);
	return ms < ramp->duration_ms ? (double)ms / ramp->duration_ms : 1;
}

bool shale_ramp_runs(const struct shale_ramp *ramp, uint32_t now) {
	return ramp_progress(ramp, now) < 1;
}

double shale_ramp_at(const struct shale_ramp *ramp, uint32_t now) {
	double t = ramp_progress(ramp, now);
	return t < 1 ? ramp->from + (ramp->to - ramp->from) * shale_curve_eval(ramp->curve, t)
		     : ramp->to;
}

/* In a ms. */
static double ramp_speed(const struct shale_ramp *ramp, uint32_t now) {
	double t = ramp_progress(ramp, now), step = 1e-3;
	if (t >= 1) {
		return 0;
	}
	double before = fmax(0, t - step), after = fmin(1, t + step);
	double way = shale_curve_eval(ramp->curve, after) - shale_curve_eval(ramp->curve, before);
	return way / (after - before) * (ramp->to - ramp->from) / ramp->duration_ms;
}

/* The curve with another start: it leaves with this slope, and arrives as before. */
static struct shale_curve leave_with(struct shale_curve curve, double slope) {
	if (curve.kind != SHALE_CURVE_CUBIC_BEZIER) {
		curve.x2 = 2.0 / 3;
		curve.y2 = curve.kind == SHALE_CURVE_LINEAR ? 2.0 / 3 : 1;
	}
	curve.kind = SHALE_CURVE_CUBIC_BEZIER;
	curve.x1 = 1.0 / 3;
	curve.y1 = slope / 3;
	return curve;
}

void shale_ramp_turn(struct shale_ramp *ramp, double to, uint32_t now, uint32_t duration_ms,
		     struct shale_curve curve) {
	double from = shale_ramp_at(ramp, now), speed = ramp_speed(ramp, now), way = to - from;
	if (speed != 0 && way != 0) {
		double slope = speed * duration_ms / way;
		if (slope > 3) { /* it would go past the end: so it takes less time */
			duration_ms = (uint32_t)fmax(1, 3 * way / speed);
			slope = 3;
		}
		curve = leave_with(curve, slope);
	}
	*ramp = (struct shale_ramp){
	    .from = from, .to = to, .start_ms = now, .duration_ms = duration_ms, .curve = curve};
}

/* NOLINTNEXTLINE(bugprone-easily-swappable-parameters) */
void shale_spring_step(struct shale_spring *spring, double to, double settle_ms, double ms) {
	double rate = SPRING_DONE / settle_ms, left = spring->at - to;
	double pull = spring->speed + rate * left, decay = exp(-rate * ms);
	spring->at = to + (left + pull * ms) * decay;
	spring->speed = (spring->speed - rate * pull * ms) * decay;
}
