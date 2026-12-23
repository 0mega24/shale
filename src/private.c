// SPDX-License-Identifier: BSD-2-Clause
/* A private window has the rule option capture=off: it is on the screen, and black in every picture
 * of the screen. Each client that takes a picture (wlr-screencopy, ext-image-copy-capture,
 * wlr-export-dmabuf) reads the buffer of the commit event of the output. The listener here comes
 * before theirs and gives them a copy of that buffer with the private pixels painted over. Only
 * what changed is copied. If that fails they get no buffer. A capture of the window alone has no
 * source: see shale_toplevel_capture_create. */
#include <scenefx/types/fx/blur_data.h>
#include <wlr/render/pass.h>
#include <wlr/render/swapchain.h>
#include <wlr/render/wlr_renderer.h>
#include <wlr/render/wlr_texture.h>
#include <wlr/util/region.h>
#include <wlr/util/transform.h>

#include "shale.h"

/* --- which windows */
/* A value that is no boolean hides the window too: a mistake must not show it. */
static bool rule_hides(struct shale_toplevel *toplevel) {
	char value[32];
	bool visible = false;
	return shale_rule_match_option(toplevel->server, toplevel, "capture", value,
				       sizeof(value)) &&
	       !(shale_config_parse_bool(value, &visible) && visible);
}

/* A menu of X11 is a window of its own. It names its window, or only its process. */
static bool menu_of_private(struct shale_toplevel *menu) {
	struct wlr_xwayland_surface *x = menu->xwayland_surface;
	if (x == NULL || !x->override_redirect) {
		return false;
	}
	struct shale_toplevel *other;
	wl_list_for_each(other, &menu->server->capture_toplevels, capture_link) {
		struct wlr_xwayland_surface *owner = other->xwayland_surface;
		if (owner != NULL && !owner->override_redirect &&
		    (x->parent == owner || x->pid == owner->pid || x->pid == 0) &&
		    rule_hides(other)) {
			return true;
		}
	}
	return false;
}

/* A recorder gets only what changed, so all has to change. */
static void redraw_all(struct shale_server *server) {
	struct wlr_box box;
	wlr_output_layout_get_box(server->output_layout, NULL, &box);
	struct wlr_scene_rect *rect = wlr_scene_rect_create(&server->scene->tree, box.width,
							    box.height, (float[4]){0, 0, 0, 0});
	if (rect != NULL) {
		wlr_scene_node_set_position(&rect->node, box.x, box.y);
		wlr_scene_node_destroy(&rect->node);
	}
	struct shale_output *output;
	wl_list_for_each(output, &server->outputs, link) {
		output->private_shown = true; /* a mirror can still have the picture from before */
	}
}

/* Before the first rule a client of wlr-export-dmabuf got the memory of the screen itself. The next
 * frames are drawn into new memory. */
static void forget_frames(struct shale_server *server) {
	struct shale_output *output;
	wl_list_for_each(output, &server->outputs, link) {
		wlr_swapchain_destroy(output->wlr_output->swapchain);
		output->wlr_output->swapchain = NULL;
	}
}

void shale_private_update(struct shale_server *server) {
	bool had_rule = server->private_rules;
	server->private_rules = shale_rule_has_option(server, "capture");
	if (!server->private_rules && !had_rule) {
		return;
	}
	if (!had_rule) {
		forget_frames(server);
	}
	bool changed = false;
	struct shale_toplevel *toplevel;
	wl_list_for_each(toplevel, &server->capture_toplevels, capture_link) {
		bool is_private = rule_hides(toplevel) || menu_of_private(toplevel);
		if (is_private == toplevel->is_private) {
			continue;
		}
		changed = true;
		toplevel->is_private = is_private;
		shale_overview_mark_private(server, toplevel);
		if (is_private) {
			shale_toplevel_capture_destroy(toplevel);
		} else if (!shale_toplevel_capture_create(toplevel)) {
			shale_log_error("failed to restore window capture scene");
		}
	}
	if (changed) {
		shale_input_method_update_popups(server);
		redraw_all(server);
	}
}

bool shale_private_surface(struct shale_server *server, struct wlr_surface *surface) {
	struct wlr_surface *owner = surface != NULL ? shale_popup_owner(surface) : NULL;
	struct shale_toplevel *toplevel;
	wl_list_for_each(toplevel, &server->capture_toplevels, capture_link) {
		if (toplevel->is_private && owner != NULL &&
		    shale_toplevel_surface(toplevel) == owner) {
			return true;
		}
	}
	return false;
}

