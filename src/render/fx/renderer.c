// SPDX-License-Identifier: BSD-2-Clause
/* A renderer around the GLES2 renderer of wlroots. That one draws all plain content and does the
 * formats, the timelines and the timers. This one takes our rectangles and the round windows out
 * of the frame, and draws them with draw.c. */
#include <drm_fourcc.h>
#include <stdlib.h>
#include <wlr/render/allocator.h>
#include <wlr/render/gles2.h>
#include <wlr/render/pass.h>

#include "render/fx/fx.h"
#include "shale.h"

static const struct wlr_renderer_impl renderer_impl;
static const struct wlr_render_pass_impl pass_impl;

struct fx_renderer *fx_renderer_from(struct wlr_renderer *renderer) {
	struct fx_renderer *fx = NULL;
	return renderer->WLR_PRIVATE.impl == &renderer_impl ? wl_container_of(renderer, fx, base)
							    : NULL;
}

struct wlr_renderer *fx_get_renderer(struct wlr_renderer *renderer) {
	struct fx_renderer *fx = renderer != NULL ? fx_renderer_from(renderer) : NULL;
	return fx != NULL ? fx->inner : NULL;
}

/* --- the pass */
/* For a window that is black in a picture: as one with round corners and black content. */
static bool add_black_buffer(struct fx_pass *pass, const struct wlr_render_rect_options *options) {
	bool picture = pass->output != NULL && pass->output->picture && pass->renderer->ready;
	struct fx_buffer *fx = picture ? fx_buffer_from_color(&options->color) : NULL;
	struct wlr_texture *black =
	    fx != NULL && options->clip != NULL
		? wlr_texture_from_pixels(pass->renderer->inner, DRM_FORMAT_XRGB8888, 4, 1, 1,
					  &(uint32_t){0})
		: NULL;
	if (black == NULL) {
		return false;
	}
	fx_draw_buffer(pass, fx,
		       &(struct wlr_render_texture_options){
			   .texture = black,
			   .dst_box = options->box,
			   .clip = options->clip,
		       });
	wlr_texture_destroy(black);
	return true;
}

/* What covers a whole monitor covers its last row and column too, which are in no logical pixel
 * when the scale does not divide it. A larger node would reach over the monitor beside it. */
static void add_plain_rect(struct fx_pass *pass, const struct wlr_render_rect_options *options) {
	struct wlr_box all = {0}, both;
	if (pass->output != NULL) {
		const struct fx_view *view = &pass->output->view;
		all = fx_view_box(view, fx_view_logical(view));
	}
	if (options->clip == NULL || !wlr_box_intersection(&both, &options->box, &all) ||
	    !wlr_box_equal(&both, &all)) {
		wlr_render_pass_add_rect(pass->inner, options);
		return;
	}
	struct wlr_render_rect_options whole = *options;
	pixman_region32_t clip, rest;
	pixman_region32_init(&clip);
	pixman_region32_init(&rest);
	fx_view_rest(&pass->output->view, &rest);
	pixman_region32_intersect(&rest, &rest, &pass->output->damage);
	pixman_region32_union(&clip, options->clip, &rest);
	whole.box = (struct wlr_box){0, 0, pass->buffer->width, pass->buffer->height};
	whole.clip = &clip;
	wlr_render_pass_add_rect(pass->inner, &whole);
	pixman_region32_fini(&clip);
	pixman_region32_fini(&rest);
}

static void pass_add_rect(struct wlr_render_pass *base,
			  const struct wlr_render_rect_options *options) {
	struct fx_pass *pass = wl_container_of(base, pass, base);
	if (!fx_color_is_ours(&options->color)) {
		if (!add_black_buffer(pass, options)) {
			add_plain_rect(pass, options);
		}
		return;
	}
	struct fx_rect *fx = fx_rect_from_color(&options->color);
	if (fx != NULL && pass->output != NULL && pass->renderer->ready && options->clip != NULL) {
		fx_draw_rect(pass, fx, options->clip);
	}
}

static void pass_add_texture(struct wlr_render_pass *base,
			     const struct wlr_render_texture_options *options) {
	struct fx_pass *pass = wl_container_of(base, pass, base);
	struct fx_buffer *fx = pass->output != NULL && pass->renderer->ready
				   ? fx_buffer_from_alpha(options->alpha)
				   : NULL;
	if (fx != NULL && fx->cut && options->clip != NULL) {
		fx_draw_buffer(pass, fx, options);
	} else if (pass->renderer->ready && fx_has_light(options)) {
		fx_draw_buffer(pass, NULL, options);
	} else {
		wlr_render_pass_add_texture(pass->inner, options);
	}
}

