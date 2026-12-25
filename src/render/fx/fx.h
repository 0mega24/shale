// SPDX-License-Identifier: BSD-2-Clause
/* What the files of this folder share. */
#ifndef SHALE_RENDER_FX_FX_H
#define SHALE_RENDER_FX_FX_H

#define FX_USES_WLROOTS
#include <GLES2/gl2.h>
#include <pixman.h>
#include <wlr/render/interface.h>
#include <wlr/util/addon.h>

#include "render/fx/scene.h"

/* --- shapes.c: rounding, the corners and the hole, on one output */

/* How the scene of wlroots lies on the buffer of an output. */
struct fx_view {
	int x, y;	   /* in the layout */
	int width, height; /* of the buffer */
	int turned_width, turned_height;
	float scale;
	enum wl_output_transform transform;
};

/* A box with round corners, in pixels of the buffer. */
struct fx_shape {
	struct wlr_box box;
	struct wlr_box part; /* what of it is drawn: the rest is outside of the limits */
	float radii[4];	     /* clockwise from the top left */
	float framed;	     /* the alpha of the border that lies over its edge; 0: none */
};

/* A window buffer that shale rounds. */
struct fx_buffer {
	struct wlr_addon addon;
	struct wlr_scene_buffer *buffer;
	struct wl_list link; /* fx_buffers */
	struct fx_corner_radii corners;
	struct fx_sides outside;
	pixman_region32_t opaque; /* with the corners */
	bool cut;		  /* the scene has the region without them */
	bool all_opaque;
	uint32_t serial; /* for fx_block_out */
};
extern struct wl_list fx_buffers;

struct wlr_box fx_view_box(const struct fx_view *view, struct wlr_box box);
/* Rounded to the outside. */
void fx_view_region(const struct fx_view *view, pixman_region32_t *region);
void fx_view_layout(const struct fx_view *view, pixman_region32_t *region);
/* Its box in the layout, as wlroots makes it: what lies outside is not drawn. */
struct wlr_box fx_view_logical(const struct fx_view *view);
struct seen_place {
	struct wlr_box place; /* in the layout */
	struct wlr_box box;   /* on the screen, as it is drawn */
};
/* From what a node hides in the layout to the pixels that it covers for sure: rounded to the
 * inside. All else in this file goes to the outside, so what is drawn and what is cleared can
 * overlap, and leave nothing between them. */
void fx_view_covered(const struct fx_view *view, const struct seen_place *seen,
		     pixman_region32_t *region);
/* Leaves of the region the pixels that no opaque node covers, and that the scene may not clear. */
void fx_view_open(const struct fx_view *view, const struct wlr_scene *scene,
		  pixman_region32_t *region);
/* The last row and column of a screen that the scale does not divide, where no wallpaper ends. */
void fx_view_rest(const struct fx_view *view, pixman_region32_t *region);

struct fx_shape fx_rect_shape(const struct fx_view *view, const struct fx_rect *fx);
/* False: no hole. */
bool fx_rect_hole(const struct fx_view *view, const struct fx_rect *fx, struct fx_shape *hole);
struct fx_shape fx_buffer_shape(const struct fx_view *view, const struct fx_buffer *fx);
struct fx_shape fx_blur_shape(const struct fx_view *view, const struct fx_rect *fx);
bool fx_buffer_is_empty(const struct wlr_scene_buffer *buffer);

/* --- nodes.c */
struct wlr_box fx_box_grow(struct wlr_box box, struct fx_sides sides);
/* The border that is drawn around this node, or NULL. */
const struct fx_rect *fx_node_frame(const struct wlr_scene_node *node);
/* NULL: shale does not round it. */
struct fx_buffer *fx_buffer_get(struct wlr_scene_buffer *buffer);

/* --- handover.c */
extern bool fx_handover_holds;
extern bool fx_damage_holds; /* fx_frame_damage is right */
void fx_rect_register(struct fx_rect *fx);
void fx_rect_unregister(struct fx_rect *fx);
/* Gives wlroots the color that brings the rectangle to our pass, and damages it. */
void fx_rect_hand_over(struct fx_rect *fx);
/* The same rectangle in another paint, for one with a hole. */
void fx_rect_repaint(struct fx_rect *fx);
/* Such a color is never drawn as it is. */
bool fx_color_is_ours(const struct wlr_render_color *color);
struct fx_rect *fx_rect_from_color(const struct wlr_render_color *color);
struct fx_buffer *fx_buffer_from_alpha(const float *alpha);
/* A rectangle that stands for a buffer with round corners: fx_block_out. Else NULL. */
struct fx_buffer *fx_buffer_from_color(const struct wlr_render_color *color);
/* opaque: what the client says about its buffer; NULL: the same as before. */
void fx_buffer_cut_corners(struct fx_buffer *fx, const pixman_region32_t *opaque);
/* Runs once, before the first frame. */
void fx_handover_check(struct wlr_scene_output *output);
/* From now on windows are drawn without our parts. Not within a frame. */
void fx_handover_give_up(void);
/* For the tests: it runs again. */
void fx_handover_forget_check(void);
/* The pass that notes for the check what it gets, or NULL. */
struct wlr_render_pass *fx_handover_pass(void);
/* What the scene is about to draw into this buffer. */
void fx_frame_damage(const struct wlr_damage_ring *ring, const struct wlr_buffer *buffer,
		     pixman_region32_t *damage);
