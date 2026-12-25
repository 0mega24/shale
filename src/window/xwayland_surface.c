// SPDX-License-Identifier: BSD-2-Clause
#include <stdlib.h>
#include <string.h>
#include <wlr/util/log.h>
#include <wlr/xwayland.h>
#include <xcb/xproto.h>

#include "shale.h"

void shale_xwayland_constrain_size(struct shale_toplevel *top, struct wlr_box *box) {
	struct wlr_xwayland_surface *x = top->xwayland_surface;
	if (!x || !x->size_hints) {
		return;
	}
	xcb_size_hints_t *h = x->size_hints;
	if (h->flags & XCB_ICCCM_SIZE_HINT_P_MIN_SIZE) {
		if (h->min_width > 0 && box->width < h->min_width) {
			box->width = h->min_width;
		}
		if (h->min_height > 0 && box->height < h->min_height) {
			box->height = h->min_height;
		}
	}
	if (h->flags & XCB_ICCCM_SIZE_HINT_P_MAX_SIZE) {
		if (h->max_width > 0 && h->max_width >= h->min_width && box->width > h->max_width) {
			box->width = h->max_width;
		}
		if (h->max_height > 0 && h->max_height >= h->min_height &&
		    box->height > h->max_height) {
			box->height = h->max_height;
		}
	}
}

/* The same for the box with its border. */
void shale_xwayland_constrain_box(struct shale_toplevel *top, struct wlr_box *box) {
	int borders = 2 * shale_toplevel_border_width(top);
	box->width -= borders;
	box->height -= borders;
	shale_xwayland_constrain_size(top, box);
	box->width += borders;
	box->height += borders;
}

bool shale_xwayland_intern_atom(xcb_connection_t *connection, const char *name, uint32_t *atom) {
	if (!*atom) {
		xcb_intern_atom_reply_t *r = xcb_intern_atom_reply(
		    connection, xcb_intern_atom(connection, 0, strlen(name), name), NULL);
		if (r) {
			*atom = r->atom;
			free(r);
		}
	}
	return *atom != 0;
}

void shale_xwayland_frame_extents(struct shale_toplevel *top, int border) {
	if (!top->xwayland_surface || top->xwayland_surface->override_redirect ||
	    !top->server->xwayland ||
	    (top->xwayland_frame_extents_set && top->applied_border_width == border)) {
		return;
	}
	struct shale_server *s = top->server;
	xcb_connection_t *connection = wlr_xwayland_get_xwm_connection(s->xwayland);
	if (!connection || !shale_xwayland_intern_atom(connection, "_NET_FRAME_EXTENTS",
						       &s->xwayland_frame_extents_atom)) {
		return;
	}
	uint32_t extents[4] = {border, border, border, border};
	xcb_change_property(connection, XCB_PROP_MODE_REPLACE, top->xwayland_surface->window_id,
			    s->xwayland_frame_extents_atom, XCB_ATOM_CARDINAL, 32, 4, extents);
	xcb_flush(connection);
	top->xwayland_frame_extents_set = true;
}

static void xwayland_surface_commit(struct wl_listener *listener, void *data) {
	(void)data;
	struct shale_toplevel *toplevel = wl_container_of(listener, toplevel, commit);
	if (shale_toplevel_subspace(toplevel) != 0) {
		shale_overview_mark_dirty(toplevel->server, toplevel->id);
	}
}

bool shale_xwayland_wants_focus(struct shale_toplevel *top) {
	if (!top->xwayland_surface || !top->xwayland_surface->override_redirect) {
		return true;
	}
	char value[32];
	bool focus;
	if (shale_rule_match_option(top->server, top, "x11_popup_focus", value, sizeof(value)) &&
	    shale_config_parse_bool(value, &focus)) {
		return focus;
	}
	struct wlr_xwayland_surface *x = top->xwayland_surface;
	if (x->hints && (x->hints->flags & XCB_ICCCM_WM_HINT_INPUT) && !x->hints->input) {
		return false;
	}
	return wlr_xwayland_surface_override_redirect_wants_focus(x);
}

