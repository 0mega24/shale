// SPDX-License-Identifier: BSD-2-Clause
#include "base/geometry.h"
#include "overview_layout.h"

#include <math.h>
#include <stdlib.h>
#include <string.h>

#define NAME_WIDTH 4 /* room for a name beside a thumbnail, in label heights */

static int round_positive(double value) {
	int rounded = (int)(value + 0.5);
	return max_int(rounded, 1);
}

static double fit_scale(const struct shale_overview_rect *source, struct shale_overview_rect bounds,
			double maximum) {
	if (source->width <= 0 || source->height <= 0 || bounds.width <= 0 || bounds.height <= 0) {
		return 0.0;
	}
	double sx = (double)bounds.width / source->width;
	double sy = (double)bounds.height / source->height;
	double scale = sx < sy ? sx : sy;
	if (maximum > 0.0 && scale > maximum) {
		scale = maximum;
	}
	return scale;
}

static bool valid_options(const struct shale_overview_layout_options *options, size_t count) {
	return options != NULL && count > 0 && options->bounds.width > 0 &&
	       options->bounds.height > 0 && options->outer_gap >= 0 && options->inner_gap >= 0 &&
	       options->workspace_gap >= 0 && options->workspace_label_height >= 0;
}

/* From left to right by the left edge, then from top to bottom. */
static int compare_place(const struct shale_overview_layout_item *a,
			 const struct shale_overview_layout_item *b) {
	const int order[] = {a->source.x - b->source.x, a->source.y - b->source.y,
			     a->id < b->id ? -1 : a->id > b->id};
	for (size_t i = 0; i < sizeof(order) / sizeof(order[0]); i++) {
		if (order[i] != 0) {
			return order[i];
		}
	}
	return 0;
}

/* The items of a subspace stay together, in the order in which the subspaces come. */
static void sort_items(struct shale_overview_layout_item **order, size_t count) {
	size_t begin = 0;
	while (begin < count) {
		size_t end = begin;
		for (size_t i = begin; i < count; i++) {
			struct shale_overview_layout_item *item = order[i];
			if (item->subspace_id != order[begin]->subspace_id) {
				continue;
			}
			memmove((void *)&order[end + 1], (const void *)&order[end],
				(i - end) * sizeof(struct shale_overview_layout_item *));
			order[end++] = item;
		}
		for (size_t i = begin + 1; i < end; i++) {
			struct shale_overview_layout_item *item = order[i];
			size_t j = i;
			for (; j > begin && compare_place(item, order[j - 1]) < 0; j--) {
				order[j] = order[j - 1];
			}
			order[j] = item;
		}
		begin = end;
	}
}

struct row {
	size_t end;
	int width, height;
};

/* Fills one row from `begin` on. A subspace that does not fit in the rest of a row starts the next
 * one, and one that is wider than a row goes on in the next. The first item is always in it. */
static struct row take_row(struct shale_overview_layout_item **order, size_t begin, size_t count,
			   const struct shale_overview_layout_options *options, double scale) {
	int room = options->bounds.width - options->outer_gap * 2;
	struct row row = {.end = begin};
	size_t start = begin;	/* of the last subspace in the row */
	struct row whole = row; /* without that subspace */
	for (size_t i = begin; i < count; i++) {
		bool other = i > begin && order[i]->subspace_id != order[i - 1]->subspace_id;
		if (other) {
			whole = row;
			start = i;
		}
		int gap = other ? options->workspace_gap : options->inner_gap;
		int width = row.width + (i > begin ? gap : 0) +
			    round_positive(order[i]->source.width * scale);
		if (i > begin && width > room) {
			return start > begin ? whole : row;
		}
		row.width = width;
		row.height = max_int(row.height, round_positive(order[i]->source.height * scale));
		row.end = i + 1;
	}
	return row;
}

/* The height of all rows at this scale, or -1 when an item is wider than the monitor. With place
 * the items get their targets, from `y` on. */
