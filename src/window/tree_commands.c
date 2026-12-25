// SPDX-License-Identifier: BSD-2-Clause
/* The commands on tiled windows. Core decides (src/core/model.h). Then the boxes follow, with
 * shale_tree_relayout_monitor. */
#include <math.h>
#include <stdlib.h>
#include <stdio.h>
#include <string.h>
#include <wlr/types/wlr_output.h>

#include "base/geometry.h"
#include "shale.h"
#include "render/fx/scene.h"

void scene_rect_color_apply_opacity(float color[4], double opacity) {
	if (opacity < 0.0) {
		opacity = 0.0;
	} else if (opacity > 1.0) {
		opacity = 1.0;
	}
	color[3] *= (float)opacity;
	for (int i = 0; i < 3; i++) {
		color[i] *= color[3];
	}
}

double subspace_effective_opacity(struct shale_server *server, shale_id d) {
	if (server == NULL ||
	    !shale_config_get_bool_for_subspace(server, d, "opacity.enabled", true)) {
		return 1.0;
	}
	double opacity = shale_config_get_double_for_subspace(server, d, "opacity.default", 1.0);
	if (opacity < 0.0) {
		return 0.0;
	}
	if (opacity > 1.0) {
		return 1.0;
	}
	return opacity;
}

/* The window is outside the tree now, also in core: this is its box. */
static void start_floating(struct shale_server *server, struct shale_toplevel *toplevel,
			   struct wlr_box box) {
	shale_events_changed_window(toplevel);
	shale_placement_set_box(toplevel, box);
	if (!shale_toplevel_is_fullscreen(toplevel)) {
		shale_toplevel_apply_outer_box(toplevel, box);
		shale_border_update(toplevel, shale_toplevel_is_focused(server, toplevel));
		shale_effects_apply_toplevel(toplevel);
	}
	shale_toplevel_raise(toplevel);
}

void shale_tree_add_floating_toplevel_on_subspace(struct shale_server *server,
						  struct shale_toplevel *toplevel, shale_id d,
						  struct wlr_box box, bool log_overflow) {
	box = fit_box_to_bounds(box, shale_subspace_layout_rect(server, d));
	if (toplevel->id == 0) {
		toplevel->box = box;
		shale_placement_open_window(toplevel, d, SHALE_WINDOW_FLOATING);
	}
	start_floating(server, toplevel, box);
	shale_scene_restack(server);
	if (log_overflow) {
		shale_log_info("bsp: subspace 0x%x is full (min window size reached), "
			       "window 0x%x floats instead of tiling",
			       d, toplevel->id);
	}
}

static void insert_floating_toplevel_on_subspace(struct shale_server *server,
						 struct shale_toplevel *toplevel, shale_id d) {
	shale_tree_add_floating_toplevel_on_subspace(
	    server, toplevel, d, default_floating_box(server, toplevel, d), true);
}

shale_id shale_node_ref_monitor(struct shale_server *server, struct shale_node_ref part) {
	const struct shale_model *model = &server->model;
	const struct shale_toplevel *window = shale_placement_window(server, part.window);
	const shale_id column = shale_node_column(model, part.id);
	const shale_id m = window != NULL ? shale_toplevel_monitor(server, window)
			   : column != 0  ? model->now.nodes[shale_id_row(column)].monitor
					  : 0;
	return m != 0 ? m : shale_subspace_monitor(server, shale_node_ref_subspace(server, part));
}

shale_id shale_node_ref_subspace(struct shale_server *server, struct shale_node_ref part) {
	const struct shale_toplevel *window = shale_placement_window(server, part.window);
	return window != NULL ? shale_toplevel_subspace(window)
			      : shale_node_ref_find_subspace(&server->model, part);
}

struct shale_node_ref shale_toplevel_part(const struct shale_toplevel *toplevel) {
	return shale_node_ref_find(&toplevel->server->model, toplevel->id);
}

bool shale_subspace_shows_tiles(const struct shale_server *server, shale_id d) {
	shale_for_each(struct shale_subspace, beside, &server->model.subspaces) {
		if (shale_subspace_shares_row(&server->model, d, beside->id) &&
		    shale_subspace_next_part(&server->model, beside->id, 0).id != 0) {
			return true;
		}
	}
	return false;
}

