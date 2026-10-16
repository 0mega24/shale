#include <assert.h>
#include <dirent.h>
#include <inttypes.h>
#include <time.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <drm_fourcc.h>
#include <scenefx/render/fx_renderer/fx_renderer.h>
#include <scenefx/types/wlr_scene.h>
#include <wlr/backend/headless.h>
#include <wlr/interfaces/wlr_buffer.h>
#include <wlr/render/allocator.h>
#include <wlr/render/wlr_texture.h>

static int width = 640, height = 480;
static struct wlr_scene_output *reference_output_for_test;
static bool benchmark, force_uncached;

struct terminal_buffer {
	struct wlr_buffer base;
	uint32_t pixels[];
};

static void terminal_destroy(struct wlr_buffer *buffer) {
	struct terminal_buffer *terminal = wl_container_of(buffer, terminal, base);
	wlr_buffer_finish(buffer);
	free(terminal);
}

static bool terminal_access(struct wlr_buffer *buffer, uint32_t flags,
		void **data, uint32_t *format, size_t *stride) {
	(void)flags;
	struct terminal_buffer *terminal = wl_container_of(buffer, terminal, base);
	*data = terminal->pixels;
	*format = DRM_FORMAT_ARGB8888;
	*stride = buffer->width * sizeof(uint32_t);
	return true;
}

static void terminal_access_end(struct wlr_buffer *buffer) {
	(void)buffer;
}

static const struct wlr_buffer_impl terminal_impl = {
	.destroy = terminal_destroy,
	.begin_data_ptr_access = terminal_access,
	.end_data_ptr_access = terminal_access_end,
};

static uint64_t render(struct wlr_scene_output *scene_output,
		       uint32_t *pixels) {
	struct wlr_output_state state;
	wlr_output_state_init(&state);
	struct wlr_scene_output_state_options options = {
		.disable_blur_cache = force_uncached || scene_output == reference_output_for_test,
	};
	assert(wlr_scene_output_build_state(scene_output, &state, &options));
	if (pixels != NULL) {
		struct wlr_texture *texture = wlr_texture_from_buffer(
		    scene_output->output->renderer, state.buffer);
		assert(texture);
		assert(wlr_texture_read_pixels(
		    texture, &(struct wlr_texture_read_pixels_options){
				 .data = pixels,
				 .format = DRM_FORMAT_ARGB8888,
				 .stride = width * sizeof(uint32_t),
			     }));
		wlr_texture_destroy(texture);
	}
	assert(wlr_output_commit_state(scene_output->output, &state));
	uint64_t area = 0;
	int count;
	const pixman_box32_t *rects =
	    pixman_region32_rectangles(&state.damage, &count);
	for (int i = 0; i < count; i++) {
		area += (uint64_t)(rects[i].x2 - rects[i].x1) *
			(rects[i].y2 - rects[i].y1);
	}
	wlr_output_state_finish(&state);
	return area;
}

static struct wlr_output *create_output(struct wlr_backend *backend,
					struct wlr_allocator *allocator,
					struct wlr_renderer *renderer) {
	struct wlr_output *output =
	    wlr_headless_add_output(backend, width, height);
	assert(output && wlr_output_init_render(output, allocator, renderer));
	struct wlr_output_state initial;
	wlr_output_state_init(&initial);
	wlr_output_state_set_enabled(&initial, true);
	wlr_output_state_set_custom_mode(&initial, width, height, 60000);
	assert(wlr_output_commit_state(output, &initial));
	wlr_output_state_finish(&initial);
	return output;
}

/* Read the renderer's accumulated engine time, deduplicating the DRM file
 * descriptors by taking the maximum. This fixture owns one renderer context. */
