// SPDX-License-Identifier: BSD-2-Clause
#include <scenefx/types/fx/clipped_region.h>
#include <scenefx/types/wlr_scene.h>
#include <stdlib.h>
#include <wlr/xwayland.h>

#include "base/geometry.h"
#include "shale.h"

struct wlr_box shale_layout_cell(struct shale_server *server, struct shale_subspace *d,
				 struct wlr_box area, struct wlr_box box) {
	int outer = shale_config_get_int_for_subspace(server, d, "window_gap", 0);
	int inner = shale_config_get_int_for_subspace(server, d, "window_gap_inner", 0) / 2;
	if (shale_subspace_is_monocle(server, d)) {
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

/* A box of core in d, with its gaps. */
static struct wlr_box gapped(struct shale_server *server, struct shale_subspace *d,
			     struct shale_box box) {
	struct shale_box area = server->model.now.subspaces[shale_id_row(d->id)].area;
	return shale_layout_cell(server, d,
				 (struct wlr_box){area.x, area.y, area.width, area.height},
				 (struct wlr_box){box.x, box.y, box.width, box.height});
}

struct wlr_box shale_part_rect(struct shale_server *server, struct shale_part part) {
	const struct shale_toplevel *window = shale_placement_window(server, part.window);
	if (window != NULL) {
		return window->box;
	}
	struct shale_subspace *d = shale_part_subspace(server, part);
	struct shale_box box = shale_part_box(&server->model, part);
	return d == NULL || part.kind == SHALE_PART_SPLIT
		   ? (struct wlr_box){box.x, box.y, box.width, box.height}
		   : gapped(server, d, box);
}

/* A hidden window gets a new box at once. Without a monitor a window keeps the box that it has. */
static void place_window(struct shale_server *server, struct shale_subspace *d,
			 struct shale_toplevel *toplevel, struct shale_part part) {
	if (server->model.now.subspaces[shale_id_row(d->id)].monitor == 0 &&
	    !wlr_box_empty(&toplevel->box)) {
		return;
	}
	struct wlr_box box = gapped(server, d, shale_part_box(&server->model, part));
	if (toplevel->state == NODE_PSEUDO_TILED) {
		box = shale_placement_fit(toplevel, box);
	}
	bool same = wlr_box_equal(&box, &toplevel->box);
	toplevel->box = box;
	if (shale_subspace_shown(d)) {
		shale_toplevel_apply_outer_box(toplevel, box);
	} else if (!same) {
		shale_toplevel_apply_outer_box_immediate(toplevel, box);
		shale_border_update(toplevel, false);
	}
}

static void draw_feedback(struct shale_server *server, struct shale_subspace *d,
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
}

static void keep_feedback(struct shale_server *server, struct shale_subspace *d, shale_id id,
			  struct shale_box box, struct wl_list *kept) {
	struct shale_feedback *feedback, *found = NULL;
	wl_list_for_each(feedback, &server->feedbacks, link) {
		if (feedback->id == id) {
			found = feedback;
		}
	}
	if (found == NULL) {
		found = shale_xcalloc(1, sizeof(*found));
		found->id = id;
	} else {
		wl_list_remove(&found->link);
	}
	wl_list_insert(kept->prev, &found->link);
	draw_feedback(server, d, found, gapped(server, d, box));
}

void shale_feedback_update(struct shale_server *server) {
	if (server->scene == NULL) {
		return;
	}
	struct wl_list kept;
	wl_list_init(&kept);
	struct shale_subspace *d;
	wl_list_for_each(d, &server->subspaces, line) {
		if (!shale_subspace_shown(d)) {
			continue;
		}
		shale_for_each_part(part, server, d) {
			if (part.kind == SHALE_PART_SPACE ||
			    (part.kind == SHALE_PART_EMPTY &&
			     shale_core_node_find(&server->model, part.node)->waits)) {
				keep_feedback(server, d, part.id,
					      shale_part_box(&server->model, part), &kept);
			}
		}
	}
	struct shale_feedback *feedback;
	wl_list_for_each(feedback, &server->feedbacks, link) {
		shale_feedback_apply(feedback, SHALE_RECTS_DESTROY);
	}
	shale_feedback_finish(server);
	wl_list_insert_list(&server->feedbacks, &kept);
}

void shale_feedback_finish(struct shale_server *server) {
	struct shale_feedback *feedback, *next;
	wl_list_for_each_safe(feedback, next, &server->feedbacks, link) {
		free(feedback);
	}
	wl_list_init(&server->feedbacks);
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

static void raise_tiled(struct wl_array *pile, struct shale_toplevel *toplevel,
			enum shale_layer layer) {
	if (toplevel != NULL && toplevel->scene_tree != NULL && toplevel->layer == layer &&
	    toplevel->state != NODE_FLOATING && toplevel->scene_tree->node.enabled) {
		raise_toplevel(pile, toplevel);
	}
}

static void restack_subspace(struct shale_server *server, struct wl_array *pile,
			     struct shale_subspace *d, enum shale_layer layer) {
	shale_id front = 0;
	if (shale_subspace_is_monocle(server, d)) {
		front = shale_core_subspace_find_chosen(&server->model, d->id).window;
	}
	shale_for_each_part(part, server, d) {
		if (part.window != front) {
			raise_tiled(pile, shale_placement_window(server, part.window), layer);
		}
	}
	raise_tiled(pile, shale_placement_window(server, front), layer);
}

static void restack_tiled(struct shale_server *server, struct wl_array *pile,
			  enum shale_layer layer) {
	for (struct shale_monitor *m = server->mon_head; m != NULL; m = m->next) {
		for (struct shale_subspace *d = m->subspace_head; d != NULL; d = d->next) {
			if (shale_subspace_shown(d)) {
				restack_subspace(server, pile, d, layer);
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
		return shale_placement_window(toplevel->server, toplevel->parent.id);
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
	struct shale_subspace *d = toplevel->subspace;
	struct shale_floating_entry *entry;
	wl_list_for_each_reverse(entry, &server->floating.entries, link) {
		struct shale_toplevel *top = entry->toplevel;
		/* It covers the whole monitor, also the subspaces beside its own. */
		bool here = top->subspace == d || (d != NULL && shale_subspace_shown(d) &&
						   shale_subspace_shown(top->subspace) &&
						   top->subspace->monitor == d->monitor);
		if (!here || top->subspace == NULL || top->state != NODE_FULLSCREEN ||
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
		/* A scratchpad window has no subspace: it is above each layer. */
		if (child == parent || !child->subspace || !child->scene_tree ||
		    !child->scene_tree->node.enabled ||
		    (parent->subspace && child->layer != parent->layer) ||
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
		if (toplevel->subspace != NULL && toplevel->scene_tree != NULL &&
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
		if (toplevel->subspace != NULL && toplevel->state == NODE_FULLSCREEN &&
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
	shale_session_lock_restack(server);
	shale_xwayland_restack(server);
}

void shale_tree_sync(struct shale_server *server) {
	shale_for_each(struct shale_window, window, &server->model.windows) {
		struct shale_toplevel *toplevel = shale_placement_window(server, window->id);
		bool tiled =
		    window->mode == SHALE_WINDOW_TILED || window->mode == SHALE_WINDOW_PSEUDO_TILED;
		if (toplevel == NULL || !tiled || toplevel->floating_entry != NULL) {
			continue;
		}
		struct shale_subspace *d = shale_placement_subspace(server, window->subspace);
		if (toplevel->subspace != d) {
			toplevel->subspace = d;
			shale_events_mark_window(toplevel);
		}
	}
}

void shale_tree_relayout_monitor(struct shale_server *server, struct shale_monitor *m) {
	if (m != NULL) {
		shale_placement_measure(server, m);
	}
	shale_tree_sync(server);
	if (m == NULL || m->subspace == NULL) {
		shale_feedback_update(server);
		shale_scratchpad_place(server); /* a blank monitor can have one */
		return;
	}
	for (struct shale_subspace *d = m->subspace_head; d != NULL; d = d->next) {
		shale_for_each_part(part, server, d) {
			struct shale_toplevel *toplevel =
			    shale_placement_window(server, part.window);
			if (toplevel == NULL) {
				continue;
			}
			place_window(server, d, toplevel, part);
			if (shale_subspace_shown(d)) {
				shale_border_update(toplevel,
						    shale_toplevel_is_focused(server, toplevel));
			}
		}
	}
	shale_scratchpad_place(server);
	shale_feedback_update(server);
	shale_scene_restack(server);
}

void shale_tree_relayout(struct shale_server *server) {
	for (struct shale_monitor *m = server->mon_head; m != NULL; m = m->next) {
		shale_tree_relayout_monitor(server, m);
	}
}

void shale_tree_relayout_part(struct shale_server *server, struct shale_part part) {
	struct shale_subspace *d = shale_part_subspace(server, part);
	shale_tree_relayout_monitor(server, d != NULL ? d->monitor : NULL);
}
