// SPDX-License-Identifier: BSD-2-Clause
/* A private window has the rule option private: it is on the monitor, and in no picture of it. With
 * private=hide the picture shows what is behind it, with private=black it is black. Each client
 * that takes a picture (wlr-screencopy, ext-image-copy-capture) reads the buffer of the commit
 * event of the output. The listener here comes before theirs and gives them a copy of that buffer
 * with other private pixels: from a second drawing of the scene without these windows, or black.
 * Only what changed is drawn and copied. If the second drawing fails they are all black, and if the
 * copy fails the clients get no buffer. A capture of the window alone has no source: see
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
/* Any other value is "black": a mistake must not show the window. */
static enum shale_privacy rule_privacy(struct shale_toplevel *toplevel) {
	char value[32];
	if (!shale_rule_match_option(toplevel->server, toplevel, "private", value, sizeof(value))) {
		return SHALE_PRIVATE_NO;
	}
	if (strcmp(value, "false") == 0) {
		return SHALE_PRIVATE_NO;
	}
	return strcmp(value, "hide") == 0 ? SHALE_PRIVATE_HIDE : SHALE_PRIVATE_BLACK;
}

/* A menu of X11 is a window of its own. It names its window, or only its process. */
static enum shale_privacy privacy_of(struct shale_toplevel *toplevel) {
	enum shale_privacy strictest = rule_privacy(toplevel);
	struct wlr_xwayland_surface *x = toplevel->xwayland_surface;
	if (x == NULL || !x->override_redirect) {
		return strictest;
	}
	struct shale_toplevel *other;
	wl_list_for_each(other, &toplevel->server->capture_toplevels, capture_link) {
		struct wlr_xwayland_surface *owner = other->xwayland_surface;
		if (owner != NULL && !owner->override_redirect &&
		    (x->parent == owner || x->pid == owner->pid || x->pid == 0)) {
			enum shale_privacy privacy = rule_privacy(other);
			if (privacy > strictest) {
				strictest = privacy;
			}
		}
	}
	return strictest;
}

/* A recorder gets only what changed, so all has to change. */
static void redraw_all(struct shale_server *server) {
	shale_zoom_renew(server); /* and no monitor shows what another one had before */
	struct shale_output *output;
	wl_list_for_each(output, &server->outputs, link) {
		shale_output_redraw(output);
		output->private_shown = true; /* a mirror can still have the picture from before */
	}
}

void shale_private_update(struct shale_server *server) {
	bool had_rule = server->private_rules;
	server->private_rules = shale_rule_has_option(server, "private");
	if (!server->private_rules && !had_rule) {
		return;
	}
	bool changed = false;
	struct shale_toplevel *toplevel;
	wl_list_for_each(toplevel, &server->capture_toplevels, capture_link) {
		enum shale_privacy privacy = privacy_of(toplevel);
		if (privacy == toplevel->privacy) {
			continue;
		}
		changed = true;
		toplevel->privacy = privacy;
		shale_overview_mark_private(server, toplevel);
		if (privacy != SHALE_PRIVATE_NO) {
			shale_toplevel_capture_destroy(toplevel);
		} else if (!shale_toplevel_capture_create(toplevel)) {
			shale_log_error("window capture: cannot recreate the window's scene");
		}
	}
	if (changed) {
		shale_input_method_update_popups(server);
		redraw_all(server);
	}
}

enum shale_privacy shale_private_surface(struct shale_server *server, struct wlr_surface *surface) {
	struct wlr_surface *owner = surface != NULL ? shale_popup_owner(surface) : NULL;
	struct shale_toplevel *toplevel;
	wl_list_for_each(toplevel, &server->capture_toplevels, capture_link) {
		if (owner != NULL && shale_toplevel_surface(toplevel) == owner) {
			return toplevel->privacy;
		}
	}
	return SHALE_PRIVATE_NO;
}

/* --- which pixels */
static const struct wlr_addon_interface mark_impl = {
    .name = "shale-private",
    .destroy = wlr_addon_finish,
};

static struct shale_private_mark *mark_of(struct wlr_scene_node *node) {
	struct wlr_addon *set = wlr_addon_find(&node->addons, &mark_impl, &mark_impl);
	struct shale_private_mark *mark;
	return set != NULL ? wl_container_of(set, mark, addon) : NULL;
}