bool shale_subspace_is_monocle(const struct shale_server *server, shale_id d) {
	const struct shale_subspace *subspace = shale_subspace_find(&server->model, d);
	return subspace != NULL && subspace->layout == SHALE_LAYOUT_MONOCLE;
}

struct wlr_box shale_columns_view(const struct shale_server *server, shale_id d, shale_id m) {
	const struct shale_model *model = &server->model;
	struct wlr_box view =
	    shale_subspace_layout_rect(server, shale_subspace_find_beside(model, d, m));
	struct wlr_box monitors = shale_monitor_box(server, m);
	const struct shale_subspace *other = NULL;
	do { /* from the monitor on to both sides */
		other = NULL;
		shale_for_each(struct shale_subspace, beside, &model->subspaces) {
			if (!shale_subspace_shares_row(model, d, beside->id) ||
			    !shale_subspace_shown(server, beside->id)) {
				continue;
			}
			const struct wlr_box box =
			    shale_monitor_box(server, shale_subspace_monitor(server, beside->id));
			bool left = box.x + box.width == monitors.x;
			if (box.y != monitors.y || box.height != monitors.height ||
			    (!left && box.x != monitors.x + monitors.width)) {
				continue;
			}
			const struct wlr_box part = shale_subspace_layout_rect(server, beside->id);
			const int end = left ? view.x + view.width : part.x + part.width;
			view.x = left ? part.x : view.x;
			view.width = end - view.x;
			monitors.x = left ? box.x : monitors.x;
			monitors.width += box.width;
			other = beside;
		}
	} while (other != NULL);
	return view;
}

bool shale_subspace_pans(const struct shale_server *server, shale_id d) {
	const struct shale_subspace *subspace = shale_subspace_find(&server->model, d);
	return subspace != NULL && (subspace->layout == SHALE_LAYOUT_COLUMNS ||
				    subspace->layout == SHALE_LAYOUT_CANVAS);
}

bool shale_subspace_is_canvas(const struct shale_server *server, shale_id d) {
	const struct shale_subspace *subspace = shale_subspace_find(&server->model, d);
	return subspace != NULL && subspace->layout == SHALE_LAYOUT_CANVAS;
}

const char *shale_subspace_layout_name(const struct shale_server *server, shale_id d) {
	const struct shale_subspace *subspace = shale_subspace_find(&server->model, d);
	return ipc_name_of(ipc_layouts, (int)subspace->layout, subspace->custom_layout);
}

struct wlr_box shale_tree_next_box(struct shale_server *server, struct shale_toplevel *toplevel,
				   shale_id d) {
	struct shale_box next;
	if (!shale_subspace_find_next_box(&server->model, d, &next)) {
		return box_inset(default_floating_box(server, toplevel, d),
				 shale_subspace_border_width(server, d));
	}
	const struct shale_subspace_place *place = &server->model.now.subspaces[shale_id_row(d)];
	struct wlr_box box = {next.x, next.y, next.width, next.height}, area = box;
	if (place->span.unit == 0 && shale_subspace_shows_tiles(server, d)) {
		area = (struct wlr_box){place->area.x, place->area.y, place->area.width,
					place->area.height};
	}
	return box_inset(shale_layout_cell(server, d, area, box),
			 shale_toplevel_border_width_on(toplevel, d));
}

void shale_tree_insert_toplevel_on_subspace(struct shale_server *server,
					    struct shale_toplevel *toplevel, shale_id d) {
	if (!shale_placement_open_window(toplevel, d, SHALE_WINDOW_TILED)) {
		insert_floating_toplevel_on_subspace(server, toplevel, d);
		return;
	}
	shale_tree_relayout_subspace(server, d);
	shale_events_changed_window(toplevel);
}

void shale_tree_insert_toplevel(struct shale_server *server, struct shale_toplevel *toplevel) {
	shale_tree_insert_toplevel_on_subspace(
	    server, toplevel, shale_placement_open_blank(server, server->focused_monitor));
}

