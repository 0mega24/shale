// SPDX-License-Identifier: BSD-2-Clause
/* The commands on tiled windows. Core decides (src/core/model.h). Then the copy of its trees and
 * the boxes follow, with shale_tree_relayout_monitor. */
#include <assert.h>
#include <stdlib.h>
#include <stdio.h>
#include <string.h>
#include <wlr/types/wlr_output.h>
#include <scenefx/types/wlr_scene.h>

#include "base/geometry.h"
#include "shale.h"

bool shale_is_leaf(const struct shale_node *n) {
	return n != NULL && n->first_child == NULL && n->second_child == NULL;
}

static bool is_first_child(const struct shale_node *n) {
	return n->parent != NULL && n->parent->first_child == n;
}

static bool is_second_child(const struct shale_node *n) {
	return n->parent != NULL && n->parent->second_child == n;
}

void scene_rect_color_apply_opacity(float color[4], double opacity) {
	if (opacity < 0.0) {
		opacity = 0.0;
	} else if (opacity > 1.0) {
		opacity = 1.0;
	}
	float o = (float)opacity;
	color[0] *= o;
	color[1] *= o;
	color[2] *= o;
	color[3] *= o;
}

double subspace_effective_opacity(struct shale_server *server, struct shale_subspace *d) {
	if (server == NULL ||
	    !shale_config_get_bool_for_subspace(server, d, "opacity.enabled", true)) {
		return 1.0;
	}
	double opacity = shale_config_get_double_for_subspace(server, d, "opacity.default", 1.0);
	if (opacity < 0.0) {
		return 0.0;
	}
	if (opacity > 1.0) {
		return 1.0;
	}
	return opacity;
}

struct shale_node *shale_first_extrema(struct shale_node *n) {
	while (n != NULL && n->first_child != NULL) {
		n = n->first_child;
	}
	return n;
}

struct shale_node *shale_second_extrema(struct shale_node *n) {
	while (n != NULL && n->second_child != NULL) {
		n = n->second_child;
	}
	return n;
}

struct shale_node *shale_next_leaf(struct shale_node *n, const struct shale_node *r) {
	for (; n != NULL && n != r; n = n->parent) {
		if (is_first_child(n)) {
			return shale_first_extrema(n->parent->second_child);
		}
	}
	return NULL;
}

struct shale_node *shale_prev_leaf(struct shale_node *n, const struct shale_node *r) {
	for (; n != NULL && n != r; n = n->parent) {
		if (is_second_child(n)) {
			return shale_second_extrema(n->parent->first_child);
		}
	}
	return NULL;
}

enum shale_direction shale_direction_of(enum shale_dir dir) {
	switch (dir) {
	case DIR_NORTH:
		return SHALE_NORTH;
	case DIR_WEST:
		return SHALE_WEST;
	case DIR_SOUTH:
		return SHALE_SOUTH;
	case DIR_EAST:
	default:
		return SHALE_EAST;
	}
}

bool shale_tree_add_floating_toplevel_on_subspace(struct shale_server *server,
						  struct shale_toplevel *toplevel,
						  struct shale_subspace *d, struct wlr_box box,
						  bool log_overflow) {
	if (server == NULL || toplevel == NULL || d == NULL || toplevel->node != NULL) {
		return false;
	}
	struct shale_node *n = shale_make_node(server);
	struct shale_floating_entry *entry = shale_xcalloc(1, sizeof(*entry));
	n->client = toplevel;
	toplevel->state = NODE_FLOATING;
	n->rectangle = fit_box_to_bounds(box, shale_subspace_layout_rect(d));
	toplevel->node = n;

	shale_toplevel_apply_outer_box(toplevel, n->rectangle);
	shale_border_update(toplevel, false);
	shale_effects_apply_toplevel(toplevel);

	entry->toplevel = toplevel;
	entry->subspace = d;
	wl_list_insert(server->floating.entries.prev, &entry->link);
	toplevel->floating_entry = entry;
	shale_placement_tell(toplevel);
	shale_scene_restack(server);

	if (log_overflow) {
		shale_log_info("bsp: subspace 0x%x is full (min window size reached), "
			       "floating node 0x%x instead of tiling",
			       d->id, n->id);
	}

	shale_events_mark_window(toplevel);
	return true;
}

