// SPDX-License-Identifier: BSD-2-Clause
#include <math.h>
#include <scenefx/types/wlr_scene.h>
#include <string.h>
#include <wlr/types/wlr_layer_shell_v1.h>
#include <wlr/types/wlr_output.h>

#include "shale.h"

/* Check geometry rather than the occlusion-derived visible region: changing
 * client alpha can expose pixels which were previously hidden. Include the
 * kernel's sampling margin, so nearby windows and shadows cannot leak into a
 * live blur while being absent from the background cache. */
static bool backdrop_intersects(struct wlr_scene_node *node, int x, int y,
				const struct wlr_box *sample) {
	if (!node->enabled) {
		return false;
	}
	x += node->x;
	y += node->y;
	struct wlr_box box = {.x = x, .y = y};
	switch (node->type) {
	case WLR_SCENE_NODE_TREE: {
		struct wlr_scene_tree *tree = wlr_scene_tree_from_node(node);
		struct wlr_scene_node *child;
		wl_list_for_each(child, &tree->children, link) {
			if (backdrop_intersects(child, x, y, sample)) {
				return true;
			}
		}
		return false;
	}
	case WLR_SCENE_NODE_RECT: {
		struct wlr_scene_rect *rect = wlr_scene_rect_from_node(node);
		if (rect->color[3] == 0) {
			return false;
		}
		box.width = rect->width;
		box.height = rect->height;
		break;
	}
	case WLR_SCENE_NODE_BUFFER: {
		struct wlr_scene_buffer *buffer = wlr_scene_buffer_from_node(node);
		if (!buffer->buffer || buffer->opacity == 0) {
			return false;
		}
		box.width = buffer->dst_width;
		box.height = buffer->dst_height;
		if (box.width == 0 || box.height == 0) {
			box.width = buffer->buffer->width;
			box.height = buffer->buffer->height;
			if (buffer->transform & WL_OUTPUT_TRANSFORM_90) {
				int swap = box.width;
				box.width = box.height;
				box.height = swap;
			}
		}
		break;
	}
	case WLR_SCENE_NODE_SHADOW: {
		struct wlr_scene_shadow *shadow = wlr_scene_shadow_from_node(node);
		if (shadow->color[3] == 0) {
			return false;
		}
		box.width = shadow->width;
		box.height = shadow->height;
		break;
	}
	case WLR_SCENE_NODE_BLUR: {
		struct wlr_scene_blur *blur = wlr_scene_blur_from_node(node);
		if (blur->alpha == 0) {
			return false;
		}
		box.width = blur->width;
		box.height = blur->height;
		break;
	}
	case WLR_SCENE_NODE_OPTIMIZED_BLUR:
		/* Unexpected cache nodes above the background cache: stay live.
		 */
		return true;
	}
	struct wlr_box intersection;
	return wlr_box_intersection(&intersection, &box, sample);
}

const char *shale_blur_path_name(enum shale_blur_path path) {
	switch (path) {
	case SHALE_BLUR_PATH_OFF:
		return "off";
	case SHALE_BLUR_PATH_CACHED:
		return "cached";
	case SHALE_BLUR_PATH_XRAY:
		return "cached:xray";
	case SHALE_BLUR_PATH_LIVE_ANIMATING:
		return "live:animating";
	case SHALE_BLUR_PATH_LIVE_NO_CACHE:
		return "live:no-background-cache";
	case SHALE_BLUR_PATH_LIVE_CROSS_OUTPUT:
		return "live:cross-output";
	case SHALE_BLUR_PATH_LIVE_BACKDROP:
		return "live:backdrop-in-reach";
	case SHALE_BLUR_PATH_LIVE_STRENGTH:
		return "live:reduced-strength";
	case SHALE_BLUR_PATH_LIVE_LAYER:
		return "live:layer-surface";
	}
	return "unknown";
}

bool shale_blur_path_is_live(enum shale_blur_path path) {
	return path != SHALE_BLUR_PATH_OFF && path != SHALE_BLUR_PATH_CACHED &&
	       path != SHALE_BLUR_PATH_XRAY;
}

