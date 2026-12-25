// SPDX-License-Identifier: BSD-2-Clause
#include <math.h>
#include <stdio.h>
#include <string.h>
#include <wlr/types/wlr_compositor.h>
#include <wlr/xwayland.h>

#include "base/geometry.h"
#include "render/fx/scene.h"
#include "shale.h"

static double clamp_opacity(double opacity) {
	if (opacity < 0.0) {
		return 0.0;
	}
	if (opacity > 1.0) {
		return 1.0;
	}
	return opacity;
}

/* A scratchpad window has no subspace: it shows on the focused one. */
shale_id shale_toplevel_config_subspace(struct shale_toplevel *toplevel) {
	return shale_toplevel_subspace(toplevel) != 0 ? shale_toplevel_subspace(toplevel)
						      : shale_focused_subspace(toplevel->server);
}

/* A floating window never takes the border of the monocle layout. */
static bool in_borderless_monocle(const struct shale_toplevel *toplevel, shale_id d) {
	return d != 0 && !shale_toplevel_is_floating(toplevel) &&
	       shale_subspace_is_monocle(toplevel->server, d) &&
	       shale_config_get_bool_for_subspace(toplevel->server, d, "borderless_monocle", true);
}

/* Explicit border rules take precedence over the client's Motif preference.
 * Keep the preference separate from SHALE_WINDOW_FLAG_BORDERLESS so hint changes
 * cannot erase the rule. */
bool shale_toplevel_server_decorations(struct shale_toplevel *top) {
	if (!top->xwayland_surface) {
		return true;
	}
	char value[32];
	bool border;
	if (shale_rule_match_option(top->server, top, "border", value, sizeof(value)) &&
	    shale_config_parse_bool(value, &border)) {
		return border;
	}
	return !top->xwayland_surface ||
	       !(top->xwayland_surface->decorations & WLR_XWAYLAND_SURFACE_DECORATIONS_NO_BORDER);
}

/* A scratchpad window takes the width of the focused subspace. */
int shale_toplevel_border_width_on(struct shale_toplevel *toplevel, shale_id d) {
	if (toplevel == NULL || !shale_toplevel_server_decorations(toplevel)) {
		return 0;
	}
	if (d != 0 &&
	    (in_borderless_monocle(toplevel, d) || shale_toplevel_is_fullscreen(toplevel) ||
	     (toplevel->flags & SHALE_WINDOW_FLAG_BORDERLESS) != 0)) {
		return 0;
	}
	return shale_subspace_border_width(toplevel->server,
					   d != 0 ? d : shale_focused_subspace(toplevel->server));
}

int shale_toplevel_border_width(struct shale_toplevel *toplevel) {
	return toplevel != NULL
		   ? shale_toplevel_border_width_on(toplevel, shale_toplevel_subspace(toplevel))
		   : 0;
}

double shale_toplevel_effective_opacity(struct shale_toplevel *toplevel) {
	shale_id d = shale_toplevel_config_subspace(toplevel);
	if (!shale_config_get_bool_for_subspace(toplevel->server, d, "opacity.enabled", true)) {
		return 1.0;
	}
	if (toplevel->rule_effects.opacity_set) {
		return clamp_opacity(toplevel->rule_effects.opacity);
	}
	return clamp_opacity(
	    shale_config_get_double_for_subspace(toplevel->server, d, "opacity.default", 1.0));
}

int shale_toplevel_effective_corner_radius(struct shale_toplevel *toplevel) {
	if (shale_toplevel_subspace(toplevel) != 0 &&
	    (in_borderless_monocle(toplevel, shale_toplevel_subspace(toplevel)) ||
	     shale_toplevel_is_fullscreen(toplevel))) {
		return 0;
	}
	if (toplevel->rule_effects.corner_radius_set) {
		return positive_or_zero(toplevel->rule_effects.corner_radius);
	}
	shale_id d = shale_toplevel_config_subspace(toplevel);
	return positive_or_zero(
	    shale_config_get_int_for_subspace(toplevel->server, d, "corner.radius", 0));
}

bool shale_toplevel_effective_blur(struct shale_toplevel *toplevel) {
	return toplevel != NULL && toplevel->rule_effects.blur &&
	       shale_config_get_bool_for_subspace(toplevel->server,
						  shale_toplevel_config_subspace(toplevel),
						  "blur.enabled", false);
}