void shale_private_mark(struct shale_private_mark *mark, struct wlr_scene_node *node,
			enum shale_privacy privacy) {
	struct shale_private_mark *set = mark_of(node);
	if (set == NULL && privacy != SHALE_PRIVATE_NO) {
		wlr_addon_init(&mark->addon, &node->addons, &mark_impl, &mark_impl);
	} else if (set != NULL && privacy == SHALE_PRIVATE_NO) {
		wlr_addon_finish(&set->addon);
	}
	mark->privacy = privacy;
}

struct private_pixels {
	pixman_region32_t region; /* where the frame shows something of them, in the layout */
	pixman_region32_t below; /* what a live blur can take in: also what lies hidden beside it */
	int blur;		 /* how far a blur carries a pixel */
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

static enum shale_privacy tree_privacy(struct wlr_scene_node *node, enum shale_privacy around) {
	const struct shale_toplevel *toplevel = node->data;
	const struct shale_private_mark *mark = mark_of(node);
	enum shale_privacy own = mark != NULL	    ? mark->privacy
				 : toplevel != NULL ? toplevel->privacy
						    : SHALE_PRIVATE_NO;
	return own > around ? own : around;
}

/* From the bottom to the top, as the renderer goes: a blur spreads what is below it. */
static void collect_pixels(struct wlr_scene_node *node, int x, int y, enum shale_privacy privacy,
			   struct private_pixels *pixels) {
	if (!node->enabled) {
		return;
	}
	const pixman_region32_t *visible = &node->WLR_PRIVATE.visible;
	x += node->x;
	y += node->y;
	if (node->type == WLR_SCENE_NODE_TREE) {
		privacy = tree_privacy(node, privacy);
		struct wlr_scene_node *child;
		wl_list_for_each(child, &wlr_scene_tree_from_node(node)->children, link) {
			collect_pixels(child, x, y, privacy, pixels);
		}
		return;
	}
	int width, height;
	fx_node_size(node, &width, &height);
	/* A black window keeps its border and shadow, and one that is left out has none. */
	if (privacy == SHALE_PRIVATE_HIDE ||
	    (privacy == SHALE_PRIVATE_BLACK && node->type == WLR_SCENE_NODE_BUFFER)) {
		pixman_region32_union(&pixels->region, &pixels->region, visible);
		pixman_region32_union_rect(&pixels->below, &pixels->below, x, y, (unsigned)width,
					   (unsigned)height);
	} else if (pixman_region32_not_empty(&pixels->below)) {
		pixman_region32_t part;
		pixman_region32_init(&part);
		if (!is_live_blur(node)) {
			fx_node_opaque(node, x, y, &part);
			pixman_region32_subtract(&pixels->below, &pixels->below, &part);
		} else {
			wlr_region_expand(&part, &pixels->below, pixels->blur);
			pixman_region32_intersect_rect(&part, &part, x, y, (unsigned)width,
						       (unsigned)height);
			pixman_region32_union(&pixels->below, &pixels->below, &part);
			pixman_region32_intersect(&part, &part, visible);
			pixman_region32_union(&pixels->region, &pixels->region, &part);
		}
		pixman_region32_fini(&part);
	}
}

/* For the second drawing. */
static void take_out(struct wlr_scene_node *node, enum shale_privacy privacy) {
	if (!node->enabled) {
		return;
	}
	if (node->type == WLR_SCENE_NODE_TREE) {
		privacy = tree_privacy(node, privacy);
		struct wlr_scene_node *child;
		wl_list_for_each(child, &wlr_scene_tree_from_node(node)->children, link) {
			take_out(child, privacy);
		}
	} else if (privacy == SHALE_PRIVATE_HIDE) {
		fx_leave_out(node);
	} else if (privacy == SHALE_PRIVATE_BLACK && node->type == WLR_SCENE_NODE_BUFFER) {
		fx_block_out(wlr_scene_buffer_from_node(node));
	}
}

/* Each client that takes a picture holds this lock until it has it, or until its recording ends. A
 * mirror holds one too, and gets the frame of the monitor. The last pass and cut corners hold one,
 * and read nothing. */
bool shale_output_is_captured(const struct shale_output *output) {
	int others = output->last_pass_holds ? 1 : 0;
	others += fx_scene_output_holds_lock(output->scene_output) ? 1 : 0;
	const struct shale_output *mirror;
	wl_list_for_each(mirror, &output->server->outputs, link) {
		others += mirror->mirror_source == output ? 1 : 0;
	}
	return output->wlr_output->attach_render_locks > others;
}

/* From the layout to the picture of the scene. */
static void to_buffer(struct shale_output *output, const struct wlr_buffer *buffer,
		      pixman_region32_t *region) {
	const struct wlr_scene_output *so = output->scene_output;
	struct wlr_output *wo = output->wlr_output;
	pixman_region32_translate(region, -so->x, -so->y);
	wlr_region_scale(region, region, wo->scale);
	if (floorf(wo->scale) != wo->scale) { /* the scene draws a node one pixel further */
		wlr_region_expand(region, region, 1);
	}
	int width, height;
	wlr_output_transformed_resolution(wo, &width, &height);
	wlr_region_transform(region, region, wlr_output_transform_invert(wo->transform), width,
			     height);
	pixman_region32_intersect_rect(region, region, 0, 0, (unsigned)buffer->width,
				       (unsigned)buffer->height);
}

void shale_private_find_pixels(struct shale_output *output, const struct wlr_buffer *picture,
			       pixman_region32_t *region) {
	pixman_region32_clear(region);
	if (!output->server->private_rules) {
		return;
	}
	struct private_pixels pixels = {.blur = blur_reach(output)};
	pixman_region32_init(&pixels.region);
	pixman_region32_init(&pixels.below);
	collect_pixels(&output->server->scene->tree.node, 0, 0, SHALE_PRIVATE_NO, &pixels);
	pixman_region32_copy(region, &pixels.region);
	to_buffer(output, picture, region);
	pixman_region32_fini(&pixels.region);
	pixman_region32_fini(&pixels.below);
}

/* In a frame of the zoom, which shows pictures of several monitors. */
static void find_zoomed(struct shale_output *output, pixman_region32_t *region) {
	pixman_region32_t part;
	pixman_region32_init(&part);
	pixman_region32_clear(region);
	struct shale_output *source;
	wl_list_for_each(source, &output->server->outputs, link) {
		if (source->zoom_picture != NULL) {
			pixman_region32_copy(&part, &source->zoom_private);
			shale_zoom_region(output, source, &part);
			pixman_region32_union(region, region, &part);
		}
	}
	pixman_region32_fini(&part);
}

/* --- the picture for the clients */
static void release_picture(struct shale_output *output) {
	if (output->private_picture != NULL) {
		wlr_buffer_unlock(output->private_picture);
		output->private_picture = NULL;
	}
}

static void forget_behind(struct shale_output *output) {
	if (output->behind_swapchain != NULL) {
		wlr_swapchain_destroy(output->behind_swapchain);
		output->behind_swapchain = NULL;
		if (output->scene_output != NULL) {
			fx_picture_forget(output->scene_output);
		}
	}
}

/* The zoom mixes a pixel with those beside it. */
static void expand_behind(const struct shale_output *output, const struct private_pixels *pixels,
			  pixman_region32_t *region) {
	wlr_region_expand(region, &pixels->region,
			  (int)ceil(5 / fmin(1, output->wlr_output->scale)));
}

/* Draws the region without the private windows into the state. False: it cannot. */
static bool draw_behind(struct shale_output *output, const struct private_pixels *pixels,
			struct wlr_output_state *state) {
	struct wlr_output *wo = output->wlr_output;
	if (output->scene_output == NULL || output->mirror_source != NULL) {
		return false;
	}
	pixman_region32_t region, changed;
	pixman_region32_init(&region);
	pixman_region32_init(&changed);
	expand_behind(output, pixels, &region);
	take_out(&output->server->scene->tree.node, SHALE_PRIVATE_NO);
	bool ok =
	    shale_output_match_swapchain(wo, &output->behind_swapchain, wo->width, wo->height,
					 NULL) &&
	    fx_scene_output_build_picture(
		output->scene_output,
		&(struct fx_picture){
		    .swapchain = output->behind_swapchain,
		    .region = &region,
		    .damage = output->zoom_frame ? &output->zoom_damage : &output->private_damage,
		    .changed = &changed,
		},
		state);
	fx_hide_again();
	if (output->zoom_frame) {
		shale_zoom_region(output, output, &changed);
	}
	pixman_region32_union(&output->private_damage, &output->private_damage, &changed);
	pixman_region32_fini(&region);
	pixman_region32_fini(&changed);
	if (!ok && !output->private_black) {
		shale_log_error("monitor %s: private windows are shown black in captures",
				wo->name);
	}
	return ok;
}

/* The next picture differs from the last one where the frame or what is behind a window changed,
 * and where a pixel became private or stopped to be. */
static void add_changes(struct shale_output *output, const pixman_region32_t *region, bool behind) {
	pixman_region32_t change;
	pixman_region32_init(&change);
	pixman_region32_subtract(&change, region, &output->private_region);
	pixman_region32_union(&output->private_damage, &output->private_damage, &change);
	pixman_region32_subtract(&change, &output->private_region, region);
	pixman_region32_union(&output->private_damage, &output->private_damage, &change);
	pixman_region32_fini(&change);
	if (behind == output->private_black) {
		pixman_region32_union(&output->private_damage, &output->private_damage, region);
	}
	pixman_region32_copy(&output->private_region, region);
	output->private_black = !behind;
	wlr_damage_ring_add(&output->private_ring, &output->private_damage);
}

/* behind: a picture of what shows in the region, or NULL for black. */
static bool paint_picture(struct shale_output *output, struct wlr_buffer *frame,
			  struct wlr_buffer *behind, const pixman_region32_t *region) {
	struct wlr_output *wo = output->wlr_output;
	release_picture(output);
	struct wlr_buffer *picture = shale_output_match_swapchain(wo, &output->private_swapchain,
								  frame->width, frame->height, NULL)
					 ? wlr_swapchain_acquire(output->private_swapchain)
					 : NULL;
	if (picture == NULL) {
		return false;
	}
	output->private_picture = picture;
	struct wlr_texture *texture = wlr_texture_from_buffer(wo->renderer, frame);
	struct wlr_texture *other =
	    behind != NULL ? wlr_texture_from_buffer(wo->renderer, behind) : NULL;
	struct wlr_render_pass *pass =
	    texture != NULL ? wlr_renderer_begin_buffer_pass(wo->renderer, picture, NULL) : NULL;
	bool ok = false;
	if (pass != NULL) {
		pixman_region32_t old, hidden;
		pixman_region32_init(&old);
		pixman_region32_init(&hidden);
		wlr_damage_ring_rotate_buffer(&output->private_ring, picture, &old);
		pixman_region32_intersect(&hidden, &old, region);
		pixman_region32_subtract(&old, &old, region);
		wlr_render_pass_add_texture(pass, &(struct wlr_render_texture_options){
						      .texture = texture,
						      .clip = &old,
						      .blend_mode = WLR_RENDER_BLEND_MODE_NONE,
						  });
		wlr_render_pass_add_rect(pass, &(struct wlr_render_rect_options){
						   .box = {0, 0, picture->width, picture->height},
						   .color = {0, 0, 0, 1},
						   .clip = &hidden,
					       });
		/* shortcut: a window on the desktop of another monitor is black, also with
		 * private=hide. Upgrade when somebody records in the zoom: each monitor then needs
		 * its second drawing. */
		struct shale_zoom_tile tile = {0};
		if (other != NULL &&
		    (!output->zoom_frame || shale_zoom_find_tile(output, output, &tile))) {
			struct wlr_render_texture_options options = {
			    .texture = other,
			    .clip = &hidden,
			    .blend_mode = WLR_RENDER_BLEND_MODE_NONE,
			};
			if (output->zoom_frame) {
				options.src_box = tile.src;
				options.dst_box = tile.dst;
				options.filter_mode = WLR_SCALE_FILTER_BILINEAR;
			}
			wlr_render_pass_add_texture(pass, &options);
		}
		pixman_region32_fini(&old);
		pixman_region32_fini(&hidden);
		ok = wlr_render_pass_submit(pass);
	}
	if (texture != NULL) {
		wlr_texture_destroy(texture);
	}
	if (other != NULL) {
		wlr_texture_destroy(other);
	}
	return ok;
}

static void give_picture(struct shale_output *output, struct wlr_output_event_commit *event,
			 const struct private_pixels *pixels, const pixman_region32_t *region) {
	struct wlr_buffer *frame = event->state->buffer;
	output->private_state = *event->state;
	if (event->state->committed & WLR_OUTPUT_STATE_DAMAGE) {
		pixman_region32_copy(&output->private_damage, &event->state->damage);
	} else {
		pixman_region32_clear(&output->private_damage);
		pixman_region32_union_rect(&output->private_damage, &output->private_damage, 0, 0,
					   (unsigned)frame->width, (unsigned)frame->height);
	}
	struct wlr_output_state state;
	wlr_output_state_init(&state);
	bool behind = draw_behind(output, pixels, &state);
	add_changes(output, region, behind);
	output->private_state.damage = output->private_damage;
	if (paint_picture(output, frame, behind ? state.buffer : NULL, region)) {
		output->private_state.buffer = output->private_picture;
	} else {
		shale_log_error("monitor %s: cannot render a capture without its "
				"private windows",
				output->wlr_output->name);
		output->private_state.committed &= ~(uint32_t)WLR_OUTPUT_STATE_BUFFER;
		output->private_state.buffer = NULL;
		wlr_damage_ring_add_whole(&output->private_ring);
	}
	wlr_output_state_finish(&state);
	event->state = &output->private_state;
}

static void handle_commit(struct wl_listener *listener, void *data) {
	struct shale_output *output = wl_container_of(listener, output, private_commit);
	struct wlr_output_event_commit *event = data;
	struct wlr_buffer *frame = event->state->buffer;
	if (!(event->state->committed & WLR_OUTPUT_STATE_BUFFER) || frame == NULL) {
		return;
	}
	struct private_pixels pixels = {.blur = blur_reach(output)};
	pixman_region32_init(&pixels.region);
	pixman_region32_init(&pixels.below);
	pixman_region32_t region;
	pixman_region32_init(&region);
	if (!output->server->private_rules) {
		/* nothing is private */
	} else if (output->mirror_source != NULL) {
		/* shortcut: the whole mirror is black, upgrade when somebody records mirrors. */
		if (output->mirror_source->private_shown) {
			pixman_region32_union_rect(&region, &region, 0, 0, (unsigned)frame->width,
						   (unsigned)frame->height);
		}
	} else if (output->scene_output != NULL) {
		collect_pixels(&output->server->scene->tree.node, 0, 0, SHALE_PRIVATE_NO, &pixels);
		if (output->zoom_frame) {
			find_zoomed(output, &region);
		} else {
			pixman_region32_copy(&region, &pixels.region);
			to_buffer(output, frame, &region);
		}
	}
	output->private_shown = pixman_region32_not_empty(&region);
	if (output->private_shown && shale_output_is_captured(output)) {
		give_picture(output, event, &pixels, &region);
	} else {
		wlr_damage_ring_add_whole(&output->private_ring);
		forget_behind(output);
	}
	pixman_region32_fini(&region);
	pixman_region32_fini(&pixels.region);
	pixman_region32_fini(&pixels.below);
}

static bool is_recorded(const struct shale_output *output) {
	return output->private_shown && output->scene_output != NULL &&
	       shale_output_is_captured(output);
}

void shale_private_surface_committed(struct shale_server *server) {
	const struct shale_output *output;
	wl_list_for_each(output, &server->outputs, link) {
		if (is_recorded(output)) {
			shale_events_changed(server, 0);
			return;
		}
	}
}

/* The scene makes no frame for what a private window hides, and a recording can show it. */
void shale_private_end_turn(struct shale_server *server) {
	struct shale_output *output;
	wl_list_for_each(output, &server->outputs, link) {
		if (!is_recorded(output)) {
			continue;
		}
		struct private_pixels pixels = {.blur = blur_reach(output)};
		pixman_region32_init(&pixels.region);
		pixman_region32_init(&pixels.below);
		collect_pixels(&server->scene->tree.node, 0, 0, SHALE_PRIVATE_NO, &pixels);
		expand_behind(output, &pixels, &pixels.region);
		take_out(&server->scene->tree.node, SHALE_PRIVATE_NO);
		/* The clients learn from this damage what is new, and the monitor draws nothing. */
		pixman_region32_t *damage =
		    &output->scene_output->WLR_PRIVATE.pending_commit_damage;
		bool old = fx_picture_is_old(output->scene_output, &pixels.region, damage);
		fx_hide_again();
		if (old) {
			wlr_output_schedule_frame(output->wlr_output);
		}
		pixman_region32_fini(&pixels.region);
		pixman_region32_fini(&pixels.below);
	}
}

void shale_private_output_init(struct shale_output *output) {
	wlr_damage_ring_init(&output->private_ring);
	pixman_region32_init(&output->private_region);
	pixman_region32_init(&output->private_damage);
	output->private_commit.notify = handle_commit;
	wl_signal_add(&output->wlr_output->events.commit, &output->private_commit);
}

void shale_private_output_finish(struct shale_output *output) {
	wl_list_remove(&output->private_commit.link);
	release_picture(output);
	forget_behind(output);
	wlr_swapchain_destroy(output->private_swapchain);
	wlr_damage_ring_finish(&output->private_ring);
	pixman_region32_fini(&output->private_region);
	pixman_region32_fini(&output->private_damage);
}
