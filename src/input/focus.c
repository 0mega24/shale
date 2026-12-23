// SPDX-License-Identifier: BSD-2-Clause
#include <stdlib.h>
#include <wlr/types/wlr_xdg_dialog_v1.h>
#include <wlr/xwayland.h>

#include "shale.h"

struct shale_subspace *shale_subspace_find_by_id(struct shale_server *server, uint32_t id) {
	if (id == 0) {
		return NULL;
	}
	for (struct shale_monitor *m = server->mon_head; m != NULL; m = m->next) {
		if (m->subspace == NULL && m->blank.id == id) {
			return &m->blank;
		}
		for (struct shale_subspace *d = m->subspace_head; d != NULL; d = d->next) {
			if (d->id == id) {
				return d;
			}
		}
	}
	return NULL;
}

/* The window or layer surface that a popup, or a popup of a popup, belongs to. */
struct wlr_surface *shale_popup_owner(struct wlr_surface *surface) {
	struct wlr_surface *root = wlr_surface_get_root_surface(surface);
	struct wlr_xdg_popup *popup;
	while ((popup = wlr_xdg_popup_try_from_wlr_surface(root)) != NULL &&
	       popup->parent != NULL) {
		root = wlr_surface_get_root_surface(popup->parent);
	}
	return root;
}

/* The open menu: the top popup of the keyboard grab. */
struct wlr_xdg_popup *shale_seat_open_menu(struct shale_server *server) {
	if (!wlr_seat_keyboard_has_grab(server->seat)) {
		return NULL;
	}
	struct wlr_xdg_popup_grab *grab;
	wl_list_for_each(grab, &server->xdg_shell->popup_grabs, link) {
		if (server->seat->keyboard_state.grab == &grab->keyboard_grab &&
		    !wl_list_empty(&grab->popups)) {
			struct wlr_xdg_popup *popup =
			    wl_container_of(grab->popups.next, popup, grab_link);
			return popup;
		}
	}
	return NULL;
}

/* Each change of the keyboard focus goes through here; NULL: no surface. wlroots ignores an enter
 * while a menu has its grab: the menu of another window closes first, its own window gets the
 * keyboard past the grab. */
void shale_keyboard_enter(struct shale_server *server, struct wlr_surface *surface) {
	struct wlr_seat *seat = server->seat;
	struct wlr_xdg_popup *menu = shale_seat_open_menu(server);
	struct wlr_surface *owner = menu != NULL ? shale_popup_owner(menu->base->surface) : NULL;
	double dx = 0, dy = 0;
	server->pointer_was_locked |= !shale_constraints_motion(server, &dx, &dy);
	shale_events_mark(server, SHALE_EVENTS_FOCUS);
	if (owner != NULL && owner != surface) {
		wlr_seat_keyboard_end_grab(seat);
	}
	if (surface == NULL) {
		shale_xwayland_end_hold(server);
		wlr_seat_keyboard_clear_focus(seat);
		return;
	}
	struct wlr_keyboard *keyboard = wlr_seat_get_keyboard(seat);
	uint32_t keys[WLR_KEYBOARD_KEYS_CAP];
	size_t count = shale_input_forwarded_keys(server, keyboard, keys);
	(owner == surface ? wlr_seat_keyboard_enter : wlr_seat_keyboard_notify_enter)(
	    seat, surface, keys, count, keyboard != NULL ? &keyboard->modifiers : NULL);
}

bool shale_toplevel_has_monitor(struct shale_toplevel *toplevel) {
	/* A scratchpad window or an X11 menu has no subspace: it shows on the focused monitor. */
	struct shale_subspace *d = shale_toplevel_subspace(toplevel);
	struct shale_monitor *m = d != NULL ? d->monitor : shale_focused_monitor(toplevel->server);
	return m == NULL || shale_monitor_live(m);
}

static bool toplevel_hidden(struct shale_toplevel *toplevel) {
	return toplevel->node != NULL && (toplevel->flags & NODE_FLAG_HIDDEN);
}

bool shale_toplevel_show_for_focus(struct shale_toplevel *toplevel) {
	struct shale_server *server = toplevel->server;
	if (shale_layer_defer_activation(toplevel)) {
		return false;
	}
	struct shale_subspace *subspace = shale_toplevel_subspace(toplevel);
	if (!toplevel_hidden(toplevel) || subspace == NULL ||
	    !shale_monitor_live(subspace->monitor) || server->session_locked) {
		return true;
	}
	shale_scratchpad_show_family(toplevel);
	shale_toplevel_set_minimized(toplevel, false);
	shale_tree_set_flag(toplevel, NODE_FLAG_HIDDEN, false);
	return true;
}