bool shale_toplevel_effective_blur_xray(struct shale_toplevel *toplevel) {
	if (toplevel->rule_effects.blur_xray_set) {
		return toplevel->rule_effects.blur_xray;
	}
	shale_id d = shale_toplevel_config_subspace(toplevel);
	return shale_config_get_bool_for_subspace(toplevel->server, d, "blur.xray", false);
}

bool shale_toplevel_effective_blur_ignore_transparent(struct shale_toplevel *toplevel) {
	if (toplevel->rule_effects.blur_ignore_transparent_set) {
		return toplevel->rule_effects.blur_ignore_transparent;
	}
	shale_id d = shale_toplevel_config_subspace(toplevel);
	return shale_config_get_bool_for_subspace(toplevel->server, d, "blur.ignore_transparent",
						  false);
}

static double toplevel_effective_dim_unfocused(struct shale_toplevel *toplevel) {
	if (toplevel->rule_effects.dim_unfocused_set) {
		return clamp_opacity(toplevel->rule_effects.dim_unfocused);
	}
	shale_id d = shale_toplevel_config_subspace(toplevel);
	return clamp_opacity(shale_config_get_double_for_subspace(toplevel->server, d,
								  "dim_unfocused.strength", 0.0));
}

bool shale_toplevel_effective_shadow(struct shale_toplevel *toplevel) {
	if (shale_toplevel_is_fullscreen(toplevel)) {
		return false;
	}
	shale_id d = shale_toplevel_config_subspace(toplevel);
	return shale_config_get_bool_for_subspace(toplevel->server, d, "shadow.enabled", false);
}

/* Parts of shale_border_update_box(); it alone passes bw and radius, in this order. */
/* NOLINTBEGIN(bugprone-easily-swappable-parameters) */
void shale_toplevel_place_shadow(struct shale_toplevel *toplevel, struct fx_shadow *shadow,
				 struct wlr_box outer, struct fx_corner_radii corners, double scale,
				 double opacity) {
	struct shale_server *server = toplevel->server;
	shale_id d = shale_toplevel_config_subspace(toplevel);
	float sigma = (float)fmax(
	    shale_config_get_double_for_subspace(server, d, "shadow.blur_sigma", 20.0) * scale,
	    0.0);
	int offset_x =
	    (int)lround(shale_config_get_int_for_subspace(server, d, "shadow.offset_x", 0) * scale);
	int offset_y =
	    (int)lround(shale_config_get_int_for_subspace(server, d, "shadow.offset_y", 0) * scale);
	float color[4];
	shale_config_get_color_for_subspace(server, d, "shadow.color", color);
	if (sigma > 0) { /* the shader multiplies this one itself */
		color[3] *= (float)opacity;
	} else {
		scene_rect_color_apply_opacity(color, opacity);
	}
	int margin = (int)lroundf(sigma);
	fx_rect_place(shadow,
		      (struct wlr_box){outer.x + offset_x - margin, outer.y + offset_y - margin,
				       outer.width + margin * 2, outer.height + margin * 2});
	fx_shadow_set_blur_sigma(shadow, sigma);
	fx_shadow_set_corner_radius(shadow, corners.bottom_left);
	fx_shadow_set_color(shadow, color);
	fx_shadow_set_clipped_region(
	    shadow, (struct clipped_region){
			.corners = corners,
			.area = {margin - offset_x, margin - offset_y, outer.width, outer.height},
		    });
}

/* A row of tabs is above it. */
struct fx_corner_radii shale_toplevel_content_corners(const struct shale_toplevel *toplevel,
						      int radius) {
	const int top = shale_toplevel_tabs_height(toplevel) > 0 ? 0 : radius;
	return corner_radii_new(top, top, radius, radius);
}

/* outer: in the tree of the window, as below. */
static void border_shadow_update(struct shale_toplevel *toplevel, struct wlr_box outer,
				 struct fx_corner_radii corners) {
	/* Lazily create effects; restack_toplevel_effects() restores their
	 * order. */
	if (toplevel->shadow == NULL) {
		float shadow_color[4] = {0.0f, 0.0f, 0.0f, 0.0f};
		toplevel->shadow =
		    fx_shadow_create(toplevel->scene_tree, 1, 1, 0, 1.0f, shadow_color);
		toplevel->shadow->node.data = toplevel;
		wlr_scene_node_lower_to_bottom(&toplevel->shadow->node);
	}
	bool shadow_enabled = shale_toplevel_effective_shadow(toplevel);
	wlr_scene_node_set_enabled(&toplevel->shadow->node, shadow_enabled);
	if (shadow_enabled) {
		shale_toplevel_place_shadow(toplevel, toplevel->shadow, outer, corners, 1.0,
					    shale_toplevel_render_opacity(toplevel));
	}
}

