// SPDX-License-Identifier: BSD-2-Clause
/* The actions of shalec node, one function each. The order of the checks in one decides which error
 * a user sees. */
#include <stdio.h>
#include <string.h>

#include "base/geometry.h"
#include "ipc.h"

/* One command, action after action. */
struct node_run {
	struct shale_server *server;
	const struct ipc_action *act;
	struct shale_node_ref target;
	struct shale_toplevel *window; /* of the target, or NULL */
	bool plain; /* the target is the focused node, and not one that the command names */
	bool moved_any;
	char error[256]; /* for a refusal that is no constant */
};

/* The window stays on its subspace, also on a hidden one, until its center is on another monitor.
 */
static void place_floating(struct shale_toplevel *window, struct wlr_box box) {
	shale_floating_set_box(window, shale_floating_keep_reachable(window, box));
	box = window->box;
	if (shale_toplevel_monitor(window->server, window) !=
	    shale_monitor_at(window->server, box.x + box.width / 2.0, box.y + box.height / 2.0)) {
		shale_floating_update_subspace(window);
	}
	shale_border_update(window, shale_toplevel_is_focused(window->server, window));
}

static void nudge_floating(struct shale_toplevel *window, int dx, int dy) {
	struct wlr_box box = window->given;
	box.x += dx;
	box.y += dy;
	place_floating(window, box);
}

/* Why it takes no preselection, or NULL when it does. */
static const char *presel_refusal(struct shale_node_ref part) {
	if (part.id == 0) {
		return "no matching node";
	}
	if (part.node == 0) {
		return "the node is not tiled";
	}
	if (part.kind == SHALE_NODE_REF_PRESELECTION) {
		return "node is the space of a preselection";
	}
	return NULL;
}

static bool acts_on_split(int kind) {
	return kind == NACT_RATIO || kind == NACT_FLIP || kind == NACT_EQUALIZE ||
	       kind == NACT_BALANCE;
}

static bool is_plain_focus(const struct ipc_selector *sel) {
	return sel->ref == SEL_FOCUSED && sel->filter_count == 0 && sel->parents == 0;
}

/* A scratchpad window is in no tree, so a selector finds it only by its id. NULL: another one. */
static struct shale_toplevel *named_scratchpad(struct shale_server *server,
					       const struct ipc_selector *sel) {
	uint32_t id;
	if (sel->ref != SEL_NAME || sel->filter_count != 0 || sel->parents != 0 ||
	    !ipc_parse_id(sel->name, 0, &id)) {
		return NULL;
	}
	struct shale_toplevel *window = shale_placement_window(server, id);
	return window != NULL && shale_placement_is_scratchpad(window) ? window : NULL;
}

/* These are for the tiles, also behind a scratchpad window that has the focus. */
static bool is_for_tiles(int kind) {
	return kind == NACT_FOCUS || kind == NACT_PRESEL_DIR || kind == NACT_PRESEL_RATIO ||
	       kind == NACT_RATIO || kind == NACT_WIDTH || kind == NACT_FLIP ||
	       kind == NACT_EQUALIZE || kind == NACT_BALANCE || kind == NACT_CIRCULATE ||
	       kind == NACT_INSERT_SLOT || kind == NACT_SPLIT;
}

/* A key for the focused window means the one in front, and not the tile behind it. */
static struct shale_toplevel *scratchpad_target(struct shale_server *server,
						const struct ipc_selector *sel, int kind) {
	struct shale_toplevel *front = server->focused_toplevel;
	if (is_plain_focus(sel) && !is_for_tiles(kind) && front != NULL &&
	    shale_placement_is_scratchpad(front)) {
		return front;
	}
	return named_scratchpad(server, sel);
}

