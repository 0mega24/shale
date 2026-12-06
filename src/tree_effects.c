#include <fnmatch.h>
#include <stdio.h>
#include <string.h>
#include <scenefx/types/fx/clipped_region.h>
#include <wlr/types/wlr_compositor.h>
#include <scenefx/types/wlr_scene.h>

#include "geometry.h"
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

struct shale_desktop *config_desktop_for_node(struct shale_server *server, struct shale_node *n) {
	struct shale_desktop *d = shale_node_owning_desktop(server, n);
	if (d != NULL) {
		return d;
	}
	return shale_focused_desktop(server);
}

static bool node_in_borderless_monocle(struct shale_server *server, struct shale_node *n) {
	/* Floating nodes never inherit monocle border policy from focus. */
	if (n->state == NODE_FLOATING) {
		return false;
	}
	struct shale_desktop *d = config_desktop_for_node(server, n);
	return d != NULL && d->layout == DESKTOP_MONOCLE &&
	       shale_config_get_bool_for_desktop(server, d, "borderless_monocle", true);
}

/* Explicit border rules take precedence over the client's Motif preference.
 * Keep the preference separate from NODE_FLAG_BORDERLESS so an IPC borderless
 * flag remains independently effective and hint changes cannot erase it. */
bool shale_toplevel_server_decorations(struct shale_toplevel *top) {
	if (!top) {
		return false;
	}
	if (!top->xwayland_surface) {
		return true;
	}
	char value[32];
	if (shale_rule_match_option(top->server, top, "border", value, sizeof(value))) {
		if (!strcmp(value, "true") || !strcmp(value, "on") || !strcmp(value, "1")) {
			return true;
		}
		if (!strcmp(value, "false") || !strcmp(value, "off") || !strcmp(value, "0")) {
			return false;
		}
	}
	return !top->xwayland_surface ||
	       !(top->xwayland_surface->decorations & WLR_XWAYLAND_SURFACE_DECORATIONS_NO_BORDER);
}

/* A window without a node (a scratchpad entry) takes the focused desktop's width. */
int shale_toplevel_border_width(struct shale_toplevel *toplevel) {
	if (toplevel == NULL || !shale_toplevel_server_decorations(toplevel)) {
		return 0;
	}
	struct shale_node *n = toplevel->node;
	if (n != NULL && (node_in_borderless_monocle(toplevel->server, n) ||
			  n->state == NODE_FULLSCREEN || (n->flags & NODE_FLAG_BORDERLESS) != 0)) {
		return 0;
	}
	struct shale_desktop *d = config_desktop_for_node(toplevel->server, n);
	int bw =
	    shale_config_get_int_for_desktop(toplevel->server, d, "border_width", BORDER_WIDTH);
	return positive_or_zero(bw);
}

double shale_node_effective_opacity(struct shale_server *server, struct shale_node *n) {
	if (server == NULL || n == NULL) {
		return 1.0;
	}
	struct shale_desktop *d = config_desktop_for_node(server, n);
	if (!shale_config_get_bool_for_desktop(server, d, "opacity.enabled", true)) {
		return 1.0;
	}
	if (n->opacity_override) {
		return clamp_opacity(n->opacity);
	}
	return clamp_opacity(
	    shale_config_get_double_for_desktop(server, d, "opacity.default", 1.0));
}

int shale_node_effective_corner_radius(struct shale_server *server, struct shale_node *n) {
	if (server == NULL || n == NULL) {
		return 0;
	}
	if (node_in_borderless_monocle(server, n) || n->state == NODE_FULLSCREEN) {
		return 0;
	}
	if (n->corner_radius_override) {
		return positive_or_zero(n->corner_radius);
	}
	struct shale_desktop *d = config_desktop_for_node(server, n);
	int radius = shale_config_get_int_for_desktop(server, d, "corner.radius", 0);
	return positive_or_zero(radius);
}

