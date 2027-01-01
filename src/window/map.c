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

static struct wlr_box center_box_in_subspace(const struct shale_server *server, struct wlr_box box,
					     shale_id d) {
	box.width = positive_or_one(box.width);
	box.height = positive_or_one(box.height);
	return box_center_in(box, shale_subspace_layout_rect(server, d));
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

static struct wlr_box transient_floating_box(struct shale_toplevel *toplevel, shale_id d) {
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
		struct wlr_box bounds = shale_subspace_layout_rect(toplevel->server, d);
		box.width = bounds.width / 3;
		box.height = bounds.height / 3;
	}
	shale_xwayland_constrain_size(toplevel, &box);
	int bw = shale_subspace_border_width(toplevel->server, d);
	if (shale_toplevel_server_decorations(toplevel)) {
		box.width += bw * 2;
		box.height += bw * 2;
	}
	return shale_rule_place(toplevel, center_box_in_subspace(toplevel->server, box, d),
				shale_subspace_layout_rect(toplevel->server, d));
}

void shale_toplevel_apply_requested_fullscreen(struct shale_toplevel *toplevel) {
	struct wlr_xdg_toplevel *xdg = toplevel->xdg_toplevel;
	if (xdg == NULL || shale_toplevel_subspace(toplevel) == 0) {
		return;
	}
	shale_toplevel_request_fullscreen(toplevel, xdg->requested.fullscreen,
					  xdg->requested.fullscreen_output);
}

void shale_toplevel_request_attention(struct shale_toplevel *top, const char *reason) {
	if (!top || !shale_toplevel_subspace(top)) {
		return;
	}
	struct wlr_surface *focused =
	    top->server->seat ? top->server->seat->keyboard_state.focused_surface : NULL;
	bool visible = shale_toplevel_workspace_shown(top);
	bool acknowledged = visible && focused &&
			    wlr_surface_get_root_surface(focused) == shale_toplevel_surface(top) &&
			    top->scene_tree && top->scene_tree->node.enabled &&
			    !top->server->session_locked;
	shale_log_debug("attention: window=0x%x app=%s reason=%s urgent=%s", top->id,
			shale_toplevel_app_id(top) ? shale_toplevel_app_id(top) : "", reason,
			acknowledged ? "false" : "true");
	if (!acknowledged) {
		shale_tree_set_flag(top, SHALE_WINDOW_FLAG_URGENT, true);
	}
}

bool shale_toplevel_activate_visible(struct shale_toplevel *top) {
	struct shale_server *s = top->server;
	bool shown_scratch = shale_placement_is_scratchpad(top) && top->scene_tree->node.enabled &&
			     !shale_toplevel_hiding(top);
	if (s->session_locked || (shale_toplevel_subspace(top) == 0 && !shown_scratch) ||
	    !shale_toplevel_surface(top)->mapped || !shale_toplevel_has_monitor(top)) {
		return false;
	}
	if (!shale_toplevel_show_for_focus(top)) {
		return true;
	}
	shale_id d = shale_toplevel_subspace(top);
	/* Re-activating the window that already holds keyboard focus is a
	 * no-op. Qt's X11 modal dialogs re-send _NET_ACTIVE_WINDOW whenever
	 * focus events arrive; acting on each repeat livelocks the compositor.
	 */
	struct wlr_surface *kb = s->seat->keyboard_state.focused_surface;
	if (s->focused_toplevel == top && kb &&
	    wlr_surface_get_root_surface(kb) == shale_toplevel_surface(top) && top->scene_tree &&
	    top->scene_tree->node.enabled && (!d || shale_toplevel_workspace_shown(top))) {
		return true;
	}
	if (!shale_focus_toplevel(top, shale_toplevel_surface(top))) {
		shale_subspace_show(s, d); /* X11 windows can want no keyboard */
	}
	if (top->scene_tree) {
		shale_toplevel_set_enabled(top, true);
	}
	shale_tree_set_flag(top, SHALE_WINDOW_FLAG_URGENT, false);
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
	if (shale_rule_match_option(toplevel->server, toplevel, "level", layer, sizeof(layer))) {
		if (strcmp(layer, "below") == 0) {
			shale_tree_set_level(toplevel, SHALE_LEVEL_BELOW);
		} else if (strcmp(layer, "above") == 0) {
			shale_tree_set_level(toplevel, SHALE_LEVEL_ABOVE);
		} else if (strcmp(layer, "normal") == 0) {
			shale_tree_set_level(toplevel, SHALE_LEVEL_NORMAL);
		}
	}
	apply_rule_flag(toplevel, "sticky", SHALE_WINDOW_FLAG_STICKY);
	apply_rule_flag(toplevel, "protected", SHALE_WINDOW_FLAG_PROTECTED);
	apply_rule_flag(toplevel, "marked", SHALE_WINDOW_FLAG_MARKED);
	apply_rule_flag(toplevel, "urgent", SHALE_WINDOW_FLAG_URGENT);
	apply_rule_flag(toplevel, "minimized", SHALE_WINDOW_FLAG_MINIMIZED);
}