static void insert_floating_toplevel_on_subspace(struct shale_server *server,
						 struct shale_toplevel *toplevel,
						 struct shale_subspace *d) {
	shale_tree_add_floating_toplevel_on_subspace(
	    server, toplevel, d, default_floating_box(server, toplevel, d), true);
}

struct shale_subspace *shale_node_owning_subspace(struct shale_server *server,
						  struct shale_node *n) {
	(void)server;
	return n != NULL ? n->subspace : NULL;
}

struct wlr_box shale_tree_next_box(struct shale_server *server, struct shale_toplevel *toplevel,
				   struct shale_subspace *d) {
	struct shale_box next;
	if (!shale_core_subspace_find_next_box(&server->model, d->core_subspace, &next)) {
		return box_inset(default_floating_box(server, toplevel, d),
				 shale_subspace_border_width(server, d));
	}
	const struct shale_core_subspace_place *place =
	    &server->model.now.subspaces[shale_id_row(d->core_subspace)];
	struct wlr_box box = {next.x, next.y, next.width, next.height}, area = box;
	if (d->root != NULL) {
		area = (struct wlr_box){place->area.x, place->area.y, place->area.width,
					place->area.height};
	}
	/* The border depends on the subspace, so the window has a node there for the question. */
	struct shale_node n = {.client = toplevel, .subspace = d};
	toplevel->node = &n;
	int border = shale_toplevel_border_width(toplevel);
	toplevel->node = NULL;
	return box_inset(shale_layout_cell(server, d, area, box), border);
}

void shale_tree_insert_toplevel_on_subspace(struct shale_server *server,
					    struct shale_toplevel *toplevel,
					    struct shale_subspace *d) {
	toplevel->state = NODE_TILED;
	if (!shale_placement_open_window(toplevel, d)) {
		insert_floating_toplevel_on_subspace(server, toplevel, d);
		return;
	}
	shale_tree_relayout_monitor(server, d->monitor);
	shale_events_mark_window(toplevel);
}

void shale_tree_insert_toplevel(struct shale_server *server, struct shale_toplevel *toplevel) {
	shale_tree_insert_toplevel_on_subspace(server, toplevel,
					       shale_placement_open_blank(server, server->mon));
}

void shale_tree_remove_toplevel(struct shale_server *server, struct shale_toplevel *toplevel) {
	struct shale_node *n = toplevel->node;
	if (n == NULL) {
		return;
	}

	struct shale_subspace *d = shale_node_owning_subspace(server, n);
	if (d == NULL) {
		d = shale_focused_subspace(server);
	}
	/* Unmap clears focused_toplevel first, and a killed client's surface may leave the seat
	 * first: an empty seat still counts as this window's focus. */
	struct wlr_surface *seat_focus =
	    server->seat != NULL ? server->seat->keyboard_state.focused_surface : NULL;
	bool had_keyboard = server->focused_toplevel == NULL &&
			    (seat_focus == NULL || shale_toplevel_is_focused(server, toplevel));
	bool removed_focus = d->focus == n && had_keyboard;
	n->client = NULL; /* with its cell gone from core, the next copy frees it */
	toplevel->node = NULL;
	shale_placement_close_window(toplevel);
	shale_events_mark_window(toplevel);

	shale_tree_relayout_monitor(server, d->monitor);
	if (removed_focus && shale_subspace_shown(d)) {
		/* Windows that never had focus are not in the history. */
		struct shale_toplevel *target = shale_focus_history(server, d, toplevel, false);
		if (target == NULL) {
			target = shale_subspace_focus_target(server, d);
		}
		if (target != NULL) {
			shale_focus_toplevel(target, shale_toplevel_surface(target));
		}
	}
}