static void xwayland_surface_grab_focus(struct wl_listener *listener, void *data) {
	(void)data;
	struct shale_toplevel *top = wl_container_of(listener, top, xwayland_grab_focus);
	if (top->scene_tree && top->scene_tree->node.enabled &&
	    top->xwayland_surface->override_redirect && shale_xwayland_wants_focus(top)) {
		shale_focus_toplevel(top, top->xwayland_surface->surface);
	}
}

/* wlroots deliberately ignores activation of unmanaged X11 windows. An
 * explicit focus rule opts an interactive OR utility into XWM keyboard focus
 * without changing its client-owned mapping, geometry or effects policy.
 * The public activation call is synchronous: restore the classification before
 * dispatching another event. XWM must know the focused client so it does not
 * reject Qt's subsequent FocusIn or send Escape to the previous application. */
void shale_xwayland_set_activated(struct shale_toplevel *top, bool activated) {
	struct shale_server *server = top->server;
	struct wlr_xwayland_surface *x = top->xwayland_surface;
	if (activated) {
		server->x11_focus = top;
	} else if (server->x11_focus == top && server->x11_no_focus != NULL) {
		/* With no window wlroots gives the focus to PointerRoot, and X then tells the
		 * window under its pointer that it has the focus: a game takes the mouse again. */
		server->x11_focus = NULL;
		server->x11_no_focus->override_redirect = false;
		wlr_xwayland_surface_activate(server->x11_no_focus, true);
		server->x11_no_focus->override_redirect = true;
		return;
	}
	bool unmanaged = x->override_redirect;
	char value[32];
	bool explicit_focus = false;
	if (shale_rule_match_option(top->server, top, "x11_popup_focus", value, sizeof(value))) {
		shale_config_parse_bool(value, &explicit_focus);
	}
	if (unmanaged && explicit_focus) {
		x->override_redirect = false;
	} else if (unmanaged && activated && server->x11_no_focus != NULL) {
		/* A menu gets its keys as the window under the pointer. */
		wlr_xwayland_surface_activate(server->x11_no_focus, false);
	}
	wlr_xwayland_surface_activate(x, activated);
	x->override_redirect = unmanaged;
}

static void xwayland_toplevel_unmap(struct shale_toplevel *toplevel) {
	if (toplevel->xwayland_surface == NULL) {
		return;
	}
	if (!toplevel->xwayland_surface->override_redirect) {
		shale_toplevel_unmap(toplevel);
		return;
	}
	struct shale_server *server = toplevel->server;
	/* A new window can get this address, and must still count as a focus change. */
	if (server->pointer_follow_toplevel == toplevel) {
		server->pointer_follow_toplevel = NULL;
	}
	shale_layer_forget_toplevel(server, toplevel);
	wlr_scene_node_set_enabled(&toplevel->scene_tree->node, false);
	shale_pointer_schedule_lookup(server);
	if (server->focused_toplevel == toplevel) {
		shale_xwayland_set_activated(toplevel, false);
		server->focused_toplevel = NULL;
		shale_keyboard_enter(server, NULL);
		struct wlr_xwayland_surface *x11_parent = toplevel->xwayland_surface->parent;
		struct shale_toplevel *parent = x11_parent != NULL ? x11_parent->data : NULL;
		/* A close brings no window to the screen that the user cannot see. */
		bool visible =
		    parent != NULL && (parent->id == 0 || shale_placement_is_visible(parent));
		if (!visible || !shale_toplevel_activate_visible(parent)) {
			shale_refocus(server);
		}
	}
}

static void xwayland_surface_unmap(struct wl_listener *listener, void *data) {
	struct shale_toplevel *toplevel = wl_container_of(listener, toplevel, unmap);
	(void)data;
	xwayland_toplevel_unmap(toplevel);
}