static bool pass_submit(struct wlr_render_pass *base) {
	struct fx_pass *pass = wl_container_of(base, pass, base);
	if (pass->texture != NULL) {
		wlr_texture_destroy(pass->texture);
	}
	bool ok = wlr_render_pass_submit(pass->inner) && fx_cursor_copy(pass->target);
	free(pass);
	return ok;
}

static const struct wlr_render_pass_impl pass_impl = {
    .submit = pass_submit,
    .add_texture = pass_add_texture,
    .add_rect = pass_add_rect,
};

bool fx_pass_add_finished(struct wlr_render_pass *base, struct wlr_texture *texture,
			  const pixman_region32_t *clip, double degrees, bool hdr,
			  const struct wlr_gamma_control_v1 *night) {
	struct wlr_gles2_texture_attribs attribs;
	if (base->impl != &pass_impl || !wlr_texture_is_gles2(texture)) {
		return false;
	}
	struct fx_pass *pass = wl_container_of(base, pass, base);
	wlr_gles2_texture_get_attribs(texture, &attribs);
	if (!pass->renderer->ready || attribs.target != GL_TEXTURE_2D) {
		return false;
	}
	fx_pass_bind(pass);
	return fx_draw_finished(pass, attribs.tex, clip, degrees, hdr, night);
}

void fx_pass_bind(struct fx_pass *pass) {
	glBindFramebuffer(GL_FRAMEBUFFER,
			  wlr_gles2_renderer_get_buffer_fbo(pass->renderer->inner, pass->buffer));
	glViewport(0, 0, pass->buffer->width, pass->buffer->height);
}

/* --- new memory with light */
/* Which renderer has drawn in a buffer: one from before a reset leaves nothing that counts. */
struct seen {
	struct wlr_addon addon;
	uint32_t resets;
};

static void seen_destroy(struct wlr_addon *addon) {
	struct seen *seen = wl_container_of(addon, seen, addon);
	wlr_addon_finish(&seen->addon);
	free(seen);
}

static const struct wlr_addon_interface seen_impl = {
    .name = "shale-seen",
    .destroy = seen_destroy,
};

/* New memory of floats can hold values that are no number. What is drawn over one with a blend, as
 * the edges of an opaque window are, is no number either, and stays so. */
static bool needs_clear(const struct fx_renderer *renderer, struct wlr_buffer *buffer) {
	struct wlr_dmabuf_attributes dmabuf;
	struct wlr_shm_attributes shm;
	uint32_t format = wlr_buffer_get_dmabuf(buffer, &dmabuf) ? dmabuf.format
			  : wlr_buffer_get_shm(buffer, &shm)	 ? shm.format
								 : DRM_FORMAT_INVALID;
	if (format != DRM_FORMAT_ABGR16161616F) {
		return false;
	}
	struct wlr_addon *found = wlr_addon_find(&buffer->addons, NULL, &seen_impl);
	struct seen *seen;
	if (found != NULL) {
		seen = wl_container_of(found, seen, addon);
		if (seen->resets == renderer->resets) {
			return false;
		}
	} else {
		seen = shale_xcalloc(1, sizeof(*seen));
		wlr_addon_init(&seen->addon, &buffer->addons, NULL, &seen_impl);
	}
	seen->resets = renderer->resets;
	return true;
}

/* --- the renderer */
static struct wlr_render_pass *begin_pass(struct wlr_renderer *base, struct wlr_buffer *target,
					  const struct wlr_buffer_pass_options *options) {
	struct wlr_render_pass *check = fx_handover_pass();
	if (check != NULL) {
		return check;
	}
	struct fx_renderer *renderer = wl_container_of(base, renderer, base);
	struct wlr_buffer *buffer = fx_cursor_drawn(target);
	struct wlr_render_pass *inner =
	    wlr_renderer_begin_buffer_pass(renderer->inner, buffer, options);
	if (inner == NULL) {
		return NULL;
	}
	/* Only a pass has the context of the renderer. */
	if (!renderer->ready && !renderer->failed) {
		renderer->ready = fx_draw_init();
		renderer->failed = !renderer->ready;
		if (renderer->failed) {
			shale_log_error("windows have no round corners, borders, shadows and blur");
		}
	}
	if (needs_clear(renderer, buffer)) {
		wlr_render_pass_add_rect(inner, &(struct wlr_render_rect_options){
						    .box = {0, 0, buffer->width, buffer->height},
						    .color = {0, 0, 0, 1},
						    .blend_mode = WLR_RENDER_BLEND_MODE_NONE,
						});
	}
	struct fx_pass *pass = shale_xcalloc(1, sizeof(*pass));
	wlr_render_pass_init(&pass->base, &pass_impl);
	pass->inner = inner;
	pass->buffer = buffer;
	pass->target = target;
	pass->renderer = renderer;
	pass->output = fx_current;
	fx_textures_collect();
	if (pass->output != NULL) {
		/* The scene does it too, but not under the edges of what is opaque, nor where a
		 * blur looks at what an opaque window hides. */
		struct fx_output *output = pass->output;
		if (fx_damage_holds) {
			fx_frame_damage(&output->scene_output->damage_ring, target,
					&output->damage);
		} else {
			pixman_region32_copy(&output->damage, &output->sampled);
		}
		pixman_region32_t open;
		pixman_region32_init(&open);
		pixman_region32_copy(&open, &output->damage);
		fx_view_open(&output->view, output->scene_output->scene, &open);
		pixman_region32_union(&open, &open, &output->sampled);
		if (pixman_region32_not_empty(&open)) {
			wlr_render_pass_add_rect(inner,
						 &(struct wlr_render_rect_options){
						     .box = {0, 0, buffer->width, buffer->height},
						     .color = {0, 0, 0, 1},
						     .clip = &open,
						 });
		}
		pixman_region32_fini(&open);
	}
	return &pass->base;
}