bool shale_tree_float_toplevel(struct shale_server *server, struct shale_toplevel *toplevel) {
	struct shale_node *n = toplevel->node;
	if (n == NULL) {
		return false;
	}
	if (toplevel->state == NODE_FLOATING) {
		return true;
	}

	struct shale_subspace *owner = shale_node_owning_subspace(server, n);
	toplevel->state = NODE_FLOATING;
	shale_events_mark_window(toplevel);
	if (owner == NULL) {
		owner = shale_focused_subspace(server);
	}
	struct wlr_box box = default_floating_box(server, toplevel, owner);
	shale_toplevel_apply_outer_box(toplevel, box);
	shale_border_update(toplevel, shale_toplevel_is_focused(server, toplevel));
	shale_effects_apply_toplevel(toplevel);

	struct shale_floating_entry *entry = shale_xcalloc(1, sizeof(*entry));
	entry->toplevel = toplevel;
	entry->subspace = owner;
	wl_list_insert(server->floating.entries.prev, &entry->link);
	toplevel->floating_entry = entry;
	if (owner != NULL && server->focused_toplevel == toplevel) {
		owner->focus_floating = true;
	}
	shale_placement_tell(toplevel); /* it keeps its cell as its place in the tree */
	shale_tree_relayout_monitor(server, owner != NULL ? owner->monitor : NULL);
	shale_scene_restack(server);
	return true;
}

/* The window is in no list of floating windows any more. */
static void end_floating(struct shale_toplevel *toplevel) {
	if (toplevel->floating_entry != NULL) {
		wl_list_remove(&toplevel->floating_entry->link);
		free(toplevel->floating_entry);
		toplevel->floating_entry = NULL;
	}
}

void shale_tree_remove_floating_toplevel(struct shale_server *server,
					 struct shale_toplevel *toplevel) {
	if (toplevel == NULL || toplevel->node == NULL) {
		return;
	}
	struct shale_node *n = toplevel->node;
	struct shale_subspace *d = shale_toplevel_subspace(toplevel);
	/* The place of a fullscreen tile has space. */
	bool had_space = toplevel->state == NODE_FULLSCREEN && toplevel->fullscreen_from_tiled;
	end_floating(toplevel);
	n->client = NULL;
	toplevel->node = NULL;
	shale_placement_close_window(toplevel);
	if (n->core_node == 0) {
		shale_tree_free_node(server, n);
	}
	if (had_space && d != NULL) {
		shale_tree_relayout_monitor(server, d->monitor);
	} else {
		shale_tree_sync(server);
	}
	shale_events_mark_window(toplevel);
}

bool shale_tree_insert_receptacle(struct shale_server *server) {
	struct shale_subspace *d = shale_focused_subspace(server);
	shale_id cell =
	    shale_core_subspace_insert_empty_cell(&server->model, d->core_subspace, 0, true);
	shale_core_node_choose(&server->model, cell);
	shale_tree_relayout_monitor(server, d->monitor);
	return cell != 0;
}

bool shale_tree_insert_void(struct shale_server *server, struct shale_subspace *d,
			    struct shale_node *target) {
	if (target != NULL) {
		d = target->subspace;
	}
	if (d == NULL) {
		return false;
	}
	/* The void takes a preselected space. The focus goes along when it was there. */
	bool at_space = d->focus != NULL && d->focus->space_of != NULL;
	shale_id beside = target != NULL ? target->core_node : 0;
	bool taken = at_space && (beside == 0 || beside == d->focus->core_node);
	shale_id cell =
	    shale_core_subspace_insert_empty_cell(&server->model, d->core_subspace, beside, false);
	if (taken) {
		shale_core_node_choose(&server->model, cell);
	}
	shale_tree_relayout_monitor(server, d->monitor);
	return cell != 0;
}

bool shale_tree_split_leaf_even(struct shale_server *server, enum shale_dir dir,
				struct shale_node *target, int count) {
	struct shale_subspace *d = target != NULL ? target->subspace : NULL;
	if (d == NULL || !shale_is_leaf(target)) {
		return false;
	}
	shale_id cell = target->core_node;
	if (target->space_of != NULL) { /* it becomes a cell of its own */
		cell = shale_core_subspace_insert_empty_cell(&server->model, d->core_subspace, cell,
							     false);
	}
	bool split =
	    shale_core_node_split_even(&server->model, cell, shale_direction_of(dir), count);
	shale_tree_relayout_monitor(server, d->monitor);
	return split;
}

