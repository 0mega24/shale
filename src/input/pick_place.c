// SPDX-License-Identifier: BSD-2-Clause
/* Keyboard drag-and-drop for tiled windows. The first direction picks the
 * drop target the way pointer travel would, the second picks the zone on it
 * (an edge, t for its tabs, or Space/Enter for the centre swap). It shows the same preview
 * rectangle as a pointer drag and commits through the shared drop. The letters
 * of the keys are drawn by a shell, from the record of the mode in the stream. */
#include <xkbcommon/xkbcommon.h>

#include "base/geometry.h"
#include "events/changed.h"
#include "shale.h"

/* The centre stands for Space and Enter. */
static bool keysym_zone(xkb_keysym_t sym, enum shale_tiled_drop_zone *zone) {
	switch (sym) {
	case XKB_KEY_h:
	case XKB_KEY_Left:
		*zone = SHALE_DROP_WEST;
		return true;
	case XKB_KEY_j:
	case XKB_KEY_Down:
		*zone = SHALE_DROP_SOUTH;
		return true;
	case XKB_KEY_k:
	case XKB_KEY_Up:
		*zone = SHALE_DROP_NORTH;
		return true;
	case XKB_KEY_l:
	case XKB_KEY_Right:
		*zone = SHALE_DROP_EAST;
		return true;
	case XKB_KEY_space:
	case XKB_KEY_Return:
	case XKB_KEY_KP_Enter:
		*zone = SHALE_DROP_CENTER;
		return true;
	case XKB_KEY_t:
		*zone = SHALE_DROP_TABS;
		return true;
	default:
		return false;
	}
}

static struct shale_toplevel *mover(struct shale_server *server) {
	return shale_placement_window(server, server->pick_place.window);
}

/* Not after it left the tree, or went away with its monitor. */
static bool takes_part(const struct shale_toplevel *toplevel) {
	return toplevel != NULL && shale_toplevel_is_tiled(toplevel) &&
	       shale_toplevel_drawn(toplevel);
}

/* A column that is not in view is a target too. */
static bool is_target(const struct shale_toplevel *toplevel) {
	return takes_part(toplevel) || (toplevel != NULL && shale_toplevel_out_of_view(toplevel));
}

/* A column that is out of view, or partly, counts as if it stood at that edge of the subspace:
 * there the user sees the preview and the letters. */
static struct wlr_box target_box(const struct shale_toplevel *target) {
	const struct shale_server *server = target->server;
	shale_id d = shale_toplevel_subspace(target);
	return shale_subspace_pans(server, d)
		   ? fit_box_to_bounds(
			 target->box,
			 shale_columns_view(server, d, shale_toplevel_monitor(server, target)))
		   : target->box;
}

bool shale_pick_place_has_target(const struct shale_server *server) {
	return server->pick_place.target_id != 0 || server->pick_place.target_monitor != 0;
}

struct wlr_box shale_pick_place_box(struct shale_server *server, enum shale_tiled_drop_zone zone) {
	const struct shale_pick_place *state = &server->pick_place;
	const struct wlr_box nothing = {0};
	if (state->target_monitor != 0) {
		return zone == SHALE_DROP_CENTER
			   ? shale_tiled_empty_drop_box(server, state->target_monitor)
			   : nothing;
	}
	struct shale_toplevel *moving = mover(server);
	if (state->target_id != 0) {
		struct shale_toplevel *target = shale_placement_window(server, state->target_id);
		if (target != NULL && zone == SHALE_DROP_TABS) {
			return shale_tabs_drop_box(moving, target, target_box(target));
		}
		if (target == NULL ||
		    (zone != SHALE_DROP_CENTER &&
		     !shale_tree_can_move_toplevel_to_edge(server, moving, target, zone))) {
			return nothing;
		}
		return shale_tiled_zone_box(target_box(target), zone);
	}
	if (zone == SHALE_DROP_CENTER || zone == SHALE_DROP_TABS) {
		return nothing;
	}
	shale_id empty = 0;
	struct shale_toplevel *target =
	    shale_tree_drop_target_toward(server, moving, (enum shale_direction)(zone - 1), &empty);
	if (target != NULL) {
		return target_box(target);
	}
	return empty != 0 ? shale_monitor_free_rect(server, empty) : nothing;
}

void shale_pick_place_cancel(struct shale_server *server) {
	if (!server->pick_place.active) {
		return;
	}
	server->pick_place = (struct shale_pick_place){0};
	shale_drop_preview_end(server);
	shale_events_changed(server, SHALE_EVENTS_PICK_PLACE);
}