static int flow(struct shale_overview_layout_item **order, size_t count,
		const struct shale_overview_layout_options *options, double scale, bool place,
		int y) {
	int top = y;
	for (size_t begin = 0; begin < count;) {
		struct row row = take_row(order, begin, count, options, scale);
		if (row.width > options->bounds.width - options->outer_gap * 2) {
			return -1;
		}
		y += (begin > 0 ? options->inner_gap : 0) + options->workspace_label_height;
		int x = options->bounds.x + (options->bounds.width - row.width) / 2;
		for (size_t i = begin; place && i < row.end; i++) {
			int width = round_positive(order[i]->source.width * scale);
			int height = round_positive(order[i]->source.height * scale);
			order[i]->target = (struct shale_overview_rect){
			    x, y + (row.height - height) / 2, width, height};
			bool last =
			    i + 1 < count && order[i + 1]->subspace_id != order[i]->subspace_id;
			x += width + (last ? options->workspace_gap : options->inner_gap);
		}
		y += row.height;
		begin = row.end;
	}
	return y - top;
}

bool shale_overview_layout_rows(struct shale_overview_layout_item *items, size_t count,
				const struct shale_overview_layout_options *options) {
	if (items == NULL || !valid_options(options, count)) {
		return false;
	}
	struct shale_overview_layout_item **order = (struct shale_overview_layout_item **)calloc(
	    count, sizeof(struct shale_overview_layout_item *));
	if (order == NULL) {
		return false;
	}
	for (size_t i = 0; i < count; i++) {
		order[i] = &items[i];
	}
	sort_items(order, count);
	int room = options->bounds.height - options->outer_gap * 2;
	double fits = 0.0, high = options->max_card_scale > 0.0 ? options->max_card_scale : 8.0;
	double scale = high;
	for (int i = 0; i < 24; i++) {
		int height = flow(order, count, options, scale, false, 0);
		if (height >= 0 && height <= room) {
			fits = scale;
		} else {
			high = scale;
		}
		if (fits == high) {
			break;
		}
		scale = (fits + high) / 2.0;
	}
	if (fits > 0.0) {
		int height = flow(order, count, options, fits, false, 0);
		flow(order, count, options, fits, true,
		     options->bounds.y + (options->bounds.height - height) / 2);
	}
	free((void *)order);
	return fits > 0.0;
}

static bool rects_overlap(struct shale_overview_rect a, struct shale_overview_rect b, int gap) {
	return a.x + a.width + gap > b.x && b.x + b.width + gap > a.x &&
	       a.y + a.height + gap > b.y && b.y + b.height + gap > a.y;
}

static void clamp_rect(struct shale_overview_rect *r, struct shale_overview_rect bounds) {
	if (r->x < bounds.x) {
		r->x = bounds.x;
	}
	if (r->y < bounds.y) {
		r->y = bounds.y;
	}
	if (r->x + r->width > bounds.x + bounds.width) {
		r->x = bounds.x + bounds.width - r->width;
	}
	if (r->y + r->height > bounds.y + bounds.height) {
		r->y = bounds.y + bounds.height - r->height;
	}
}

