#include <assert.h>
#include <math.h>
#include <stdbool.h>
#include <stdio.h>
#include <string.h>

#include "overview_layout.h"

static const struct shale_overview_layout_options base_options = {
    .bounds = {0, 0, 1920, 1080},
    .outer_gap = 32,
    .inner_gap = 20,
    .section_gap = 32,
    .section_label_height = 24,
    .min_preview_short_edge = 48,
    .max_preview_scale = 1.0,
};

static bool overlaps(struct shale_overview_rect a, struct shale_overview_rect b,
		     int gap) {
	return !(a.x + a.width + gap <= b.x || a.x >= b.x + b.width + gap ||
		 a.y + a.height + gap <= b.y || a.y >= b.y + b.height + gap);
}

static void assert_valid(const struct shale_overview_layout_item *items,
			 size_t count,
			 const struct shale_overview_layout_options *options,
			 bool check_aspect) {
	for (size_t i = 0; i < count; i++) {
		const struct shale_overview_rect *source = &items[i].source;
		const struct shale_overview_rect *target = &items[i].target;
		assert(target->width > 0 && target->height > 0);
		assert(target->x >= options->bounds.x);
		assert(target->y >= options->bounds.y);
		assert(target->x + target->width <=
		       options->bounds.x + options->bounds.width);
		assert(target->y + target->height <=
		       options->bounds.y + options->bounds.height);
		if (check_aspect) {
			double source_aspect =
			    (double)source->width / source->height;
			double target_aspect =
			    (double)target->width / target->height;
			assert(fabs(source_aspect - target_aspect) < 0.03);
		}
		for (size_t j = i + 1; j < count; j++) {
			assert(!overlaps(*target, items[j].target,
					 options->inner_gap));
		}
	}
}

static void test_grid_one_section(void) {
	struct shale_overview_layout_item items[] = {
	    {1, 1, {0, 0, 1200, 800}, {0}},
	    {2, 1, {1200, 0, 720, 1080}, {0}},
	    {3, 1, {0, 800, 800, 280}, {0}},
	    {4, 1, {800, 800, 1120, 280}, {0}},
	};
	assert(shale_overview_layout_grid(items, 4, &base_options));
	assert_valid(items, 4, &base_options, true);
	double first_scale =
	    (double)items[0].target.width / items[0].source.width;
	for (size_t i = 1; i < 4; i++) {
		double scale =
		    (double)items[i].target.width / items[i].source.width;
		assert(fabs(first_scale - scale) < 0.01);
	}
}

static void test_natural_preserves_spatial_order(void) {
	struct shale_overview_layout_item items[] = {
	    {1, 1, {0, 0, 800, 600}, {0}},
	    {2, 1, {1000, 0, 800, 600}, {0}},
	    {3, 1, {0, 700, 800, 600}, {0}},
	    {4, 1, {1000, 700, 800, 600}, {0}},
	};
	assert(shale_overview_layout_natural(items, 4, &base_options));
	assert_valid(items, 4, &base_options, true);
	assert(items[0].target.x < items[1].target.x);
	assert(items[0].target.y < items[2].target.y);
}

static void test_grid_desktop_sections(void) {
	struct shale_overview_layout_item items[] = {
	    {10, 2, {900, 0, 1020, 1080}, {0}},
	    {11, 1, {0, 0, 900, 1080}, {0}},
	    {12, 2, {0, 0, 900, 1080}, {0}},
	    {13, 3, {0, 0, 1920, 1080}, {0}},
	};
	assert(shale_overview_layout_grid(items, 4, &base_options));
	assert_valid(items, 4, &base_options, true);
	/* Section order follows first appearance: 2, then 1, then 3. */
	assert(items[0].target.y < items[1].target.y);
	assert(items[1].target.y < items[3].target.y);
}

static void test_grid_deterministic(void) {
	struct shale_overview_layout_item first[] = {
	    {1, 1, {500, 400, 800, 600}, {0}},
	    {2, 1, {0, 0, 500, 400}, {0}},
	    {3, 1, {1300, 100, 600, 900}, {0}},
	};
	struct shale_overview_layout_item second[3];
	memcpy(second, first, sizeof(first));
	assert(shale_overview_layout_grid(first, 3, &base_options));
	assert(shale_overview_layout_grid(second, 3, &base_options));
	for (size_t i = 0; i < 3; i++) {
		assert(memcmp(&first[i].target, &second[i].target,
			      sizeof(first[i].target)) == 0);
	}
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
}

static void test_impossible_readability_floor(void) {
	struct shale_overview_layout_options options = base_options;
	options.bounds = (struct shale_overview_rect){0, 0, 100, 100};
	options.outer_gap = 10;
	options.min_preview_short_edge = 80;
	struct shale_overview_layout_item items[] = {
	    {1, 1, {0, 0, 1000, 1000}, {0}},
	    {2, 1, {0, 0, 1000, 1000}, {0}},
	};
	assert(!shale_overview_layout_grid(items, 2, &options));
	assert(!shale_overview_layout_filmstrip(items, 2, &options));
}

static uint32_t random_state = 0x51a1e123u;

static uint32_t next_random(void) {
	random_state = random_state * 1664525u + 1013904223u;
	return random_state;
}

static void test_randomized_grid_invariants(void) {
	for (int iteration = 0; iteration < 1000; iteration++) {
		size_t count = 1 + next_random() % 20;
		struct shale_overview_layout_item items[20] = {0};
		for (size_t i = 0; i < count; i++) {
			items[i].id = (uint32_t)i + 1;
			items[i].section_id = 1 + next_random() % 3;
			items[i].source = (struct shale_overview_rect){
			    .x = (int)(next_random() % 1920),
			    .y = (int)(next_random() % 1080),
			    .width = 160 + (int)(next_random() % 1440),
			    .height = 120 + (int)(next_random() % 960),
			};
		}
		struct shale_overview_layout_options options = base_options;
		options.min_preview_short_edge = 1;
		assert(shale_overview_layout_grid(items, count, &options));
		/* A one-pixel readability floor intentionally permits targets
		 * where integer rounding dominates aspect ratio. Bounds and
		 * non-overlap remain unconditional solver invariants. */
		assert_valid(items, count, &options, false);
	}
}

static void test_hundred_card_stress(void) {
	struct shale_overview_layout_item grid[100] = {0};
	struct shale_overview_layout_item natural[100] = {0};
	for (size_t i = 0; i < 100; i++) {
		grid[i].id = (uint32_t)i + 1;
		grid[i].section_id = 1 + (uint32_t)(i % 3);
		grid[i].source = (struct shale_overview_rect){
		    .x = (int)(next_random() % 1920),
		    .y = (int)(next_random() % 1080),
		    .width = 320 + (int)(next_random() % 1280),
		    .height = 240 + (int)(next_random() % 840),
		};
		natural[i] = grid[i];
	}
	struct shale_overview_layout_options options = base_options;
	options.min_preview_short_edge = 1;
	assert(shale_overview_layout_grid(grid, 100, &options));
	assert_valid(grid, 100, &options, false);
	assert(shale_overview_layout_natural(natural, 100, &options));
	assert_valid(natural, 100, &options, false);
}

int main(void) {
	test_grid_one_section();
	test_natural_preserves_spatial_order();
	test_grid_desktop_sections();
	test_grid_deterministic();
	test_filmstrip();
	test_impossible_readability_floor();
	test_randomized_grid_invariants();
	test_hundred_card_stress();
	puts("overview layout tests passed");
	return 0;
}
