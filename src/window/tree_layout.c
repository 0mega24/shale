// SPDX-License-Identifier: BSD-2-Clause
#include <stdlib.h>
#include <wlr/xwayland.h>

#include "base/geometry.h"
#include "shale.h"
#include "render/fx/scene.h"

/* Two gaps that leave no pixel of a size between them get smaller, else the window would lie
 * outside its monitor. */
static void fit_gaps(int *before, int *after, int size) {
	int room = positive_or_zero(size - 1), both = *before + *after;
	if (both > 0 && both > room) {
		*before = *before * room / both;
		*after = room - *before;
	}
}

/* What a tile leaves free at an edge of its subspace. */
static int outer_gap(struct shale_server *server, shale_id d) {
	bool gapless = shale_subspace_is_monocle(server, d) &&
		       shale_config_get_bool_for_subspace(server, d, "gapless_monocle", true);
	return gapless ? 0 : shale_config_get_int_for_subspace(server, d, "outer_gap", 0);
}

struct gaps {
	int left, top, right, bottom;
};

static struct wlr_box leave_gaps(struct wlr_box box, struct gaps gaps) {
	fit_gaps(&gaps.left, &gaps.right, box.width);
	fit_gaps(&gaps.top, &gaps.bottom, box.height);
	return (struct wlr_box){box.x + gaps.left, box.y + gaps.top,
				positive_or_one(box.width - gaps.left - gaps.right),
				positive_or_one(box.height - gaps.top - gaps.bottom)};
}

static int inner_gap(struct shale_server *server, shale_id d) {
	return shale_config_get_int_for_subspace(server, d, "inner_gap", 0) / 2;
}

/* All of the monitor: two subspaces that share it have a part each. */
struct wlr_box shale_maximized_rect(struct shale_server *server, shale_id d) {
	const int gap = outer_gap(server, d);
	const shale_id m = shale_subspace_monitor(server, d);
	return leave_gaps(m != 0 ? shale_monitor_free_rect(server, m)
				 : shale_subspace_layout_rect(server, d),
			  (struct gaps){gap, gap, gap, gap});
}

struct wlr_box shale_snapped_rect(struct shale_server *server, struct shale_half half) {
	const enum shale_direction side = half.side;
	const shale_id d = shale_monitor_subspace(server, half.monitor);
	const int outer = outer_gap(server, d), inner = inner_gap(server, d);
	const struct wlr_box all = shale_monitor_free_rect(server, half.monitor);
	const struct shale_box box =
	    shale_box_half((struct shale_box){all.x, all.y, all.width, all.height}, side);
	return leave_gaps(shale_box_from_core(box),
			  (struct gaps){.left = side == SHALE_EAST ? inner : outer,
					.top = side == SHALE_SOUTH ? inner : outer,
					.right = side == SHALE_WEST ? inner : outer,
					.bottom = side == SHALE_NORTH ? inner : outer});
}

struct wlr_box shale_layout_cell(struct shale_server *server, shale_id d, struct wlr_box area,
				 struct wlr_box box) {
	int outer = outer_gap(server, d);
	int inner = inner_gap(server, d);
	if (shale_subspace_is_monocle(server, d)) {
		box = area;
	}
	/* Core leaves the rest of the outer gap at the ends of a row of columns, and at each side
	 * of a canvas, so a window has one size wherever the view stands. */
	bool row = shale_subspace_pans(server, d), canvas = shale_subspace_is_canvas(server, d);
	return leave_gaps(
	    box,
	    (struct gaps){.left = box.x == area.x && !row ? outer : inner,
			  .top = box.y == area.y && !canvas ? outer : inner,
			  .right = box.x + box.width == area.x + area.width && !row ? outer : inner,
			  .bottom = box.y + box.height == area.y + area.height && !canvas ? outer
											  : inner});
}

struct wlr_box shale_canvas_cell_around(struct shale_server *server, shale_id d,
					struct wlr_box box) {
	const int gap = inner_gap(server, d);
	return (struct wlr_box){box.x - gap, box.y - gap, box.width + 2 * gap,
				box.height + 2 * gap};
}