/* The split of the node, or each part of a workspace that spans its monitors. */
static bool balance_node(struct shale_server *server, struct shale_node_ref target) {
	struct shale_model *model = &server->model;
	shale_id d = shale_node_ref_subspace(server, target);
	if (d == 0 || !shale_subspace_find(model, d)->settings.spans) {
		return shale_node_balance(model, target.id);
	}
	bool in_split = false;
	shale_for_each(struct shale_subspace, part, &model->subspaces) {
		in_split |= shale_subspace_spans_to(model, d, part->id) &&
			    shale_node_balance(model, part->root);
	}
	return in_split;
}

/* Each action returns why it is refused, or NULL. */
static const char no_node[] = "no matching node", no_monitor[] = "the monitor is not in use",
		  no_window[] = "the node is a cell without a window";

static const char *focus_node(struct node_run *run) {
	struct shale_server *server = run->server;
	shale_workspace_change_finish(server); /* its end would undo this */
	struct shale_toplevel *scratchpad = named_scratchpad(server, &run->act->sel);
	if (scratchpad != NULL) {
		return shale_scratchpad_show(scratchpad) ? NULL : "the session is locked";
	}
	struct shale_node_ref part = ipc_selector_resolve_node(server, &run->act->sel);
	if (part.id == 0) {
		return "no matching node to focus";
	}
	struct shale_toplevel *other = shale_placement_window(server, part.window);
	if (other != NULL) {
		if (!shale_toplevel_has_monitor(other)) {
			return no_monitor;
		}
		shale_toplevel_show_for_focus(other);
		shale_focus_toplevel(other, shale_toplevel_surface(other));
		return NULL;
	}
	if (!shale_focus_subspace(server, shale_node_ref_subspace(server, part))) {
		return no_monitor;
	}
	shale_node_choose(&server->model, part.id);
	if (part.kind == SHALE_NODE_REF_EMPTY) {
		shale_node_set_waiting(&server->model, part.node, true);
	}
	shale_tree_relayout_part(server, part);
	return NULL;
}

static const char *move_to_subspace(struct node_run *run, shale_id dest) {
	if (!shale_tree_move_toplevel_to_subspace(run->server, run->window, dest)) {
		return "node has no subspace to transfer from";
	}
	run->moved_any = true;
	return NULL;
}

static const char *send_to_workspace(struct node_run *run) {
	shale_id dest = ipc_selector_resolve_subspace(run->server, &run->act->sel);
	if (dest == 0) {
		return "no such workspace";
	}
	if (run->target.id == 0) {
		return no_node;
	}
	return run->window != NULL ? move_to_subspace(run, dest) : no_window;
}

static const char *send_to_monitor(struct node_run *run) {
	shale_id monitor = ipc_selector_resolve_monitor(run->server, &run->act->sel);
	if (monitor == 0) {
		return "no such monitor";
	}
	if (run->target.id == 0) {
		return no_node;
	}
	if (run->window == NULL) {
		return no_window;
	}
	shale_id dest = shale_placement_open_blank(run->server, monitor);
	return dest != 0 ? move_to_subspace(run, dest) : "the monitor has no subspace";
}

static const char *send_to_node(struct node_run *run) {
	struct shale_node_ref target = run->target;
	if (target.id == 0) {
		return no_node;
	}
	struct shale_node_ref other = ipc_selector_resolve_node(run->server, &run->act->sel);
	bool same = other.id == target.id ||
		    (other.kind == SHALE_NODE_REF_PRESELECTION && other.node == target.node);
	if (other.id == 0 || same) {
		return "no matching node to go beside";
	}
	if (run->window == NULL) {
		return no_window;
	}
	if (target.node == 0 || other.node == 0) {
		return "-n needs two tiled windows";
	}
	if (!shale_tree_move_toplevel_next_to(run->server, run->window, other)) {
		return "no room for two windows there";
	}
	run->moved_any = true;
	return NULL;
}

static const char no_tab[] = "the window is not in a tab row";