static void xwayland_toplevel_map(struct shale_toplevel *toplevel) {
	if (toplevel->xwayland_surface == NULL) {
		return;
	}
	shale_private_update(toplevel->server);
	if (toplevel->xwayland_surface->override_redirect) {
		struct wlr_xwayland_surface *x = toplevel->xwayland_surface;
		shale_log_debug("xwayland popup: xid=%u hints=%u input=%d focus=%d", x->window_id,
				x->hints ? x->hints->flags : 0,
				x->hints ? (int)x->hints->input : -1,
				shale_xwayland_wants_focus(toplevel));
		wlr_scene_node_set_position(
		    &toplevel->scene_tree->node,
		    toplevel->xwayland_surface->x - toplevel->server->xwayland_dx,
		    toplevel->xwayland_surface->y - toplevel->server->xwayland_dy);
		wlr_scene_node_set_enabled(&toplevel->scene_tree->node, true);
		shale_pointer_schedule_lookup(toplevel->server);
		if (shale_xwayland_wants_focus(toplevel)) {
			shale_focus_toplevel(toplevel, toplevel->xwayland_surface->surface);
		}
		shale_output_schedule_all_frames(toplevel->server);
		return;
	}
	shale_toplevel_map(toplevel);
	struct wlr_xwayland_surface *x = toplevel->xwayland_surface;
	if (x->fullscreen) {
		shale_toplevel_request_fullscreen(toplevel, true, NULL);
	}
	if (x->demands_attention || (x->hints && (x->hints->flags & XCB_ICCCM_WM_HINT_X_URGENCY))) {
		shale_toplevel_request_attention(toplevel, "x11-initial-hints");
	}
}

static void xwayland_surface_map(struct wl_listener *listener, void *data) {
	struct shale_toplevel *toplevel = wl_container_of(listener, toplevel, map);
	(void)data;
	xwayland_toplevel_map(toplevel);
}

static void xwayland_toplevel_dissociate(struct shale_toplevel *toplevel) {
	/* Associate links the map, unmap and commit listeners only when it made the scene tree. */
	if (toplevel->scene_tree != NULL) {
		wl_list_remove(&toplevel->map.link);
		wl_list_remove(&toplevel->unmap.link);
		wl_list_remove(&toplevel->commit.link);
	}
	/* The subsurface tree is a wl_surface addon and may already have
	 * destroyed itself before Xwayland's dissociate listener runs (Wine
	 * reuses menu XIDs with fresh wl_surfaces). Only the independent scene
	 * root is owned here; destroying the cached child is a double free. */
	shale_toplevel_scene_destroy(toplevel);
	shale_toplevel_capture_destroy(toplevel);
}

static void xwayland_surface_dissociate(struct wl_listener *listener, void *data) {
	struct shale_toplevel *toplevel = wl_container_of(listener, toplevel, dissociate);
	(void)data;
	xwayland_toplevel_dissociate(toplevel);
}

static void xwayland_toplevel_associate(struct shale_toplevel *toplevel) {
	if (toplevel->xwayland_surface == NULL || toplevel->xwayland_surface->surface == NULL) {
		return;
	}
	toplevel->scene_tree = wlr_scene_tree_create(shale_fx_layer(
	    toplevel->server,
	    toplevel->xwayland_surface->override_redirect ? SHALE_FX_UI : SHALE_FX_TILED_NORMAL));
	if (toplevel->scene_tree == NULL) {
		return;
	}
	if (!shale_fx_blur_toplevel_create(toplevel)) {
		shale_toplevel_scene_destroy(toplevel);
		return;
	}
	if (!toplevel->xwayland_surface->override_redirect) {
		wlr_scene_node_lower_to_bottom(&toplevel->scene_tree->node); /* until the restack */
	}
	/* Capture snapshots on unmap before scene helper teardown. */
	toplevel->unmap.notify = xwayland_surface_unmap;
	wl_signal_add(&toplevel->xwayland_surface->surface->events.unmap, &toplevel->unmap);
	toplevel->content_tree = wlr_scene_subsurface_tree_create(
	    toplevel->scene_tree, toplevel->xwayland_surface->surface);
	if (toplevel->content_tree == NULL) {
		wl_list_remove(&toplevel->unmap.link);
		shale_toplevel_scene_destroy(toplevel);
		return;
	}
	if (!shale_toplevel_capture_create(toplevel)) {
		wl_list_remove(&toplevel->unmap.link);
		shale_toplevel_scene_destroy(toplevel);
		return;
	}
	toplevel->scene_tree->node.data = toplevel;
	toplevel->content_tree->node.data = toplevel;
	wlr_scene_node_set_enabled(&toplevel->scene_tree->node, false);

	toplevel->map.notify = xwayland_surface_map;
	wl_signal_add(&toplevel->xwayland_surface->surface->events.map, &toplevel->map);
	toplevel->commit.notify = xwayland_surface_commit;
	wl_signal_add(&toplevel->xwayland_surface->surface->events.commit, &toplevel->commit);
}