bool shale_node_blur_excluded(struct shale_server *server, struct shale_node *n) {
	if (server == NULL || n == NULL) {
		return false;
	}
	struct shale_desktop *d = config_desktop_for_node(server, n);
	if (!shale_config_get_bool_for_desktop(server, d, "blur.enabled", false)) {
		return false;
	}
	if (!n->blur) {
		return false;
	}
	const char *exclude = shale_config_get_for_desktop(server, d, "blur.exclude");
	if (exclude == NULL || exclude[0] == '\0' || n->client == NULL) {
		return false;
	}
	char buf[256];
	snprintf(buf, sizeof(buf), "%s", exclude);
	for (char *tok = strtok(buf, ", \t"); tok != NULL; tok = strtok(NULL, ", \t")) {
		char *value = strchr(tok, '=');
		const char *subject = shale_toplevel_app_id(n->client);
		if (value != NULL) {
			*value++ = '\0';
			if (strcmp(tok, "app_id") == 0 || strcmp(tok, "class") == 0) {
				subject = shale_toplevel_app_id(n->client);
			} else if (strcmp(tok, "instance") == 0) {
				subject = shale_toplevel_instance(n->client);
			} else if (strcmp(tok, "title") == 0) {
				subject = shale_toplevel_title(n->client);
			} else {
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

bool shale_node_effective_blur(struct shale_server *server, struct shale_node *n) {
	if (server == NULL || n == NULL) {
		return false;
	}
	struct shale_desktop *d = config_desktop_for_node(server, n);
	if (!shale_config_get_bool_for_desktop(server, d, "blur.enabled", false)) {
		return false;
	}
	if (!n->blur) {
		return false;
	}
	return !shale_node_blur_excluded(server, n);
}

static bool shale_node_effective_blur_xray(struct shale_server *server, struct shale_node *n) {
	if (server == NULL || n == NULL) {
		return false;
	}
	if (n->blur_xray_override) {
		return n->blur_xray;
	}
	struct shale_desktop *d = config_desktop_for_node(server, n);
	return shale_config_get_bool_for_desktop(server, d, "blur.xray", false);
}

static bool shale_node_effective_blur_ignore_transparent(struct shale_server *server,
							 struct shale_node *n) {
	if (server == NULL || n == NULL) {
		return false;
	}
	if (n->blur_ignore_transparent_override) {
		return n->blur_ignore_transparent;
	}
	struct shale_desktop *d = config_desktop_for_node(server, n);
	return shale_config_get_bool_for_desktop(server, d, "blur.ignore_transparent", false);
}

static double shale_node_effective_dim_inactive(struct shale_server *server, struct shale_node *n) {
	if (server == NULL || n == NULL) {
		return 0.0;
	}
	if (n->dim_inactive_override) {
		return clamp_opacity(n->dim_inactive);
	}
	struct shale_desktop *d = config_desktop_for_node(server, n);
	return clamp_opacity(
	    shale_config_get_double_for_desktop(server, d, "dim_inactive.default", 0.0));
}

static struct shale_desktop *config_desktop_for_toplevel(struct shale_toplevel *toplevel) {
	if (toplevel == NULL) {
		return NULL;
	}
	if (toplevel->node != NULL) {
		return config_desktop_for_node(toplevel->server, toplevel->node);
	}
	return shale_focused_desktop(toplevel->server);
}

double shale_toplevel_effective_opacity(struct shale_toplevel *toplevel) {
	if (toplevel == NULL) {
		return 1.0;
	}
	if (toplevel->node != NULL) {
		return shale_node_effective_opacity(toplevel->server, toplevel->node);
	}
	struct shale_desktop *d = config_desktop_for_toplevel(toplevel);
	if (!shale_config_get_bool_for_desktop(toplevel->server, d, "opacity.enabled", true)) {
		return 1.0;
	}
	if (toplevel->opacity_override) {
		return clamp_opacity(toplevel->opacity);
	}
	return clamp_opacity(
	    shale_config_get_double_for_desktop(toplevel->server, d, "opacity.default", 1.0));
}

int shale_toplevel_effective_corner_radius(struct shale_toplevel *toplevel) {
	if (toplevel == NULL) {
		return 0;
	}
	if (toplevel->node != NULL) {
		return shale_node_effective_corner_radius(toplevel->server, toplevel->node);
	}
	if (toplevel->corner_radius_override) {
		return positive_or_zero(toplevel->corner_radius);
	}
	struct shale_desktop *d = config_desktop_for_toplevel(toplevel);
	int radius = shale_config_get_int_for_desktop(toplevel->server, d, "corner.radius", 0);
	return positive_or_zero(radius);
}

bool shale_toplevel_effective_blur(struct shale_toplevel *toplevel) {
	if (toplevel == NULL) {
		return false;
	}
	if (toplevel->node != NULL) {
		return shale_node_effective_blur(toplevel->server, toplevel->node);
	}
	struct shale_desktop *d = config_desktop_for_toplevel(toplevel);
	return shale_config_get_bool_for_desktop(toplevel->server, d, "blur.enabled", false) &&
	       toplevel->blur_override;
}

bool shale_toplevel_effective_blur_xray(struct shale_toplevel *toplevel) {
	if (toplevel == NULL) {
		return false;
	}
	if (toplevel->node != NULL) {
		return shale_node_effective_blur_xray(toplevel->server, toplevel->node);
	}
	if (toplevel->blur_xray_override) {
		return toplevel->blur_xray;
	}
	struct shale_desktop *d = config_desktop_for_toplevel(toplevel);
	return shale_config_get_bool_for_desktop(toplevel->server, d, "blur.xray", false);
}

bool shale_toplevel_effective_blur_ignore_transparent(struct shale_toplevel *toplevel) {
	if (toplevel == NULL) {
		return false;
	}
	if (toplevel->node != NULL) {
		return shale_node_effective_blur_ignore_transparent(toplevel->server,
								    toplevel->node);
	}
	if (toplevel->blur_ignore_transparent_override) {
		return toplevel->blur_ignore_transparent;
	}
	struct shale_desktop *d = config_desktop_for_toplevel(toplevel);
	return shale_config_get_bool_for_desktop(toplevel->server, d, "blur.ignore_transparent",
						 false);
}

static double shale_toplevel_effective_dim_inactive(struct shale_toplevel *toplevel) {
	if (toplevel == NULL) {
		return 0.0;
	}
	if (toplevel->node != NULL) {
		return shale_node_effective_dim_inactive(toplevel->server, toplevel->node);
	}
	if (toplevel->dim_inactive_override) {
		return clamp_opacity(toplevel->dim_inactive);
	}
	struct shale_desktop *d = config_desktop_for_toplevel(toplevel);
	return clamp_opacity(
	    shale_config_get_double_for_desktop(toplevel->server, d, "dim_inactive.default", 0.0));
}

bool shale_toplevel_effective_shadow(struct shale_toplevel *toplevel) {
	if (toplevel == NULL) {
		return false;
	}
	if (toplevel->node != NULL && toplevel->node->state == NODE_FULLSCREEN) {
		return false;
	}
	struct shale_desktop *d = config_desktop_for_toplevel(toplevel);
	return shale_config_get_bool_for_desktop(toplevel->server, d, "shadow.enabled", false);
}

static int clamp_duration(int duration) { return positive_or_zero(duration); }

struct shale_animation_effect shale_node_effective_animation(struct shale_server *server,
							     struct shale_node *n) {
	struct shale_animation_effect animation = {0};
	if (server == NULL || n == NULL) {
		return animation;
	}
	struct shale_desktop *d = config_desktop_for_node(server, n);
	animation.window_open =
	    clamp_duration(shale_config_get_int_for_desktop(server, d, "animation.window_open", 0));
	animation.window_close = clamp_duration(
	    shale_config_get_int_for_desktop(server, d, "animation.window_close", 0));
	animation.move =
	    clamp_duration(shale_config_get_int_for_desktop(server, d, "animation.move", 0));
	animation.resize =
	    clamp_duration(shale_config_get_int_for_desktop(server, d, "animation.resize", 0));
	animation.workspace =
	    clamp_duration(shale_config_get_int_for_desktop(server, d, "animation.workspace", 0));
	return animation;
}

/* Parts of shale_border_update_box(); it alone passes bw and radius, in this order. */
/* NOLINTBEGIN(bugprone-easily-swappable-parameters) */
static void border_shadow_update(struct shale_toplevel *toplevel, struct shale_desktop *d,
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
		float shadow_blur_sigma = (float)shale_config_get_double_for_desktop(
		    server, d, "shadow.blur_sigma", 20.0);
		if (shadow_blur_sigma < 0.0f) {
			shadow_blur_sigma = 0.0f;
		}
		int shadow_offset_x =
		    shale_config_get_int_for_desktop(server, d, "shadow.offset_x", 0);
		int shadow_offset_y =
		    shale_config_get_int_for_desktop(server, d, "shadow.offset_y", 0);
		float shadow_color[4];
		shale_config_get_color_for_desktop(server, d, "shadow.color", shadow_color);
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
			wlr_scene_node_lower_to_bottom(&toplevel->border[i]->node);
			toplevel->border_corner[i] =
			    wlr_scene_rect_create(toplevel->scene_tree, 0, 0, color);
			toplevel->border_corner[i]->node.data = toplevel;
			toplevel->border_corner[i]->accepts_input = false;
			wlr_scene_node_lower_to_bottom(&toplevel->border_corner[i]->node);
		}
	}
}

static void dim_overlay_update(struct shale_toplevel *toplevel, struct shale_desktop *d,
			       struct wlr_box r, int bw, int radius, bool focused, bool urgent) {
	struct shale_server *server = toplevel->server;
	if (toplevel->dim_overlay == NULL) {
		float transparent[4] = {0.0f, 0.0f, 0.0f, 0.0f};
		toplevel->dim_overlay =
		    wlr_scene_rect_create(toplevel->scene_tree, 0, 0, transparent);
		toplevel->dim_overlay->node.data = toplevel;
		toplevel->dim_overlay->accepts_input = false;
	}
	{
		const char *dim_color_key = "dim_inactive.unfocused_color";
		if (urgent) {
			dim_color_key = "dim_inactive.urgent_color";
		}
		float dim_color[4];
		shale_config_get_color_for_desktop(server, d, dim_color_key, dim_color);
		double dim_alpha = focused ? 0.0 : shale_toplevel_effective_dim_inactive(toplevel);
		dim_color[3] = (float)(dim_color[3] * dim_alpha);
		wlr_scene_rect_set_color(toplevel->dim_overlay, dim_color);
		wlr_scene_rect_set_size(toplevel->dim_overlay, r.width, r.height);
		wlr_scene_rect_set_corner_radii(toplevel->dim_overlay, corner_radii_all(radius));
		wlr_scene_node_set_position(&toplevel->dim_overlay->node, -bw, -bw);
		wlr_scene_node_raise_to_top(&toplevel->dim_overlay->node);
	}
}

static void border_edges_place(struct shale_toplevel *toplevel, struct wlr_box r, int bw,
			       int radius, const float color[4]) {
	int horizontal_x = r.x;
	int horizontal_w = r.width;
	int vertical_y = r.y + bw;
	int vertical_h = r.height - bw * 2;
	if (radius > 0) {
		horizontal_x = r.x + radius;
		horizontal_w = r.width - radius * 2;
		vertical_y = r.y + radius;
		vertical_h = r.height - radius * 2;
	}
	if (horizontal_w < 1) {
		horizontal_w = 1;
	}
	if (vertical_h < 1) {
		vertical_h = 1;
	}
	int content_x = r.x + bw;
	int content_y = r.y + bw;

	wlr_scene_rect_set_size(toplevel->border[0], horizontal_w, bw);
	wlr_scene_node_set_position(&toplevel->border[0]->node, horizontal_x - content_x,
				    r.y - content_y);

	wlr_scene_rect_set_size(toplevel->border[1], horizontal_w, bw);
	wlr_scene_node_set_position(&toplevel->border[1]->node, horizontal_x - content_x,
				    r.y + r.height - bw - content_y);

	wlr_scene_rect_set_size(toplevel->border[2], bw, vertical_h);
	wlr_scene_node_set_position(&toplevel->border[2]->node, r.x - content_x,
				    vertical_y - content_y);

	wlr_scene_rect_set_size(toplevel->border[3], bw, vertical_h);
	wlr_scene_node_set_position(&toplevel->border[3]->node, r.x + r.width - bw - content_x,
				    vertical_y - content_y);

	for (int i = 0; i < 4; i++) {
		wlr_scene_rect_set_color(toplevel->border[i], color);
	}
}

static void border_corners_place(struct shale_toplevel *toplevel, struct wlr_box r, int bw,
				 int radius, const float color[4]) {
	int content_x = r.x + bw;
	int content_y = r.y + bw;
	struct fx_corner_radii radii[4] = {
	    corner_radii_new(radius, 0, 0, 0),
	    corner_radii_new(0, radius, 0, 0),
	    corner_radii_new(0, 0, radius, 0),
	    corner_radii_new(0, 0, 0, radius),
	};
	struct clipped_region clips[4] = {
	    clipped_region_get_default(),
	    clipped_region_get_default(),
	    clipped_region_get_default(),
	    clipped_region_get_default(),
	};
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
	int corner_x[4] = {
	    r.x - content_x,
	    r.x + r.width - radius - content_x,
	    r.x + r.width - radius - content_x,
	    r.x - content_x,
	};
	int corner_y[4] = {
	    r.y - content_y,
	    r.y - content_y,
	    r.y + r.height - radius - content_y,
	    r.y + r.height - radius - content_y,
	};
	bool show_corner = radius > 0;
	for (int i = 0; i < 4; i++) {
		wlr_scene_node_set_enabled(&toplevel->border_corner[i]->node, show_corner);
		wlr_scene_rect_set_color(toplevel->border_corner[i], color);
		int corner_size = positive_or_one(radius);
		wlr_scene_rect_set_size(toplevel->border_corner[i], corner_size, corner_size);
		wlr_scene_rect_set_corner_radii(toplevel->border_corner[i], radii[i]);
		wlr_scene_rect_set_clipped_region(toplevel->border_corner[i], clips[i]);
		wlr_scene_node_set_position(&toplevel->border_corner[i]->node, corner_x[i],
					    corner_y[i]);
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
	struct shale_desktop *d = config_desktop_for_node(server, toplevel->node);
	shale_config_get_color_for_desktop(server, d, color_key, color);
	scene_rect_color_apply_opacity(color, shale_toplevel_render_opacity(toplevel));
	int bw = shale_toplevel_border_width(toplevel);
	hide = hide || bw == 0;

	int content_radius = shale_toplevel_effective_corner_radius(toplevel);
	if (toplevel->node != NULL) {
		content_radius = shale_node_effective_corner_radius(server, toplevel->node);
	}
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
		shale_corner_update(toplevel);
		schedule_toplevel_frame(toplevel);
		return;
	}

	border_edges_place(toplevel, r, bw, radius, color);
	border_corners_place(toplevel, r, bw, radius, color);
	shale_corner_update(toplevel);
	schedule_toplevel_frame(toplevel);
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

void shale_border_update(struct shale_toplevel *toplevel, bool focused) {
	struct shale_node *n = toplevel->node;
	if (n == NULL) {
		return;
	}
	struct shale_server *server = toplevel->server;
	struct shale_desktop *d = config_desktop_for_node(server, n);
	bool hide = !shale_toplevel_server_decorations(toplevel) ||
		    (d != NULL && d->layout == DESKTOP_MONOCLE &&
		     shale_config_get_bool_for_desktop(server, d, "borderless_monocle", true)) ||
		    n->state == NODE_FULLSCREEN || (n->flags & NODE_FLAG_BORDERLESS) != 0;
	shale_border_update_box(toplevel, n->rectangle, focused, (n->flags & NODE_FLAG_URGENT) != 0,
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
