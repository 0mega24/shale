// SPDX-License-Identifier: BSD-2-Clause
#include <stdlib.h>
#include <string.h>
#include <wlr/types/wlr_xdg_dialog_v1.h>
#include <wlr/xwayland.h>

#include "base/geometry.h"
#include "shale.h"

bool shale_toplevel_rule_bool(struct shale_server *server, struct shale_toplevel *toplevel,
			      const char *key, bool *out) {
	char value[32];
	if (!shale_rule_match_option(server, toplevel, key, value, sizeof(value))) {
		return false;
	}
	return shale_config_parse_bool(value, out);
}

static void apply_rule_flag(struct shale_toplevel *toplevel, const char *key, unsigned int bit) {
	bool value;
	if (shale_toplevel_rule_bool(toplevel->server, toplevel, key, &value)) {
		shale_tree_set_flag(toplevel, bit, value);
	}
}

static void apply_rule_center(struct shale_toplevel *toplevel, struct shale_subspace *dest) {
	struct shale_length position[2];
	bool value;
	if (!shale_toplevel_rule_bool(toplevel->server, toplevel, "center", &value) || !value ||
	    shale_rule_get_position(toplevel, position) || toplevel->node == NULL ||
	    toplevel->state != NODE_FLOATING) {
		return;
	}

	shale_toplevel_apply_outer_box(
	    toplevel, box_center_in(toplevel->node->rectangle, shale_subspace_layout_rect(dest)));
	shale_border_update(toplevel, false);
}

static struct shale_subspace *rule_subspace(struct shale_server *server, const char *value) {
	struct shale_monitor *m = shale_focused_monitor(server);
	if (strcmp(value, "focused") == 0 || strcmp(value, "last") == 0 ||
	    strcmp(value, "newest") == 0) {
		return shale_focused_subspace(server);
	}
	if (strcmp(value, "next") == 0) {
		if (m->subspace != NULL && m->subspace->next != NULL) {
			return m->subspace->next;
		}
		return m->subspace_head;
	}
	if (strcmp(value, "prev") == 0) {
		if (m->subspace != NULL && m->subspace->prev != NULL) {
			return m->subspace->prev;
		}
		return m->subspace_tail;
	}
	return shale_placement_find(server, value);
}

static bool toplevel_is_transient(struct shale_toplevel *toplevel) {
	if (toplevel->xdg_toplevel != NULL) {
		struct wlr_xdg_dialog_v1 *dialog =
		    wlr_xdg_dialog_v1_try_from_wlr_xdg_toplevel(toplevel->xdg_toplevel);
		/* Toolkits can construct this optional object for ordinary
		 * windows. Its existence is not a request to leave the BSP
		 * tree. */
		return toplevel->xdg_toplevel->parent != NULL || (dialog != NULL && dialog->modal);
	}
	if (toplevel->xwayland_surface != NULL) {
		struct wlr_xwayland_surface *xsurface = toplevel->xwayland_surface;
		return xsurface->parent != NULL || xsurface->modal ||
		       wlr_xwayland_surface_has_window_type(
			   xsurface, WLR_XWAYLAND_NET_WM_WINDOW_TYPE_DIALOG) ||
		       wlr_xwayland_surface_has_window_type(
			   xsurface, WLR_XWAYLAND_NET_WM_WINDOW_TYPE_SPLASH) ||
		       wlr_xwayland_surface_has_window_type(
			   xsurface, WLR_XWAYLAND_NET_WM_WINDOW_TYPE_UTILITY);
	}
	return false;
}

bool shale_toplevel_has_fixed_size(struct shale_toplevel *toplevel) {
	if (toplevel->xwayland_surface && toplevel->xwayland_surface->size_hints) {
		xcb_size_hints_t *h = toplevel->xwayland_surface->size_hints;
		return h->min_width > 0 && h->min_height > 0 && h->min_width == h->max_width &&
		       h->min_height == h->max_height;
	}
	if (toplevel->xdg_toplevel == NULL) {
		return false;
	}
	struct wlr_xdg_toplevel_state *state = &toplevel->xdg_toplevel->current;
	return state->min_width > 0 && state->min_width == state->max_width &&
	       state->min_height > 0 && state->min_height == state->max_height;
}

