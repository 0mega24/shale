// SPDX-License-Identifier: BSD-2-Clause
/* The row of tabs above the window of a cell that several windows share. */
#include <string.h>

#include "base/geometry.h"
#include "shale.h"

static shale_id cell_of(const struct shale_toplevel *toplevel) {
	const struct shale_window *window =
	    toplevel != NULL ? shale_toplevel_window(toplevel) : NULL;
	return window != NULL ? window->node : 0;
}

bool shale_subspace_has_tabs(const struct shale_server *server, shale_id d) {
	const struct shale_subspace *subspace = shale_subspace_find(&server->model, d);
	return subspace != NULL && subspace->settings.tabs;
}

bool shale_toplevel_is_tab_with(const struct shale_toplevel *a, const struct shale_toplevel *b) {
	return cell_of(a) != 0 && cell_of(a) == cell_of(b);
}

int shale_toplevel_count_tabs(const struct shale_toplevel *toplevel, int *order) {
	const struct shale_model *model = &toplevel->server->model;
	const shale_id cell = cell_of(toplevel);
	int count = 0;
	*order = -1;
	shale_id tab = shale_node_next_tab(model, cell, 0, true);
	for (; tab != 0; tab = shale_node_next_tab(model, cell, tab, true)) {
		if (tab == toplevel->id) {
			*order = count;
		}
		count++;
	}
	return count;
}

int shale_toplevel_tab_order(const struct shale_toplevel *toplevel) {
	int order = -1;
	return toplevel != NULL && shale_toplevel_count_tabs(toplevel, &order) > 1 ? order : -1;
}

shale_id shale_toplevel_next_tab(const struct shale_toplevel *toplevel, bool forward) {
	if (shale_toplevel_tab_order(toplevel) < 0) {
		return 0;
	}
	const struct shale_model *model = &toplevel->server->model;
	const shale_id cell = cell_of(toplevel);
	const shale_id next = shale_node_next_tab(model, cell, toplevel->id, forward);
	return next != 0 ? next : shale_node_next_tab(model, cell, 0, forward);
}

int shale_toplevel_cut_tabs(const struct shale_toplevel *toplevel, struct wlr_box *box) {
	struct shale_server *server = toplevel->server;
	if (!shale_node_has_tabs(&server->model, cell_of(toplevel))) {
		return 0;
	}
	int height = shale_config_get_int_for_subspace(server, shale_toplevel_subspace(toplevel),
						       "tabs.height", 18);
	height = clamp_int(height, 0, box->height / 2);
	box->y += height;
	box->height -= height;
	return height;
}

bool shale_toplevel_shows_tabs(const struct shale_toplevel *toplevel) {
	return shale_toplevel_is_tiled(toplevel) && !shale_toplevel_is_maximized(toplevel) &&
	       shale_node_has_tabs(&toplevel->server->model, cell_of(toplevel)) &&
	       shale_toplevel_drawn(toplevel);
}

int shale_toplevel_tabs_height(const struct shale_toplevel *toplevel) {
	return shale_toplevel_is_tiled(toplevel) && !shale_toplevel_is_maximized(toplevel)
		   ? toplevel->tabs_height
		   : 0;
}

struct wlr_box shale_toplevel_tabs_box(struct shale_toplevel *toplevel, struct wlr_box window) {
	const int height = shale_toplevel_tabs_height(toplevel);
	const int border = shale_toplevel_border_width(toplevel);
	const int width = height > 0 ? positive_or_zero(window.width - 2 * border) : 0;
	return (struct wlr_box){window.x + border, window.y + border - height, width, height};
}

struct wlr_box shale_tab_box(struct wlr_box row, int order, int count) {
	const int left = row.width * order / count, right = row.width * (order + 1) / count;
	const int gap = order + 1 < count ? 1 : 0;
	return (struct wlr_box){row.x + left, row.y, positive_or_zero(right - left - gap),
				row.height};
}