void shale_tree_preselect(struct shale_server *server, struct shale_node *n,
			  const enum shale_dir *dir, const double *ratio) {
	const struct shale_core_node *cell = shale_core_node_find(&server->model, n->core_node);
	bool has = cell->preselected;
	enum shale_direction side = has ? cell->preselect_direction : SHALE_EAST;
	double share = has ? cell->preselect_ratio : 0.5;
	shale_core_node_preselect(&server->model, n->core_node,
				  dir != NULL ? shale_direction_of(*dir) : side,
				  ratio != NULL ? *ratio : share);
	shale_tree_relayout_node(server, n);
}

bool shale_node_is_tiled(const struct shale_node *n) {
	return n->client == NULL || n->client->state == NODE_TILED ||
	       n->client->state == NODE_PSEUDO_TILED;
}

bool shale_node_drawn(const struct shale_subspace *d, const struct shale_node *n) {
	return shale_subspace_shown(d) && shale_monitor_live(d->monitor) &&
	       (n->client == NULL || !(n->client->flags & NODE_FLAG_HIDDEN));
}

/* After core moved a tiled window, maybe to another subspace. */
static void follow_move(struct shale_server *server, struct shale_toplevel *toplevel,
			struct shale_subspace *from) {
	shale_tree_relayout_monitor(server, from != NULL ? from->monitor : NULL);
	struct shale_subspace *to = toplevel->node->subspace;
	assert(to != NULL); /* a tiled window is in a tree */
	if (from == NULL || to->monitor != from->monitor) {
		shale_tree_relayout_monitor(server, to->monitor);
	}
	if (toplevel->scene_tree == NULL) {
		return;
	}
	bool was_visible = toplevel->scene_tree->node.enabled;
	bool visible = shale_node_drawn(to, toplevel->node);
	shale_toplevel_set_enabled(toplevel, visible);
	if (was_visible && !visible) {
		shale_pointer_rebase(server);
	}
}

bool shale_tree_reattach_toplevel_on_subspace(struct shale_server *server,
					      struct shale_toplevel *toplevel,
					      struct shale_subspace *subspace) {
	if (toplevel->node == NULL || subspace == NULL) {
		return false;
	}
	shale_events_mark_window(toplevel);
	toplevel->flags &= ~(unsigned int)NODE_FLAG_STICKY; /* only a floating window is */
	/* It gets the cell that it left, or a new one. */
	shale_placement_tell_on(toplevel, subspace);
	if (server->focused_toplevel == toplevel) {
		subspace->focus_floating = false;
	}
	follow_move(server, toplevel, NULL);
	return true;
}

bool shale_tree_reattach_toplevel(struct shale_server *server, struct shale_toplevel *toplevel) {
	struct shale_subspace *d = shale_focused_subspace(server);
	struct shale_floating_entry *entry = toplevel->floating_entry;
	if (entry != NULL) {
		if (entry->subspace != NULL) {
			d = entry->subspace;
		}
		end_floating(toplevel);
	}
	return shale_tree_reattach_toplevel_on_subspace(server, toplevel, d);
}

bool shale_tree_move_toplevel_to_subspace(struct shale_server *server,
					  struct shale_toplevel *toplevel,
					  struct shale_subspace *dest) {
	struct shale_node *n = toplevel->node;
	if (n == NULL || dest == NULL) {
		return false;
	}
	dest = shale_placement_target(server, dest);

	struct shale_floating_entry *floating = toplevel->floating_entry;
	struct shale_subspace *src =
	    floating != NULL ? floating->subspace : shale_node_owning_subspace(server, n);
	if (src == NULL || dest == NULL) {
		return false;
	}
	if (src == dest) {
		return true;
	}
	shale_placement_open(server, dest);
	shale_events_mark_window(toplevel);

	if (floating != NULL) {
		shale_placement_tell(toplevel);
		floating->subspace = dest;
		shale_placement_place(toplevel);
		if (toplevel->state == NODE_FULLSCREEN) {
			/* One that was a tile has its place there now. */
			shale_tree_relayout_monitor(server, src->monitor);
			shale_tree_relayout_monitor(server, dest->monitor);
		}
		shale_effects_apply_toplevel(toplevel);
		if (toplevel->scene_tree != NULL) {
			shale_toplevel_set_enabled(toplevel,
						   shale_node_drawn(floating->subspace, n));
		}
		shale_scene_restack(server);
		shale_pointer_rebase(server);
		return true;
	}

	shale_placement_tell_on(toplevel, dest);
	follow_move(server, toplevel, src);
	shale_pointer_rebase(server);
	return true;
}