/* The window that takes the keyboard in place of this one: a modal dialog of it, or itself. Nesting
 * is bounded even though wlroots rejects parent cycles. */
static struct shale_toplevel *front_dialog(struct shale_toplevel *toplevel) {
	for (unsigned depth = 0; depth < 64 && toplevel->xdg_toplevel != NULL; depth++) {
		struct shale_toplevel *child, *modal = NULL;
		wl_list_for_each(child, &toplevel->server->capture_toplevels, capture_link) {
			if (child->xdg_toplevel == NULL ||
			    child->xdg_toplevel->parent != toplevel->xdg_toplevel ||
			    !shale_toplevel_surface(child)->mapped ||
			    !shale_toplevel_has_monitor(child) || toplevel_hidden(child) ||
			    (child->scratchpad_entry != NULL &&
			     !shale_placement_is_visible(child))) {
				continue;
			}
			struct wlr_xdg_dialog_v1 *dialog =
			    wlr_xdg_dialog_v1_try_from_wlr_xdg_toplevel(child->xdg_toplevel);
			if (dialog != NULL && dialog->modal) {
				modal = child;
				break;
			}
		}
		if (modal == NULL) {
			break;
		}
		toplevel = modal;
	}
	return toplevel;
}

/* What the seat and the client see of the focus. */
static void take_keyboard(struct shale_toplevel *toplevel, struct wlr_surface *surface) {
	struct shale_server *server = toplevel->server;
	struct wlr_surface *prev_surface = server->seat->keyboard_state.focused_surface;
	struct wlr_surface *prev_root =
	    prev_surface != NULL ? wlr_surface_get_root_surface(prev_surface) : NULL;
	struct wlr_surface *root_surface = shale_toplevel_surface(toplevel);
	/* A click on an xdg popup keeps keyboard focus on its toplevel.
	 * Chrome menus take no grab and close on wl_keyboard.leave. */
	if (surface != NULL &&
	    wlr_xdg_popup_try_from_wlr_surface(wlr_surface_get_root_surface(surface)) == NULL) {
		root_surface = wlr_surface_get_root_surface(surface);
	}
	struct shale_toplevel *prev_toplevel = server->focused_toplevel;
	bool same_surface = prev_root == root_surface;
	/* In a drag the seat keeps its surface, also when another window got the focus. */
	if (prev_toplevel != NULL && (!same_surface || prev_toplevel != toplevel)) {
		shale_toplevel_set_activated(prev_toplevel, false);
	}
	if (toplevel->node == NULL && toplevel->scratchpad_entry == NULL) {
		wlr_scene_node_raise_to_top(&toplevel->scene_tree->node); /* not in the restack */
	}
	shale_toplevel_set_activated(toplevel, true);
	if (!same_surface) {
		shale_keyboard_enter(server, root_surface);
	}
	server->focused_toplevel = toplevel;
	if (prev_toplevel != NULL && prev_toplevel != toplevel) {
		shale_border_update(prev_toplevel, false);
		shale_effects_apply_toplevel(prev_toplevel);
	}
	shale_border_update(toplevel, true);
	shale_effects_apply_toplevel(toplevel);
	shale_events_mark(server, SHALE_EVENTS_FOCUS);
}

/* Core counts a window that it named itself as used only when the user chose it. */
static bool focus_toplevel(struct shale_toplevel *toplevel, struct wlr_surface *surface,
			   bool chosen) {
	if (toplevel == NULL || !shale_toplevel_has_monitor(toplevel) ||
	    toplevel_hidden(toplevel)) {
		return false;
	}
	struct shale_server *server = toplevel->server;
	/* Menus/tooltips inherit their X11 owner's keyboard focus/grab. Moving
	 * seat focus to an unfocusable OR popup deactivates the owner and makes
	 * Wine dismiss the menu on the opening click's release. */
	if (server->session_locked || shale_layer_focus_exclusive(server) ||
	    !shale_xwayland_wants_focus(toplevel)) {
		return false;
	}
	shale_layer_forget_focus(server);
	shale_toplevel_set_minimized(toplevel, false);
	struct shale_toplevel *front = front_dialog(toplevel);
	if (front != toplevel) {
		toplevel = front;
		surface = shale_toplevel_surface(front);
	}
	if (chosen || toplevel->core_window != server->model.now.focus) {
		shale_placement_focus_window(toplevel);
	}
	take_keyboard(toplevel, surface);
	/* Successful user focus acknowledges attention, including a repeat
	 * focus request for the already focused surface. Denied focus above
	 * must leave attention untouched. */
	if (toplevel->node && (toplevel->flags & NODE_FLAG_URGENT)) {
		shale_tree_set_flag(toplevel, NODE_FLAG_URGENT, false);
	}
	if (toplevel->floating_entry != NULL) { /* above the other ones */
		wl_list_remove(&toplevel->floating_entry->link);
		wl_list_insert(server->floating.entries.prev, &toplevel->floating_entry->link);
	}
	shale_pointer_follow(server, false);
	shale_scratchpad_update(server);
	shale_scene_restack(server);
	return true;
}

