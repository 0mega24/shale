#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <drm_fourcc.h>
#include <scenefx/render/fx_renderer/fx_renderer.h>
#include <scenefx/types/wlr_scene.h>
#include <wlr/backend/headless.h>
#include <wlr/render/allocator.h>
#include <wlr/render/wlr_texture.h>

enum { WIDTH = 640, HEIGHT = 480 };

static void render(struct wlr_scene_output *scene_output, uint32_t *pixels) {
	struct wlr_output_state state;
	wlr_output_state_init(&state);
	assert(wlr_scene_output_build_state(scene_output, &state, NULL));
	struct wlr_texture *texture = wlr_texture_from_buffer(
	    scene_output->output->renderer, state.buffer);
	assert(texture);
	assert(wlr_texture_read_pixels(
	    texture, &(struct wlr_texture_read_pixels_options){
			 .data = pixels,
			 .format = DRM_FORMAT_ARGB8888,
			 .stride = WIDTH * sizeof(uint32_t),
		     }));
	wlr_texture_destroy(texture);
	assert(wlr_output_commit_state(scene_output->output, &state));
	wlr_output_state_finish(&state);
}

int main(void) {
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
	struct wlr_output *output =
	    wlr_headless_add_output(backend, WIDTH, HEIGHT);
	assert(output && wlr_output_init_render(output, allocator, renderer));
	struct wlr_output_state initial;
	wlr_output_state_init(&initial);
	wlr_output_state_set_enabled(&initial, true);
	wlr_output_state_set_custom_mode(&initial, WIDTH, HEIGHT, 60000);
	assert(wlr_output_commit_state(output, &initial));
	wlr_output_state_finish(&initial);
	assert(wlr_backend_start(backend));
	struct wlr_scene *scene = wlr_scene_create();
	assert(scene);
	struct wlr_scene_output *scene_output =
	    wlr_scene_output_create(scene, output);
	assert(scene_output);
	/* Sharp wallpaper stripes and three tiled translucent windows model the
	 * terminal layout. Opaque cursor/text rectangles must not contaminate
	 * the lower-scene pixels sampled by their own or neighboring blur. */
	struct wlr_scene_tree *wallpaper = wlr_scene_tree_create(&scene->tree);
	wlr_scene_rect_create(wallpaper, WIDTH, HEIGHT,
			      (float[4]){.1f, .2f, .3f, 1});
	for (int i = 0; i < 20; i++) {
		struct wlr_scene_rect *stripe = wlr_scene_rect_create(
		    wallpaper, 16, HEIGHT, (float[4]){.8f, .3f, .1f, 1});
		wlr_scene_node_set_position(&stripe->node, i * 32, 0);
	}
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
	/* A transparent topmost node can damage the whole output for reference
	 * frames without changing any rendered pixel or disabling culling. */
	struct wlr_scene_rect *marker = wlr_scene_rect_create(
	    &scene->tree, WIDTH, HEIGHT, (float[4]){0, 0, 0, 0});
	uint32_t incremental[WIDTH * HEIGHT], reference[WIDTH * HEIGHT];
	render(scene_output, reference);
	int failures = 0;
	for (int i = 0; i < 30; i++) {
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
		render(scene_output, incremental);
		if (i >= 26) {
			int x, y;
			wlr_scene_node_coords(&windows[0].cursor->node, &x, &y);
			assert((incremental[(y + 2) * WIDTH + x + 2] &
				0xffffff) == 0);
		}
		wl_event_loop_dispatch(loop, 20);
		/* Same scene, forced full repaint, is the correctness
		 * reference. */
		wlr_scene_rect_set_size(marker, WIDTH + 1, HEIGHT);
		wlr_scene_rect_set_size(marker, WIDTH, HEIGHT);
		render(scene_output, reference);
		int changed = 0;
		for (size_t p = 0; p < WIDTH * HEIGHT; p++) {
			if (incremental[p] != reference[p])
				changed++;
		}
		if (changed) {
			fprintf(stderr,
				"blur update %d differs from full repaint at "
				"%d pixels\n",
				i, changed);
			failures++;
		}
	}
	wlr_scene_node_destroy(&scene->tree.node);
	wlr_backend_destroy(backend);
	wlr_allocator_destroy(allocator);
	wlr_renderer_destroy(renderer);
	wl_display_destroy(display);
	return failures ? 1 : 0;
}