static struct wlr_box center_box_in_subspace(struct wlr_box box, struct shale_subspace *d) {
	box.width = positive_or_one(box.width);
	box.height = positive_or_one(box.height);
	return box_center_in(box, shale_subspace_layout_rect(d));
}

bool shale_toplevel_geometry_size(struct shale_toplevel *toplevel, struct shale_isize *size) {
	if (toplevel->xdg_toplevel != NULL && toplevel->xdg_toplevel->base != NULL) {
		struct wlr_box *geo = &toplevel->xdg_toplevel->base->geometry;
		if (geo->width > 0 && geo->height > 0) {
			size->width = geo->width;
			size->height = geo->height;
			return true;
		}
	}
	return false;
}

static struct wlr_box transient_floating_box(struct shale_toplevel *toplevel,
					     struct shale_subspace *d) {
	struct wlr_surface *surface = shale_toplevel_surface(toplevel);
	struct wlr_box box = {0};
	struct shale_isize geometry;
	if (shale_toplevel_geometry_size(toplevel, &geometry)) {
		box.width = geometry.width;
		box.height = geometry.height;
	} else if (surface != NULL && surface->current.width > 0 && surface->current.height > 0) {
		box.width = surface->current.width;
		box.height = surface->current.height;
	} else if (toplevel->xwayland_surface != NULL && toplevel->xwayland_surface->width > 0 &&
		   toplevel->xwayland_surface->height > 0) {
		box.width = toplevel->xwayland_surface->width;
		box.height = toplevel->xwayland_surface->height;
	} else {
		struct wlr_box bounds = shale_subspace_layout_rect(d);
		box.width = bounds.width / 3;
		box.height = bounds.height / 3;
	}
	shale_xwayland_constrain_size(toplevel, &box);
	int bw = shale_subspace_border_width(toplevel->server, d);
	if (shale_toplevel_server_decorations(toplevel)) {
		box.width += bw * 2;
		box.height += bw * 2;
	}
	return shale_rule_place(toplevel, center_box_in_subspace(box, d),
				shale_subspace_layout_rect(d));
}

static struct shale_monitor *rule_monitor(struct shale_server *server, const char *value) {
	if (strcmp(value, "focused") == 0 || strcmp(value, "last") == 0 ||
	    strcmp(value, "newest") == 0) {
		return shale_focused_monitor(server);
	}
	if (strcmp(value, "next") == 0) {
		if (server->mon != NULL && server->mon->next != NULL) {
			return server->mon->next;
		}
		return server->mon_head;
	}
	if (strcmp(value, "prev") == 0) {
		if (server->mon != NULL && server->mon->prev != NULL) {
			return server->mon->prev;
		}
		return server->mon_tail;
	}
	for (struct shale_monitor *m = server->mon_head; m != NULL; m = m->next) {
		if (strcmp(value, m->name) == 0) {
			return m;
		}
	}
	return NULL;
}

void shale_toplevel_apply_requested_fullscreen(struct shale_toplevel *toplevel) {
	struct wlr_xdg_toplevel *xdg = toplevel->xdg_toplevel;
	if (xdg == NULL || toplevel->node == NULL) {
		return;
	}
	shale_toplevel_request_fullscreen(toplevel, xdg->requested.fullscreen,
					  xdg->requested.fullscreen_output);
}

