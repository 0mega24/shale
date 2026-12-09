// SPDX-License-Identifier: BSD-2-Clause
#ifndef SHALE_GEOMETRY_H
#define SHALE_GEOMETRY_H

#include <math.h>
#include <wlr/util/box.h>

static inline int clamp_int(int v, int lo, int hi) { return v < lo ? lo : v > hi ? hi : v; }

static inline int max_int(int a, int b) { return a > b ? a : b; }

static inline int positive_or_one(int v) { return v > 0 ? v : 1; }

static inline int positive_or_zero(int v) { return v > 0 ? v : 0; }

static inline double clamp_double(double v, double lo, double hi) {
	return v < lo ? lo : v > hi ? hi : v;
}

static inline double lerp(double a, double b, double t) { return a + (b - a) * t; }

static inline struct wlr_box lerp_box(struct wlr_box a, struct wlr_box b, double t) {
	return (struct wlr_box){
	    .x = (int)lround(lerp(a.x, b.x, t)),
	    .y = (int)lround(lerp(a.y, b.y, t)),
	    .width = (int)lround(lerp(a.width, b.width, t)),
	    .height = (int)lround(lerp(a.height, b.height, t)),
	};
}

#endif
