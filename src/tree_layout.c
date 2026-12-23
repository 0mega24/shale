// SPDX-License-Identifier: BSD-2-Clause
#include <scenefx/types/fx/clipped_region.h>
#include <scenefx/types/wlr_scene.h>

#include "geometry.h"
#include "shale.h"

static void emit_node_geometry_if_changed(struct shale_server *server, struct shale_node *n,
					  struct wlr_box old_rect, struct wlr_box new_rect) {
	if (n->client == NULL || wlr_box_equal(&old_rect, &new_rect)) {
		return;
	}
	struct shale_event e = shale_node_event(server, EVENT_NODE_GEOMETRY, n);
	e.geometry = new_rect;
	shale_ipc_emit(server, &e);
}

enum {
	LAYOUT_EDGE_LEFT = 1 << 0,
	LAYOUT_EDGE_RIGHT = 1 << 1,
	LAYOUT_EDGE_TOP = 1 << 2,
	LAYOUT_EDGE_BOTTOM = 1 << 3,
	LAYOUT_EDGES_ALL = (1 << 4) - 1,
};

/* With find, only calculates the box of that leaf. */
struct leaf_search {
	const struct shale_node *leaf;
	struct wlr_box box;
};

static void apply_layout_edges(struct shale_server *server, struct shale_node *n,
			       struct wlr_box rect, unsigned edges, struct leaf_search *find) {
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
		if (find != NULL) {
			if (n == find->leaf) {
				find->box = inset;
			}
			return;
		}
		struct wlr_box old_rect = n->rectangle;
		n->rectangle = inset;
		emit_node_geometry_if_changed(server, n, old_rect, inset);
		shale_toplevel_apply_outer_box(n->client, inset);
		return;
	}

	if (find == NULL) {
		n->rectangle = rect;
	}
	bool first_has_space = shale_node_has_space(n->first_child);
	if (!first_has_space || !shale_node_has_space(n->second_child)) {
		apply_layout_edges(server, first_has_space ? n->first_child : n->second_child, rect,
				   edges, find);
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
	apply_layout_edges(server, n->first_child, first_rect, first_edges, find);
	apply_layout_edges(server, n->second_child, second_rect, second_edges, find);
}

void shale_apply_layout(struct shale_server *server, struct shale_node *n, struct wlr_box rect) {
	apply_layout_edges(server, n, rect, LAYOUT_EDGES_ALL, NULL);
}

struct relayout_ctx {
	struct shale_server *server;
	struct shale_desktop *d;
};

static struct wlr_box monocle_box(struct shale_server *server, struct shale_desktop *d) {
	int gap = 0;
	if (!shale_config_get_bool_for_desktop(server, d, "gapless_monocle", true)) {
		gap = shale_config_get_int_for_desktop(server, d, "window_gap", 0);
	}
	struct wlr_box rect = shale_desktop_layout_rect(d);
	int w = positive_or_one(rect.width - gap * 2);
	int h = positive_or_one(rect.height - gap * 2);
	return (struct wlr_box){rect.x + gap, rect.y + gap, w, h};
}

struct wlr_box shale_layout_box_of(struct shale_server *server, struct shale_desktop *d,
				   const struct shale_node *leaf) {
	if (d->layout == DESKTOP_MONOCLE) {
		return monocle_box(server, d);
	}
	struct leaf_search find = {.leaf = leaf};
	apply_layout_edges(server, d->root, shale_desktop_layout_rect(d), LAYOUT_EDGES_ALL, &find);
	return find.box;
}

static void monocle_leaf(struct shale_node *n, void *data) {
	struct relayout_ctx *ctx = data;
	struct shale_server *server = ctx->server;
	struct wlr_box inset = monocle_box(server, ctx->d);
	struct wlr_box old_rect = n->rectangle;
	n->rectangle = inset;
	emit_node_geometry_if_changed(server, n, old_rect, inset);
	shale_toplevel_apply_outer_box(n->client, inset);
}

