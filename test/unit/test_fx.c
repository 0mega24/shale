// SPDX-License-Identifier: BSD-2-Clause
/* The handover from the scene of wlroots to our render pass (src/render/fx/handover.c): what it
 * takes from inside wlroots is still so, and without it the windows are drawn plain. */
#define _GNU_SOURCE
#include <dlfcn.h>
#include <drm_fourcc.h>
#include <math.h>
#include <stdlib.h>
#include <string.h>
#include <wlr/backend/headless.h>
#include <wlr/interfaces/wlr_buffer.h>
#include <wlr/render/allocator.h>
#include <wlr/render/wlr_texture.h>

#include "render/fx/fx.h"
#include "shale.h"

#define CHECK(ok)                                                                                  \
	do {                                                                                       \
		if (!(ok)) {                                                                       \
			fprintf(stderr, "%s:%d: %s\n", __FILE__, __LINE__, #ok);                   \
			exit(1);                                                                   \
		}                                                                                  \
	} while (0)

enum { SIZE = 64, WINDOW = 32, RADIUS = 8 };
static const float red[4] = {1, 0, 0, 1}, green[4] = {0, 1, 0, 1}, black[4] = {0, 0, 0, 1};

/* --- a buffer of one color, without alpha when that is 0 */
struct color_buffer {
	struct wlr_buffer base;
	uint32_t format, pixels[SIZE * SIZE];
};

static void color_destroy(struct wlr_buffer *base) {
	struct color_buffer *buffer = wl_container_of(base, buffer, base);
	wlr_buffer_finish(base);
	free(buffer);
}

static bool color_access(struct wlr_buffer *base, uint32_t flags, void **data, uint32_t *format,
			 size_t *stride) {
	(void)flags;
	struct color_buffer *buffer = wl_container_of(base, buffer, base);
	*data = buffer->pixels;
	*format = buffer->format;
	*stride = (size_t)base->width * 4;
	return true;
}

static void color_end(struct wlr_buffer *base) { (void)base; }

static const struct wlr_buffer_impl color_impl = {
    .destroy = color_destroy,
    .begin_data_ptr_access = color_access,
    .end_data_ptr_access = color_end,
};

static struct wlr_buffer *color_buffer(uint32_t color, bool fills_screen) {
	struct color_buffer *buffer = calloc(1, sizeof(*buffer));
	CHECK(buffer != NULL);
	const int size = fills_screen ? SIZE : WINDOW;
	buffer->format = color >> 24 != 0 ? DRM_FORMAT_ARGB8888 : DRM_FORMAT_XRGB8888;
	for (int i = 0; i < size * size; i++) {
		buffer->pixels[i] = color;
	}
	wlr_buffer_init(&buffer->base, &color_impl, size, size);
	return &buffer->base;
}

/* --- a wlroots that changes colors on their way to the pass */
struct other_pass {
	struct wlr_render_pass base;
	struct wlr_render_pass *inner;
};
static struct wlr_renderer *real;

static bool other_submit(struct wlr_render_pass *base) {
	struct other_pass *pass = wl_container_of(base, pass, base);
	bool ok = wlr_render_pass_submit(pass->inner);
	free(pass);
	return ok;
}

static void other_texture(struct wlr_render_pass *base,
			  const struct wlr_render_texture_options *options) {
	struct other_pass *pass = wl_container_of(base, pass, base);
	wlr_render_pass_add_texture(pass->inner, options);
}

static void other_rect(struct wlr_render_pass *base,
		       const struct wlr_render_rect_options *options) {
	struct other_pass *pass = wl_container_of(base, pass, base);
	struct wlr_render_rect_options changed = *options;
	changed.color.g *= changed.color.g;
	changed.color.b *= .5f;
	wlr_render_pass_add_rect(pass->inner, &changed);
}

static const struct wlr_render_pass_impl other_pass_impl = {
    .submit = other_submit,
    .add_texture = other_texture,
    .add_rect = other_rect,
};

static struct wlr_render_pass *other_begin(struct wlr_renderer *renderer, struct wlr_buffer *buffer,
					   const struct wlr_buffer_pass_options *options) {
	(void)renderer;
	struct other_pass *pass = calloc(1, sizeof(*pass));
	CHECK(pass != NULL);
	wlr_render_pass_init(&pass->base, &other_pass_impl);
	pass->inner = wlr_renderer_begin_buffer_pass(real, buffer, options);
	CHECK(pass->inner != NULL);
	return &pass->base;
}

static const struct wlr_drm_format_set *other_texture_formats(struct wlr_renderer *renderer,
							      uint32_t caps) {
	(void)renderer;
	return wlr_renderer_get_texture_formats(real, caps);
}

static const struct wlr_drm_format_set *other_render_formats(struct wlr_renderer *renderer) {
	(void)renderer;
	return real->WLR_PRIVATE.impl->get_render_formats(real);
}

static struct wlr_texture *other_from_buffer(struct wlr_renderer *renderer,
					     struct wlr_buffer *buffer) {
	(void)renderer;
	return wlr_texture_from_buffer(real, buffer);
}

static void other_destroy(struct wlr_renderer *renderer) { (void)renderer; }

static const struct wlr_renderer_impl other_impl = {
    .get_texture_formats = other_texture_formats,
    .get_render_formats = other_render_formats,
    .texture_from_buffer = other_from_buffer,
    .begin_buffer_pass = other_begin,
    .destroy = other_destroy,
};

/* --- a wlroots that draws only the left half of what we expect. Weak: a release build has the
 * function of wlroots in the same file, and takes that. */
static bool draws_half;

static void *next_rotate(void) { return dlsym(RTLD_NEXT, "wlr_damage_ring_rotate_buffer"); }

__attribute__((weak)) void wlr_damage_ring_rotate_buffer(struct wlr_damage_ring *ring,
							 struct wlr_buffer *buffer,
							 pixman_region32_t *damage) {
	__typeof__(wlr_damage_ring_rotate_buffer) *next;
	*(void **)&next = next_rotate();
	next(ring, buffer, damage);
	if (draws_half) {
		pixman_region32_intersect_rect(damage, damage, 0, 0, SIZE / 2, SIZE);
	}
}

/* --- frames */
static uint32_t frame[SIZE * SIZE];

static void draw(struct wlr_scene_output *output) {
	struct wlr_output_state state;
	wlr_output_state_init(&state);
	wlr_damage_ring_add_whole(&output->damage_ring);
	CHECK(fx_scene_output_build_state(output, &state, NULL));
	struct wlr_texture *texture = wlr_texture_from_buffer(real, state.buffer);
	CHECK(texture != NULL);
	CHECK(wlr_texture_read_pixels(texture, &(struct wlr_texture_read_pixels_options){
						   .data = frame,
						   .format = DRM_FORMAT_ARGB8888,
						   .stride = SIZE * 4,
					       }));
	wlr_texture_destroy(texture);
	CHECK(wlr_output_commit_state(output->output, &state));
	wlr_output_state_finish(&state);
}

static uint32_t at(int x, int y) { return frame[y * SIZE + x] & 0xffffff; }

static bool sees(const struct wlr_scene_node *node, int x, int y) {
	return pixman_region32_contains_point(&node->WLR_PRIVATE.visible, x, y, NULL);
}

static void test_handover(struct wlr_scene_output *output, struct wlr_scene *scene) {
	struct wlr_scene_rect *ground = wlr_scene_rect_create(&scene->tree, SIZE, SIZE, green);
	struct wlr_buffer *blue = color_buffer(0x0000ff, false);
	struct wlr_scene_buffer *window = wlr_scene_buffer_create(&scene->tree, blue);
	CHECK(!sees(&ground->node, 0, 0)); /* the window has no alpha */
	wlr_scene_buffer_set_corner_radii(window, corner_radii_all(RADIUS));
	CHECK(sees(&ground->node, 0, 0) && !sees(&ground->node, RADIUS, RADIUS));
	draw(output);
	CHECK(fx_handover_holds);
	CHECK(at(0, 0) == 0x00ff00 && at(WINDOW / 2, WINDOW / 2) == 0x0000ff);

	/* A new buffer writes the two private fields again. */
	wlr_scene_buffer_set_buffer(window, blue);
	CHECK(window->WLR_PRIVATE.buffer_is_opaque);
	fx_buffer_set_opaque(window, fx_buffer_opaque(window));
	CHECK(!window->WLR_PRIVATE.buffer_is_opaque);
	CHECK(sees(&ground->node, 0, 0) && !sees(&ground->node, RADIUS, RADIUS));

	/* A border: a rectangle with a hole. */
	struct wlr_scene_rect *border =
	    wlr_scene_rect_create(&scene->tree, WINDOW + 4, WINDOW + 4, red);
	fx_rect_set_color(border, red);
	wlr_scene_rect_set_corner_radius(border, RADIUS);
	wlr_scene_rect_set_clipped_region(
	    border, (struct clipped_region){{2, 2, WINDOW, WINDOW}, corner_radii_all(RADIUS - 2)});
	struct fx_rect *fx = fx_rect_get(border);
	struct wlr_render_color sent = {border->color[0], border->color[1], border->color[2],
					border->color[3]};
	CHECK(fx_color_is_ours(&sent) && fx_rect_from_color(&sent) == fx);
	draw(output);
	CHECK(at(WINDOW / 2, 0) == 0xff0000 && at(WINDOW / 2, 2) == 0x0000ff &&
	      at(0, 0) != 0xff0000);
	/* An old color does not name a new rectangle in the same place. */
	fx_rect_set_color(border, green);
	CHECK(fx_rect_from_color(&sent) == NULL);
	wlr_scene_node_destroy(&border->node);

	/* What a window hides is shown for one frame, and black is drawn then. */
	struct wlr_scene_rect *cover = wlr_scene_rect_create(&scene->tree, SIZE, SIZE, black);
	CHECK(!sees(&ground->node, SIZE - 1, SIZE - 1));
	pixman_region32_t region;
	pixman_region32_init_rect(&region, SIZE - 8, SIZE - 8, 8, 8);
	fx_show_hidden(&ground->node, &region);
	fx_show_black(&cover->node);
	CHECK(sees(&ground->node, SIZE - 1, SIZE - 1) && cover->color[0] > 0);
	fx_hide_again();
	CHECK(!sees(&ground->node, SIZE - 1, SIZE - 1) && cover->color[0] == 0);
	pixman_region32_fini(&region);
	wlr_scene_node_destroy(&cover->node);
	wlr_scene_node_destroy(&window->node);
	wlr_buffer_drop(blue);
	wlr_scene_node_destroy(&ground->node);
}

/* A window that fills the screen goes to it as it is, but not when it has round corners. */
static void test_scanout(struct wlr_scene_output *output, struct wlr_scene *scene) {
	struct wlr_scene_buffer *window = wlr_scene_buffer_create(&scene->tree, NULL);
	for (int i = 0; i < 3; i++) {
		int radius = i == 1 ? RADIUS : 0;
		struct wlr_buffer *blue = color_buffer(0x0000ff, true);
		wlr_scene_buffer_set_buffer(window, blue);
		wlr_scene_buffer_set_corner_radii(window, corner_radii_all(radius));
		struct wlr_output_state state;
		wlr_output_state_init(&state);
		wlr_damage_ring_add_whole(&output->damage_ring);
		CHECK(fx_scene_output_build_state(output, &state, NULL));
		CHECK(window->primary_output != output); /* another screen shows it too */
		CHECK((state.buffer == blue) == (radius == 0));
		CHECK(fx_scene_output_holds_lock(output) == (radius != 0));
		CHECK(output->output->attach_render_locks == (radius != 0 ? 1 : 0));
		wlr_output_state_finish(&state);
		wlr_buffer_drop(blue);
	}
	wlr_scene_node_destroy(&window->node);
}

/* A window goes away after a frame with it is built, and before the monitor has the frame. */
static void test_gone(struct wlr_scene_output *output, struct wlr_scene *scene) {
	struct wlr_scene_rect *ground = wlr_scene_rect_create(&scene->tree, SIZE, SIZE, green);
	struct wlr_scene_tree *tree = wlr_scene_tree_create(&scene->tree);
	fx_blur_set_kernel((struct blur_data){
	    .num_passes = 2, .radius = 2, .brightness = 1, .contrast = 1, .saturation = 1});
	struct wlr_scene_blur *blur = wlr_scene_blur_create(tree, WINDOW, WINDOW);
	struct wlr_buffer *blue = color_buffer(0x80000080, false);
	struct wlr_scene_buffer *window = wlr_scene_buffer_create(tree, blue);
	wlr_scene_buffer_set_corner_radii(window, corner_radii_all(RADIUS));
	wlr_scene_blur_set_transparency_mask_source(blur, window);
	wlr_scene_shadow_create(tree, WINDOW, WINDOW, RADIUS, 8, (float[4]){0, 0, 0, .5f});
	draw(output);
	CHECK(at(WINDOW / 2, WINDOW / 2) != 0x00ff00 && fx_blur_memory() > 0);

	struct wlr_output_state state;
	wlr_output_state_init(&state);
	wlr_damage_ring_add_whole(&output->damage_ring);
	CHECK(fx_scene_output_build_state(output, &state, NULL));
	wlr_scene_node_destroy(&window->node); /* the blur loses its mask first */
	wlr_buffer_drop(blue);
	wlr_scene_node_destroy(&tree->node);
	CHECK(wlr_output_commit_state(output->output, &state));
	wlr_output_state_finish(&state);
	draw(output);
	for (int i = 0; i < SIZE * SIZE; i++) {
		CHECK((frame[i] & 0xffffff) == 0x00ff00);
	}
	CHECK(fx_blur_memory() == 0);
	wlr_scene_node_destroy(&ground->node);
}

/* With room for one blur of three the picture is the same as with all of them. */
static void test_limit(struct wlr_scene_output *output, struct wlr_scene *scene) {
	static uint32_t want[SIZE * SIZE];
	struct wlr_scene_rect *ground = wlr_scene_rect_create(&scene->tree, SIZE, SIZE, green);
	struct wlr_scene_rect *mark = wlr_scene_rect_create(&scene->tree, SIZE / 2, SIZE, red);
	for (int i = 0; i < 3; i++) {
		struct wlr_scene_blur *blur = wlr_scene_blur_create(&scene->tree, WINDOW, WINDOW);
		wlr_scene_node_set_position(&blur->node, i * WINDOW / 2, i * WINDOW / 2);
	}
	draw(output);
	const size_t one = (size_t)WINDOW * WINDOW * 4, all = fx_blur_memory();
	CHECK(all > 3 * one);
	for (int i = 0; i < 4; i++) {
		wlr_scene_node_set_position(&mark->node, i, 0);
		fx_blur_set_limit(SIZE_MAX);
		draw(output);
		memcpy(want, frame, sizeof(want));
		fx_blur_set_limit(3 * one); /* the rest never goes, so it does not count */
		draw(output);
		CHECK(fx_blur_memory() == all);
		fx_blur_set_limit(one);
		draw(output);
		CHECK(fx_blur_memory() == all - 2 * one);
		CHECK(memcmp(want, frame, sizeof(want)) == 0);
		draw(output); /* now two of them are gone */
		CHECK(memcmp(want, frame, sizeof(want)) == 0);
	}
	fx_blur_set_limit(SIZE_MAX);
	wlr_scene_node_destroy(&mark->node);
	wlr_scene_node_destroy(&ground->node);
	struct wlr_scene_node *node, *next;
	wl_list_for_each_safe(node, next, &scene->tree.children, link) {
		wlr_scene_node_destroy(node);
	}
}

/* A bar in the bottom layer can want the blur of the background too, but it lies below the place
 * where that is made. So it gets the blur of what is below itself. */
static void test_below_background(struct wlr_scene_output *output, struct wlr_scene *scene) {
	const struct blur_data before = *fx_blur_kernel();
	fx_blur_set_kernel((struct blur_data){1, 1, 0, 1, 1, 1});
	struct wlr_scene_rect *ground = wlr_scene_rect_create(&scene->tree, SIZE, SIZE, green);
	struct wlr_scene_blur *bar = wlr_scene_blur_create(&scene->tree, SIZE, WINDOW);
	struct wlr_scene_optimized_blur *background =
	    wlr_scene_optimized_blur_create(&scene->tree, SIZE, SIZE);
	struct wlr_scene_blur *tile = wlr_scene_blur_create(&scene->tree, WINDOW, WINDOW);
	wlr_scene_node_set_position(&tile->node, 0, WINDOW);
	wlr_scene_blur_set_should_only_blur_bottom_layer(bar, true);
	wlr_scene_blur_set_should_only_blur_bottom_layer(tile, true);
	for (int i = 0; i < 2; i++) {
		draw(output);
		CHECK(at(8, 8) == 0x00ff00 && at(8, WINDOW + 8) == 0x00ff00);
	}
	wlr_scene_node_destroy(&tile->node);
	wlr_scene_node_destroy(&background->node);
	wlr_scene_node_destroy(&bar->node);
	wlr_scene_node_destroy(&ground->node);
	fx_blur_set_kernel(before);
}

static void set_scale(struct wlr_output *output, float scale) {
	struct wlr_output_state state;
	wlr_output_state_init(&state);
	wlr_output_state_set_scale(&state, scale);
	CHECK(wlr_output_commit_state(output, &state));
	wlr_output_state_finish(&state);
}

/* Between two pixels a border can cut the blur one pixel larger than its node. That pixel is drawn
 * too: the ground changes its color each time, so what the texture held before is seen. */
static void test_edge(struct wlr_scene_output *output, struct wlr_scene *scene) {
	const struct blur_data before = *fx_blur_kernel();
	fx_blur_set_kernel((struct blur_data){1, 1, 0, 1, 1, 1});
	static const float blue[4] = {0, 0, 1, 1};
	struct wlr_scene_rect *ground = wlr_scene_rect_create(&scene->tree, SIZE, SIZE, green);
	struct wlr_scene_tree *window = wlr_scene_tree_create(&scene->tree);
	struct wlr_scene_tree *inside = wlr_scene_tree_create(window);
	CHECK(wlr_scene_blur_create(inside, WINDOW, WINDOW) != NULL);
	struct wlr_scene_rect *border = wlr_scene_rect_create(window, 1, 1, red);
	fx_tree_set_frame(inside, border);
	const float scales[] = {1.1f, 1.25f, 1.5f, 1.75f};
	int wrong = 0;
	for (int i = 0; i < 4 * 2 * 8; i++) {
		int width = i / 8 % 2 == 0 ? 1 : 3;
		set_scale(output->output, scales[i / 16]);
		wlr_scene_node_set_position(&window->node, i % 8, i % 8);
		wlr_scene_node_set_position(&inside->node, width, width);
		wlr_scene_rect_set_size(border, WINDOW + 2 * width, WINDOW + 2 * width);
		wlr_scene_rect_set_clipped_region(
		    border, (struct clipped_region){.area = {width, width, WINDOW, WINDOW}});
		fx_rect_set_color(ground, i % 2 == 0 ? green : blue);
		draw(output);
		for (int k = 0; k < SIZE * SIZE; k++) {
			uint32_t color = frame[k] & 0xffffff;
			wrong += color != 0xff0000 && color != (i % 2 == 0 ? 0x00ff00U : 0x0000ffU);
		}
	}
	printf("%d pixels at the edge of a blur are not drawn\n", wrong);
	CHECK(wrong == 0);
	set_scale(output->output, 1);
	wlr_scene_node_destroy(&window->node);
	wlr_scene_node_destroy(&ground->node);
	fx_blur_set_kernel(before);
}

/* The noise in the blur: as strong as blur.noise says, as much above as below, and without stripes.
 */
static void test_noise(struct wlr_scene_output *output, struct wlr_scene *scene) {
	const struct blur_data before = *fx_blur_kernel();
	struct blur_data kernel = {1, 1, .2f, 1, 1, 1};
	fx_blur_set_kernel(kernel);
	struct wlr_scene_rect *ground =
	    wlr_scene_rect_create(&scene->tree, SIZE, SIZE, (float[4]){.4f, .4f, .4f, 1});
	struct wlr_scene_blur *blur = wlr_scene_blur_create(&scene->tree, SIZE, SIZE);
	draw(output);
	double off[SIZE][SIZE], sum = 0, square = 0, right = 0, below = 0, rows = 0, columns = 0;
	for (int y = 0; y < SIZE; y++) {
		for (int x = 0; x < SIZE; x++) {
			off[y][x] = (int)(at(x, y) & 0xff) - 102;
			sum += off[y][x];
			square += off[y][x] * off[y][x];
		}
	}
	for (int y = 0; y < SIZE; y++) {
		double row = 0, column = 0;
		for (int x = 0; x < SIZE; x++) {
			right += off[y][x] * off[y][(x + 1) % SIZE];
			below += off[y][x] * off[(y + 1) % SIZE][x];
			row += off[y][x];
			column += off[x][y];
		}
		rows += row * row;
		columns += column * column;
	}
	const double spread = sqrt(square / (SIZE * SIZE)), want = .2 * 255 / sqrt(12);
	printf("noise: mean %.2f, spread %.2f of %.2f, right %.3f, below %.3f, rows %.2f, columns "
	       "%.2f\n",
	       sum / (SIZE * SIZE), spread, want, right / square, below / square, rows / square,
	       columns / square);
	CHECK(fabs(sum / (SIZE * SIZE)) < .7 && fabs(spread - want) < .5);
	CHECK(fabs(right / square) < .07 && fabs(below / square) < .07);
	CHECK(rows / square < 1.6 && columns / square < 1.6); /* 1 is chance */
	wlr_scene_node_destroy(&blur->node);
	wlr_scene_node_destroy(&ground->node);
	fx_blur_set_kernel(before);
}

static void test_without(struct wlr_scene_output *output, struct wlr_scene *scene,
			 struct wlr_scene_output *other, bool shaders_fail) {
	wlr_scene_rect_create(&scene->tree, SIZE, SIZE, green);
	struct wlr_buffer *blue = color_buffer(0x0000ff, false);
	struct wlr_scene_buffer *window = wlr_scene_buffer_create(&scene->tree, blue);
	wlr_scene_buffer_set_corner_radii(window, corner_radii_all(RADIUS));
	struct wlr_scene_shadow *shadow =
	    wlr_scene_shadow_create(&scene->tree, SIZE, SIZE, 4, 8, (float[4]){1, 1, 1, .5f});
	struct wlr_scene_blur *blur = wlr_scene_blur_create(&scene->tree, WINDOW, WINDOW);
	struct wlr_scene_rect *border = wlr_scene_rect_create(&scene->tree, WINDOW, WINDOW, red);
	wlr_scene_rect_set_clipped_region(
	    border, (struct clipped_region){{2, 2, WINDOW - 4, WINDOW - 4}, {0}});
	struct wlr_scene_rect *dim = wlr_scene_rect_create(&scene->tree, 8, 8, red);
	wlr_scene_node_set_position(&dim->node, SIZE - 8, 0);
	wlr_scene_rect_set_corner_radius(dim, 4);
	draw(output);
	CHECK(at(0, 0) == 0xff0000 && at(SIZE - 1, 0) != 0xff0000);

	if (shaders_fail) {
		fx_draw_failed = true;
		draw(output); /* the frame that finds it */
		fx_draw_failed = false;
	} else {
		fx_handover_forget_check();
		fx_handover_check(other);
	}
	CHECK(!fx_handover_holds);
	CHECK(shadow->color[3] == 0 && blur->color[3] == 0 && border->color[3] == 0);
	draw(output);
	for (int i = 0; i < SIZE * SIZE; i++) {
		int x = i % SIZE, y = i / SIZE;
		uint32_t want = x >= SIZE - 8 && y < 8	   ? 0xff0000
				: x < WINDOW && y < WINDOW ? 0x0000ff
							   : 0x00ff00;
		CHECK(at(x, y) == want);
	}
	fx_handover_holds = true;
	struct wlr_scene_node *node, *next;
	wl_list_for_each_safe(node, next, &scene->tree.children, link) {
		wlr_scene_node_destroy(node);
	}
	wlr_buffer_drop(blue);
}

static struct wlr_output *add_output(struct wlr_backend *backend, struct wlr_allocator *allocator,
				     struct wlr_renderer *renderer) {
	struct wlr_output *output = wlr_headless_add_output(backend, SIZE, SIZE);
	CHECK(output != NULL && wlr_output_init_render(output, allocator, renderer));
	struct wlr_output_state state;
	wlr_output_state_init(&state);
	wlr_output_state_set_enabled(&state, true);
	CHECK(wlr_output_commit_state(output, &state));
	wlr_output_state_finish(&state);
	return output;
}

static void test_shaders(struct wlr_output *output) {
	struct wlr_output_state state;
	wlr_output_state_init(&state);
	struct wlr_render_pass *pass = wlr_output_begin_render_pass(output, &state, NULL);
	CHECK(pass != NULL);
	int made = 0;
	while (fx_draw_make_next()) {
		made++;
	}
	CHECK(made >= 10 && !fx_draw_failed);
	CHECK(wlr_render_pass_submit(pass));
	wlr_output_state_finish(&state);
}

/* Our pass clears what the scene draws, so both have to agree on that in each frame. */
static void test_damage(void) {
	struct wlr_buffer *buffers[4];
	for (int i = 0; i < 4; i++) {
		buffers[i] = color_buffer(0, true);
	}
	struct wlr_damage_ring ring;
	wlr_damage_ring_init(&ring);
	pixman_region32_t ours, theirs;
	pixman_region32_init(&ours);
	pixman_region32_init(&theirs);
	srand(1);
	bool many = false;
	for (int turn = 0; turn < 2000; turn++) {
		for (int i = rand() % (turn % 10 == 0 ? 40 : 4); i > 0; i--) {
			const struct wlr_box box = {rand() % SIZE, rand() % SIZE, 1 + rand() % 9,
						    1 + rand() % 9};
			wlr_damage_ring_add_box(&ring, &box);
		}
		many |= pixman_region32_n_rects(&ring.current) > 20;
		const struct wlr_buffer *next = buffers[rand() % (turn < 1000 ? 3 : 4)];
		fx_frame_damage(&ring, next, &ours);
		wlr_damage_ring_rotate_buffer(&ring, (struct wlr_buffer *)next, &theirs);
		CHECK(pixman_region32_equal(&ours, &theirs));
	}
	CHECK(many);
	pixman_region32_fini(&ours);
	pixman_region32_fini(&theirs);
	wlr_damage_ring_finish(&ring);
	for (int i = 0; i < 4; i++) {
		wlr_buffer_drop(buffers[i]);
	}
}

/* Then nothing is cleared that the scene does not draw again. */
static void test_other_damage(struct wlr_scene_output *output, struct wlr_scene *scene) {
	if (next_rotate() == NULL) {
		puts("wlroots is in this file: no test with another one");
		return;
	}
	set_scale(output->output, 1.25f); /* at a whole one our pass clears next to nothing */
	struct wlr_scene_rect *glass =
	    wlr_scene_rect_create(&scene->tree, SIZE, SIZE, (float[4]){0, .5f, 0, .5f});
	for (int i = 0; i < 4; i++) {
		draw(output); /* into each buffer */
	}
	const uint32_t color = at(0, 0);
	CHECK(color != 0);
	draws_half = true;
	fx_handover_forget_check();
	draw(output);
	CHECK(!fx_damage_holds && fx_handover_holds);
	for (int i = 0; i < SIZE * SIZE; i++) {
		CHECK(at(i % SIZE, i / SIZE) == color);
	}
	draws_half = false;
	fx_handover_forget_check();
	draw(output);
	CHECK(fx_damage_holds && fx_handover_holds && at(0, 0) == color);
	wlr_scene_node_destroy(&glass->node);
	set_scale(output->output, 1);
}

int main(void) {
	test_damage();
	struct wl_display *display = wl_display_create();
	struct wlr_backend *backend =
	    wlr_headless_backend_create(wl_display_get_event_loop(display));
	CHECK(backend != NULL);
	real = fx_renderer_create(backend);
	if (real == NULL || fx_get_renderer(real) == NULL) {
		puts("SKIP: no GLES2 renderer");
		return 77;
	}
	struct wlr_allocator *allocator = wlr_allocator_autocreate(backend, real);
	CHECK(allocator != NULL);
	struct wlr_renderer other;
	wlr_renderer_init(&other, &other_impl, real->render_buffer_caps);
	struct wlr_scene *scene = wlr_scene_create();
	struct wlr_scene_output *output =
	    wlr_scene_output_create(scene, add_output(backend, allocator, real));
	struct wlr_scene_output *changed =
	    wlr_scene_output_create(scene, add_output(backend, allocator, &other));
	CHECK(wlr_backend_start(backend));
	test_shaders(output->output);
	test_handover(output, scene);
	test_scanout(output, scene);
	test_gone(output, scene);
	test_limit(output, scene);
	test_below_background(output, scene);
	test_edge(output, scene);
	test_noise(output, scene);
	test_other_damage(output, scene);
	test_without(output, scene, changed, true);
	test_without(output, scene, changed, false);
	wlr_scene_node_destroy(&scene->tree.node);
	wlr_backend_destroy(backend);
	wlr_allocator_destroy(allocator);
	wlr_renderer_destroy(real);
	wl_display_destroy(display);
	return 0;
}