static void xwayland_surface_associate(struct wl_listener *listener, void *data) {
	struct shale_toplevel *toplevel = wl_container_of(listener, toplevel, associate);
	(void)data;
	xwayland_toplevel_associate(toplevel);
}

/* wlroots has already flipped override_redirect when this fires, and shale picks the tree or the
 * unmanaged path by that flag: leave the old role with the old flag, then enter the new one.
 * shortcut: the new role starts like a first map (rules, subspace, focus); a shared detach path
 * would keep the subspace. */
static void xwayland_surface_set_override_redirect(struct wl_listener *listener, void *data) {
	struct shale_toplevel *toplevel =
	    wl_container_of(listener, toplevel, set_override_redirect);
	(void)data;
	struct shale_server *server = toplevel->server;
	struct wlr_xwayland_surface *x = toplevel->xwayland_surface;
	bool associated = x->surface != NULL && toplevel->scene_tree != NULL;
	bool mapped = associated && x->surface->mapped;
	bool had_focus = server->focused_toplevel == toplevel;
	bool now = x->override_redirect;
	x->override_redirect = !now;
	if (mapped) {
		toplevel->changes_role = true;
		xwayland_toplevel_unmap(toplevel);
	}
	if (associated) {
		xwayland_toplevel_dissociate(toplevel);
	}
	x->override_redirect = now;
	if (associated) {
		xwayland_toplevel_associate(toplevel);
	}
	if (mapped && toplevel->scene_tree != NULL) {
		xwayland_toplevel_map(toplevel);
	}
	/* A managed unmap does not clear the seat: the surface lives on as a popup. */
	if (had_focus && server->focused_toplevel != toplevel && server->seat != NULL &&
	    server->seat->keyboard_state.focused_surface == x->surface) {
		shale_keyboard_enter(server, NULL);
	}
}

static void xwayland_surface_request_configure(struct wl_listener *listener, void *data) {
	struct shale_toplevel *toplevel = wl_container_of(listener, toplevel, request_configure);
	struct wlr_xwayland_surface_configure_event *event = data;

	if (toplevel->xwayland_surface == NULL) {
		return;
	}
	struct wlr_xwayland_surface *x = toplevel->xwayland_surface;
	if (x->override_redirect || !shale_toplevel_is_managed(toplevel)) {
		shale_xwayland_configure_surface(toplevel->server, x, event->x, event->y,
						 event->width, event->height);
		return;
	}
	if (!shale_toplevel_is_floating(toplevel) || shale_toplevel_is_maximized(toplevel) ||
	    shale_toplevel_is_snapped(toplevel)) {
		/* Shale owns this box: tell the one client that asked, with no layout pass. */
		struct wlr_box box = toplevel->box;
		int bw = shale_toplevel_border_width(toplevel);
		shale_toplevel_set_size(toplevel, box.width - 2 * bw, box.height - 2 * bw);
		return;
	}
	/* X11 geometry and size hints describe client content; Shale stores
	 * an outer box including its border. Convert before applying hints,
	 * then restore the outer dimensions exactly once. */
	struct wlr_box box = toplevel->box;
	int bw = shale_toplevel_border_width(toplevel);
	box.width -= 2 * bw;
	box.height -= 2 * bw;
	if (event->mask & XCB_CONFIG_WINDOW_X) {
		box.x = event->x - toplevel->server->xwayland_dx - bw;
	}
	if (event->mask & XCB_CONFIG_WINDOW_Y) {
		box.y = event->y - toplevel->server->xwayland_dy - bw;
	}
	if (event->mask & XCB_CONFIG_WINDOW_WIDTH) {
		box.width = event->width;
	}
	if (event->mask & XCB_CONFIG_WINDOW_HEIGHT) {
		box.height = event->height;
	}
	shale_xwayland_constrain_size(toplevel, &box);
	box.width += 2 * bw;
	box.height += 2 * bw;
	shale_id home = shale_toplevel_monitor(toplevel->server, toplevel);
	shale_monitor_keep_reachable(toplevel->server, home, &box);
	shale_placement_set_box(toplevel, box);
	shale_toplevel_apply_outer_box(toplevel, box);
	if (shale_toplevel_workspace_shown(toplevel)) {
		shale_floating_update_subspace(toplevel); /* a hidden one stays where it is */
	}
}

