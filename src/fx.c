#include <math.h>
#include <string.h>
#include <scenefx/types/linked_node.h>
#include <scenefx/types/wlr_scene.h>
#include <wlr/types/wlr_compositor.h>
#include <wlr/types/wlr_layer_shell_v1.h>
#include <wlr/types/wlr_output.h>

#include "shale.h"

struct blur_mask_search {
	struct wlr_surface *surface;
	struct wlr_scene_buffer *buffer;
};

struct float_range {
	double min;
	double max;
};

static float clamp_float(double value, struct float_range range) {
	if (value < range.min) {
		return (float)range.min;
	}
	if (value > range.max) {
		return (float)range.max;
	}
	return (float)value;
}

static int clamp_int(int value, int minimum, int maximum) {
	if (value < minimum) {
		return minimum;
	}
	if (value > maximum) {
		return maximum;
	}
	return value;
}

static int blur_border_width(struct shale_toplevel *toplevel) {
	struct shale_node *node = toplevel->node;
	struct shale_desktop *desktop =
	    node != NULL ? shale_node_owning_desktop(toplevel->server, node)
			 : shale_focused_desktop(toplevel->server);
	if (node != NULL &&
	    ((desktop != NULL && desktop->layout == DESKTOP_MONOCLE &&
	      shale_config_get_bool_for_desktop(toplevel->server, desktop,
						"borderless_monocle", true)) ||
	     node->state == NODE_FULLSCREEN ||
	     (node->flags & NODE_FLAG_BORDERLESS) != 0)) {
		return 0;
	}
	int width = shale_config_get_int_for_desktop(toplevel->server, desktop,
						     "border_width", 2);
	return width > 0 ? width : 0;
}

static struct wlr_box blur_outer_box(struct shale_toplevel *toplevel) {
	return toplevel->node != NULL ? toplevel->node->rectangle
				      : toplevel->scratchpad_box;
}

static int blur_corner_radius(struct shale_toplevel *toplevel, int width,
			      int height) {
	int radius = shale_toplevel_effective_corner_radius(toplevel);
	return clamp_int(radius, 0, width < height ? width / 2 : height / 2);
}

static void find_mask_buffer(struct wlr_scene_buffer *buffer, int sx, int sy,
			     void *data) {
	(void)sx;
	(void)sy;
	struct blur_mask_search *search = data;
	if (search->buffer != NULL) {
		return;
	}
	struct wlr_scene_surface *scene_surface =
	    wlr_scene_surface_try_from_buffer(buffer);
	if (scene_surface != NULL &&
	    scene_surface->surface == search->surface) {
		search->buffer = buffer;
	}
}

static struct wlr_scene_buffer *surface_buffer(struct wlr_scene_tree *tree,
					       struct wlr_surface *surface) {
	if (tree == NULL || surface == NULL) {
		return NULL;
	}
	struct blur_mask_search search = {.surface = surface};
	wlr_scene_node_for_each_buffer(&tree->node, find_mask_buffer, &search);
	return search.buffer;
}

static float configured_strength(struct shale_server *server,
				 struct shale_desktop *desktop) {
	double strength = shale_config_get_double_for_desktop(
	    server, desktop, "blur.strength", -1.0);
	return strength < 0.0 ? 1.0f
			      : clamp_float(strength / 10.0,
					    (struct float_range){0.0, 1.0});
}

/* The global kernel already carries server->blur_kernel_strength, so a node
 * only needs the remainder.  Any node strength below 1.0 makes SceneFX
 * re-blur its backdrop every frame (and widen damage by the full kernel)
 * instead of reusing the cached blur, so the common uniform case must land
 * on exactly 1.0. */
float shale_fx_blur_node_strength(struct shale_server *server,
				  struct shale_desktop *desktop) {
	float wanted = configured_strength(server, desktop);
	float kernel = server->blur_kernel_strength;
	/* A zero kernel has no passes, so SceneFX skips the blur regardless;
	 * 1.0 also keeps an unconfigured scene on the cached path. */
	if (kernel <= 0.0f || wanted >= kernel) {
		return 1.0f;
	}
	return clamp_float(wanted / kernel, (struct float_range){0.0, 1.0});
}

