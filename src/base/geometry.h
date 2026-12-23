// SPDX-License-Identifier: BSD-2-Clause
#ifndef SHALE_GEOMETRY_H
#define SHALE_GEOMETRY_H

#include <math.h>
#include <wlr/util/box.h>

/* Small value types that stand in for adjacent same-typed parameters. */
struct shale_ipoint {
	int x;
	int y;
};
struct shale_dpoint {
	double x;
	double y;
};
struct shale_isize {
	int width;
	int height;
};

static inline int clamp_int(int v, int lo, int hi) { return v < lo ? lo : v > hi ? hi : v; }

static inline int max_int(int a, int b) { return a > b ? a : b; }

static inline int positive_or_one(int v) { return v > 0 ? v : 1; }

static inline int positive_or_zero(int v) { return v > 0 ? v : 0; }

/* box without a border of this width; at least 1x1. */
static inline struct wlr_box box_inset(struct wlr_box box, int by) {
	return (struct wlr_box){box.x + by, box.y + by, positive_or_one(box.width - by * 2),
				positive_or_one(box.height - by * 2)};
}

static inline struct wlr_box box_center_in(struct wlr_box box, struct wlr_box bounds) {
	box.x = bounds.x + (bounds.width - box.width) / 2;
	box.y = bounds.y + (bounds.height - box.height) / 2;
	return box;
}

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