static const char *shale_fx_layer_name(enum shale_fx_layer layer) {
	static const char *const names[SHALE_FX_LAYER_COUNT] = {
	    [SHALE_FX_BACKGROUND] = "background",
	    [SHALE_FX_BOTTOM] = "bottom",
	    [SHALE_FX_BLUR_CACHE] = "blur-cache",
	    [SHALE_FX_TILED_BELOW] = "tiled-below",
	    [SHALE_FX_TILED_NORMAL] = "tiled",
	    [SHALE_FX_TILED_ABOVE] = "tiled-above",
	    [SHALE_FX_FLOATING_BELOW] = "floating-below",
	    [SHALE_FX_FLOATING_NORMAL] = "floating",
	    [SHALE_FX_FLOATING_ABOVE] = "floating-above",
	    [SHALE_FX_SCRATCHPAD] = "scratchpad",
	    [SHALE_FX_TOP] = "top",
	    [SHALE_FX_FULLSCREEN] = "fullscreen",
	    [SHALE_FX_POPUP] = "popup",
	    [SHALE_FX_FADE] = "fade",
	    [SHALE_FX_OVERLAY] = "overlay",
	    [SHALE_FX_UI] = "ui",
	    [SHALE_FX_MODAL] = "modal",
	    [SHALE_FX_LOCK] = "lock",
	};
	return layer >= 0 && layer < SHALE_FX_LAYER_COUNT && names[layer] ? names[layer]
									  : "unknown";
}

static int blur_reach(struct shale_output *output) {
	struct blur_data data = output->server->scene->WLR_PRIVATE.blur_data;
	return (int)ceil((float)blur_data_calc_size(&data) / output->wlr_output->scale);
}

/* A part outside of all monitors is not drawn. A window on two monitors has one path but two
 * caches.
 */
static bool on_other_output(struct shale_output *output, const struct wlr_box *box) {
	struct shale_output *other;
	struct wlr_box part;
	wl_list_for_each(other, &output->server->outputs, link) {
		if (other != output && other->monitor != NULL &&
		    wlr_box_intersection(&part, box, &other->monitor->rectangle)) {
			return true;
		}
	}
	return false;
}

/* Its place in fx_layers, which is not the order of the scene while the Overview is open. */
static int layer_index(const struct shale_server *server, const struct wlr_scene_node *node) {
	int i = 0;
	while (i < SHALE_FX_LAYER_COUNT &&
	       (server->fx_layers[i] == NULL || &server->fx_layers[i]->node != node)) {
		i++;
	}
	return i;
}

static enum shale_blur_path backdrop_path(struct shale_toplevel *top, struct shale_output *output,
					  struct shale_blur_stats *stats) {
	stats->blocker = NULL;
	if (!output->optimized_blur) {
		return SHALE_BLUR_PATH_LIVE_NO_CACHE;
	}
	int x, y;
	if (!wlr_scene_node_coords(&top->blur->node, &x, &y)) {
		return SHALE_BLUR_PATH_LIVE_CROSS_OUTPUT;
	}
	struct wlr_box box = {x, y, top->blur->width, top->blur->height};
	struct wlr_box bounds = output->monitor->rectangle, intersection;
	wlr_box_intersection(&intersection, &box, &bounds);
	if (!wlr_box_equal(&intersection, &box) && on_other_output(output, &box)) {
		return SHALE_BLUR_PATH_LIVE_CROSS_OUTPUT;
	}
	/* Tiles never overlap, so what sits behind a tiled window is the
	 * background; only the kernel's margin reaches into neighbours, and
	 * a tile that moves crosses them for a moment. Dropping both lets
	 * every tile reuse the cached blur.
	 * Monocle stacks full-size tiles, so there the windows beneath are
	 * real backdrop and the exact check below decides. */
	const char *mode = shale_config_get(output->server, "blur.tiled_backdrop");
	bool tiled = top->subspace && !top->scratchpad_entry && !top->floating_entry &&
		     top->state == NODE_TILED;
	struct shale_subspace *subspace = tiled ? top->subspace : NULL;
	bool stacked = subspace != NULL && shale_subspace_is_monocle(output->server, subspace);
	if (tiled && !stacked && (mode == NULL || strcmp(mode, "exact") != 0)) {
		return SHALE_BLUR_PATH_CACHED;
	}
	if (top->anim.active) {
		return SHALE_BLUR_PATH_LIVE_ANIMATING;
	}
	int padding = blur_reach(output);
	box.x -= padding;
	box.y -= padding;
	box.width += padding * 2;
	box.height += padding * 2;
	wlr_box_intersection(&box, &box, &bounds);
	/* Only layers above the background cache contribute additional pixels.
	 * Stop at this window: content above it is not part of its backdrop. */
	struct wl_list *layers = &output->server->scene->tree.children;
	struct wlr_scene_node *layer_node =
	    &output->server->fx_layers[SHALE_FX_BLUR_CACHE]->node; /* what is above it counts */
	while (layer_node->link.next != layers) {
		layer_node = wl_container_of(layer_node->link.next, layer_node, link);
		int i = layer_index(output->server, layer_node);
		if (i == SHALE_FX_LAYER_COUNT) {
			continue; /* a rectangle over the monitor, not a layer */
		}
		struct wlr_scene_tree *layer = output->server->fx_layers[i];
		struct wlr_scene_node *node;
		wl_list_for_each(node, &layer->children, link) {
			if (node == &top->scene_tree->node) {
				/* The window's own shadow may precede its blur
				 * too. */
				struct wlr_scene_node *child;
				wl_list_for_each(child, &top->scene_tree->children, link) {
					if (child == &top->blur->node) {
						return SHALE_BLUR_PATH_CACHED;
					}
					if (backdrop_intersects(child, x - top->blur->node.x,
								y - top->blur->node.y, &box)) {
						stats->blocker = child;
						stats->blocker_layer = i;
						return SHALE_BLUR_PATH_LIVE_BACKDROP;
					}
				}
				return SHALE_BLUR_PATH_LIVE_NO_CACHE;
			}
			if (layer->node.enabled &&
			    backdrop_intersects(node, layer->node.x, layer->node.y, &box)) {
				stats->blocker = node;
				stats->blocker_layer = i;
				return SHALE_BLUR_PATH_LIVE_BACKDROP;
			}
		}
	}
	return SHALE_BLUR_PATH_LIVE_NO_CACHE;
}