/* All at one scale, in the places that they have to each other. They can cover each other. */
static bool place_at_scale(struct shale_overview_layout_item *items, size_t count,
			   struct shale_overview_rect bounds, double max_scale) {
	long long source_area = 0;
	int min_x = 0, min_y = 0, max_x = 0, max_y = 0;
	for (size_t i = 0; i < count; i++) {
		struct shale_overview_rect s = items[i].source;
		if (i == 0) {
			min_x = s.x;
			min_y = s.y;
			max_x = s.x + s.width;
			max_y = s.y + s.height;
		} else {
			if (s.x < min_x) {
				min_x = s.x;
			}
			if (s.y < min_y) {
				min_y = s.y;
			}
			if (s.x + s.width > max_x) {
				max_x = s.x + s.width;
			}
			if (s.y + s.height > max_y) {
				max_y = s.y + s.height;
			}
		}
		source_area += (long long)s.width * s.height;
	}
	if (source_area <= 0) {
		return false;
	}
	double scale = sqrt((double)bounds.width * bounds.height * 0.72 / (double)source_area);
	if (max_scale > 0.0 && scale > max_scale) {
		scale = max_scale;
	}
	for (size_t i = 0; i < count; i++) {
		struct shale_overview_rect s = items[i].source;
		double fit = fit_scale(&s, bounds, max_scale);
		if (fit < scale) {
			scale = fit;
		}
	}
	if (scale <= 0.0) {
		return false;
	}
	for (size_t i = 0; i < count; i++) {
		struct shale_overview_layout_item *item = &items[i];
		int w = round_positive(item->source.width * scale);
		int h = round_positive(item->source.height * scale);
		double nx = max_x == min_x ? 0.5
					   : ((item->source.x + item->source.width / 2.0) - min_x) /
						 (double)(max_x - min_x);
		double ny = max_y == min_y
				? 0.5
				: ((item->source.y + item->source.height / 2.0) - min_y) /
				      (double)(max_y - min_y);
		item->target = (struct shale_overview_rect){
		    .x = bounds.x + (int)lround(nx * bounds.width) - w / 2,
		    .y = bounds.y + (int)lround(ny * bounds.height) - h / 2,
		    .width = w,
		    .height = h,
		};
		clamp_rect(&item->target, bounds);
	}
	return true;
}

/* They move apart until none covers another. False: there is no room for that. */
static bool push_apart(struct shale_overview_layout_item *items, size_t count,
		       struct shale_overview_rect bounds, int gap) {
	for (int pass = 0; pass < 192; pass++) {
		bool moved = false;
		for (size_t a = 0; a < count; a++) {
			for (size_t b = a + 1; b < count; b++) {
				struct shale_overview_rect *ra = &items[a].target;
				struct shale_overview_rect *rb = &items[b].target;
				if (!rects_overlap(*ra, *rb, gap)) {
					continue;
				}
				int ox = (ra->x + ra->width + gap) - rb->x;
				int oy = (ra->y + ra->height + gap) - rb->y;
				if (ox <= oy) {
					int push = ox / 2 + 1;
					if (ra->x + ra->width / 2 <= rb->x + rb->width / 2) {
						ra->x -= push;
						rb->x += push;
					} else {
						ra->x += push;
						rb->x -= push;
					}
				} else {
					int push = oy / 2 + 1;
					if (ra->y + ra->height / 2 <= rb->y + rb->height / 2) {
						ra->y -= push;
						rb->y += push;
					} else {
						ra->y += push;
						rb->y -= push;
					}
				}
				clamp_rect(ra, bounds);
				clamp_rect(rb, bounds);
				moved = true;
			}
		}
		if (!moved) {
			return true;
		}
	}
	for (size_t a = 0; a < count; a++) {
		for (size_t b = a + 1; b < count; b++) {
			if (rects_overlap(items[a].target, items[b].target, gap)) {
				return false;
			}
		}
	}
	return true;
}

bool shale_overview_layout_spread(struct shale_overview_layout_item *items, size_t count,
				  const struct shale_overview_layout_options *options) {
	if (items == NULL || !valid_options(options, count)) {
		return false;
	}
	const struct shale_overview_rect bounds = {options->bounds.x + options->outer_gap,
						   options->bounds.y + options->outer_gap,
						   options->bounds.width - options->outer_gap * 2,
						   options->bounds.height - options->outer_gap * 2};
	return (place_at_scale(items, count, bounds, options->max_card_scale) &&
		push_apart(items, count, bounds, options->inner_gap)) ||
	       shale_overview_layout_rows(items, count, options);
}