static void border_nodes_create(struct shale_toplevel *toplevel) {
	if (toplevel->border[0] == NULL) {
		const float color[4] = {0};
		for (int i = 0; i < 4; i++) {
			toplevel->border[i] =
			    wlr_scene_rect_create(toplevel->scene_tree, 0, 0, color);
			toplevel->border[i]->node.data = toplevel;
			fx_rect_ignore_input(toplevel->border[i]);
			toplevel->border_corner[i] =
			    wlr_scene_rect_create(toplevel->scene_tree, 0, 0, color);
			toplevel->border_corner[i]->node.data = toplevel;
			fx_rect_ignore_input(toplevel->border_corner[i]);
		}
		fx_tree_set_frame(toplevel->scene_tree, toplevel->border[0]);
	}
}

void shale_toplevel_dim_color(struct shale_toplevel *toplevel, bool focused, bool urgent,
			      float color[4]) {
	struct shale_server *server = toplevel->server;
	const char *key = "dim_unfocused.color";
	if (urgent) {
		key = "dim_unfocused.urgent_color";
	}
	shale_config_get_color_for_subspace(server, shale_toplevel_config_subspace(toplevel), key,
					    color);
	scene_rect_color_apply_opacity(color,
				       focused ? 0.0 : toplevel_effective_dim_unfocused(toplevel));
}

static void dim_overlay_update(struct shale_toplevel *toplevel, struct wlr_box outer,
			       struct fx_corner_radii corners, bool focused, bool urgent) {
	if (toplevel->dim_overlay == NULL) {
		float transparent[4] = {0.0f, 0.0f, 0.0f, 0.0f};
		toplevel->dim_overlay =
		    wlr_scene_rect_create(toplevel->scene_tree, 0, 0, transparent);
		toplevel->dim_overlay->node.data = toplevel;
		fx_rect_ignore_input(toplevel->dim_overlay);
	}
	float dim_color[4];
	shale_toplevel_dim_color(toplevel, focused, urgent, dim_color);
	shale_dim_fade_to(toplevel, dim_color);
	wlr_scene_rect_set_color(toplevel->dim_overlay, dim_color);
	fx_rect_place(toplevel->dim_overlay, outer);
	fx_rect_set_corner_radii(toplevel->dim_overlay, corners);
	wlr_scene_node_raise_to_top(&toplevel->dim_overlay->node);
}

/* The whole border, with a hole for the content. */
static void place_border(struct wlr_scene_rect *border, struct wlr_box box, int bw,
			 struct fx_corner_radii corners, const struct fx_paint *paint) {
	fx_rect_place(border, box);
	fx_rect_set_corner_radii(border, corners);
	fx_rect_set_clipped_region(
	    border, (struct clipped_region){
			.area = {bw, bw, positive_or_zero(box.width - 2 * bw),
				 positive_or_zero(box.height - 2 * bw)},
			.corners = corner_radii_new(positive_or_zero(corners.top_left - bw),
						    positive_or_zero(corners.top_right - bw),
						    positive_or_zero(corners.bottom_right - bw),
						    positive_or_zero(corners.bottom_left - bw)),
		    });
	fx_rect_set_paint(border, paint);
}

/* The first rectangle is the border. */
/* shortcut: the seven others stay empty, they go when all callers have one rectangle. */
void shale_border_rects_place(struct wlr_scene_rect *edges[4], struct wlr_scene_rect *corners[4],
			      struct wlr_box box, int bw, int radius,
			      const struct fx_paint *paint) {
	(void)corners;
	place_border(edges[0], box, bw, corner_radii_all(radius), paint);
}
/* NOLINTEND(bugprone-easily-swappable-parameters) */

void shale_toplevel_fade_backdrop(struct shale_toplevel *toplevel) {
	if (toplevel->backdrop == NULL) {
		return;
	}
	/* An opacity rule is for the client: the black is opaque at rest. */
	double rest = shale_toplevel_effective_opacity(toplevel);
	double fade = rest > 0 ? fmin(shale_toplevel_render_opacity(toplevel) / rest, 1) : 1;
	wlr_scene_rect_set_color(toplevel->backdrop, (float[4]){0, 0, 0, (float)fade});
}