void shale_toplevel_request_attention(struct shale_toplevel *top, const char *reason) {
	if (!top || !top->node) {
		return;
	}
	struct wlr_surface *focused =
	    top->server->seat ? top->server->seat->keyboard_state.focused_surface : NULL;
	struct shale_subspace *owner = shale_toplevel_subspace(top);
	bool visible = shale_subspace_shown(owner);
	bool acknowledged = visible && focused &&
			    wlr_surface_get_root_surface(focused) == shale_toplevel_surface(top) &&
			    top->scene_tree && top->scene_tree->node.enabled &&
			    !top->server->session_locked;
	bool urgent = !acknowledged;
	shale_log_debug("attention: node=0x%x app=%s reason=%s urgent=%s", top->node->id,
			shale_toplevel_app_id(top) ? shale_toplevel_app_id(top) : "", reason,
			urgent ? "true" : "false");
	shale_tree_set_flag(top, NODE_FLAG_URGENT, urgent);
}

bool shale_toplevel_activate_visible(struct shale_toplevel *top) {
	struct shale_server *s = top->server;
	bool shown_scratch = top->scratchpad_entry != NULL && top->scene_tree->node.enabled &&
			     !shale_toplevel_hiding(top);
	if (s->session_locked || (top->node == NULL && !shown_scratch) ||
	    !shale_toplevel_surface(top)->mapped || !shale_toplevel_has_monitor(top)) {
		return false;
	}
	if (!shale_toplevel_show_for_focus(top)) {
		return true;
	}
	struct shale_subspace *d = shale_toplevel_subspace(top);
	/* Re-activating the window that already holds keyboard focus is a
	 * no-op. Qt's X11 modal dialogs re-send _NET_ACTIVE_WINDOW whenever
	 * focus events arrive; acting on each repeat livelocks the compositor.
	 */
	struct wlr_surface *kb = s->seat->keyboard_state.focused_surface;
	if (s->focused_toplevel == top && kb &&
	    wlr_surface_get_root_surface(kb) == shale_toplevel_surface(top) && top->scene_tree &&
	    top->scene_tree->node.enabled && (!d || !d->monitor || shale_subspace_shown(d))) {
		return true;
	}
	/* Not shale_subspace_focus(): it gives the keyboard to the last window of the subspace
	 * first. For a floating X11 modal that is its parent, which makes Qt request the modal
	 * again, forever. */
	shale_subspace_show(s, d);
	if (top->scene_tree) {
		shale_toplevel_set_enabled(top, true);
	}
	shale_focus_toplevel(top, shale_toplevel_surface(top));
	shale_tree_set_flag(top, NODE_FLAG_URGENT, false);
	return true;
}

/* The rule of the window decides, else what the server allows. A rule takes no focus from a drag or
 * from what holds all input. */
enum shale_activation shale_toplevel_find_activation(struct shale_toplevel *toplevel,
						     bool allowed) {
	struct shale_server *server = toplevel->server;
	char value[16];
	if (shale_rule_match_option(server, toplevel, "activation", value, sizeof(value))) {
		if (strcmp(value, "off") == 0) {
			return SHALE_ACTIVATION_OFF;
		}
		if (strcmp(value, "urgent") == 0) {
			return SHALE_ACTIVATION_URGENT;
		}
		allowed =
		    allowed || (strcmp(value, "focus") == 0 && !shale_input_is_modal(server) &&
				server->cursor_mode == SHALE_CURSOR_PASSTHROUGH);
	}
	return allowed ? SHALE_ACTIVATION_FOCUS : SHALE_ACTIVATION_URGENT;
}

void shale_toplevel_apply_activation(struct shale_toplevel *toplevel,
				     enum shale_activation activation, const char *reason) {
	if (activation == SHALE_ACTIVATION_OFF ||
	    (activation == SHALE_ACTIVATION_FOCUS && shale_toplevel_activate_visible(toplevel))) {
		return;
	}
	shale_toplevel_request_attention(toplevel, reason);
}

