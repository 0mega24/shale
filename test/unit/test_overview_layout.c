// SPDX-License-Identifier: BSD-2-Clause
#include <assert.h>
#include <math.h>
#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "shell/overview_layout.h"

static const struct shale_overview_layout_options base_options = {
    .bounds = {0, 0, 1920, 1080},
    .outer_gap = 32,
    .inner_gap = 20,
    .workspace_gap = 32,
    .workspace_label_height = 24,
    .max_card_scale = 1.0,
};

static bool overlaps(struct shale_overview_rect a, struct shale_overview_rect b, int gap) {
	return !(a.x + a.width + gap <= b.x || a.x >= b.x + b.width + gap ||
		 a.y + a.height + gap <= b.y || a.y >= b.y + b.height + gap);
}

static void assert_valid(const struct shale_overview_layout_item *items, size_t count,
			 const struct shale_overview_layout_options *options, bool check_aspect) {
	for (size_t i = 0; i < count; i++) {
		const struct shale_overview_rect *source = &items[i].source;
		const struct shale_overview_rect *target = &items[i].target;
		assert(target->width > 0 && target->height > 0);
		assert(target->x >= options->bounds.x);
		assert(target->y >= options->bounds.y);
		assert(target->x + target->width <= options->bounds.x + options->bounds.width);
		assert(target->y + target->height <= options->bounds.y + options->bounds.height);
		if (check_aspect) {
			double source_aspect = (double)source->width / source->height;
			double target_aspect = (double)target->width / target->height;
			assert(fabs(source_aspect - target_aspect) < 0.03);
		}
		for (size_t j = i + 1; j < count; j++) {
			assert(!overlaps(*target, items[j].target, options->inner_gap));
		}
	}
}

static void test_spread_keeps_places(void) {
	struct shale_overview_layout_item items[] = {
	    {1, 1, {0, 0, 1100, 700}, {0}},
	    {2, 1, {1000, 0, 800, 600}, {0}},
	    {3, 1, {0, 600, 800, 480}, {0}},
	    {4, 1, {1000, 500, 800, 580}, {0}},
	};
	assert(shale_overview_layout_spread(items, 4, &base_options));
	assert_valid(items, 4, &base_options, true);
	assert(items[0].target.x < items[1].target.x && items[2].target.x < items[3].target.x);
	assert(items[0].target.y < items[2].target.y && items[1].target.y < items[3].target.y);
}

static void test_spread_of_monocle(void) {
	struct shale_overview_layout_item items[5];
	for (uint32_t i = 0; i < 5; i++) {
		items[i] = (struct shale_overview_layout_item){i + 1, 1, {0, 0, 1920, 1080}, {0}};
	}
	assert(shale_overview_layout_spread(items, 5, &base_options));
	assert_valid(items, 5, &base_options, true);
}

static void test_rows_order(void) {
	/* A tall window at the left of two that are one above the other, and a second subspace. */
	struct shale_overview_layout_item items[] = {
	    {1, 1, {960, 540, 960, 540}, {0}},
	    {2, 2, {0, 0, 1920, 1080}, {0}},
	    {3, 1, {0, 0, 960, 1080}, {0}},
	    {4, 1, {960, 0, 960, 540}, {0}},
	};
	assert(shale_overview_layout_rows(items, 4, &base_options));
	assert_valid(items, 4, &base_options, true);
	assert(items[2].target.x < items[3].target.x && items[3].target.x < items[0].target.x);
	/* The second subspace is after the first one: beside it, or in the next row. */
	assert(items[1].target.x > items[0].target.x || items[1].target.y > items[0].target.y);
}

static void test_rows_use_the_monitor(void) {
	struct shale_overview_layout_item items[6];
	for (uint32_t i = 0; i < 6; i++) {
		items[i] = (struct shale_overview_layout_item){
		    i + 1, 1 + i / 2, {960 * (int)(i % 2), 0, 960, 1080}, {0}};
	}
	assert(shale_overview_layout_rows(items, 6, &base_options));
	assert_valid(items, 6, &base_options, true);
	/* Six halves of a monitor fit in two rows. Equal bands for the subspaces would leave 280
	 * px. */
	assert(items[0].target.height > 400);
}

static struct shale_overview_strip strip_of(double min_scale) {
	return (struct shale_overview_strip){.bounds = {0, 0, 1920, 1080},
					     .width = 1920,
					     .height = 1080,
					     .outer_gap = 32,
					     .gap = 32,
					     .label_height = 40,
					     .min_scale = min_scale};
}