static void show_preview(struct shale_server *server) {
	struct shale_pick_place *state = &server->pick_place;
	bool empty = state->target_monitor != 0;
	shale_id d =
	    empty ? shale_monitor_subspace(server, state->target_monitor)
		  : shale_toplevel_subspace(shale_placement_window(server, state->target_id));
	state->preview = shale_pick_place_box(server, SHALE_DROP_CENTER);
	shale_drop_preview_show(server, d, state->preview, empty);
}

static bool select_target(struct shale_server *server, enum shale_direction dir) {
	struct shale_pick_place *state = &server->pick_place;
	shale_id empty = 0;
	struct shale_toplevel *target =
	    shale_tree_drop_target_toward(server, mover(server), dir, &empty);
	if (target == NULL && empty == 0) {
		return false;
	}
	state->target_id = target != NULL ? target->id : 0;
	state->target_monitor = empty;
	show_preview(server);
	shale_events_changed(server, SHALE_EVENTS_PICK_PLACE);
	return true;
}

static void forget_target(struct shale_server *server) {
	server->pick_place.target_id = 0;
	server->pick_place.target_monitor = 0;
	shale_drop_preview_hide(server);
	shale_events_changed(server, SHALE_EVENTS_PICK_PLACE);
}

bool shale_pick_place_update(struct shale_server *server) {
	const struct shale_pick_place *state = &server->pick_place;
	if (!state->active) {
		return false;
	}
	if (!takes_part(mover(server))) {
		shale_pick_place_cancel(server);
		return true;
	}
	if (!shale_pick_place_has_target(server)) {
		return false;
	}
	shale_id m = state->target_monitor;
	if (m != 0 ? !shale_monitor_live(server, m) ||
			 shale_subspace_shows_tiles(server, shale_monitor_subspace(server, m))
		   : !is_target(shale_placement_window(server, state->target_id))) {
		forget_target(server);
		return true;
	}
	struct wlr_box box = shale_pick_place_box(server, SHALE_DROP_CENTER);
	if (wlr_box_equal(&box, &state->preview)) {
		return false;
	}
	show_preview(server);
	return true;
}

static void commit(struct shale_server *server, enum shale_tiled_drop_zone zone) {
	struct shale_pick_place state = server->pick_place;
	struct shale_toplevel *moving = mover(server);
	shale_pick_place_cancel(server);
	if (moving == NULL) {
		return;
	}
	bool moved = false;
	if (state.target_id != 0) {
		struct shale_toplevel *target = shale_placement_window(server, state.target_id);
		moved = target != NULL && shale_tree_drop_toplevel(server, moving, target, zone);
	} else {
		moved = shale_tree_drop_on_monitor(server, moving, state.target_monitor);
	}
	if (moved) {
		shale_focus_moved_toplevel(server, moving);
	}
}

bool shale_pick_place_begin(struct shale_server *server, struct shale_toplevel *toplevel,
			    int first_dir, char *err, size_t errlen) {
	if (!takes_part(toplevel)) {
		snprintf(err, errlen, "--pick-place needs a tiled window that a monitor shows");
		return false;
	}
	if (shale_input_is_modal(server) || server->cursor_mode != SHALE_CURSOR_PASSTHROUGH) {
		snprintf(err, errlen, "the lock, the Overview or a drag has the keys");
		return false;
	}
	shale_pick_place_cancel(server);
	shale_drop_preview_begin(server);
	server->pick_place = (struct shale_pick_place){
	    .active = true,
	    .window = toplevel->id,
	};
	shale_events_changed(server, SHALE_EVENTS_PICK_PLACE);
	if (first_dir >= 0 && !select_target(server, (enum shale_direction)first_dir)) {
		shale_pick_place_cancel(server);
		snprintf(err, errlen, "no window and no empty monitor in that direction");
		return false;
	}
	return true;
}

bool shale_pick_place_handle_key(struct shale_server *server, xkb_keysym_t sym, bool released) {
	if (!server->pick_place.active) {
		return false;
	}
	if (released) {
		return true;
	}
	bool targeted = shale_pick_place_has_target(server);
	enum shale_tiled_drop_zone zone;
	if (sym == XKB_KEY_Escape) {
		shale_pick_place_cancel(server);
	} else if (sym == XKB_KEY_BackSpace && targeted) {
		forget_target(server);
	} else if (keysym_zone(sym, &zone)) {
		/* A direction without a target, and an edge that would not change the layout, do
		 * nothing. An empty monitor takes each key. */
		if (!targeted && zone == SHALE_DROP_CENTER) {
			shale_pick_place_cancel(server);
		} else if (!targeted && zone != SHALE_DROP_TABS) {
			select_target(server, (enum shale_direction)(zone - 1));
		} else if (server->pick_place.target_monitor != 0 ||
			   (targeted && shale_pick_place_box(server, zone).width > 0)) {
			commit(server, zone);
		}
	}
	/* Modifiers and unrelated keys stay inside the mode. */
	return true;
}