static void apply_rule_layer_and_flags(struct shale_toplevel *toplevel) {
	char layer[32];
	if (shale_rule_match_option(toplevel->server, toplevel, "layer", layer, sizeof(layer))) {
		if (strcmp(layer, "below") == 0) {
			shale_tree_set_layer(toplevel, LAYER_BELOW);
		} else if (strcmp(layer, "above") == 0) {
			shale_tree_set_layer(toplevel, LAYER_ABOVE);
		} else if (strcmp(layer, "normal") == 0) {
			shale_tree_set_layer(toplevel, LAYER_NORMAL);
		}
	}
	apply_rule_flag(toplevel, "sticky", NODE_FLAG_STICKY);
	apply_rule_flag(toplevel, "locked", NODE_FLAG_LOCKED);
	apply_rule_flag(toplevel, "marked", NODE_FLAG_MARKED);
	apply_rule_flag(toplevel, "urgent", NODE_FLAG_URGENT);
	apply_rule_flag(toplevel, "hidden", NODE_FLAG_HIDDEN);
}

static struct shale_monitor *map_monitor(struct shale_toplevel *toplevel) {
	char monitor[128];
	if (shale_rule_match_option(toplevel->server, toplevel, "monitor", monitor,
				    sizeof(monitor))) {
		struct shale_monitor *m = rule_monitor(toplevel->server, monitor);
		if (m != NULL) {
			return m;
		}
	}
	return shale_focused_monitor(toplevel->server);
}

/* The subspace where the window opens. NULL on a blank monitor. */
static struct shale_subspace *map_subspace(struct shale_toplevel *toplevel) {
	const struct shale_monitor *m = map_monitor(toplevel);
	struct shale_subspace *dest = m != NULL ? m->subspace : NULL;
	char subspace[128];
	if (shale_rule_match_option(toplevel->server, toplevel, "workspace", subspace,
				    sizeof(subspace))) {
		struct shale_subspace *rule_dest = rule_subspace(toplevel->server, subspace);
		if (rule_dest != NULL) {
			dest = rule_dest;
		}
	}
	shale_placement_open(toplevel->server, dest);
	return dest;
}

/* A window that shows late that it is a dialog drew at the size of a tile: it chooses its own, and
 * the box follows. Not if a rule has the size. */
void shale_toplevel_ask_dialog_size(struct shale_toplevel *toplevel) {
	struct shale_length size[2];
	if (!shale_rule_get_size(toplevel, size)) {
		wlr_xdg_toplevel_set_size(toplevel->xdg_toplevel, 0, 0);
	}
}

/* A window that maps again starts from nothing. */
static void toplevel_reset_state(struct shale_toplevel *toplevel) {
	toplevel->state = NODE_TILED;
	toplevel->layer = LAYER_NORMAL;
	toplevel->flags = 0;
	toplevel->hidden_with = 0;
}

/* The first configure has the size of the place that the window will get, so its first frame fits.
 * A dialog, and a window that shale places by its own size, chooses. */
void shale_toplevel_configure_first(struct shale_toplevel *toplevel) {
	struct shale_server *server = toplevel->server;
	struct wlr_xdg_toplevel *xdg = toplevel->xdg_toplevel;
	struct shale_subspace *d = map_subspace(toplevel);
	struct wlr_box box = {0};
	bool border = true;
	shale_toplevel_rule_bool(server, toplevel, "border", &border);
	toplevel_reset_state(toplevel);
	if (d != NULL && shale_rule_match_state(server, toplevel, "scratch")) {
		box = box_inset(shale_scratchpad_box(toplevel),
				shale_toplevel_border_width(toplevel));
	} else if (d == NULL || toplevel_is_transient(toplevel) ||
		   shale_toplevel_has_fixed_size(toplevel)) {
		/* box stays empty */
	} else if (xdg->requested.fullscreen ||
		   shale_rule_match_state(server, toplevel, "fullscreen")) {
		box = shale_subspace_full_rect(d);
		wlr_xdg_toplevel_set_fullscreen(xdg, true);
	} else if (!shale_rule_match_state(server, toplevel, "floating")) {
		if (!border) {
			toplevel->flags = NODE_FLAG_BORDERLESS;
		}
		box = shale_tree_next_box(server, toplevel, d);
		toplevel->last_tiled_edges_sent =
		    WLR_EDGE_TOP | WLR_EDGE_BOTTOM | WLR_EDGE_LEFT | WLR_EDGE_RIGHT;
		wlr_xdg_toplevel_set_tiled(xdg, (uint32_t)toplevel->last_tiled_edges_sent);
	} else if (!xdg->requested.maximized) {
		box = default_floating_box(server, toplevel, d);
		if (border) {
			box = box_inset(box, shale_subspace_border_width(server, d));
		}
	}
	wlr_xdg_toplevel_set_size(xdg, box.width, box.height);
}

