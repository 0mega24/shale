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

/* Record a successful focus on the window's subspace, so a subspace switch can return to it. */
void shale_subspace_note_focus(struct shale_server *server, struct shale_toplevel *toplevel) {
	shale_history_add(server, toplevel->node);
	shale_events_mark(server, SHALE_EVENTS_FOCUS);
	if (toplevel->node != NULL && toplevel->floating_entry == NULL) {
		struct shale_subspace *d = shale_node_owning_subspace(server, toplevel->node);
		if (d == NULL) {
			d = shale_focused_subspace(server);
		}
		if (d != NULL && d->monitor != NULL) {
			shale_subspace_set_current(server, d);
		}
		if (d != NULL) {
			d->focus = toplevel->node; /* core gets it below */
			d->focus_floating = false;
		}
	} else if (toplevel->floating_entry != NULL) {
		if (toplevel->floating_entry->subspace != NULL) {
			toplevel->floating_entry->subspace->focus_floating = true;
		}
		wl_list_remove(&toplevel->floating_entry->link);
		wl_list_insert(server->floating.entries.prev, &toplevel->floating_entry->link);
		struct shale_monitor *m = shale_toplevel_monitor(server, toplevel);
		if (toplevel->floating_entry->subspace != NULL &&
		    toplevel->floating_entry->subspace->monitor == m) {
			shale_subspace_set_current(server, toplevel->floating_entry->subspace);
		} else if (m != NULL) {
			server->mon = m;
		}
	}
	shale_window_focus(&server->model, toplevel->core_window);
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

void shale_focus_toplevel(struct shale_toplevel *toplevel, struct wlr_surface *surface) {
	if (toplevel == NULL || !shale_toplevel_has_monitor(toplevel) ||
	    toplevel_hidden(toplevel)) {
		return;
	}
	struct shale_server *server = toplevel->server;
	if (server->session_locked) {
		return;
	}
	if (shale_layer_focus_exclusive(server)) {
		return;
	}
	/* Menus/tooltips inherit their X11 owner's keyboard focus/grab. Moving
	 * seat focus to an unfocusable OR popup deactivates the owner and makes
	 * Wine dismiss the menu on the opening click's release. */
	if (!shale_xwayland_wants_focus(toplevel)) {
		return;
	}
	shale_layer_forget_focus(server);
	shale_toplevel_set_minimized(toplevel, false);
	/* A modal xdg child receives attempts to focus its parent. Nesting is
	 * bounded even though wlroots rejects parent cycles. */
	for (unsigned depth = 0; depth < 64 && toplevel->xdg_toplevel != NULL; depth++) {
		struct shale_toplevel *child, *modal = NULL;
		wl_list_for_each(child, &server->capture_toplevels, capture_link) {
			if (child->xdg_toplevel == NULL ||
			    child->xdg_toplevel->parent != toplevel->xdg_toplevel ||
			    !shale_toplevel_surface(child)->mapped ||
			    !shale_toplevel_has_monitor(child) || toplevel_hidden(child)) {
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
		surface = shale_toplevel_surface(modal);
	}
	struct shale_subspace *owner = shale_toplevel_subspace(toplevel);
	/* Explicit focus may target an inactive workspace (IPC or a taskbar).
	 * Make that workspace visible before delivering keyboard focus. */
	shale_subspace_show(server, owner);
	struct wlr_seat *seat = server->seat;
	struct wlr_surface *prev_surface = seat->keyboard_state.focused_surface;
	struct wlr_surface *prev_root = NULL;
	if (prev_surface != NULL) {
		prev_root = wlr_surface_get_root_surface(prev_surface);
	}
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
	/* Successful user focus acknowledges attention, including a repeat
	 * focus request for the already focused surface. Denied focus above
	 * must leave attention untouched. */
	if (toplevel->node && (toplevel->flags & NODE_FLAG_URGENT)) {
		shale_tree_set_flag(toplevel, NODE_FLAG_URGENT, false);
	}
	if (prev_toplevel != NULL && prev_toplevel != toplevel) {
		shale_border_update(prev_toplevel, false);
		shale_effects_apply_toplevel(prev_toplevel);
	}
	shale_border_update(toplevel, true);
	shale_effects_apply_toplevel(toplevel);

	shale_subspace_note_focus(server, toplevel);
	shale_pointer_follow(server, false);

	shale_scratchpad_hide_others(server, toplevel);

	shale_scene_restack(server);
}

struct fallback_search {
	struct shale_server *server;
	struct shale_toplevel *leaving;
	struct shale_subspace *subspace;
	bool tiled_only;
	struct shale_toplevel *found;
};

static bool fallback_candidate(struct fallback_search *search, struct shale_toplevel *top) {
	return top != NULL && top != search->leaving &&
	       (top->node != NULL ||
		(top->scratchpad_entry != NULL && !shale_toplevel_hiding(top))) &&
	       !top->minimized && shale_toplevel_is_visible(top) &&
	       shale_toplevel_surface(top) != NULL && shale_toplevel_surface(top)->mapped;
}

static void fallback_visit(struct shale_node *n, void *data) {
	struct fallback_search *search = data;
	if (search->found != NULL || !fallback_candidate(search, n->client)) {
		return;
	}
	struct shale_floating_entry *floating = n->client->floating_entry;
	struct shale_subspace *owner =
	    floating != NULL ? floating->subspace : shale_node_owning_subspace(search->server, n);
	if (owner == search->subspace && (floating == NULL || !search->tiled_only)) {
		search->found = n->client;
	}
}

struct shale_toplevel *shale_focus_history(struct shale_server *server,
					   struct shale_subspace *subspace,
					   struct shale_toplevel *leaving, bool tiled_only) {
	struct fallback_search search = {
	    .server = server, .leaving = leaving, .subspace = subspace, .tiled_only = tiled_only};
	shale_history_for_each(server, fallback_visit, &search);
	return search.found;
}

void shale_focus_fallback(struct shale_server *server, struct shale_toplevel *leaving) {
	if (server->focused_toplevel != leaving) {
		return;
	}
	struct fallback_search search = {
	    .server = server,
	    .leaving = leaving,
	    .subspace = shale_focused_subspace(server),
	};
	/* A closing dialog hands focus back to the window that owns it. */
	struct shale_toplevel *parent = NULL;
	if (leaving->xwayland_surface != NULL && leaving->xwayland_surface->parent != NULL) {
		parent = leaving->xwayland_surface->parent->data;
	} else if (leaving->xdg_toplevel != NULL &&
		   (leaving->xdg_toplevel->parent != NULL ||
		    leaving->parent.lost == server->user_actions)) {
		/* A portal takes the parent away right before the unmap: the last one counts until
		 * a press or key. */
		struct shale_toplevel *top;
		wl_list_for_each(top, &server->capture_toplevels, capture_link) {
			if (top->id == leaving->parent.id) {
				parent = top;
				break;
			}
		}
	}
	if (fallback_candidate(&search, parent)) {
		search.found = parent;
	}
	if (search.found == NULL && search.subspace != NULL) {
		search.found = shale_focus_history(server, search.subspace, leaving, false);
		/* Focus moves floating entries to the tail: newest last. */
		struct shale_floating_entry *entry;
		wl_list_for_each_reverse(entry, &server->floating.entries, link) {
			if (search.found != NULL) {
				break;
			}
			if (entry->subspace == search.subspace &&
			    fallback_candidate(&search, entry->toplevel)) {
				search.found = entry->toplevel;
			}
		}
	}
	if (search.found != NULL) {
		shale_focus_toplevel(search.found, shale_toplevel_surface(search.found));
		if (server->focused_toplevel != leaving) {
			return;
		}
	}
	server->focused_toplevel = NULL;
	shale_toplevel_set_activated(leaving, false);
	shale_border_update(leaving, false);
	shale_keyboard_enter(server, NULL);
	shale_pointer_follow(server, false);
}
