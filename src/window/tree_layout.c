// SPDX-License-Identifier: BSD-2-Clause
#include <scenefx/types/fx/clipped_region.h>
#include <scenefx/types/wlr_scene.h>
#include <wlr/xwayland.h>

#include "base/geometry.h"
#include "shale.h"

struct wlr_box shale_layout_cell(struct shale_server *server, struct shale_subspace *d,
				 struct wlr_box area, struct wlr_box box) {
	int outer = shale_config_get_int_for_subspace(server, d, "window_gap", 0);
	int inner = shale_config_get_int_for_subspace(server, d, "window_gap_inner", 0) / 2;
	if (d->layout == SUBSPACE_MONOCLE) {
		bool gapless =
		    shale_config_get_bool_for_subspace(server, d, "gapless_monocle", true);
		box = area;
		outer = gapless ? 0 : outer;
	}
	int left = box.x == area.x ? outer : inner;
	int top = box.y == area.y ? outer : inner;
	int right = box.x + box.width == area.x + area.width ? outer : inner;
	int bottom = box.y + box.height == area.y + area.height ? outer : inner;
	return (struct wlr_box){box.x + left, box.y + top,
				positive_or_one(box.width - left - right),
				positive_or_one(box.height - top - bottom)};
}

/* A hidden window gets a new box at once. Without a monitor a window keeps the box that it has. */
static void place_leaf(struct shale_server *server, struct shale_subspace *d,
		       struct shale_node *n) {
	const struct shale_core_subspace_place *subspace =
	    &server->model.now.subspaces[shale_id_row(d->core_subspace)];
	const struct shale_core_node_place *cell =
	    &server->model.now.nodes[shale_id_row(n->core_node)];
	struct shale_box place = n->space_of != NULL ? cell->preselection : cell->content;
	struct wlr_box area = {subspace->area.x, subspace->area.y, subspace->area.width,
			       subspace->area.height};
	struct wlr_box box = shale_layout_cell(
	    server, d, area, (struct wlr_box){place.x, place.y, place.width, place.height});
	struct shale_toplevel *toplevel = n->client;
	if (subspace->monitor == 0 && !wlr_box_empty(&n->rectangle)) {
		return;
	}
	if (toplevel != NULL && toplevel->state == NODE_PSEUDO_TILED) {
		box = shale_placement_fit(toplevel, box);
	}
	bool same = wlr_box_equal(&box, &n->rectangle);
	n->rectangle = box;
	if (shale_subspace_shown(d)) {
		shale_toplevel_apply_outer_box(toplevel, box);
	} else if (toplevel != NULL && !same) {
		shale_toplevel_apply_outer_box_immediate(toplevel, box);
		shale_border_update(toplevel, false);
	}
}

void shale_feedback_draw(struct shale_server *server, struct shale_subspace *d,
			 struct shale_feedback *feedback, struct wlr_box box) {
	box.width = positive_or_one(box.width);
	box.height = positive_or_one(box.height);

	float outline_color[4];
	shale_config_get_color_for_subspace(server, d, "presel_feedback_color", outline_color);
	double opacity = subspace_effective_opacity(server, d);
	scene_rect_color_apply_opacity(outline_color, opacity);
	double fill_alpha =
	    shale_config_get_double_for_subspace(server, d, "presel_feedback_fill_alpha", 0.12);
	float fill_color[4] = {
	    outline_color[0] * (float)fill_alpha,
	    outline_color[1] * (float)fill_alpha,
	    outline_color[2] * (float)fill_alpha,
	    outline_color[3] * (float)fill_alpha,
	};

	int half = positive_or_one((box.width < box.height ? box.width : box.height) / 2);
	/* A preselection stays visible when windows have no border. */
	int bw = shale_subspace_border_width(server, d);
	bw = clamp_int(bw > 0 ? bw : BORDER_WIDTH, 1, half);
	int radius =
	    clamp_int(shale_config_get_int_for_subspace(server, d, "corner.radius", 0), 0, half);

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
	bool shown = shale_subspace_shown(d);
	shale_feedback_apply(feedback, shown ? SHALE_RECTS_SHOW : SHALE_RECTS_HIDE);
	shale_feedback_apply(feedback, SHALE_RECTS_RAISE);
}

static void update_queued_feedback(struct shale_server *server, struct shale_subspace *d,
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
		for (struct shale_subspace *d = m->subspace_head; d != NULL; d = d->next) {
			shale_tree_for_each_leaf(d->root, feedback_apply_leaf, &op);
		}
	}
}

void shale_subspace_feedback_set_visible(struct shale_subspace *d, bool visible) {
	if (d == NULL || d->root == NULL) {
		return;
	}
	enum shale_rects_op op = visible ? SHALE_RECTS_SHOW : SHALE_RECTS_HIDE;
	shale_tree_for_each_leaf(d->root, feedback_apply_leaf, &op);
}

/* In the overlay mode the frame lies on the window. */
static void update_preselection(struct shale_server *server, struct shale_subspace *d,
				struct shale_node *n) {
	if (n->presel == NULL || server->scene == NULL) {
		return;
	}
	struct wlr_box box;
	if (n->presel->space != NULL) {
		box = n->presel->space->rectangle;
	} else {
		struct shale_box space =
		    server->model.now.nodes[shale_id_row(n->core_node)].preselection;
		box = shale_layout_cell(
		    server, d, shale_subspace_layout_rect(d),
		    (struct wlr_box){space.x, space.y, space.width, space.height});
	}
	shale_feedback_draw(server, d, &n->presel->feedback, box);
}