struct shale_node *shale_tree_find_node(struct shale_server *server, uint32_t id) {
	for (struct shale_monitor *m = server->mon_head; m != NULL; m = m->next) {
		for (struct shale_subspace *d = m->subspace_head; d != NULL; d = d->next) {
			for (struct shale_node *n = shale_first_extrema(d->root); n != NULL;
			     n = shale_next_leaf(n, d->root)) {
				if (n->id == id) {
					return n;
				}
			}
		}
	}
	struct shale_floating_entry *entry;
	wl_list_for_each(entry, &server->floating.entries, link) {
		if (entry->toplevel->node != NULL && entry->toplevel->node->id == id) {
			return entry->toplevel->node;
		}
	}
	return NULL;
}

void shale_tree_for_each_leaf(struct shale_node *root, void (*fn)(struct shale_node *n, void *data),
			      void *data) {
	for (struct shale_node *n = shale_first_extrema(root); n != NULL;
	     n = shale_next_leaf(n, root)) {
		fn(n, data);
	}
}

double shale_tree_leaf_area(struct shale_node *n) {
	if (n == NULL) {
		return 0;
	}
	return (double)n->rectangle.width * (double)n->rectangle.height;
}

bool shale_tree_resize_tiled(struct shale_server *server, enum shale_dir dir, struct shale_node *n,
			     int delta) {
	shale_id split =
	    shale_core_node_find_split(&server->model, n->core_node, shale_direction_of(dir));
	if (split == 0) {
		return false;
	}
	shale_core_node_move_split(&server->model, split, delta); /* false: it is at the minimum */
	shale_tree_relayout_node(server, n);
	return true;
}

/* The one of `space` is a preselected space. The other one goes there, when it is a window. */
static void take_space(struct shale_server *server, struct shale_node *space,
		       struct shale_node *other) {
	if (space->space_of == other) {
		shale_core_node_cancel_preselect(&server->model, other->core_node);
	} else if (other->client != NULL) {
		shale_window_move_next_to(&server->model, other->client->core_window,
					  space->core_node);
	}
}

void shale_tree_swap_clients(struct shale_server *server, struct shale_node *a,
			     struct shale_node *b) {
	/* A swap across a shown and a hidden subspace moves the drawn state with the client. */
	struct shale_toplevel *moved[] = {a->client, b->client};
	struct shale_subspace *from[] = {a->subspace, b->subspace};
	if (a->space_of != NULL) {
		take_space(server, a, b);
	} else if (b->space_of != NULL) {
		take_space(server, b, a);
	} else {
		shale_core_node_swap(&server->model, a->core_node, b->core_node);
	}
	for (size_t i = 0; i < 2; i++) {
		if (moved[i] != NULL) {
			follow_move(server, moved[i], from[i]);
		}
	}
}

bool shale_tree_move_toplevel_next_to(struct shale_server *server, struct shale_toplevel *toplevel,
				      struct shale_node *target) {
	struct shale_subspace *from = toplevel->node->subspace;
	if (!shale_window_move_next_to(&server->model, toplevel->core_window, target->core_node)) {
		return false;
	}
	follow_move(server, toplevel, from);
	return true;
}

static enum shale_direction zone_side(enum shale_tiled_drop_zone zone) {
	switch (zone) {
	case SHALE_DROP_NORTH:
		return SHALE_NORTH;
	case SHALE_DROP_WEST:
		return SHALE_WEST;
	case SHALE_DROP_SOUTH:
		return SHALE_SOUTH;
	case SHALE_DROP_EAST:
	case SHALE_DROP_CENTER:
	default:
		return SHALE_EAST;
	}
}