void shale_toplevel_map(struct shale_toplevel *toplevel) {
	toplevel_reset_state(toplevel);
	shale_private_update(toplevel->server);
	if (shale_rule_match_state(toplevel->server, toplevel, "scratch")) {
		shale_scratchpad_add(toplevel->server, toplevel);
		apply_rule_layer_and_flags(toplevel);
		return;
	}

	struct shale_subspace *mapped_from = shale_focused_subspace(toplevel->server);
	struct shale_subspace *dest = map_subspace(toplevel);
	if (dest == NULL) {
		struct shale_monitor *blank = map_monitor(toplevel);
		dest = shale_placement_open_blank(toplevel->server, blank);
		if (blank == shale_focused_monitor(toplevel->server)) {
			mapped_from = dest;
		}
	}
	bool floating = shale_rule_match_state(toplevel->server, toplevel, "floating");
	bool transient = toplevel_is_transient(toplevel) || shale_toplevel_has_fixed_size(toplevel);
	bool allow_focus = true;
	bool follow = false;
	bool animate = true;
	shale_toplevel_rule_bool(toplevel->server, toplevel, "follow", &follow);
	if (dest != mapped_from) {
		allow_focus = false;
	}
	if (transient) {
		bool had_tile = toplevel->last_tiled_edges_sent != WLR_EDGE_NONE;
		struct wlr_box box = transient_floating_box(toplevel, dest);
		if (shale_tree_add_floating_toplevel_on_subspace(toplevel->server, toplevel, dest,
								 box, false)) {
			animate = false;
			if (had_tile && toplevel->xdg_toplevel != NULL) {
				shale_toplevel_ask_dialog_size(toplevel);
			}
		} else {
			shale_tree_insert_toplevel_on_subspace(toplevel->server, toplevel, dest);
		}
	} else {
		toplevel->opened.box = transient_floating_box(toplevel, dest);
		shale_tree_insert_toplevel_on_subspace(toplevel->server, toplevel, dest);
		toplevel->opened.tile = toplevel->node->rectangle;
		toplevel->opened.msec = shale_now_msec();
	}
	shale_toplevel_set_enabled(toplevel, shale_node_drawn(dest, toplevel->node));
	if (floating && !transient) {
		shale_tree_float_toplevel(toplevel->server, toplevel);
		apply_rule_center(toplevel, dest);
	} else if (shale_rule_match_state(toplevel->server, toplevel, "fullscreen")) {
		shale_tree_set_fullscreen(toplevel->server, toplevel, true);
	}
	struct wlr_xwayland_surface *x = toplevel->xwayland_surface;
	toplevel->maximized = false;
	if (x != NULL
		? x->maximized_horz || x->maximized_vert
		: toplevel->xdg_toplevel != NULL && toplevel->xdg_toplevel->requested.maximized) {
		shale_toplevel_request_maximized(toplevel, !floating); /* the rule decides */
	}
	if (toplevel->xdg_toplevel != NULL && toplevel->xdg_toplevel->requested.fullscreen) {
		shale_toplevel_apply_requested_fullscreen(toplevel);
	}
	apply_rule_layer_and_flags(toplevel);
	if (shale_scratchpad_hide_dialog(toplevel)) {
		toplevel->activation_urgent = true;
	}
	shale_toplevel_apply_rule_effects(toplevel);
	shale_foreign_toplevel_create(toplevel);
	if (animate) {
		shale_toplevel_start_open_animation(toplevel);
	}
	shale_effects_apply_toplevel(toplevel);
	struct shale_subspace *owner = shale_node_owning_subspace(toplevel->server, toplevel->node);
	if (!allow_focus && follow && owner != NULL) {
		shale_subspace_focus(toplevel->server, owner);
		allow_focus = true;
	}
	/* Under a fullscreen window, or hidden, nobody sees it: it waits there, also
	 * when a launcher gave it an activation token. */
	bool unseen = toplevel->node != NULL &&
		      ((toplevel->flags & NODE_FLAG_HIDDEN) ||
		       shale_toplevel_covered_by(toplevel->server, toplevel) != NULL);
	if (allow_focus && !unseen &&
	    (owner == NULL || owner->monitor == NULL || shale_subspace_shown(owner)) &&
	    !shale_layer_defer_activation(toplevel)) {
		shale_focus_toplevel(toplevel, shale_toplevel_surface(toplevel));
	}
	if (toplevel->activation_pending || toplevel->activation_urgent) {
		enum shale_activation activation =
		    shale_toplevel_find_activation(toplevel, toplevel->activation_pending);
		if (unseen && activation == SHALE_ACTIVATION_FOCUS) {
			activation = SHALE_ACTIVATION_URGENT;
		}
		toplevel->activation_pending = toplevel->activation_urgent = false;
		shale_toplevel_apply_activation(toplevel, activation, "xdg-initial-activation");
	}
	shale_overview_request_rebuild(toplevel->server);
}