static void test_strip(void) {
	struct shale_overview_rect thumbnails[9];
	struct shale_overview_strip strip = strip_of(0.5);
	/* One: as large as the height allows, below the label. */
	double scale = shale_overview_layout_strip(thumbnails, 1, 0, &strip);
	assert(scale > 0.85 && thumbnails[0].y >= 72 &&
	       thumbnails[0].y + thumbnails[0].height <= 1048);
	assert(abs(thumbnails[0].x * 2 + thumbnails[0].width - 1920) <= 1);
	/* Nine: half size, the current one in the middle, in order. */
	scale = shale_overview_layout_strip(thumbnails, 9, 3, &strip);
	assert(fabs(scale - 0.5) < 1e-9 && thumbnails[3].x == 480 && thumbnails[3].width == 960);
	for (int i = 1; i < 9; i++) {
		assert(thumbnails[i].x == thumbnails[i - 1].x + 960 + 32);
	}
	/* Small enough: all are on the monitor, whichever is the current one. */
	strip = strip_of(0.05);
	for (size_t current = 0; current < 9; current += 8) {
		shale_overview_layout_strip(thumbnails, 9, current, &strip);
		assert(thumbnails[0].x >= 32 && thumbnails[8].x + thumbnails[8].width <= 1920 - 32);
	}
	/* From top to bottom, beside a bar on the left. */
	strip = strip_of(0.5);
	strip.vertical = true;
	strip.bounds = (struct shale_overview_rect){100, 0, 1820, 1080};
	shale_overview_layout_strip(thumbnails, 9, 3, &strip);
	assert(thumbnails[3].y == 270 && thumbnails[3].height == 540 &&
	       thumbnails[3].x == 100 + (1820 - 960) / 2);
	for (int i = 1; i < 9; i++) {
		assert(thumbnails[i].y == thumbnails[i - 1].y + 540 + 32 &&
		       thumbnails[i].x == thumbnails[0].x);
	}
	strip.min_scale = 0.05;
	shale_overview_layout_strip(thumbnails, 9, 8, &strip);
	assert(thumbnails[0].y >= 32 && thumbnails[8].y + thumbnails[8].height <= 1080 - 32);
	/* One: the name still has room beside it. */
	shale_overview_layout_strip(thumbnails, 1, 0, &strip);
	assert(thumbnails[0].x == 100 + 32 + 160 &&
	       thumbnails[0].x + thumbnails[0].width <= 1920 - 32);
}

static void test_filmstrip(void) {
	struct shale_overview_layout_item items[] = {
	    {1, 1, {0, 0, 1600, 900}, {0}},
	    {2, 2, {0, 0, 900, 900}, {0}},
	    {3, 3, {0, 0, 900, 1600}, {0}},
	};
	assert(shale_overview_layout_filmstrip(items, 3, &base_options));
	assert_valid(items, 3, &base_options, true);
	assert(items[0].target.x < items[1].target.x);
	assert(items[1].target.x < items[2].target.x);

	/* The name below the highest one has room also without a gap to the edge. */
	struct shale_overview_layout_options options = base_options;
	options.outer_gap = 0;
	assert(shale_overview_layout_filmstrip(&items[2], 1, &options));
	assert(items[2].target.y == options.workspace_label_height);
	assert(items[2].target.height == 1080 - 2 * options.workspace_label_height);

	/* Six widths that all round up. */
	struct shale_overview_layout_item line[6];
	for (size_t i = 0; i < 6; i++) {
		line[i] = (struct shale_overview_layout_item){.source = {0, 0, 100, 50}};
	}
	options.outer_gap = 4;
	options.inner_gap = 0;
	options.bounds.width = 8 + 6 * 50 - 2;
	assert(shale_overview_layout_filmstrip(line, 6, &options));
	assert(line[0].target.x >= 4);
	assert(line[5].target.x + line[5].target.width <= options.bounds.width - 4);
}

static uint32_t random_state = 0x51a1e123u;

static uint32_t next_random(void) {
	random_state = random_state * 1664525u + 1013904223u;
	return random_state;
}

static void test_randomized_invariants(void) {
	for (int iteration = 0; iteration < 1000; iteration++) {
		size_t count = 1 + next_random() % 20;
		struct shale_overview_layout_item items[20] = {0};
		for (size_t i = 0; i < count; i++) {
			items[i].id = (uint32_t)i + 1;
			items[i].subspace_id = 1 + next_random() % 3;
			items[i].source = (struct shale_overview_rect){
			    .x = (int)(next_random() % 1920),
			    .y = (int)(next_random() % 1080),
			    .width = 160 + (int)(next_random() % 1440),
			    .height = 120 + (int)(next_random() % 960),
			};
		}
		struct shale_overview_layout_options options = base_options;
		assert(iteration % 2 == 0 ? shale_overview_layout_rows(items, count, &options)
					  : shale_overview_layout_spread(items, count, &options));
		/* A one-pixel readability floor intentionally permits targets
		 * where integer rounding dominates aspect ratio. Bounds and
		 * non-overlap remain unconditional solver invariants. */
		assert_valid(items, count, &options, false);
	}
}

static void test_hundred_card_stress(void) {
	struct shale_overview_layout_item items[200] = {0};
	for (size_t i = 0; i < 200; i++) {
		items[i].id = (uint32_t)i + 1;
		items[i].subspace_id = 1 + (uint32_t)(i % 3);
		items[i].source = (struct shale_overview_rect){
		    .x = (int)(next_random() % 1920),
		    .y = (int)(next_random() % 1080),
		    .width = 320 + (int)(next_random() % 1280),
		    .height = 240 + (int)(next_random() % 840),
		};
	}
	struct shale_overview_layout_options options = base_options;
	assert(shale_overview_layout_rows(items, 100, &options));
	assert_valid(items, 100, &options, false);
	/* The gaps alone are wider than the monitor. */
	assert(shale_overview_layout_filmstrip(items, 200, &options));
	options.inner_gap = 0;
	assert_valid(items, 200, &options, false);
}

int main(void) {
	test_spread_keeps_places();
	test_spread_of_monocle();
	test_rows_order();
	test_rows_use_the_monitor();
	test_strip();
	test_filmstrip();
	test_randomized_invariants();
	test_hundred_card_stress();
	puts("overview layout tests passed");
	return 0;
}
