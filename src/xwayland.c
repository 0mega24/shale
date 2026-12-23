// SPDX-License-Identifier: BSD-2-Clause
#include <poll.h>
#include <stdlib.h>
#include <string.h>
#include <scenefx/types/wlr_scene.h>
#include <wlr/util/log.h>
#include <xcb/xproto.h>
#include <wlr/xwayland.h>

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

static bool intern_atom(xcb_connection_t *connection, const char *name, uint32_t *atom) {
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
	if (!connection ||
	    !intern_atom(connection, "_NET_FRAME_EXTENTS", &s->xwayland_frame_extents_atom)) {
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
	if (toplevel->node != NULL) {
		shale_overview_mark_dirty(toplevel->server, toplevel->node->id);
	}
}

bool shale_xwayland_wants_focus(struct shale_toplevel *top) {
	if (!top->xwayland_surface || !top->xwayland_surface->override_redirect) {
		return true;
	}
	char value[32];
	if (shale_rule_match_option(top->server, top, "focus", value, sizeof(value))) {
		if (!strcmp(value, "true") || !strcmp(value, "on") || !strcmp(value, "1")) {
			return true;
		}
		if (!strcmp(value, "false") || !strcmp(value, "off") || !strcmp(value, "0")) {
			return false;
		}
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
	struct wlr_xwayland_surface *x = top->xwayland_surface;
	bool unmanaged = x->override_redirect;
	char value[32];
	bool explicit_focus =
	    shale_rule_match_option(top->server, top, "focus", value, sizeof(value)) &&
	    (!strcmp(value, "true") || !strcmp(value, "on") || !strcmp(value, "1"));
	if (unmanaged && explicit_focus) {
		x->override_redirect = false;
	}
	wlr_xwayland_surface_activate(x, activated);
	x->override_redirect = unmanaged;
}

static void xwayland_toplevel_unmap(struct shale_toplevel *toplevel) {
	if (toplevel->xwayland_surface == NULL) {
		return;
	}
	/* A new window can get this address, and must still count as a focus change. */
	if (toplevel->server->pointer_follow_toplevel == toplevel) {
		toplevel->server->pointer_follow_toplevel = NULL;
	}
	shale_layer_forget_toplevel(toplevel->server, toplevel);
	shale_pointer_rebase(toplevel->server);
	if (toplevel->xwayland_surface->override_redirect) {
		wlr_scene_node_set_enabled(&toplevel->scene_tree->node, false);
		if (toplevel->server->focused_toplevel == toplevel) {
			shale_xwayland_set_activated(toplevel, false);
			toplevel->server->focused_toplevel = NULL;
			shale_keyboard_enter(toplevel->server, NULL);
			if (toplevel->xwayland_surface->parent &&
			    toplevel->xwayland_surface->parent->data) {
				shale_toplevel_activate_visible(
				    toplevel->xwayland_surface->parent->data);
			}
		}
		return;
	}
	if (!toplevel->close_snapshot_started) {
		toplevel->close_snapshot_started = shale_toplevel_start_close_snapshot(toplevel);
	}
	shale_foreign_toplevel_destroy(toplevel);
	shale_toplevel_reset_animation_state(toplevel);
	if (toplevel == toplevel->server->grabbed_toplevel) {
		shale_reset_cursor_mode(toplevel->server);
	}
	if (toplevel->node != NULL && toplevel->server->move_chord.node_id == toplevel->node->id) {
		shale_move_chord_cancel(toplevel->server);
	}
	if (toplevel->scratchpad_entry != NULL || toplevel->floating_entry != NULL) {
		shale_focus_fallback(toplevel->server, toplevel);
	}
	if (toplevel == toplevel->server->focused_toplevel) {
		toplevel->server->focused_toplevel = NULL;
	}
	if (toplevel->scratchpad_entry != NULL) {
		shale_scratchpad_remove(toplevel);
	} else if (toplevel->floating_entry != NULL) {
		shale_tree_remove_floating_toplevel(toplevel->server, toplevel);
	} else {
		shale_tree_remove_toplevel(toplevel->server, toplevel);
	}
	shale_overview_request_rebuild(toplevel->server);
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
		shale_pointer_rebase(toplevel->server);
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
		/* The map can have left the focus on a fullscreen window that is behind it now. */
		shale_refocus(toplevel->server);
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
	if (toplevel->scene_tree != NULL) {
		wlr_scene_node_destroy(&toplevel->scene_tree->node);
		toplevel->scene_tree = NULL;
		toplevel->content_tree = NULL;
		toplevel->blur = NULL;
		for (int i = 0; i < 4; i++) {
			toplevel->border[i] = NULL;
			toplevel->border_corner[i] = NULL;
		}
		toplevel->dim_overlay = NULL;
		toplevel->shadow = NULL;
	}
	/* The subsurface tree is a wl_surface addon and may already have
	 * destroyed itself before Xwayland's dissociate listener runs (Wine
	 * reuses menu XIDs with fresh wl_surfaces). Only the independent scene
	 * root is owned here; destroying the cached child is a double free. */
	if (toplevel->image_capture_scene != NULL) {
		wlr_scene_node_destroy(&toplevel->image_capture_scene->tree.node);
		toplevel->image_capture_scene = NULL;
		toplevel->image_capture_tree = NULL;
		toplevel->image_capture_source = NULL;
	}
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
		wlr_scene_node_destroy(&toplevel->scene_tree->node);
		toplevel->scene_tree = NULL;
		return;
	}
	/* Capture snapshots on unmap before scene helper teardown. */
	toplevel->unmap.notify = xwayland_surface_unmap;
	wl_signal_add(&toplevel->xwayland_surface->surface->events.unmap, &toplevel->unmap);
	toplevel->content_tree = wlr_scene_subsurface_tree_create(
	    toplevel->scene_tree, toplevel->xwayland_surface->surface);
	if (toplevel->content_tree == NULL) {
		wl_list_remove(&toplevel->unmap.link);
		wlr_scene_node_destroy(&toplevel->scene_tree->node);
		toplevel->scene_tree = NULL;
		toplevel->blur = NULL;
		return;
	}
	if (!toplevel->server->session_locked) {
		if (!toplevel->image_capture_scene) {
			toplevel->image_capture_scene = shale_capture_scene_create();
		}
		if (toplevel->image_capture_scene) {
			toplevel->image_capture_tree =
			    wlr_scene_subsurface_tree_create(&toplevel->image_capture_scene->tree,
							     toplevel->xwayland_surface->surface);
		}
	}
	if (!toplevel->server->session_locked && toplevel->image_capture_tree == NULL) {
		wl_list_remove(&toplevel->unmap.link);
		wlr_scene_node_destroy(&toplevel->scene_tree->node);
		toplevel->scene_tree = NULL;
		toplevel->content_tree = NULL;
		toplevel->blur = NULL;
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
 * shortcut: the new role starts like a first map (rules, desktop, focus); a shared detach path
 * (shale-tzy.6.5) would keep the desktop. */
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
		/* The window stays on screen: no close animation. */
		toplevel->close_snapshot_started = true;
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

/* X takes moves and restacks from the socket of the xwm, and the pointer from the Wayland socket.
 * So after a change X is behind until the next wake event has come back. */
static void x11_changed(struct shale_server *server) { server->x11_change = server->wake_sent + 1; }

bool shale_xwayland_behind(struct shale_server *server) {
	return server->wake_read < server->x11_change || server->xwayland_restack_idle != NULL;
}

/* In X coordinates. */
static void configure_x11(struct shale_server *server, struct wlr_xwayland_surface *surface, int x,
			  int y, int width, int height) {
	if (surface->x != x || surface->y != y || surface->width != width ||
	    surface->height != height) {
		x11_changed(server);
	}
	wlr_xwayland_surface_configure(surface, (int16_t)x, (int16_t)y, (uint16_t)width,
				       (uint16_t)height);
}

static void xwayland_surface_request_configure(struct wl_listener *listener, void *data) {
	struct shale_toplevel *toplevel = wl_container_of(listener, toplevel, request_configure);
	struct wlr_xwayland_surface_configure_event *event = data;

	if (toplevel->xwayland_surface == NULL) {
		return;
	}
	struct wlr_xwayland_surface *x = toplevel->xwayland_surface;
	if (x->override_redirect || !toplevel->node) {
		configure_x11(toplevel->server, x, event->x, event->y, event->width, event->height);
		return;
	}
	if (toplevel->node->state != NODE_FLOATING || toplevel->maximized) {
		/* Shale owns this box: tell the one client that asked, with no layout pass. */
		struct wlr_box box = toplevel->node->rectangle;
		int bw = shale_toplevel_border_width(toplevel);
		shale_toplevel_set_size(toplevel, box.width - 2 * bw, box.height - 2 * bw);
		return;
	}
	/* X11 geometry and size hints describe client content; Shale stores
	 * an outer box including its border. Convert before applying hints,
	 * then restore the outer dimensions exactly once. */
	struct wlr_box box = toplevel->node->rectangle;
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
	struct shale_floating_entry *entry = toplevel->floating_entry;
	if (entry != NULL && entry->desktop != NULL && entry->desktop->monitor != NULL) {
		shale_monitor_keep_reachable(toplevel->server, entry->desktop->monitor, &box);
	}
	shale_toplevel_apply_outer_box(toplevel, box);
}

static void xwayland_surface_request_activate(struct wl_listener *listener, void *data) {
	struct shale_toplevel *toplevel = wl_container_of(listener, toplevel, request_activate);
	(void)data;
	/* wlroots does not expose a validated input token for this request.
	 * Permit focus within the already foreground transient family (Wine
	 * palettes depend on it), but never switch desktops or activate a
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
	struct shale_desktop *owner =
	    toplevel->floating_entry ? toplevel->floating_entry->desktop
				     : shale_node_owning_desktop(toplevel->server, toplevel->node);
	bool visible = owner && owner->monitor && owner->monitor->desk == owner &&
		       toplevel->scene_tree && toplevel->scene_tree->node.enabled;
	if (family && visible && shale_toplevel_activate_visible(toplevel)) {
		return;
	}
	shale_toplevel_request_attention(toplevel, "x11-activation-request");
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
	shale_foreign_toplevel_update(toplevel);
}

static void xwayland_surface_set_class(struct wl_listener *listener, void *data) {
	(void)data;
	struct shale_toplevel *toplevel = wl_container_of(listener, toplevel, set_class);
	shale_foreign_toplevel_update(toplevel);
}

static void xwayland_surface_set_parent(struct wl_listener *listener, void *data) {
	(void)data;
	struct shale_toplevel *top = wl_container_of(listener, top, set_parent);
	shale_foreign_toplevel_update(top);
}
static void xwayland_surface_size_hints(struct wl_listener *listener, void *data) {
	(void)data;
	struct shale_toplevel *top = wl_container_of(listener, top, xwayland_size_hints);
	if (!top->node || top->node->state != NODE_FLOATING || top->maximized) {
		return;
	}
	int bw = shale_toplevel_border_width(top);
	struct wlr_box box = top->node->rectangle;
	box.width -= 2 * bw;
	box.height -= 2 * bw;
	shale_xwayland_constrain_size(top, &box);
	box.width += 2 * bw;
	box.height += 2 * bw;
	shale_toplevel_apply_outer_box(top, box);
	shale_border_update(top, shale_toplevel_is_focused(top->server, top));
	shale_effects_apply_toplevel(top);
}

void shale_xwayland_reconfigure_decorations(struct shale_toplevel *top) {
	if (!top->xwayland_surface) {
		return;
	}
	if (!top->node || top->xwayland_surface->override_redirect) {
		return;
	}
	if (top->node->state == NODE_FLOATING && !top->maximized) {
		/* Preserve client geometry across decoration changes, including
		 * pending ConfigureRequests, instead of interpreting the old
		 * outer box as content. */
		int old = top->applied_border_width, next = shale_toplevel_border_width(top);
		struct wlr_box box = top->node->rectangle;
		box.x += old - next;
		box.y += old - next;
		box.width += 2 * (next - old);
		box.height += 2 * (next - old);
		if (old != next) {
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
	shale_xwayland_reconfigure_decorations(top);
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
	} else {
		shale_tree_set_flag(top, NODE_FLAG_URGENT, false);
	}
}

static void xwayland_surface_destroy(struct wl_listener *listener, void *data) {
	struct shale_toplevel *toplevel = wl_container_of(listener, toplevel, destroy);
	(void)data;

	if (toplevel->scene_tree != NULL) {
		xwayland_toplevel_unmap(toplevel);
		wl_list_remove(&toplevel->commit.link);
		wlr_scene_node_destroy(&toplevel->scene_tree->node);
		toplevel->scene_tree = NULL;
		toplevel->content_tree = NULL;
		toplevel->blur = NULL;
		for (int i = 0; i < 4; i++) {
			toplevel->border[i] = NULL;
			toplevel->border_corner[i] = NULL;
		}
		toplevel->dim_overlay = NULL;
		toplevel->shadow = NULL;
	}
	shale_border_rects_apply(toplevel->border, toplevel->border_corner, SHALE_RECTS_DESTROY);
	if (toplevel->image_capture_scene != NULL) {
		wlr_scene_node_destroy(&toplevel->image_capture_scene->tree.node);
		toplevel->image_capture_scene = NULL;
		toplevel->image_capture_tree = NULL;
		toplevel->image_capture_source = NULL;
	}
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
	if (top->node && top->node->state == NODE_FLOATING &&
	    top->server->seat->pointer_state.button_count) {
		shale_begin_interactive(SHALE_CURSOR_MOVE, top, 0);
	}
}
static void xwayland_surface_resize(struct wl_listener *listener, void *data) {
	struct shale_toplevel *top = wl_container_of(listener, top, request_resize);
	struct wlr_xwayland_resize_event *event = data;
	if (top->node && top->node->state == NODE_FLOATING &&
	    top->server->seat->pointer_state.button_count) {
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
	if (connection && intern_atom(connection, "_NET_WM_STATE", &s->xwayland_wm_state_atom)) {
		xcb_change_property(connection, XCB_PROP_MODE_APPEND,
				    top->xwayland_surface->window_id, s->xwayland_wm_state_atom,
				    XCB_ATOM_ATOM, 32, 0, NULL);
	}
}

static void new_xwayland_surface(struct wl_listener *listener, void *data) {
	struct shale_server *server = wl_container_of(listener, server, new_xwayland_surface);
	struct wlr_xwayland_surface *surface = data;

	struct shale_toplevel *toplevel = shale_xcalloc(1, sizeof(*toplevel));
	toplevel->server = server;
	toplevel->xwayland_surface = surface;
	toplevel->image_capture_scene = shale_capture_scene_create();
	if (toplevel->image_capture_scene == NULL) {
		free(toplevel);
		return;
	}
	wl_list_insert(&server->capture_toplevels, &toplevel->capture_link);
	surface->data = toplevel;

	toplevel->destroy.notify = xwayland_surface_destroy;
	wl_signal_add(&surface->events.destroy, &toplevel->destroy);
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

void shale_xwayland_configure(struct shale_toplevel *top, int x, int y, int width, int height) {
	struct shale_server *server = top->server;
	configure_x11(server, top->xwayland_surface, x + server->xwayland_dx,
		      y + server->xwayland_dy, width, height);
}

/* Xwayland's root window covers only non-negative layout space, so an X11 window on an output
 * left of or above 0,0 gets no input (shale-bf9.43). Xwayland gets the layout moved to start
 * at 0,0, and X coordinates carry the same offset. */
static void sync_xwayland_layout(struct shale_server *server) {
	struct wlr_box box;
	wlr_output_layout_get_box(server->output_layout, NULL, &box);
	int dx = box.x < 0 ? -box.x : 0;
	int dy = box.y < 0 ? -box.y : 0;
	struct wlr_output_layout_output *layout_output, *tmp;
	wl_list_for_each_safe(layout_output, tmp, &server->xwayland_layout->outputs, link) {
		if (wlr_output_layout_get(server->output_layout, layout_output->output) == NULL) {
			wlr_output_layout_remove(server->xwayland_layout, layout_output->output);
		}
	}
	wl_list_for_each(layout_output, &server->output_layout->outputs, link) {
		wlr_output_layout_add(server->xwayland_layout, layout_output->output,
				      layout_output->x + dx, layout_output->y + dy);
	}
	if (dx == server->xwayland_dx && dy == server->xwayland_dy) {
		return;
	}
	int move_x = dx - server->xwayland_dx, move_y = dy - server->xwayland_dy;
	server->xwayland_dx = dx;
	server->xwayland_dy = dy;
	/* Windows stay where they are on screen; only their X coordinates change. */
	struct shale_toplevel *top;
	wl_list_for_each(top, &server->capture_toplevels, capture_link) {
		struct wlr_xwayland_surface *x = top->xwayland_surface;
		if (x == NULL) {
			continue;
		}
		/* An open menu or tooltip keeps its place on screen until its client moves it. */
		if (x->override_redirect) {
			continue;
		}
		configure_x11(server, x, x->x + move_x, x->y + move_y, x->width, x->height);
	}
}

static void handle_xwayland_layout_change(struct wl_listener *listener, void *data) {
	(void)data;
	struct shale_server *server = wl_container_of(listener, server, xwayland_layout_change);
	sync_xwayland_layout(server);
}

/* Put the default arrow on the X root window. Without it, an X11 window that sets no cursor of its
 * own has none to inherit, and Xwayland hides the pointer over it. */
void shale_xwayland_set_root_cursor(struct shale_server *server) {
	if (server->xwayland == NULL || wlr_xwayland_get_xwm_connection(server->xwayland) == NULL ||
	    !wlr_xcursor_manager_load(server->cursor_mgr, 1)) {
		return;
	}
	struct wlr_xcursor *cursor =
	    wlr_xcursor_manager_get_xcursor(server->cursor_mgr, "default", 1);
	if (cursor == NULL) {
		return;
	}
	struct wlr_xcursor_image *image = cursor->images[0];
	struct wlr_buffer *buffer = wlr_xcursor_image_get_buffer(image);
	if (buffer != NULL) {
		wlr_xwayland_set_cursor(server->xwayland, buffer, (int32_t)image->hotspot_x,
					(int32_t)image->hotspot_y);
	}
}

/* wlroots reads X events only when the socket of the xwm is readable, but each reply and each flush
 * can move events from the socket to the queue of xcb. They then wait there until other X traffic
 * comes, and a window that maps in that time is lost (shale-9yg). So when xcb read bytes, send the
 * xwm an event for no window: that makes the socket readable. A flush can move this event to the
 * queue too, so only its arrival in the xwm proves that the xwm read the queue: until then, more
 * bytes mean one more event. Its arrival also proves that X has done all that the xwm sent before
 * it, so one goes out after each move and restack too. */
union wake_event {
	xcb_map_notify_event_t map; /* event: its number, window: none */
	char bytes[32];
};

/* A flush blocks when Xwayland hangs and its socket is full: false, and nothing is sent. */
static bool send_wake(struct shale_server *server, xcb_connection_t *connection) {
	struct pollfd socket = {.fd = xcb_get_file_descriptor(connection), .events = POLLOUT};
	if (poll(&socket, 1, 0) < 0 || !(socket.revents & POLLOUT)) {
		return false;
	}
	union wake_event wake = {
	    .map = {.response_type = XCB_MAP_NOTIFY, .event = ++server->wake_sent}};
	xcb_window_t root = xcb_setup_roots_iterator(xcb_get_setup(connection)).data->root;
	xcb_send_event(connection, false, root, XCB_EVENT_MASK_SUBSTRUCTURE_REDIRECT, wake.bytes);
	xcb_flush(connection);
	return true;
}

static bool handle_x11_event(struct wlr_xwayland *xwayland, xcb_generic_event_t *event) {
	struct shale_server *server = xwayland->data;
	const xcb_map_notify_event_t *map = (const xcb_map_notify_event_t *)event;
	if ((event->response_type & 0x7f) != XCB_MAP_NOTIFY) {
		return false;
	}
	if (map->window != XCB_WINDOW_NONE) {
		shale_xwayland_restack(server); /* the xwm puts a new window at the bottom */
		return false;
	}
	server->xwm_read = xcb_total_read(wlr_xwayland_get_xwm_connection(xwayland));
	server->wake_read = map->event;
	if (server->wake_read == server->x11_hold.wake) {
		shale_xwayland_end_hold(server);
	}
	if (!shale_xwayland_behind(server)) {
		shale_pointer_rebase_if_due(server);
	}
	return true;
}

static int wake_xwm(void *data) {
	struct shale_server *server = data;
	xcb_connection_t *connection = wlr_xwayland_get_xwm_connection(server->xwayland);
	if (connection == NULL) {
		return 0;
	}
	uint64_t total = xcb_total_read(connection);
	if (total == server->xwm_read && server->wake_sent >= server->x11_change) {
		return 0;
	}
	if (send_wake(server, connection)) {
		server->xwm_read = total;
	} else {
		wl_event_source_timer_update(server->xwm_wake, 100);
	}
	return 0;
}

/* Each lazy start is a new X server. wlroots drops the seat when an idle
 * server exits (no clipboard sync after a restart), and atoms from the old
 * server are invalid. */
static void xwayland_ready(struct wl_listener *listener, void *data) {
	(void)data;
	struct shale_server *server = wl_container_of(listener, server, xwayland_ready);
	wlr_xwayland_set_seat(server->xwayland, server->seat);
	server->xwayland_frame_extents_atom = 0;
	server->xwayland_wm_state_atom = 0;
	server->xwm_read = 0;
	server->wake_read = server->x11_change = server->wake_sent;
	shale_xwayland_set_root_cursor(server);
}

static void set_xwayland_display(struct shale_server *server) {
	if (server->xwayland->display_name != NULL) {
		setenv("DISPLAY", server->xwayland->display_name, true);
		shale_session_import_environment();
		shale_log_info("xwayland: DISPLAY=%s", server->xwayland->display_name);
	}
}

static bool start_xwayland(struct shale_server *server) {
	/* A disable keeps the server but unsets DISPLAY: export it again. */
	if (server->xwayland != NULL) {
		const char *display = getenv("DISPLAY");
		if (display == NULL || server->xwayland->display_name == NULL ||
		    strcmp(display, server->xwayland->display_name) != 0) {
			set_xwayland_display(server);
		}
		return true;
	}
	if (server->compositor == NULL || server->seat == NULL) {
		shale_log_error("xwayland: compositor/seat not ready");
		return false;
	}
	server->xwayland = wlr_xwayland_create(server->wl_display, server->compositor, true);
	if (server->xwayland == NULL) {
		shale_log_error("xwayland: failed to create lazy server");
		return true;
	}
	wlr_xwayland_set_seat(server->xwayland, server->seat);
	server->new_xwayland_surface.notify = new_xwayland_surface;
	wl_signal_add(&server->xwayland->events.new_surface, &server->new_xwayland_surface);
	server->xwayland_ready.notify = xwayland_ready;
	wl_signal_add(&server->xwayland->events.ready, &server->xwayland_ready);
	server->xwayland_layout_change.notify = handle_xwayland_layout_change;
	wl_signal_add(&server->output_layout->events.change, &server->xwayland_layout_change);
	sync_xwayland_layout(server);
	server->xwayland->data = server;
	server->xwayland->user_event_handler = handle_x11_event;
	/* The loop calls a check source after each dispatch; the timer is only for a new try. */
	server->xwm_wake = wl_event_loop_add_timer(wl_display_get_event_loop(server->wl_display),
						   wake_xwm, server);
	if (server->xwm_wake != NULL) {
		wl_event_source_check(server->xwm_wake);
	}
	set_xwayland_display(server);
	return true;
}

static void collect_x11_window(struct wlr_scene_buffer *buffer, int sx, int sy, void *data) {
	(void)sx;
	(void)sy;
	struct wlr_scene_surface *scene_surface = wlr_scene_surface_try_from_buffer(buffer);
	struct wlr_xwayland_surface *surface =
	    scene_surface != NULL
		? wlr_xwayland_surface_try_from_wlr_surface(scene_surface->surface)
		: NULL;
	/* A window with no place in the stack yet gets a restack when X maps it. A window that
	 * fades out takes no input. */
	if (surface != NULL && !surface->override_redirect &&
	    !wl_list_empty(&surface->stack_link) && !shale_toplevel_hiding(surface->data)) {
		struct wlr_xwayland_surface **slot =
		    (struct wlr_xwayland_surface **)wl_array_add(data, sizeof(*slot));
		if (slot != NULL) {
			*slot = surface;
		}
	}
}

/* Xwayland sends a click to the top X window at that point, so X needs the order of the scene.
 * From the top down each window goes directly below the last one: hidden windows end up at the
 * bottom, and no step puts a window above one that must cover it. */
static void restack_x11(void *data) {
	struct shale_server *server = data;
	server->xwayland_restack_idle = NULL;
	struct wl_array order; /* the visible windows, bottom to top */
	wl_array_init(&order);
	wlr_scene_node_for_each_buffer(&server->scene->tree.node, collect_x11_window, &order);
	struct wlr_xwayland_surface **windows = (struct wlr_xwayland_surface **)order.data;
	struct wlr_xwayland_surface *above = NULL;
	for (size_t i = order.size / sizeof(*windows); i-- > 0; above = windows[i]) {
		struct wl_list *next = windows[i]->stack_link.next;
		if (above == NULL) {
			wlr_xwayland_surface_restack(windows[i], NULL, XCB_STACK_MODE_ABOVE);
		} else if (next != &above->stack_link) {
			wlr_xwayland_surface_restack(windows[i], above, XCB_STACK_MODE_BELOW);
		}
		if (windows[i]->stack_link.next != next) {
			x11_changed(server);
		}
	}
	wl_array_release(&order);
	if (!shale_xwayland_behind(server)) {
		shale_pointer_rebase_if_due(server); /* nothing sent, so no wake event comes */
	}
}

void shale_xwayland_restack(struct shale_server *server) {
	if (server->xwayland != NULL && server->xwayland_restack_idle == NULL) {
		server->xwayland_restack_idle = wl_event_loop_add_idle(
		    wl_display_get_event_loop(server->wl_display), restack_x11, server);
	}
}

/* X takes the moves and the order of the windows from the socket of the xwm, and the clicks from
 * the Wayland socket. A press that overtakes a move finds two windows at one place, or the wrong
 * one on top. So it waits in shale until X has done the last move, and what follows for the same
 * client queues behind it. X may hang: all of it goes out at once when the pointer or the keyboard
 * leaves the client, and after HOLD_LIMIT_MS. */
#define HOLD_LIMIT_MS 2000

struct held_event {
	enum { HELD_MOTION, HELD_BUTTON, HELD_AXIS, HELD_FRAME, HELD_KEY, HELD_MODIFIERS } type;
	uint32_t time;
	uint32_t code, state; /* a button or a key */
	double x, y;	      /* a motion */
	struct wlr_pointer_axis_event axis;
	struct wlr_keyboard_modifiers modifiers;
};

static void send_held(struct wlr_seat *seat, const struct held_event *held) {
	switch (held->type) {
	case HELD_MOTION:
		wlr_seat_pointer_send_motion(seat, held->time, held->x, held->y);
		break;
	case HELD_BUTTON:
		wlr_seat_pointer_send_button(seat, held->time, held->code, held->state);
		break;
	case HELD_AXIS:
		wlr_seat_pointer_send_axis(seat, held->time, held->axis.orientation,
					   held->axis.delta, held->axis.delta_discrete,
					   held->axis.source, held->axis.relative_direction);
		break;
	case HELD_FRAME:
		wlr_seat_pointer_send_frame(seat);
		break;
	case HELD_KEY:
		wlr_seat_keyboard_send_key(seat, held->time, held->code, held->state);
		break;
	case HELD_MODIFIERS:
		wlr_seat_keyboard_send_modifiers(seat, &held->modifiers);
		break;
	}
}

static void hold_event(struct shale_server *server, struct held_event event) {
	struct wl_array *events = &server->x11_hold.events;
	struct held_event *slot =
	    events->size < 4096 * sizeof(*slot) ? wl_array_add(events, sizeof(*slot)) : NULL;
	if (slot != NULL) {
		*slot = event;
	} else {
		shale_xwayland_end_hold(server);
		send_held(server->seat, &event);
	}
}

static void hold_pointer_enter(struct wlr_seat_pointer_grab *grab, struct wlr_surface *surface,
			       double sx, double sy) {
	if (surface != grab->seat->pointer_state.focused_surface) {
		shale_xwayland_end_hold(grab->data);
	}
	wlr_seat_pointer_enter(grab->seat, surface, sx, sy);
}

static void hold_pointer_clear_focus(struct wlr_seat_pointer_grab *grab) {
	shale_xwayland_end_hold(grab->data);
	wlr_seat_pointer_clear_focus(grab->seat);
}

static void hold_pointer_motion(struct wlr_seat_pointer_grab *grab, uint32_t time, double sx,
				double sy) {
	wlr_seat_pointer_warp(grab->seat, sx, sy); /* the next motion of a drag starts there */
	hold_event(grab->data,
		   (struct held_event){.type = HELD_MOTION, .time = time, .x = sx, .y = sy});
}

static uint32_t hold_pointer_button(struct wlr_seat_pointer_grab *grab, uint32_t time,
				    uint32_t button, enum wl_pointer_button_state state) {
	hold_event(
	    grab->data,
	    (struct held_event){.type = HELD_BUTTON, .time = time, .code = button, .state = state});
	return 0;
}

static void hold_pointer_axis(struct wlr_seat_pointer_grab *grab, uint32_t time,
			      enum wl_pointer_axis orientation, double value, int32_t discrete,
			      enum wl_pointer_axis_source source,
			      enum wl_pointer_axis_relative_direction direction) {
	hold_event(grab->data, (struct held_event){.type = HELD_AXIS,
						   .time = time,
						   .axis = {.orientation = orientation,
							    .delta = value,
							    .delta_discrete = discrete,
							    .source = source,
							    .relative_direction = direction}});
}

static void hold_pointer_frame(struct wlr_seat_pointer_grab *grab) {
	hold_event(grab->data, (struct held_event){.type = HELD_FRAME});
}

static const struct wlr_pointer_grab_interface hold_pointer = {
    .enter = hold_pointer_enter,
    .clear_focus = hold_pointer_clear_focus,
    .motion = hold_pointer_motion,
    .button = hold_pointer_button,
    .axis = hold_pointer_axis,
    .frame = hold_pointer_frame,
};

static void hold_keyboard_enter(struct wlr_seat_keyboard_grab *grab, struct wlr_surface *surface,
				const uint32_t keys[], size_t count,
				const struct wlr_keyboard_modifiers *modifiers) {
	if (surface != grab->seat->keyboard_state.focused_surface) {
		shale_xwayland_end_hold(grab->data);
	}
	wlr_seat_keyboard_enter(grab->seat, surface, keys, count, modifiers);
}

static void hold_keyboard_clear_focus(struct wlr_seat_keyboard_grab *grab) {
	shale_xwayland_end_hold(grab->data);
	wlr_seat_keyboard_clear_focus(grab->seat);
}

static void hold_keyboard_key(struct wlr_seat_keyboard_grab *grab, uint32_t time, uint32_t key,
			      uint32_t state) {
	hold_event(grab->data, (struct held_event){
				   .type = HELD_KEY, .time = time, .code = key, .state = state});
}

static void hold_keyboard_modifiers(struct wlr_seat_keyboard_grab *grab,
				    const struct wlr_keyboard_modifiers *modifiers) {
	hold_event(grab->data,
		   (struct held_event){.type = HELD_MODIFIERS,
				       .modifiers = modifiers != NULL
							? *modifiers
							: (struct wlr_keyboard_modifiers){0}});
}

static const struct wlr_keyboard_grab_interface hold_keyboard = {
    .enter = hold_keyboard_enter,
    .clear_focus = hold_keyboard_clear_focus,
    .key = hold_keyboard_key,
    .modifiers = hold_keyboard_modifiers,
};

static int hold_limit(void *data) {
	shale_xwayland_end_hold(data);
	return 0;
}

/* Before a press goes to the surface under the pointer. */
void shale_xwayland_hold_press(struct shale_server *server) {
	struct wlr_seat *seat = server->seat;
	struct shale_x11_hold *hold = &server->x11_hold;
	struct wlr_surface *surface = seat->pointer_state.focused_surface;
	xcb_connection_t *connection =
	    server->xwayland != NULL ? wlr_xwayland_get_xwm_connection(server->xwayland) : NULL;
	if (connection == NULL || surface == NULL || wlr_seat_pointer_has_grab(seat) ||
	    wlr_xwayland_surface_try_from_wlr_surface(surface) == NULL) {
		return;
	}
	shale_xwayland_end_hold(server); /* a session lock took its grab */
	if (server->xwayland_restack_idle != NULL) {
		wl_event_source_remove(server->xwayland_restack_idle);
		restack_x11(server);
	}
	if (!shale_xwayland_behind(server) ||
	    (server->wake_sent < server->x11_change && !send_wake(server, connection))) {
		return;
	}
	struct wl_event_source *limit = wl_event_loop_add_timer(
	    wl_display_get_event_loop(server->wl_display), hold_limit, server);
	if (limit == NULL) {
		return;
	}
	wl_event_source_timer_update(limit, HOLD_LIMIT_MS);
	*hold = (struct shale_x11_hold){
	    .limit = limit,
	    .surface = surface,
	    .x = seat->pointer_state.sx,
	    .y = seat->pointer_state.sy,
	    .wake = server->x11_change,
	    .pointer = {.interface = &hold_pointer, .data = server},
	    .keyboard = {.interface = &hold_keyboard, .data = server},
	};
	wl_array_init(&hold->events);
	wlr_seat_pointer_start_grab(seat, &hold->pointer);
	if (!wlr_seat_keyboard_has_grab(seat) &&
	    seat->keyboard_state.focused_client == seat->pointer_state.focused_client) {
		wlr_seat_keyboard_start_grab(seat, &hold->keyboard);
	}
}

/* Sends what waits, or drops it when its window is gone: wlroots has cleared the focus then. */
void shale_xwayland_end_hold(struct shale_server *server) {
	struct wlr_seat *seat = server->seat;
	struct shale_x11_hold hold = server->x11_hold;
	if (hold.wake == 0) {
		return;
	}
	server->x11_hold.wake = 0;
	wl_event_source_remove(hold.limit);
	if (seat->pointer_state.grab == &server->x11_hold.pointer) {
		wlr_seat_pointer_end_grab(seat);
	}
	if (seat->keyboard_state.grab == &server->x11_hold.keyboard) {
		wlr_seat_keyboard_end_grab(seat);
	}
	if (seat->pointer_state.focused_surface == hold.surface && hold.surface->mapped) {
		shale_pointer_send_point(server, hold.x, hold.y);
		struct held_event *held;
		bool keyboard =
		    seat->keyboard_state.focused_client == seat->pointer_state.focused_client;
		wl_array_for_each(held, &hold.events) {
			if (keyboard || (held->type != HELD_KEY && held->type != HELD_MODIFIERS)) {
				send_held(seat, held);
			}
		}
	}
	wl_array_release(&hold.events);
}

static void unset_xwayland_display(struct shale_server *server) {
	if (server->xwayland == NULL || server->xwayland->display_name == NULL) {
		return;
	}
	const char *display = getenv("DISPLAY");
	if (display != NULL && strcmp(display, server->xwayland->display_name) == 0) {
		unsetenv("DISPLAY");
	}
}

void shale_xwayland_finish(struct shale_server *server) {
	if (server->xwayland == NULL) {
		return;
	}
	unset_xwayland_display(server);
	shale_xwayland_end_hold(server);
	wl_list_remove(&server->new_xwayland_surface.link);
	wl_list_remove(&server->xwayland_ready.link);
	wl_list_remove(&server->xwayland_layout_change.link);
	if (server->xwm_wake != NULL) {
		wl_event_source_remove(server->xwm_wake);
		server->xwm_wake = NULL;
	}
	if (server->xwayland_restack_idle != NULL) {
		wl_event_source_remove(server->xwayland_restack_idle);
		server->xwayland_restack_idle = NULL;
	}
	wlr_xwayland_destroy(server->xwayland);
	server->xwayland = NULL;
}

bool shale_xwayland_update(struct shale_server *server) {
	if (shale_config_get_bool(server, "xwayland.enabled", true)) {
		return start_xwayland(server);
	}
	unset_xwayland_display(server);
	return true;
}
