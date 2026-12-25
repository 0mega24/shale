// SPDX-License-Identifier: BSD-2-Clause AND MIT
/* What shale draws beside the content of the clients: round corners, borders, shadows and blur.
 * The scene of wlroots places these parts, and our renderer (renderer.c) draws them. The names are
 * those of SceneFX, where the shaders and the blur come from (LICENSE). */
#ifndef SHALE_RENDER_FX_SCENE_H
#define SHALE_RENDER_FX_SCENE_H

#include <stdbool.h>
#include <stdint.h>
#include <wlr/types/wlr_scene.h>
#include <wlr/util/box.h>

struct fx_frame;
struct wlr_backend;

/* Clockwise. */
struct fx_corner_radii {
	uint16_t top_left, top_right, bottom_right, bottom_left;
};

struct clipped_region {
	struct wlr_box area; /* from the corner of the node */
	struct fx_corner_radii corners;
};

/* How much of a part lies outside the limits of its tree. */
struct fx_sides {
	int left, top, right, bottom;
};

struct blur_data {
	int num_passes;
	float radius, noise, brightness, contrast, saturation;
};

static inline struct fx_corner_radii corner_radii_new(int top_left, int top_right, int bottom_right,
						      int bottom_left) {
	int r[4] = {top_left, top_right, bottom_right, bottom_left};
	for (int i = 0; i < 4; i++) {
		r[i] = r[i] < 0 ? 0 : r[i] > UINT16_MAX ? UINT16_MAX : r[i];
	}
	return (struct fx_corner_radii){(uint16_t)r[0], (uint16_t)r[1], (uint16_t)r[2],
					(uint16_t)r[3]};
}

static inline struct fx_corner_radii corner_radii_all(int radius) {
	return corner_radii_new(radius, radius, radius, radius);
}

static inline bool fx_corner_radii_eq(struct fx_corner_radii a, struct fx_corner_radii b) {
	return a.top_left == b.top_left && a.top_right == b.top_right &&
	       a.bottom_right == b.bottom_right && a.bottom_left == b.bottom_left;
}

#define FX_MAX_COLORS 8

/* One color, or a gradient of more of them in even steps. */
struct fx_paint {
	float colors[FX_MAX_COLORS][4];
	int count;
	float degrees; /* where the last color is seen from the middle, clockwise; 0: right */
};

/* A shadow, a blur and the picture of the background are rectangles of wlroots too. */
#define wlr_scene_shadow wlr_scene_rect
#define wlr_scene_blur wlr_scene_rect
#define wlr_scene_optimized_blur wlr_scene_rect

enum fx_kind {
	FX_BOX, /* one color, with round corners and a hole */
	FX_SHADOW,
	FX_BLUR,
	FX_BACKGROUND, /* nothing to see: the blur of what is below it is kept for others */
};

struct fx_rect {
	struct wlr_addon addon;
	struct wlr_scene_rect *rect;
	enum fx_kind kind;
	uint32_t slot, serial; /* handover.c */
	bool ignores_input;
	float color[4]; /* the mean one of a gradient */
	struct fx_paint paint;
	uint32_t painted; /* how often it got another paint in its place */
	struct fx_corner_radii corners;
	struct clipped_region hole; /* from the corner of the whole one */
	struct fx_sides outside;    /* the node is only what is inside, see fx_tree_set_limits */
	float sigma;

	float strength, alpha; /* from here to mask_addon: FX_BLUR */
	bool background_only;  /* it shows the blur of the background */
	bool shares;	       /* and in this frame as it is, without a picture of its own */
	struct wlr_scene_buffer *mask;
	struct wlr_addon mask_addon;

	struct fx_frame *frame; /* of the tree that it frames, or NULL */

	bool dirty; /* FX_BACKGROUND: something below it changed since it was drawn */
};

/* NULL for a rectangle that is only that. */
struct fx_rect *fx_rect_get(const struct wlr_scene_rect *rect);
/* What of it shows: 0 is nothing. */
float fx_rect_alpha(const struct wlr_scene_rect *rect);
/* The border around what is in this tree: the content and its blur end where the border begins. */
void fx_tree_set_frame(struct wlr_scene_tree *tree, struct wlr_scene_rect *frame);
/* What is in this tree ends at the box, from the corner of the tree. NULL: at none. The rectangles
 * are cropped, and are drawn as a part of the whole one: so the input, the damage, the outputs of a
 * window and its pictures know nothing of what is outside. False: the limits are the same. */
