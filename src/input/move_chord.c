// SPDX-License-Identifier: BSD-2-Clause
/* Keyboard drag-and-drop for tiled windows. The first direction picks the
 * drop target the way pointer travel would, the second picks the zone on it
 * (an edge, or Space/Enter for the centre swap). It shows the same preview
 * rectangle as a pointer drag and commits through the shared drop. The letters
 * of the keys are drawn by a shell, from the record of the mode in the stream. */
#include <xkbcommon/xkbcommon.h>

#include "base/geometry.h"
#include "events/mark.h"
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
	default:
		return false;
	}
}

static struct shale_toplevel *mover(struct shale_server *server) {
	return shale_placement_window(server, server->move_chord.window);
}

/* Not after it left the tree, or went away with its monitor. */
static bool takes_part(const struct shale_toplevel *toplevel) {
	return toplevel != NULL && shale_toplevel_is_tiled(toplevel) &&
	       shale_toplevel_drawn(toplevel);
}

/* A column that is not in view is a target too. */
static bool is_target(const struct shale_toplevel *toplevel) {
	return takes_part(toplevel) ||
	       (toplevel != NULL && shale_toplevel_is_scrolled_out(toplevel));
}

/* A column that is out of view, or partly, counts as if it stood at that edge of the subspace:
 * there the user sees the preview and the letters. */
static struct wlr_box target_box(const struct shale_toplevel *target) {
	const struct shale_server *server = target->server;
	shale_id d = shale_toplevel_subspace(target);
	return shale_subspace_scrolls(server, d)
		   ? fit_box_to_bounds(
			 target->box,
			 shale_row_view(server, d, shale_toplevel_monitor(server, target)))
		   : target->box;
}

bool shale_move_chord_has_target(const struct shale_server *server) {
	return server->move_chord.target_id != 0 || server->move_chord.target_monitor != 0;
}