static void xwayland_surface_request_activate(struct wl_listener *listener, void *data) {
	struct shale_toplevel *toplevel = wl_container_of(listener, toplevel, request_activate);
	(void)data;
	/* wlroots does not expose a validated input token for this request.
	 * Permit focus within the already foreground transient family (Wine
	 * palettes depend on it), but never switch subspaces or activate a
	 * background application merely because it sent _NET_ACTIVE_WINDOW. */
	struct shale_toplevel *focused = toplevel->server->focused_toplevel;
	struct wlr_xwayland_surface *x = toplevel->xwayland_surface;
	struct wlr_xwayland_surface *current = focused ? focused->xwayland_surface : NULL;
	struct wlr_surface *keyboard_focus = toplevel->server->seat->keyboard_state.focused_surface;
	bool foreground =
	    focused && focused->scene_tree && focused->scene_tree->node.enabled && keyboard_focus &&
	    wlr_surface_get_root_surface(keyboard_focus) == shale_toplevel_surface(focused);
	bool family = false;
	if (foreground && current && x->pid > 0 && x->pid == current->pid) {
		struct wlr_xwayland_surface *root = x, *other = current;
		for (unsigned depth = 0; depth < 64 && root->parent; depth++) {
			root = root->parent;
		}
		for (unsigned depth = 0; depth < 64 && other->parent; depth++) {
			other = other->parent;
		}
		family = root == other;
	}
	bool visible = shale_toplevel_workspace_shown(toplevel) && toplevel->scene_tree &&
		       toplevel->scene_tree->node.enabled;
	shale_toplevel_apply_activation(toplevel,
					shale_toplevel_find_activation(toplevel, family && visible),
					"x11-activation-request");
}

static void xwayland_surface_request_fullscreen(struct wl_listener *listener, void *data) {
	struct shale_toplevel *toplevel = wl_container_of(listener, toplevel, request_fullscreen);
	(void)data;
	shale_tree_set_fullscreen(toplevel->server, toplevel,
				  toplevel->xwayland_surface->fullscreen);
	shale_foreign_toplevel_update(toplevel);
}

static void xwayland_surface_set_title(struct wl_listener *listener, void *data) {
	(void)data;
	struct shale_toplevel *toplevel = wl_container_of(listener, toplevel, set_title);
	shale_private_update(toplevel->server);
	shale_events_changed_window(toplevel);
	shale_overview_handle_title(toplevel->server);
	shale_foreign_toplevel_update(toplevel);
}

static void xwayland_surface_set_class(struct wl_listener *listener, void *data) {
	(void)data;
	struct shale_toplevel *toplevel = wl_container_of(listener, toplevel, set_class);
	shale_private_update(toplevel->server);
	shale_events_changed_window(toplevel);
	shale_overview_handle_title(toplevel->server);
	shale_foreign_toplevel_update(toplevel);
}