bool shale_overview_layout_filmstrip(struct shale_overview_layout_item *items, size_t count,
				     const struct shale_overview_layout_options *options) {
	if (items == NULL || !valid_options(options, count)) {
		return false;
	}
	/* Many windows: at least half of the width is for them. */
	int gap = min_int(options->inner_gap,
			  (options->bounds.width - options->outer_gap * 2) / 2 / (int)count);
	int content_w = options->bounds.width - options->outer_gap * 2 - (int)(count - 1) * gap;
	int content_h = options->bounds.height -
			max_int(options->outer_gap, options->workspace_label_height) * 2;
	if (content_w <= 0 || content_h <= 0) {
		return false;
	}
	double width_sum = 0.0;
	for (size_t i = 0; i < count; i++) {
		if (items[i].source.width <= 0 || items[i].source.height <= 0) {
			return false;
		}
		width_sum += items[i].source.width;
	}
	double scale = (double)content_w / width_sum;
	for (size_t i = 0; i < count; i++) {
		double height_scale = (double)content_h / items[i].source.height;
		if (height_scale < scale) {
			scale = height_scale;
		}
	}
	if (options->max_card_scale > 0.0 && options->max_card_scale < scale) {
		scale = options->max_card_scale;
	}
	if (scale <= 0.0) {
		return false;
	}
	/* Down, so that all of them together are not wider than the room. */
	int total_width = (int)(count - 1) * gap;
	for (size_t i = 0; i < count; i++) {
		int width = max_int((int)(items[i].source.width * scale + 1e-6), 1);
		total_width += width;
	}
	int x = options->bounds.x + (options->bounds.width - total_width) / 2;
	for (size_t i = 0; i < count; i++) {
		int width = max_int((int)(items[i].source.width * scale + 1e-6), 1);
		int height = round_positive(items[i].source.height * scale);
		items[i].target = (struct shale_overview_rect){
		    .x = x,
		    .y = options->bounds.y + (options->bounds.height - height) / 2,
		    .width = width,
		    .height = height,
		};
		x += width + gap;
	}
	return true;
}

double shale_overview_layout_strip(struct shale_overview_rect *thumbnails, size_t count,
				   size_t current, const struct shale_overview_strip *strip) {
	const struct shale_overview_rect *bounds = &strip->bounds;
	bool down = strip->vertical;
	int room = down ? strip->label_height * NAME_WIDTH : strip->label_height;
	int gaps = (int)(count - 1) * strip->gap;
	int free_width = bounds->width - strip->outer_gap * 2 - (down ? room : gaps);
	int free_height = bounds->height - strip->outer_gap * 2 - (down ? gaps : room);
	double fit_width = (double)free_width / strip->width / (down ? 1.0 : (double)count);
	double fit_height = (double)free_height / strip->height / (down ? (double)count : 1.0);
	double along = down ? fit_height : fit_width, across = down ? fit_width : fit_height;
	double scale = fmin(fmax(along, strip->min_scale), fmax(across, 0.05));
	/* Rounded up, they would not fit. */
	int width = max_int((int)(strip->width * scale + 1e-6), 1);
	int height = max_int((int)(strip->height * scale + 1e-6), 1);
	int x = bounds->x + (bounds->width - width) / 2;
	int y = bounds->y + (bounds->height - height) / 2;
	int step = (down ? height : width) + strip->gap;
	bool fits = step * (int)count - strip->gap <=
		    (down ? bounds->height : bounds->width) - strip->outer_gap * 2;
	int before = fits ? (step * ((int)count - 1)) / 2 : step * (int)current;
	if (down) {
		x = max_int(x, bounds->x + strip->outer_gap + room);
		y -= before;
	} else {
		x -= before;
		y += room / 2;
	}
	for (size_t i = 0; i < count; i++) {
		thumbnails[i] = (struct shale_overview_rect){x, y, width, height};
		*(down ? &y : &x) += step;
	}
	return (double)width / strip->width;
}
