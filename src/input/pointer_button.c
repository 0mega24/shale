// SPDX-License-Identifier: BSD-2-Clause
#include <linux/input-event-codes.h>
#include <string.h>
#include <wlr/types/wlr_cursor.h>
#include <wlr/types/wlr_data_device.h>

#include "shale.h"

enum shale_pointer_action {
	POINTER_ACTION_NONE,
	POINTER_ACTION_FOCUS,
	POINTER_ACTION_MOVE,
	POINTER_ACTION_RESIZE_SIDE,
	POINTER_ACTION_RESIZE_CORNER,
};

/* Pointer actions use conventional button1/2/3 numbering. */
static enum shale_pointer_action pointer_action_for_button(struct shale_server *server,
							   uint32_t button) {
	const char *key;
	switch (button) {
	case BTN_LEFT:
		key = "pointer.left_drag";
		break;
	case BTN_MIDDLE:
		key = "pointer.middle_drag";
		break;
	case BTN_RIGHT:
		key = "pointer.right_drag";
		break;
	default:
		return POINTER_ACTION_NONE;
	}
	const char *val = shale_config_get(server, key);
	if (val == NULL) {
		return POINTER_ACTION_NONE;
	}
	if (strcmp(val, "move") == 0) {
		return POINTER_ACTION_MOVE;
	}
	if (strcmp(val, "resize_side") == 0) {
		return POINTER_ACTION_RESIZE_SIDE;
	}
	if (strcmp(val, "resize_corner") == 0) {
		return POINTER_ACTION_RESIZE_CORNER;
	}
	if (strcmp(val, "focus") == 0) {
		return POINTER_ACTION_FOCUS;
	}
	return POINTER_ACTION_NONE;
}

static uint32_t handle_edges_for(struct wlr_box r, double lx, double ly, bool corner) {
	if (corner) {
		uint32_t edges = 0;
		if (lx > r.x + r.width / 2.0) {
			edges |= WLR_EDGE_RIGHT;
		} else {
			edges |= WLR_EDGE_LEFT;
		}
		if (ly > r.y + r.height / 2.0) {
			edges |= WLR_EDGE_BOTTOM;
		} else {
			edges |= WLR_EDGE_TOP;
		}
		return edges;
	}
	double ratio = (double)r.width / (double)r.height;
	double x = lx - r.x;
	double y = ly - r.y;
	double diag_a = ratio * y;
	double diag_b = r.width - diag_a;
	if (x < diag_a) {
		if (x < diag_b) {
			return WLR_EDGE_LEFT;
		}
		return WLR_EDGE_BOTTOM;
	}
	if (x < diag_b) {
		return WLR_EDGE_TOP;
	}
	return WLR_EDGE_RIGHT;
}

/* Whether pointer.modifier is held, and no other modifier. */
static bool holds_modifier(struct shale_server *server) {
	uint32_t mods = 0;
	struct wlr_keyboard *keyboard = wlr_seat_get_keyboard(server->seat);
	if (keyboard != NULL) {
		mods = wlr_keyboard_get_modifiers(keyboard) &
		       ~(uint32_t)(WLR_MODIFIER_CAPS | WLR_MODIFIER_MOD2);
	}
	uint32_t want_mod = 0;
	const char *modname = shale_config_get(server, "pointer.modifier");
	const char *resolved_modname = "super";
	if (modname != NULL) {
		resolved_modname = modname;
	}
	shale_modifier_from_name(resolved_modname, &want_mod);
	return want_mod != 0 && mods == want_mod;
}

/* Starts the move or the resize that the button has with the modifier. at is the point in the
 * surface. True: the press is the compositor's, and the client does not get it. */