void shale_feedback_draw(struct shale_server *server, struct shale_desktop *d,
			 struct shale_feedback *feedback, struct wlr_box box) {
	box.width = positive_or_one(box.width);
	box.height = positive_or_one(box.height);

	float outline_color[4];
	shale_config_get_color_for_desktop(server, d, "presel_feedback_color", outline_color);
	double opacity = desktop_effective_opacity(server, d);
	scene_rect_color_apply_opacity(outline_color, opacity);
	double fill_alpha =
	    shale_config_get_double_for_desktop(server, d, "presel_feedback_fill_alpha", 0.12);
	float fill_color[4] = {
	    outline_color[0] * (float)fill_alpha,
	    outline_color[1] * (float)fill_alpha,
	    outline_color[2] * (float)fill_alpha,
	    (float)(fill_alpha * opacity),
	};

	int half = positive_or_one((box.width < box.height ? box.width : box.height) / 2);
	/* A preselection stays visible when windows have no border. */
	int bw = shale_desktop_border_width(server, d);
	bw = clamp_int(bw > 0 ? bw : BORDER_WIDTH, 1, half);
	int radius =
	    clamp_int(shale_config_get_int_for_desktop(server, d, "corner.radius", 0), 0, half);

	if (feedback->fill == NULL) {
		struct wlr_scene_tree *layer = shale_fx_layer(server, SHALE_FX_UI);
		feedback->fill = wlr_scene_rect_create(layer, 0, 0, fill_color);
		feedback->fill->accepts_input = false;
		for (int i = 0; i < 4; i++) {
			feedback->edge[i] = wlr_scene_rect_create(layer, 0, 0, outline_color);
			feedback->edge[i]->accepts_input = false;
			feedback->corner[i] = wlr_scene_rect_create(layer, 0, 0, outline_color);
			feedback->corner[i]->accepts_input = false;
		}
	}
	wlr_scene_rect_set_color(feedback->fill, fill_color);
	wlr_scene_rect_set_size(feedback->fill, box.width, box.height);
	wlr_scene_rect_set_corner_radius(feedback->fill, radius);
	wlr_scene_node_set_position(&feedback->fill->node, box.x, box.y);
	shale_border_rects_place(feedback->edge, feedback->corner, box, bw, radius, outline_color);
	bool shown = shale_desktop_shown(d);
	shale_feedback_apply(feedback, shown ? SHALE_RECTS_SHOW : SHALE_RECTS_HIDE);
	shale_feedback_apply(feedback, SHALE_RECTS_RAISE);
}

static void update_queued_feedback(struct shale_server *server, struct shale_desktop *d,
				   struct shale_node *n) {
	if (!n->accepts_next_client || n->client != NULL || server->scene == NULL) {
		shale_feedback_apply(&n->queued, SHALE_RECTS_DESTROY);
		return;
	}
	shale_feedback_draw(server, d, &n->queued, n->rectangle);
}

static void feedback_apply_leaf(struct shale_node *n, void *data) {
	enum shale_rects_op op = *(enum shale_rects_op *)data;
	shale_feedback_apply(&n->queued, op);
	if (n->presel != NULL) {
		shale_feedback_apply(&n->presel->feedback, op);
	}
}

static void raise_all_feedback(struct shale_server *server) {
	enum shale_rects_op op = SHALE_RECTS_RAISE;
	for (struct shale_monitor *m = server->mon_head; m != NULL; m = m->next) {
		for (struct shale_desktop *d = m->desk_head; d != NULL; d = d->next) {
			shale_tree_for_each_leaf(d->root, feedback_apply_leaf, &op);
		}
	}
}