static shale_id map_monitor(struct shale_toplevel *toplevel, bool *by_rule) {
	char monitor[128];
	*by_rule = false;
	if (shale_rule_match_option(toplevel->server, toplevel, "monitor", monitor,
				    sizeof(monitor))) {
		shale_id m = shale_ipc_find_monitor(toplevel->server, monitor);
		if (m != 0) {
			*by_rule = true;
			return m;
		}
	}
	return shale_focused_monitor(toplevel->server);
}

/* Not while the session is locked, and not on a monitor that sleeps or falls asleep. */
static bool shows_windows(const void *data, shale_id m) {
	const struct shale_server *server = data;
	const struct shale_output *output = shale_monitor_output(server, m);
	return !server->session_locked && output != NULL && output->wlr_output->enabled &&
	       !output->power_off_pending;
}

/* The subspace where the window opens. 0 on a blank monitor. */
static shale_id map_subspace(struct shale_toplevel *toplevel, bool *by_rule) {
	shale_id m = map_monitor(toplevel, by_rule);
	shale_id dest = shale_monitor_subspace(toplevel->server, m);
	char subspace[128];
	if (shale_rule_match_option(toplevel->server, toplevel, "workspace", subspace,
				    sizeof(subspace))) {
		shale_id rule_dest = shale_ipc_find_subspace(toplevel->server, subspace);
		if (rule_dest != 0) {
			dest = rule_dest;
			*by_rule = true;
		}
	}
	if (!*by_rule && !toplevel_is_transient(toplevel) &&
	    !shale_toplevel_has_fixed_size(toplevel) &&
	    !shale_rule_match_state(toplevel->server, toplevel, "floating")) {
		dest = shale_subspace_find_for_tile(&toplevel->server->model, dest, shows_windows,
						    toplevel->server);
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
	toplevel->level = SHALE_LEVEL_NORMAL;
	toplevel->flags = 0;
	toplevel->hidden_with = 0;
	if (toplevel->minimized && toplevel->xwayland_surface != NULL) {
		wlr_xwayland_surface_set_minimized(toplevel->xwayland_surface, false);
	}
	toplevel->minimized = false;
	toplevel->has_outer_box = false;
	toplevel->scrolled_out = toplevel->in_row = toplevel->leaves_row = toplevel->behind = false;
	toplevel->rule_effects = (struct shale_rule_effects){0};
	toplevel->animation_profile_override[0] = '\0';
	if (toplevel->last_suspended) { /* else its client waits, and never draws */
		toplevel->last_suspended = false;
		wlr_xdg_toplevel_set_suspended(toplevel->xdg_toplevel, false);
	}
}

/* What shale_toplevel_map will decide, as far as it is known. A window that a rule follows to its
 * workspace learns it after its map. */
static bool will_get_focus(struct shale_toplevel *toplevel, shale_id d, bool by_rule) {
	struct shale_server *server = toplevel->server;
	const struct shale_toplevel *parent = shale_toplevel_parent(toplevel);
	return d != 0 && shale_subspace_shown(server, d) &&
	       (!by_rule || d == shale_focused_subspace(server)) && !server->session_locked &&
	       !shale_layer_focus_exclusive(server) &&
	       (parent == NULL || !shale_placement_is_scratchpad(parent) ||
		shale_placement_is_visible(parent)) &&
	       shale_toplevel_covered_by(toplevel, d) == NULL;
}

/* A rule about its state decides, else whether a toggle started it. */
static bool opens_as_scratchpad(struct shale_toplevel *toplevel) {
	char state[16];
	if (shale_rule_match_option(toplevel->server, toplevel, "state", state, sizeof(state))) {
		return shale_rule_match_state(toplevel->server, toplevel, "scratchpad");
	}
	return !toplevel_is_transient(toplevel) && shale_scratchpad_started(toplevel);
}

/* The first configure has the size of the place that the window will get, its bounds and its focus,
 * so its first frame fits, and the client draws once. A dialog, and a window that shale places by
 * its own size, chooses. */
void shale_toplevel_configure_first(struct shale_toplevel *toplevel) {
	struct shale_server *server = toplevel->server;
	struct wlr_xdg_toplevel *xdg = toplevel->xdg_toplevel;
	bool by_rule;
	shale_id d = map_subspace(toplevel, &by_rule);
	struct wlr_box box = {0};
	bool border = true;
	shale_toplevel_rule_bool(server, toplevel, "border", &border);
	toplevel_reset_state(toplevel);
	toplevel->told_maximized = false;
	bool scratch = opens_as_scratchpad(toplevel);
	shale_toplevel_set_activated(toplevel, !scratch && will_get_focus(toplevel, d, by_rule));
	if (d != 0) {
		shale_toplevel_update_bounds(toplevel, d);
	}
	if (d != 0 && scratch) {
		box = box_inset(shale_scratchpad_box(toplevel),
				shale_toplevel_border_width(toplevel));
	} else if (d == 0 || toplevel_is_transient(toplevel) ||
		   shale_toplevel_has_fixed_size(toplevel)) {
		/* box stays empty */
	} else if (xdg->requested.fullscreen ||
		   shale_rule_match_state(server, toplevel, "fullscreen")) {
		box = shale_subspace_full_rect(server, d);
		wlr_xdg_toplevel_set_fullscreen(xdg, true);
	} else if (!shale_rule_match_state(server, toplevel, "floating")) {
		if (!border) {
			toplevel->flags = SHALE_WINDOW_FLAG_BORDERLESS;
		}
		toplevel->told_maximized = shale_rule_match_state(server, toplevel, "maximized");
		box = toplevel->told_maximized
			  ? box_inset(shale_maximized_rect(server, d),
				      shale_toplevel_border_width_on(toplevel, d))
			  : shale_tree_next_box(server, toplevel, d);
		toplevel->last_tiled_edges_sent =
		    WLR_EDGE_TOP | WLR_EDGE_BOTTOM | WLR_EDGE_LEFT | WLR_EDGE_RIGHT;
		wlr_xdg_toplevel_set_tiled(xdg, (uint32_t)toplevel->last_tiled_edges_sent);
	} else if (!xdg->requested.maximized) {
		box = default_floating_box(server, toplevel, d);
		if (border) {
			box = box_inset(box, shale_subspace_border_width(server, d));
		}
	}
	wlr_xdg_toplevel_set_maximized(xdg, toplevel->told_maximized);
	wlr_xdg_toplevel_set_size(xdg, box.width, box.height);
}

/* follow: the user goes to the window where it would not get the focus by itself. */
static void focus_new_window(struct shale_toplevel *toplevel, bool allow_focus, bool follow) {
	shale_id owner = shale_toplevel_subspace(toplevel);
	if (!allow_focus && follow && owner != 0) {
		shale_subspace_show(toplevel->server, owner);
		allow_focus = true;
	}
	/* Under a fullscreen window, or hidden, nobody sees it: it waits there, also
	 * when a launcher gave it an activation token. */
	bool unseen = shale_toplevel_subspace(toplevel) != 0 &&
		      (shale_toplevel_is_minimized(toplevel) ||
		       shale_toplevel_covered_by(toplevel, owner) != NULL);
	if (allow_focus && !unseen && (owner == 0 || shale_toplevel_workspace_shown(toplevel)) &&
	    !shale_layer_defer_activation(toplevel)) {
		if (toplevel->server->session_locked) {
			shale_placement_focus_window(toplevel, false);
		}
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
}

void shale_toplevel_map(struct shale_toplevel *toplevel) {
	toplevel_reset_state(toplevel);
	shale_toplevel_raise(toplevel);
	shale_private_update(toplevel->server);
	if (opens_as_scratchpad(toplevel)) {
		shale_scratchpad_add(toplevel->server, toplevel);
		apply_rule_layer_and_flags(toplevel);
		return;
	}

	shale_id mapped_from = shale_focused_subspace(toplevel->server);
	bool by_rule;
	shale_id dest = map_subspace(toplevel, &by_rule);
	if (dest == 0) {
		shale_id blank = map_monitor(toplevel, &by_rule);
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
	shale_toplevel_rule_bool(toplevel->server, toplevel, "go_to_window", &follow);
	if (by_rule && dest != mapped_from) {
		allow_focus = false;
	}
	/* A box on a hidden subspace would put a drawn surface on an output. */
	wlr_scene_node_set_enabled(&toplevel->scene_tree->node, false);
	if (transient) {
		bool had_tile = toplevel->last_tiled_edges_sent != WLR_EDGE_NONE;
		struct wlr_box box = transient_floating_box(toplevel, dest);
		shale_tree_add_floating_toplevel_on_subspace(toplevel->server, toplevel, dest, box,
							     false);
		animate = false;
		if (had_tile && toplevel->xdg_toplevel != NULL) {
			shale_toplevel_ask_dialog_size(toplevel);
		}
	} else if (floating) { /* never in the tree: there it would move the others for a moment */
		shale_tree_add_floating_toplevel_on_subspace(
		    toplevel->server, toplevel, dest,
		    default_floating_box(toplevel->server, toplevel, dest), false);
	} else {
		toplevel->opened.box = transient_floating_box(toplevel, dest);
		shale_tree_insert_toplevel_on_subspace(toplevel->server, toplevel, dest);
		toplevel->opened.tile = toplevel->box;
	}
	toplevel->opened.actions = toplevel->server->user_actions;
	if ((transient || !floating) &&
	    shale_rule_match_state(toplevel->server, toplevel, "maximized")) {
		toplevel->has_outer_box = false; /* it opens so, and does not grow */
		shale_toplevel_set_maximized(toplevel, true);
	}
	toplevel->server->resizes.opens = true;
	shale_toplevel_set_enabled(toplevel, shale_toplevel_drawn(toplevel));
	if ((transient || !floating) &&
	    shale_rule_match_state(toplevel->server, toplevel, "fullscreen")) {
		shale_tree_set_fullscreen(toplevel->server, toplevel, true);
	}
	struct wlr_xwayland_surface *x = toplevel->xwayland_surface;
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
	focus_new_window(toplevel, allow_focus, follow);
	shale_overview_request_rebuild(toplevel->server);
}

static void toplevel_reset_animation_state(struct shale_toplevel *toplevel) {
	toplevel->changes_role = false;
	toplevel->anim.on_complete = NULL;
	shale_toplevel_finish_animation(toplevel);
	shale_toplevel_drop_picture(toplevel);
}

void shale_toplevel_unmanage(struct shale_toplevel *toplevel) {
	shale_foreign_toplevel_destroy(toplevel);
	shale_resize_forget(toplevel);
	toplevel_reset_animation_state(toplevel);
	if (toplevel == toplevel->server->grabbed_toplevel) {
		shale_reset_cursor_mode(toplevel->server);
	}
	shale_layer_forget_toplevel(toplevel->server, toplevel);
	/* A new window can get this address, and must still count as a focus change. */
	if (toplevel->server->pointer_follow_toplevel == toplevel) {
		toplevel->server->pointer_follow_toplevel = NULL;
	}
	shale_overview_forget_window(toplevel);
	shale_placement_tell_parent(toplevel);
	if (toplevel == toplevel->server->focused_toplevel) {
		toplevel->server->focused_toplevel = NULL;
	}

	if (shale_placement_is_scratchpad(toplevel)) {
		shale_scratchpad_remove(toplevel);
		shale_placement_close_window(toplevel);
	} else {
		shale_tree_remove_toplevel(toplevel->server, toplevel, false);
	}
	shale_refocus(toplevel->server);
	shale_overview_request_rebuild(toplevel->server);
	shale_pointer_schedule_lookup(toplevel->server);
}

void shale_toplevel_scene_destroy(struct shale_toplevel *toplevel) {
	if (toplevel->scene_tree == NULL) {
		return;
	}
	shale_toplevel_drop_picture(toplevel);
	shale_tab_row_destroy(toplevel);
	wlr_scene_node_destroy(&toplevel->scene_tree->node);
	toplevel->scene_tree = NULL;
	toplevel->content_tree = NULL;
	/* An X11 window outlives its scene, and a slide of its workspace goes on without it. */
	memset(&toplevel->slide, 0, sizeof(toplevel->slide));
	toplevel->blur = NULL;
	for (int i = 0; i < 4; i++) {
		toplevel->border[i] = NULL;
		toplevel->border_corner[i] = NULL;
	}
	toplevel->border_paint = toplevel->dim_paint = (struct shale_border_paint){0};
	toplevel->dim_overlay = NULL;
	toplevel->shadow = NULL;
	toplevel->backdrop = NULL;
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
	if (!toplevel->changes_role) {
		shale_toplevel_start_close_snapshot(toplevel);
	}
	shale_toplevel_unmanage(toplevel);
}