static const char *join_tabs(struct node_run *run) {
	struct shale_server *server = run->server;
	if (run->target.id == 0) {
		return no_node;
	}
	struct shale_node_ref other = ipc_selector_resolve_node(server, &run->act->sel);
	if (other.id == 0 || other.id == run->target.id) {
		return "no matching node to join";
	}
	if (run->window == NULL) {
		return no_window;
	}
	if (run->target.node == 0 || other.node == 0 || other.window == 0) {
		return "--tab needs two tiled windows";
	}
	if (!shale_subspace_has_tabs(server, shale_node_ref_subspace(server, other))) {
		return "tabs.enabled is false for this workspace";
	}
	/* False: it is there already. */
	run->moved_any = shale_tree_move_toplevel_to_tabs(server, run->window, other.window, -1);
	return NULL;
}

static const char *show_tab(struct node_run *run) {
	shale_id tab = shale_toplevel_next_tab(run->window, run->act->ivalue != 0);
	if (tab == 0) {
		return no_tab;
	}
	struct shale_toplevel *window = shale_placement_window(run->server, tab);
	if (!shale_toplevel_has_monitor(window)) {
		return no_monitor;
	}
	shale_workspace_change_finish(run->server); /* as focus_node */
	shale_toplevel_show_for_focus(window);
	shale_focus_toplevel(window, shale_toplevel_surface(window));
	return NULL;
}

static const char *order_tab(struct node_run *run) {
	const int step = (int)run->act->d1, order = shale_toplevel_tab_order(run->window);
	if (order < 0) {
		return no_tab;
	}
	const int place = step != 0 ? order + step : run->act->ivalue;
	bool moved = place >= 0 && shale_tree_move_toplevel_to_tabs(run->server, run->window,
								    run->window->id, place);
	return moved || step == 0 ? NULL : "the tab is at that end of its row";
}

static const char *leave_tabs(struct node_run *run) {
	if (shale_toplevel_tab_order(run->window) < 0) {
		return no_tab;
	}
	if (shale_toplevel_is_fullscreen(run->window)) {
		return "a fullscreen window stays in its row";
	}
	if (!shale_tree_move_toplevel_next_to(run->server, run->window, run->target)) {
		return "no room for two windows there";
	}
	run->moved_any = true;
	return NULL;
}

static const char *swap_nodes(struct node_run *run) {
	struct shale_node_ref target = run->target;
	if (target.id == 0) {
		return no_node;
	}
	struct shale_node_ref other = ipc_selector_resolve_node(run->server, &run->act->sel);
	if (other.id == 0 || other.id == target.id) {
		return "no matching node to swap with";
	}
	if (target.node == 0 || other.node == 0) {
		return "-s needs two tiled windows";
	}
	/* A window takes a preselected space, also when the space is the target. */
	struct shale_toplevel *moved = target.kind == SHALE_NODE_REF_PRESELECTION
					   ? shale_placement_window(run->server, other.window)
					   : run->window;
	shale_tree_swap(run->server, target, other);
	if (moved != NULL) {
		run->target = shale_toplevel_part(moved);
		shale_focus_toplevel(moved, shale_toplevel_surface(moved));
		run->moved_any = true;
	}
	return NULL;
}

static const char *set_flag(struct node_run *run) {
	if (run->target.id == 0) {
		return no_node;
	}
	if (run->window == NULL) {
		return no_window;
	}
	int flag = 0;
	ipc_value_of(ipc_node_flags, run->act->str, &flag);
	unsigned int bit = (unsigned int)flag;
	bool on = run->act->ivalue == 1;
	if (run->act->ivalue == 2) {
		on = !(shale_toplevel_flags(run->window) & bit);
	}
	shale_tree_set_flag(run->window, bit, on);
	return NULL;
}

static const char *set_level(struct node_run *run) {
	if (run->target.id == 0) {
		return no_node;
	}
	if (run->window == NULL) {
		return no_window;
	}
	shale_tree_set_level(run->window, (enum shale_level)run->act->ivalue);
	return NULL;
}

