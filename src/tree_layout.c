// SPDX-License-Identifier: BSD-2-Clause
#include <scenefx/types/fx/clipped_region.h>
#include <scenefx/types/wlr_scene.h>

#include "geometry.h"
#include "shale.h"

void destroy_queued_feedback(struct shale_node *n) {
	if (n == NULL) {
		return;
	}
	if (n->queued_fill != NULL) {
		wlr_scene_node_destroy(&n->queued_fill->node);
		n->queued_fill = NULL;
	}
	shale_border_rects_apply(n->queued_border, n->queued_border_corner, SHALE_RECTS_DESTROY);
}

/* Each corner rect rounds its outer arc and clips the inner arc so the border stays bw wide. */
void shale_corner_clips(int radius, int bw, struct fx_corner_radii radii[4],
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

void update_feedback_corner_nodes(struct wlr_scene_rect *corner[4], const struct wlr_box *r,
				  int radius, int bw, const float color[4]) {
	if (radius <= 0) {
		for (int i = 0; i < 4; i++) {
			if (corner[i] != NULL) {
				wlr_scene_node_set_enabled(&corner[i]->node, false);
			}
		}
		return;
	}
	struct fx_corner_radii radii[4];
	struct clipped_region clips[4];
	shale_corner_clips(radius, bw, radii, clips);
	int x[4] = {r->x, r->x + r->width - radius, r->x + r->width - radius, r->x};
	int y[4] = {r->y, r->y, r->y + r->height - radius, r->y + r->height - radius};
	for (int i = 0; i < 4; i++) {
		wlr_scene_node_set_enabled(&corner[i]->node, true);
		wlr_scene_rect_set_color(corner[i], color);
		wlr_scene_rect_set_size(corner[i], radius, radius);
		wlr_scene_rect_set_corner_radii(corner[i], radii[i]);
		wlr_scene_rect_set_clipped_region(corner[i], clips[i]);
		wlr_scene_node_set_position(&corner[i]->node, x[i], y[i]);
		wlr_scene_node_raise_to_top(&corner[i]->node);
	}
}

static void emit_node_geometry_if_changed(struct shale_server *server, struct shale_node *n,
					  struct wlr_box old_rect, struct wlr_box new_rect) {
	if (n->client == NULL || wlr_box_equal(&old_rect, &new_rect)) {
		return;
	}
	struct shale_desktop *d = config_desktop_for_node(server, n);
	struct shale_event e = {0};
	e.type = EVENT_NODE_GEOMETRY;
	if (d != NULL && d->monitor != NULL) {
		e.monitor_id = d->monitor->id;
	}
	if (d != NULL) {
		e.desktop_id = d->id;
	}
	e.node_id = n->id;
	e.geometry = new_rect;
	shale_ipc_emit(server, &e);
}

enum {
	LAYOUT_EDGE_LEFT = 1 << 0,
	LAYOUT_EDGE_RIGHT = 1 << 1,
	LAYOUT_EDGE_TOP = 1 << 2,
	LAYOUT_EDGE_BOTTOM = 1 << 3,
};

static void apply_layout_edges(struct shale_server *server, struct shale_node *n,
			       struct wlr_box rect, unsigned edges) {
	if (n == NULL) {
		return;
	}

	if (shale_is_leaf(n)) {
		struct shale_desktop *d = config_desktop_for_node(server, n);
		int outer = shale_config_get_int_for_desktop(server, d, "window_gap", 0);
		int inner = shale_config_get_int_for_desktop(server, d, "window_gap_inner", 0);
		int gap_left = inner / 2;
		if (edges & LAYOUT_EDGE_LEFT) {
			gap_left = outer;
		}
		int gap_right = inner / 2;
		if (edges & LAYOUT_EDGE_RIGHT) {
			gap_right = outer;
		}
		int gap_top = inner / 2;
		if (edges & LAYOUT_EDGE_TOP) {
			gap_top = outer;
		}
		int gap_bottom = inner / 2;
		if (edges & LAYOUT_EDGE_BOTTOM) {
			gap_bottom = outer;
		}
		int w = positive_or_one(rect.width - gap_left - gap_right);
		int h = positive_or_one(rect.height - gap_top - gap_bottom);
		struct wlr_box inset = {rect.x + gap_left, rect.y + gap_top, w, h};
		struct wlr_box old_rect = n->rectangle;
		n->rectangle = inset;
		emit_node_geometry_if_changed(server, n, old_rect, inset);
		shale_toplevel_apply_outer_box(n->client, inset);
		return;
	}

	n->rectangle = rect;
	bool first_has_space = shale_node_has_space(n->first_child);
	if (!first_has_space || !shale_node_has_space(n->second_child)) {
		apply_layout_edges(server, first_has_space ? n->first_child : n->second_child, rect,
				   edges);
		return;
	}
	struct wlr_box first_rect, second_rect;
	unsigned first_edges, second_edges;
	struct shale_desktop *d = config_desktop_for_node(server, n);
	if (n->split_type == TYPE_VERTICAL) {
		int min_width = min_layout_width(server, d);
		int fence = (int)(rect.width * n->split_ratio);
		if (rect.width >= min_width * 2) {
			fence = clamp_int(fence, min_width, rect.width - min_width);
		}
		first_rect = (struct wlr_box){rect.x, rect.y, fence, rect.height};
		second_rect =
		    (struct wlr_box){rect.x + fence, rect.y, rect.width - fence, rect.height};
		first_edges = edges & ~LAYOUT_EDGE_RIGHT;
		second_edges = edges & ~LAYOUT_EDGE_LEFT;
	} else {
		int min_height = min_layout_height(server, d);
		int fence = (int)(rect.height * n->split_ratio);
		if (rect.height >= min_height * 2) {
			fence = clamp_int(fence, min_height, rect.height - min_height);
		}
		first_rect = (struct wlr_box){rect.x, rect.y, rect.width, fence};
		second_rect =
		    (struct wlr_box){rect.x, rect.y + fence, rect.width, rect.height - fence};
		first_edges = edges & ~LAYOUT_EDGE_BOTTOM;
		second_edges = edges & ~LAYOUT_EDGE_TOP;
	}
	apply_layout_edges(server, n->first_child, first_rect, first_edges);
	apply_layout_edges(server, n->second_child, second_rect, second_edges);
}

void shale_apply_layout(struct shale_server *server, struct shale_node *n, struct wlr_box rect) {
	apply_layout_edges(server, n, rect,
			   LAYOUT_EDGE_LEFT | LAYOUT_EDGE_RIGHT | LAYOUT_EDGE_TOP |
			       LAYOUT_EDGE_BOTTOM);
}

struct relayout_ctx {
	struct shale_server *server;
	struct shale_desktop *d;
};

static void monocle_leaf(struct shale_node *n, void *data) {
	struct relayout_ctx *ctx = data;
	struct shale_server *server = ctx->server;
	bool gapless = shale_config_get_bool_for_desktop(server, ctx->d, "gapless_monocle", true);
	int gap = 0;
	if (!gapless) {
		gap = shale_config_get_int_for_desktop(server, ctx->d, "window_gap", 0);
	}
	struct wlr_box rect = shale_desktop_layout_rect(ctx->d);
	int w = positive_or_one(rect.width - gap * 2);
	int h = positive_or_one(rect.height - gap * 2);
	struct wlr_box inset = {rect.x + gap, rect.y + gap, w, h};
	struct wlr_box old_rect = n->rectangle;
	n->rectangle = inset;
	emit_node_geometry_if_changed(server, n, old_rect, inset);
	shale_toplevel_apply_outer_box(n->client, inset);
}

int feedback_corner_radius(struct shale_server *server, struct shale_desktop *d,
			   struct shale_isize size) {
	int w = size.width, h = size.height;
	int radius = shale_config_get_int_for_desktop(server, d, "corner.radius", 0);
	if (radius < 0) {
		radius = 0;
	}
	if (radius > w / 2) {
		radius = w / 2;
	}
	if (radius > h / 2) {
		radius = h / 2;
	}
	return radius;
}

static void update_queued_feedback(struct shale_server *server, struct shale_desktop *d,
				   struct shale_node *n) {
	if (n == NULL || !n->accepts_next_client || n->client != NULL || server->scene == NULL) {
		destroy_queued_feedback(n);
		return;
	}
	struct wlr_box r = n->rectangle;
	int w = positive_or_one(r.width);
	int h = positive_or_one(r.height);

	float outline_color[4];
	shale_config_get_color_for_desktop(server, d, "presel_feedback_color", outline_color);
	double feedback_opacity = desktop_effective_opacity(server, d);
	scene_rect_color_apply_opacity(outline_color, feedback_opacity);
	double fill_alpha =
	    shale_config_get_double_for_desktop(server, d, "presel_feedback_fill_alpha", 0.12);
	float fill_color[4] = {
	    outline_color[0] * (float)fill_alpha,
	    outline_color[1] * (float)fill_alpha,
	    outline_color[2] * (float)fill_alpha,
	    (float)(fill_alpha * feedback_opacity),
	};

	int bw = shale_config_get_int_for_desktop(server, d, "border_width", BORDER_WIDTH);
	if (bw <= 0) {
		bw = BORDER_WIDTH;
	}
	if (bw * 2 > w) {
		bw = positive_or_one(w / 2);
	}
	if (bw * 2 > h) {
		int half_h = h / 2;
		if (half_h > 0) {
			bw = half_h;
		}
	}

	if (n->queued_fill == NULL) {
		n->queued_fill =
		    wlr_scene_rect_create(shale_fx_layer(server, SHALE_FX_UI), 0, 0, fill_color);
		n->queued_fill->accepts_input = false;
		for (int i = 0; i < 4; i++) {
			n->queued_border[i] = wlr_scene_rect_create(
			    shale_fx_layer(server, SHALE_FX_UI), 0, 0, outline_color);
			n->queued_border[i]->accepts_input = false;
			n->queued_border_corner[i] = wlr_scene_rect_create(
			    shale_fx_layer(server, SHALE_FX_UI), 0, 0, outline_color);
			n->queued_border_corner[i]->accepts_input = false;
		}
	}

	wlr_scene_rect_set_color(n->queued_fill, fill_color);
	wlr_scene_rect_set_size(n->queued_fill, w, h);
	wlr_scene_node_set_position(&n->queued_fill->node, r.x, r.y);
	wlr_scene_node_raise_to_top(&n->queued_fill->node);

	int radius = feedback_corner_radius(server, d, (struct shale_isize){w, h});
	wlr_scene_rect_set_corner_radius(n->queued_fill, radius);
	int horizontal_x = r.x;
	int horizontal_w = w;
	int vertical_y = r.y + bw;
	int vertical_h = h - bw * 2;
	if (radius > 0) {
		horizontal_x = r.x + radius;
		horizontal_w = w - radius * 2;
		vertical_y = r.y + radius;
		vertical_h = h - radius * 2;
	}
	if (horizontal_w < 1) {
		horizontal_w = 1;
	}
	if (vertical_h < 1) {
		vertical_h = 1;
	}

	wlr_scene_rect_set_color(n->queued_border[0], outline_color);
	wlr_scene_rect_set_size(n->queued_border[0], horizontal_w, bw);
	wlr_scene_node_set_position(&n->queued_border[0]->node, horizontal_x, r.y);
	wlr_scene_rect_set_color(n->queued_border[1], outline_color);
	wlr_scene_rect_set_size(n->queued_border[1], horizontal_w, bw);
	wlr_scene_node_set_position(&n->queued_border[1]->node, horizontal_x, r.y + h - bw);
	wlr_scene_rect_set_color(n->queued_border[2], outline_color);
	wlr_scene_rect_set_size(n->queued_border[2], bw, vertical_h);
	wlr_scene_node_set_position(&n->queued_border[2]->node, r.x, vertical_y);
	wlr_scene_rect_set_color(n->queued_border[3], outline_color);
	wlr_scene_rect_set_size(n->queued_border[3], bw, vertical_h);
	wlr_scene_node_set_position(&n->queued_border[3]->node, r.x + w - bw, vertical_y);
	for (int i = 0; i < 4; i++) {
		wlr_scene_node_set_enabled(&n->queued_border[i]->node,
					   n->queued_fill->node.enabled);
		wlr_scene_node_raise_to_top(&n->queued_border[i]->node);
	}
	update_feedback_corner_nodes(n->queued_border_corner, &r, radius, bw, outline_color);
}

static void raise_leaf_feedback(struct shale_node *n, void *data) {
	(void)data;
	if (n->queued_fill != NULL) {
		wlr_scene_node_raise_to_top(&n->queued_fill->node);
	}
	shale_border_rects_apply(n->queued_border, n->queued_border_corner, SHALE_RECTS_RAISE);
	if (n->presel != NULL) {
		if (n->presel->fill != NULL) {
			wlr_scene_node_raise_to_top(&n->presel->fill->node);
		}
		shale_border_rects_apply(n->presel->border, n->presel->border_corner,
					 SHALE_RECTS_RAISE);
	}
}

static void raise_all_feedback(struct shale_server *server) {
	for (struct shale_monitor *m = server->mon_head; m != NULL; m = m->next) {
		for (struct shale_desktop *d = m->desk_head; d != NULL; d = d->next) {
			shale_tree_for_each_leaf(d->root, raise_leaf_feedback, NULL);
		}
	}
}

static void feedback_set_visible_leaf(struct shale_node *n, void *data) {
	bool visible = *(bool *)data;
	enum shale_rects_op op = SHALE_RECTS_HIDE;
	if (visible) {
		op = SHALE_RECTS_SHOW;
	}
	if (n->queued_fill != NULL) {
		wlr_scene_node_set_enabled(&n->queued_fill->node, visible);
	}
	shale_border_rects_apply(n->queued_border, n->queued_border_corner, op);
	if (n->presel != NULL) {
		if (n->presel->fill != NULL) {
			wlr_scene_node_set_enabled(&n->presel->fill->node, visible);
		}
		shale_border_rects_apply(n->presel->border, n->presel->border_corner, op);
	}
}

void shale_desktop_feedback_set_visible(struct shale_desktop *d, bool visible) {
	if (d == NULL || d->root == NULL) {
		return;
	}
	shale_tree_for_each_leaf(d->root, feedback_set_visible_leaf, &visible);
}

/* A preselection update can free or make the parent and the brother of its leaf, not the leaf. */
static void update_borders(struct shale_server *server, struct shale_desktop *d) {
	for (struct shale_node *n = shale_first_extrema(d->root); n != NULL;
	     n = shale_next_leaf(n, d->root)) {
		update_queued_feedback(server, d, n);
		if (n->client != NULL) {
			shale_border_update(n->client,
					    shale_toplevel_is_focused(server, n->client));
		}
		if (n->presel != NULL) {
			shale_presel_update(server, n);
		}
	}
}

static void raise_toplevel(struct shale_toplevel *toplevel) {
	if (toplevel == NULL || toplevel->scene_tree == NULL) {
		return;
	}
	struct shale_server *server = toplevel->server;
	struct shale_node *n = toplevel->node;
	enum shale_fx_layer fx_layer = SHALE_FX_TILED_NORMAL;
	if (n != NULL && n->state == NODE_FULLSCREEN) {
		fx_layer = SHALE_FX_FULLSCREEN;
	} else if (toplevel->scratchpad_entry != NULL) {
		fx_layer = SHALE_FX_SCRATCHPAD;
	} else {
		bool floating =
		    toplevel->floating_entry != NULL || (n != NULL && n->state == NODE_FLOATING);
		enum shale_layer layer = n != NULL ? n->layer : LAYER_NORMAL;
		if (floating) {
			fx_layer = layer == LAYER_BELOW	  ? SHALE_FX_FLOATING_BELOW
				   : layer == LAYER_ABOVE ? SHALE_FX_FLOATING_ABOVE
							  : SHALE_FX_FLOATING_NORMAL;
		} else {
			fx_layer = layer == LAYER_BELOW	  ? SHALE_FX_TILED_BELOW
				   : layer == LAYER_ABOVE ? SHALE_FX_TILED_ABOVE
							  : SHALE_FX_TILED_NORMAL;
		}
	}
	wlr_scene_node_reparent(&toplevel->scene_tree->node, shale_fx_layer(server, fx_layer));
	wlr_scene_node_raise_to_top(&toplevel->scene_tree->node);
}

static void restack_tiled(struct shale_server *server, enum shale_layer layer) {
	for (struct shale_monitor *m = server->mon_head; m != NULL; m = m->next) {
		struct shale_desktop *d = m->desk;
		if (d == NULL) {
			continue;
		}
		struct shale_node *monocle_focus = NULL;
		if (d->layout == DESKTOP_MONOCLE) {
			monocle_focus = d->focus;
		}
		for (struct shale_node *n = shale_first_extrema(d->root); n != NULL;
		     n = shale_next_leaf(n, d->root)) {
			if (n == monocle_focus) {
				continue;
			}
			if (n->client != NULL && n->client->scene_tree != NULL &&
			    n->layer == layer && n->state != NODE_FLOATING &&
			    n->client->scene_tree->node.enabled) {
				raise_toplevel(n->client);
			}
		}
		if (monocle_focus != NULL && monocle_focus->client != NULL &&
		    monocle_focus->client->scene_tree != NULL && monocle_focus->layer == layer &&
		    monocle_focus->state != NODE_FLOATING &&
		    monocle_focus->client->scene_tree->node.enabled) {
			raise_toplevel(monocle_focus->client);
		}
	}
}

static bool transient_child_of(struct shale_toplevel *child, struct shale_toplevel *parent) {
	if (child->xwayland_surface && parent->xwayland_surface) {
		return child->xwayland_surface->parent == parent->xwayland_surface;
	}
	if (child->xdg_toplevel && parent->xdg_toplevel) {
		return child->xdg_toplevel->parent == parent->xdg_toplevel;
	}
	return false;
}

/* Whether toplevel is top, or a dialog of it, or a dialog of a dialog of it. */
static bool in_family_of(struct shale_toplevel *toplevel, struct shale_toplevel *top) {
	struct wlr_xwayland_surface *x = toplevel->xwayland_surface;
	while (x != NULL && x != top->xwayland_surface) {
		x = x->parent;
	}
	struct wlr_xdg_toplevel *t = toplevel->xdg_toplevel;
	while (t != NULL && t != top->xdg_toplevel) {
		t = t->parent;
	}
	return toplevel == top || x != NULL || t != NULL;
}

struct shale_toplevel *shale_toplevel_covered_by(struct shale_server *server,
						 struct shale_toplevel *toplevel) {
	struct shale_desktop *d = toplevel->floating_entry != NULL
				      ? toplevel->floating_entry->desktop
				      : shale_node_owning_desktop(server, toplevel->node);
	struct shale_floating_entry *entry;
	wl_list_for_each_reverse(entry, &server->floating.entries, link) {
		struct shale_toplevel *top = entry->toplevel;
		if (entry->desktop != d || top->node == NULL ||
		    top->node->state != NODE_FULLSCREEN || (top->node->flags & NODE_FLAG_HIDDEN)) {
			continue;
		}
		return in_family_of(toplevel, top) ? NULL : top;
	}
	return NULL;
}

static void raise_transient_children(struct shale_server *server, struct shale_toplevel *parent,
				     unsigned depth) {
	if (depth >= 64) {
		return;
	}
	struct shale_floating_entry *entry;
	wl_list_for_each(entry, &server->floating.entries, link) {
		struct shale_toplevel *child = entry->toplevel;
		if (child == parent || !child->node || !parent->node || !child->scene_tree ||
		    !child->scene_tree->node.enabled || child->node->layer != parent->node->layer ||
		    !transient_child_of(child, parent)) {
			continue;
		}
		/* Keep transient palettes above their parent, including a
		 * fullscreen parent, while preserving the MRU order of
		 * unrelated window families. */
		wlr_scene_node_reparent(&child->scene_tree->node, parent->scene_tree->node.parent);
		wlr_scene_node_raise_to_top(&child->scene_tree->node);
		raise_transient_children(server, child, depth + 1);
	}
}

static void restack_floating(struct shale_server *server, enum shale_layer layer) {
	struct shale_floating_entry *entry;
	wl_list_for_each(entry, &server->floating.entries, link) {
		struct shale_toplevel *toplevel = entry->toplevel;
		if (toplevel->node != NULL && toplevel->scene_tree != NULL &&
		    toplevel->node->layer == layer && toplevel->scene_tree->node.enabled) {
			raise_toplevel(toplevel);
			raise_transient_children(server, toplevel, 0);
		}
	}
}

static void raise_fullscreen_toplevels(struct shale_server *server) {
	struct shale_floating_entry *entry;
	wl_list_for_each(entry, &server->floating.entries, link) {
		struct shale_toplevel *toplevel = entry->toplevel;
		if (toplevel->node != NULL && toplevel->node->state == NODE_FULLSCREEN &&
		    toplevel->scene_tree != NULL && toplevel->scene_tree->node.enabled) {
			raise_toplevel(toplevel);
			raise_transient_children(server, toplevel, 0);
		}
	}
}

void shale_scene_restack(struct shale_server *server) {
	restack_tiled(server, LAYER_BELOW);
	restack_tiled(server, LAYER_NORMAL);
	restack_tiled(server, LAYER_ABOVE);
	restack_floating(server, LAYER_BELOW);
	restack_floating(server, LAYER_NORMAL);
	restack_floating(server, LAYER_ABOVE);
	struct shale_scratchpad_entry *scratch;
	wl_list_for_each(scratch, &server->scratchpad.entries, link) {
		if (scratch->toplevel->scene_tree != NULL &&
		    scratch->toplevel->scene_tree->node.enabled) {
			raise_toplevel(scratch->toplevel);
		}
	}
	shale_scratchpad_keep_on_top(server);
	raise_fullscreen_toplevels(server);
	raise_all_feedback(server);
	shale_session_lock_restack(server);
	shale_xwayland_restack(server);
}

void shale_tree_relayout_monitor(struct shale_server *server, struct shale_monitor *m) {
	if (m == NULL || m->desk == NULL) {
		return;
	}
	struct shale_desktop *d = m->desk;
	if (d->root == NULL) {
		shale_scene_restack(server);
		return;
	}
	struct relayout_ctx ctx = {server, d};
	if (d->layout == DESKTOP_MONOCLE) {
		shale_tree_for_each_leaf(d->root, monocle_leaf, &ctx);
	} else {
		shale_apply_layout(server, d->root, shale_desktop_layout_rect(d));
	}
	update_borders(server, d);
	shale_scene_restack(server);
}

void shale_tree_relayout(struct shale_server *server) {
	for (struct shale_monitor *m = server->mon_head; m != NULL; m = m->next) {
		shale_tree_relayout_monitor(server, m);
	}
}

void shale_tree_relayout_node(struct shale_server *server, struct shale_node *n) {
	struct shale_desktop *d = shale_node_owning_desktop(server, n);
	shale_tree_relayout_monitor(server, d != NULL ? d->monitor : NULL);
}
