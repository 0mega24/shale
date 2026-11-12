#include "overview_layout.h"

#include <math.h>
#include <stdlib.h>

static int max_int(int a, int b) { return a > b ? a : b; }

static int round_positive(double value) {
	int rounded = (int)(value + 0.5);
	return max_int(rounded, 1);
}

static int short_edge(const struct shale_overview_rect *rect) {
	return rect->width < rect->height ? rect->width : rect->height;
}

static double fit_scale(const struct shale_overview_rect *source,
			struct shale_overview_rect bounds, double maximum) {
	if (source->width <= 0 || source->height <= 0 || bounds.width <= 0 ||
	    bounds.height <= 0) {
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

static bool valid_options(const struct shale_overview_layout_options *options,
			  size_t count) {
	return options != NULL && count > 0 && options->bounds.width > 0 &&
	       options->bounds.height > 0 && options->outer_gap >= 0 &&
	       options->inner_gap >= 0 && options->section_gap >= 0 &&
	       options->section_label_height >= 0 &&
	       options->min_preview_short_edge >= 0;
}

static bool section_seen_before(const struct shale_overview_layout_item *items,
				size_t at) {
	for (size_t i = 0; i < at; i++) {
		if (items[i].section_id == items[at].section_id) {
			return true;
		}
	}
	return false;
}

static int compare_source_position(
    size_t a, const struct shale_overview_layout_item *items, size_t b) {
	long ay = (long)items[a].source.y * 2 + items[a].source.height;
	long by = (long)items[b].source.y * 2 + items[b].source.height;
	if (ay != by) {
		return ay < by ? -1 : 1;
	}
	long ax = (long)items[a].source.x * 2 + items[a].source.width;
	long bx = (long)items[b].source.x * 2 + items[b].source.width;
	if (ax != bx) {
		return ax < bx ? -1 : 1;
	}
	if (items[a].id == items[b].id) {
		return 0;
	}
	return items[a].id < items[b].id ? -1 : 1;
}

static void stable_sort_indices(size_t *indices, size_t count,
				struct shale_overview_layout_item *items) {
	/* The card counts involved are small, and insertion sort is portable
	 * (no qsort_r variants) and stable. */
	for (size_t i = 1; i < count; i++) {
		size_t key = indices[i];
		size_t j = i;
		while (j > 0 && compare_source_position(key, items,
							indices[j - 1]) < 0) {
			indices[j] = indices[j - 1];
			j--;
		}
		indices[j] = key;
	}
}

static bool
layout_grid_section(struct shale_overview_layout_item *items, size_t *indices,
		    size_t count, struct shale_overview_rect bounds,
		    const struct shale_overview_layout_options *options) {
	int gap = options->inner_gap;
	int min_short_edge = options->min_preview_short_edge;
	double max_scale = options->max_preview_scale;
	if (count == 0 || bounds.width <= 0 || bounds.height <= 0) {
		return false;
	}
	stable_sort_indices(indices, count, items);

	size_t best_rows = 0;
	double best_scale = -1.0;
	for (size_t rows = 1; rows <= count; rows++) {
		size_t cols = (count + rows - 1) / rows;
		int usable_h = bounds.height - (int)(rows - 1) * gap;
		if (usable_h <= 0) {
			continue;
		}
		double scale = max_scale > 0.0 ? max_scale : 1e9;
		int sum_row_heights = 0;
		for (size_t row = 0; row < rows; row++) {
			size_t begin = row * cols;
			size_t end = begin + cols;
			if (end > count) {
				end = count;
			}
			long width_sum = 0;
			int max_height = 0;
			for (size_t i = begin; i < end; i++) {
				struct shale_overview_rect *s =
				    &items[indices[i]].source;
				width_sum += s->width;
				if (s->height > max_height) {
					max_height = s->height;
				}
			}
			int usable_w =
			    bounds.width - (int)(end - begin - 1) * gap;
			if (usable_w <= 0 || width_sum <= 0 ||
			    max_height <= 0) {
				scale = 0.0;
				break;
			}
			double ws = (double)usable_w / (double)width_sum;
			if (ws < scale) {
				scale = ws;
			}
			sum_row_heights += max_height;
		}
		if (sum_row_heights > 0) {
			double hs = (double)usable_h / (double)sum_row_heights;
			if (hs < scale) {
				scale = hs;
			}
		}
		bool readable = scale > 0.0;
		for (size_t i = 0; readable && i < count; i++) {
			struct shale_overview_rect *s =
			    &items[indices[i]].source;
			readable = fmin(s->width, s->height) * scale + 0.5 >=
				   min_short_edge;
		}
		if (readable && scale > best_scale) {
			best_scale = scale;
			best_rows = rows;
		}
	}
	if (best_rows == 0) {
		return false;
	}

	size_t cols = (count + best_rows - 1) / best_rows;
	int total_h = (int)(best_rows - 1) * gap;
	for (size_t row = 0; row < best_rows; row++) {
		int row_h = 0;
		size_t end = (row + 1) * cols;
		if (end > count) {
			end = count;
		}
		for (size_t i = row * cols; i < end; i++) {
			int h = round_positive(items[indices[i]].source.height *
					       best_scale);
			if (h > row_h) {
				row_h = h;
			}
		}
		total_h += row_h;
	}
	int y = bounds.y + (bounds.height - total_h) / 2;
	for (size_t row = 0; row < best_rows; row++) {
		size_t begin = row * cols;
		size_t end = begin + cols;
		if (end > count) {
			end = count;
		}
		int row_w = (int)(end - begin - 1) * gap;
		int row_h = 0;
		for (size_t i = begin; i < end; i++) {
			row_w += round_positive(items[indices[i]].source.width *
						best_scale);
			int h = round_positive(items[indices[i]].source.height *
					       best_scale);
			if (h > row_h) {
				row_h = h;
			}
		}
		int x = bounds.x + (bounds.width - row_w) / 2;
		for (size_t i = begin; i < end; i++) {
			struct shale_overview_layout_item *item =
			    &items[indices[i]];
			int width =
			    round_positive(item->source.width * best_scale);
			int height =
			    round_positive(item->source.height * best_scale);
			item->target = (struct shale_overview_rect){
			    .x = x,
			    .y = y + (row_h - height) / 2,
			    .width = width,
			    .height = height,
			};
			x += width + gap;
		}
		y += row_h + gap;
	}
	return true;
}

static bool rects_overlap(struct shale_overview_rect a,
			  struct shale_overview_rect b, int gap) {
	return a.x + a.width + gap > b.x && b.x + b.width + gap > a.x &&
	       a.y + a.height + gap > b.y && b.y + b.height + gap > a.y;
}

static void clamp_rect(struct shale_overview_rect *r,
		       struct shale_overview_rect bounds) {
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

static bool
layout_natural_section(struct shale_overview_layout_item *items,
		       size_t *indices, size_t count,
		       struct shale_overview_rect bounds,
		       const struct shale_overview_layout_options *options) {
	int gap = options->inner_gap;
	int min_short_edge = options->min_preview_short_edge;
	double max_scale = options->max_preview_scale;
	long long source_area = 0;
	int min_x = 0, min_y = 0, max_x = 0, max_y = 0;
	for (size_t i = 0; i < count; i++) {
		struct shale_overview_rect s = items[indices[i]].source;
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
	double scale = sqrt((double)bounds.width * bounds.height * 0.72 /
			    (double)source_area);
	if (max_scale > 0.0 && scale > max_scale) {
		scale = max_scale;
	}
	for (size_t i = 0; i < count; i++) {
		struct shale_overview_rect s = items[indices[i]].source;
		double fit = fit_scale(&s, bounds, max_scale);
		if (fit < scale) {
			scale = fit;
		}
	}
	if (scale <= 0.0) {
		return false;
	}
	for (size_t i = 0; i < count; i++) {
		struct shale_overview_layout_item *item = &items[indices[i]];
		int w = round_positive(item->source.width * scale);
		int h = round_positive(item->source.height * scale);
		if ((w < h ? w : h) < min_short_edge) {
			return false;
		}
		double nx = max_x == min_x
				? 0.5
				: ((item->source.x + item->source.width / 2.0) -
				   min_x) /
				      (double)(max_x - min_x);
		double ny =
		    max_y == min_y
			? 0.5
			: ((item->source.y + item->source.height / 2.0) -
			   min_y) /
			      (double)(max_y - min_y);
		item->target = (struct shale_overview_rect){
		    .x = bounds.x + (int)lround(nx * bounds.width) - w / 2,
		    .y = bounds.y + (int)lround(ny * bounds.height) - h / 2,
		    .width = w,
		    .height = h,
		};
		clamp_rect(&item->target, bounds);
	}
	for (int pass = 0; pass < 192; pass++) {
		bool moved = false;
		for (size_t a = 0; a < count; a++) {
			for (size_t b = a + 1; b < count; b++) {
				struct shale_overview_rect *ra =
				    &items[indices[a]].target;
				struct shale_overview_rect *rb =
				    &items[indices[b]].target;
				if (!rects_overlap(*ra, *rb, gap)) {
					continue;
				}
				int ox = (ra->x + ra->width + gap) - rb->x;
				int oy = (ra->y + ra->height + gap) - rb->y;
				if (ox <= oy) {
					int push = ox / 2 + 1;
					if (ra->x + ra->width / 2 <=
					    rb->x + rb->width / 2) {
						ra->x -= push;
						rb->x += push;
					} else {
						ra->x += push;
						rb->x -= push;
					}
				} else {
					int push = oy / 2 + 1;
					if (ra->y + ra->height / 2 <=
					    rb->y + rb->height / 2) {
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
			if (rects_overlap(items[indices[a]].target,
					  items[indices[b]].target, gap)) {
				return false;
			}
		}
	}
	return true;
}

bool shale_overview_layout_grid(
    struct shale_overview_layout_item *items, size_t count,
    const struct shale_overview_layout_options *options) {
	if (items == NULL || !valid_options(options, count)) {
		return false;
	}
	size_t section_count = 0;
	for (size_t i = 0; i < count; i++) {
		if (!section_seen_before(items, i)) {
			section_count++;
		}
	}
	int content_x = options->bounds.x + options->outer_gap;
	int content_y = options->bounds.y + options->outer_gap;
	int content_w = options->bounds.width - options->outer_gap * 2;
	int content_h = options->bounds.height - options->outer_gap * 2;
	int reserved = (int)(section_count - 1) * options->section_gap +
		       (int)section_count * options->section_label_height;
	if (content_w <= 0 || content_h <= reserved) {
		return false;
	}
	int cards_height = content_h - reserved;
	int base_height = cards_height / (int)section_count;
	int remainder = cards_height % (int)section_count;
	int section_y = content_y;
	size_t section_index = 0;
	size_t *indices = calloc(count, sizeof(*indices));
	if (indices == NULL) {
		return false;
	}

	for (size_t first = 0; first < count; first++) {
		if (section_seen_before(items, first)) {
			continue;
		}
		size_t in_section = 0;
		for (size_t i = first; i < count; i++) {
			if (items[i].section_id == items[first].section_id) {
				indices[in_section++] = i;
			}
		}
		int height =
		    base_height + (section_index < (size_t)remainder ? 1 : 0);
		struct shale_overview_rect section_bounds = {
		    .x = content_x,
		    .y = section_y + options->section_label_height,
		    .width = content_w,
		    .height = height,
		};
		if (!layout_grid_section(items, indices, in_section,
					 section_bounds, options)) {
			free(indices);
			return false;
		}
		section_y += options->section_label_height + height +
			     options->section_gap;
		section_index++;
	}
	free(indices);
	return true;
}

bool shale_overview_layout_natural(
    struct shale_overview_layout_item *items, size_t count,
    const struct shale_overview_layout_options *options) {
	if (items == NULL || !valid_options(options, count)) {
		return false;
	}
	size_t section_count = 0;
	for (size_t i = 0; i < count; i++) {
		if (!section_seen_before(items, i)) {
			section_count++;
		}
	}
	int content_x = options->bounds.x + options->outer_gap;
	int content_y = options->bounds.y + options->outer_gap;
	int content_w = options->bounds.width - options->outer_gap * 2;
	int content_h = options->bounds.height - options->outer_gap * 2;
	int reserved = (int)(section_count - 1) * options->section_gap +
		       (int)section_count * options->section_label_height;
	if (content_w <= 0 || content_h <= reserved) {
		return false;
	}
	int cards_h = content_h - reserved;
	int base_h = cards_h / (int)section_count;
	int remainder = cards_h % (int)section_count;
	size_t *indices = calloc(count, sizeof(*indices));
	if (indices == NULL) {
		return false;
	}
	int section_y = content_y;
	size_t section_index = 0;
	bool ok = true;
	for (size_t first = 0; first < count && ok; first++) {
		if (section_seen_before(items, first)) {
			continue;
		}
		size_t in_section = 0;
		for (size_t i = first; i < count; i++) {
			if (items[i].section_id == items[first].section_id) {
				indices[in_section++] = i;
			}
		}
		int height =
		    base_h + (section_index < (size_t)remainder ? 1 : 0);
		struct shale_overview_rect bounds = {
		    .x = content_x,
		    .y = section_y + options->section_label_height,
		    .width = content_w,
		    .height = height,
		};
		ok = layout_natural_section(items, indices, in_section, bounds,
					    options);
		section_y += options->section_label_height + height +
			     options->section_gap;
		section_index++;
	}
	free(indices);
	if (!ok) {
		return shale_overview_layout_grid(items, count, options);
	}
	return true;
}

bool shale_overview_layout_filmstrip(
    struct shale_overview_layout_item *items, size_t count,
    const struct shale_overview_layout_options *options) {
	if (items == NULL || !valid_options(options, count)) {
		return false;
	}
	int content_w = options->bounds.width - options->outer_gap * 2 -
			(int)(count - 1) * options->inner_gap;
	int content_h = options->bounds.height - options->outer_gap * 2;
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
		double height_scale =
		    (double)content_h / items[i].source.height;
		if (height_scale < scale) {
			scale = height_scale;
		}
	}
	if (options->max_preview_scale > 0.0 &&
	    options->max_preview_scale < scale) {
		scale = options->max_preview_scale;
	}
	if (scale <= 0.0) {
		return false;
	}
	int total_width = (int)(count - 1) * options->inner_gap;
	for (size_t i = 0; i < count; i++) {
		int width = round_positive(items[i].source.width * scale);
		int height = round_positive(items[i].source.height * scale);
		struct shale_overview_rect fitted = {0, 0, width, height};
		if (short_edge(&fitted) < options->min_preview_short_edge) {
			return false;
		}
		total_width += width;
	}
	int x = options->bounds.x + (options->bounds.width - total_width) / 2;
	for (size_t i = 0; i < count; i++) {
		int width = round_positive(items[i].source.width * scale);
		int height = round_positive(items[i].source.height * scale);
		items[i].target = (struct shale_overview_rect){
		    .x = x,
		    .y = options->bounds.y +
			 (options->bounds.height - height) / 2,
		    .width = width,
		    .height = height,
		};
		x += width + options->inner_gap;
	}
	return true;
}
