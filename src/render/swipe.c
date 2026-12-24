// SPDX-License-Identifier: BSD-2-Clause
/* A swipe that something on the screen follows. It gives a progress from 0 to 1, first by the way
 * of the fingers, and from the release on by the clock, with the speed that the fingers had. */
#include <math.h>

#include "shale.h"

/* shortcut: guesses, as those of gesture() in gestures.c. Settings if they do not fit a real
 * touchpad. */
#define SPEED_MS 60   /* the speed is that of the last events in about this time */
#define FLICK 0.0015  /* progress in a ms: this fast, a short way is enough */
#define GIVE 0.1      /* the most that it goes where nothing is */
#define SETTLE_MS 250 /* the longest time from the release to the end */
#define SETTLE_MIN_MS 40
#define SAMPLE 0.01 /* of the time, to each side: the speed of a curve */

/* Where nothing is it goes slower and slower. */
static double give(double way) { return GIVE * way / (GIVE + fabs(way)); }

static double fingers_progress(const struct shale_swipe *swipe) {
	double way = swipe->moved / swipe->distance;
	if (!swipe->open || way < 0) {
		return give(way);
	}
	return way > 1 ? 1 + give(way - 1) : way;
}

/* NOLINTNEXTLINE(bugprone-easily-swappable-parameters) */
void shale_swipe_move(struct shale_swipe *swipe, double by, uint32_t time) {
	uint32_t ms = time - swipe->time;
	double before = fingers_progress(swipe);
	swipe->moved += by;
	if (swipe->time != 0 && ms > 0) {
		double now = (fingers_progress(swipe) - before) / ms;
		double weight = swipe->speed == 0 ? 1 : fmin(1, (double)ms / SPEED_MS);
		swipe->speed += (now - swipe->speed) * weight;
	}
	swipe->time = time;
}

/* Fingers that rested before they let go have none. */
static double last_speed(const struct shale_swipe *swipe, uint32_t time) {
	return time - swipe->time < SPEED_MS ? swipe->speed : 0;
}

double shale_swipe_heading(const struct shale_swipe *swipe, uint32_t time) {
	return fingers_progress(swipe) + last_speed(swipe, time) * SETTLE_MS;
}

/* NOLINTNEXTLINE(bugprone-easily-swappable-parameters) */
void shale_swipe_settle(struct shale_swipe *swipe, double speed, uint32_t max_ms, uint32_t now) {
	double left = (swipe->goes ? 1 : 0) - fingers_progress(swipe);
	/* The curve has the speed of the fingers at its start and rests at its end. With a slope of
	 * more than 3 it goes past the end, so a fast swipe takes less time. */
	double toward =
	    left != 0 ? fmax(0, speed / left) : 0; /* of the way that is left, in a ms */
	double ms = toward > 0 ? fmin(max_ms, 3 / toward) : max_ms;
	double slope = fmin(3, toward * fmax(SETTLE_MIN_MS, ms));
	struct shale_curve curve = {.kind = SHALE_CURVE_CUBIC_BEZIER,
				    .x1 = 1.0 / 3,
				    .y1 = slope / 3,
				    .x2 = 2.0 / 3,
				    .y2 = 1};
	swipe->settle =
	    (struct shale_animation_state){.active = true,
					   .start_ms = now,
					   .duration_ms = (uint32_t)fmax(SETTLE_MIN_MS, ms),
					   .curve = curve};
}

/* NOLINTNEXTLINE(bugprone-easily-swappable-parameters) */
void shale_swipe_release(struct shale_swipe *swipe, uint32_t time, uint32_t now) {
	double speed = last_speed(swipe, time);
	swipe->goes =
	    swipe->open && (fabs(speed) > FLICK ? speed > 0 : fingers_progress(swipe) > 0.5);
	shale_swipe_settle(swipe, speed, SETTLE_MS, now);
}

double shale_swipe_progress(const struct shale_swipe *swipe, uint32_t now) {
	double from = fingers_progress(swipe);
	if (!swipe->settle.active) {
		return from;
	}
	double t =
	    shale_curve_eval(swipe->settle.curve, shale_animation_progress(&swipe->settle, now));
	return from + ((swipe->goes ? 1 : 0) - from) * t;
}

bool shale_swipe_settles(const struct shale_swipe *swipe, uint32_t now) {
	return swipe->settle.active && shale_animation_progress(&swipe->settle, now) < 1;
}

double shale_swipe_settle_speed(const struct shale_swipe *swipe, uint32_t now) {
	double at = shale_animation_progress(&swipe->settle, now);
	double before = fmax(0, at - SAMPLE), after = fmin(1, at + SAMPLE);
	double way = shale_curve_eval(swipe->settle.curve, after) -
		     shale_curve_eval(swipe->settle.curve, before);
	return ((swipe->goes ? 1 : 0) - fingers_progress(swipe)) * way / (after - before) /
	       swipe->settle.duration_ms;
}