/* A box of core in d, with its gaps. */
static struct wlr_box gapped(struct shale_server *server, shale_id d, struct shale_box box) {
	const struct shale_subspace_place *place = &server->model.now.subspaces[shale_id_row(d)];
	const struct shale_box area = place->span.unit != 0 ? place->span.view : place->area;
	return shale_layout_cell(server, d,
				 (struct wlr_box){area.x, area.y, area.width, area.height},
				 (struct wlr_box){box.x, box.y, box.width, box.height});
}

struct wlr_box shale_node_ref_rect(struct shale_server *server, struct shale_node_ref part) {
	const struct shale_toplevel *window = shale_placement_window(server, part.window);
	if (window != NULL) {
		return window->box;
	}
	shale_id d = shale_node_ref_subspace(server, part);
	struct shale_box box = shale_node_ref_box(&server->model, part);
	return d == 0 || part.kind == SHALE_NODE_REF_SPLIT
		   ? (struct wlr_box){box.x, box.y, box.width, box.height}
		   : gapped(server, d, box);
}

/* How far a view that still moves is from its place. A window that comes in starts so far from its
 * own place too, else it would lie over the one beside it. */
static struct shale_ipoint view_lag(struct shale_server *server, shale_id d) {
	const struct shale_ipoint none = {0};
	if (!shale_subspace_pans(server, d)) {
		return none;
	}
	struct shale_toplevel *toplevel;
	wl_list_for_each(toplevel, &server->capture_toplevels, capture_link) {
		if (shale_toplevel_is_tiled(toplevel) && toplevel->scene_tree != NULL &&
		    toplevel->scene_tree->node.enabled &&
		    shale_subspace_shares_row(&server->model, d,
					      shale_toplevel_subspace(toplevel)) &&
		    shale_toplevel_scale_animating(toplevel)) {
			const struct wlr_box now = shale_toplevel_effect_box(toplevel);
			return (struct shale_ipoint){now.x - toplevel->box.x,
						     now.y - toplevel->box.y};
		}
	}
	return none;
}

/* A window moves in and out of view with the others, and draws nothing while it is out. */
static void place_in_view(struct shale_toplevel *toplevel, struct wlr_box box,
			  struct shale_ipoint lag) {
	toplevel->in_row = true;
	bool on = toplevel->scene_tree != NULL && toplevel->scene_tree->node.enabled &&
		  toplevel->slide.leaves == 0;
	if (shale_toplevel_drawn(toplevel)) {
		if (toplevel->scrolled_out && !on) {
			toplevel->box.x += lag.x;
			toplevel->box.y += lag.y;
		}
		shale_toplevel_come_in_view(toplevel);
		shale_toplevel_apply_outer_box(toplevel, box);
		return;
	}
	if (on && toplevel->has_outer_box) {
		shale_toplevel_come_in_view(toplevel); /* it goes on from where it is */
		shale_toplevel_apply_outer_box(toplevel, box);
	} else if (!wlr_box_equal(&box, &toplevel->box) || !toplevel->has_outer_box) {
		shale_toplevel_apply_outer_box_immediate(toplevel, box);
	}
	shale_toplevel_leave_view(toplevel);
}

/* tabs: the height of the row above it. */
static struct wlr_box tile_box(struct shale_toplevel *toplevel, int *tabs) {
	struct shale_server *server = toplevel->server;
	struct wlr_box box =
	    gapped(server, shale_toplevel_subspace(toplevel),
		   shale_node_ref_box(&server->model, shale_toplevel_part(toplevel)));
	*tabs = shale_toplevel_cut_tabs(toplevel, &box);
	return shale_toplevel_window(toplevel)->state == SHALE_WINDOW_PSEUDO_TILED
		   ? shale_placement_fit(toplevel, box)
		   : box;
}

struct wlr_box shale_toplevel_tile_box(struct shale_toplevel *toplevel) {
	int tabs;
	return tile_box(toplevel, &tabs);
}

/* The row comes and goes at once. True: nothing else changes for the box. */
static bool follow_tabs(struct shale_toplevel *toplevel, struct wlr_box box, int tabs) {
	const int was = toplevel->tabs_height;
	toplevel->tabs_height = tabs;
	box.y += was - tabs;
	box.height += tabs - was;
	return was != tabs && toplevel->has_outer_box && wlr_box_equal(&toplevel->box, &box);
}

