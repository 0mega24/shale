// SPDX-License-Identifier: BSD-2-Clause
/* A private window has the rule option capture=off: it is on the monitor, and black in every
 * picture of the monitor. Each client that takes a picture (wlr-screencopy, ext-image-copy-capture)
 * reads the buffer of the commit event of the output. The listener here comes before theirs and
 * gives them a copy of that buffer with the private pixels painted over. Only what changed is
 * copied. If that fails they get no buffer. A capture of the window alone has no source: see
 * shale_toplevel_capture_create. */
#include <math.h>
#include <wlr/render/pass.h>
#include <wlr/render/swapchain.h>
#include <wlr/render/wlr_renderer.h>
#include <wlr/render/wlr_texture.h>
#include <wlr/util/region.h>
#include <wlr/util/transform.h>
#include <wlr/xwayland.h>

#include "shale.h"
#include "render/fx/scene.h"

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
	struct shale_output *output;
	wl_list_for_each(output, &server->outputs, link) {
		shale_output_redraw(output);
		output->private_shown = true; /* a mirror can still have the picture from before */
	}
}

void shale_private_update(struct shale_server *server) {
	bool had_rule = server->private_rules;
	server->private_rules = shale_rule_has_option(server, "capture");
	if (!server->private_rules && !had_rule) {
		return;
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
	pixman_region32_t region; /* what the output shows of them, in the layout */
	pixman_region32_t below; /* what a live blur can take in: also what lies hidden beside it */
	int blur;		 /* how far a blur carries a pixel; 0: look at no blur */
	const struct wlr_scene_node *end;
};

/* How far a blur on this output carries a pixel, in the layout. */
static int blur_reach(const struct shale_output *output) {
	/* A border can cut the content one pixel larger than its box. */
	int reach = fx_blur_reach(shale_fx_blur_kernel(output->server)) + 1;
	return (int)ceil(reach / fmin(1, output->wlr_output->scale));
}

static bool is_live_blur(struct wlr_scene_node *node) {
	const struct fx_rect *fx =
	    node->type == WLR_SCENE_NODE_RECT ? fx_rect_get(wlr_scene_rect_from_node(node)) : NULL;
	return fx != NULL && fx->kind == FX_BLUR && !fx->background_only;
}

/* From the bottom to the top, as the renderer goes: a blur spreads what is below it. True: this was
 * the end. */
static bool collect_pixels(struct wlr_scene_node *node, int x, int y, bool is_private,
			   struct private_pixels *pixels) {
	if (node == pixels->end) {
		return true;
	}
	if (!node->enabled) {
		return false;
	}
	const pixman_region32_t *visible = &node->WLR_PRIVATE.visible;
	x += node->x;
	y += node->y;
	if (node->type == WLR_SCENE_NODE_TREE) {
		struct shale_toplevel *toplevel = node->data;
		is_private = is_private || (toplevel != NULL && toplevel->is_private) ||
			     wlr_addon_find(&node->addons, &mark_impl, &mark_impl) != NULL;
		struct wlr_scene_node *child;
		wl_list_for_each(child, &wlr_scene_tree_from_node(node)->children, link) {
			if (collect_pixels(child, x, y, is_private, pixels)) {
				return true;
			}
		}
		return false;
	}
	int width, height;
	fx_node_size(node, &width, &height);
	if (node->type == WLR_SCENE_NODE_BUFFER && is_private) {
		pixman_region32_union(&pixels->region, &pixels->region, visible);
		pixman_region32_union_rect(&pixels->below, &pixels->below, x, y, (unsigned)width,
					   (unsigned)height);
	} else if (pixman_region32_not_empty(&pixels->below)) {
		pixman_region32_t part;
		pixman_region32_init(&part);
		if (!is_live_blur(node)) {
			fx_node_opaque(node, x, y, &part);
			pixman_region32_subtract(&pixels->below, &pixels->below, &part);
		} else if (pixels->blur > 0) {
			wlr_region_expand(&part, &pixels->below, pixels->blur);
			pixman_region32_intersect_rect(&part, &part, x, y, (unsigned)width,
						       (unsigned)height);
			pixman_region32_union(&pixels->below, &pixels->below, &part);
			pixman_region32_intersect(&part, &part, visible);
			pixman_region32_union(&pixels->region, &pixels->region, &part);
		}
		pixman_region32_fini(&part);
	}
	return false;
}

static void init_pixels(struct private_pixels *pixels) {
	pixman_region32_init(&pixels->region);
	pixman_region32_init(&pixels->below);
}

static void finish_pixels(struct private_pixels *pixels) {
	pixman_region32_fini(&pixels->region);
	pixman_region32_fini(&pixels->below);
}

/* Each client that takes a picture holds this lock until it has it, or until its recording ends. A
 * mirror holds one too, and gets the frame of the monitor. The zoom and cut corners hold one, and
 * read nothing. */
static bool takes_picture(const struct shale_output *output) {
	int others = output->zoom > 1 ? 1 : 0;
	others += fx_scene_output_holds_lock(output->scene_output) ? 1 : 0;
	const struct shale_output *mirror;
	wl_list_for_each(mirror, &output->server->outputs, link) {
		others += mirror->mirror_source == output ? 1 : 0;
	}
	return output->wlr_output->attach_render_locks > others;
}

/* wlroots does not tell when the last client lets go. */
#define CHECK_PICTURES_MS 100

static int check_pictures(void *data) {
	struct shale_server *server = data;
	struct shale_output *output;
	wl_list_for_each(output, &server->outputs, link) {
		if (takes_picture(output)) {
			wl_event_source_timer_update(server->private_timer, CHECK_PICTURES_MS);
			return 0;
		}
	}
	shale_output_schedule_all_frames(server); /* the next frame has each blur as it was */
	return 0;
}

bool shale_private_in_reach(struct shale_server *server, struct wlr_scene_blur *blur) {
	if (!server->private_rules) {
		return false;
	}
	bool reaches = false;
	int x, y;
	wlr_scene_node_coords(&blur->node, &x, &y);
	struct shale_output *output;
	wl_list_for_each(output, &server->outputs, link) {
		if (output->monitor == 0 || !takes_picture(output)) {
			continue;
		}
		/* Without the blurs below it: each that a private pixel reaches changes too. */
		struct private_pixels pixels = {.end = &blur->node};
		init_pixels(&pixels);
		collect_pixels(&server->scene->tree.node, 0, 0, false, &pixels);
		wlr_region_expand(&pixels.below, &pixels.below, blur_reach(output));
		/* All of the blur: another one can look at what a window hides of it. */
		pixman_region32_intersect_rect(&pixels.below, &pixels.below, x, y,
					       (unsigned)blur->width, (unsigned)blur->height);
		const struct wlr_box box = shale_monitor_box(server, output->monitor);
		pixman_region32_intersect_rect(&pixels.below, &pixels.below, box.x, box.y,
					       (unsigned)box.width, (unsigned)box.height);
		reaches = reaches || pixman_region32_not_empty(&pixels.below);
		finish_pixels(&pixels);
	}
	if (reaches) {
		if (server->private_timer == NULL) {
			server->private_timer = wl_event_loop_add_timer(
			    wl_display_get_event_loop(server->wl_display), check_pictures, server);
		}
		wl_event_source_timer_update(server->private_timer, CHECK_PICTURES_MS);
	}
	return reaches;
}

void shale_private_finish(struct shale_server *server) {
	if (server->private_timer != NULL) {
		wl_event_source_remove(server->private_timer);
		server->private_timer = NULL;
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
	struct private_pixels pixels = {.blur = blur_reach(output)};
	init_pixels(&pixels);
	collect_pixels(&server->scene->tree.node, 0, 0, false, &pixels);
	pixman_region32_translate(&pixels.region, -so->x, -so->y);
	wlr_region_scale(&pixels.region, &pixels.region, wo->scale);
	int width, height;
	wlr_output_transformed_resolution(wo, &width, &height);
	wlr_region_transform(&pixels.region, &pixels.region,
			     wlr_output_transform_invert(wo->transform), width, height);
	shale_zoom_region(output, &pixels.region);
	pixman_region32_intersect_rect(region, &pixels.region, 0, 0, (unsigned)buffer->width,
				       (unsigned)buffer->height);
	finish_pixels(&pixels);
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
	struct wlr_buffer *picture = shale_output_match_swapchain(wo, &output->private_swapchain,
								  frame->width, frame->height)
					 ? wlr_swapchain_acquire(output->private_swapchain)
					 : NULL;
	if (picture == NULL) {
		return false;
	}
	output->private_picture = picture;
	struct wlr_texture *texture = wlr_texture_from_buffer(wo->renderer, frame);
	struct wlr_render_pass *pass =
	    texture != NULL ? wlr_renderer_begin_buffer_pass(wo->renderer, picture, NULL) : NULL;
	bool ok = false;
	if (pass != NULL) {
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
	if (output->private_shown && takes_picture(output)) {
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