static void xwayland_surface_set_parent(struct wl_listener *listener, void *data) {
	(void)data;
	struct shale_toplevel *top = wl_container_of(listener, top, set_parent);
	shale_private_update(top->server);
	shale_placement_tell_parent(top);
	shale_foreign_toplevel_update(top);
}
static void xwayland_surface_size_hints(struct wl_listener *listener, void *data) {
	(void)data;
	struct shale_toplevel *top = wl_container_of(listener, top, xwayland_size_hints);
	if (!shale_toplevel_is_floating(top) || shale_toplevel_is_maximized(top)) {
		return;
	}
	struct wlr_box box = top->box;
	shale_xwayland_constrain_box(top, &box);
	shale_placement_set_box(top, box);
	shale_toplevel_apply_outer_box(top, box);
	shale_border_update(top, shale_toplevel_is_focused(top->server, top));
	shale_effects_apply_toplevel(top);
}

void shale_xwayland_apply_decorations(struct shale_toplevel *top) {
	if (!top->xwayland_surface) {
		return;
	}
	if (!shale_toplevel_subspace(top) || top->xwayland_surface->override_redirect) {
		return;
	}
	if (shale_toplevel_is_floating(top) && !shale_toplevel_is_maximized(top)) {
		/* Preserve client geometry across decoration changes, including
		 * pending ConfigureRequests, instead of interpreting the old
		 * outer box as content. */
		int old = top->applied_border_width, next = shale_toplevel_border_width(top);
		struct wlr_box box = top->box;
		box.x += old - next;
		box.y += old - next;
		box.width += 2 * (next - old);
		box.height += 2 * (next - old);
		if (old != next && shale_toplevel_is_snapped(top)) {
			shale_toplevel_apply_outer_box_immediate(top, top->given);
		} else if (old != next) {
			shale_placement_take_size(top, box);
			shale_toplevel_apply_outer_box_immediate(top, box);
		}
	} else if (top->applied_border_width != shale_toplevel_border_width(top)) {
		shale_tree_relayout(top->server);
	}
	shale_border_update(top, shale_toplevel_is_focused(top->server, top));
	shale_effects_apply_toplevel(top);
	shale_output_schedule_all_frames(top->server);
}

static void xwayland_surface_decorations(struct wl_listener *listener, void *data) {
	(void)data;
	struct shale_toplevel *top = wl_container_of(listener, top, xwayland_decorations);
	shale_xwayland_apply_decorations(top);
}

static void xwayland_surface_hints(struct wl_listener *listener, void *data) {
	(void)data;
	struct shale_toplevel *top = wl_container_of(listener, top, xwayland_hints);
	if (top->xwayland_surface->hints &&
	    (top->xwayland_surface->hints->flags & XCB_ICCCM_WM_HINT_X_URGENCY)) {
		shale_toplevel_request_attention(top, "x11-wm-hints");
	}
}
static void xwayland_surface_attention(struct wl_listener *listener, void *data) {
	(void)data;
	struct shale_toplevel *top = wl_container_of(listener, top, xwayland_attention);
	if (top->xwayland_surface->demands_attention) {
		shale_toplevel_request_attention(top, "x11-demands-attention");
	} else if (!shale_toplevel_is_focused(top->server, top)) {
		/* With the focus a toolkit takes it back at once, before the user has seen it. */
		shale_tree_set_flag(top, SHALE_WINDOW_FLAG_URGENT, false);
	}
}

static void xwayland_surface_destroy(struct wl_listener *listener, void *data) {
	struct shale_toplevel *toplevel = wl_container_of(listener, toplevel, destroy);
	(void)data;

	if (toplevel->scene_tree != NULL) {
		xwayland_toplevel_unmap(toplevel);
	}
	xwayland_toplevel_dissociate(toplevel);
	shale_toplevel_ping_finish(toplevel);
	wl_list_remove(&toplevel->capture_link);
	wl_list_remove(&toplevel->destroy.link);
	wl_list_remove(&toplevel->associate.link);
	wl_list_remove(&toplevel->dissociate.link);
	wl_list_remove(&toplevel->set_override_redirect.link);
	wl_list_remove(&toplevel->request_configure.link);
	wl_list_remove(&toplevel->request_move.link);
	wl_list_remove(&toplevel->request_resize.link);
	wl_list_remove(&toplevel->request_maximize.link);
	wl_list_remove(&toplevel->request_minimize.link);
	wl_list_remove(&toplevel->xwayland_geometry.link);
	wl_list_remove(&toplevel->xwayland_decorations.link);
	wl_list_remove(&toplevel->xwayland_size_hints.link);
	wl_list_remove(&toplevel->xwayland_hints.link);
	wl_list_remove(&toplevel->xwayland_grab_focus.link);
	wl_list_remove(&toplevel->xwayland_attention.link);
	wl_list_remove(&toplevel->xwayland_map_request.link);
	wl_list_remove(&toplevel->request_fullscreen.link);
	wl_list_remove(&toplevel->request_activate.link);
	wl_list_remove(&toplevel->set_title.link);
	wl_list_remove(&toplevel->set_class.link);
	wl_list_remove(&toplevel->set_parent.link);
	shale_events_forget_window(toplevel);
	free(toplevel->overrides);
	free(toplevel);
}