static const char *set_state(struct node_run *run) {
	struct shale_toplevel *window = run->window;
	int state = run->act->ivalue;
	if (run->target.id == 0) {
		return no_node;
	}
	if (window == NULL) {
		return no_window;
	}
	if (state == IPC_MAXIMIZED) {
		shale_toplevel_set_maximized(window, !shale_toplevel_is_maximized(window));
		return NULL;
	}
	if (state != IPC_FULLSCREEN && shale_toplevel_is_maximized(window)) {
		shale_toplevel_set_maximized(window, false);
	}
	if (state == SHALE_WINDOW_FLOATING) {
		shale_floating_end_snap(window);
	}
	bool fullscreen = shale_toplevel_is_fullscreen(window);
	if (fullscreen || state == IPC_FULLSCREEN) {
		shale_tree_set_fullscreen(run->server, window, !fullscreen);
	}
	if (state != IPC_FULLSCREEN && (int)shale_toplevel_window(window)->state != state) {
		if (state == SHALE_WINDOW_FLOATING) {
			shale_tree_float_toplevel(run->server, window);
		} else {
			shale_tree_tile_toplevel(run->server, window,
						 (enum shale_window_state)state);
		}
	}
	shale_effects_apply_toplevel(window);
	return NULL;
}

static const char *preselect_dir(struct node_run *run) {
	const char *refusal = presel_refusal(run->target);
	if (refusal != NULL) {
		return refusal;
	}
	if (run->act->ivalue == 1) {
		shale_node_cancel_preselect(&run->server->model, run->target.node);
		shale_tree_relayout_part(run->server, run->target);
	} else {
		enum shale_direction dir = (enum shale_direction)(int)run->act->d1;
		shale_tree_preselect(run->server, run->target, &dir, NULL);
	}
	return NULL;
}

static const char *preselect_ratio(struct node_run *run) {
	const char *refusal = presel_refusal(run->target);
	if (refusal == NULL) {
		shale_tree_preselect(run->server, run->target, NULL, &run->act->d1);
	}
	return refusal;
}

static const char *set_ratio(struct node_run *run) {
	if (run->target.id == 0) {
		return no_node;
	}
	if (!shale_node_set_ratio(&run->server->model, run->target.id, run->act->d1)) {
		return "the node is not in a split";
	}
	shale_tree_relayout_part(run->server, run->target);
	return NULL;
}

static const char *step_width(struct node_run *run) {
	if (run->target.id == 0) {
		return no_node;
	}
	return shale_tree_step_width(run->server, run->target, run->act->ivalue != 0)
		   ? NULL
		   : "-r next|prev steps the width of a column: the node is in no subspace "
		     "with the layout columns";
}

static const char *moved_on_canvas(struct node_run *run, enum shale_put put) {
	if (put != SHALE_PUT_MOVED) {
		return put == SHALE_PUT_TOO_FAR ? "that is too far away on the canvas"
						: "the window is already at the nearest free place";
	}
	shale_focus_moved_toplevel(run->server, run->window);
	run->moved_any = true;
	return NULL;
}

static const char is_fullscreen[] = "the window is fullscreen: node -t fullscreen ends it";

static const char *nudge_node(struct node_run *run) {
	if (run->target.id == 0) {
		return no_node;
	}
	if (run->window != NULL && shale_toplevel_is_placed_freely(run->window)) {
		const struct shale_ipoint by = {(int)run->act->d1, (int)run->act->d2};
		return moved_on_canvas(run,
				       shale_tree_shift_on_canvas(run->server, run->window, by));
	}
	if (run->window != NULL && shale_toplevel_is_fullscreen(run->window)) {
		return is_fullscreen;
	}
	if (run->window == NULL || !shale_toplevel_is_floating(run->window)) {
		return "-v DX DY is for floating windows, and with canvas.free_placement for those "
		       "of a canvas; use -v west|east|north|south for tiled";
	}
	nudge_floating(run->window, (int)run->act->d1, (int)run->act->d2);
	run->moved_any = true;
	return NULL;
}