static float strongest_configured_strength(struct shale_server *server) {
	float strongest = configured_strength(server, NULL);
	for (struct shale_monitor *m = server->mon_head; m != NULL;
	     m = m->next) {
		for (struct shale_desktop *d = m->desk_head; d != NULL;
		     d = d->next) {
			float s = configured_strength(server, d);
			if (s > strongest) {
				strongest = s;
			}
		}
	}
	return strongest;
}

static float lerp_float(float a, float b, float f) {
	return a * (1.0f - f) + b * f;
}

/* Mirrors SceneFX's blur_data_apply_strength() so a folded kernel renders
 * exactly what a per-node strength would have, including the fractional
 * radius that the integer blur.radius setting cannot express. */
static struct blur_data fold_blur_strength(struct blur_data base,
					   float strength) {
	struct blur_data out = base;
	if (strength <= 0.0f) {
		out.num_passes = 0;
		out.radius = 0.0f;
	} else if (strength < 1.0f && base.radius > 0.0f) {
		int size = (int)((float)blur_data_calc_size(&base) * strength);
		out.num_passes = (int)fmax(
		    0, fmin(base.num_passes,
			    ceilf((float)log2((float)size / base.radius))));
		out.radius = (float)fmax(
		    0, fmin(base.radius, size / pow(2, out.num_passes + 1)));
	}
	float f = strength < 0.0f ? 0.0f : strength > 1.0f ? 1.0f : strength;
	out.brightness = lerp_float(1.0f, base.brightness, f);
	out.contrast = lerp_float(1.0f, base.contrast, f);
	out.noise = lerp_float(0.0f, base.noise, f);
	out.saturation = lerp_float(1.0f, base.saturation, f);
	return out;
}

/* SceneFX 0.5's public setter dereferences a NULL replacement source while
 * disconnecting the old link.  Unlink it directly, then toggle the node so
 * the changed mask state is damaged before rendering resumes. */
static void clear_transparency_mask(struct wlr_scene_blur *blur) {
	if (wlr_scene_blur_get_transparency_mask_source(blur) == NULL) {
		return;
	}
	wlr_scene_node_set_enabled(&blur->node, false);
	linked_node_destroy(&blur->transparency_mask_source);
}

static bool layer_rule_bool(struct shale_layer_surface *surface,
			    const char *key, bool *value) {
	char text[32];
	if (!shale_rule_match_layer_option(surface->server,
					   surface->layer_surface->namespace,
					   key, text, sizeof(text))) {
		return false;
	}
	if (strcmp(text, "on") == 0 || strcmp(text, "true") == 0) {
		*value = true;
		return true;
	}
	if (strcmp(text, "off") == 0 || strcmp(text, "false") == 0) {
		*value = false;
		return true;
	}
	return false;
}

static bool layer_blur_enabled(struct shale_layer_surface *surface) {
	if (!shale_config_get_bool(surface->server, "blur.enabled", false)) {
		return false;
	}
	bool enabled = false;
	layer_rule_bool(surface, "blur", &enabled);
	return enabled;
}

static bool layer_blur_xray(struct shale_layer_surface *surface) {
	surface->blur_xray_auto = false;
	char text[32];
	if (shale_rule_match_layer_option(surface->server,
					  surface->layer_surface->namespace,
					  "blur_xray", text, sizeof(text)) &&
	    strcmp(text, "auto") == 0) {
		surface->blur_xray_auto = true;
		/* shale_fx_blur_prepare_output() picks the path every frame. */
		return true;
	}
	bool xray;
	if (layer_rule_bool(surface, "blur_xray", &xray)) {
		return xray;
	}
	return shale_config_get_bool(surface->server, "blur.xray", false);
}

static bool layer_blur_ignore_transparent(struct shale_layer_surface *surface) {
	bool ignore;
	if (layer_rule_bool(surface, "blur_ignore_transparent", &ignore)) {
		return ignore;
	}
	return shale_config_get_bool(surface->server, "blur.ignore_transparent",
				     false);
}