static struct shale_layer_surface *layer_for_node(struct shale_server *server,
						  struct wlr_scene_node *node) {
	struct shale_layer_surface *layer;
	wl_list_for_each(layer, &server->layer_surfaces, link) {
		if (layer->scene_layer_surface && node == &layer->scene_layer_surface->tree->node) {
			return layer;
		}
	}
	return NULL;
}

/* Auto xray for a layer surface: the cached background blur is exact while
 * nothing between the cache and this surface overlaps its bounds. The
 * surface's own client is ignored, so a shell's input catcher, shadow or
 * spacer surfaces don't force live blur behind its panels. Bounds are not
 * padded by the kernel reach: a bar flush against tiled windows stays
 * cached, like blur.tiled_backdrop = "wallpaper". */
static enum shale_blur_path layer_backdrop_path(struct shale_layer_surface *self,
						struct shale_output *output,
						const struct wlr_box *box,
						struct shale_blur_stats *stats) {
	stats->blocker = NULL;
	if (!output->optimized_blur) {
		return SHALE_BLUR_PATH_LIVE_NO_CACHE;
	}
	struct wlr_scene_node *own = &self->scene_layer_surface->tree->node;
	struct wl_client *client = wl_resource_get_client(self->layer_surface->resource);
	struct wl_list *layers = &output->server->scene->tree.children;
	struct wlr_scene_node *layer_node =
	    &output->server->fx_layers[SHALE_FX_BLUR_CACHE]->node; /* what is above it counts */
	while (layer_node->link.next != layers) {
		layer_node = wl_container_of(layer_node->link.next, layer_node, link);
		int i = layer_index(output->server, layer_node);
		if (i == SHALE_FX_LAYER_COUNT) {
			continue; /* a rectangle over the monitor, not a layer */
		}
		struct wlr_scene_tree *layer = output->server->fx_layers[i];
		if (!layer->node.enabled) {
			continue;
		}
		struct wlr_scene_node *node;
		wl_list_for_each(node, &layer->children, link) {
			if (node == own) {
				return SHALE_BLUR_PATH_XRAY;
			}
			struct shale_layer_surface *other = layer_for_node(output->server, node);
			if (other &&
			    wl_resource_get_client(other->layer_surface->resource) == client) {
				continue;
			}
			if (backdrop_intersects(node, layer->node.x, layer->node.y, box)) {
				stats->blocker = node;
				stats->blocker_layer = i;
				return SHALE_BLUR_PATH_LIVE_BACKDROP;
			}
		}
	}
	/* Not found above the cache (a background/bottom surface). */
	return SHALE_BLUR_PATH_XRAY;
}

/* Whether damage pending for this frame reaches @box (layout coordinates).
 * The pending region is in buffer coordinates; output transforms are not
 * applied, so counts on rotated outputs are approximate. */
