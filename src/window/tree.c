// SPDX-License-Identifier: BSD-2-Clause
/* The commands on tiled windows. Core decides (src/core/model.h). Then the boxes follow, with
 * shale_tree_relayout_monitor. */
#include <stdlib.h>
#include <stdio.h>
#include <string.h>
#include <wlr/types/wlr_output.h>

#include "base/geometry.h"
#include "shale.h"
#include "render/fx/scene.h"

void scene_rect_color_apply_opacity(float color[4], double opacity) {
	if (opacity < 0.0) {
		opacity = 0.0;
	} else if (opacity > 1.0) {
		opacity = 1.0;
	}
	color[3] *= (float)opacity;
	for (int i = 0; i < 3; i++) {
		color[i] *= color[3];
	}
}

double subspace_effective_opacity(struct shale_server *server, shale_id d) {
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
						  struct shale_toplevel *toplevel, shale_id d,
						  struct wlr_box box, bool log_overflow) {
	if (server == NULL || toplevel == NULL || d == 0 || toplevel->floating_entry != NULL) {
		return false;
	}
	struct shale_floating_entry *entry = shale_xcalloc(1, sizeof(*entry));
	toplevel->state = NODE_FLOATING;
	toplevel->box = fit_box_to_bounds(box, shale_subspace_layout_rect(server, d));
	if (shale_toplevel_subspace(toplevel) == 0) {
		shale_placement_open_window(toplevel, d, SHALE_WINDOW_FLOATING);
	}

	shale_toplevel_apply_outer_box(toplevel, toplevel->box);
	shale_border_update(toplevel, false);
	shale_effects_apply_toplevel(toplevel);

	entry->toplevel = toplevel;
	wl_list_insert(server->floating.entries.prev, &entry->link);
	toplevel->floating_entry = entry;
	shale_placement_tell(toplevel);
	shale_scene_restack(server);

	if (log_overflow) {
		shale_log_info("bsp: subspace 0x%x is full (min window size reached), "
			       "window 0x%x floats instead of tiling",
			       d, toplevel->id);
	}

	shale_events_mark_window(toplevel);
	return true;
}

static void insert_floating_toplevel_on_subspace(struct shale_server *server,
						 struct shale_toplevel *toplevel, shale_id d) {
	shale_tree_add_floating_toplevel_on_subspace(
	    server, toplevel, d, default_floating_box(server, toplevel, d), true);
}

shale_id shale_part_subspace(struct shale_server *server, struct shale_part part) {
	const struct shale_toplevel *window = shale_placement_window(server, part.window);
	return window != NULL ? shale_toplevel_subspace(window)
			      : shale_part_find_subspace(&server->model, part);
}

bool shale_toplevel_is_tiled(const struct shale_toplevel *toplevel) {
	return shale_toplevel_subspace(toplevel) != 0 &&
	       (toplevel->state == NODE_TILED || toplevel->state == NODE_PSEUDO_TILED);
}

struct shale_part shale_toplevel_part(const struct shale_toplevel *toplevel) {
	return shale_part_find(&toplevel->server->model, toplevel->id);
}

bool shale_subspace_shows_tiles(const struct shale_server *server, shale_id d) {
	return shale_core_subspace_next_part(&server->model, d, 0).id != 0;
}

bool shale_subspace_is_monocle(const struct shale_server *server, shale_id d) {
	const struct shale_core_subspace *subspace = shale_core_subspace_find(&server->model, d);
	return subspace != NULL && subspace->layout == SHALE_LAYOUT_MONOCLE;
}

struct wlr_box shale_tree_next_box(struct shale_server *server, struct shale_toplevel *toplevel,
				   shale_id d) {
	struct shale_box next;
	if (!shale_core_subspace_find_next_box(&server->model, d, &next)) {
		return box_inset(default_floating_box(server, toplevel, d),
				 shale_subspace_border_width(server, d));
	}
	const struct shale_core_subspace_place *place =
	    &server->model.now.subspaces[shale_id_row(d)];
	struct wlr_box box = {next.x, next.y, next.width, next.height}, area = box;
	if (shale_subspace_shows_tiles(server, d)) {
		area = (struct wlr_box){place->area.x, place->area.y, place->area.width,
					place->area.height};
	}
	return box_inset(shale_layout_cell(server, d, area, box),
			 shale_toplevel_border_width_on(toplevel, d));
}