void shale_border_update_box(struct shale_toplevel *toplevel, struct wlr_box r, bool focused,
			     bool urgent, bool hide) {
	int bw = shale_toplevel_border_width(toplevel);
	hide = hide || bw == 0;
	struct fx_paint paint = shale_toplevel_border_paint(toplevel, focused, urgent);
	paint = shale_border_fade_to(toplevel, &paint, hide);
	shale_paint_apply_opacity(&paint, shale_toplevel_render_opacity(toplevel));

	int content_radius = shale_toplevel_effective_corner_radius(toplevel);
	int radius = content_radius + bw;
	if (radius > r.width / 2) {
		radius = r.width / 2;
	}
	if (radius > r.height / 2) {
		radius = r.height / 2;
	}

	/* The scene tree of the window starts at its content, below its tabs. */
	const int tabs = shale_toplevel_tabs_height(toplevel);
	const struct wlr_box outer = {-bw, -bw - tabs, r.width, r.height + tabs};
	/* A row takes the whole of the round corners above it. */
	const int top = tabs > 0 ? min_int(radius, tabs + bw) : radius;
	const struct fx_corner_radii corners = corner_radii_new(top, top, radius, radius);
	border_shadow_update(toplevel, outer, corners);
	border_nodes_create(toplevel);
	dim_overlay_update(toplevel, outer, corners, focused, urgent);
	/* The fields go on a bit below the border: else the background shows between them. */
	shale_tab_row_draw(toplevel, r, positive_or_zero(top - 2 * bw));
	shale_toplevel_fade_backdrop(toplevel);

	enum shale_rects_op op = SHALE_RECTS_SHOW;
	if (hide) {
		op = SHALE_RECTS_HIDE;
	}
	shale_border_rects_apply(toplevel->border, toplevel->border_corner, op);
	if (hide) {
		fx_rect_set_paint(toplevel->border[0], &paint);
		return;
	}

	place_border(toplevel->border[0], outer, bw, corners, &paint);
}

static void rect_apply(struct wlr_scene_rect **rect, enum shale_rects_op op) {
	if (*rect == NULL) {
		return;
	}
	switch (op) {
	case SHALE_RECTS_SHOW:
	case SHALE_RECTS_HIDE:
		wlr_scene_node_set_enabled(&(*rect)->node, op == SHALE_RECTS_SHOW);
		break;
	case SHALE_RECTS_DESTROY:
		wlr_scene_node_destroy(&(*rect)->node);
		*rect = NULL;
		break;
	}
}

/* Edges and corners get the same operation, so their order cannot matter. */
/* NOLINTNEXTLINE(bugprone-easily-swappable-parameters) */
void shale_border_rects_apply(struct wlr_scene_rect *edges[4], struct wlr_scene_rect *corners[4],
			      enum shale_rects_op op) {
	for (int i = 0; i < 4; i++) {
		rect_apply(&edges[i], op);
		rect_apply(&corners[i], op);
	}
}

void shale_feedback_apply(struct shale_feedback *feedback, enum shale_rects_op op) {
	rect_apply(&feedback->fill, op);
	shale_border_rects_apply(feedback->edge, feedback->corner, op);
}

void shale_border_update(struct shale_toplevel *toplevel, bool focused) {
	if (shale_toplevel_subspace(toplevel) == 0) {
		return;
	}
	bool hide = !shale_toplevel_server_decorations(toplevel) ||
		    in_borderless_monocle(toplevel, shale_toplevel_subspace(toplevel)) ||
		    shale_toplevel_is_fullscreen(toplevel) ||
		    (toplevel->flags & SHALE_WINDOW_FLAG_BORDERLESS) != 0;
	struct wlr_box box = shale_toplevel_current_animated_box(toplevel, toplevel->box);
	shale_border_update_box(toplevel, box, focused,
				(toplevel->flags & SHALE_WINDOW_FLAG_URGENT) != 0, hide);
}

void shale_border_apply(struct shale_toplevel *toplevel) {
	bool focused = shale_toplevel_is_focused(toplevel->server, toplevel);
	if (shale_placement_is_scratchpad(toplevel)) {
		shale_border_update_box(toplevel, toplevel->box, focused, false, false);
	} else {
		shale_border_update(toplevel, focused);
	}
}

bool shale_toplevel_is_focused(struct shale_server *server, struct shale_toplevel *toplevel) {
	if (server->focused_toplevel != NULL) {
		return server->focused_toplevel == toplevel;
	}
	struct wlr_surface *surface = shale_toplevel_surface(toplevel);
	struct wlr_surface *focused = NULL;
	if (server->seat != NULL) {
		focused = server->seat->keyboard_state.focused_surface;
	}
	if (focused == NULL) {
		return false;
	}
	return surface == wlr_surface_get_root_surface(focused);
}