bool shale_focus_toplevel(struct shale_toplevel *toplevel, struct wlr_surface *surface) {
	return focus_toplevel(toplevel, surface, true);
}

/* The focused monitor and its current subspace are the ones of core. While all monitors are away
 * they stay. */
void shale_focus_sync(struct shale_server *server) {
	struct shale_monitor *m = shale_placement_focused(server);
	if (m == NULL) {
		if (server->mon == NULL || !server->mon->listed) {
			server->mon = server->mon_head;
		}
		return;
	}
	server->mon = m;
	struct shale_subspace *d = shale_placement_focused_subspace(server);
	if (d != NULL && d->monitor == m && d->beside) {
		m->subspace->beside = true;
		d->beside = false;
		m->subspace = d;
	}
	shale_model_store_focus(&server->model);
	shale_events_mark(server, SHALE_EVENTS_FOCUS);
}

static void drop_keyboard(struct shale_server *server) {
	struct shale_toplevel *previous = server->focused_toplevel;
	if (shale_layer_focus_exclusive(server)) {
		return;
	}
	server->focused_toplevel = NULL;
	shale_keyboard_enter(server, NULL);
	if (previous != NULL) {
		shale_toplevel_set_activated(previous, false);
		shale_border_update(previous, false);
		shale_effects_apply_toplevel(previous);
	}
}

static void give_keyboard(struct shale_server *server) {
	struct shale_toplevel *held = server->focused_toplevel;
	struct shale_toplevel *next = shale_placement_window(server, server->model.now.focus);
	if (server->session_locked) {
		return;
	}
	/* An open Overview or a grabbed window keeps the keyboard until there is a window for it.
	 */
	bool busy = server->overview.active || server->cursor_mode != SHALE_CURSOR_PASSTHROUGH;
	if (next == NULL && busy && shale_monitor_showing(server, held) != NULL) {
		return;
	}
	if (next == NULL || !focus_toplevel(next, shale_toplevel_surface(next), false)) {
		drop_keyboard(server);
	}
}

void shale_focus_give(struct shale_server *server) {
	if (server->seat != NULL) {
		give_keyboard(server);
	}
	shale_scratchpad_update(server); /* also one that waits for the keyboard shows */
}

/* A menu of X11 is no window of core: it has the keyboard while its owner shows on the focused
 * monitor. */
static bool menu_stays(const struct shale_toplevel *menu) {
	const struct shale_toplevel *owner = menu;
	for (unsigned depth = 0; depth < 64 && owner != NULL && owner->core_window == 0; depth++) {
		owner = shale_toplevel_parent(owner);
	}
	if (owner == NULL || owner->core_window == 0) {
		return true;
	}
	const struct shale_arrangement *now = &owner->server->model.now;
	const struct shale_window_place *place = &now->windows[shale_id_row(owner->core_window)];
	return place->visible && place->monitor == now->focus_monitor;
}

void shale_refocus(struct shale_server *server) {
	shale_pointer_follow(server, false);
	shale_focus_sync(server);
	struct shale_toplevel *held = server->focused_toplevel;
	/* A layer surface that has the keyboard keeps it. */
	bool stays = held == NULL ? server->seat != NULL && shale_layer_has_keyboard(server)
		     : held->core_window != 0 ? held->core_window == server->model.now.focus
					      : menu_stays(held);
	if (stays) {
		shale_scratchpad_update(server);
	} else {
		shale_focus_give(server);
	}
}

void shale_refocus_monitor(struct shale_server *server) {
	if (shale_monitor_live(server->mon) && shale_placement_focused(server) != server->mon) {
		shale_core_monitor_focus(&server->model, server->mon->core_monitor);
	}
	shale_refocus(server);
}