struct wlr_box shale_tabs_drop_box(const struct shale_toplevel *moving,
				   struct shale_toplevel *other, struct wlr_box box) {
	static const int LEAST = 18; /* also where a row has no height */
	const struct wlr_box nothing = {0};
	const shale_id d = shale_toplevel_subspace(other);
	if (!shale_subspace_has_tabs(other->server, d) || !shale_toplevel_is_tiled(other) ||
	    shale_toplevel_is_maximized(other) || shale_toplevel_is_tab_with(moving, other)) {
		return nothing;
	}
	if (shale_toplevel_tabs_height(other) > 0) {
		return shale_toplevel_tabs_box(other, box);
	}
	const int height =
	    shale_config_get_int_for_subspace(other->server, d, "tabs.height", LEAST);
	box.height = min_int(max_int(height, LEAST), box.height);
	return box;
}

/* --- the row, in a layer of its own below the layer "bottom": a shell can put letters on it. It is
 * at the place of the content, as the tree of the window. */
void shale_tab_row_destroy(struct shale_toplevel *toplevel) {
	if (toplevel->tab_row != NULL) {
		wlr_scene_node_destroy(&toplevel->tab_row->node);
		toplevel->tab_row = NULL;
		shale_pointer_schedule_lookup(toplevel->server);
	}
}

void shale_tab_row_follow(struct shale_toplevel *toplevel) {
	if (toplevel->tab_row == NULL) {
		return;
	}
	struct wlr_box limits;
	const struct wlr_scene_node *window = &toplevel->scene_tree->node;
	const bool limited = fx_tree_get_limits(toplevel->scene_tree, &limits);
	wlr_scene_node_set_position(&toplevel->tab_row->node, window->x, window->y);
	wlr_scene_node_set_enabled(&toplevel->tab_row->node, window->enabled);
	fx_tree_set_limits(toplevel->tab_row, limited ? &limits : NULL);
}

/* The last child keeps the input of the whole row from a wallpaper, the others draw its fields. */
static void make_row(struct shale_toplevel *toplevel, int fields) {
	if (toplevel->tab_row != NULL &&
	    wl_list_length(&toplevel->tab_row->children) == fields + 1) {
		return;
	}
	shale_tab_row_destroy(toplevel);
	toplevel->tab_row = wlr_scene_tree_create(shale_fx_layer(toplevel->server, SHALE_FX_TABS));
	for (int i = 0; i <= fields; i++) {
		struct wlr_scene_rect *rect =
		    wlr_scene_rect_create(toplevel->tab_row, 0, 0, (float[4]){0});
		if (i < fields) {
			fx_rect_ignore_input(rect);
		}
	}
	shale_pointer_schedule_lookup(toplevel->server);
}

static void read_color(struct shale_toplevel *tab, bool shown, bool focused, float color[4]) {
	const bool urgent = (tab->flags & SHALE_WINDOW_FLAG_URGENT) != 0;
	const char *key = "tabs.hidden_color";
	if (urgent) {
		key = "tabs.urgent_color";
	} else if (shown) {
		key = focused ? "tabs.focused_color" : "tabs.shown_color";
	}
	const shale_id d = shale_toplevel_subspace(tab);
	const char *own = shale_config_get_for_subspace(tab->server, d, key);
	if (own != NULL && own[0] != '\0') {
		shale_config_get_color_for_subspace(tab->server, d, key, color);
		scene_rect_color_apply_opacity(color, 1);
		return;
	}
	const struct fx_paint border = shale_toplevel_border_paint(tab, shown && focused, urgent);
	const float part = shown || urgent ? 1.0f : 0.5f;
	for (int i = 0; i < 4; i++) {
		color[i] = border.count > 0 ? border.colors[0][i] * part : 0;
	}
}

