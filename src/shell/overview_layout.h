// SPDX-License-Identifier: BSD-2-Clause
#ifndef SHALE_OVERVIEW_LAYOUT_H
#define SHALE_OVERVIEW_LAYOUT_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

struct shale_overview_rect {
	int x;
	int y;
	int width;
	int height;
};

struct shale_overview_layout_item {
	uint32_t id;
	uint32_t subspace_id;
	struct shale_overview_rect source;
	struct shale_overview_rect target;
};

struct shale_overview_layout_options {
	struct shale_overview_rect bounds;
	int outer_gap;
	int inner_gap;
	int workspace_gap;
	int workspace_label_height;
	double max_card_scale;
};

/* All windows of a monitor, as large as fits: from left to right by their places, and those of one
 * subspace together. The subspaces keep the order of the items. */
bool shale_overview_layout_rows(struct shale_overview_layout_item *items, size_t count,
				const struct shale_overview_layout_options *options);

/* The windows of one subspace, so that none covers another. They keep their places to each other
 * where possible, and are in rows when they do not fit so. */
bool shale_overview_layout_spread(struct shale_overview_layout_item *items, size_t count,
				  const struct shale_overview_layout_options *options);

struct shale_overview_strip {
	struct shale_overview_rect bounds; /* the free area of the monitor */
	int width, height;		   /* of the monitor */
	int outer_gap, gap, label_height;
	double min_scale; /* smaller is not readable: then not all thumbnails fit */
	bool vertical;	  /* from top to bottom */
};

/* The workspaces of one monitor in a line, each a small copy of the monitor with room for its name:
 * above it, or beside it when the line goes down. All of them when they fit, else the one at
 * `current` is in the middle and the outer ones are past the edge. Returns the scale. */
double shale_overview_layout_strip(struct shale_overview_rect *thumbnails, size_t count,
				   size_t current, const struct shale_overview_strip *strip);

/* A centered, single-row switcher, with room for a name below each window. The order is the one of
 * the caller. */
bool shale_overview_layout_filmstrip(struct shale_overview_layout_item *items, size_t count,
				     const struct shale_overview_layout_options *options);

#endif