void shale_tree_remove_toplevel(struct shale_server *server, struct shale_toplevel *toplevel,
				bool to_scratchpad) {
	shale_id d = shale_toplevel_subspace(toplevel);
	if (d == 0) {
		return;
	}
	shale_events_changed_window(toplevel);
	if (to_scratchpad) {
		shale_placement_make_scratch(toplevel);
	} else {
		shale_placement_close_window(toplevel);
	}
	shale_tree_relayout_subspace(server, d);
}

/* Core let it float, maybe on the monitor of another tree of its row, and has the box where it
 * floated before. */
static void float_tile(struct shale_server *server, struct shale_toplevel *toplevel) {
	const shale_id d = shale_toplevel_subspace(toplevel);
	struct wlr_box box = shale_placement_floating_box(toplevel);
	if (wlr_box_empty(&box)) {
		toplevel->rounded.edges = 0; /* its client draws in the middle */
		box = default_floating_box(server, toplevel, d);
	}
	shale_toplevel_leave_row(toplevel);
	start_floating(server, toplevel, box);
	if (toplevel->scene_tree != NULL) { /* a sticky one can be seen from now on */
		shale_toplevel_set_enabled(toplevel, shale_toplevel_drawn(toplevel));
	}
	shale_tree_relayout_subspace(server, d);
	shale_scene_restack(server);
}

bool shale_tree_float_toplevel(struct shale_server *server, struct shale_toplevel *toplevel) {
	if (shale_toplevel_subspace(toplevel) == 0) {
		return false;
	}
	if (shale_toplevel_is_floating(toplevel)) {
		return true;
	}
	/* It keeps its cell as its place in the tree. */
	shale_window_set_state(&server->model, toplevel->id, SHALE_WINDOW_FLOATING);
	float_tile(server, toplevel);
	return true;
}

bool shale_tree_insert_slot(struct shale_server *server, shale_id d, shale_id beside) {
	shale_id cell = shale_subspace_insert_empty_cell(&server->model, d, beside, true);
	shale_node_choose(&server->model, cell);
	shale_tree_relayout_subspace(server, d);
	return cell != 0;
}

bool shale_tree_insert_spacer(struct shale_server *server, shale_id d,
			      struct shale_node_ref target) {
	if (target.id != 0) {
		d = shale_node_ref_subspace(server, target);
	}
	if (d == 0) {
		return false;
	}
	shale_id cell = shale_subspace_insert_empty_cell(&server->model, d, target.id, false);
	shale_tree_relayout_subspace(server, d);
	return cell != 0;
}

bool shale_tree_split_cell_even(struct shale_server *server, enum shale_direction dir,
				struct shale_node_ref target, int count) {
	bool split = target.node != 0 && target.kind != SHALE_NODE_REF_SPLIT &&
		     shale_node_split_even(&server->model, target.id, dir, count);
	shale_tree_relayout_part(server, target);
	return split;
}

void shale_tree_preselect(struct shale_server *server, struct shale_node_ref target,
			  const enum shale_direction *dir, const double *ratio) {
	const struct shale_node *cell = shale_node_find(&server->model, target.node);
	bool has = cell->preselected;
	enum shale_direction side = has ? cell->preselect_direction : SHALE_EAST;
	double share = has ? cell->preselect_ratio : 0.5;
	shale_node_preselect(&server->model, cell->id, dir != NULL ? *dir : side,
			     ratio != NULL ? *ratio : share);
	shale_tree_relayout_part(server, target);
}

bool shale_toplevel_drawn(const struct shale_toplevel *toplevel) {
	return shale_toplevel_workspace_shown(toplevel) &&
	       shale_monitor_live(toplevel->server,
				  shale_toplevel_monitor(toplevel->server, toplevel)) &&
	       !shale_toplevel_is_minimized(toplevel) && !shale_toplevel_is_behind(toplevel) &&
	       !shale_toplevel_out_of_view(toplevel);
}

bool shale_toplevel_out_of_view(const struct shale_toplevel *toplevel) {
	const struct shale_server *server = toplevel->server;
	shale_id d = shale_toplevel_subspace(toplevel);
	return shale_subspace_pans(server, d) && shale_toplevel_workspace_shown(toplevel) &&
	       shale_toplevel_is_tiled(toplevel) && !shale_toplevel_is_minimized(toplevel) &&
	       !shale_toplevel_is_behind(toplevel) && !shale_placement_is_visible(toplevel);
}