void shale_tree_insert_toplevel_on_subspace(struct shale_server *server,
					    struct shale_toplevel *toplevel, shale_id d) {
	toplevel->state = NODE_TILED;
	if (!shale_placement_open_window(toplevel, d, SHALE_WINDOW_TILED)) {
		insert_floating_toplevel_on_subspace(server, toplevel, d);
		return;
	}
	shale_tree_relayout_monitor(server, shale_subspace_monitor(server, d));
	shale_events_mark_window(toplevel);
}

void shale_tree_insert_toplevel(struct shale_server *server, struct shale_toplevel *toplevel) {
	shale_tree_insert_toplevel_on_subspace(server, toplevel,
					       shale_placement_open_blank(server, server->mon));
}

/* The window is in no list of floating windows any more. */
static void end_floating(struct shale_toplevel *toplevel) {
	if (toplevel->floating_entry != NULL) {
		wl_list_remove(&toplevel->floating_entry->link);
		free(toplevel->floating_entry);
		toplevel->floating_entry = NULL;
	}
}

void shale_tree_remove_toplevel(struct shale_server *server, struct shale_toplevel *toplevel,
				bool to_scratchpad) {
	shale_id d = shale_toplevel_subspace(toplevel);
	end_floating(toplevel);
	if (d == 0) {
		return;
	}
	shale_events_mark_window(toplevel);
	if (to_scratchpad) {
		shale_placement_make_scratch(toplevel);
	} else {
		shale_placement_close_window(toplevel);
	}
	shale_tree_relayout_monitor(server, shale_subspace_monitor(server, d));
}

bool shale_tree_float_toplevel(struct shale_server *server, struct shale_toplevel *toplevel) {
	shale_id owner = shale_toplevel_subspace(toplevel);
	if (owner == 0) {
		return false;
	}
	if (toplevel->state == NODE_FLOATING) {
		return true;
	}
	toplevel->state = NODE_FLOATING;
	shale_events_mark_window(toplevel);
	struct wlr_box box = default_floating_box(server, toplevel, owner);
	shale_toplevel_apply_outer_box(toplevel, box);
	shale_border_update(toplevel, shale_toplevel_is_focused(server, toplevel));
	shale_effects_apply_toplevel(toplevel);

	struct shale_floating_entry *entry = shale_xcalloc(1, sizeof(*entry));
	entry->toplevel = toplevel;
	wl_list_insert(server->floating.entries.prev, &entry->link);
	toplevel->floating_entry = entry;
	shale_placement_tell(toplevel); /* it keeps its cell as its place in the tree */
	shale_tree_relayout_monitor(server, shale_subspace_monitor(server, owner));
	shale_scene_restack(server);
	return true;
}

bool shale_tree_insert_receptacle(struct shale_server *server) {
	shale_id d = shale_focused_subspace(server);
	shale_id cell = shale_core_subspace_insert_empty_cell(&server->model, d, 0, true);
	shale_core_node_choose(&server->model, cell);
	shale_tree_relayout_monitor(server, shale_subspace_monitor(server, d));
	return cell != 0;
}

bool shale_tree_insert_void(struct shale_server *server, shale_id d, struct shale_part target) {
	if (target.id != 0) {
		d = shale_part_subspace(server, target);
	}
	if (d == 0) {
		return false;
	}
	shale_id cell = shale_core_subspace_insert_empty_cell(&server->model, d, target.id, false);
	shale_tree_relayout_monitor(server, shale_subspace_monitor(server, d));
	return cell != 0;
}

bool shale_tree_split_leaf_even(struct shale_server *server, enum shale_dir dir,
				struct shale_part target, int count) {
	bool split =
	    target.node != 0 && target.kind != SHALE_PART_SPLIT &&
	    shale_core_node_split_even(&server->model, target.id, shale_direction_of(dir), count);
	shale_tree_relayout_part(server, target);
	return split;
}