/* --- which pixels */
static const struct wlr_addon_interface mark_impl = {
    .name = "shale-private",
    .destroy = wlr_addon_finish,
};

void shale_private_mark(struct wlr_addon *mark, struct wlr_scene_node *node, bool is_private) {
	struct wlr_addon *set = wlr_addon_find(&node->addons, &mark_impl, &mark_impl);
	if (set != NULL && !is_private) {
		wlr_addon_finish(set);
	} else if (set == NULL && is_private) {
		wlr_addon_init(mark, &node->addons, &mark_impl, &mark_impl);
	}
}

struct private_pixels {
	pixman_region32_t region; /* in the layout */
	int blur;		  /* how far a blur carries a pixel */
};

/* From the bottom to the top, as the renderer goes: a blur spreads what is below it. */
static void collect_pixels(struct wlr_scene_node *node, bool is_private,
			   struct private_pixels *pixels) {
	if (!node->enabled) {
		return;
	}
	const pixman_region32_t *visible = &node->WLR_PRIVATE.visible;
	if (node->type == WLR_SCENE_NODE_TREE) {
		struct shale_toplevel *toplevel = node->data;
		is_private = is_private || (toplevel != NULL && toplevel->is_private) ||
			     wlr_addon_find(&node->addons, &mark_impl, &mark_impl) != NULL;
		struct wlr_scene_node *child;
		wl_list_for_each(child, &wlr_scene_tree_from_node(node)->children, link) {
			collect_pixels(child, is_private, pixels);
		}
	} else if (node->type == WLR_SCENE_NODE_BUFFER && is_private) {
		pixman_region32_union(&pixels->region, &pixels->region, visible);
	} else if (node->type == WLR_SCENE_NODE_BLUR &&
		   !wlr_scene_blur_from_node(node)->should_only_blur_bottom_layer &&
		   pixman_region32_not_empty(&pixels->region)) {
		pixman_region32_t spread;
		pixman_region32_init(&spread);
		wlr_region_expand(&spread, &pixels->region, pixels->blur);
		pixman_region32_intersect(&spread, &spread, visible);
		pixman_region32_union(&pixels->region, &pixels->region, &spread);
		pixman_region32_fini(&spread);
	}
}

/* The private pixels of the frame that the output just showed, in its buffer. */
static void find_pixels(struct shale_output *output, struct wlr_buffer *buffer,
			pixman_region32_t *region) {
	struct shale_server *server = output->server;
	struct wlr_output *wo = output->wlr_output;
	pixman_region32_init(region);
	if (output->mirror_source != NULL) {
		/* shortcut: the whole mirror is black, upgrade when somebody records mirrors. */
		if (output->mirror_source->private_shown) {
			pixman_region32_union_rect(region, region, 0, 0, (unsigned)buffer->width,
						   (unsigned)buffer->height);
		}
		return;
	}
	struct wlr_scene_output *so = output->scene_output;
	if (so == NULL) {
		return;
	}
	struct private_pixels pixels = {
	    .blur = blur_data_calc_size(&server->scene->WLR_PRIVATE.blur_data)};
	pixman_region32_init(&pixels.region);
	collect_pixels(&server->scene->tree.node, false, &pixels);
	pixman_region32_translate(&pixels.region, -so->x, -so->y);
	wlr_region_scale(&pixels.region, &pixels.region, wo->scale);
	int width, height;
	wlr_output_transformed_resolution(wo, &width, &height);
	wlr_region_transform(&pixels.region, &pixels.region,
			     wlr_output_transform_invert(wo->transform), width, height);
	pixman_region32_intersect_rect(region, &pixels.region, 0, 0, (unsigned)buffer->width,
				       (unsigned)buffer->height);
	pixman_region32_fini(&pixels.region);
}

/* --- the picture for the clients */
static void release_picture(struct shale_output *output) {
	if (output->private_picture != NULL) {
		wlr_buffer_unlock(output->private_picture);
		output->private_picture = NULL;
	}
}

/* The next picture differs from the last one where the frame changed, and where a pixel became
 * private or stopped to be. */
static void add_changes(struct shale_output *output, const struct wlr_output_state *state,
			const pixman_region32_t *region) {
	struct wlr_damage_ring *ring = &output->private_ring;
	if (state->committed & WLR_OUTPUT_STATE_DAMAGE) {
		wlr_damage_ring_add(ring, &state->damage);
	} else {
		wlr_damage_ring_add_whole(ring);
	}
	pixman_region32_t change;
	pixman_region32_init(&change);
	pixman_region32_subtract(&change, region, &output->private_region);
	wlr_damage_ring_add(ring, &change);
	pixman_region32_subtract(&change, &output->private_region, region);
	wlr_damage_ring_add(ring, &change);
	pixman_region32_fini(&change);
	pixman_region32_copy(&output->private_region, region);
}