/* After core moved a tiled window, maybe to another subspace. */
static void follow_move(struct shale_server *server, struct shale_toplevel *toplevel,
			shale_id from) {
	shale_events_changed_window(toplevel);
	shale_tree_relayout_subspace(server, from);
	shale_id to = shale_toplevel_subspace(toplevel);
	if (to != 0 && (from == 0 || shale_subspace_monitor(server, to) !=
					 shale_subspace_monitor(server, from))) {
		shale_tree_relayout_subspace(server, to);
	}
	if (toplevel->scene_tree == NULL) {
		return;
	}
	bool was_visible = toplevel->scene_tree->node.enabled;
	bool visible = shale_toplevel_drawn(toplevel);
	if (!toplevel->scrolled_out) { /* else it is off at the end of its way out */
		shale_toplevel_set_enabled(toplevel, visible);
	}
	if (was_visible && !visible) {
		shale_pointer_schedule_lookup(server);
	}
}

void shale_tree_tile_toplevel(struct shale_server *server, struct shale_toplevel *toplevel,
			      enum shale_window_state state) {
	const struct shale_window *window = shale_toplevel_window(toplevel);
	/* It gets the cell that it left, or a new one. */
	shale_window_set_state(&server->model, toplevel->id, state);
	if (state == SHALE_WINDOW_PSEUDO_TILED && window->box.width == 0) {
		/* One that never floated has the size that it would float with. */
		shale_placement_set_box(
		    toplevel,
		    default_floating_box(server, toplevel, shale_toplevel_subspace(toplevel)));
	}
	follow_move(server, toplevel, 0);
}

void shale_tree_relayout_rows(struct shale_server *server, shale_id from, shale_id to) {
	if (shale_subspace_pans(server, from)) {
		shale_tree_relayout_subspace(server, from);
	}
	if (shale_subspace_pans(server, to)) {
		shale_tree_relayout_subspace(server, to);
	}
}

bool shale_tree_move_toplevel_to_subspace(struct shale_server *server,
					  struct shale_toplevel *toplevel, shale_id dest) {
	shale_id src = shale_toplevel_subspace(toplevel);
	if (src == 0 || dest == 0) {
		return false;
	}
	if (src == dest) {
		return true;
	}
	shale_placement_open(server, dest);

	shale_events_changed_window(toplevel);
	shale_window_move_to_subspace(&server->model, toplevel->id, dest);
	if (!shale_toplevel_is_tiled(toplevel)) {
		shale_placement_place(toplevel);
		if (shale_toplevel_is_fullscreen(toplevel)) {
			/* One that was a tile has its place there now. */
			shale_tree_relayout_subspace(server, src);
			shale_tree_relayout_subspace(server, dest);
		} else {
			shale_tree_relayout_rows(server, src, dest);
		}
		shale_effects_apply_toplevel(toplevel);
		if (toplevel->scene_tree != NULL) {
			shale_toplevel_set_enabled(toplevel, shale_toplevel_drawn(toplevel));
		}
		shale_scene_restack(server);
		shale_pointer_schedule_lookup(server);
		return true;
	}
	follow_move(server, toplevel, src);
	shale_pointer_schedule_lookup(server);
	return true;
}

bool shale_tree_resize_tiled(struct shale_server *server, enum shale_direction dir,
			     struct shale_node_ref target, int delta) {
	/* False from core: it is at the minimum. */
	if (shale_subspace_is_canvas(server, shale_node_ref_subspace(server, target))) {
		if (target.window == 0) {
			return false;
		}
		bool first = dir == SHALE_WEST || dir == SHALE_NORTH;
		shale_window_move_side(&server->model, target.window, dir, first ? -delta : delta);
	} else {
		shale_id edge = shale_node_find_edge(&server->model, target.node, dir, 0);
		if (edge == 0) {
			return false;
		}
		shale_node_move_edge(&server->model, edge, dir == SHALE_NORTH || dir == SHALE_SOUTH,
				     delta);
	}
	shale_id changed = shale_node_ref_subspace(server, target);
	if (shale_subspace_pans(server, changed) && server->model.now.focus_subspace == changed) {
		/* The pointer holds the view in its place. A command brings the focus in view. */
		shale_window_focus(&server->model, server->model.now.focus);
	}
	shale_tree_relayout_part(server, target);
	return true;
}