bool shale_tree_can_move_toplevel_to_edge(struct shale_server *server,
					  struct shale_toplevel *toplevel,
					  struct shale_node *target,
					  enum shale_tiled_drop_zone zone) {
	return toplevel != NULL && target != NULL && target->client != NULL &&
	       zone != SHALE_DROP_CENTER &&
	       shale_window_can_move_beside(&server->model, toplevel->core_window,
					    target->client->core_window, zone_side(zone));
}

bool shale_tree_drop_toplevel(struct shale_server *server, struct shale_toplevel *toplevel,
			      struct shale_node *target, enum shale_tiled_drop_zone zone) {
	if (toplevel == NULL || toplevel->node == NULL || target == NULL ||
	    target == toplevel->node || target->client == NULL ||
	    !shale_node_is_tiled(toplevel->node) || /* it left the tree during the move */
	    !shale_node_is_tiled(target)) {
		return false;
	}
	if (zone == SHALE_DROP_CENTER) {
		shale_tree_swap_clients(server, toplevel->node, target);
		return true;
	}
	struct shale_subspace *from = toplevel->node->subspace;
	if (!shale_window_move_beside(&server->model, toplevel->core_window,
				      target->client->core_window, zone_side(zone))) {
		return false;
	}
	follow_move(server, toplevel, from);
	return true;
}

struct shale_node *shale_tree_drop_target_toward(struct shale_server *server,
						 struct shale_toplevel *toplevel,
						 enum shale_dir dir,
						 struct shale_subspace **empty) {
	*empty = NULL;
	struct shale_target target = {0};
	if (toplevel != NULL) {
		target = shale_window_find_target(&server->model, toplevel->core_window,
						  shale_direction_of(dir));
	}
	struct shale_toplevel *window = shale_placement_window(server, target.window);
	struct shale_monitor *m = shale_placement_monitor(server, target.monitor);
	if (window != NULL || m == NULL) {
		return window != NULL ? window->node : NULL;
	}
	if (m->subspace == NULL || m->subspace->root == NULL) {
		*empty = m->subspace != NULL ? m->subspace : &m->blank;
	}
	return NULL;
}

bool shale_tree_move_toplevel_dir(struct shale_server *server, struct shale_toplevel *toplevel,
				  enum shale_dir dir) {
	struct shale_subspace *empty = NULL;
	struct shale_node *target = shale_tree_drop_target_toward(server, toplevel, dir, &empty);
	if (empty != NULL) {
		return shale_tree_move_toplevel_to_subspace(server, toplevel, empty);
	}
	if (target == NULL) {
		return false;
	}
	struct shale_toplevel *other = target->client;
	struct shale_subspace *from = toplevel->node->subspace;
	if (!shale_window_move_toward(&server->model, toplevel->core_window,
				      shale_direction_of(dir))) {
		return false;
	}
	follow_move(server, toplevel, from);
	follow_move(server, other, other->node->subspace); /* they can have changed places */
	return true;
}

