// SPDX-License-Identifier: BSD-2-Clause
#ifndef SHALE_GEOMETRY_H
#define SHALE_GEOMETRY_H

#include <math.h>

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
static inline int min_int(int a, int b) { return a < b ? a : b; }

static inline int positive_or_one(int v) { return v > 0 ? v : 1; }

static inline int positive_or_zero(int v) { return v > 0 ? v : 0; }

static inline double clamp_double(double v, double lo, double hi) {
	return v < lo ? lo : v > hi ? hi : v;
}

static inline double lerp(double a, double b, double t) { return a + (b - a) * t; }

#endif