int shale_widths_parse(const char *text, double widths[SHALE_WIDTHS_MAX]) {
	int count = 0;
	for (text += strspn(text, " "); *text != '\0'; text += strspn(text, " ")) {
		size_t length = strcspn(text, " ");
		if (count == SHALE_WIDTHS_MAX || strspn(text, "0123456789./") < length) {
			return 0;
		}
		char *end;
		double width = strtod(text, &end);
		if (*end == '/') {
			width /= strtod(end + 1, &end);
		}
		if (end != text + length || !(width > 0 && width <= 1)) {
			return 0;
		}
		widths[count++] = width;
		text += length;
	}
	return count;
}

bool shale_tree_step_width(struct shale_server *server, struct shale_node_ref target,
			   bool forward) {
	double widths[SHALE_WIDTHS_MAX];
	shale_id d = shale_node_ref_subspace(server, target);
	const char *list = shale_config_get_for_subspace(server, d, "columns.widths");
	int count = shale_widths_parse(list != NULL ? list : "", widths);
	double now = shale_node_column_width(&server->model, target.id);
	if (now == 0 || count == 0) {
		return false;
	}
	/* The nearest one on that side, or round to the other end. A pixel is no step. */
	const double least = 0.002;
	double next = 0, end = widths[0];
	for (int i = 0; i < count; i++) {
		double way = forward ? widths[i] - now : now - widths[i];
		if (way > least && (next == 0 || way < fabs(next - now))) {
			next = widths[i];
		}
		end = forward ? fmin(end, widths[i]) : fmax(end, widths[i]);
	}
	shale_node_set_column_width(&server->model, target.id, next != 0 ? next : end);
	shale_tree_relayout_part(server, target);
	return true;
}

void shale_tree_swap(struct shale_server *server, struct shale_node_ref a,
		     struct shale_node_ref b) {
	/* A swap across a shown and a hidden subspace moves the drawn state with the window. */
	struct shale_toplevel *moved[] = {shale_placement_window(server, a.window),
					  shale_placement_window(server, b.window)};
	shale_id from[] = {shale_node_ref_subspace(server, a), shale_node_ref_subspace(server, b)};
	shale_node_swap(&server->model, a.id, b.id);
	for (size_t i = 0; i < 2; i++) {
		if (moved[i] != NULL) {
			follow_move(server, moved[i], from[i]);
		}
	}
}

bool shale_tree_move_toplevel_next_to(struct shale_server *server, struct shale_toplevel *toplevel,
				      struct shale_node_ref target) {
	shale_id from = shale_toplevel_subspace(toplevel);
	if (!shale_window_move_next_to(&server->model, toplevel->id, target.id)) {
		return false;
	}
	follow_move(server, toplevel, from);
	return true;
}

bool shale_tree_move_toplevel_to_tabs(struct shale_server *server, struct shale_toplevel *toplevel,
				      shale_id target, int place) {
	shale_id from = shale_toplevel_subspace(toplevel);
	if (!shale_window_move_to_tabs(&server->model, toplevel->id, target, place)) {
		return false;
	}
	follow_move(server, toplevel, from);
	return true;
}

bool shale_tree_can_move_toplevel_to_edge(struct shale_server *server,
					  struct shale_toplevel *toplevel,
					  struct shale_toplevel *target,
					  enum shale_tiled_drop_zone zone) {
	return toplevel != NULL && target != NULL && zone != SHALE_DROP_CENTER &&
	       shale_window_can_move_beside(&server->model, toplevel->id, target->id,
					    (enum shale_direction)(zone - 1));
}