static const char *place_node(struct node_run *run) {
	struct shale_length place[4];
	if (run->target.id == 0) {
		return no_node;
	}
	if (run->window != NULL && shale_toplevel_is_fullscreen(run->window)) {
		return is_fullscreen;
	}
	const bool on_canvas = run->window != NULL && shale_toplevel_is_placed_freely(run->window);
	if (!on_canvas && (run->window == NULL || !shale_toplevel_is_floating(run->window))) {
		return "--place is for floating windows, and with canvas.free_placement for those "
		       "of a canvas";
	}
	(void)shale_place_parse(run->act->str, place); /* parse.c did it before */
	const struct wlr_box room =
	    shale_subspace_layout_rect(run->server, shale_toplevel_subspace(run->window));
	if (on_canvas) {
		const struct wlr_box box = shale_floating_resolve_place(run->window, place, room);
		return moved_on_canvas(run,
				       shale_tree_place_on_canvas(run->server, run->window, box));
	}
	place_floating(run->window, shale_floating_resolve_place(run->window, place, room));
	run->moved_any = true;
	return NULL;
}

static const char *move_node_dir(struct node_run *run) {
	struct shale_toplevel *window = run->window;
	if (window == NULL) {
		return no_node;
	}
	enum shale_direction dir = (enum shale_direction)run->act->ivalue;
	if (shale_toplevel_is_floating(window)) {
		int step = shale_config_get_int_for_subspace(
		    run->server, shale_toplevel_subspace(window), "move_step", 20);
		int dx = step * ((dir == SHALE_EAST) - (dir == SHALE_WEST));
		int dy = step * ((dir == SHALE_SOUTH) - (dir == SHALE_NORTH));
		nudge_floating(window, dx, dy);
		run->moved_any = true;
		return NULL;
	}
	if (!shale_tree_move_toplevel_dir(run->server, window, dir)) {
		return "nothing to move toward in that direction";
	}
	shale_focus_moved_toplevel(run->server, window);
	return NULL;
}

static const char *begin_pick_place(struct node_run *run) {
	if (run->target.id == 0) {
		return no_node;
	}
	return shale_pick_place_begin(run->server, run->window, run->act->ivalue, run->error,
				      sizeof(run->error))
		   ? NULL
		   : run->error;
}

static const char *drop_node(struct node_run *run) {
	struct shale_toplevel *window = run->window;
	if (window == NULL) {
		return no_node;
	}
	struct shale_node_ref other = ipc_selector_resolve_node(run->server, &run->act->sel);
	if (other.id == 0 || other.id == run->target.id) {
		return "no matching node to drop on";
	}
	if (!shale_toplevel_is_tiled(window)) {
		return "-D/--drop moves tiled nodes";
	}
	struct shale_toplevel *beside = shale_placement_window(run->server, other.window);
	if (!shale_tree_drop_toplevel(run->server, window, beside,
				      (enum shale_tiled_drop_zone)run->act->ivalue)) {
		return "cannot drop there: target is not tiled, the order already holds, or no "
		       "room";
	}
	shale_focus_moved_toplevel(run->server, window);
	return NULL;
}

/* The sides of -z. */
static const struct ipc_name edges[] = {{WLR_EDGE_LEFT, "left"},
					{WLR_EDGE_RIGHT, "right"},
					{WLR_EDGE_TOP, "top"},
					{WLR_EDGE_BOTTOM, "bottom"},
					{0, NULL}};