bool fx_tree_set_limits(struct wlr_scene_tree *tree, const struct wlr_box *limits);
/* False: it has none. */
bool fx_tree_get_limits(struct wlr_scene_tree *tree, struct wlr_box *limits);
/* Moves and resizes the whole rectangle, within the limits of its tree. */
void fx_rect_place(struct wlr_scene_rect *rect, struct wlr_box box);

void wlr_scene_rect_set_corner_radius(struct wlr_scene_rect *rect, int radius);
void wlr_scene_rect_set_corner_radii(struct wlr_scene_rect *rect, struct fx_corner_radii corners);
void wlr_scene_rect_set_clipped_region(struct wlr_scene_rect *rect, struct clipped_region hole);
void fx_rect_set_color(struct wlr_scene_rect *rect, const float color[static 4]);
/* Colors multiplied by their alpha. A border that stays where it is damages only its own pixels.
 */
void fx_rect_set_paint(struct wlr_scene_rect *rect, const struct fx_paint *paint);
/* Whether an output that is on shows a pixel of it. */
bool fx_rect_is_seen(const struct wlr_scene_rect *rect);
bool fx_paint_same(const struct fx_paint *a, const struct fx_paint *b);
void fx_rect_ignore_input(struct wlr_scene_rect *rect);

void wlr_scene_buffer_set_corner_radii(struct wlr_scene_buffer *buffer,
				       struct fx_corner_radii corners);
struct fx_corner_radii fx_buffer_corners(struct wlr_scene_buffer *buffer);
/* The corners are those of a larger box, and the buffer shows a part of it. */
void fx_buffer_set_outside(struct wlr_scene_buffer *buffer, struct fx_sides outside);
struct fx_sides fx_buffer_outside(struct wlr_scene_buffer *buffer);
/* The opaque region without a care for the corners. It has to be set again after each new buffer.
 */
void fx_buffer_set_opaque(struct wlr_scene_buffer *buffer, const pixman_region32_t *opaque);
const pixman_region32_t *fx_buffer_opaque(struct wlr_scene_buffer *buffer);

struct wlr_scene_shadow *wlr_scene_shadow_create(struct wlr_scene_tree *parent, int width,
						 int height, int radius, float sigma,
						 const float color[static 4]);
void wlr_scene_shadow_set_corner_radius(struct wlr_scene_shadow *shadow, int radius);
void wlr_scene_shadow_set_blur_sigma(struct wlr_scene_shadow *shadow, float sigma);
void wlr_scene_shadow_set_color(struct wlr_scene_shadow *shadow, const float color[static 4]);
void wlr_scene_shadow_set_clipped_region(struct wlr_scene_shadow *shadow,
					 struct clipped_region hole);

struct wlr_scene_blur *wlr_scene_blur_create(struct wlr_scene_tree *parent, int width, int height);
void wlr_scene_blur_set_size(struct wlr_scene_blur *blur, int width, int height);
void wlr_scene_blur_set_corner_radius(struct wlr_scene_blur *blur, int radius);
void wlr_scene_blur_set_corner_radii(struct wlr_scene_blur *blur, struct fx_corner_radii corners);
void wlr_scene_blur_set_strength(struct wlr_scene_blur *blur, float strength);
void wlr_scene_blur_set_alpha(struct wlr_scene_blur *blur, float alpha);
void wlr_scene_blur_set_should_only_blur_bottom_layer(struct wlr_scene_blur *blur, bool only);
/* The blur shows only where this buffer is not fully transparent. NULL: everywhere. */
void wlr_scene_blur_set_transparency_mask_source(struct wlr_scene_blur *blur,
						 struct wlr_scene_buffer *mask);

struct wlr_scene_optimized_blur *wlr_scene_optimized_blur_create(struct wlr_scene_tree *parent,
								 int width, int height);
void wlr_scene_optimized_blur_set_size(struct wlr_scene_optimized_blur *blur, int width,
				       int height);
void wlr_scene_optimized_blur_mark_dirty(struct wlr_scene_optimized_blur *blur);