static bool begin_grab(struct shale_toplevel *toplevel, struct wlr_surface *surface,
		       struct shale_dpoint at, uint32_t button) {
	struct shale_server *server = toplevel->server;
	if (shale_toplevel_subspace(toplevel) == 0 || shale_toplevel_is_fullscreen(toplevel) ||
	    !holds_modifier(server)) {
		return false;
	}
	enum shale_pointer_action action = pointer_action_for_button(server, button);
	if (action == POINTER_ACTION_NONE || action == POINTER_ACTION_FOCUS) {
		return false;
	}
	/* Interactive grabs require pointer focus on the target. The keyboard
	 * focus goes first: it closes a menu that keeps the pointer from it. */
	shale_focus_toplevel(toplevel, surface);
	if (shale_toplevel_is_tiled(toplevel)) {
		shale_toplevel_end_maximized(toplevel);
	}
	if (surface != NULL) {
		wlr_seat_pointer_notify_enter(server->seat, surface, at.x, at.y);
	}
	if (action == POINTER_ACTION_MOVE) {
		if (shale_toplevel_is_floating(toplevel)) {
			shale_begin_interactive(SHALE_CURSOR_MOVE, toplevel, 0);
		} else {
			shale_tile_drag_begin(toplevel);
		}
	} else {
		bool corner = action == POINTER_ACTION_RESIZE_CORNER;
		uint32_t edges =
		    handle_edges_for(toplevel->box, server->cursor->x, server->cursor->y, corner);
		if (shale_toplevel_is_floating(toplevel)) {
			shale_begin_interactive(SHALE_CURSOR_RESIZE, toplevel, edges);
		} else {
			shale_begin_tiled_resize(toplevel, edges);
		}
	}
	return true;
}

void shale_cursor_handle_button(struct wl_listener *listener, void *data) {
	struct shale_server *server = wl_container_of(listener, server, cursor_button);
	struct wlr_pointer_button_event *event = data;
	if (event->state == WL_POINTER_BUTTON_STATE_PRESSED) {
		shale_input_count_action(server);
		shale_workspace_change_land(server);
		shale_pointer_lookup(server, true);
	} else {
		shale_pointer_schedule_lookup_if_due(server);
	}
	shale_pointer_follow(server, true);

	if (event->state == WL_POINTER_BUTTON_STATE_RELEASED) {
		shale_input_rest(server, server->seat);
	} else {
		shale_input_activity(server, server->seat);
	}
	if (shale_trigger_button(server, event)) {
		return;
	}
	if (server->session_locked) {
		/* The surface that got a press gets the release too. */
		if (server->seat->pointer_state.button_count == 0) {
			double sx, sy;
			struct shale_toplevel *toplevel;
			shale_pointer_enter_at_cursor(server, &sx, &sy, &toplevel);
		}
		shale_pointer_button(server, event->time_msec, event->button, event->state);
		return;
	}
	if (server->seat->drag) {
		shale_pointer_button(server, event->time_msec, event->button, event->state);
		shale_input_press_ended(server); /* a move beside a drag that a finger holds */
		return;
	}
	if (shale_overview_handle_button(server, event->button,
					 event->state == WL_POINTER_BUTTON_STATE_PRESSED)) {
		return;
	}

	if (event->state == WL_POINTER_BUTTON_STATE_RELEASED) {
		shale_pointer_button(server, event->time_msec, event->button, event->state);
		if (shale_input_press_held(server)) {
			return; /* another button: the move goes on */
		}
		if (server->cursor_mode == SHALE_CURSOR_MOVE_TILED) {
			shale_tile_drag_finish(server);
		}
		shale_floating_drag_finish(server);
		shale_reset_cursor_mode(server);
		return;
	}

	if (server->cursor_mode != SHALE_CURSOR_PASSTHROUGH) {
		return;
	}

	double sx, sy;
	struct wlr_surface *surface = NULL;
	struct shale_toplevel *toplevel =
	    shale_window_at(server, server->cursor->x, server->cursor->y, &surface, &sx, &sy);

	if (toplevel != NULL &&
	    begin_grab(toplevel, surface, (struct shale_dpoint){sx, sy}, event->button)) {
		return;
	}

	const struct shale_dpoint at = {server->cursor->x, server->cursor->y};
	const struct shale_toplevel *tab = NULL;
	if (toplevel == NULL && surface == NULL && event->button == BTN_LEFT) {
		tab = shale_tab_at(server, at);
	}
	server->pressed_tab = tab != NULL ? tab->id : 0;
	server->pressed_at = at;
	/* First the focus: with it the client gets the primary selection that a middle click
	 * pastes. */
	shale_press_focus(server, at, toplevel, surface);
	shale_pointer_button(server, event->time_msec, event->button, event->state);
}