/* A hidden window gets a new box at once. Without a monitor a window keeps the box that it has. */
static void place_window(struct shale_server *server, shale_id d, struct shale_toplevel *toplevel,
			 struct shale_ipoint lag) {
	const struct shale_subspace_place *place = &server->model.now.subspaces[shale_id_row(d)];
	if (place->monitor == 0 && !place->span.visible && !wlr_box_empty(&toplevel->box)) {
		return;
	}
	const bool maximized = shale_toplevel_is_maximized(toplevel);
	int tabs = 0;
	const struct wlr_box box =
	    maximized ? shale_maximized_rect(server, shale_toplevel_place(toplevel))
		      : tile_box(toplevel, &tabs);
	const bool shown = shale_toplevel_workspace_shown(toplevel) && !toplevel->behind;
	toplevel->shrinks =
	    !maximized && (toplevel->told_maximized ||
			   (toplevel->shrinks && shale_toplevel_scale_animating(toplevel)));
	bool same = wlr_box_equal(&box, &toplevel->given) && wlr_box_equal(&box, &toplevel->box);
	toplevel->given = box;
	if (follow_tabs(toplevel, box, tabs)) {
		shale_toplevel_apply_outer_box_immediate(toplevel, box);
	}
	if (shale_subspace_pans(server, d) && shown && !maximized &&
	    !shale_toplevel_is_minimized(toplevel)) {
		place_in_view(toplevel, box, lag);
		shale_toplevel_tell_monitor(toplevel);
	} else if (shown) {
		shale_toplevel_leave_row(toplevel);
		shale_toplevel_apply_outer_box(toplevel, box);
	} else if (!same) {
		shale_toplevel_apply_outer_box_immediate(toplevel, box);
		shale_border_update(toplevel, false);
	}
}

/* Some window of the tree can be in view: its row can be on the monitor of another subspace. */
static bool shows_tree(const struct shale_server *server, shale_id d) {
	return shale_subspace_shown(server, d) ||
	       server->model.now.subspaces[shale_id_row(d)].span.visible;
}

static void draw_feedback(struct shale_server *server, shale_id d, struct shale_feedback *feedback,
			  struct wlr_box box) {
	box.width = positive_or_one(box.width);
	box.height = positive_or_one(box.height);

	float outline_color[4];
	shale_config_get_color_for_subspace(server, d, "preselect.color", outline_color);
	double opacity = subspace_effective_opacity(server, d);
	scene_rect_color_apply_opacity(outline_color, opacity);
	double fill_alpha =
	    shale_config_get_double_for_subspace(server, d, "preselect.fill_alpha", 0.12);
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
		fx_rect_ignore_input(feedback->fill);
		for (int i = 0; i < 4; i++) {
			feedback->edge[i] = wlr_scene_rect_create(layer, 0, 0, outline_color);
			fx_rect_ignore_input(feedback->edge[i]);
			feedback->corner[i] = wlr_scene_rect_create(layer, 0, 0, outline_color);
			fx_rect_ignore_input(feedback->corner[i]);
		}
	}
	struct fx_paint outline = {.count = 1};
	memcpy(outline.colors[0], outline_color, sizeof(outline_color));
	wlr_scene_rect_set_color(feedback->fill, fill_color);
	wlr_scene_rect_set_size(feedback->fill, box.width, box.height);
	fx_rect_set_corner_radius(feedback->fill, radius);
	wlr_scene_node_set_position(&feedback->fill->node, box.x, box.y);
	shale_border_rects_place(feedback->edge, feedback->corner, box, bw, radius, &outline);
}

static void keep_feedback(struct shale_server *server, shale_id d, struct shale_node_ref part,
			  struct wl_list *kept) {
	const shale_id id = part.id;
	struct shale_feedback *feedback, *found = NULL;
	const struct wlr_box cell = gapped(server, d, shale_node_ref_box(&server->model, part)),
			     area = shale_columns_view(server, d,
						       shale_node_ref_monitor(server, part));
	struct wlr_box shown = cell;
	if (server->model.now.monitors[shale_id_row(shale_node_ref_monitor(server, part))].filled) {
		return; /* below a maximized window */
	}
	if (shale_subspace_pans(server, d) && !wlr_box_intersection(&shown, &cell, &area)) {
		return; /* out of view */
	}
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
	draw_feedback(server, d, found, shown);
}