/* What an opaque window hides in this region (of the layout) is drawn in the next frame too. */
void fx_show_hidden(struct wlr_scene_node *node, const pixman_region32_t *region);
/* And this node, if it is black. */
void fx_show_black(struct wlr_scene_node *node);

/* --- renderer.c */
struct fx_texture {
	GLuint texture, framebuffer;
	int width, height;
};

struct fx_pass {
	struct wlr_render_pass base;
	struct wlr_render_pass *inner;
	struct wlr_buffer *buffer, *target; /* another one only for a cursor plane, cursor.c */
	struct wlr_texture *texture;	    /* of the buffer, for the blur */
	struct fx_renderer *renderer;
	struct fx_output *output; /* NULL: not a frame of the scene */
};

struct fx_renderer {
	struct wlr_renderer base;
	struct wlr_renderer *inner;
	struct wl_listener lost;
	uint32_t resets; /* the names of GL from before the last one are gone */
};

struct fx_renderer *fx_renderer_from(struct wlr_renderer *renderer);
/* Draws to the buffer of the pass again. */
void fx_pass_bind(struct fx_pass *pass);

static inline bool fx_same_color(const float a[static 4], const float b[static 4]) {
	return a[0] == b[0] && a[1] == b[1] && a[2] == b[2] && a[3] == b[3];
}

/* --- cursor.c */
/* The buffer that a pass to this one draws into, and the copy after it. For most it is the same
 * one. */
struct wlr_buffer *fx_cursor_drawn(struct wlr_buffer *base);
bool fx_cursor_copy(struct wlr_buffer *base);

/* --- draw.c */
void fx_draw_reset(void);
extern bool fx_draw_failed; /* a shader does not work: no more effects */
/* Leaves of the region what the rectangle colors, and a little more at the corners. */
void fx_draw_keep_box(const struct fx_view *view, const struct fx_rect *fx,
		      pixman_region32_t *region);
void fx_draw_rect(struct fx_pass *pass, struct fx_rect *fx, const pixman_region32_t *clip);
/* PQ or BT.2020: wlroots draws it as if it was a color of the desktop. */
bool fx_has_light(const struct wlr_render_texture_options *options);
/* wlroots draws it. */
void fx_draw_plain(struct fx_pass *pass, struct fx_buffer *fx,
		   const struct wlr_render_texture_options *options);
/* fx: with its round corners, or NULL for one without. */
void fx_draw_buffer(struct fx_pass *pass, struct fx_buffer *fx,
		    const struct wlr_render_texture_options *options);

/* All of a texture that is as large as the screen. False: the shader for HDR does not work. */
extern bool fx_draw_hdr_failed;
bool fx_draw_finished(struct fx_pass *pass, GLuint texture, const pixman_region32_t *clip,
		      double degrees, bool hdr, const struct wlr_gamma_control_v1 *night);

/* A blur of a region of the screen. */
struct fx_blur_job {
	const pixman_region32_t *region;
	GLuint source;
	struct wlr_box source_box; /* what of the screen the texture holds */
	const struct fx_texture *target;
	struct wlr_box target_box;
	int width, height; /* of the screen */
	struct blur_data kernel;
	struct fx_texture *levels; /* one for each pass of the kernel: 1/2, 1/4 ... of the screen */
};
bool fx_draw_blur(const struct fx_blur_job *job);
/* Without the kernel. */
void fx_draw_copy(const struct fx_blur_job *job);
void fx_expand(pixman_region32_t *region, int distance);

/* --- blur_frame.c */
/* As the output is now. */
struct fx_view fx_view_of(const struct wlr_scene_output *output);
struct fx_kept {
	struct wl_list link; /* fx_output.kept */
	const struct fx_rect *owner;
	struct wlr_box box;
	struct fx_texture blurred, plain; /* plain: only the background has it, for weaker blurs */
	pixman_region32_t valid, pending; /* on the screen */
	struct blur_data kernel;
	uint64_t drawn; /* when, in draws of kept blurs */
	bool from_background, wants_plain, used;
};

#define FX_MAX_PASSES 10

struct fx_output {
	struct wl_list link;
	struct wlr_scene_output *scene_output;
	struct wl_listener destroy;
	struct fx_view view;
	struct wl_list kept;
	struct fx_texture levels[FX_MAX_PASSES];
	struct wl_array nodes; /* struct seen_node: the last frame, from the bottom */
	bool drawing;
	pixman_region32_t damage;  /* what this frame draws */
	pixman_region32_t sampled; /* what of it because a blur looks at it */

	bool picture;		   /* for fx_scene_output_build_picture */
	struct wlr_buffer *buffer; /* a picture: the last one, only to compare */
	pixman_region32_t region;  /* a picture: what of the buffer is right */
};
/* The frame that is drawn now. */
extern struct fx_output *fx_current;

/* The blur for this rectangle, up to date; NULL: there is none. Binds other framebuffers. */
struct fx_kept *fx_kept_draw(struct fx_pass *pass, const struct fx_rect *fx);
/* The rectangle is gone. */
void fx_kept_forget(const struct fx_rect *fx);

/* Makes it this large; its content is lost when it was not. Needs the context. */
bool fx_texture_resize(struct fx_texture *texture, int width, int height);
/* Works without the context: the next pass frees it. */
void fx_texture_drop(struct fx_texture *texture);
void fx_textures_collect(void);
/* The context is gone, and all textures with it. */
void fx_textures_lost(void);

#endif /* SHALE_RENDER_FX_FX_H */