bool shale_tree_drop_toplevel(struct shale_server *server, struct shale_toplevel *toplevel,
			      struct shale_toplevel *target, enum shale_tiled_drop_zone zone) {
	/* A tab can go beside its own cell. */
	if (toplevel == NULL || target == NULL ||
	    (target == toplevel && zone == SHALE_DROP_CENTER) ||
	    !shale_toplevel_is_tiled(toplevel) || /* it left the tree during the move */
	    !shale_toplevel_is_tiled(target)) {
		return false;
	}
	if (zone == SHALE_DROP_TABS) {
		return shale_tree_move_toplevel_to_tabs(server, toplevel, target->id, -1);
	}
	if (zone == SHALE_DROP_CENTER) {
		shale_tree_swap(server, shale_toplevel_part(toplevel), shale_toplevel_part(target));
		return true;
	}
	shale_id from = shale_toplevel_subspace(toplevel);
	if (!shale_window_move_beside(&server->model, toplevel->id, target->id,
				      (enum shale_direction)(zone - 1))) {
		return false;
	}
	follow_move(server, toplevel, from);
	return true;
}

static struct shale_box core_box(struct wlr_box box) {
	return (struct shale_box){box.x, box.y, box.width, box.height};
}

bool shale_toplevel_is_placed_freely(struct shale_toplevel *toplevel) {
	const shale_id d = shale_toplevel_subspace(toplevel);
	return shale_toplevel_is_tiled(toplevel) && shale_subspace_is_canvas(toplevel->server, d) &&
	       shale_subspace_find(&toplevel->server->model, d)->settings.free_placement;
}

enum shale_put shale_tree_shift_on_canvas(struct shale_server *server,
					  struct shale_toplevel *toplevel, struct shale_ipoint by) {
	shale_id from = shale_toplevel_subspace(toplevel);
	const enum shale_put put = shale_window_shift(&server->model, toplevel->id, by.x, by.y);
	if (put == SHALE_PUT_MOVED) {
		follow_move(server, toplevel, from);
	}
	return put;
}

enum shale_put shale_tree_place_on_canvas(struct shale_server *server,
					  struct shale_toplevel *toplevel, struct wlr_box box) {
	shale_id from = shale_toplevel_subspace(toplevel);
	const enum shale_put put = shale_window_place(
	    &server->model, toplevel->id, core_box(shale_canvas_cell_around(server, from, box)));
	if (put == SHALE_PUT_MOVED) {
		follow_move(server, toplevel, from);
	}
	return put;
}

bool shale_tree_drop_on_canvas(struct shale_server *server, struct shale_toplevel *toplevel,
			       shale_id d, struct wlr_box box) {
	shale_id from = shale_toplevel_subspace(toplevel);
	if (!shale_window_drop(&server->model, toplevel->id, d,
			       core_box(shale_canvas_cell_around(server, d, box)))) {
		return false;
	}
	follow_move(server, toplevel, from);
	return true;
}

bool shale_tree_find_canvas_drop(struct shale_server *server, struct shale_toplevel *toplevel,
				 shale_id d, struct wlr_box box, struct wlr_box *drop) {
	struct shale_box at;
	if (!shale_window_find_drop(&server->model, toplevel->id, d,
				    core_box(shale_canvas_cell_around(server, d, box)), &at)) {
		return false;
	}
	*drop = (struct wlr_box){at.x, at.y, at.width, at.height};
	*drop = shale_layout_cell(server, d, *drop, *drop);
	return true;
}

void shale_toplevel_shift(struct shale_toplevel *toplevel, struct shale_ipoint by) {
	struct wlr_box *boxes[] = {&toplevel->box, &toplevel->anim.box_from,
				   &toplevel->anim.box_to};
	for (size_t i = 0; i < sizeof(boxes) / sizeof(boxes[0]); i++) {
		boxes[i]->x += by.x;
		boxes[i]->y += by.y;
	}
	shale_events_changed_window(toplevel); /* out of view it can be at its new place already */
}

static struct shale_ipoint plane_origin(const struct shale_server *server, shale_id d) {
	const struct shale_subspace_place *place = &server->model.now.subspaces[shale_id_row(d)];
	return (struct shale_ipoint){place->origin_x, place->origin_y};
}