static const char *resize_tile(struct node_run *run, int edge) {
	static const enum shale_direction dirs[] = {[WLR_EDGE_LEFT] = SHALE_WEST,
						    [WLR_EDGE_RIGHT] = SHALE_EAST,
						    [WLR_EDGE_TOP] = SHALE_NORTH,
						    [WLR_EDGE_BOTTOM] = SHALE_SOUTH};
	bool sideways = edge == WLR_EDGE_LEFT || edge == WLR_EDGE_RIGHT;
	int delta = (int)(sideways ? run->act->d1 : run->act->d2);
	if (shale_subspace_is_monocle(run->server,
				      shale_node_ref_subspace(run->server, run->target))) {
		return "monocle has no split to resize";
	}
	if (!shale_tree_resize_tiled(run->server, dirs[edge], run->target, delta)) {
		snprintf(run->error, sizeof(run->error), "no tiled split boundary on %s side",
			 run->act->str);
		return run->error;
	}
	return NULL;
}

static const char *resize_node(struct node_run *run) {
	int edge = WLR_EDGE_LEFT;
	ipc_value_of(edges, run->act->str, &edge);
	if (run->target.id == 0) {
		return no_node;
	}
	if (run->target.node != 0) {
		return resize_tile(run, edge);
	}
	if (!shale_toplevel_is_floating(run->window)) {
		return "-z resizes only tiled and floating windows";
	}
	struct wlr_box box = shale_placement_start_resize(run->window, (uint32_t)edge, false);
	int dx = (int)run->act->d1, dy = (int)run->act->d2;
	if (edge == WLR_EDGE_LEFT) {
		box.x += dx;
		box.width -= dx;
	} else if (edge == WLR_EDGE_RIGHT) {
		box.width += dx;
	} else if (edge == WLR_EDGE_TOP) {
		box.y += dy;
		box.height -= dy;
	} else {
		box.height += dy;
	}
	box.width = max_int(box.width, 1);
	box.height = max_int(box.height, 1);
	place_floating(run->window, box);
	run->moved_any = true;
	return NULL;
}

/* -F, -E and -B */
static const char *change_split(struct node_run *run) {
	struct shale_model *model = &run->server->model;
	shale_id id = run->target.id;
	if (id == 0) {
		return no_node;
	}
	bool in_split = run->act->kind == NACT_EQUALIZE ? shale_node_equalize(model, id)
			: run->act->kind == NACT_BALANCE
			    ? balance_node(run->server, run->target)
			    : shale_node_flip(model, id, (enum shale_axis)run->act->ivalue);
	if (!in_split) {
		return "the node is not in a split";
	}
	shale_tree_relayout(run->server);
	return NULL;
}

/* The focused subspace can be empty, and then it has no node. */
static shale_id subspace_of(const struct node_run *run) {
	return run->plain ? shale_focused_subspace(run->server)
			  : shale_node_ref_subspace(run->server, run->target);
}

static const char *circulate_nodes(struct node_run *run) {
	shale_id d = subspace_of(run);
	if (d == 0) {
		return run->plain ? NULL : no_node;
	}
	shale_subspace_rotate_windows(&run->server->model, d, run->act->ivalue != 0);
	shale_tree_relayout_subspace(run->server, d);
	return NULL;
}

static const char *close_node(struct node_run *run) {
	if (run->window == NULL) {
		return no_node;
	}
	if (shale_toplevel_close(run->window)) {
		return NULL;
	}
	return "the window is protected: node -g protected=off ends that, node -k kills it";
}

static const char *kill_node(struct node_run *run) {
	if (run->window == NULL) {
		return no_node;
	}
	return shale_toplevel_kill(run->window) ? NULL : "cannot signal the window's process";
}

static const char *insert_slot(struct node_run *run) {
	shale_id d = subspace_of(run);
	if (d == 0) {
		return run->plain ? "no such subspace" : no_node;
	}
	/* Beside the focused one is also the space that the user chose. */
	bool named = !run->plain && run->target.node != 0;
	return shale_tree_insert_slot(run->server, d, named ? run->target.id : 0)
		   ? NULL
		   : "no room for an empty cell there";
}

