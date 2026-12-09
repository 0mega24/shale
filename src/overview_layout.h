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
	uint32_t section_id;
	struct shale_overview_rect source;
	struct shale_overview_rect target;
};

struct shale_overview_layout_options {
	struct shale_overview_rect bounds;
	int outer_gap;
	int inner_gap;
	int section_gap;
	int section_label_height;
	int min_preview_short_edge;
	double max_preview_scale;
};

/* Section order is the order of each section_id's first appearance. Within a
 * section, grid placement follows source geometry (top-to-bottom, then
 * left-to-right) without reordering the caller's item array. */
bool shale_overview_layout_grid(struct shale_overview_layout_item *items, size_t count,
				const struct shale_overview_layout_options *options);

/* Preserve source-center relationships where possible. Falls back to the
 * deterministic packed grid when overlap removal cannot satisfy the bounds. */
bool shale_overview_layout_natural(struct shale_overview_layout_item *items, size_t count,
				   const struct shale_overview_layout_options *options);

/* A centered, single-row switcher. Caller order is the switch order. */
bool shale_overview_layout_filmstrip(struct shale_overview_layout_item *items, size_t count,
				     const struct shale_overview_layout_options *options);

#endif