static uint64_t gpu_render_time(void) {
	DIR *directory = opendir("/proc/self/fdinfo");
	if (directory == NULL) return 0;
	uint64_t maximum = 0;
	struct dirent *entry;
	while ((entry = readdir(directory)) != NULL) {
		if (entry->d_name[0] == '.') continue;
		char path[512], line[256];
		snprintf(path, sizeof(path), "/proc/self/fdinfo/%s", entry->d_name);
		FILE *file = fopen(path, "r");
		if (file == NULL) continue;
		while (fgets(line, sizeof(line), file) != NULL) {
			uint64_t value;
			if (sscanf(line, "drm-engine-render: %" SCNu64, &value) == 1 && value > maximum)
				maximum = value;
		}
		fclose(file);
	}
	closedir(directory);
	return maximum;
}

int main(int argc, char **argv) {
	if (argc == 3 || argc == 4) {
		benchmark = argc == 4 && strcmp(argv[3], "--benchmark") == 0;
		assert(argc == 3 || benchmark);
		width = atoi(argv[1]);
		height = atoi(argv[2]);
		assert(width >= 640 && width <= 4096);
		assert(height >= 480 && height <= 4096);
	} else {
		assert(argc == 1);
	}
	struct wl_display *display = wl_display_create();
	assert(display);
	struct wl_event_loop *loop = wl_display_get_event_loop(display);
	struct wlr_backend *backend = wlr_headless_backend_create(loop);
	assert(backend);
	struct wlr_renderer *renderer = fx_renderer_create(backend);
	if (!renderer) {
		wlr_backend_destroy(backend);
		wl_display_destroy(display);
		puts("SKIP: blur pixel test requires a GLES renderer");
		return 77;
	}
	struct wlr_allocator *allocator =
	    wlr_allocator_autocreate(backend, renderer);
	assert(allocator);
	struct wlr_output *output = create_output(backend, allocator, renderer);
	struct wlr_output *reference_output =
	    create_output(backend, allocator, renderer);
	assert(wlr_backend_start(backend));
	struct wlr_scene *scene = wlr_scene_create();
	assert(scene);
	struct wlr_scene_output *scene_output =
	    wlr_scene_output_create(scene, output);
	assert(scene_output);
	struct wlr_scene_output *reference_scene_output =
	    wlr_scene_output_create(scene, reference_output);
	assert(reference_scene_output);
	reference_output_for_test = reference_scene_output;
	/* Sharp wallpaper stripes and three tiled translucent windows model the
	 * terminal layout. Opaque cursor/text rectangles must not contaminate
	 * the lower-scene pixels sampled by their own or neighboring blur. */
	struct wlr_scene_tree *wallpaper = wlr_scene_tree_create(&scene->tree);
	wlr_scene_rect_create(wallpaper, width, height,
			      (float[4]){.1f, .2f, .3f, 1});
	for (int i = 0; i < 20; i++) {
		struct wlr_scene_rect *stripe = wlr_scene_rect_create(
		    wallpaper, 16, height, (float[4]){.8f, .3f, .1f, 1});
		wlr_scene_node_set_position(&stripe->node, i * 32, 0);
	}
	struct wlr_scene_optimized_blur *cache =
	    wlr_scene_optimized_blur_create(&scene->tree, width, height);
	assert(cache);
	wlr_scene_node_set_enabled(&cache->node, false);
	struct {
		struct wlr_scene_tree *tree;
		struct wlr_scene_blur *blur;
		struct wlr_scene_rect *tint, *cursor;
	} windows[3];
	struct wlr_box boxes[] = {
	    {20, 20, 600, 200}, {20, 240, 290, 220}, {330, 240, 290, 220}};
	for (int i = 0; i < 3; i++) {
		windows[i].tree = wlr_scene_tree_create(&scene->tree);
		wlr_scene_node_set_position(&windows[i].tree->node, boxes[i].x,
					    boxes[i].y);
		windows[i].blur = wlr_scene_blur_create(
		    windows[i].tree, boxes[i].width, boxes[i].height);
		wlr_scene_blur_set_corner_radius(windows[i].blur, 12);
		wlr_scene_blur_set_should_only_blur_bottom_layer(
		    windows[i].blur, false);
		windows[i].tint = wlr_scene_rect_create(
		    windows[i].tree, boxes[i].width, boxes[i].height,
		    (float[4]){.04f, .04f, .08f, .4f});
		windows[i].cursor = wlr_scene_rect_create(
		    windows[i].tree, 8, 16, (float[4]){1, 1, 1, 1});
		wlr_scene_node_set_position(&windows[i].cursor->node, 80, 60);
	}
	size_t pixels_size = (size_t)width * height * sizeof(uint32_t);
	uint32_t *incremental = malloc(pixels_size),
		 *reference = malloc(pixels_size);
	assert(incremental && reference);
	render(scene_output, reference);
	int failures = 0;
	uint64_t local_area = 0;
	/* Use a separate output for full references. Forcing full damage on the
	 * incremental output would pollute its swapchain damage history. */
	for (int i = 0; i < 12; i++) {
		wl_event_loop_dispatch(loop, 20);
		wlr_scene_rect_set_color(windows[0].cursor,
					 (float[4]){i % 2, i % 2, i % 2, 1});
		uint64_t area = render(scene_output, incremental);
		if (i >= 4)
			local_area += area;
		wlr_damage_ring_add_whole(&reference_scene_output->damage_ring);
		render(reference_scene_output, reference);
		assert(memcmp(incremental, reference, pixels_size) == 0);
	}
	printf("cursor repaint: %.1f%% of output (whole-blur path repaints all "
	       "blur footprints)\n",
	       100.0 * local_area / (8.0 * width * height));
	assert(local_area < (uint64_t)8 * width * height / 2);
	/* A surface helper restores client alpha on every commit. Window alpha
	 * must not toggle between that value and the compositor's value, which
	 * turns cursor-only commits into whole-window damage. */
	struct terminal_buffer *terminal = calloc(1, sizeof(*terminal) + pixels_size);
	assert(terminal);
	wlr_buffer_init(&terminal->base, &terminal_impl, width, height);
	for (size_t p = 0; p < (size_t)width * height; p++)
		terminal->pixels[p] = 0xff204060;
	struct wlr_scene_buffer *terminal_node =
	    wlr_scene_buffer_create(&scene->tree, &terminal->base);
	assert(terminal_node);
	/* The previous helper/compositor sequence invalidated the whole window. */
	wlr_scene_buffer_set_opacity(terminal_node, .5f);
	wlr_scene_buffer_set_opacity(terminal_node, .4f);
	assert(render(scene_output, reference) == (uint64_t)width * height);
	wlr_scene_buffer_set_opacity_multiplier(terminal_node, .8f);
	wlr_scene_buffer_set_opacity(terminal_node, .5f);
	render(scene_output, incremental);
	assert(memcmp(incremental, reference, pixels_size) == 0);
	uint64_t terminal_area = 0;
	for (int i = 0; i < 8; i++) {
		wl_event_loop_dispatch(loop, 20);
		/* Client alpha-modifier composes with compositor alpha. */
		wlr_scene_buffer_set_opacity(terminal_node, .5f);
		wlr_scene_buffer_set_opacity_multiplier(terminal_node, .8f);
		pixman_region32_t damage;
		pixman_region32_init_rect(&damage, 100, 80, 8, 16);
		terminal->pixels[80 * width + 100] = i % 2 ? 0xffffffff : 0xff000000;
		wlr_scene_buffer_set_buffer_with_damage(terminal_node, &terminal->base, &damage);
		pixman_region32_fini(&damage);
		uint64_t area = render(scene_output, incremental);
		if (i >= 4) {
			assert(area < (uint64_t)width * height / 2);
			terminal_area += area;
		}
		wlr_damage_ring_add_whole(&reference_scene_output->damage_ring);
		render(reference_scene_output, reference);
		assert(memcmp(incremental, reference, pixels_size) == 0);
	}
	printf("terminal commit repaint: %.1f%% of output (opacity reset: 100%%)\n",
	       100.0 * terminal_area / (4.0 * width * height));
	wl_event_loop_dispatch(loop, 20);
	assert(!wlr_scene_output_needs_frame(scene_output));
	wlr_scene_buffer_set_opacity(terminal_node, .5f);
	wlr_scene_buffer_set_opacity_multiplier(terminal_node, .8f);
	assert(!wlr_scene_output_needs_frame(scene_output));
	/* Changing window alpha still damages and renders the entire window. */
	wlr_scene_buffer_set_opacity_multiplier(terminal_node, .6f);
	assert(wlr_scene_output_needs_frame(scene_output));
	render(scene_output, incremental);
	wlr_damage_ring_add_whole(&reference_scene_output->damage_ring);
	render(reference_scene_output, reference);
	assert(memcmp(incremental, reference, pixels_size) == 0);
	wlr_scene_node_destroy(&terminal_node->node);
	wlr_buffer_drop(&terminal->base);
	/* Model an opaque stats card in a transparent shell surface. Damage
	 * deep inside the card must stay local while live blur remains exposed
	 * around it. Sampling near the rounded edge must still match a full
	 * repaint when the graph moves toward the edge. */
	struct wlr_scene_rect *card = wlr_scene_rect_create(&scene->tree,
		400, 320, (float[4]){.08f, .08f, .1f, 1});
	wlr_scene_node_set_position(&card->node, 100, 40);
	struct wlr_scene_rect *graph = wlr_scene_rect_create(&scene->tree,
		8, 16, (float[4]){1, 1, 1, 1});
	wlr_scene_node_set_position(&graph->node, 300, 200);
	for (int i = 0; i < 12; i++) {
		wl_event_loop_dispatch(loop, 20);
		wlr_scene_rect_set_color(graph,
			(float[4]){i % 2, i % 2, i % 2, 1});
		if (i == 8)
			wlr_scene_node_set_position(&graph->node, 98, 200);
		uint64_t area = render(scene_output, incremental);
		if (i >= 4 && i < 8)
			assert(area < (uint64_t)width * height / 8);
		wlr_damage_ring_add_whole(&reference_scene_output->damage_ring);
		render(reference_scene_output, reference);
		assert(memcmp(incremental, reference, pixels_size) == 0);
	}
	wlr_scene_node_destroy(&graph->node);
	wlr_scene_node_destroy(&card->node);
	for (int i = 0; i < 80; i++) {
		wl_event_loop_dispatch(loop, 20);
		wlr_scene_node_set_position(&windows[i % 3].cursor->node,
					    80 + (i + 1) * 3, 60 + (i + 1) * 2);
		if (i == 4) {
			wlr_scene_blur_set_size(windows[0].blur, 500, 180);
			wlr_scene_rect_set_size(windows[0].tint, 500, 180);
		}
		if (i == 6)
			wlr_scene_node_set_position(&windows[1].tree->node, 40,
						    220);
		if (i == 10)
			wlr_scene_node_set_enabled(&windows[2].tree->node,
						   false);
		if (i == 12)
			wlr_scene_node_set_enabled(&windows[2].tree->node,
						   true);
		if (i == 16)
			wlr_scene_blur_set_strength(windows[1].blur, .6f);
		if (i == 20)
			wlr_scene_node_set_enabled(&wallpaper->node, false);
		if (i == 24)
			wlr_scene_node_set_enabled(&wallpaper->node, true);
		if (i == 26)
			wlr_scene_rect_set_color(windows[0].cursor,
						 (float[4]){0, 0, 0, 1});
		/* Exercise overlapping sampling dependencies and stacking
		 * changes. */
		if (i == 30) {
			wlr_scene_node_set_position(&windows[0].tree->node, 0,
						    0);
			wlr_scene_node_set_position(&windows[1].tree->node, 80,
						    90);
			wlr_scene_node_set_position(&windows[2].tree->node, 200,
						    150);
		}
		if (i == 32)
			wlr_scene_node_raise_to_top(&windows[0].tree->node);
		if (i == 34)
			wlr_scene_blur_set_strength(windows[0].blur, 0);
		if (i == 36)
			wlr_scene_blur_set_strength(windows[0].blur, .4f);
		if (i == 38)
			wlr_scene_blur_set_strength(windows[0].blur, 1);
		if (i == 40) {
			wlr_scene_node_set_position(&windows[2].tree->node, 400,
						    300);
		}
		if (i == 42 || i == 44 || i == 46) {
			struct wlr_output_state state;
			wlr_output_state_init(&state);
			wlr_output_state_set_scale(&state, i == 46 ? 1 : 1.25f);
			wlr_output_state_set_transform(
			    &state, i == 42   ? WL_OUTPUT_TRANSFORM_90
				    : i == 44 ? WL_OUTPUT_TRANSFORM_FLIPPED
					      : WL_OUTPUT_TRANSFORM_NORMAL);
			assert(wlr_output_commit_state(output, &state));
			assert(
			    wlr_output_commit_state(reference_output, &state));
			wlr_output_state_finish(&state);
		}
		if (i == 60) {
			wlr_scene_node_set_enabled(&cache->node, true);
			wlr_scene_optimized_blur_mark_dirty(cache);
			wlr_scene_blur_set_should_only_blur_bottom_layer(
			    windows[2].blur, true);
		}
		if (i == 62 || i == 68)
			wlr_scene_blur_set_strength(windows[2].blur, .6f);
		if (i == 64)
			wlr_scene_blur_set_strength(windows[2].blur, 1);
		if (i == 66)
			wlr_scene_blur_set_should_only_blur_bottom_layer(
			    windows[2].blur, false);
		if (i == 68) {
			wlr_scene_blur_set_should_only_blur_bottom_layer(
			    windows[2].blur, true);
			wlr_scene_optimized_blur_mark_dirty(cache);
		}
		render(scene_output, incremental);
		if (i >= 26 && i < 30) {
			int x, y;
			wlr_scene_node_coords(&windows[0].cursor->node, &x, &y);
			assert((incremental[(y + 2) * width + x + 2] &
				0xffffff) == 0);
		}
		/* The cache textures belong to each output, while dirty is
		 * shared. */
		if (i == 60 || i == 68)
			wlr_scene_optimized_blur_mark_dirty(cache);
		wlr_damage_ring_add_whole(&reference_scene_output->damage_ring);
		render(reference_scene_output, reference);
		int changed = 0;
		for (size_t p = 0; p < (size_t)width * height; p++) {
			if (incremental[p] != reference[p]) {
				changed++;
			}
		}
		if (changed) {
			fprintf(stderr,
				"blur update %d differs from full repaint at "
				"%d pixels\n",
				i, changed);
			failures++;
		}
	}
	/* A Qt-style full-screen RGBA shell: the client does not declare an
	 * opaque region, and can damage the entire buffer for an opaque graph
	 * update. Its own pixels do not change the backdrop being blurred. */
	for (int i = 0; i < 3; i++)
		wlr_scene_node_destroy(&windows[i].tree->node);
	wlr_scene_node_set_enabled(&cache->node, false);
	struct wlr_scene_tree *terminal_tree = wlr_scene_tree_create(&scene->tree);
	wlr_scene_blur_create(terminal_tree, width, height);
	struct wlr_scene_rect *terminal_tint = wlr_scene_rect_create(terminal_tree, width, height,
		(float[4]){.04f, .04f, .08f, .4f});
	struct wlr_scene_tree *shell = wlr_scene_tree_create(&scene->tree);
	struct wlr_scene_blur *shell_blur = wlr_scene_blur_create(shell, width, height);
	wlr_scene_blur_set_should_only_blur_bottom_layer(shell_blur, false);
	wlr_scene_blur_set_strength(shell_blur, .7f);
	struct terminal_buffer *shell_pixels = calloc(1, sizeof(*shell_pixels) + pixels_size);
	assert(shell_pixels);
	wlr_buffer_init(&shell_pixels->base, &terminal_impl, width, height);
	for (int y = 0; y < height; y++) {
		for (int x = 0; x < width; x++) {
			if (x < 4 || x >= width - 4 || y < 40 || y >= height - 4)
				shell_pixels->pixels[y * width + x] = 0xcc101018;
		}
	}
	/* Alpha reduction must preserve even one barely visible pixel. */
	shell_pixels->pixels[(height / 2) * width + width / 2] = 0x01000000;

	for (int y = 40; y < 360; y++) {
		for (int x = 100; x < 500; x++)
			shell_pixels->pixels[y * width + x] = 0xff202030;
	}
	struct wlr_scene_buffer *shell_buffer = wlr_scene_buffer_create(shell, &shell_pixels->base);
	wlr_scene_blur_set_transparency_mask_source(shell_blur, shell_buffer);
	render(scene_output, incremental);
	uint64_t misses_before = scene_output->blur_cache_misses;
	uint64_t hits_before = scene_output->blur_cache_hits;
	for (int i = 0; i < 12; i++) {
		wl_event_loop_dispatch(loop, 20);
		shell_pixels->pixels[100 * width + 200] = i % 2 ? 0xffffffff : 0xff000000;
		wlr_scene_buffer_set_buffer(shell_buffer, &shell_pixels->base);
		render(scene_output, incremental);
		wlr_damage_ring_add_whole(&reference_scene_output->damage_ring);
		render(reference_scene_output, reference);
		assert(memcmp(incremental, reference, pixels_size) == 0);
	}
	assert(scene_output->blur_cache_misses == misses_before);
	assert(scene_output->blur_cache_hits == hits_before + 24);
	printf("full-screen shell updates: 24 cache hits, 0 blur rebuilds\n");
	if (benchmark) {
		for (int mode = 0; mode < 2; mode++) {
			force_uncached = mode == 1;
			uint64_t gpu_start = gpu_render_time();
			for (int frame = 0; frame < 120; frame++) {
				wl_event_loop_dispatch(loop, 0);
				shell_pixels->pixels[100 * width + 200] = frame % 2 ? 0xffffffff : 0xff000000;
				wlr_scene_rect_set_color(terminal_tint,
					(float[4]){.04f, .04f, .08f, frame % 2 ? .4f : .41f});
				wlr_scene_buffer_set_buffer(shell_buffer, &shell_pixels->base);
				render(scene_output, frame == 119 ? incremental : NULL);
			}
			uint64_t gpu_end = gpu_render_time();
			printf("%s shell: %.3f GPU ms/frame over 120 full-buffer updates\n",
				mode == 1 ? "uncached" : "cached",
				(gpu_end - gpu_start) / 120e6);
		}
		force_uncached = false;
	}
	/* Backdrop commits, moving the blur and changing its parameters must
	 * invalidate the retained pixels. Compare each with an uncached render. */
	for (int i = 0; i < 4; i++) {
		wl_event_loop_dispatch(loop, 20);
		uint64_t previous_misses = scene_output->blur_cache_misses;
		if (i == 0)
			wlr_scene_rect_create(wallpaper, width / 2, height / 2,
				(float[4]){.2f, .4f, .6f, 1});
		if (i == 1)
			wlr_scene_node_set_position(&shell->node, 4, 6);
		if (i == 2)
			wlr_scene_blur_set_strength(shell_blur, .5f);
		if (i == 3)
			wlr_scene_node_set_enabled(&wallpaper->node, false);
		render(scene_output, incremental);
		assert(scene_output->blur_cache_misses > previous_misses);
		wlr_damage_ring_add_whole(&reference_scene_output->damage_ring);
		render(reference_scene_output, reference);
		assert(memcmp(incremental, reference, pixels_size) == 0);
	}
	wlr_scene_node_destroy(&shell->node);
	wlr_scene_node_destroy(&terminal_tree->node);
	wlr_buffer_drop(&shell_pixels->base);
	free(incremental);
	free(reference);
	wlr_scene_node_destroy(&scene->tree.node);
	wlr_backend_destroy(backend);
	wlr_allocator_destroy(allocator);
	wlr_renderer_destroy(renderer);
	wl_display_destroy(display);
	return failures ? 1 : 0;
}