void shale_tree_preselect(struct shale_server *server, struct shale_part target,
			  const enum shale_dir *dir, const double *ratio) {
	const struct shale_core_node *cell = shale_core_node_find(&server->model, target.node);
	bool has = cell->preselected;
	enum shale_direction side = has ? cell->preselect_direction : SHALE_EAST;
	double share = has ? cell->preselect_ratio : 0.5;
	shale_core_node_preselect(&server->model, cell->id,
				  dir != NULL ? shale_direction_of(*dir) : side,
				  ratio != NULL ? *ratio : share);
	shale_tree_relayout_part(server, target);
}

bool shale_toplevel_drawn(const struct shale_toplevel *toplevel) {
	shale_id d = shale_toplevel_subspace(toplevel);
	return d != 0 && shale_subspace_shown(toplevel->server, d) &&
	       shale_monitor_live(shale_subspace_monitor(toplevel->server, d)) &&
	       !(toplevel->flags & NODE_FLAG_HIDDEN);
}

/* After core moved a tiled window, maybe to another subspace. */
static void follow_move(struct shale_server *server, struct shale_toplevel *toplevel,
			shale_id from) {
	shale_events_mark_window(toplevel);
	shale_tree_relayout_monitor(server,
				    from != 0 ? shale_subspace_monitor(server, from) : NULL);
	shale_id to = shale_toplevel_subspace(toplevel);
	if (to != 0 && (from == 0 || shale_subspace_monitor(server, to) !=
					 shale_subspace_monitor(server, from))) {
		shale_tree_relayout_monitor(server, shale_subspace_monitor(server, to));
	}
	if (toplevel->scene_tree == NULL) {
		return;
	}
	bool was_visible = toplevel->scene_tree->node.enabled;
	bool visible = shale_toplevel_drawn(toplevel);
	shale_toplevel_set_enabled(toplevel, visible);
	if (was_visible && !visible) {
		shale_pointer_rebase(server);
	}
}

bool shale_tree_reattach_toplevel_on_subspace(struct shale_server *server,
					      struct shale_toplevel *toplevel, shale_id subspace) {
	if (shale_toplevel_subspace(toplevel) == 0 || subspace == 0) {
		return false;
	}
	toplevel->flags &= ~(unsigned int)NODE_FLAG_STICKY; /* only a floating window is */
	/* It gets the cell that it left, or a new one. */
	shale_placement_move(toplevel, subspace);
	follow_move(server, toplevel, 0);
	return true;
}

bool shale_tree_reattach_toplevel(struct shale_server *server, struct shale_toplevel *toplevel) {
	end_floating(toplevel);
	return shale_tree_reattach_toplevel_on_subspace(server, toplevel,
							shale_toplevel_subspace(toplevel));
}

bool shale_tree_move_toplevel_to_subspace(struct shale_server *server,
					  struct shale_toplevel *toplevel, shale_id dest) {
	shale_id src = shale_toplevel_subspace(toplevel);
	if (src == 0 || dest == 0) {
		return false;
	}
	if (src == dest) {
		return true;
	}
	shale_placement_open(server, dest);

	if (toplevel->floating_entry != NULL) {
		shale_placement_tell(toplevel);
		shale_placement_move(toplevel, dest);
		shale_placement_place(toplevel);
		if (toplevel->state == NODE_FULLSCREEN) {
			/* One that was a tile has its place there now. */
			shale_tree_relayout_monitor(server, shale_subspace_monitor(server, src));
			shale_tree_relayout_monitor(server, shale_subspace_monitor(server, dest));
		}
		shale_effects_apply_toplevel(toplevel);
		if (toplevel->scene_tree != NULL) {
			shale_toplevel_set_enabled(toplevel, shale_toplevel_drawn(toplevel));
		}
		shale_scene_restack(server);
		shale_pointer_rebase(server);
		return true;
	}

	shale_placement_move(toplevel, dest);
	follow_move(server, toplevel, src);
	shale_pointer_rebase(server);
	return true;
}