static const struct wlr_drm_format_set *texture_formats(struct wlr_renderer *base, uint32_t caps) {
	return wlr_renderer_get_texture_formats(fx_renderer_from(base)->inner, caps);
}

static const struct wlr_drm_format_set *render_formats(struct wlr_renderer *base) {
	struct wlr_renderer *inner = fx_renderer_from(base)->inner;
	return inner->WLR_PRIVATE.impl->get_render_formats(inner);
}

const struct wlr_drm_format *fx_light_format(struct wlr_renderer *base) {
	struct fx_renderer *renderer = fx_renderer_from(base);
	if (renderer == NULL || renderer->failed || fx_draw_hdr_failed) {
		return NULL;
	}
	return wlr_drm_format_set_get(render_formats(base), DRM_FORMAT_ABGR16161616F);
}

static int drm_fd(struct wlr_renderer *base) {
	return wlr_renderer_get_drm_fd(fx_renderer_from(base)->inner);
}

static struct wlr_texture *texture_from_buffer(struct wlr_renderer *base,
					       struct wlr_buffer *buffer) {
	return wlr_texture_from_buffer(fx_renderer_from(base)->inner, fx_cursor_drawn(buffer));
}

static struct wlr_render_timer *make_timer(struct wlr_renderer *base) {
	return wlr_render_timer_create(fx_renderer_from(base)->inner);
}

static void renderer_destroy(struct wlr_renderer *base) {
	struct fx_renderer *renderer = fx_renderer_from(base);
	wl_list_remove(&renderer->lost.link);
	fx_textures_lost();
	wlr_renderer_destroy(renderer->inner);
	free(renderer);
}

static const struct wlr_renderer_impl renderer_impl = {
    .get_texture_formats = texture_formats,
    .get_render_formats = render_formats,
    .destroy = renderer_destroy,
    .get_drm_fd = drm_fd,
    .texture_from_buffer = texture_from_buffer,
    .begin_buffer_pass = begin_pass,
    .render_timer_create = make_timer,
};

static void handle_lost(struct wl_listener *listener, void *data) {
	struct fx_renderer *renderer = wl_container_of(listener, renderer, lost);
	wl_signal_emit_mutable(&renderer->base.events.lost, data);
}

static void take_inner(struct fx_renderer *renderer, struct wlr_renderer *inner) {
	renderer->base.features = inner->features;
	renderer->base.color_encodings = inner->color_encodings;
	renderer->inner = inner;
	renderer->ready = renderer->failed = false;
	renderer->lost.notify = handle_lost;
	wl_signal_add(&inner->events.lost, &renderer->lost);
}

bool fx_renderer_replace(struct wlr_renderer *base, struct wlr_backend *backend) {
	struct fx_renderer *renderer = fx_renderer_from(base);
	struct wlr_renderer *inner = wlr_renderer_autocreate(backend);
	if (inner == NULL || !wlr_renderer_is_gles2(inner)) {
		wlr_renderer_destroy(inner);
		return false;
	}
	wl_list_remove(&renderer->lost.link);
	fx_textures_lost();
	wlr_renderer_destroy(renderer->inner);
	take_inner(renderer, inner);
	renderer->resets++;
	return true;
}

struct wlr_renderer *fx_renderer_create(struct wlr_backend *backend) {
	struct wlr_renderer *inner = wlr_renderer_autocreate(backend);
	if (inner == NULL) {
		return NULL;
	}
	if (!wlr_renderer_is_gles2(inner)) {
		shale_log_error("this renderer is not GLES2: windows have no round corners, "
				"borders, shadows and blur");
		fx_handover_holds = false;
		return inner;
	}
	struct fx_renderer *renderer = shale_xcalloc(1, sizeof(*renderer));
	wlr_renderer_init(&renderer->base, &renderer_impl, inner->render_buffer_caps);
	take_inner(renderer, inner);
	return &renderer->base;
}