void shale_tree_set_fullscreen(struct shale_server *server, struct shale_toplevel *toplevel,
			       bool enable) {
	struct shale_node *n = toplevel->node;
	if (n == NULL) {
		return;
	}
	if ((toplevel->state == NODE_FULLSCREEN) == enable) {
		/* Repeated client requests must not overwrite the tiled
		 * restoration flag or convert a normal tiled window to float.
		 */
		shale_toplevel_set_fullscreen(toplevel, enable);
		return;
	}

	shale_toplevel_set_fullscreen(toplevel, enable);
	shale_events_mark_window(toplevel);

	if (enable) {
		shale_placement_tell(toplevel);
		bool was_tiled = toplevel->floating_entry == NULL;
		struct shale_subspace *d = shale_toplevel_subspace(toplevel);
		if (d == NULL) {
			d = shale_focused_subspace(server);
		}
		toplevel->fullscreen_from_tiled = was_tiled;
		toplevel->state = NODE_FULLSCREEN;
		if (was_tiled) {
			struct shale_floating_entry *entry = shale_xcalloc(1, sizeof(*entry));
			entry->toplevel = toplevel;
			entry->subspace = d;
			wl_list_insert(server->floating.entries.prev, &entry->link);
			toplevel->floating_entry = entry;
		}
		shale_placement_tell(toplevel); /* a sticky one stays on this subspace for now */
		if (was_tiled) {
			shale_tree_relayout_monitor(server, d != NULL ? d->monitor : NULL);
		}
		struct wlr_box box = shale_subspace_full_rect(d);
		shale_toplevel_apply_outer_box(toplevel, box);
		shale_border_update(toplevel, shale_toplevel_is_focused(server, toplevel));
		shale_effects_apply_toplevel(toplevel);
		shale_scene_restack(server);
		return;
	}

	if (toplevel->fullscreen_from_tiled) {
		toplevel->fullscreen_from_tiled = false;
		struct shale_subspace *restore_subspace = toplevel->floating_entry
							      ? toplevel->floating_entry->subspace
							      : shale_focused_subspace(server);
		end_floating(toplevel);
		toplevel->state = NODE_TILED;
		shale_tree_reattach_toplevel_on_subspace(server, toplevel, restore_subspace);
		shale_effects_apply_toplevel(toplevel);
		return;
	}

	toplevel->state = NODE_FLOATING;
	shale_window_set_fullscreen(&server->model, toplevel->core_window, false);
	struct wlr_box box = shale_placement_box(toplevel);
	if (toplevel->floating_entry != NULL) {
		toplevel->floating_entry->placed = box;
	}
	shale_toplevel_apply_outer_box(toplevel, box);
	shale_border_update(toplevel, shale_toplevel_is_focused(server, toplevel));
	shale_effects_apply_toplevel(toplevel);
	if (toplevel->flags & NODE_FLAG_STICKY) {
		shale_placement_place(toplevel); /* its monitor can show another subspace now */
	}
	shale_scene_restack(server);
}

void shale_tree_set_layer(struct shale_toplevel *toplevel, enum shale_layer layer) {
	if (toplevel == NULL) {
		return;
	}
	shale_events_mark_window(toplevel);
	toplevel->layer = layer;
	if (toplevel->node != NULL) {
		shale_scene_restack(toplevel->server);
	}
}

void shale_tree_set_flag(struct shale_toplevel *toplevel, unsigned int bit, bool value) {
	if (toplevel == NULL || (toplevel->node == NULL && toplevel->scratchpad_entry == NULL)) {
		return;
	}
	bool changed = ((toplevel->flags & bit) != 0) != value;
	shale_events_mark_window(toplevel);
	if (value) {
		toplevel->flags |= bit;
	} else {
		toplevel->flags &= ~bit;
	}
	if (toplevel->node == NULL) {
		return;
	}
	if (bit == NODE_FLAG_STICKY && changed) {
		bool restore =
		    value && toplevel->state == NODE_FULLSCREEN && toplevel->fullscreen_from_tiled;
		if (restore) {
			shale_tree_set_fullscreen(toplevel->server, toplevel, false);
		}
		if (value && toplevel->state != NODE_FULLSCREEN) {
			shale_tree_float_toplevel(toplevel->server, toplevel);
			toplevel->flags |= bit; /* its place in the tree took it */
		}
		if (restore) {
			shale_tree_set_fullscreen(toplevel->server, toplevel, true);
		}
		shale_placement_place(toplevel);
	}
	if (bit == NODE_FLAG_HIDDEN) {
		struct shale_subspace *d = shale_toplevel_subspace(toplevel);
		shale_placement_tell(toplevel);
		shale_toplevel_set_enabled(toplevel, shale_node_drawn(d, toplevel->node));
		shale_effects_apply_toplevel(toplevel);
		if (changed) {
			shale_pointer_rebase(toplevel->server);
		}
	}
	if (bit == NODE_FLAG_BORDERLESS && changed && toplevel->xwayland_surface == NULL) {
		/* The content takes the room of the border, or gives it back. X11 windows do this
		 * in shale_xwayland_reconfigure_decorations. */
		shale_toplevel_apply_outer_box(toplevel, toplevel->node->rectangle);
		shale_border_update(toplevel,
				    shale_toplevel_is_focused(toplevel->server, toplevel));
	}
	if (bit == NODE_FLAG_URGENT && changed) {
		shale_border_update(toplevel,
				    shale_toplevel_is_focused(toplevel->server, toplevel));
	}
}