static void xwayland_surface_geometry(struct wl_listener *listener, void *data) {
	(void)data;
	struct shale_toplevel *top = wl_container_of(listener, top, xwayland_geometry);
	struct wlr_xwayland_surface *x = top->xwayland_surface;
	if (x->override_redirect && top->scene_tree) {
		shale_toplevel_set_position(top, x->x - top->server->xwayland_dx,
					    x->y - top->server->xwayland_dy);
		wlr_scene_node_raise_to_top(&top->scene_tree->node);
	}
}
static void xwayland_surface_move(struct wl_listener *listener, void *data) {
	(void)data;
	struct shale_toplevel *top = wl_container_of(listener, top, request_move);
	if (shale_toplevel_is_floating(top) && top->server->seat->pointer_state.button_count) {
		shale_begin_interactive(SHALE_CURSOR_MOVE, top, 0);
	}
}
static void xwayland_surface_resize(struct wl_listener *listener, void *data) {
	struct shale_toplevel *top = wl_container_of(listener, top, request_resize);
	struct wlr_xwayland_resize_event *event = data;
	if (shale_toplevel_is_floating(top) && top->server->seat->pointer_state.button_count) {
		shale_begin_interactive(SHALE_CURSOR_RESIZE, top, event->edges);
	}
}
static void xwayland_surface_maximize(struct wl_listener *listener, void *data) {
	(void)data;
	struct shale_toplevel *top = wl_container_of(listener, top, request_maximize);
	if (!top->server->session_locked) {
		shale_toplevel_request_maximized(top, top->xwayland_surface->maximized_horz ||
							  top->xwayland_surface->maximized_vert);
	}
}
static void xwayland_surface_minimize(struct wl_listener *listener, void *data) {
	struct shale_toplevel *top = wl_container_of(listener, top, request_minimize);
	struct wlr_xwayland_minimize_event *event = data;
	if (!top->server->session_locked) {
		shale_toplevel_set_minimized(top, event->minimize);
	}
}

/* A client can set its first _NET_WM_STATE before wlroots selects the events of the new window.
 * wlroots then does not know it, and writes its own empty state over it when the window maps. An
 * empty append changes nothing, but its PropertyNotify makes wlroots read the property before the
 * map. */
static void xwayland_surface_map_request(struct wl_listener *listener, void *data) {
	(void)data;
	struct shale_toplevel *top = wl_container_of(listener, top, xwayland_map_request);
	struct shale_server *s = top->server;
	xcb_connection_t *connection = wlr_xwayland_get_xwm_connection(s->xwayland);
	if (connection &&
	    shale_xwayland_intern_atom(connection, "_NET_WM_STATE", &s->xwayland_wm_state_atom)) {
		xcb_change_property(connection, XCB_PROP_MODE_APPEND,
				    top->xwayland_surface->window_id, s->xwayland_wm_state_atom,
				    XCB_ATOM_ATOM, 32, 0, NULL);
	}
}

static void no_focus_destroy(struct wl_listener *listener, void *data) {
	(void)data;
	struct shale_server *server = wl_container_of(listener, server, x11_no_focus_destroy);
	wl_list_remove(&listener->link);
	server->x11_no_focus = NULL;
}