static bool paint_picture(struct shale_output *output, struct wlr_buffer *frame,
			  const pixman_region32_t *region) {
	struct wlr_output *wo = output->wlr_output;
	release_picture(output);
	struct wlr_swapchain *chain = output->private_swapchain;
	if (chain == NULL || chain->width != frame->width || chain->height != frame->height) {
		wlr_swapchain_destroy(chain);
		chain = NULL;
		if (wo->swapchain != NULL) {
			chain = wlr_swapchain_create(wo->allocator, frame->width, frame->height,
						     &wo->swapchain->format);
		}
		output->private_swapchain = chain;
	}
	struct wlr_buffer *picture = chain != NULL ? wlr_swapchain_acquire(chain) : NULL;
	if (picture == NULL) {
		return false;
	}
	output->private_picture = picture;
	struct wlr_texture *texture = wlr_texture_from_buffer(wo->renderer, frame);
	struct wlr_render_pass *pass =
	    texture != NULL ? wlr_renderer_begin_buffer_pass(wo->renderer, picture, NULL) : NULL;
	bool ok = false;
	if (pass != NULL) {
		/* No private pixel gets into the picture, not even for a moment: a client of
		 * wlr-export-dmabuf can still read this memory from an earlier picture. */
		pixman_region32_t old, black;
		pixman_region32_init(&old);
		pixman_region32_init(&black);
		wlr_damage_ring_rotate_buffer(&output->private_ring, picture, &old);
		pixman_region32_intersect(&black, &old, region);
		pixman_region32_subtract(&old, &old, region);
		wlr_render_pass_add_texture(pass, &(struct wlr_render_texture_options){
						      .texture = texture,
						      .clip = &old,
						      .blend_mode = WLR_RENDER_BLEND_MODE_NONE,
						  });
		wlr_render_pass_add_rect(pass, &(struct wlr_render_rect_options){
						   .box = {0, 0, picture->width, picture->height},
						   .color = {0, 0, 0, 1},
						   .clip = &black,
					       });
		pixman_region32_fini(&old);
		pixman_region32_fini(&black);
		ok = wlr_render_pass_submit(pass);
	}
	if (texture != NULL) {
		wlr_texture_destroy(texture);
	}
	return ok;
}

static void handle_commit(struct wl_listener *listener, void *data) {
	struct shale_output *output = wl_container_of(listener, output, private_commit);
	struct wlr_output_event_commit *event = data;
	struct wlr_buffer *frame = event->state->buffer;
	if (!(event->state->committed & WLR_OUTPUT_STATE_BUFFER) || frame == NULL) {
		return;
	}
	output->private_shown = false;
	if (!output->server->private_rules) {
		wlr_damage_ring_add_whole(&output->private_ring);
		return;
	}
	pixman_region32_t region;
	find_pixels(output, frame, &region);
	output->private_shown = pixman_region32_not_empty(&region);
	/* Each client that takes a picture holds this lock, and so does a mirror of this screen. A
	 * client gets a copy also when nothing in it is private: a client of wlr-export-dmabuf
	 * keeps the memory, and a private window can come into a later frame. */
	if (output->wlr_output->attach_render_locks > 0) {
		output->private_state = *event->state;
		add_changes(output, event->state, &region);
		if (paint_picture(output, frame, &region)) {
			output->private_state.buffer = output->private_picture;
		} else {
			shale_log_error("output %s: no picture without its private windows",
					output->wlr_output->name);
			output->private_state.committed &= ~(uint32_t)WLR_OUTPUT_STATE_BUFFER;
			output->private_state.buffer = NULL;
			wlr_damage_ring_add_whole(&output->private_ring);
		}
		event->state = &output->private_state;
	} else {
		wlr_damage_ring_add_whole(&output->private_ring);
	}
	pixman_region32_fini(&region);
}

void shale_private_output_init(struct shale_output *output) {
	wlr_damage_ring_init(&output->private_ring);
	pixman_region32_init(&output->private_region);
	output->private_commit.notify = handle_commit;
	wl_signal_add(&output->wlr_output->events.commit, &output->private_commit);
}

void shale_private_output_finish(struct shale_output *output) {
	wl_list_remove(&output->private_commit.link);
	release_picture(output);
	wlr_swapchain_destroy(output->private_swapchain);
	wlr_damage_ring_finish(&output->private_ring);
	pixman_region32_fini(&output->private_region);
}
