// SPDX-License-Identifier: BSD-2-Clause
#include <math.h>
#include <scenefx/types/linked_node.h>
#include <scenefx/types/wlr_scene.h>
#include <stdlib.h>
#include <string.h>
#include <wlr/types/wlr_compositor.h>
#include <wlr/types/wlr_layer_shell_v1.h>

#include "base/geometry.h"
#include "shale.h"

struct blur_mask_search {
	struct wlr_surface *surface;
	struct wlr_scene_buffer *buffer;
};

static struct wlr_box blur_outer_box(struct shale_toplevel *toplevel) {
	return toplevel->subspace != NULL ? toplevel->box : toplevel->scratchpad_box;
}

static int blur_corner_radius(struct shale_toplevel *toplevel, int width, int height) {
	int radius = shale_toplevel_effective_corner_radius(toplevel);
	return clamp_int(radius, 0, width < height ? width / 2 : height / 2);
}

static void find_mask_buffer(struct wlr_scene_buffer *buffer, int sx, int sy, void *data) {
	(void)sx;
	(void)sy;
	struct blur_mask_search *search = data;
	if (search->buffer != NULL) {
		return;
	}
	struct wlr_scene_surface *scene_surface = wlr_scene_surface_try_from_buffer(buffer);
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

static float configured_strength(struct shale_server *server, struct shale_subspace *subspace) {
	double strength =
	    shale_config_get_double_for_subspace(server, subspace, "blur.strength", -1.0);
	return strength < 0.0 ? 1.0f : (float)clamp_double(strength / 10.0, 0.0, 1.0);
}

/* What is left of a strength for a node: the global kernel already carries
 * server->blur_kernel_strength.  Any node strength below 1.0 makes SceneFX
 * re-blur its backdrop every frame (and widen damage by the full kernel)
 * instead of reusing the cached blur, so the common uniform case must land
 * on exactly 1.0. */
static float node_strength(struct shale_server *server, float wanted) {
	float kernel = server->blur_kernel_strength;
	/* A zero kernel has no passes, so SceneFX skips the blur regardless;
	 * 1.0 also keeps an unconfigured scene on the cached path. */
	if (kernel <= 0.0f || wanted >= kernel) {
		return 1.0f;
	}
	return (float)clamp_double(wanted / kernel, 0.0, 1.0);
}

float shale_fx_blur_node_strength(struct shale_server *server, struct shale_subspace *subspace) {
	return node_strength(server, configured_strength(server, subspace));
}

static float strongest_configured_strength(struct shale_server *server) {
	float strongest = configured_strength(server, NULL);
	for (struct shale_monitor *m = server->mon_head; m != NULL; m = m->next) {
		for (struct shale_subspace *d = m->subspace_head; d != NULL; d = d->next) {
			float s = configured_strength(server, d);
			if (s > strongest) {
				strongest = s;
			}
		}
	}
	return strongest;
}

static float lerp_float(float a, float b, float f) { return a * (1.0f - f) + b * f; }

/* Mirrors SceneFX's blur_data_apply_strength() so a folded kernel renders
 * exactly what a per-node strength would have, including the fractional
 * radius that the integer blur.radius setting cannot express. */
static struct blur_data fold_blur_strength(struct blur_data base, float strength) {
	struct blur_data out = base;
	if (strength <= 0.0f) {
		out.num_passes = 0;
		out.radius = 0.0f;
	} else if (strength < 1.0f && base.radius > 0.0f) {
		int size = (int)((float)blur_data_calc_size(&base) * strength);
		out.num_passes = (int)fmax(
		    0, fmin(base.num_passes, ceilf((float)log2((float)size / base.radius))));
		out.radius = (float)fmax(0, fmin(base.radius, size / pow(2, out.num_passes + 1)));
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

static void set_transparency_mask(struct wlr_scene_blur *blur, struct wlr_scene_buffer *mask) {
	if (wlr_scene_blur_get_transparency_mask_source(blur) == mask) {
		return;
	}
	clear_transparency_mask(blur);
	if (mask != NULL) {
		wlr_scene_blur_set_transparency_mask_source(blur, mask);
	}
}

static bool layer_blur_enabled(struct shale_layer_surface *surface) {
	if (!shale_config_get_bool(surface->server, "blur.enabled", false)) {
		return false;
	}
	bool enabled = false;
	shale_layer_rule_bool(surface, "blur", &enabled);
	return enabled;
}

static bool layer_blur_xray(struct shale_layer_surface *surface) {
	surface->blur_xray_auto = false;
	char text[32];
	if (shale_rule_match_layer_option(surface->server, surface->layer_surface->namespace,
					  "blur_xray", text, sizeof(text)) &&
	    strcmp(text, "auto") == 0) {
		surface->blur_xray_auto = true;
		/* shale_fx_blur_prepare_output() picks the path every frame. */
		return true;
	}
	bool xray;
	if (shale_layer_rule_bool(surface, "blur_xray", &xray)) {
		return xray;
	}
	return shale_config_get_bool(surface->server, "blur.xray", false);
}

static float layer_blur_strength(struct shale_layer_surface *surface) {
	char text[32];
	if (shale_rule_match_layer_option(surface->server, surface->layer_surface->namespace,
					  "blur_strength", text, sizeof(text))) {
		char *end;
		double strength = strtod(text, &end);
		if (end != text && *end == '\0' && strength >= 0.0) {
			return node_strength(surface->server, (float)(strength / 10.0));
		}
	}
	return shale_fx_blur_node_strength(surface->server, NULL);
}

static bool layer_blur_ignore_transparent(struct shale_layer_surface *surface) {
	bool ignore;
	if (shale_layer_rule_bool(surface, "blur_ignore_transparent", &ignore)) {
		return ignore;
	}
	return shale_config_get_bool(surface->server, "blur.ignore_transparent", false);
}

struct blur_data *shale_fx_blur_kernel(struct shale_server *server) {
	return &server->scene->WLR_PRIVATE.blur_data;
}

void shale_fx_blur_configure(struct shale_server *server) {
	if (server == NULL || server->scene == NULL) {
		return;
	}
	struct blur_data base = {
	    .num_passes = clamp_int(shale_config_get_int(server, "blur.passes", 3), 0, 10),
	    .radius = (float)clamp_int(shale_config_get_int(server, "blur.radius", 5), 0, 10),
	    .noise =
		(float)clamp_double(shale_config_get_double(server, "blur.noise", 0.02), 0.0, 1.0),
	    .brightness = (float)clamp_double(
		shale_config_get_double(server, "blur.brightness", 0.9), 0.0, 2.0),
	    .contrast = (float)clamp_double(shale_config_get_double(server, "blur.contrast", 0.9),
					    0.0, 2.0),
	    .saturation = (float)clamp_double(
		shale_config_get_double(server, "blur.saturation", 1.1), 0.0, 2.0),
	};
	server->blur_kernel_strength = strongest_configured_strength(server);
	struct blur_data k = fold_blur_strength(base, server->blur_kernel_strength);

	struct blur_data *cur = shale_fx_blur_kernel(server);
	if (cur->num_passes == k.num_passes && cur->radius == k.radius && cur->noise == k.noise &&
	    cur->brightness == k.brightness && cur->contrast == k.contrast &&
	    cur->saturation == k.saturation) {
		return;
	}
	/* The public setter only takes an integer radius and skips the cache
	 * invalidation when nothing it can see changed.  Force a visible change
	 * first so every optimized blur is marked dirty, then store the exact
	 * fractional radius before the next frame reads it. */
	int whole_radius = (int)k.radius;
	wlr_scene_set_blur_radius(server->scene, whole_radius + 1);
	wlr_scene_set_blur_data(server->scene, k.num_passes, whole_radius, k.noise, k.brightness,
				k.contrast, k.saturation);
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

void shale_fx_blur_toplevel_update_box(struct shale_toplevel *toplevel, struct wlr_box outer) {
	if (toplevel == NULL || toplevel->blur == NULL) {
		return;
	}
	bool enabled =
	    shale_toplevel_effective_blur(toplevel) && toplevel->scene_tree->node.enabled;
	if (!enabled) {
		clear_transparency_mask(toplevel->blur);
		wlr_scene_node_set_enabled(&toplevel->blur->node, false);
		return;
	}

	int border = shale_toplevel_border_width(toplevel);
	int width = outer.width - border * 2;
	int height = outer.height - border * 2;
	if (width <= 0 || height <= 0) {
		wlr_scene_node_set_enabled(&toplevel->blur->node, false);
		return;
	}
	struct shale_subspace *subspace = toplevel->subspace != NULL
					      ? toplevel->subspace
					      : shale_focused_subspace(toplevel->server);
	float opacity = (float)clamp_double(shale_toplevel_render_opacity(toplevel), 0.0, 1.0);
	wlr_scene_node_set_position(&toplevel->blur->node, 0, 0);
	wlr_scene_blur_set_size(toplevel->blur, width, height);
	wlr_scene_blur_set_corner_radius(toplevel->blur,
					 blur_corner_radius(toplevel, width, height));
	wlr_scene_blur_set_should_only_blur_bottom_layer(
	    toplevel->blur,
	    shale_toplevel_effective_blur_xray(toplevel) || toplevel->blur_automatic_cache);
	wlr_scene_blur_set_strength(toplevel->blur,
				    shale_fx_blur_node_strength(toplevel->server, subspace));
	/* Alpha fades the result without changing the kernel. In particular,
	 * xray blur at full strength can keep using its preblurred backdrop. */
	wlr_scene_blur_set_alpha(toplevel->blur, opacity);

	struct wlr_scene_buffer *mask = NULL;
	if (shale_toplevel_effective_blur_ignore_transparent(toplevel)) {
		mask = surface_buffer(toplevel->content_tree, shale_toplevel_surface(toplevel));
	}
	set_transparency_mask(toplevel->blur, mask);
	wlr_scene_node_set_enabled(&toplevel->blur->node, true);
}

void shale_fx_blur_picture_update(struct wlr_scene_blur *blur, struct shale_toplevel *toplevel,
				  struct wlr_scene_buffer *content, double scale, double opacity) {
	bool enabled = shale_toplevel_effective_blur(toplevel);
	set_transparency_mask(
	    blur,
	    enabled && shale_toplevel_effective_blur_ignore_transparent(toplevel) ? content : NULL);
	float strength =
	    shale_fx_blur_node_strength(toplevel->server, shale_toplevel_config_subspace(toplevel));
	wlr_scene_blur_set_strength(blur, strength * (float)clamp_double(scale, 0.0, 1.0));
	wlr_scene_blur_set_alpha(blur, (float)clamp_double(opacity, 0.0, 1.0));
	wlr_scene_node_set_enabled(&blur->node, enabled);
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
	bool enabled = layer_blur_enabled(surface) && surface->layer_surface->surface->mapped;
	if (surface->blur == NULL && enabled) {
		surface->blur = wlr_scene_blur_create(surface->scene_layer_surface->tree, 0, 0);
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
	surface->blur_xray = layer_blur_xray(surface);
	wlr_scene_blur_set_should_only_blur_bottom_layer(surface->blur, surface->blur_xray);
	wlr_scene_blur_set_strength(surface->blur, layer_blur_strength(surface));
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
			wlr_scene_blur_set_transparency_mask_source(surface->blur, mask);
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
	struct wlr_box box =
	    output->monitor != NULL ? output->monitor->rectangle : (struct wlr_box){0};
	struct wlr_scene_node *node = &output->optimized_blur->node;
	if (box.width <= 0 || box.height <= 0) {
		wlr_scene_node_set_enabled(node, false);
		return;
	}
	bool moved = node->x != box.x || node->y != box.y;
	wlr_scene_node_set_position(node, box.x, box.y);
	wlr_scene_optimized_blur_set_size(output->optimized_blur, box.width, box.height);
	/* The cache holds what lies under it, so a move needs a re-render. */
	if (moved) {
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