static bool frame_damage_reaches(struct shale_output *output, struct wlr_box box) {
	if (!output->scene_output) {
		return false;
	}
	const pixman_region32_t *damage = &output->scene_output->WLR_PRIVATE.pending_commit_damage;
	double scale = output->wlr_output->scale;
	pixman_box32_t rect = {
	    .x1 = (int)floor((box.x - output->scene_output->x) * scale),
	    .y1 = (int)floor((box.y - output->scene_output->y) * scale),
	    .x2 = (int)ceil((box.x + box.width - output->scene_output->x) * scale),
	    .y2 = (int)ceil((box.y + box.height - output->scene_output->y) * scale),
	};
	return pixman_region32_contains_rectangle((pixman_region32_t *)damage, &rect) !=
	       PIXMAN_REGION_OUT;
}

static void account_blur_frame(struct shale_output *output, struct wlr_scene_blur *blur, int x,
			       int y, struct shale_blur_stats *stats) {
	struct wlr_box box = {x, y, blur->width, blur->height};
	if (shale_blur_path_is_live(stats->path)) {
		/* Live blur re-renders when damage lands anywhere its kernel
		 * samples, not just on the node itself. */
		int padding = blur_reach(output);
		box.x -= padding;
		box.y -= padding;
		box.width += padding * 2;
		box.height += padding * 2;
		if (frame_damage_reaches(output, box)) {
			stats->live_frames++;
		}
	} else if (frame_damage_reaches(output, box)) {
		stats->cached_frames++;
	}
}

void shale_fx_blur_describe_blocker(struct shale_server *server,
				    const struct shale_blur_stats *stats, char *out, size_t len) {
	if (!stats->blocker) {
		snprintf(out, len, "none");
		return;
	}
	struct shale_toplevel *top;
	wl_list_for_each(top, &server->capture_toplevels, capture_link) {
		if (top->scene_tree && stats->blocker == &top->scene_tree->node) {
			const char *app_id = shale_toplevel_app_id(top);
			if (top->subspace) {
				snprintf(out, len, "window 0x%x (%s)", top->id,
					 app_id ? app_id : "?");
			} else {
				snprintf(out, len, "window (%s)", app_id ? app_id : "?");
			}
			return;
		}
	}
	struct shale_layer_surface *layer;
	wl_list_for_each(layer, &server->layer_surfaces, link) {
		if (layer->scene_layer_surface && layer->scene_layer_surface->tree &&
		    stats->blocker == &layer->scene_layer_surface->tree->node) {
			snprintf(out, len, "layer-surface %s", layer->layer_surface->namespace);
			return;
		}
	}
	snprintf(out, len, "%s node", shale_fx_layer_name(stats->blocker_layer));
}

static void note_blur_path(struct shale_server *server, const char *kind, const char *name,
			   uint32_t id, struct shale_blur_stats *stats, enum shale_blur_path path,
			   bool blocker_changed) {
	if (stats->path == path && !blocker_changed) {
		return;
	}
	char blocker[160];
	shale_fx_blur_describe_blocker(server, stats, blocker, sizeof(blocker));
	shale_log_debug("blur: %s 0x%x (%s) %s -> %s%s%s", kind, id, name ? name : "?",
			shale_blur_path_name(stats->path), shale_blur_path_name(path),
			stats->blocker ? " blocked by " : "", stats->blocker ? blocker : "");
	stats->path = path;
}

/* SceneFX repaints the whole output for any damage under an enabled cache, so the cache is on only
 * while a blur node reads it. It holds an old picture when it comes back. */
static void enable_cache(struct shale_output *output, bool used) {
	struct wlr_scene_optimized_blur *cache = output->optimized_blur;
	if (cache == NULL) {
		return;
	}
	if (used != cache->node.enabled) {
		wlr_scene_node_set_enabled(&cache->node, used);
		wlr_scene_optimized_blur_mark_dirty(cache);
	}
	if (used && cache->dirty) {
		output->blur_cache_rebuilds++;
	}
}

/* In a picture for a client a blur shows the background in place of a private window. */
static enum shale_blur_path without_private(struct shale_output *output,
					    struct wlr_scene_blur *blur, enum shale_blur_path path,
					    struct shale_blur_stats *stats) {
	if (!shale_blur_path_is_live(path) || output->optimized_blur == NULL ||
	    !shale_private_in_reach(output->server, blur)) {
		return path;
	}
	stats->blocker = NULL;
	return SHALE_BLUR_PATH_XRAY;
}