static void update_borders(struct shale_server *server, struct shale_subspace *d) {
	for (struct shale_node *n = shale_first_extrema(d->root); n != NULL;
	     n = shale_next_leaf(n, d->root)) {
		update_queued_feedback(server, d, n);
		if (n->client != NULL) {
			shale_border_update(n->client,
					    shale_toplevel_is_focused(server, n->client));
		}
		update_preselection(server, d, n);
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
	enum shale_fx_layer fx_layer = SHALE_FX_TILED_NORMAL;
	if (toplevel->state == NODE_FULLSCREEN) {
		fx_layer = SHALE_FX_FULLSCREEN;
	} else if (toplevel->scratchpad_entry != NULL) {
		fx_layer = SHALE_FX_SCRATCHPAD;
	} else {
		enum shale_layer layer = toplevel->layer;
		if (toplevel->floating_entry != NULL || toplevel->state == NODE_FLOATING) {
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
	if (n->client != NULL && n->client->scene_tree != NULL && n->client->layer == layer &&
	    n->client->state != NODE_FLOATING && n->client->scene_tree->node.enabled) {
		raise_toplevel(pile, n->client);
	}
}

static void restack_subspace(struct wl_array *pile, struct shale_subspace *d,
			     enum shale_layer layer) {
	struct shale_node *monocle_focus = NULL;
	if (d->layout == SUBSPACE_MONOCLE) {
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
		for (struct shale_subspace *d = m->subspace_head; d != NULL; d = d->next) {
			if (shale_subspace_shown(d)) {
				restack_subspace(pile, d, layer);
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

struct shale_toplevel *shale_toplevel_parent(const struct shale_toplevel *toplevel) {
	if (toplevel->xwayland_surface != NULL) {
		const struct wlr_xwayland_surface *parent = toplevel->xwayland_surface->parent;
		return parent != NULL ? parent->data : NULL;
	}
	/* A portal takes the parent away right before the unmap: the last one counts until a press
	 * or key. */
	if (toplevel->xdg_toplevel != NULL &&
	    (toplevel->xdg_toplevel->parent != NULL ||
	     toplevel->parent.lost == toplevel->server->user_actions)) {
		struct shale_toplevel *top;
		wl_list_for_each(top, &toplevel->server->capture_toplevels, capture_link) {
			if (top->id == toplevel->parent.id) {
				return top;
			}
		}
	}
	return NULL;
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
	struct shale_subspace *d = shale_toplevel_subspace(toplevel);
	struct shale_floating_entry *entry;
	wl_list_for_each_reverse(entry, &server->floating.entries, link) {
		struct shale_toplevel *top = entry->toplevel;
		/* It covers the whole monitor, also the subspaces beside its own. */
		bool here = entry->subspace == d || (d != NULL && shale_subspace_shown(d) &&
						     shale_subspace_shown(entry->subspace) &&
						     entry->subspace->monitor == d->monitor);
		if (!here || top->node == NULL || top->state != NODE_FULLSCREEN ||
		    (top->flags & NODE_FLAG_HIDDEN)) {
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
		    (parent->node && child->layer != parent->layer) ||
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
		    toplevel->layer == layer && toplevel->scene_tree->node.enabled) {
			struct wlr_scene_tree *tree = raise_toplevel(pile, toplevel);
			raise_transient_children(pile, tree, toplevel, 0);
		}
	}
}

static void raise_fullscreen_toplevels(struct shale_server *server, struct wl_array *pile) {
	struct shale_floating_entry *entry;
	wl_list_for_each(entry, &server->floating.entries, link) {
		struct shale_toplevel *toplevel = entry->toplevel;
		if (toplevel->node != NULL && toplevel->state == NODE_FULLSCREEN &&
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

void shale_tree_relayout_monitor(struct shale_server *server, struct shale_monitor *m) {
	if (m != NULL) {
		shale_placement_measure(server, m);
	}
	shale_tree_sync(server);
	if (m == NULL || m->subspace == NULL) {
		shale_scratchpad_place(server); /* a blank monitor can have one */
		return;
	}
	for (struct shale_subspace *d = m->subspace_head; d != NULL; d = d->next) {
		for (struct shale_node *n = shale_first_extrema(d->root); n != NULL;
		     n = shale_next_leaf(n, d->root)) {
			place_leaf(server, d, n);
		}
		if (shale_subspace_shown(d)) {
			update_borders(server, d);
		}
	}
	shale_scratchpad_place(server);
	shale_scene_restack(server);
}

void shale_tree_relayout(struct shale_server *server) {
	for (struct shale_monitor *m = server->mon_head; m != NULL; m = m->next) {
		shale_tree_relayout_monitor(server, m);
	}
}

void shale_tree_relayout_node(struct shale_server *server, struct shale_node *n) {
	struct shale_subspace *d = shale_node_owning_subspace(server, n);
	shale_tree_relayout_monitor(server, d != NULL ? d->monitor : NULL);
}