static const char *split_node(struct node_run *run) {
	if (run->target.id == 0) {
		return no_node;
	}
	return shale_tree_split_cell_even(run->server, (enum shale_direction)run->act->ivalue,
					  run->target, (int)run->act->d1)
		   ? NULL
		   : "cannot split node";
}

static const char *set_override(struct node_run *run) {
	if (run->window == NULL) {
		return run->target.id == 0 ? no_node : no_window;
	}
	if (run->act->kind == NACT_CLEAR_OVERRIDE) {
		const char *key = run->act->option;
		if (!shale_rule_clear_override(run->window, key[0] != '\0' ? key : NULL)) {
			snprintf(run->error, sizeof(run->error), "the window has no override%s%s",
				 key[0] != '\0' ? " of " : "", key);
			return run->error;
		}
	} else {
		char animation[64];
		if (shale_rule_option_value(run->act->option, animation, sizeof(animation),
					    "animation") &&
		    !ipc_has_animation(run->server, animation)) {
			snprintf(run->error, sizeof(run->error), "no animation '%s'%s", animation,
				 ipc_renamed("animation", animation));
			return run->error;
		}
		if (!shale_rule_set_override(run->window, run->act->option)) {
			return "the window has too many overrides: --clear-override takes them "
			       "back";
		}
	}
	shale_rule_effects_apply_all(run->server);
	return NULL;
}

static const char *(*const node_actions[])(struct node_run *run) = {
    [NACT_FOCUS] = focus_node,
    [NACT_TO_WORKSPACE] = send_to_workspace,
    [NACT_TO_MONITOR] = send_to_monitor,
    [NACT_TO_NODE] = send_to_node,
    [NACT_TAB] = join_tabs,
    [NACT_TAB_SHOW] = show_tab,
    [NACT_TAB_ORDER] = order_tab,
    [NACT_UNTAB] = leave_tabs,
    [NACT_SWAP] = swap_nodes,
    [NACT_FLAG] = set_flag,
    [NACT_LEVEL] = set_level,
    [NACT_STATE] = set_state,
    [NACT_PRESEL_DIR] = preselect_dir,
    [NACT_PRESEL_RATIO] = preselect_ratio,
    [NACT_RATIO] = set_ratio,
    [NACT_WIDTH] = step_width,
    [NACT_MOVE] = nudge_node,
    [NACT_MOVE_DIR] = move_node_dir,
    [NACT_PLACE] = place_node,
    [NACT_DROP] = drop_node,
    [NACT_PICK_PLACE] = begin_pick_place,
    [NACT_RESIZE] = resize_node,
    [NACT_FLIP] = change_split,
    [NACT_EQUALIZE] = change_split,
    [NACT_BALANCE] = change_split,
    [NACT_CIRCULATE] = circulate_nodes,
    [NACT_CLOSE] = close_node,
    [NACT_KILL] = kill_node,
    [NACT_INSERT_SLOT] = insert_slot,
    [NACT_SPLIT] = split_node,
    [NACT_OVERRIDE] = set_override,
    [NACT_CLEAR_OVERRIDE] = set_override,
};

static const char *take_out(struct node_run *run, shale_id d) {
	shale_scratchpad_take_out(run->window, d);
	run->target = shale_toplevel_part(run->window);
	run->moved_any = true;
	return NULL;
}

