// SPDX-License-Identifier: BSD-2-Clause
#include <stdio.h>
#include <stdlib.h>
#include <wlr/xwayland.h>

#include "base/geometry.h"
#include "shale.h"

void shale_opacity_set_buffer(struct wlr_scene_buffer *buffer, int sx, int sy, void *data) {
	struct shale_opacity *ctx = data;
	(void)sx;
	(void)sy;

	/* Keep compositor opacity separate from client alpha in our state: the
	 * scene helper resets the public buffer opacity on commits. */
	shale_scene_buffer_set_opacity(buffer, ctx->opacity);
}

struct wlr_box shale_toplevel_rest_box(struct shale_toplevel *toplevel) {
	return toplevel->node != NULL ? toplevel->node->rectangle : toplevel->scratchpad_box;
}

struct wlr_box shale_toplevel_effect_box(struct shale_toplevel *toplevel) {
	return shale_toplevel_current_animated_box(toplevel, shale_toplevel_rest_box(toplevel));
}

/* Keep effect siblings in explicit bottom-to-top SceneFX order. */
static void restack_toplevel_effects(struct shale_toplevel *toplevel) {
	struct wlr_scene_node *anchor = NULL;
	if (toplevel->blur != NULL) {
		wlr_scene_node_lower_to_bottom(&toplevel->blur->node);
		anchor = &toplevel->blur->node;
	}
	if (toplevel->shadow != NULL) {
		if (anchor != NULL) {
			wlr_scene_node_place_above(&toplevel->shadow->node, anchor);
		} else {
			wlr_scene_node_lower_to_bottom(&toplevel->shadow->node);
		}
		anchor = &toplevel->shadow->node;
	}
	if (toplevel->content_tree != NULL) {
		if (anchor != NULL) {
			wlr_scene_node_place_above(&toplevel->content_tree->node, anchor);
		} else {
			wlr_scene_node_lower_to_bottom(&toplevel->content_tree->node);
		}
		anchor = &toplevel->content_tree->node;
	}
	/* Above the content: SceneFX rounds buffers 0.25 px further out than rects, so content on
	 * top would eat into the inside of the border arc. */
	for (int i = 0; i < 4; i++) {
		struct wlr_scene_node *nodes[] = {
		    toplevel->border[i] != NULL ? &toplevel->border[i]->node : NULL,
		    toplevel->border_corner[i] != NULL ? &toplevel->border_corner[i]->node : NULL,
		};
		for (size_t j = 0; j < sizeof(nodes) / sizeof(nodes[0]); j++) {
			if (nodes[j] == NULL) {
				continue;
			}
			if (anchor != NULL) {
				wlr_scene_node_place_above(nodes[j], anchor);
			} else {
				wlr_scene_node_lower_to_bottom(nodes[j]);
			}
			anchor = nodes[j];
		}
	}
	if (toplevel->dim_overlay != NULL) {
		wlr_scene_node_raise_to_top(&toplevel->dim_overlay->node);
	}
}

void shale_effects_apply_toplevel(struct shale_toplevel *toplevel) {
	if (toplevel == NULL || toplevel->scene_tree == NULL) {
		return;
	}
	/* Override-redirect surfaces (menus and capture overlays) have no
	 * managed node or scratchpad geometry. Applying managed effects on
	 * focus would resize their root buffer to the empty fallback box,
	 * collapsing it to 1x1. Leave their client-owned content untouched. */
	if (toplevel->xwayland_surface != NULL && toplevel->xwayland_surface->override_redirect) {
		return;
	}
	struct shale_applied_effects *applied = &toplevel->applied_effects;
	struct shale_applied_effects now = {
	    .initialized = true,
	    .blur = shale_toplevel_effective_blur(toplevel),
	    .opacity = shale_toplevel_effective_opacity(toplevel),
	    .corner_radius = shale_toplevel_effective_corner_radius(toplevel),
	    .animation = toplevel->node != NULL
			     ? shale_node_effective_animation(toplevel->server, toplevel->node)
			     : applied->animation,
	};
	struct shale_opacity ctx = {
	    .opacity = (float)shale_toplevel_render_opacity(toplevel),
	};
	wlr_scene_node_for_each_buffer(&toplevel->scene_tree->node, shale_opacity_set_buffer, &ctx);
	shale_fx_blur_toplevel_update(toplevel);
	struct wlr_box content =
	    box_inset(shale_toplevel_effect_box(toplevel), shale_toplevel_border_width(toplevel));
	shale_toplevel_sync_content(toplevel, content.width, content.height, false);
	*applied = now;
	restack_toplevel_effects(toplevel);
}