void shale_fx_blur_configure(struct shale_server *server) {
	if (server == NULL || server->scene == NULL) {
		return;
	}
	struct blur_data base = {
	    .num_passes = clamp_int(
		shale_config_get_int(server, "blur.passes", 3), 0, 10),
	    .radius = (float)clamp_int(
		shale_config_get_int(server, "blur.radius", 5), 0, 10),
	    .noise =
		clamp_float(shale_config_get_double(server, "blur.noise", 0.02),
			    (struct float_range){0.0, 1.0}),
	    .brightness = clamp_float(
		shale_config_get_double(server, "blur.brightness", 0.9),
		(struct float_range){0.0, 2.0}),
	    .contrast = clamp_float(
		shale_config_get_double(server, "blur.contrast", 0.9),
		(struct float_range){0.0, 2.0}),
	    .saturation = clamp_float(
		shale_config_get_double(server, "blur.saturation", 1.1),
		(struct float_range){0.0, 2.0}),
	};
	server->blur_kernel_strength = strongest_configured_strength(server);
	struct blur_data k =
	    fold_blur_strength(base, server->blur_kernel_strength);

	struct blur_data *cur = &server->scene->WLR_PRIVATE.blur_data;
	if (cur->num_passes == k.num_passes && cur->radius == k.radius &&
	    cur->noise == k.noise && cur->brightness == k.brightness &&
	    cur->contrast == k.contrast && cur->saturation == k.saturation) {
		return;
	}
	/* The public setter only takes an integer radius and skips the cache
	 * invalidation when nothing it can see changed.  Force a visible change
	 * first so every optimized blur is marked dirty, then store the exact
	 * fractional radius before the next frame reads it. */
	int whole_radius = (int)k.radius;
	wlr_scene_set_blur_radius(server->scene, whole_radius + 1);
	wlr_scene_set_blur_data(server->scene, k.num_passes, whole_radius,
				k.noise, k.brightness, k.contrast,
				k.saturation);
	cur->radius = k.radius;
}

bool shale_fx_blur_toplevel_create(struct shale_toplevel *toplevel) {
	if (toplevel == NULL || toplevel->scene_tree == NULL) {
		return false;
	}
	toplevel->blur = wlr_scene_blur_create(toplevel->scene_tree, 0, 0);
	if (toplevel->blur == NULL) {
		return false;
	}
	toplevel->blur->node.data = toplevel;
	wlr_scene_node_set_enabled(&toplevel->blur->node, false);
	return true;
}

void shale_fx_blur_toplevel_update_box(struct shale_toplevel *toplevel,
				       struct wlr_box outer) {
	if (toplevel == NULL || toplevel->blur == NULL) {
		return;
	}
	bool enabled = shale_toplevel_effective_blur(toplevel) &&
		       toplevel->scene_tree->node.enabled;
	if (!enabled) {
		clear_transparency_mask(toplevel->blur);
		wlr_scene_node_set_enabled(&toplevel->blur->node, false);
		return;
	}

	int border = blur_border_width(toplevel);
	int width = outer.width - border * 2;
	int height = outer.height - border * 2;
	if (width <= 0 || height <= 0) {
		wlr_scene_node_set_enabled(&toplevel->blur->node, false);
		return;
	}
	struct shale_desktop *desktop =
	    toplevel->node != NULL
		? shale_node_owning_desktop(toplevel->server, toplevel->node)
		: shale_focused_desktop(toplevel->server);
	float opacity = clamp_float(shale_toplevel_render_opacity(toplevel),
				    (struct float_range){0.0, 1.0});
	wlr_scene_node_set_position(&toplevel->blur->node, 0, 0);
	wlr_scene_blur_set_size(toplevel->blur, width, height);
	wlr_scene_blur_set_corner_radius(
	    toplevel->blur, blur_corner_radius(toplevel, width, height));
	wlr_scene_blur_set_should_only_blur_bottom_layer(
	    toplevel->blur, shale_toplevel_effective_blur_xray(toplevel) ||
				toplevel->blur_automatic_cache);
	wlr_scene_blur_set_strength(
	    toplevel->blur,
	    shale_fx_blur_node_strength(toplevel->server, desktop));
	/* Alpha fades the result without changing the kernel. In particular,
	 * xray blur at full strength can keep using its preblurred backdrop. */
	wlr_scene_blur_set_alpha(toplevel->blur, opacity);

	struct wlr_scene_buffer *mask = NULL;
	if (shale_toplevel_effective_blur_ignore_transparent(toplevel)) {
		mask = surface_buffer(toplevel->content_tree,
				      shale_toplevel_surface(toplevel));
	}
	struct wlr_scene_buffer *old_mask =
	    wlr_scene_blur_get_transparency_mask_source(toplevel->blur);
	if (old_mask != mask) {
		clear_transparency_mask(toplevel->blur);
		if (mask != NULL) {
			wlr_scene_blur_set_transparency_mask_source(
			    toplevel->blur, mask);
		}
	}
	wlr_scene_node_set_enabled(&toplevel->blur->node, true);
}