struct wlr_box shale_move_chord_box(struct shale_server *server, enum shale_tiled_drop_zone zone) {
	const struct shale_move_chord *chord = &server->move_chord;
	const struct wlr_box nothing = {0};
	if (chord->target_monitor != 0) {
		return zone == SHALE_DROP_CENTER
			   ? shale_tiled_empty_drop_box(server, chord->target_monitor)
			   : nothing;
	}
	struct shale_toplevel *moving = mover(server);
	if (chord->target_id != 0) {
		struct shale_toplevel *target = shale_placement_window(server, chord->target_id);
		if (target == NULL ||
		    (zone != SHALE_DROP_CENTER &&
		     !shale_tree_can_move_toplevel_to_edge(server, moving, target, zone))) {
			return nothing;
		}
		return shale_tiled_zone_box(target_box(target), zone);
	}
	if (zone == SHALE_DROP_CENTER) {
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

void shale_move_chord_cancel(struct shale_server *server) {
	if (!server->move_chord.active) {
		return;
	}
	server->move_chord = (struct shale_move_chord){0};
	shale_tiled_move_preview_end(server);
	shale_events_mark(server, SHALE_EVENTS_MOVE);
}

static void show_preview(struct shale_server *server) {
	struct shale_move_chord *chord = &server->move_chord;
	bool empty = chord->target_monitor != 0;
	shale_id d =
	    empty ? shale_monitor_subspace(server, chord->target_monitor)
		  : shale_toplevel_subspace(shale_placement_window(server, chord->target_id));
	chord->preview = shale_move_chord_box(server, SHALE_DROP_CENTER);
	shale_tiled_move_preview_show(server, d, chord->preview, empty);
}

static bool select_target(struct shale_server *server, enum shale_direction dir) {
	struct shale_move_chord *chord = &server->move_chord;
	shale_id empty = 0;
	struct shale_toplevel *target =
	    shale_tree_drop_target_toward(server, mover(server), dir, &empty);
	if (target == NULL && empty == 0) {
		return false;
	}
	chord->target_id = target != NULL ? target->id : 0;
	chord->target_monitor = empty;
	show_preview(server);
	shale_events_mark(server, SHALE_EVENTS_MOVE);
	return true;
}

static void forget_target(struct shale_server *server) {
	server->move_chord.target_id = 0;
	server->move_chord.target_monitor = 0;
	shale_tiled_move_preview_hide(server);
	shale_events_mark(server, SHALE_EVENTS_MOVE);
}

bool shale_move_chord_update(struct shale_server *server) {
	const struct shale_move_chord *chord = &server->move_chord;
	if (!chord->active) {
		return false;
	}
	if (!takes_part(mover(server))) {
		shale_move_chord_cancel(server);
		return true;
	}
	if (!shale_move_chord_has_target(server)) {
		return false;
	}
	shale_id m = chord->target_monitor;
	if (m != 0 ? !shale_monitor_live(server, m) ||
			 shale_subspace_shows_tiles(server, shale_monitor_subspace(server, m))
		   : !is_target(shale_placement_window(server, chord->target_id))) {
		forget_target(server);
		return true;
	}
	struct wlr_box box = shale_move_chord_box(server, SHALE_DROP_CENTER);
	if (wlr_box_equal(&box, &chord->preview)) {
		return false;
	}
	show_preview(server);
	return true;
}

static void commit(struct shale_server *server, enum shale_tiled_drop_zone zone) {
	struct shale_move_chord chord = server->move_chord;
	struct shale_toplevel *moving = mover(server);
	shale_move_chord_cancel(server);
	if (moving == NULL) {
		return;
	}
	bool moved = false;
	if (chord.target_id != 0) {
		struct shale_toplevel *target = shale_placement_window(server, chord.target_id);
		moved = target != NULL && shale_tree_drop_toplevel(server, moving, target, zone);
	} else {
		moved = shale_tree_drop_on_monitor(server, moving, chord.target_monitor);
	}
	if (moved) {
		shale_focus_moved_toplevel(server, moving);
	}
}

bool shale_move_chord_begin(struct shale_server *server, struct shale_toplevel *toplevel,
			    int first_dir, char *err, size_t errlen) {
	if (!takes_part(toplevel)) {
		snprintf(err, errlen, "chord moves need a tiled window that a monitor shows");
		return false;
	}
	if (shale_input_is_modal(server) || server->cursor_mode != SHALE_CURSOR_PASSTHROUGH) {
		snprintf(err, errlen, "another modal interaction is active");
		return false;
	}
	shale_move_chord_cancel(server);
	shale_tiled_move_preview_begin(server);
	server->move_chord = (struct shale_move_chord){
	    .active = true,
	    .window = toplevel->id,
	};
	shale_events_mark(server, SHALE_EVENTS_MOVE);
	if (first_dir >= 0 && !select_target(server, (enum shale_direction)first_dir)) {
		shale_move_chord_cancel(server);
		snprintf(err, errlen, "nothing to drop onto in that direction");
		return false;
	}
	return true;
}

bool shale_move_chord_handle_key(struct shale_server *server, xkb_keysym_t sym, bool released) {
	if (!server->move_chord.active) {
		return false;
	}
	if (released) {
		return true;
	}
	bool targeted = shale_move_chord_has_target(server);
	enum shale_tiled_drop_zone zone;
	if (sym == XKB_KEY_Escape) {
		shale_move_chord_cancel(server);
	} else if (sym == XKB_KEY_BackSpace && targeted) {
		forget_target(server);
	} else if (keysym_zone(sym, &zone)) {
		/* A direction without a target, and an edge that would not change the layout, do
		 * nothing. An empty monitor takes each key. */
		if (!targeted && zone == SHALE_DROP_CENTER) {
			shale_move_chord_cancel(server);
		} else if (!targeted) {
			select_target(server, (enum shale_direction)(zone - 1));
		} else if (server->move_chord.target_monitor != 0 ||
			   shale_move_chord_box(server, zone).width > 0) {
			commit(server, zone);
		}
	}
	/* Modifiers and unrelated keys stay inside the mode. */
	return true;
}
