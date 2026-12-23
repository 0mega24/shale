// SPDX-License-Identifier: BSD-2-Clause
#include "shale.h"

#include <wlr/render/egl.h>

/* Each check logs the first broken rule and returns false. The prev/next agreement checks
 * also stop a cycle, so the walks always end. */

static bool check_monitors(struct shale_server *server) {
	if (server->mon_head != NULL && server->mon_head->prev != NULL) {
		shale_log_error("model: monitor head %u has a prev", server->mon_head->id);
		return false;
	}
	bool mon_found = server->mon == NULL;
	struct shale_monitor *last = NULL;
	for (struct shale_monitor *m = server->mon_head; m != NULL; m = m->next) {
		if (m->next != NULL && m->next->prev != m) {
			shale_log_error("model: monitor %u next/prev disagree", m->id);
			return false;
		}
		mon_found = mon_found || m == server->mon;
		last = m;
	}
	if (server->mon_tail != last) {
		shale_log_error("model: monitor tail is not the last monitor");
		return false;
	}
	if (!mon_found) {
		shale_log_error("model: focused monitor %u is not in the monitor list",
				server->mon->id);
		return false;
	}
	return true;
}

static bool check_ring(struct shale_monitor *m) {
	if (m->subspace_head != NULL && m->subspace_head->prev != NULL) {
		shale_log_error("model: monitor %u subspace head has a prev", m->id);
		return false;
	}
	bool subspace_found = m->subspace == NULL;
	struct shale_subspace *last = NULL;
	for (struct shale_subspace *d = m->subspace_head; d != NULL; d = d->next) {
		if (d->monitor != m) {
			shale_log_error("model: subspace %u in monitor %u ring has another monitor",
					d->id, m->id);
			return false;
		}
		if (d->next != NULL && d->next->prev != d) {
			shale_log_error("model: subspace %u next/prev disagree", d->id);
			return false;
		}
		subspace_found = subspace_found || d == m->subspace;
		last = d;
	}
	if (m->subspace_tail != last) {
		shale_log_error("model: monitor %u subspace tail is not the last subspace", m->id);
		return false;
	}
	if (!subspace_found) {
		shale_log_error("model: monitor %u subspace %u is not in its ring", m->id,
				m->subspace->id);
		return false;
	}
	return true;
}

static bool check_subtree(struct shale_node *n) {
	if (n->first_child != NULL && n->first_child->parent != n) {
		shale_log_error("model: node %u first child has another parent", n->id);
		return false;
	}
	if (n->second_child != NULL && n->second_child->parent != n) {
		shale_log_error("model: node %u second child has another parent", n->id);
		return false;
	}
	if (shale_is_leaf(n) && n->client != NULL && n->client->node != n) {
		shale_log_error("model: leaf %u toplevel points to another node", n->id);
		return false;
	}
	return (n->first_child == NULL || check_subtree(n->first_child)) &&
	       (n->second_child == NULL || check_subtree(n->second_child));
}

static bool check_subspace(struct shale_server *server, struct shale_subspace *d) {
	if (d->root != NULL && d->root->parent != NULL) {
		shale_log_error("model: subspace %u root has a parent", d->id);
		return false;
	}
	if (d->root != NULL && !check_subtree(d->root)) {
		return false;
	}
	if (server->subspaces.next != NULL && !shale_tree_is_synced(server, d)) {
		shale_log_error("model: the tree of subspace %u is not the one of core", d->id);
		return false;
	}
	if (d->focus == NULL) {
		return true;
	}
	if (!shale_is_leaf(d->focus) || shale_node_owning_subspace(server, d->focus) != d) {
		shale_log_error("model: subspace %u focus %u is not a leaf of it", d->id,
				d->focus->id);
		return false;
	}
	return true;
}

static bool subspace_in_ring(struct shale_server *server, struct shale_subspace *target) {
	for (struct shale_monitor *m = server->mon_head; m != NULL; m = m->next) {
		for (struct shale_subspace *d = m->subspace_head; d != NULL; d = d->next) {
			if (d == target) {
				return true;
			}
		}
	}
	return false;
}

static bool check_floating(struct shale_server *server) {
	struct shale_floating_entry *e;
	wl_list_for_each(e, &server->floating.entries, link) {
		if (e->subspace != NULL && !subspace_in_ring(server, e->subspace)) {
			shale_log_error("model: floating entry subspace is not in a ring");
			return false;
		}
	}
	return true;
}

/* The keyboard is with the window that core says, or with none: a panel, the lock or an X11 menu
 * can have it. An open Overview and a grab keep it with the window that has it, until they end. */
static bool check_focus(struct shale_server *server) {
	const struct shale_monitor *m = shale_placement_focused(server);
	if (m != NULL && m != server->mon) {
		shale_log_error("model: the focused monitor is not the one of core, %u", m->id);
		return false;
	}
	const struct shale_toplevel *focused = server->focused_toplevel;
	if (server->seat != NULL && focused != NULL && focused->core_window != 0 &&
	    focused->core_window != server->model.now.focus && !server->overview.active &&
	    server->cursor_mode == SHALE_CURSOR_PASSTHROUGH) {
		shale_log_error("model: window %u has the keyboard, against core", focused->id);
		return false;
	}
	return true;
}

static bool is_drawn(struct shale_toplevel *toplevel) {
	return shale_toplevel_is_visible(toplevel) && !shale_toplevel_hiding(toplevel);
}

/* The window that has the focus in core is on its monitor for the user to see, and a scratchpad
 * window is drawn exactly while core shows it. */
static bool check_drawn(struct shale_server *server) {
	if (server->model.now.focus_monitor == 0 || server->session_locked) {
		return true;
	}
	struct shale_toplevel *focus = shale_placement_window(server, server->model.now.focus);
	if (focus != NULL && focus->scene_tree != NULL) { /* a unit test can have none */
		const struct wlr_box *box =
		    focus->node != NULL ? &focus->node->rectangle : &focus->scratchpad_box;
		struct wlr_box part;
		if (!is_drawn(focus) ||
		    !wlr_box_intersection(&part, box, &server->mon->rectangle)) {
			shale_log_error("model: window %u has the focus and is not %s", focus->id,
					is_drawn(focus) ? "on its monitor" : "drawn");
			return false;
		}
	}
	struct shale_scratchpad_entry *entry;
	wl_list_for_each(entry, &server->scratchpad.entries, link) {
		uint32_t row = shale_id_row(entry->toplevel->core_window);
		if (is_drawn(entry->toplevel) != server->model.now.windows[row].visible) {
			shale_log_error("model: scratchpad window %u is %sdrawn, against core",
					entry->toplevel->id,
					is_drawn(entry->toplevel) ? "" : "not ");
			return false;
		}
	}
	return true;
}

bool shale_model_check(struct shale_server *server) {
	if (server->perf.frames_rendered > 0 && eglGetCurrentContext() == EGL_NO_CONTEXT) {
		shale_log_error("model: the context of the renderer is not current");
		return false;
	}
	if (!check_monitors(server)) {
		return false;
	}
	for (struct shale_monitor *m = server->mon_head; m != NULL; m = m->next) {
		if (!check_ring(m)) {
			return false;
		}
		for (struct shale_subspace *d = m->subspace_head; d != NULL; d = d->next) {
			if (!check_subspace(server, d)) {
				return false;
			}
		}
	}
	return check_floating(server) && check_focus(server) && check_drawn(server) &&
	       shale_placement_check(server);
}