static void draw_fields(struct shale_toplevel *front, struct wlr_box row, int count, int radius) {
	const struct shale_model *model = &front->server->model;
	const double opacity = shale_toplevel_render_opacity(front);
	const bool focused = shale_toplevel_is_focused(front->server, front);
	shale_id id = 0;
	int order = 0;
	struct wlr_scene_node *node;
	wl_list_for_each(node, &front->tab_row->children, link) {
		struct wlr_scene_rect *rect = wlr_scene_rect_from_node(node);
		if (node->link.next == &front->tab_row->children) {
			fx_rect_place(rect, row);
			return;
		}
		id = shale_node_next_tab(model, cell_of(front), id, true);
		struct shale_toplevel *tab = shale_placement_window(front->server, id);
		float color[4] = {0};
		if (tab != NULL) {
			read_color(tab, tab == front, focused, color);
		}
		for (int i = 0; i < 4; i++) {
			color[i] *= (float)opacity;
		}
		fx_rect_place(rect, shale_tab_box(row, order, count));
		fx_rect_set_corner_radii(rect,
					 corner_radii_new(order == 0 ? radius : 0,
							  order == count - 1 ? radius : 0, 0, 0));
		wlr_scene_rect_set_color(rect, color);
		order++;
	}
}

void shale_tab_row_draw(struct shale_toplevel *toplevel, struct wlr_box window, int radius) {
	struct shale_server *server = toplevel->server;
	const struct shale_node *cell = shale_node_find(&server->model, cell_of(toplevel));
	if (cell != NULL && cell->window != toplevel->id && shale_toplevel_is_tiled(toplevel)) {
		struct shale_toplevel *front = shale_placement_window(server, cell->window);
		shale_tab_row_destroy(toplevel);
		if (front != NULL && front->tab_row != NULL) { /* it shows the state of this one */
			shale_border_apply(front);
		}
		return;
	}
	int order;
	const int count = shale_toplevel_count_tabs(toplevel, &order);
	struct wlr_box row = shale_toplevel_tabs_box(toplevel, window);
	if (count < 2 || row.width <= 0) {
		shale_tab_row_destroy(toplevel);
		return;
	}
	const char *drawn_by = shale_config_get_for_subspace(
	    server, shale_toplevel_subspace(toplevel), "tabs.drawn_by");
	const bool draws = drawn_by == NULL || strcmp(drawn_by, "shell") != 0;
	make_row(toplevel, draws ? count : 0);
	row.x = 0;
	row.y = -row.height;
	draw_fields(toplevel, row, count, radius);
	shale_tab_row_follow(toplevel);
	shale_fx_blur_output_dirty(
	    shale_monitor_output(server, shale_toplevel_monitor(server, toplevel)));
}

struct shale_toplevel *shale_tab_row_at(struct shale_server *server, struct shale_dpoint at,
					int *order) {
	struct shale_toplevel *front;
	wl_list_for_each(front, &server->capture_toplevels, capture_link) {
		if (!shale_toplevel_shows_tabs(front)) {
			continue;
		}
		const struct wlr_box row = shale_toplevel_tabs_box(front, front->box);
		struct wlr_box limits;
		if (wlr_box_contains_point(&row, at.x, at.y) &&
		    (!shale_toplevel_find_limits(front, &limits) ||
		     wlr_box_contains_point(&limits, at.x, at.y))) {
			int own;
			const int count = shale_toplevel_count_tabs(front, &own);
			*order = (int)((at.x - row.x) * count / row.width);
			return front;
		}
	}
	return NULL;
}

struct shale_toplevel *shale_tab_at(struct shale_server *server, struct shale_dpoint at) {
	int order;
	const struct shale_toplevel *front = shale_tab_row_at(server, at, &order);
	shale_id tab = 0;
	while (front != NULL && order-- >= 0) {
		tab = shale_node_next_tab(&server->model, cell_of(front), tab, true);
	}
	return shale_placement_window(server, tab);
}