void shale_effects_apply_all(struct shale_server *server) {
	struct shale_toplevel *top;
	wl_list_for_each(top, &server->capture_toplevels, capture_link) {
		if (shale_toplevel_is_managed(top)) {
			shale_effects_apply_toplevel(top);
		}
	}
	shale_layer_effects_reapply_all(server);
}

void shale_toplevel_apply_rule_effects(struct shale_toplevel *toplevel) {
	if (toplevel == NULL) {
		return;
	}
	struct shale_rule_effects *effects = &toplevel->rule_effects;

	bool border = true;
	shale_toplevel_rule_bool(toplevel->server, toplevel, "border", &border);
	shale_tree_set_flag(toplevel, NODE_FLAG_BORDERLESS, !border);
	char value[64];
	if (shale_rule_match_option(toplevel->server, toplevel, "opacity", value, sizeof(value)) &&
	    sscanf(value, "%lf", &effects->opacity) == 1) {
		effects->opacity_set = true;
	}
	if (shale_rule_match_option(toplevel->server, toplevel, "corner", value, sizeof(value)) &&
	    sscanf(value, "%d", &effects->corner_radius) == 1) {
		effects->corner_radius_set = true;
	}
	if (shale_rule_match_option(toplevel->server, toplevel, "dim_inactive", value,
				    sizeof(value)) &&
	    sscanf(value, "%lf", &effects->dim_inactive) == 1) {
		effects->dim_inactive_set = true;
	}
	shale_toplevel_rule_bool(toplevel->server, toplevel, "blur", &effects->blur);
	if (shale_toplevel_rule_bool(toplevel->server, toplevel, "blur_xray",
				     &effects->blur_xray)) {
		effects->blur_xray_set = true;
	}
	if (shale_toplevel_rule_bool(toplevel->server, toplevel, "blur_ignore_transparent",
				     &effects->blur_ignore_transparent)) {
		effects->blur_ignore_transparent_set = true;
	}
	if (shale_rule_match_option(toplevel->server, toplevel, "animation", value,
				    sizeof(value))) {
		snprintf(toplevel->animation_profile_override,
			 sizeof(toplevel->animation_profile_override), "%s", value);
	}
	if (shale_rule_match_option(toplevel->server, toplevel, "animation_curve", value,
				    sizeof(value))) {
		struct shale_curve curve;
		if (shale_curve_parse(value, &curve)) {
			toplevel->animation_curve_override = curve;
			toplevel->animation_curve_override_set = true;
		}
	}
	shale_effects_apply_toplevel(toplevel);
}

static void toplevel_reset_animation_rule_overrides(struct shale_toplevel *toplevel) {
	toplevel->animation_profile_override[0] = '\0';
	toplevel->animation_curve_override_set = false;
}

static void reapply_rule_effects_toplevel(struct shale_toplevel *toplevel) {
	if (toplevel == NULL) {
		return;
	}
	toplevel->rule_effects = (struct shale_rule_effects){0};
	toplevel_reset_animation_rule_overrides(toplevel);
	shale_toplevel_apply_rule_effects(toplevel);
	/* The border, the shadow and the dimming take the opacity, corner and dim values too. */
	shale_border_update(toplevel, shale_toplevel_is_focused(toplevel->server, toplevel));
}

void shale_rule_effects_reapply_all(struct shale_server *server) {
	struct shale_toplevel *top;
	wl_list_for_each(top, &server->capture_toplevels, capture_link) {
		if (shale_toplevel_is_managed(top)) {
			reapply_rule_effects_toplevel(top);
		}
		shale_xwayland_reconfigure_decorations(top);
	}
	shale_layer_effects_reapply_all(server);
	shale_private_update(server);
	shale_protocols_update_idle(server);
}
