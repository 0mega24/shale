// SPDX-License-Identifier: BSD-2-Clause
#include <fnmatch.h>
#include <scenefx/types/fx/clipped_region.h>
#include <scenefx/types/wlr_scene.h>
#include <stdio.h>
#include <string.h>
#include <wlr/types/wlr_compositor.h>
#include <wlr/xwayland.h>

#include "base/geometry.h"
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

struct shale_subspace *config_subspace_for_node(struct shale_server *server, struct shale_node *n) {
	struct shale_subspace *d = shale_node_owning_subspace(server, n);
	if (d != NULL) {
		return d;
	}
	if (n != NULL && n->client != NULL && n->client->floating_entry != NULL) {
		return n->client->floating_entry->subspace;
	}
	/* A scratchpad entry has no subspace; it shows on the focused one. */
	return shale_focused_subspace(server);
}

static bool node_in_borderless_monocle(struct shale_server *server, struct shale_node *n) {
	/* Floating nodes never inherit monocle border policy from focus. */
	if (n->client != NULL && n->client->state == NODE_FLOATING) {
		return false;
	}
	struct shale_subspace *d = config_subspace_for_node(server, n);
	return d != NULL && d->layout == SUBSPACE_MONOCLE &&
	       shale_config_get_bool_for_subspace(server, d, "borderless_monocle", true);
}

/* Explicit border rules take precedence over the client's Motif preference.
 * Keep the preference separate from NODE_FLAG_BORDERLESS so hint changes
 * cannot erase the rule. */
