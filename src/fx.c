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

static float clamp_float(double value, double minimum, double maximum) {
	if (value < minimum) {
		return (float)minimum;
	}
	if (value > maximum) {
		return (float)maximum;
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
	struct shale_desktop *desktop = node != NULL
					    ? shale_node_owning_desktop(
						  toplevel->server, node)
					    : shale_focused_desktop(
						  toplevel->server);
	if (node != NULL &&
	    ((desktop != NULL && desktop->layout == DESKTOP_MONOCLE &&
	      shale_config_get_bool_for_desktop(toplevel->server, desktop,
						"borderless_monocle", true)) ||
	     node->state == NODE_FULLSCREEN ||
	     (node->flags & NODE_FLAG_BORDERLESS) != 0)) {
		return 0;
	}
	int width = shale_config_get_int_for_desktop(
	    toplevel->server, desktop, "border_width", 2);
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
	if (scene_surface != NULL && scene_surface->surface == search->surface) {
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
	return strength < 0.0 ? 1.0f : clamp_float(strength / 10.0, 0.0, 1.0);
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
	bool xray;
	if (layer_rule_bool(surface, "blur_xray", &xray)) {
		return xray;
	}
	return shale_config_get_bool(surface->server, "blur.xray", false);
}

static bool layer_blur_ignore_transparent(
	struct shale_layer_surface *surface) {
	bool ignore;
	if (layer_rule_bool(surface, "blur_ignore_transparent", &ignore)) {
		return ignore;
	}
	return shale_config_get_bool(surface->server,
				     "blur.ignore_transparent", false);
}

void shale_fx_blur_configure(struct shale_server *server) {
	if (server == NULL || server->scene == NULL) {
		return;
	}
	wlr_scene_set_blur_data(
	    server->scene,
	    clamp_int(shale_config_get_int(server, "blur.passes", 3), 0, 10),
	    clamp_int(shale_config_get_int(server, "blur.radius", 5), 0, 10),
	    clamp_float(shale_config_get_double(server, "blur.noise", 0.02),
			0.0, 1.0),
	    clamp_float(shale_config_get_double(server, "blur.brightness", 0.9),
			0.0, 2.0),
	    clamp_float(shale_config_get_double(server, "blur.contrast", 0.9),
			0.0, 2.0),
	    clamp_float(shale_config_get_double(server, "blur.saturation", 1.1),
			0.0, 2.0));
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
	struct shale_desktop *desktop = toplevel->node != NULL
					    ? shale_node_owning_desktop(
						  toplevel->server,
						  toplevel->node)
					    : shale_focused_desktop(
						  toplevel->server);
	float opacity = clamp_float(shale_toplevel_render_opacity(toplevel),
				    0.0, 1.0);
	wlr_scene_node_set_position(&toplevel->blur->node, 0, 0);
	wlr_scene_blur_set_size(toplevel->blur, width, height);
	wlr_scene_blur_set_corner_radius(
	    toplevel->blur, blur_corner_radius(toplevel, width, height));
	wlr_scene_blur_set_should_only_blur_bottom_layer(
	    toplevel->blur, shale_toplevel_effective_blur_xray(toplevel));
	wlr_scene_blur_set_strength(
	    toplevel->blur,
	    configured_strength(toplevel->server, desktop) * opacity);
	/* SwayFX fades blur by strength alongside the surface opacity.  Keep
	 * SceneFX alpha at its neutral value to avoid applying opacity twice. */
	wlr_scene_blur_set_alpha(toplevel->blur, 1.0f);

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
			wlr_scene_blur_set_transparency_mask_source(toplevel->blur,
							    mask);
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
	    surface->blur, configured_strength(surface->server, NULL));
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
			wlr_scene_blur_set_transparency_mask_source(surface->blur,
							    mask);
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
	if (output == NULL || output->optimized_blur == NULL ||
	    output->monitor == NULL) {
		return;
	}
	struct wlr_box box = output->monitor->rectangle;
	if (box.width <= 0 || box.height <= 0) {
		wlr_scene_node_set_enabled(&output->optimized_blur->node, false);
		return;
	}
	bool was_enabled = output->optimized_blur->node.enabled;
	wlr_scene_node_set_enabled(&output->optimized_blur->node, true);
	wlr_scene_node_set_position(&output->optimized_blur->node, box.x, box.y);
	wlr_scene_optimized_blur_set_size(output->optimized_blur, box.width,
					  box.height);
	if (!was_enabled) {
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