static void toplevel_reset_animation_state(struct shale_toplevel *toplevel) {
	shale_toplevel_cancel_close_timeout(toplevel);
	toplevel->close_pending = false;
	toplevel->close_snapshot_started = false;
	toplevel->anim.active = false;
	toplevel->anim.tracks = 0;
	toplevel->anim.on_complete = NULL;
}

void shale_toplevel_unmanage(struct shale_toplevel *toplevel) {
	shale_foreign_toplevel_destroy(toplevel);
	toplevel_reset_animation_state(toplevel);
	if (toplevel == toplevel->server->grabbed_toplevel) {
		shale_reset_cursor_mode(toplevel->server);
	}
	shale_layer_forget_toplevel(toplevel->server, toplevel);
	/* A new window can get this address, and must still count as a focus change. */
	if (toplevel->server->pointer_follow_toplevel == toplevel) {
		toplevel->server->pointer_follow_toplevel = NULL;
	}
	if (toplevel->node != NULL && toplevel->server->move_chord.node_id == toplevel->node->id) {
		shale_move_chord_cancel(toplevel->server);
	}
	/* Tiled removal refocuses through the tree; floating, fullscreen and
	 * scratchpad windows have no sibling to inherit focus. */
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
	shale_pointer_rebase(toplevel->server);
}

void shale_toplevel_scene_destroy(struct shale_toplevel *toplevel) {
	if (toplevel->scene_tree == NULL) {
		return;
	}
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

void shale_toplevel_capture_destroy(struct shale_toplevel *toplevel) {
	if (toplevel->image_capture_scene == NULL) {
		return;
	}
	wlr_scene_node_destroy(&toplevel->image_capture_scene->tree.node);
	toplevel->image_capture_scene = NULL;
	toplevel->image_capture_tree = NULL;
	toplevel->image_capture_source = NULL;
}

void shale_toplevel_unmap(struct shale_toplevel *toplevel) {
	/* The picture needs the scene, the place and the layer that the window still has. */
	if (!toplevel->close_snapshot_started) {
		toplevel->close_snapshot_started = shale_toplevel_start_close_snapshot(toplevel);
	}
	shale_toplevel_unmanage(toplevel);
}