void shale_desktop_feedback_set_visible(struct shale_desktop *d, bool visible) {
	if (d == NULL || d->root == NULL) {
		return;
	}
	enum shale_rects_op op = visible ? SHALE_RECTS_SHOW : SHALE_RECTS_HIDE;
	shale_tree_for_each_leaf(d->root, feedback_apply_leaf, &op);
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

/* The windows from the bottom to the top. One can come more than once: the last place counts. */
struct pile_item {
	struct wlr_scene_node *node;
	struct wlr_scene_tree *layer;
};

static void pile_add(struct wl_array *pile, struct shale_toplevel *toplevel,
		     struct wlr_scene_tree *layer) {
	struct pile_item *item = wl_array_add(pile, sizeof(*item));
	if (item != NULL) {
		*item = (struct pile_item){&toplevel->scene_tree->node, layer};
	}
}

/* Each move redraws a window, so one in its place does not move. */
static void pile_settle(struct wl_array *pile) {
	struct pile_item *items = pile->data;
	size_t count = pile->size / sizeof(*items);
	/* First the windows that change their layer. They come in at the bottom: on top, all the
	 * others would have to pass them. */
	for (size_t i = 0; i < count; i++) {
		for (size_t j = i + 1; j < count; j++) {
			if (items[j].node == items[i].node) {
				items[i].layer = NULL;
			}
		}
		if (items[i].layer != NULL && items[i].node->parent != items[i].layer) {
			wlr_scene_node_reparent(items[i].node, items[i].layer);
			wlr_scene_node_lower_to_bottom(items[i].node);
		}
	}
	/* Then from the top down. */
	for (size_t i = count; i-- > 0;) {
		struct wlr_scene_node *above = NULL;
		for (size_t j = i + 1; j < count && above == NULL; j++) {
			if (items[j].layer == items[i].layer) {
				above = items[j].node;
			}
		}
		if (items[i].layer == NULL) {
			continue;
		}
		if (above != NULL) {
			wlr_scene_node_place_below(items[i].node, above);
		} else {
			wlr_scene_node_raise_to_top(items[i].node);
		}
	}
}

/* Returns the layer of the window. */
static struct wlr_scene_tree *raise_toplevel(struct wl_array *pile,
					     struct shale_toplevel *toplevel) {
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
	struct wlr_scene_tree *tree = shale_fx_layer(server, fx_layer);
	pile_add(pile, toplevel, tree);
	return tree;
}

static void raise_tiled(struct wl_array *pile, struct shale_node *n, enum shale_layer layer) {
	if (n->client != NULL && n->client->scene_tree != NULL && n->layer == layer &&
	    n->state != NODE_FLOATING && n->client->scene_tree->node.enabled) {
		raise_toplevel(pile, n->client);
	}
}

static void restack_desktop(struct wl_array *pile, struct shale_desktop *d,
			    enum shale_layer layer) {
	struct shale_node *monocle_focus = NULL;
	if (d->layout == DESKTOP_MONOCLE) {
		monocle_focus = d->focus;
	}
	for (struct shale_node *n = shale_first_extrema(d->root); n != NULL;
	     n = shale_next_leaf(n, d->root)) {
		if (n != monocle_focus) {
			raise_tiled(pile, n, layer);
		}
	}
	if (monocle_focus != NULL) {
		raise_tiled(pile, monocle_focus, layer);
	}
}

static void restack_tiled(struct shale_server *server, struct wl_array *pile,
			  enum shale_layer layer) {
	for (struct shale_monitor *m = server->mon_head; m != NULL; m = m->next) {
		for (struct shale_desktop *d = m->desk_head; d != NULL; d = d->next) {
			if (shale_desktop_shown(d)) {
				restack_desktop(pile, d, layer);
			}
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

bool shale_toplevel_in_family_of(struct shale_toplevel *toplevel, struct shale_toplevel *top) {
	if (toplevel == NULL) {
		return false;
	}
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
	struct shale_desktop *d = shale_toplevel_desktop(toplevel);
	struct shale_floating_entry *entry;
	wl_list_for_each_reverse(entry, &server->floating.entries, link) {
		struct shale_toplevel *top = entry->toplevel;
		/* It covers the whole screen, also the desktops beside its own. */
		bool here = entry->desktop == d || (d != NULL && shale_desktop_shown(d) &&
						    shale_desktop_shown(entry->desktop) &&
						    entry->desktop->monitor == d->monitor);
		if (!here || top->node == NULL || top->node->state != NODE_FULLSCREEN ||
		    (top->node->flags & NODE_FLAG_HIDDEN)) {
			continue;
		}
		return shale_toplevel_in_family_of(toplevel, top) ? NULL : top;
	}
	return NULL;
}

static void raise_transient_children(struct wl_array *pile, struct wlr_scene_tree *layer,
				     struct shale_toplevel *parent, unsigned depth) {
	if (depth >= 64) {
		return;
	}
	struct shale_floating_entry *entry;
	wl_list_for_each(entry, &parent->server->floating.entries, link) {
		struct shale_toplevel *child = entry->toplevel;
		/* A scratchpad window has no node: it is above each layer. */
		if (child == parent || !child->node || !child->scene_tree ||
		    !child->scene_tree->node.enabled ||
		    (parent->node && child->node->layer != parent->node->layer) ||
		    !transient_child_of(child, parent)) {
			continue;
		}
		/* Keep transient palettes above their parent, including a
		 * fullscreen parent, while preserving the MRU order of
		 * unrelated window families. */
		pile_add(pile, child, layer);
		raise_transient_children(pile, layer, child, depth + 1);
	}
}

static void restack_floating(struct shale_server *server, struct wl_array *pile,
			     enum shale_layer layer) {
	struct shale_floating_entry *entry;
	wl_list_for_each(entry, &server->floating.entries, link) {
		struct shale_toplevel *toplevel = entry->toplevel;
		if (toplevel->node != NULL && toplevel->scene_tree != NULL &&
		    toplevel->node->layer == layer && toplevel->scene_tree->node.enabled) {
			struct wlr_scene_tree *tree = raise_toplevel(pile, toplevel);
			raise_transient_children(pile, tree, toplevel, 0);
		}
	}
}

static void raise_fullscreen_toplevels(struct shale_server *server, struct wl_array *pile) {
	struct shale_floating_entry *entry;
	wl_list_for_each(entry, &server->floating.entries, link) {
		struct shale_toplevel *toplevel = entry->toplevel;
		if (toplevel->node != NULL && toplevel->node->state == NODE_FULLSCREEN &&
		    toplevel->scene_tree != NULL && toplevel->scene_tree->node.enabled) {
			struct wlr_scene_tree *tree = raise_toplevel(pile, toplevel);
			raise_transient_children(pile, tree, toplevel, 0);
		}
	}
}

void shale_scene_restack(struct shale_server *server) {
	/* The end of the turn looks at the stacks. The order can change without the focus: a
	 * request waits behind a launcher. */
	shale_events_mark(server, 0);
	struct wl_array pile;
	wl_array_init(&pile);
	restack_tiled(server, &pile, LAYER_BELOW);
	restack_tiled(server, &pile, LAYER_NORMAL);
	restack_tiled(server, &pile, LAYER_ABOVE);
	restack_floating(server, &pile, LAYER_BELOW);
	restack_floating(server, &pile, LAYER_NORMAL);
	restack_floating(server, &pile, LAYER_ABOVE);
	struct shale_scratchpad_entry *scratch;
	wl_list_for_each(scratch, &server->scratchpad.entries, link) {
		if (scratch->toplevel->scene_tree != NULL &&
		    scratch->toplevel->scene_tree->node.enabled) {
			raise_toplevel(&pile, scratch->toplevel);
		}
	}
	struct shale_toplevel *front = server->scratchpad.last_shown;
	if (front != NULL && front->scene_tree != NULL && front->scene_tree->node.enabled) {
		raise_transient_children(&pile, raise_toplevel(&pile, front), front, 0);
	}
	raise_fullscreen_toplevels(server, &pile);
	pile_settle(&pile);
	wl_array_release(&pile);
	raise_all_feedback(server);
	shale_session_lock_restack(server);
	shale_xwayland_restack(server);
}

static void relayout_desktop(struct shale_server *server, struct shale_desktop *d) {
	if (d->root == NULL) {
		return;
	}
	struct relayout_ctx ctx = {server, d};
	if (d->layout == DESKTOP_MONOCLE) {
		shale_tree_for_each_leaf(d->root, monocle_leaf, &ctx);
	} else {
		shale_apply_layout(server, d->root, shale_desktop_layout_rect(d));
	}
	update_borders(server, d);
}

void shale_tree_relayout_monitor(struct shale_server *server, struct shale_monitor *m) {
	if (m == NULL || m->desk == NULL) {
		return;
	}
	shale_placement_share(server, m);
	for (struct shale_desktop *d = m->desk_head; d != NULL; d = d->next) {
		if (shale_desktop_shown(d)) {
			relayout_desktop(server, d);
		}
	}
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