void shale_xwayland_new_surface(struct wl_listener *listener, void *data) {
	struct shale_server *server = wl_container_of(listener, server, new_xwayland_surface);
	struct wlr_xwayland_surface *surface = data;
	if (surface->window_id == server->x11_no_focus_id) {
		server->x11_no_focus = surface;
		server->x11_no_focus_destroy.notify = no_focus_destroy;
		wl_signal_add(&surface->events.destroy, &server->x11_no_focus_destroy);
		return;
	}

	struct shale_toplevel *toplevel = shale_xcalloc(1, sizeof(*toplevel));
	toplevel->server = server;
	toplevel->xwayland_surface = surface;
	wl_list_insert(&server->capture_toplevels, &toplevel->capture_link);
	surface->data = toplevel;

	toplevel->destroy.notify = xwayland_surface_destroy;
	wl_signal_add(&surface->events.destroy, &toplevel->destroy);
	shale_toplevel_ping_init(toplevel);
	toplevel->associate.notify = xwayland_surface_associate;
	wl_signal_add(&surface->events.associate, &toplevel->associate);
	toplevel->dissociate.notify = xwayland_surface_dissociate;
	wl_signal_add(&surface->events.dissociate, &toplevel->dissociate);
	toplevel->set_override_redirect.notify = xwayland_surface_set_override_redirect;
	wl_signal_add(&surface->events.set_override_redirect, &toplevel->set_override_redirect);
	toplevel->request_configure.notify = xwayland_surface_request_configure;
	wl_signal_add(&surface->events.request_configure, &toplevel->request_configure);
	toplevel->request_move.notify = xwayland_surface_move;
	wl_signal_add(&surface->events.request_move, &toplevel->request_move);
	toplevel->request_resize.notify = xwayland_surface_resize;
	wl_signal_add(&surface->events.request_resize, &toplevel->request_resize);
	toplevel->request_maximize.notify = xwayland_surface_maximize;
	wl_signal_add(&surface->events.request_maximize, &toplevel->request_maximize);
	toplevel->request_minimize.notify = xwayland_surface_minimize;
	wl_signal_add(&surface->events.request_minimize, &toplevel->request_minimize);
	toplevel->xwayland_grab_focus.notify = xwayland_surface_grab_focus;
	wl_signal_add(&surface->events.grab_focus, &toplevel->xwayland_grab_focus);
	toplevel->xwayland_hints.notify = xwayland_surface_hints;
	wl_signal_add(&surface->events.set_hints, &toplevel->xwayland_hints);
	toplevel->xwayland_attention.notify = xwayland_surface_attention;
	wl_signal_add(&surface->events.request_demands_attention, &toplevel->xwayland_attention);
	toplevel->xwayland_map_request.notify = xwayland_surface_map_request;
	wl_signal_add(&surface->events.map_request, &toplevel->xwayland_map_request);
	toplevel->xwayland_size_hints.notify = xwayland_surface_size_hints;
	wl_signal_add(&surface->events.set_size_hints, &toplevel->xwayland_size_hints);
	toplevel->xwayland_decorations.notify = xwayland_surface_decorations;
	wl_signal_add(&surface->events.set_decorations, &toplevel->xwayland_decorations);
	toplevel->xwayland_geometry.notify = xwayland_surface_geometry;
	wl_signal_add(&surface->events.set_geometry, &toplevel->xwayland_geometry);
	toplevel->request_fullscreen.notify = xwayland_surface_request_fullscreen;
	wl_signal_add(&surface->events.request_fullscreen, &toplevel->request_fullscreen);
	toplevel->request_activate.notify = xwayland_surface_request_activate;
	wl_signal_add(&surface->events.request_activate, &toplevel->request_activate);
	toplevel->set_title.notify = xwayland_surface_set_title;
	wl_signal_add(&surface->events.set_title, &toplevel->set_title);
	toplevel->set_parent.notify = xwayland_surface_set_parent;
	wl_signal_add(&surface->events.set_parent, &toplevel->set_parent);
	toplevel->set_class.notify = xwayland_surface_set_class;
	wl_signal_add(&surface->events.set_class, &toplevel->set_class);
}