bool shale_tree_move_view(struct shale_server *server, shale_id d, struct shale_ipoint way,
			  bool at_once) {
	const struct shale_ipoint was = plane_origin(server, d);
	if (!shale_subspace_move_view(&server->model, d, way.x, way.y)) {
		return false;
	}
	const struct shale_ipoint now = plane_origin(server, d);
	struct shale_toplevel *toplevel;
	wl_list_for_each(toplevel, &server->capture_toplevels, capture_link) {
		const struct shale_model *model = &server->model;
		shale_id m;
		if (at_once && shale_toplevel_is_tiled(toplevel) &&
		    shale_subspace_shares_row(model, d, shale_toplevel_subspace(toplevel))) {
			const int before =
			    shale_span_find_place(model, toplevel->id, was.x - now.x, &m);
			shale_toplevel_shift(
			    toplevel,
			    (struct shale_ipoint){
				shale_span_find_place(model, toplevel->id, 0, &m) - before,
				now.y - was.y});
		}
	}
	shale_events_changed(server, SHALE_EVENTS_SUBSPACES);
	shale_tree_relayout_subspace(server, d);
	shale_refocus(server); /* another window can be the one in the middle now */
	return true;
}

bool shale_tree_drop_on_monitor(struct shale_server *server, struct shale_toplevel *toplevel,
				shale_id m) {
	shale_id d = shale_monitor_subspace(server, m);
	if ((d != 0 && shale_subspace_shows_tiles(server, d)) ||
	    (d == 0 && !shale_monitor_live(server, m))) {
		return false;
	}
	return shale_tree_move_toplevel_to_subspace(server, toplevel,
						    shale_placement_open_blank(server, m));
}

struct shale_toplevel *shale_tree_drop_target_toward(struct shale_server *server,
						     struct shale_toplevel *toplevel,
						     enum shale_direction dir, shale_id *empty) {
	*empty = 0;
	struct shale_target target = {0};
	if (toplevel != NULL) {
		target = shale_window_find_target(&server->model, toplevel->id, dir);
	}
	struct shale_toplevel *window = shale_placement_window(server, target.window);
	shale_id m = target.monitor;
	if (window == NULL && m != 0) {
		shale_id d = shale_monitor_subspace(server, m);
		if (d == 0 || !shale_subspace_shows_tiles(server, d)) {
			*empty = m;
		}
	}
	return window;
}

bool shale_tree_move_toplevel_dir(struct shale_server *server, struct shale_toplevel *toplevel,
				  enum shale_direction dir) {
	shale_id empty = 0;
	shale_id from = shale_toplevel_subspace(toplevel);
	if (shale_subspace_is_canvas(server, from)) { /* it has no end, so nothing is beyond it */
		bool moves = shale_window_move_toward(&server->model, toplevel->id, dir);
		if (moves) {
			follow_move(server, toplevel, from);
		}
		return moves;
	}
	struct shale_toplevel *other = shale_tree_drop_target_toward(server, toplevel, dir, &empty);
	if (empty != 0) {
		return shale_tree_drop_on_monitor(server, toplevel, empty);
	}
	if (other == NULL || !shale_window_move_toward(&server->model, toplevel->id, dir)) {
		return false;
	}
	follow_move(server, toplevel, from);
	follow_move(server, other,
		    shale_toplevel_subspace(other)); /* they can have changed places */
	return true;
}

void shale_tree_set_fullscreen(struct shale_server *server, struct shale_toplevel *toplevel,
			       bool enable) {
	if (shale_toplevel_subspace(toplevel) == 0) {
		return;
	}
	shale_toplevel_set_fullscreen(toplevel, enable); /* a repeated request gets an answer too */
	if (!shale_window_set_fullscreen(&server->model, toplevel->id, enable)) {
		return;
	}
	shale_events_changed_window(toplevel);
	bool tile = shale_toplevel_window(toplevel)->state != SHALE_WINDOW_FLOATING;
	if (tile && !enable) {
		follow_move(server, toplevel, 0);
		shale_effects_apply_toplevel(toplevel);
		return;
	}
	struct wlr_box box = shale_placement_box(toplevel);
	if (enable) {
		shale_id d = shale_toplevel_subspace(toplevel);
		shale_toplevel_raise(toplevel);
		if (tile) {
			shale_toplevel_come_in_view(toplevel); /* it is no column now */
			shale_tree_relayout_subspace(server, d);
		}
		box = shale_monitor_content_rect(server, shale_toplevel_monitor(server, toplevel));
	}
	shale_toplevel_apply_outer_box(toplevel, box);
	shale_border_update(toplevel, shale_toplevel_is_focused(server, toplevel));
	shale_effects_apply_toplevel(toplevel);
	if (!enable) {
		shale_placement_place(toplevel); /* a sticky one can be seen elsewhere now */
	}
	/* Fullscreen it is on a monitor of its row also while its own one is away. */
	if (toplevel->scene_tree != NULL &&
	    toplevel->scene_tree->node.enabled != shale_toplevel_drawn(toplevel)) {
		shale_toplevel_set_enabled(toplevel, shale_toplevel_drawn(toplevel));
	}
	shale_scene_restack(server);
}