bool shale_fx_blur_prepare_picture(struct shale_output *output, struct wlr_scene_blur *blur) {
	int x, y;
	struct wlr_box part;
	if (blur == NULL || !wlr_scene_node_coords(&blur->node, &x, &y) ||
	    !wlr_box_intersection(&part, &(struct wlr_box){x, y, blur->width, blur->height},
				  &output->monitor->rectangle)) {
		return false;
	}
	struct shale_blur_stats stats = {0};
	bool background = without_private(output, blur, SHALE_BLUR_PATH_LIVE_BACKDROP, &stats) ==
			  SHALE_BLUR_PATH_XRAY;
	wlr_scene_blur_set_should_only_blur_bottom_layer(blur, background);
	return background;
}

void shale_fx_blur_prepare_output(struct shale_output *output) {
	if (!output->monitor) {
		return;
	}
	output->blur_frames++;
	bool cache_used = false;
	struct shale_toplevel *top;
	wl_list_for_each(top, &output->server->capture_toplevels, capture_link) {
		if (!top->blur || !top->blur->node.enabled) {
			top->blur_stats.path = SHALE_BLUR_PATH_OFF;
			continue;
		}
		int x, y;
		if (!wlr_scene_node_coords(&top->blur->node, &x, &y)) {
			continue;
		}
		struct wlr_box box = {x, y, top->blur->width, top->blur->height};
		struct wlr_box intersection;
		if (!wlr_box_intersection(&intersection, &box, &output->monitor->rectangle)) {
			continue;
		}
		bool xray = shale_toplevel_effective_blur_xray(top);
		const void *old_blocker = top->blur_stats.blocker;
		enum shale_blur_path path =
		    xray ? SHALE_BLUR_PATH_XRAY : backdrop_path(top, output, &top->blur_stats);
		if (xray) {
			top->blur_stats.blocker = NULL;
		}
		path = without_private(output, top->blur, path, &top->blur_stats);
		top->blur_automatic_cache = !xray && !shale_blur_path_is_live(path);
		wlr_scene_blur_set_should_only_blur_bottom_layer(top->blur,
								 xray || top->blur_automatic_cache);
		cache_used |= top->blur->should_only_blur_bottom_layer;
		if (!shale_blur_path_is_live(path) && top->blur->strength < 1.0f) {
			path = SHALE_BLUR_PATH_LIVE_STRENGTH;
		}
		note_blur_path(output->server, "window", shale_toplevel_app_id(top),
			       top->subspace ? top->id : 0, &top->blur_stats, path,
			       old_blocker != top->blur_stats.blocker);
		account_blur_frame(output, top->blur, x, y, &top->blur_stats);
	}
	struct shale_layer_surface *layer;
	wl_list_for_each(layer, &output->server->layer_surfaces, link) {
		if (!layer->blur || !layer->blur->node.enabled) {
			layer->blur_stats.path = SHALE_BLUR_PATH_OFF;
			continue;
		}
		int x, y;
		if (!wlr_scene_node_coords(&layer->blur->node, &x, &y)) {
			continue;
		}
		struct wlr_box box = {x, y, layer->blur->width, layer->blur->height};
		struct wlr_box intersection;
		if (!wlr_box_intersection(&intersection, &box, &output->monitor->rectangle)) {
			continue;
		}
		const void *old_blocker = layer->blur_stats.blocker;
		enum shale_blur_path path;
		if (layer->blur_xray_auto) {
			path = layer_backdrop_path(layer, output, &box, &layer->blur_stats);
		} else {
			layer->blur_stats.blocker = NULL;
			path = layer->blur_xray ? SHALE_BLUR_PATH_XRAY : SHALE_BLUR_PATH_LIVE_LAYER;
		}
		path = without_private(output, layer->blur, path, &layer->blur_stats);
		wlr_scene_blur_set_should_only_blur_bottom_layer(layer->blur,
								 path == SHALE_BLUR_PATH_XRAY);
		cache_used |= layer->blur->should_only_blur_bottom_layer;
		if (path == SHALE_BLUR_PATH_XRAY && layer->blur->strength < 1.0f) {
			path = SHALE_BLUR_PATH_LIVE_STRENGTH;
		}
		note_blur_path(output->server, "layer", layer->layer_surface->namespace, 0,
			       &layer->blur_stats, path, old_blocker != layer->blur_stats.blocker);
		account_blur_frame(output, layer->blur, x, y, &layer->blur_stats);
	}
	cache_used |= shale_overview_prepare_blurs(output);
	enable_cache(output, cache_used);
}