/* How large the blur is; the settings and the strength count in it. */
int blur_data_calc_size(const struct blur_data *data);
/* The kernel at this strength, from 0 to 1. */
struct blur_data fx_blur_strength(const struct blur_data *data, float strength);
/* How many pixels of the screen the kernel reaches at most. */
int fx_blur_reach(const struct blur_data *kernel);
/* One kernel for all scenes. */
struct blur_data *fx_blur_kernel(void);
void fx_blur_set_kernel(struct blur_data data);
/* The memory of the kept blurs, in bytes. */
size_t fx_blur_memory(void);
/* How much of it the blurs of windows may take after a frame. */
void fx_blur_set_limit(size_t bytes);
/* Each kept blur of this output is drawn again with its next frame. */
void fx_blur_forget(struct wlr_scene_output *output);

void fx_node_size(struct wlr_scene_node *node, int *width, int *height);
/* Where this node hides what is below it, in the layout, for a node at x, y. */
void fx_node_opaque(struct wlr_scene_node *node, int x, int y, pixman_region32_t *opaque);

/* NULL: no GLES2, or an error that is in the log. */
struct wlr_renderer *fx_renderer_create(struct wlr_backend *backend);
/* The GLES2 renderer of wlroots inside it, or NULL. */
struct wlr_renderer *fx_get_renderer(struct wlr_renderer *renderer);
/* Draws a texture of the size of the frame, turned clockwise around its middle, and black beside
 * it. hdr: with the signal of hdr.c, and what the gamma table of a night light does, or NULL.
 * False: this pass has no shaders of ours. */
bool fx_pass_add_finished(struct wlr_render_pass *pass, struct wlr_texture *texture,
			  const pixman_region32_t *clip, double degrees, bool hdr,
			  const struct wlr_gamma_control_v1 *night);
/* The nits of white on the monitor that is drawn now. Without HDR it is what BT.2408 has. */
#define FX_WHITE 203
extern float fx_white;
/* For a picture that holds more light than white has. NULL: there is none, or no shader for it. */
const struct wlr_drm_format *fx_light_format(struct wlr_renderer *renderer);
/* After a reset of the GPU: one of ours works with a new renderer of wlroots, and who has its
 * address keeps it. All textures are gone. False: there is none yet, and it is as it was. */
bool fx_renderer_replace(struct wlr_renderer *renderer, struct wlr_backend *backend);
/* Makes one more of the usual shaders, in the current context. False: there is none left. */
bool fx_draw_make_next(void);

struct wlr_scene_node *fx_scene_node_at(struct wlr_scene_node *node, double lx, double ly,
					double *nx, double *ny);
bool fx_scene_output_build_state(struct wlr_scene_output *output, struct wlr_output_state *state,
				 const struct wlr_scene_output_state_options *options);
/* Adds what the last frame drew more than its damage, because a blur looks at it. */
void fx_scene_output_add_drawn(const struct wlr_scene_output *output, pixman_region32_t *region);
bool fx_scene_output_commit(struct wlr_scene_output *output,
			    const struct wlr_scene_output_state_options *options);
/* Another picture of the last frame, without what fx_leave_out and fx_block_out took. Only the
 * region is right in its buffer. */
struct fx_picture {
	struct wlr_swapchain *swapchain;
	const pixman_region32_t *region; /* in the layout */
	const pixman_region32_t *damage; /* of the frame, on the screen */
	pixman_region32_t *changed;	 /* gets what of the region is new, on the screen */
};
/* False: there is no picture. */
bool fx_scene_output_build_picture(struct wlr_scene_output *output,
				   const struct fx_picture *picture,
				   struct wlr_output_state *state);
/* The next picture has something else in the region, or a client waits for it. changed: gets the
 * boxes of what is new, on the screen. */
bool fx_picture_is_old(const struct wlr_scene_output *output, const pixman_region32_t *region,
		       pixman_region32_t *changed);
/* No picture comes after the last one. */
void fx_picture_forget(struct wlr_scene_output *output);
/* Off in the next picture, with all that is in it. */
void fx_leave_out(struct wlr_scene_node *node);
/* Black in the next picture, whatever is in it. */
void fx_block_out(struct wlr_scene_buffer *buffer);
/* All is again as it was before the picture. */
void fx_hide_again(void);
/* One of the attach_render_locks of the output is ours: a window has its corners cut. */
bool fx_scene_output_holds_lock(const struct wlr_scene_output *output);

/* These functions of wlroots do not know our rectangles. */
#ifndef FX_USES_WLROOTS
#define wlr_scene_rect_set_color fx_rect_set_color
#define wlr_scene_node_at fx_scene_node_at
#define wlr_scene_output_build_state fx_scene_output_build_state
#define wlr_scene_output_commit fx_scene_output_commit
#endif

#endif /* SHALE_RENDER_FX_SCENE_H */