bool shale_tree_resize_tiled(struct shale_server *server, enum shale_dir dir,
			     struct shale_part target, int delta) {
	shale_id edge =
	    shale_core_node_find_edge(&server->model, target.node, shale_direction_of(dir), 0);
	if (edge == 0) {
		return false;
	}
	shale_core_node_move_edge(&server->model, edge, delta); /* false: it is at the minimum */
	shale_tree_relayout_part(server, target);
	return true;
}

void shale_tree_swap(struct shale_server *server, struct shale_part a, struct shale_part b) {
	/* A swap across a shown and a hidden subspace moves the drawn state with the window. */
	struct shale_toplevel *moved[] = {shale_placement_window(server, a.window),
					  shale_placement_window(server, b.window)};
	shale_id from[] = {shale_part_subspace(server, a), shale_part_subspace(server, b)};
	shale_core_node_swap(&server->model, a.id, b.id);
	for (size_t i = 0; i < 2; i++) {
		if (moved[i] != NULL) {
			follow_move(server, moved[i], from[i]);
		}
	}
	shale_overview_request_rebuild(server);
}

bool shale_tree_move_toplevel_next_to(struct shale_server *server, struct shale_toplevel *toplevel,
				      struct shale_part target) {
	shale_id from = shale_toplevel_subspace(toplevel);
	if (!shale_window_move_next_to(&server->model, toplevel->id, target.id)) {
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
					  struct shale_toplevel *target,
					  enum shale_tiled_drop_zone zone) {
	return toplevel != NULL && target != NULL && zone != SHALE_DROP_CENTER &&
	       shale_window_can_move_beside(&server->model, toplevel->id, target->id,
					    zone_side(zone));
}

bool shale_tree_drop_toplevel(struct shale_server *server, struct shale_toplevel *toplevel,
			      struct shale_toplevel *target, enum shale_tiled_drop_zone zone) {
	if (toplevel == NULL || target == NULL || target == toplevel ||
	    !shale_toplevel_is_tiled(toplevel) || /* it left the tree during the move */
	    !shale_toplevel_is_tiled(target)) {
		return false;
	}
	if (zone == SHALE_DROP_CENTER) {
		shale_tree_swap(server, shale_toplevel_part(toplevel), shale_toplevel_part(target));
		return true;
	}
	shale_id from = shale_toplevel_subspace(toplevel);
	if (!shale_window_move_beside(&server->model, toplevel->id, target->id, zone_side(zone))) {
		return false;
	}
	follow_move(server, toplevel, from);
	return true;
}

bool shale_tree_drop_on_monitor(struct shale_server *server, struct shale_toplevel *toplevel,
				struct shale_monitor *m) {
	shale_id d = m != NULL ? shale_monitor_subspace(m) : 0;
	if ((d != 0 && shale_subspace_shows_tiles(server, d)) ||
	    (d == 0 && !shale_monitor_live(m))) {
		return false;
	}
	return shale_tree_move_toplevel_to_subspace(server, toplevel,
						    shale_placement_open_blank(server, m));
}

struct shale_toplevel *shale_tree_drop_target_toward(struct shale_server *server,
						     struct shale_toplevel *toplevel,
						     enum shale_dir dir,
						     struct shale_monitor **empty) {
	*empty = NULL;
	struct shale_target target = {0};
	if (toplevel != NULL) {
		target =
		    shale_window_find_target(&server->model, toplevel->id, shale_direction_of(dir));
	}
	struct shale_toplevel *window = shale_placement_window(server, target.window);
	struct shale_monitor *m = shale_placement_monitor(server, target.monitor);
	if (window == NULL && m != NULL) {
		shale_id d = shale_monitor_subspace(m);
		if (d == 0 || !shale_subspace_shows_tiles(server, d)) {
			*empty = m;
		}
	}
	return window;
}

bool shale_tree_move_toplevel_dir(struct shale_server *server, struct shale_toplevel *toplevel,
				  enum shale_dir dir) {
	struct shale_monitor *empty = NULL;
	shale_id from = shale_toplevel_subspace(toplevel);
	struct shale_toplevel *other = shale_tree_drop_target_toward(server, toplevel, dir, &empty);
	if (empty != NULL) {
		return shale_tree_drop_on_monitor(server, toplevel, empty);
	}
	if (other == NULL ||
	    !shale_window_move_toward(&server->model, toplevel->id, shale_direction_of(dir))) {
		return false;
	}
	follow_move(server, toplevel, from);
	follow_move(server, other,
		    shale_toplevel_subspace(other)); /* they can have changed places */
	return true;
}

void shale_tree_set_fullscreen(struct shale_server *server, struct shale_toplevel *toplevel,
			       bool enable) {
	shale_id d = shale_toplevel_subspace(toplevel);
	if (d == 0) {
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
		toplevel->fullscreen_from_tiled = was_tiled;
		toplevel->state = NODE_FULLSCREEN;
		if (was_tiled) {
			struct shale_floating_entry *entry = shale_xcalloc(1, sizeof(*entry));
			entry->toplevel = toplevel;
			wl_list_insert(server->floating.entries.prev, &entry->link);
			toplevel->floating_entry = entry;
		}
		shale_placement_tell(toplevel); /* a sticky one stays on this subspace for now */
		if (was_tiled) {
			shale_tree_relayout_monitor(server, shale_subspace_monitor(server, d));
		}
		struct wlr_box box = shale_subspace_full_rect(server, d);
		shale_toplevel_apply_outer_box(toplevel, box);
		shale_border_update(toplevel, shale_toplevel_is_focused(server, toplevel));
		shale_effects_apply_toplevel(toplevel);
		shale_scene_restack(server);
		return;
	}

	if (toplevel->fullscreen_from_tiled) {
		toplevel->fullscreen_from_tiled = false;
		end_floating(toplevel);
		toplevel->state = NODE_TILED;
		shale_tree_reattach_toplevel_on_subspace(server, toplevel, d);
		shale_effects_apply_toplevel(toplevel);
		return;
	}

	toplevel->state = NODE_FLOATING;
	shale_window_set_fullscreen(&server->model, toplevel->id, false);
	struct wlr_box box = shale_placement_box(toplevel);
	if (toplevel->floating_entry != NULL) {
		shale_placement_note(toplevel, box);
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
	if (shale_toplevel_subspace(toplevel) != 0) {
		shale_scene_restack(toplevel->server);
	}
}

void shale_tree_set_flag(struct shale_toplevel *toplevel, unsigned int bit, bool value) {
	if (toplevel == NULL ||
	    (shale_toplevel_subspace(toplevel) == 0 && toplevel->scratchpad_entry == NULL)) {
		return;
	}
	bool changed = ((toplevel->flags & bit) != 0) != value;
	shale_events_mark_window(toplevel);
	if (value) {
		toplevel->flags |= bit;
	} else {
		toplevel->flags &= ~bit;
	}
	if (shale_toplevel_subspace(toplevel) == 0) {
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
		}
		if (restore) {
			shale_tree_set_fullscreen(toplevel->server, toplevel, true);
		}
		if (value) { /* its place in the tree took it */
			toplevel->flags |= bit;
		}
		shale_placement_place(toplevel);
	}
	if (bit == NODE_FLAG_HIDDEN) {
		shale_placement_tell(toplevel);
		shale_toplevel_set_enabled(toplevel, shale_toplevel_drawn(toplevel));
		shale_effects_apply_toplevel(toplevel);
		if (changed) {
			shale_pointer_rebase(toplevel->server);
		}
	}
	if (bit == NODE_FLAG_BORDERLESS && changed && toplevel->xwayland_surface == NULL) {
		/* The content takes the room of the border, or gives it back. X11 windows do this
		 * in shale_xwayland_reconfigure_decorations. */
		shale_toplevel_apply_outer_box(toplevel, toplevel->box);
		shale_border_update(toplevel,
				    shale_toplevel_is_focused(toplevel->server, toplevel));
	}
	if (bit == NODE_FLAG_URGENT && changed) {
		shale_border_update(toplevel,
				    shale_toplevel_is_focused(toplevel->server, toplevel));
	}
}