void shale_feedback_update(struct shale_server *server) {
	if (server->scene == NULL) {
		return;
	}
	struct wl_list kept;
	wl_list_init(&kept);
	shale_for_each(struct shale_subspace, subspace, &server->model.subspaces) {
		shale_id d = subspace->id;
		if (!shows_tree(server, d) || shale_subspace_is_canvas(server, d)) {
			continue; /* empty cells are for the other layouts */
		}
		shale_for_each_part(part, server, d) {
			if (part.kind == SHALE_NODE_REF_PRESELECTION ||
			    (part.kind == SHALE_NODE_REF_EMPTY &&
			     shale_node_find(&server->model, part.node)->waits)) {
				keep_feedback(server, d, part, &kept);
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

/* Below above, or on top when that is NULL. A hidden window between them does not count. */
static bool in_place(const struct wlr_scene_node *node, const struct wlr_scene_node *above) {
	const struct wl_list *end = above != NULL ? &above->link : &node->parent->children;
	const struct wl_list *link = node->link.next;
	while (link != end) {
		const struct wlr_scene_node *next = wl_container_of(link, next, link);
		if (link == &node->parent->children || next->enabled) {
			return false;
		}
		link = link->next;
	}
	return true;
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
		if (items[i].layer == NULL || in_place(items[i].node, above)) {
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
	if (shale_toplevel_is_fullscreen(toplevel)) {
		fx_layer = SHALE_FX_FULLSCREEN;
	} else if (shale_placement_is_scratchpad(toplevel)) {
		fx_layer = SHALE_FX_SCRATCHPAD;
	} else {
		enum shale_level level = toplevel->level;
		if (shale_toplevel_is_floating(toplevel)) {
			fx_layer = level == SHALE_LEVEL_BELOW	? SHALE_FX_FLOATING_BELOW
				   : level == SHALE_LEVEL_ABOVE ? SHALE_FX_FLOATING_ABOVE
								: SHALE_FX_FLOATING_NORMAL;
		} else {
			fx_layer = level == SHALE_LEVEL_BELOW	? SHALE_FX_TILED_BELOW
				   : level == SHALE_LEVEL_ABOVE ? SHALE_FX_TILED_ABOVE
								: SHALE_FX_TILED_NORMAL;
		}
	}
	struct wlr_scene_tree *tree = shale_fx_layer(server, fx_layer);
	pile_add(pile, toplevel, tree);
	return tree;
}

static void raise_tiled(struct wl_array *pile, struct shale_toplevel *toplevel,
			enum shale_level level) {
	if (toplevel != NULL && toplevel->scene_tree != NULL && toplevel->level == level &&
	    toplevel->scene_tree->node.enabled) {
		raise_toplevel(pile, toplevel);
	}
}

static void restack_subspace(struct shale_server *server, shale_id d, struct wl_array *pile,
			     enum shale_level level) {
	shale_id front = 0;
	if (shale_subspace_is_monocle(server, d)) {
		front = shale_subspace_find_chosen(&server->model, d).window;
	}
	shale_for_each_part(part, server, d) {
		const struct shale_toplevel *tile = shale_placement_window(server, part.window);
		/* The tiles that come back do so below it. */
		if (tile != NULL && (shale_toplevel_is_maximized(tile) || tile->shrinks)) {
			front = part.window;
		}
	}
	for (int shown = 0; shown < 2; shown++) { /* one that goes behind is below the others */
		shale_for_each_part(part, server, d) {
			struct shale_toplevel *tile = shale_placement_window(server, part.window);
			if (tile != NULL && part.window != front && tile->behind != shown) {
				raise_tiled(pile, tile, level);
			}
		}
	}
	raise_tiled(pile, shale_placement_window(server, front), level);
}

static void restack_tiled(struct shale_server *server, struct wl_array *pile,
			  enum shale_level level) {
	shale_for_each(struct shale_subspace, subspace, &server->model.subspaces) {
		if (shows_tree(server, subspace->id)) {
			restack_subspace(server, subspace->id, pile, level);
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

struct shale_toplevel *shale_toplevel_covered_by(struct shale_toplevel *toplevel, shale_id d) {
	struct shale_server *server = toplevel->server;
	shale_id m = shale_toplevel_monitor(server, toplevel);
	bool shown = shale_toplevel_workspace_shown(toplevel);
	if (m == 0) { /* Its first configure comes before its place. */
		m = shale_subspace_monitor(server, d);
		shown = shale_subspace_shown(server, d);
	}
	struct shale_toplevel *top;
	wl_list_for_each_reverse(top, &server->capture_toplevels, capture_link) {
		/* It covers the whole monitor, also the subspaces beside its own. */
		bool here = (shale_toplevel_subspace(top) == d ||
			     (shown && shale_toplevel_workspace_shown(top))) &&
			    shale_toplevel_monitor(server, top) == m;
		if (here && shale_toplevel_is_fullscreen(top) &&
		    !shale_toplevel_is_minimized(top)) {
			return shale_toplevel_in_family_of(toplevel, top) ? NULL : top;
		}
	}
	return NULL;
}

/* It is in a subspace, but not in its tree. */
static bool is_above_tiles(const struct shale_toplevel *toplevel) {
	return shale_toplevel_is_floating(toplevel) || shale_toplevel_is_fullscreen(toplevel);
}

static void raise_transient_children(struct wl_array *pile, struct wlr_scene_tree *layer,
				     struct shale_toplevel *parent, unsigned depth) {
	if (depth >= 64) {
		return;
	}
	struct shale_toplevel *child;
	wl_list_for_each(child, &parent->server->capture_toplevels, capture_link) {
		/* A scratchpad window has no subspace: it is above each layer. */
		if (child == parent || !is_above_tiles(child) || !child->scene_tree ||
		    !child->scene_tree->node.enabled ||
		    (shale_toplevel_subspace(parent) && child->level != parent->level) ||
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
			     enum shale_level level) {
	struct shale_toplevel *toplevel;
	wl_list_for_each(toplevel, &server->capture_toplevels, capture_link) {
		if (is_above_tiles(toplevel) && toplevel->scene_tree != NULL &&
		    toplevel->level == level && toplevel->scene_tree->node.enabled) {
			struct wlr_scene_tree *tree = raise_toplevel(pile, toplevel);
			raise_transient_children(pile, tree, toplevel, 0);
		}
	}
}

static void raise_fullscreen_toplevels(struct shale_server *server, struct wl_array *pile) {
	struct shale_toplevel *toplevel;
	wl_list_for_each(toplevel, &server->capture_toplevels, capture_link) {
		if (shale_toplevel_is_fullscreen(toplevel) && toplevel->scene_tree != NULL &&
		    toplevel->scene_tree->node.enabled) {
			struct wlr_scene_tree *tree = raise_toplevel(pile, toplevel);
			raise_transient_children(pile, tree, toplevel, 0);
		}
	}
}

void shale_toplevel_raise(struct shale_toplevel *toplevel) {
	wl_list_remove(&toplevel->capture_link);
	wl_list_insert(toplevel->server->capture_toplevels.prev, &toplevel->capture_link);
}

void shale_scene_restack(struct shale_server *server) {
	/* The end of the turn looks at the stacks. The order can change without the focus: a
	 * request waits behind a launcher. */
	shale_events_changed(server, 0);
	shale_overview_request_rebuild(server);
	struct wl_array pile;
	wl_array_init(&pile);
	restack_tiled(server, &pile, SHALE_LEVEL_BELOW);
	restack_tiled(server, &pile, SHALE_LEVEL_NORMAL);
	restack_tiled(server, &pile, SHALE_LEVEL_ABOVE);
	restack_floating(server, &pile, SHALE_LEVEL_BELOW);
	restack_floating(server, &pile, SHALE_LEVEL_NORMAL);
	restack_floating(server, &pile, SHALE_LEVEL_ABOVE);
	struct shale_toplevel *scratch;
	wl_list_for_each(scratch, &server->scratchpad.windows, scratchpad_link) {
		if (scratch->scene_tree != NULL && scratch->scene_tree->node.enabled) {
			raise_toplevel(&pile, scratch);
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

/* A row goes over several monitors, so all its subspaces get their places at once. */
static bool is_laid_out_with(struct shale_server *server, shale_id d, shale_id m) {
	if (shale_subspace_monitor(server, d) == m) {
		return true;
	}
	shale_for_each_subspace(beside, server, m) {
		if (shale_subspace_shares_row(&server->model, d, beside)) {
			return true;
		}
	}
	return false;
}

static void relayout_tree(struct shale_server *server, shale_id d) {
	const struct shale_ipoint lag = view_lag(server, d);
	shale_for_each_part(part, server, d) {
		struct shale_toplevel *toplevel = shale_placement_window(server, part.window);
		if (toplevel == NULL) {
			continue;
		}
		place_window(server, d, toplevel, lag);
		if (shale_toplevel_workspace_shown(toplevel)) {
			shale_border_update(toplevel, shale_toplevel_is_focused(server, toplevel));
		}
	}
}

/* A row that moves can take the window with the focus to the next monitor, also while a panel has
 * the keyboard. */
static void follow_focus(struct shale_server *server) {
	const struct shale_model *model = &server->model;
	const struct shale_toplevel *focused = server->focused_toplevel;
	shale_id m = shale_placement_focused(server);
	if (m != server->focused_monitor && (focused == NULL || focused->id == model->now.focus) &&
	    shale_subspace_shares_row(model, shale_monitor_subspace(server, m),
				      shale_monitor_subspace(server, server->focused_monitor))) {
		shale_focus_update_monitor(server);
	}
}

bool shale_tree_follow_fill(struct shale_server *server) {
	bool changed = false;
	for (uint32_t row = 0; row < server->window_count; row++) {
		struct shale_toplevel *toplevel = server->windows[row];
		if (toplevel == NULL || toplevel->behind == shale_toplevel_is_behind(toplevel)) {
			continue;
		}
		const bool behind = !toplevel->behind;
		toplevel->behind = behind;
		if (behind && shale_toplevel_workspace_shown(toplevel)) {
			shale_toplevel_go_behind(toplevel);
		} else if (!behind && !toplevel->scrolled_out && shale_toplevel_drawn(toplevel)) {
			shale_toplevel_set_enabled(toplevel, true);
		}
		changed = true;
	}
	return changed;
}

void shale_tree_relayout_monitor(struct shale_server *server, shale_id m) {
	shale_placement_measure(server, m);
	shale_tree_follow_fill(server);
	if (m == 0 || shale_monitor_subspace(server, m) == 0) {
		shale_feedback_update(server);
		shale_scratchpad_place(server); /* a blank monitor can have one */
		return;
	}
	shale_for_each(struct shale_subspace, subspace, &server->model.subspaces) {
		if (is_laid_out_with(server, subspace->id, m)) {
			relayout_tree(server, subspace->id);
		}
	}
	follow_focus(server);
	shale_scratchpad_place(server);
	shale_feedback_update(server);
	shale_scene_restack(server);
}

shale_id shale_tree_layout_monitor(struct shale_server *server, shale_id d) {
	shale_id m = d != 0 ? shale_subspace_monitor(server, d) : 0;
	if (m != 0 && shale_monitor_subspace(server, m) != 0) {
		return m;
	}
	shale_for_each(struct shale_subspace, beside, &server->model.subspaces) {
		if (shale_subspace_shown(server, beside->id) &&
		    shale_subspace_shares_row(&server->model, d, beside->id)) {
			return shale_subspace_monitor(server, beside->id);
		}
	}
	return m;
}

void shale_tree_relayout_subspace(struct shale_server *server, shale_id d) {
	shale_tree_relayout_monitor(server, shale_tree_layout_monitor(server, d));
}

void shale_tree_relayout(struct shale_server *server) {
	/* First: its settings count for a row that a monitor shows. */
	shale_tree_relayout_monitor(server, 0);
	shale_for_each_monitor(m, server) {
		shale_tree_relayout_monitor(server, m);
	}
}

void shale_tree_relayout_part(struct shale_server *server, struct shale_node_ref part) {
	shale_id d = shale_node_ref_subspace(server, part);
	shale_tree_relayout_subspace(server, d);
}