bool shale_toplevel_server_decorations(struct shale_toplevel *top) {
	if (!top) {
		return false;
	}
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

/* A window without a node (a scratchpad entry) takes the focused subspace's width. */
int shale_toplevel_border_width(struct shale_toplevel *toplevel) {
	if (toplevel == NULL || !shale_toplevel_server_decorations(toplevel)) {
		return 0;
	}
	struct shale_node *n = toplevel->node;
	if (n != NULL &&
	    (node_in_borderless_monocle(toplevel->server, n) ||
	     toplevel->state == NODE_FULLSCREEN || (toplevel->flags & NODE_FLAG_BORDERLESS) != 0)) {
		return 0;
	}
	struct shale_subspace *d = config_subspace_for_node(toplevel->server, n);
	return shale_subspace_border_width(toplevel->server, d);
}

struct shale_subspace *shale_toplevel_config_subspace(struct shale_toplevel *toplevel) {
	if (toplevel == NULL) {
		return NULL;
	}
	if (toplevel->node != NULL) {
		return config_subspace_for_node(toplevel->server, toplevel->node);
	}
	return shale_focused_subspace(toplevel->server);
}

double shale_toplevel_effective_opacity(struct shale_toplevel *toplevel) {
	if (toplevel == NULL) {
		return 1.0;
	}
	struct shale_subspace *d = shale_toplevel_config_subspace(toplevel);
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
	if (toplevel == NULL) {
		return 0;
	}
	struct shale_node *n = toplevel->node;
	if (n != NULL && (node_in_borderless_monocle(toplevel->server, n) ||
			  toplevel->state == NODE_FULLSCREEN)) {
		return 0;
	}
	if (toplevel->rule_effects.corner_radius_set) {
		return positive_or_zero(toplevel->rule_effects.corner_radius);
	}
	struct shale_subspace *d = shale_toplevel_config_subspace(toplevel);
	return positive_or_zero(
	    shale_config_get_int_for_subspace(toplevel->server, d, "corner.radius", 0));
}

static bool blur_wanted(struct shale_toplevel *toplevel) {
	return toplevel != NULL && toplevel->rule_effects.blur &&
	       shale_config_get_bool_for_subspace(toplevel->server,
						  shale_toplevel_config_subspace(toplevel),
						  "blur.enabled", false);
}

bool shale_toplevel_blur_excluded(struct shale_toplevel *toplevel) {
	/* A scratchpad window has no node, and the list does not count for it. */
	if (!blur_wanted(toplevel) || toplevel->node == NULL) {
		return false;
	}
	const char *exclude = shale_config_get_for_subspace(
	    toplevel->server, shale_toplevel_config_subspace(toplevel), "blur.exclude");
	if (exclude == NULL || exclude[0] == '\0') {
		return false;
	}
	char buf[256];
	snprintf(buf, sizeof(buf), "%s", exclude);
	for (char *tok = strtok(buf, ", \t"); tok != NULL; tok = strtok(NULL, ", \t")) {
		char *value = strchr(tok, '=');
		const char *subject = shale_toplevel_app_id(toplevel);
		if (value != NULL) {
			*value++ = '\0';
			if (strcmp(tok, "instance") == 0) {
				subject = shale_toplevel_instance(toplevel);
			} else if (strcmp(tok, "title") == 0) {
				subject = shale_toplevel_title(toplevel);
			} else if (strcmp(tok, "app_id") != 0 && strcmp(tok, "class") != 0) {
				continue;
			}
		} else {
			value = tok;
		}
		if (subject == NULL) {
			subject = "";
		}
		if (fnmatch(value, subject, 0) == 0) {
			return true;
		}
	}
	return false;
}

bool shale_toplevel_effective_blur(struct shale_toplevel *toplevel) {
	return blur_wanted(toplevel) && !shale_toplevel_blur_excluded(toplevel);
}

bool shale_toplevel_effective_blur_xray(struct shale_toplevel *toplevel) {
	if (toplevel == NULL) {
		return false;
	}
	if (toplevel->rule_effects.blur_xray_set) {
		return toplevel->rule_effects.blur_xray;
	}
	struct shale_subspace *d = shale_toplevel_config_subspace(toplevel);
	return shale_config_get_bool_for_subspace(toplevel->server, d, "blur.xray", false);
}

bool shale_toplevel_effective_blur_ignore_transparent(struct shale_toplevel *toplevel) {
	if (toplevel == NULL) {
		return false;
	}
	if (toplevel->rule_effects.blur_ignore_transparent_set) {
		return toplevel->rule_effects.blur_ignore_transparent;
	}
	struct shale_subspace *d = shale_toplevel_config_subspace(toplevel);
	return shale_config_get_bool_for_subspace(toplevel->server, d, "blur.ignore_transparent",
						  false);
}

static double toplevel_effective_dim_inactive(struct shale_toplevel *toplevel) {
	if (toplevel->rule_effects.dim_inactive_set) {
		return clamp_opacity(toplevel->rule_effects.dim_inactive);
	}
	struct shale_subspace *d = shale_toplevel_config_subspace(toplevel);
	return clamp_opacity(
	    shale_config_get_double_for_subspace(toplevel->server, d, "dim_inactive.default", 0.0));
}

bool shale_toplevel_effective_shadow(struct shale_toplevel *toplevel) {
	if (toplevel == NULL) {
		return false;
	}
	if (toplevel->node != NULL && toplevel->state == NODE_FULLSCREEN) {
		return false;
	}
	struct shale_subspace *d = shale_toplevel_config_subspace(toplevel);
	return shale_config_get_bool_for_subspace(toplevel->server, d, "shadow.enabled", false);
}

static int clamp_duration(int duration) { return positive_or_zero(duration); }

struct shale_animation_effect shale_node_effective_animation(struct shale_server *server,
							     struct shale_node *n) {
	struct shale_animation_effect animation = {0};
	if (server == NULL || n == NULL) {
		return animation;
	}
	struct shale_subspace *d = config_subspace_for_node(server, n);
	animation.window_open = clamp_duration(
	    shale_config_get_int_for_subspace(server, d, "animation.window_open", 0));
	animation.window_close = clamp_duration(
	    shale_config_get_int_for_subspace(server, d, "animation.window_close", 0));
	animation.move =
	    clamp_duration(shale_config_get_int_for_subspace(server, d, "animation.move", 0));
	animation.resize =
	    clamp_duration(shale_config_get_int_for_subspace(server, d, "animation.resize", 0));
	return animation;
}

/* Parts of shale_border_update_box(); it alone passes bw and radius, in this order. */
/* NOLINTBEGIN(bugprone-easily-swappable-parameters) */
static void border_shadow_update(struct shale_toplevel *toplevel, struct shale_subspace *d,
				 struct wlr_box r, int bw, int radius) {
	struct shale_server *server = toplevel->server;
	/* Lazily create effects; restack_toplevel_effects() restores their
	 * order. */
	if (toplevel->shadow == NULL) {
		float shadow_color[4] = {0.0f, 0.0f, 0.0f, 0.0f};
		toplevel->shadow =
		    wlr_scene_shadow_create(toplevel->scene_tree, 1, 1, 0, 1.0f, shadow_color);
		toplevel->shadow->node.data = toplevel;
		/* SceneFX excludes shadow nodes from hit-testing. */
		wlr_scene_node_lower_to_bottom(&toplevel->shadow->node);
	}
	bool shadow_enabled = shale_toplevel_effective_shadow(toplevel);
	wlr_scene_node_set_enabled(&toplevel->shadow->node, shadow_enabled);
	if (shadow_enabled) {
		float shadow_blur_sigma = (float)shale_config_get_double_for_subspace(
		    server, d, "shadow.blur_sigma", 20.0);
		if (shadow_blur_sigma < 0.0f) {
			shadow_blur_sigma = 0.0f;
		}
		int shadow_offset_x =
		    shale_config_get_int_for_subspace(server, d, "shadow.offset_x", 0);
		int shadow_offset_y =
		    shale_config_get_int_for_subspace(server, d, "shadow.offset_y", 0);
		float shadow_color[4];
		shale_config_get_color_for_subspace(server, d, "shadow.color", shadow_color);
		scene_rect_color_apply_opacity(shadow_color,
					       shale_toplevel_render_opacity(toplevel));

		int sigma_i = (int)lroundf(shadow_blur_sigma);
		wlr_scene_shadow_set_size(toplevel->shadow, r.width + sigma_i * 2,
					  r.height + sigma_i * 2);
		wlr_scene_node_set_position(&toplevel->shadow->node, shadow_offset_x - sigma_i - bw,
					    shadow_offset_y - sigma_i - bw);
		wlr_scene_shadow_set_blur_sigma(toplevel->shadow, shadow_blur_sigma);
		wlr_scene_shadow_set_corner_radius(toplevel->shadow, radius);
		wlr_scene_shadow_set_color(toplevel->shadow, shadow_color);
		wlr_scene_shadow_set_clipped_region(toplevel->shadow,
						    (struct clipped_region){
							.corners = corner_radii_all(radius),
							.area =
							    {
								.x = sigma_i - shadow_offset_x,
								.y = sigma_i - shadow_offset_y,
								.width = r.width,
								.height = r.height,
							    },
						    });
	}
}

static void border_nodes_create(struct shale_toplevel *toplevel, const float color[4]) {
	if (toplevel->border[0] == NULL) {
		for (int i = 0; i < 4; i++) {
			toplevel->border[i] =
			    wlr_scene_rect_create(toplevel->scene_tree, 0, 0, color);
			toplevel->border[i]->node.data = toplevel;
			toplevel->border[i]->accepts_input = false;
			toplevel->border_corner[i] =
			    wlr_scene_rect_create(toplevel->scene_tree, 0, 0, color);
			toplevel->border_corner[i]->node.data = toplevel;
			toplevel->border_corner[i]->accepts_input = false;
		}
	}
}

static void dim_overlay_update(struct shale_toplevel *toplevel, struct shale_subspace *d,
			       struct wlr_box r, int bw, int radius, bool focused, bool urgent) {
	struct shale_server *server = toplevel->server;
	if (toplevel->dim_overlay == NULL) {
		float transparent[4] = {0.0f, 0.0f, 0.0f, 0.0f};
		toplevel->dim_overlay =
		    wlr_scene_rect_create(toplevel->scene_tree, 0, 0, transparent);
		toplevel->dim_overlay->node.data = toplevel;
		toplevel->dim_overlay->accepts_input = false;
	}
	const char *dim_color_key = "dim_inactive.unfocused_color";
	if (urgent) {
		dim_color_key = "dim_inactive.urgent_color";
	}
	float dim_color[4];
	shale_config_get_color_for_subspace(server, d, dim_color_key, dim_color);
	double dim_alpha = focused ? 0.0 : toplevel_effective_dim_inactive(toplevel);
	dim_color[3] = (float)(dim_color[3] * dim_alpha);
	wlr_scene_rect_set_color(toplevel->dim_overlay, dim_color);
	wlr_scene_node_set_position(&toplevel->dim_overlay->node, -bw, -bw);
	wlr_scene_rect_set_size(toplevel->dim_overlay, r.width, r.height);
	wlr_scene_rect_set_corner_radii(toplevel->dim_overlay, corner_radii_all(radius));
	wlr_scene_node_raise_to_top(&toplevel->dim_overlay->node);
}

/* Each corner rect rounds its outer arc and clips the inner arc so the border stays bw wide. */
static void corner_clips(int radius, int bw, struct fx_corner_radii radii[4],
			 struct clipped_region clips[4]) {
	radii[0] = corner_radii_new(radius, 0, 0, 0);
	radii[1] = corner_radii_new(0, radius, 0, 0);
	radii[2] = corner_radii_new(0, 0, radius, 0);
	radii[3] = corner_radii_new(0, 0, 0, radius);
	for (int i = 0; i < 4; i++) {
		clips[i] = clipped_region_get_default();
	}
	int inner_radius = positive_or_zero(radius - bw);
	if (inner_radius > 0) {
		clips[0] = (struct clipped_region){
		    .area = {bw, bw, inner_radius, inner_radius},
		    .corners = corner_radii_new(inner_radius, 0, 0, 0),
		};
		clips[1] = (struct clipped_region){
		    .area = {0, bw, inner_radius, inner_radius},
		    .corners = corner_radii_new(0, inner_radius, 0, 0),
		};
		clips[2] = (struct clipped_region){
		    .area = {0, 0, inner_radius, inner_radius},
		    .corners = corner_radii_new(0, 0, inner_radius, 0),
		};
		clips[3] = (struct clipped_region){
		    .area = {bw, 0, inner_radius, inner_radius},
		    .corners = corner_radii_new(0, 0, 0, inner_radius),
		};
	}
}

void shale_border_rects_place(struct wlr_scene_rect *edges[4], struct wlr_scene_rect *corners[4],
			      struct wlr_box box, int bw, int radius, const float color[4]) {
	/* The edges leave the corners free. */
	int side = radius > 0 ? radius : bw;
	int right = box.x + box.width, bottom = box.y + box.height;
	int inner_width = positive_or_one(box.width - radius * 2);
	int inner_height = positive_or_one(box.height - side * 2);
	const struct wlr_box edge_boxes[4] = {
	    {box.x + radius, box.y, inner_width, bw},
	    {box.x + radius, bottom - bw, inner_width, bw},
	    {box.x, box.y + side, bw, inner_height},
	    {right - bw, box.y + side, bw, inner_height},
	};
	struct fx_corner_radii radii[4];
	struct clipped_region clips[4];
	corner_clips(radius, bw, radii, clips);
	const int corner_x[4] = {box.x, right - radius, right - radius, box.x};
	const int corner_y[4] = {box.y, box.y, bottom - radius, bottom - radius};
	for (int i = 0; i < 4; i++) {
		wlr_scene_rect_set_color(edges[i], color);
		wlr_scene_node_set_position(&edges[i]->node, edge_boxes[i].x, edge_boxes[i].y);
		wlr_scene_rect_set_size(edges[i], edge_boxes[i].width, edge_boxes[i].height);
		wlr_scene_rect_set_color(corners[i], color);
		wlr_scene_rect_set_size(corners[i], radius, radius);
		wlr_scene_rect_set_corner_radii(corners[i], radii[i]);
		wlr_scene_rect_set_clipped_region(corners[i], clips[i]);
		wlr_scene_node_set_position(&corners[i]->node, corner_x[i], corner_y[i]);
	}
}
/* NOLINTEND(bugprone-easily-swappable-parameters) */

void shale_border_update_box(struct shale_toplevel *toplevel, struct wlr_box r, bool focused,
			     bool urgent, bool hide) {
	struct shale_server *server = toplevel->server;
	float color[4];
	const char *color_key = "normal_border_color";
	if (urgent) {
		color_key = "urgent_border_color";
	}
	if (focused) {
		color_key = "focused_border_color";
	}
	struct shale_subspace *d = config_subspace_for_node(server, toplevel->node);
	shale_config_get_color_for_subspace(server, d, color_key, color);
	scene_rect_color_apply_opacity(color, shale_toplevel_render_opacity(toplevel));
	int bw = shale_toplevel_border_width(toplevel);
	hide = hide || bw == 0;

	int content_radius = shale_toplevel_effective_corner_radius(toplevel);
	int radius = content_radius + bw;
	if (radius < 0) {
		radius = 0;
	}
	if (radius > r.width / 2) {
		radius = r.width / 2;
	}
	if (radius > r.height / 2) {
		radius = r.height / 2;
	}

	border_shadow_update(toplevel, d, r, bw, radius);
	border_nodes_create(toplevel, color);
	dim_overlay_update(toplevel, d, r, bw, radius, focused, urgent);

	enum shale_rects_op op = SHALE_RECTS_SHOW;
	if (hide) {
		op = SHALE_RECTS_HIDE;
	}
	shale_border_rects_apply(toplevel->border, toplevel->border_corner, op);
	if (hide) {
		for (int i = 0; i < 4; i++) {
			wlr_scene_rect_set_color(toplevel->border[i], color);
			wlr_scene_rect_set_color(toplevel->border_corner[i], color);
			wlr_scene_rect_set_clipped_region(toplevel->border_corner[i],
							  clipped_region_get_default());
		}
		return;
	}

	/* The scene tree of the window starts at its content. */
	shale_border_rects_place(toplevel->border, toplevel->border_corner,
				 (struct wlr_box){-bw, -bw, r.width, r.height}, bw, radius, color);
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
	case SHALE_RECTS_RAISE:
		wlr_scene_node_raise_to_top(&(*rect)->node);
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
	struct shale_node *n = toplevel->node;
	if (n == NULL) {
		return;
	}
	struct shale_server *server = toplevel->server;
	bool hide = !shale_toplevel_server_decorations(toplevel) ||
		    node_in_borderless_monocle(server, n) || toplevel->state == NODE_FULLSCREEN ||
		    (toplevel->flags & NODE_FLAG_BORDERLESS) != 0;
	struct wlr_box box = shale_toplevel_current_animated_box(toplevel, n->rectangle);
	shale_border_update_box(toplevel, box, focused, (toplevel->flags & NODE_FLAG_URGENT) != 0,
				hide);
}

bool shale_toplevel_is_focused(struct shale_server *server, struct shale_toplevel *toplevel) {
	if (server == NULL || toplevel == NULL) {
		return false;
	}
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