void shale_fx_blur_toplevel_update(struct shale_toplevel *toplevel) {
	if (toplevel == NULL) {
		return;
	}
	shale_fx_blur_toplevel_update_box(toplevel, blur_outer_box(toplevel));
}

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
		struct wlr_scene_buffer *buffer =
		    wlr_scene_buffer_from_node(node);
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
		struct wlr_scene_shadow *shadow =
		    wlr_scene_shadow_from_node(node);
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
	case SHALE_BLUR_PATH_LIVE_NOT_TILED:
		return "live:not-tiled";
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

const char *shale_fx_layer_name(enum shale_fx_layer layer) {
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
	    [SHALE_FX_LOCK] = "lock",
	};
	return layer >= 0 && layer < SHALE_FX_LAYER_COUNT && names[layer]
		   ? names[layer]
		   : "unknown";
}

static int blur_reach(struct shale_output *output) {
	struct blur_data data = output->server->scene->WLR_PRIVATE.blur_data;
	return (int)ceil((float)blur_data_calc_size(&data) /
			 output->wlr_output->scale);
}

static enum shale_blur_path backdrop_path(struct shale_toplevel *top,
					  struct shale_output *output,
					  struct shale_blur_stats *stats) {
	stats->blocker = NULL;
	if (!top->node || top->scratchpad_entry || top->floating_entry ||
	    top->node->state != NODE_TILED) {
		return SHALE_BLUR_PATH_LIVE_NOT_TILED;
	}
	if (top->anim.active) {
		return SHALE_BLUR_PATH_LIVE_ANIMATING;
	}
	if (!output->optimized_blur || !output->optimized_blur->node.enabled) {
		return SHALE_BLUR_PATH_LIVE_NO_CACHE;
	}
	int x, y;
	if (!wlr_scene_node_coords(&top->blur->node, &x, &y)) {
		return SHALE_BLUR_PATH_LIVE_CROSS_OUTPUT;
	}
	struct wlr_box box = {x, y, top->blur->width, top->blur->height};
	struct wlr_box bounds = output->monitor->rectangle, intersection;
	if (!wlr_box_intersection(&intersection, &box, &bounds) ||
	    !wlr_box_equal(&intersection, &box)) {
		return SHALE_BLUR_PATH_LIVE_CROSS_OUTPUT;
	}
	/* Tiles never overlap, so what sits behind a tiled window is the
	 * background; only the kernel's margin reaches into neighbours.
	 * Dropping that edge bleed lets every tile reuse the cached blur.
	 * Monocle stacks full-size tiles, so there the windows beneath are
	 * real backdrop and the exact check below decides. */
	const char *mode =
	    shale_config_get(output->server, "blur.tiled_backdrop");
	struct shale_desktop *desktop =
	    shale_node_owning_desktop(output->server, top->node);
	bool stacked = desktop != NULL && desktop->layout == DESKTOP_MONOCLE;
	if (!stacked && (mode == NULL || strcmp(mode, "exact") != 0)) {
		return SHALE_BLUR_PATH_CACHED;
	}
	int padding = blur_reach(output);
	box.x -= padding;
	box.y -= padding;
	box.width += padding * 2;
	box.height += padding * 2;
	wlr_box_intersection(&box, &box, &bounds);
	/* Only layers above the background cache contribute additional pixels.
	 * Stop at this window: content above it is not part of its backdrop. */
	for (int i = SHALE_FX_BLUR_CACHE + 1; i < SHALE_FX_LAYER_COUNT; i++) {
		struct wlr_scene_tree *layer = output->server->fx_layers[i];
		if (!layer) {
			return SHALE_BLUR_PATH_LIVE_NO_CACHE;
		}
		struct wlr_scene_node *node;
		wl_list_for_each(node, &layer->children, link) {
			if (node == &top->scene_tree->node) {
				/* The window's own shadow may precede its blur
				 * too. */
				struct wlr_scene_node *child;
				wl_list_for_each(
				    child, &top->scene_tree->children, link) {
					if (child == &top->blur->node) {
						return SHALE_BLUR_PATH_CACHED;
					}
					if (backdrop_intersects(
						child, x - top->blur->node.x,
						y - top->blur->node.y, &box)) {
						stats->blocker = child;
						stats->blocker_layer = i;
						return SHALE_BLUR_PATH_LIVE_BACKDROP;
					}
				}
				return SHALE_BLUR_PATH_LIVE_NO_CACHE;
			}
			if (layer->node.enabled &&
			    backdrop_intersects(node, layer->node.x,
						layer->node.y, &box)) {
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
		if (layer->scene_layer_surface &&
		    node == &layer->scene_layer_surface->tree->node) {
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
static enum shale_blur_path
layer_backdrop_path(struct shale_layer_surface *self,
		    struct shale_output *output, const struct wlr_box *box,
		    struct shale_blur_stats *stats) {
	stats->blocker = NULL;
	if (!output->optimized_blur || !output->optimized_blur->node.enabled) {
		return SHALE_BLUR_PATH_LIVE_NO_CACHE;
	}
	struct wlr_scene_node *own = &self->scene_layer_surface->tree->node;
	struct wl_client *client =
	    wl_resource_get_client(self->layer_surface->resource);
	for (int i = SHALE_FX_BLUR_CACHE + 1; i < SHALE_FX_LAYER_COUNT; i++) {
		struct wlr_scene_tree *layer = output->server->fx_layers[i];
		if (!layer) {
			return SHALE_BLUR_PATH_LIVE_NO_CACHE;
		}
		if (!layer->node.enabled) {
			continue;
		}
		struct wlr_scene_node *node;
		wl_list_for_each(node, &layer->children, link) {
			if (node == own) {
				return SHALE_BLUR_PATH_XRAY;
			}
			struct shale_layer_surface *other =
			    layer_for_node(output->server, node);
			if (other &&
			    wl_resource_get_client(
				other->layer_surface->resource) == client) {
				continue;
			}
			if (backdrop_intersects(node, layer->node.x,
						layer->node.y, box)) {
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
static bool frame_damage_reaches(struct shale_output *output,
				 struct wlr_box box) {
	if (!output->scene_output) {
		return false;
	}
	const pixman_region32_t *damage =
	    &output->scene_output->WLR_PRIVATE.pending_commit_damage;
	double scale = output->wlr_output->scale;
	pixman_box32_t rect = {
	    .x1 = (int)floor((box.x - output->scene_output->x) * scale),
	    .y1 = (int)floor((box.y - output->scene_output->y) * scale),
	    .x2 = (int)ceil((box.x + box.width - output->scene_output->x) *
			    scale),
	    .y2 = (int)ceil((box.y + box.height - output->scene_output->y) *
			    scale),
	};
	return pixman_region32_contains_rectangle((pixman_region32_t *)damage,
						  &rect) != PIXMAN_REGION_OUT;
}

static void account_blur_frame(struct shale_output *output,
			       struct wlr_scene_blur *blur, int x, int y,
			       struct shale_blur_stats *stats) {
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

static void describe_blocker(struct shale_server *server,
			     const struct shale_blur_stats *stats, char *out,
			     size_t len) {
	if (!stats->blocker) {
		snprintf(out, len, "none");
		return;
	}
	struct shale_toplevel *top;
	wl_list_for_each(top, &server->capture_toplevels, capture_link) {
		if (top->scene_tree &&
		    stats->blocker == &top->scene_tree->node) {
			const char *app_id = shale_toplevel_app_id(top);
			if (top->node) {
				snprintf(out, len, "window 0x%x (%s)",
					 top->node->id, app_id ? app_id : "?");
			} else {
				snprintf(out, len, "window (%s)",
					 app_id ? app_id : "?");
			}
			return;
		}
	}
	struct shale_layer_surface *layer;
	wl_list_for_each(layer, &server->layer_surfaces, link) {
		if (layer->scene_layer_surface &&
		    layer->scene_layer_surface->tree &&
		    stats->blocker == &layer->scene_layer_surface->tree->node) {
			snprintf(out, len, "layer-surface %s",
				 layer->layer_surface->namespace);
			return;
		}
	}
	snprintf(out, len, "%s node",
		 shale_fx_layer_name(stats->blocker_layer));
}

void shale_fx_blur_describe_blocker(struct shale_server *server,
				    const struct shale_blur_stats *stats,
				    char *out, size_t len) {
	describe_blocker(server, stats, out, len);
}

static void note_blur_path(struct shale_server *server, const char *kind,
			   const char *name, uint32_t id,
			   struct shale_blur_stats *stats,
			   enum shale_blur_path path, bool blocker_changed) {
	if (stats->path == path && !blocker_changed) {
		return;
	}
	char blocker[160];
	describe_blocker(server, stats, blocker, sizeof(blocker));
	shale_log_debug("blur: %s 0x%x (%s) %s -> %s%s%s", kind, id,
			name ? name : "?", shale_blur_path_name(stats->path),
			shale_blur_path_name(path),
			stats->blocker ? " blocked by " : "",
			stats->blocker ? blocker : "");
	stats->path = path;
}

void shale_fx_blur_prepare_output(struct shale_output *output) {
	if (!output->monitor) {
		return;
	}
	output->blur_frames++;
	if (output->optimized_blur && output->optimized_blur->node.enabled &&
	    output->optimized_blur->dirty) {
		output->blur_cache_rebuilds++;
	}
	struct shale_toplevel *top;
	wl_list_for_each(top, &output->server->capture_toplevels,
			 capture_link) {
		if (!top->blur || !top->blur->node.enabled) {
			top->blur_stats.path = SHALE_BLUR_PATH_OFF;
			continue;
		}
		int x, y;
		if (!wlr_scene_node_coords(&top->blur->node, &x, &y)) {
			continue;
		}
		struct wlr_box box = {x, y, top->blur->width,
				      top->blur->height};
		struct wlr_box intersection;
		if (!wlr_box_intersection(&intersection, &box,
					  &output->monitor->rectangle)) {
			continue;
		}
		bool xray = shale_toplevel_effective_blur_xray(top);
		const void *old_blocker = top->blur_stats.blocker;
		enum shale_blur_path path =
		    xray ? SHALE_BLUR_PATH_XRAY
			 : backdrop_path(top, output, &top->blur_stats);
		if (xray) {
			top->blur_stats.blocker = NULL;
		}
		top->blur_automatic_cache = path == SHALE_BLUR_PATH_CACHED;
		wlr_scene_blur_set_should_only_blur_bottom_layer(
		    top->blur, xray || top->blur_automatic_cache);
		if (!shale_blur_path_is_live(path) &&
		    top->blur->strength < 1.0f) {
			path = SHALE_BLUR_PATH_LIVE_STRENGTH;
		}
		note_blur_path(output->server, "window",
			       shale_toplevel_app_id(top),
			       top->node ? top->node->id : 0, &top->blur_stats,
			       path, old_blocker != top->blur_stats.blocker);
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
		struct wlr_box box = {x, y, layer->blur->width,
				      layer->blur->height};
		struct wlr_box intersection;
		if (!wlr_box_intersection(&intersection, &box,
					  &output->monitor->rectangle)) {
			continue;
		}
		const void *old_blocker = layer->blur_stats.blocker;
		enum shale_blur_path path;
		if (layer->blur_xray_auto) {
			path = layer_backdrop_path(layer, output, &box,
						   &layer->blur_stats);
			wlr_scene_blur_set_should_only_blur_bottom_layer(
			    layer->blur, path == SHALE_BLUR_PATH_XRAY);
		} else {
			layer->blur_stats.blocker = NULL;
			path = layer->blur->should_only_blur_bottom_layer
				   ? SHALE_BLUR_PATH_XRAY
				   : SHALE_BLUR_PATH_LIVE_LAYER;
		}
		if (path == SHALE_BLUR_PATH_XRAY &&
		    layer->blur->strength < 1.0f) {
			path = SHALE_BLUR_PATH_LIVE_STRENGTH;
		}
		note_blur_path(output->server, "layer",
			       layer->layer_surface->namespace, 0,
			       &layer->blur_stats, path,
			       old_blocker != layer->blur_stats.blocker);
		account_blur_frame(output, layer->blur, x, y,
				   &layer->blur_stats);
	}
}

void shale_fx_blur_layer_update(struct shale_layer_surface *surface) {
	if (surface == NULL || surface->scene_layer_surface == NULL ||
	    surface->scene_layer_surface->tree == NULL) {
		return;
	}
	bool enabled = layer_blur_enabled(surface) &&
		       surface->layer_surface->surface->mapped;
	if (surface->blur == NULL && enabled) {
		surface->blur = wlr_scene_blur_create(
		    surface->scene_layer_surface->tree, 0, 0);
		if (surface->blur == NULL) {
			return;
		}
		wlr_scene_node_lower_to_bottom(&surface->blur->node);
	}
	if (surface->blur == NULL) {
		return;
	}
	if (!enabled) {
		clear_transparency_mask(surface->blur);
		wlr_scene_node_set_enabled(&surface->blur->node, false);
		return;
	}
	int width = surface->layer_surface->surface->current.width;
	int height = surface->layer_surface->surface->current.height;
	if (width <= 0 || height <= 0) {
		wlr_scene_node_set_enabled(&surface->blur->node, false);
		return;
	}
	wlr_scene_node_set_position(&surface->blur->node, 0, 0);
	wlr_scene_blur_set_size(surface->blur, width, height);
	wlr_scene_blur_set_corner_radius(surface->blur, 0);
	wlr_scene_blur_set_should_only_blur_bottom_layer(
	    surface->blur, layer_blur_xray(surface));
	wlr_scene_blur_set_strength(
	    surface->blur, shale_fx_blur_node_strength(surface->server, NULL));
	wlr_scene_blur_set_alpha(surface->blur, 1.0f);
	struct wlr_scene_buffer *mask = NULL;
	if (layer_blur_ignore_transparent(surface)) {
		mask = surface_buffer(surface->scene_layer_surface->tree,
				      surface->layer_surface->surface);
	}
	struct wlr_scene_buffer *old_mask =
	    wlr_scene_blur_get_transparency_mask_source(surface->blur);
	if (old_mask != mask) {
		clear_transparency_mask(surface->blur);
		if (mask != NULL) {
			wlr_scene_blur_set_transparency_mask_source(
			    surface->blur, mask);
		}
	}
	wlr_scene_node_lower_to_bottom(&surface->blur->node);
	wlr_scene_node_set_enabled(&surface->blur->node, true);
}

void shale_fx_blur_output_create(struct shale_output *output) {
	if (output == NULL || output->server == NULL) {
		return;
	}
	output->optimized_blur = wlr_scene_optimized_blur_create(
	    shale_fx_layer(output->server, SHALE_FX_BLUR_CACHE), 0, 0);
	shale_fx_blur_output_update(output);
}

void shale_fx_blur_output_update(struct shale_output *output) {
	if (output == NULL || output->optimized_blur == NULL) {
		return;
	}
	/* Without a monitor (disabled or mirroring) the node would sit over
	 * another output, which would render it and clear its dirty flag. */
	struct wlr_box box = output->monitor != NULL
				 ? output->monitor->rectangle
				 : (struct wlr_box){0};
	struct wlr_scene_node *node = &output->optimized_blur->node;
	if (box.width <= 0 || box.height <= 0) {
		wlr_scene_node_set_enabled(node, false);
		return;
	}
	bool stale = !node->enabled || node->x != box.x || node->y != box.y;
	wlr_scene_node_set_enabled(node, true);
	wlr_scene_node_set_position(node, box.x, box.y);
	wlr_scene_optimized_blur_set_size(output->optimized_blur, box.width,
					  box.height);
	/* The cache holds what lies under it, so a move needs a re-render. */
	if (stale) {
		wlr_scene_optimized_blur_mark_dirty(output->optimized_blur);
	}
}

void shale_fx_blur_output_destroy(struct shale_output *output) {
	if (output != NULL && output->optimized_blur != NULL) {
		wlr_scene_node_destroy(&output->optimized_blur->node);
		output->optimized_blur = NULL;
	}
}

void shale_fx_blur_output_dirty(struct shale_output *output) {
	if (output != NULL && output->optimized_blur != NULL) {
		wlr_scene_optimized_blur_mark_dirty(output->optimized_blur);
	}
}