void shale_tree_set_level(struct shale_toplevel *toplevel, enum shale_level level) {
	if (toplevel == NULL) {
		return;
	}
	shale_events_changed_window(toplevel);
	toplevel->level = level;
	if (shale_toplevel_subspace(toplevel) != 0) {
		shale_scene_restack(toplevel->server);
	}
}

static void set_minimized(struct shale_toplevel *toplevel, bool minimized) {
	bool changed =
	    shale_window_set_minimized(&toplevel->server->model, toplevel->id, minimized);
	shale_toplevel_set_enabled(toplevel, shale_toplevel_drawn(toplevel));
	shale_effects_apply_toplevel(toplevel);
	if (changed) {
		shale_id d = shale_toplevel_subspace(toplevel);
		/* The row can move for it, and it can be maximized. */
		if (shale_subspace_pans(toplevel->server, d) ||
		    shale_tree_follow_fill(toplevel->server)) {
			shale_tree_relayout_subspace(toplevel->server, d);
		}
		shale_pointer_schedule_lookup(toplevel->server);
	}
}

/* A rule sets flags before the window has a border. */
static void update_flag_color(struct shale_toplevel *toplevel) {
	if (toplevel->border[0] != NULL) {
		shale_border_apply(toplevel);
	}
}

static void set_sticky(struct shale_toplevel *toplevel, bool sticky) {
	struct shale_server *server = toplevel->server;
	shale_id d = shale_toplevel_subspace(toplevel);
	bool tile = shale_toplevel_window(toplevel)->state != SHALE_WINDOW_FLOATING;
	if (!shale_window_set_sticky(&server->model, toplevel->id, sticky) || d == 0) {
		return;
	}
	if (tile && sticky) {
		float_tile(server, toplevel);
	}
	shale_placement_place(toplevel);
	update_flag_color(toplevel);
}

void shale_tree_set_flag(struct shale_toplevel *toplevel, unsigned int bit, bool value) {
	if (toplevel == NULL || toplevel->id == 0) {
		return;
	}
	shale_events_changed_window(toplevel);
	if (bit == SHALE_WINDOW_FLAG_STICKY) {
		set_sticky(toplevel, value);
		return;
	}
	bool scratch = shale_toplevel_subspace(toplevel) == 0;
	if (bit == SHALE_WINDOW_FLAG_MINIMIZED) {
		if (!value && toplevel->minimized) {
			shale_toplevel_set_minimized(toplevel, false); /* it comes here again */
		} else if (!scratch) { /* the scratchpad hides its windows itself */
			set_minimized(toplevel, value);
		}
		return;
	}
	bool changed = ((toplevel->flags & bit) != 0) != value;
	toplevel->flags = value ? toplevel->flags | bit : toplevel->flags & ~bit;
	if (changed && (bit == SHALE_WINDOW_FLAG_MARKED || bit == SHALE_WINDOW_FLAG_PROTECTED)) {
		update_flag_color(toplevel);
	}
	if (scratch || !changed) {
		return;
	}
	if (bit == SHALE_WINDOW_FLAG_BORDERLESS && toplevel->xwayland_surface == NULL) {
		/* The content takes the room of the border, or gives it back. X11 windows do this
		 * in shale_xwayland_apply_decorations. */
		shale_toplevel_apply_outer_box(toplevel, toplevel->given);
	}
	if (bit == SHALE_WINDOW_FLAG_URGENT ||
	    (bit == SHALE_WINDOW_FLAG_BORDERLESS && toplevel->xwayland_surface == NULL)) {
		shale_border_update(toplevel,
				    shale_toplevel_is_focused(toplevel->server, toplevel));
	}
}