static const char *act_on_scratchpad(struct node_run *run) {
	const struct ipc_action *act = run->act;
	struct shale_server *server = run->server;
	switch (act->kind) {
	case NACT_FOCUS:
	case NACT_CLOSE:
	case NACT_KILL:
	case NACT_OVERRIDE:
	case NACT_CLEAR_OVERRIDE:
		return node_actions[act->kind](run);
	case NACT_FLAG: {
		int flag = 0;
		ipc_value_of(ipc_node_flags, act->str, &flag);
		if (flag == SHALE_WINDOW_FLAG_MINIMIZED) {
			return "a scratchpad window cannot be minimized; use scratchpad hide";
		}
		if (flag == SHALE_WINDOW_FLAG_STICKY) {
			return "a scratchpad window belongs to no workspace; it shows on every one";
		}
		run->target.id = run->window->id;
		return set_flag(run);
	}
	case NACT_PLACE: {
		struct shale_length place[4];
		(void)shale_place_parse(act->str, place);
		shale_scratchpad_set_place(run->window, place);
		return NULL;
	}
	case NACT_TO_WORKSPACE: {
		shale_id d = ipc_selector_resolve_subspace(server, &act->sel);
		return d != 0 ? take_out(run, d) : "no such workspace";
	}
	case NACT_TO_MONITOR: {
		shale_id m = ipc_selector_resolve_monitor(server, &act->sel);
		shale_id d = m != 0 ? shale_placement_open_blank(server, m) : 0;
		return d != 0	? take_out(run, d)
		       : m != 0 ? "the monitor has no subspace"
				: "no such monitor";
	}
	case NACT_MOVE:
	case NACT_MOVE_DIR:
	case NACT_RESIZE:
		return "a scratchpad window has a place of its own: --place sets it";
	default:
		return "this needs a window of a workspace, and it is in the scratchpad: -w takes "
		       "it out";
	}
}

/* What moves or resizes a window: it goes back to its place first, where the user sees it. */
static bool ends_maximized(int kind) {
	return kind == NACT_SWAP || kind == NACT_RATIO || kind == NACT_WIDTH || kind == NACT_MOVE ||
	       kind == NACT_MOVE_DIR || kind == NACT_DROP || kind == NACT_PICK_PLACE ||
	       kind == NACT_RESIZE || kind == NACT_PLACE;
}

static const char *run_actions(struct node_run *run, const struct ipc_action_command *cmd) {
	run->target = ipc_selector_resolve_part(run->server, &cmd->target);
	const struct shale_toplevel *front =
	    scratchpad_target(run->server, &cmd->target, cmd->actions[0].kind);
	const shale_id scratchpad = front != NULL ? front->id : 0;
	run->plain = is_plain_focus(&cmd->target);
	for (int i = 0; i < cmd->action_count; i++) {
		if (i > 0) { /* the last action can end it */
			run->target = ipc_find_part(run->server, run->target.id);
		}
		run->window = shale_placement_window(run->server, run->target.window);
		run->act = &cmd->actions[i];
		struct shale_toplevel *held = shale_placement_window(run->server, scratchpad);
		if (scratchpad != 0 && held == NULL) {
			return no_node; /* the last action ended it, and the tile behind is not
					   meant */
		}
		if (held != NULL && shale_placement_is_scratchpad(held)) {
			run->window = held;
			const char *refusal = act_on_scratchpad(run);
			if (refusal != NULL) {
				return refusal;
			}
			continue;
		}
		if (run->target.kind == SHALE_NODE_REF_SPLIT && !acts_on_split(run->act->kind)) {
			return "only -r, -F, -E and -B act on a split";
		}
		struct shale_window maximized = {0};
		if (run->window != NULL && ends_maximized(run->act->kind)) {
			maximized = shale_toplevel_end_maximized(run->window);
		}
		const char *refusal = node_actions[run->act->kind](run);
		if (refusal != NULL) {
			shale_toplevel_restore_maximized(run->server, &maximized);
			return refusal;
		}
	}
	return NULL;
}

/* The focus settles after the last action: with `-m next -f` the window keeps the keyboard. */
bool ipc_exec_node(struct shale_server *server, const struct ipc_action_command *cmd, char *err,
		   size_t errlen) {
	struct node_run run = {.server = server};
	const char *refusal = run_actions(&run, cmd);
	if (run.moved_any) {
		shale_refocus_monitor(server);
	} else {
		shale_refocus(server);
	}
	snprintf(err, errlen, "%s", refusal != NULL ? refusal : "");
	return refusal == NULL;
}
