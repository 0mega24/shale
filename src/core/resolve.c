// SPDX-License-Identifier: BSD-2-Clause
/* The one calculation of where everything is. It reads the model and writes the arrangement. */
#include <math.h>
#include <stdlib.h>
#include <string.h>

#include "internal.h"
#include "base/log.h"

/* A parked subspace is laid out as on this monitor, so that commands on it have boxes to work with.
 */
static const struct shale_box PARKED_AREA = {0, 0, 1920, 1080};

static void *clear_places(void *places, uint32_t count, size_t size) {
	places = shale_xrealloc(places, (count + 1) * size);
	memset(places, 0, (count + 1) * size);
	return places;
}

static void clear_arrangement(const struct shale_model *model, struct shale_arrangement *result) {
	result->monitor_count = model->monitors.count;
	result->subspace_count = model->subspaces.count;
	result->window_count = model->windows.count;
	result->node_count = model->nodes.count;
	result->monitors =
	    clear_places(result->monitors, result->monitor_count, sizeof(*result->monitors));
	result->subspaces =
	    clear_places(result->subspaces, result->subspace_count, sizeof(*result->subspaces));
	result->windows =
	    clear_places(result->windows, result->window_count, sizeof(*result->windows));
	result->nodes = clear_places(result->nodes, result->node_count, sizeof(*result->nodes));
	result->focus = result->focus_monitor = result->focus_subspace = 0;
}

void shale_arrangement_finish(struct shale_arrangement *arrangement) {
	free(arrangement->monitors);
	free(arrangement->subspaces);
	free(arrangement->windows);
	free(arrangement->nodes);
	*arrangement = (struct shale_arrangement){0};
}

/* For "any": the primary monitor, or the first connected one. Neither changes with the focus. */
static shale_id place_anywhere(const struct shale_model *model,
			       const struct shale_subspace *subspace) {
	if (shale_subspace_is_unopened(subspace)) {
		return 0;
	}
	const struct shale_monitor *primary = shale_monitor_find(model, model->primary);
	if (primary != NULL && primary->connected) {
		return primary->id;
	}
	shale_for_each(struct shale_monitor, monitor, &model->monitors) {
		if (monitor->connected) {
			return monitor->id;
		}
	}
	return 0;
}

static shale_id place_by_key(const struct shale_model *model, const char *key) {
	shale_for_each(struct shale_monitor, monitor, &model->monitors) {
		if (monitor->connected && strcmp(monitor->key, key) == 0) {
			return monitor->id;
		}
	}
	return 0;
}

/* 1. Each subspace goes to the monitor where the user opened it, or to the first connected monitor
 * on its list. False: no line put it on a monitor. */
static bool place_subspace(const struct shale_model *model, const struct shale_subspace *subspace,
			   struct shale_subspace_place *place) {
	const struct shale_monitor *opened = shale_monitor_find(model, subspace->last_monitor);
	const struct shale_monitor *own = shale_monitor_find(model, subspace->own_monitor);
	if (opened != NULL && opened->connected) {
		place->monitor = opened->id;
		return shale_subspace_is_any(subspace);
	}
	if (own != NULL && own->connected) {
		place->monitor = own->id;
		return true;
	}
	for (int i = 0; i < subspace->preference_count && place->monitor == 0; i++) {
		const char *key = subspace->preferences[i];
		place->preference = i + (own != NULL);
		if (strcmp(key, "any") == 0) {
			place->monitor = place_anywhere(model, subspace);
			place->preference += place->monitor != 0;
		} else {
			place->monitor = place_by_key(model, key);
		}
	}
	return place->monitor != 0;
}

static void place_subspaces(const struct shale_model *model, struct shale_arrangement *result) {
	bool placed = false;
	shale_for_each(struct shale_subspace, subspace, &model->subspaces) {
		placed |=
		    place_subspace(model, subspace, &result->subspaces[shale_id_row(subspace->id)]);
	}
	/* No line has a connected monitor: all act as if they end with "any". */
	shale_for_each(struct shale_subspace, subspace, &model->subspaces) {
		struct shale_subspace_place *place = &result->subspaces[shale_id_row(subspace->id)];
		if (!placed && place->monitor == 0) {
			place->monitor = place_anywhere(model, subspace);
			place->preference++;
		}
	}
}

/* When the monitor showed the workspace last, 0 for never. */
static uint64_t last_view(const struct shale_model *model, shale_id monitor, shale_id workspace) {
	uint64_t last = 0;
	shale_for_each(struct shale_shown_workspace, view, &model->views) {
		if (view->monitor == monitor && view->workspace == workspace &&
		    view->shown > last) {
			last = view->shown;
		}
	}
	return last;
}

/* 2. Each monitor shows the newest workspace that has a subspace on it. When none was opened there,
 * it is the first one that is at home, and a guest only without such a one. */
static shale_id shown_workspace(const struct shale_model *model,
				const struct shale_arrangement *result, shale_id monitor) {
	shale_id shown = 0;
	uint64_t newest = 0;
	uint32_t first = 0;
	int preference = 0;
	shale_for_each(struct shale_subspace, subspace, &model->subspaces) {
		const struct shale_subspace_place *place =
		    &result->subspaces[shale_id_row(subspace->id)];
		if (place->monitor != monitor) {
			continue;
		}
		if (newest == 0 && (shown == 0 || place->preference < preference ||
				    (place->preference == preference && subspace->order < first))) {
			shown = subspace->workspace;
			first = subspace->order;
			preference = place->preference;
		}
		uint64_t view = last_view(model, monitor, subspace->workspace);
		if (view > newest) {
			shown = subspace->workspace;
			newest = view;
		}
	}
	return shown;
}

static int count_cells(const struct shale_model *model, struct shale_arrangement *result,
		       shale_id id) {
	const struct shale_node *node = shale_node_find(model, id);
	if (node == NULL) {
		return 0;
	}
	int count = 0;
	if (node->window != 0) {
		count = shale_window_has_space(shale_window_find(model, node->window));
	} else if (shale_node_is_empty(node)) {
		count = 1;
	} else {
		shale_for_each_child(child, model, node) {
			count += count_cells(model, result, child->id);
		}
	}
	result->nodes[shale_id_row(id)].cells = count;
	return count;
}

/* Of those with one row it stands for all that are on the monitor. */
static bool is_first_there(const struct shale_model *model, const struct shale_arrangement *result,
			   const struct shale_subspace *subspace) {
	const struct shale_subspace_place *place = &result->subspaces[shale_id_row(subspace->id)];
	return shale_span_member_on(model, result, place->span.lead, place->monitor) ==
	       subspace->id;
}

/* 3. The subspaces of one workspace share the monitor along its longer side. One without a tiled
 * window takes no space while another one has some. */
static void share_monitor(const struct shale_model *model, struct shale_arrangement *result,
			  const struct shale_subspace *subspace, const bool *used) {
	struct shale_subspace_place *place = &result->subspaces[shale_id_row(subspace->id)];
	place->takes_space = true;
	place->area = PARKED_AREA;
	if (place->monitor == 0) {
		/* In a row over several monitors it has the size that it comes back to. */
		const struct shale_monitor *home = shale_span_home(model, result, subspace);
		if (home != NULL && shale_subspace_is_joined(model, result, subspace->id)) {
			place->area = home->area;
		}
		return;
	}
	place->area = shale_monitor_find(model, place->monitor)->area;
	const shale_id first =
	    shale_span_member_on(model, result, place->span.lead, place->monitor);
	const uint32_t order = shale_subspace_find(model, first)->order;
	int index = 0, count = 0;
	shale_for_each(struct shale_subspace, other, &model->subspaces) {
		uint32_t row = shale_id_row(other->id);
		if (used[row] && other->workspace == subspace->workspace &&
		    result->subspaces[row].monitor == place->monitor &&
		    result->subspaces[row].span.monitor == place->monitor &&
		    is_first_there(model, result, other)) {
			index += other->order < order;
			count++;
		}
	}
	place->takes_space = count == 0 || (used[shale_id_row(subspace->id)] &&
					    place->span.monitor == place->monitor);
	if (count == 0 || !place->takes_space) {
		return;
	}
	bool top_bottom = place->area.height > place->area.width;
	long extent = shale_box_extent(place->area, top_bottom);
	int from = (int)(extent * index / count);
	int to = (int)(extent * (index + 1) / count);
	if (top_bottom) {
		place->area.y += from;
		place->area.height = to - from;
	} else {
		place->area.x += from;
		place->area.width = to - from;
	}
}

struct shale_box shale_subspace_measure(const struct shale_subspace_place *place) {
	struct shale_box row = {0, 0, place->span.unit, place->span.view.height};
	return row.width != 0 ? row : place->area;
}

int shale_subspace_min_size(const struct shale_subspace *subspace, struct shale_box area,
			    bool top_bottom) {
	const struct shale_subspace_settings *settings = &subspace->settings;
	int pixels = top_bottom ? settings->min_height : settings->min_width;
	double ratio = top_bottom ? settings->min_height_ratio : settings->min_width_ratio;
	int share = (int)ceil(shale_box_extent(area, top_bottom) * ratio);
	return pixels > share ? pixels : share;
}

/* Cuts a box into parts, one after the other. */
struct cutter {
	struct shale_box box;
	bool top_bottom;
	double shares, shares_done;
	int least; /* pixels that the parts still need */
	int done;
};

static struct shale_box cut_part(struct cutter *cutter, double share, int least) {
	int extent = shale_box_extent(cutter->box, cutter->top_bottom);
	cutter->shares_done += share;
	cutter->least -= least;
	/* A tiny bit more: how a sum was rounded must not move an edge at half a pixel. */
	int end = (int)lround(extent * cutter->shares_done / cutter->shares + 1e-6);
	if (end < cutter->done + least) {
		end = cutter->done + least;
	}
	if (end > extent - cutter->least) {
		end = extent - cutter->least;
	}
	if (end < cutter->done) {
		end = cutter->done;
	}
	struct shale_box part = cutter->box;
	if (cutter->top_bottom) {
		part.y += cutter->done;
		part.height = end - cutter->done;
	} else {
		part.x += cutter->done;
		part.width = end - cutter->done;
	}
	cutter->done = end;
	return part;
}

/* 4. The tree of a subspace gives its tiled windows their boxes. */
struct tiling {
	const struct shale_model *model;
	struct shale_arrangement *result;
	int min_width, min_height;
};

static int tiling_minimum(const struct tiling *tiling, bool top_bottom) {
	return top_bottom ? tiling->min_height : tiling->min_width;
}

static void tile_node(const struct tiling *tiling, shale_id id, struct shale_box box) {
	const struct shale_node *node = shale_node_find(tiling->model, id);
	struct shale_node_place *place = &tiling->result->nodes[shale_id_row(id)];
	if (place->cells == 0) {
		return;
	}
	place->box = box;
	if (node->first == 0) {
		if (node->preselected) {
			bool top_bottom = shale_direction_is_top_bottom(node->preselect_direction);
			bool first = shale_direction_is_first(node->preselect_direction);
			int extent = shale_box_extent(box, top_bottom);
			int minimum = tiling_minimum(tiling, top_bottom);
			minimum = extent >= minimum * 2 ? minimum : 0;
			/* Each part keeps a pixel; when there is only one, the window has it. */
			int before = shale_least_size(minimum, extent > 1 || !first);
			int after = shale_least_size(minimum, extent > 1 || first);
			struct cutter cutter = {box, top_bottom, 1, 0, before + after, 0};
			double ratio = node->preselect_ratio;
			struct shale_box one = cut_part(&cutter, ratio, before);
			struct shale_box other = cut_part(&cutter, 1 - ratio, after);
			place->preselection = first ? one : other;
			box = first ? other : one;
		}
		place->content = box;
		if (node->window != 0) {
			tiling->result->windows[shale_id_row(node->window)].box = box;
		}
		return;
	}
	const struct shale_node_place *places = tiling->result->nodes;
	struct cutter cutter = {.box = box, .top_bottom = node->top_bottom};
	int minimum = tiling_minimum(tiling, node->top_bottom), least = 0;
	shale_for_each_child(child, tiling->model, node) {
		const int cells = places[shale_id_row(child->id)].cells;
		least += cells > 0 ? shale_least_size(minimum, cells) : 0;
	}
	if (least > shale_box_extent(box, node->top_bottom)) {
		minimum = 0;
	}
	shale_for_each_child(child, tiling->model, node) {
		int cells = places[shale_id_row(child->id)].cells;
		if (cells > 0) {
			cutter.shares += child->share;
			cutter.least += shale_least_size(minimum, cells);
		}
	}
	shale_for_each_child(child, tiling->model, node) {
		int cells = places[shale_id_row(child->id)].cells;
		if (cells > 0) {
			tile_node(
			    tiling, child->id,
			    cut_part(&cutter, child->share, shale_least_size(minimum, cells)));
		}
	}
}

/* In columns the columns have their boxes first, and then each one is a tree. */
static void tile_columns(const struct tiling *tiling, const struct shale_subspace *subspace) {
	const struct shale_node_place *places = tiling->result->nodes;
	const struct shale_node *root = shale_node_find(tiling->model, subspace->root);
	if (!shale_node_is_row(root)) {
		tile_node(tiling, root->id, places[shale_id_row(root->id)].box);
		return;
	}
	shale_for_each_child(column, tiling->model, root) {
		tile_node(tiling, column->id, places[shale_id_row(column->id)].box);
	}
}

static int clamp_position(long position, int start, int room) {
	if (position < start) {
		return start;
	}
	return position > (long)start + room ? start + room : (int)position;
}

static struct shale_box center_box(struct shale_box box, struct shale_box area) {
	box.width = clamp_position(box.width, 1, area.width - 1);
	box.height = clamp_position(box.height, 1, area.height - 1);
	box.x = area.x + (area.width - box.width) / 2;
	box.y = area.y + (area.height - box.height) / 2;
	return box;
}

bool shale_box_overlaps(struct shale_box a, struct shale_box b) {
	return a.x < b.x + b.width && b.x < a.x + a.width && a.y < b.y + b.height &&
	       b.y < a.y + a.height;
}

struct shale_box shale_box_pull_in(struct shale_box box, struct shale_box area) {
	box.width = clamp_position(box.width, 1, area.width - 1);
	box.height = clamp_position(box.height, 1, area.height - 1);
	box.x = clamp_position(box.x, area.x, area.width - box.width);
	box.y = clamp_position(box.y, area.y, area.height - box.height);
	return box;
}

struct shale_box shale_box_half(struct shale_box area, enum shale_direction side) {
	struct shale_box half = area;
	if (side == SHALE_WEST || side == SHALE_EAST) {
		half.width = side == SHALE_WEST ? area.width / 2 : area.width - area.width / 2;
		half.x += side == SHALE_EAST ? area.width / 2 : 0;
	} else {
		half.height = side == SHALE_NORTH ? area.height / 2 : area.height - area.height / 2;
		half.y += side == SHALE_SOUTH ? area.height / 2 : 0;
	}
	return half;
}

static bool is_on_any(const struct shale_model *model, long x, long y) {
	shale_for_each(const struct shale_monitor, monitor, &model->monitors) {
		const struct shale_box *box = &monitor->box;
		if (monitor->connected && x >= box->x && x < (long)box->x + box->width &&
		    y >= box->y && y < (long)box->y + box->height) {
			return true;
		}
	}
	return false;
}

/* On the monitor size that it was set on, a floating box can lie partly outside. Its centre can be
 * on no monitor while a part of it shows, but not on another one: that would own the window. On
 * another size the middle keeps its relative position, and the box is pulled into view. The stored
 * box stays, so that nothing adds up. */
static struct shale_box float_window(const struct shale_model *model,
				     const struct shale_window *window, struct shale_box area,
				     struct shale_box monitor) {
	struct shale_box box = window->box;
	if (window->snapped) {
		return shale_box_half(area, window->snapped_side);
	}
	if (box.width == 0) {
		box.width = area.width / 2;
		box.height = area.height * 3 / 5;
		return center_box(box, area);
	}
	if (monitor.width == window->box_monitor_width &&
	    monitor.height == window->box_monitor_height) {
		int half_width = box.width / 2, half_height = box.height / 2;
		const long x = (long)monitor.x + box.x, y = (long)monitor.y + box.y;
		if (x < (long)monitor.x + monitor.width && x + box.width > monitor.x &&
		    y < (long)monitor.y + monitor.height && y + box.height > monitor.y &&
		    !is_on_any(model, x + half_width, y + half_height)) {
			box.x = (int)x;
			box.y = (int)y;
			return box;
		}
		box.x = clamp_position((long)monitor.x + box.x + half_width, monitor.x,
				       monitor.width - 1) -
			half_width;
		box.y = clamp_position((long)monitor.y + box.y + half_height, monitor.y,
				       monitor.height - 1) -
			half_height;
		return box;
	}
	long middle_x = ((long)box.x + box.width / 2) * monitor.width / window->box_monitor_width;
	long middle_y =
	    ((long)box.y + box.height / 2) * monitor.height / window->box_monitor_height;
	box.x = clamp_position(monitor.x + middle_x - box.width / 2, area.x, area.width);
	box.y = clamp_position(monitor.y + middle_y - box.height / 2, area.y, area.height);
	return shale_box_pull_in(box, area);
}

/* Of windows that never had the focus, the one in the chosen cell counts as the newer one. */
static bool is_newer(const struct shale_model *model, const struct shale_window *window,
		     const struct shale_window *than) {
	return window->focused > than->focused ||
	       (window->focused == than->focused && window->node != 0 &&
		shale_subspace_find(model, window->subspace)->cell == window->node);
}

/* In monocle the newest focused tiled window is in front. */
static shale_id monocle_window(const struct shale_model *model, shale_id subspace) {
	const struct shale_window *front = NULL;
	shale_for_each(struct shale_window, window, &model->windows) {
		if (window->subspace == subspace && shale_window_is_tiled(window) &&
		    !window->minimized && shale_window_is_front(model, window) &&
		    (front == NULL || is_newer(model, window, front))) {
			front = window;
		}
	}
	return front != NULL ? front->id : 0;
}

/* On a canvas each window has a place of its own, and in a row it goes with its column. */
static const struct shale_node_place *place_in_span(const struct shale_model *model,
						    const struct shale_window *window,
						    const struct shale_arrangement *result) {
	const bool canvas =
	    shale_subspace_find(model, window->subspace)->layout == SHALE_LAYOUT_CANVAS;
	const shale_id node =
	    canvas ? window->node : shale_node_find_column(model, window->node)->id;
	return &result->nodes[shale_id_row(node)];
}

/* The monitor that it covers or fills, while that one shows its subspace or the same row. */
static shale_id find_filled(const struct shale_model *model, const struct shale_window *window,
			    const struct shale_arrangement *result) {
	const struct shale_monitor *filled = shale_monitor_find(model, window->filled_monitor);
	if (filled == NULL || !filled->connected) {
		return 0;
	}
	shale_id there = shale_span_member_on(model, result, window->subspace, filled->id);
	return result->subspaces[shale_id_row(there)].monitor == filled->id ? filled->id : 0;
}

/* In a row it goes with its column, and a fullscreen one stays on the monitor that it covers. One
 * without a place in the row is on a monitor that shows the row while its own is away. */
static shale_id find_monitor(const struct shale_model *model, const struct shale_window *window,
			     const struct shale_arrangement *result) {
	const struct shale_subspace_place *subspace =
	    &result->subspaces[shale_id_row(window->subspace)];
	shale_id filled = window->fullscreen != 0 ? find_filled(model, window, result) : 0;
	if (filled != 0) {
		return filled;
	}
	shale_id found = subspace->monitor;
	if (window->fullscreen == 0 && subspace->span.unit != 0 && window->node != 0 &&
	    shale_window_has_space(window)) {
		found = place_in_span(model, window, result)->monitor;
	} else if (found == 0) {
		struct shale_span span = shale_span_find(model, result, subspace->span.lead);
		found = span.part_count > 0 ? span.parts[0].monitor : 0;
		shale_span_finish(&span);
	}
	const struct shale_monitor *monitor = shale_monitor_find(model, found);
	return monitor != NULL && monitor->connected ? monitor->id : 0;
}

/* 5. Each window gets the box of its state. The tree gave the tiled ones their cells before. */
static void place_window(const struct shale_model *model, const struct shale_window *window,
			 struct shale_arrangement *result) {
	const struct shale_subspace_place *subspace =
	    &result->subspaces[shale_id_row(window->subspace)];
	struct shale_window_place *place = &result->windows[shale_id_row(window->id)];
	place->monitor = find_monitor(model, window, result);
	const struct shale_monitor *monitor = shale_monitor_find(model, place->monitor);
	const struct shale_subspace *own = shale_subspace_find(model, window->subspace);
	place->visible = !window->minimized && monitor != NULL &&
			 result->monitors[shale_id_row(monitor->id)].workspace == own->workspace;
	if (window->fullscreen != 0) {
		place->box = monitor != NULL ? monitor->box : PARKED_AREA;
		return;
	}
	if (window->state == SHALE_WINDOW_FLOATING) {
		place->visible =
		    place->visible || (!window->minimized && window->sticky && monitor != NULL);
		place->box =
		    float_window(model, window, monitor != NULL ? monitor->area : PARKED_AREA,
				 monitor != NULL ? monitor->box : PARKED_AREA);
		return;
	}
	if (!shale_window_is_front(model, window)) {
		place->behind = place->visible;
		place->visible = false;
		place->box = result->nodes[shale_id_row(window->node)].content;
	}
	if (subspace->monocle != 0) {
		const bool front = subspace->monocle == window->id;
		/* A row of tabs is below the tiles, so none of them can stay behind it. */
		place->behind =
		    place->behind ||
		    (place->visible && !front &&
		     shale_node_has_tabs(model, shale_window_find(model, subspace->monocle)->node));
		place->visible = place->visible && front;
		place->box = subspace->area;
	}
	const bool canvas = own->layout == SHALE_LAYOUT_CANVAS && window->spot.width != 0;
	const struct shale_node_place *cell = subspace->span.unit != 0 && window->node != 0
						  ? place_in_span(model, window, result)
						  : NULL;
	const int cell_x = cell == NULL ? 0 : canvas ? cell->content.x : cell->box.x;
	place->visible = place->visible && (cell == NULL || cell->in_view);
	if (canvas) {
		place->box = result->nodes[shale_id_row(window->node)].content;
	}
	if (window->state == SHALE_WINDOW_PSEUDO_TILED && window->box.width != 0) {
		place->box = center_box(window->box, place->box);
		/* A part of its cell can be in view without it. The view is that of its cell, which
		 * can be larger than the monitor: with a gap below 0, or over several of them. */
		if (cell != NULL) {
			struct shale_box seen = place->box;
			seen.x += subspace->span.view.x + cell->along - cell_x;
			place->visible =
			    place->visible && shale_box_overlaps(seen, subspace->span.view);
		}
	}
}

static uint64_t front_since(const struct shale_window *window) {
	return window->focused > window->fullscreen ? window->focused : window->fullscreen;
}

bool shale_window_is_in_family(const struct shale_model *model, const struct shale_window *window,
			       shale_id ancestor) {
	while (window != NULL && window->id != ancestor) {
		window = shale_window_find(model, window->parent);
	}
	return window != NULL;
}

/* The other one is a tile that shows on the same monitor with it. */
static bool is_tiled_with(const struct shale_model *model, const struct shale_window *window,
			  const struct shale_window *other,
			  const struct shale_arrangement *result) {
	return other != window && shale_window_is_tiled(other) && !other->minimized &&
	       shale_window_is_front(model, other) &&
	       result->windows[shale_id_row(other->id)].monitor ==
		   result->windows[shale_id_row(window->id)].monitor &&
	       shale_subspace_find(model, other->subspace)->workspace ==
		   shale_subspace_find(model, window->subspace)->workspace;
}

static uint64_t filled_since(const struct shale_window *window) {
	return window->focused > window->maximized ? window->focused : window->maximized;
}

static bool is_newest_tile(const struct shale_model *model, const struct shale_window *window,
			   const struct shale_arrangement *result) {
	shale_for_each(struct shale_window, other, &model->windows) {
		if (is_tiled_with(model, window, other, result) &&
		    filled_since(other) > filled_since(window)) {
			return false;
		}
	}
	return true;
}

/* A maximized window fills the area of its monitor. A tile hides the others there, and while one of
 * them is newer it waits in its cell. */
static void place_maximized(const struct shale_model *model, const struct shale_window *window,
			    struct shale_arrangement *result) {
	struct shale_window_place *place = &result->windows[shale_id_row(window->id)];
	const struct shale_window_place cell = *place;
	bool tile = shale_window_has_space(window);
	shale_id filled = find_filled(model, window, result);
	place->monitor = tile && filled != 0 ? filled : place->monitor;
	if (tile &&
	    (!shale_window_is_front(model, window) || !is_newest_tile(model, window, result))) {
		*place = cell;
		return;
	}
	place->maximized = true;
	const struct shale_monitor *monitor = shale_monitor_find(model, place->monitor);
	if (window->fullscreen != 0) {
		return;
	}
	place->box = monitor != NULL ? monitor->area : PARKED_AREA;
	if (!tile) {
		return;
	}
	const struct shale_subspace *own = shale_subspace_find(model, window->subspace);
	place->visible = !window->minimized && monitor != NULL &&
			 result->monitors[shale_id_row(monitor->id)].workspace == own->workspace;
	place->behind = false; /* one on the monitor of its cell can have come before */
	if (window->minimized) {
		return;
	}
	if (place->visible) {
		result->monitors[shale_id_row(monitor->id)].filled = true;
	}
	shale_for_each(struct shale_window, other, &model->windows) {
		if (is_tiled_with(model, window, other, result)) {
			result->windows[shale_id_row(other->id)].visible = false;
			result->windows[shale_id_row(other->id)].behind = true;
		}
	}
}

/* The newest fullscreen window of a monitor covers the other ones, but not its dialogs. */
static void place_covers(const struct shale_model *model, struct shale_arrangement *result) {
	shale_for_each(struct shale_window, window, &model->windows) {
		const struct shale_window_place *place = &result->windows[shale_id_row(window->id)];
		if (window->fullscreen == 0 || !place->visible) {
			continue;
		}
		shale_id *cover = &result->monitors[shale_id_row(place->monitor)].cover;
		const struct shale_window *other = shale_window_find(model, *cover);
		if (other == NULL || front_since(window) > front_since(other)) {
			*cover = window->id;
		}
	}
	shale_for_each(struct shale_window, window, &model->windows) {
		struct shale_window_place *place = &result->windows[shale_id_row(window->id)];
		if (place->visible) {
			shale_id cover = result->monitors[shale_id_row(place->monitor)].cover;
			place->covered =
			    cover != 0 && !shale_window_is_in_family(model, window, cover);
		}
	}
}

static const struct shale_monitor *newest_monitor(const struct shale_model *model) {
	const struct shale_monitor *newest = NULL;
	shale_for_each(struct shale_monitor, monitor, &model->monitors) {
		if (monitor->connected &&
		    (newest == NULL || monitor->focused > newest->focused ||
		     (monitor->focused == newest->focused && monitor->id == model->primary))) {
			newest = monitor;
		}
	}
	return newest;
}

bool shale_window_is_guest(const struct shale_window *window,
			   const struct shale_arrangement *arrangement) {
	return shale_window_follows(window) &&
	       !arrangement->subspaces[shale_id_row(window->subspace)].visible;
}

/* The newest window of the workspace that the monitor shows, or of one subspace of it, or of the
 * guests there. Not below a fullscreen one. */
static const struct shale_window *newest_window(const struct shale_model *model,
						const struct shale_arrangement *result,
						shale_id monitor, shale_id subspace, bool guests) {
	const struct shale_window *newest = NULL;
	shale_for_each(struct shale_window, window, &model->windows) {
		const struct shale_window_place *place = &result->windows[shale_id_row(window->id)];
		if (place->visible && !place->covered && place->monitor == monitor &&
		    shale_window_is_guest(window, result) == guests &&
		    (subspace == 0 || result->subspaces[shale_id_row(window->subspace)].span.lead ==
					  result->subspaces[shale_id_row(subspace)].span.lead) &&
		    (newest == NULL || is_newer(model, window, newest))) {
			newest = window;
		}
	}
	return newest;
}

/* The one that gets the focus with its monitor: of the last used subspace first, if that is there.
 * NULL also when that subspace is to stay without the focus. */
static const struct shale_window *newest_on(const struct shale_model *model,
					    const struct shale_arrangement *result,
					    shale_id monitor, const struct shale_subspace *last) {
	const struct shale_window *newest = NULL;
	if (last != NULL) {
		newest = newest_window(model, result, monitor, last->id, false);
	}
	const bool stays_empty = last != NULL && model->focus_empty &&
				 result->monitors[shale_id_row(monitor)].cover == 0;
	return newest != NULL || stays_empty ? newest
					     : newest_window(model, result, monitor, 0, false);
}

/* NULL: no monitor or another one shows it. */
static const struct shale_subspace *shown_on(const struct shale_model *model,
					     const struct shale_arrangement *result,
					     shale_id subspace, shale_id monitor) {
	const struct shale_subspace *found = shale_subspace_find(model, subspace);
	return found != NULL && result->subspaces[shale_id_row(found->id)].visible &&
		       result->subspaces[shale_id_row(found->id)].monitor == monitor
		   ? found
		   : NULL;
}

/* A window that follows, when nothing else is there. */
static const struct shale_window *lone_guest(const struct shale_model *model,
					     const struct shale_arrangement *result,
					     shale_id monitor) {
	return newest_window(model, result, monitor, 0, false) == NULL
		   ? newest_window(model, result, monitor, 0, true)
		   : NULL;
}

/* 6. The stored focus if it is visible, else the newest monitor: its newest window, first of the
 * subspace that had the focus. */
static void place_focus(const struct shale_model *model, struct shale_arrangement *result) {
	const struct shale_monitor *monitor = newest_monitor(model);
	const struct shale_window *focus = shale_window_find(model, model->focus);
	if (monitor == NULL) {
		/* Nothing is visible, so a new window opens where the focus was. */
		if (shale_subspace_find(model, model->focus_subspace) != NULL) {
			result->focus_subspace = model->focus_subspace;
		} else if (focus != NULL && focus->subspace != 0) {
			result->focus_subspace = focus->subspace;
		} else {
			result->focus_subspace = shale_subspace_find_for(model, result, 0, 0);
		}
		return;
	}
	result->focus_monitor = monitor->id;
	if (focus != NULL) {
		const struct shale_window_place *place = &result->windows[shale_id_row(focus->id)];
		if (focus->state == SHALE_WINDOW_SCRATCHPAD) {
			result->focus = focus->id;
		} else if (place->visible && (!place->covered || model->focus_covered)) {
			result->focus = focus->id;
			result->focus_monitor = place->monitor;
		} else if (place->visible) {
			result->focus_monitor = place->monitor;
		}
	}
	const struct shale_monitor_place *shown =
	    &result->monitors[shale_id_row(result->focus_monitor)];
	const struct shale_subspace *last =
	    shown_on(model, result, model->focus_subspace, result->focus_monitor);
	const struct shale_window *newest = newest_on(model, result, result->focus_monitor, last);
	if (result->focus == 0 && newest != NULL) {
		result->focus = newest->id;
	}
	focus = shale_window_find(model, result->focus);
	if (focus != NULL && shale_window_is_guest(focus, result)) {
		last = NULL; /* a sticky one has the focus in the subspace where it is seen */
		newest = NULL;
	}
	shale_id of_focus =
	    focus != NULL && focus->subspace != 0
		? shale_span_member_on(model, result, focus->subspace, result->focus_monitor)
		: 0;
	if (of_focus != 0 && result->subspaces[shale_id_row(of_focus)].visible) {
		result->focus_subspace = of_focus;
	} else if (newest != NULL) {
		result->focus_subspace =
		    shale_span_member_on(model, result, newest->subspace, result->focus_monitor);
	} else if (last != NULL) {
		result->focus_subspace = last->id;
	} else {
		result->focus_subspace =
		    shale_subspace_find_for(model, result, shown->workspace, result->focus_monitor);
	}
	/* Nothing else is there. The next window still opens on the subspace above. */
	if (result->focus == 0) {
		newest = lone_guest(model, result, result->focus_monitor);
		result->focus = newest != NULL ? newest->id : 0;
	}
}

/* Of those that wait for the monitor, the one that it showed last. */
static shale_id waiting_subspace(const struct shale_model *model,
				 const struct shale_arrangement *result, shale_id monitor) {
	const struct shale_subspace *best = NULL;
	uint64_t newest = 0;
	shale_for_each(struct shale_subspace, subspace, &model->subspaces) {
		if (result->subspaces[shale_id_row(subspace->id)].monitor != 0 ||
		    shale_subspace_find_home(model, subspace->id) != monitor) {
			continue;
		}
		uint64_t view = last_view(model, monitor, subspace->workspace);
		if (best == NULL || view > newest ||
		    (view == newest && subspace->order < best->order)) {
			best = subspace;
			newest = view;
		}
	}
	return best != NULL ? best->id : 0;
}

/* The subspace that would have the focus on each monitor. While all are away, the last focused one
 * has the one that a new window joins, also a guest. */
static void place_targets(const struct shale_model *model, struct shale_arrangement *result) {
	shale_id last = result->focus_monitor == 0 ? shale_monitor_find_newest(model) : 0;
	shale_for_each(struct shale_monitor, monitor, &model->monitors) {
		struct shale_monitor_place *shown = &result->monitors[shale_id_row(monitor->id)];
		if (!monitor->connected) {
			shown->subspace = monitor->id == last
					      ? result->focus_subspace
					      : waiting_subspace(model, result, monitor->id);
			continue;
		}
		if (shown->workspace == 0) {
			continue;
		}
		const struct shale_window *newest =
		    newest_window(model, result, monitor->id, 0, false);
		if (monitor->id != result->focus_monitor) {
			const struct shale_window *next =
			    newest_on(model, result, monitor->id,
				      shown_on(model, result, result->focus_subspace, monitor->id));
			next = next != NULL ? next : lone_guest(model, result, monitor->id);
			shown->next_focus = next != NULL ? next->id : 0;
		}
		if (monitor->id == result->focus_monitor) {
			shown->subspace = result->focus_subspace;
		} else if (newest != NULL) {
			shown->subspace =
			    shale_span_member_on(model, result, newest->subspace, monitor->id);
		} else {
			shown->subspace =
			    shale_subspace_find_for(model, result, shown->workspace, monitor->id);
		}
	}
}

/* 7. Scratch windows wait on the focused monitor. One is visible while it or a dialog of it has the
 * focus. */
static void place_scratchpad(const struct shale_model *model, struct shale_arrangement *result) {
	const struct shale_monitor *monitor = shale_monitor_find(model, result->focus_monitor);
	struct shale_box area = monitor != NULL ? monitor->area : PARKED_AREA;
	struct shale_box box = {0, 0, area.width / 2, area.height / 2};
	const struct shale_window *focus = shale_window_find(model, result->focus);
	shale_for_each(struct shale_window, window, &model->windows) {
		if (window->state == SHALE_WINDOW_SCRATCHPAD) {
			result->windows[shale_id_row(window->id)] = (struct shale_window_place){
			    .monitor = result->focus_monitor,
			    .visible = shale_window_is_in_family(model, focus, window->id),
			    .box = center_box(box, area)};
		}
	}
}

static void place_spans(const struct shale_model *model, struct shale_arrangement *result,
			enum shale_subspace_layout layout) {
	shale_for_each(struct shale_subspace, lead, &model->subspaces) {
		if (lead->layout == layout &&
		    result->subspaces[shale_id_row(lead->id)].span.lead == lead->id) {
			struct shale_span span = shale_span_find(model, result, lead->id);
			(layout == SHALE_LAYOUT_CANVAS ? shale_canvas_place
						       : shale_columns_place)(model, &span, result);
			shale_span_finish(&span);
		}
	}
}

/* What goes over several monitors is there for each subspace of it, also for one without a window.
 */
static void share_use(const struct shale_model *model, const struct shale_arrangement *result,
		      bool *used) {
	shale_for_each(struct shale_subspace, subspace, &model->subspaces) {
		if (used[shale_id_row(subspace->id)]) {
			continue;
		}
		shale_for_each(struct shale_subspace, other, &model->subspaces) {
			used[shale_id_row(subspace->id)] |=
			    used[shale_id_row(other->id)] &&
			    result->subspaces[shale_id_row(other->id)].span.lead ==
				result->subspaces[shale_id_row(subspace->id)].span.lead;
		}
	}
}

void shale_arrangement_resolve(const struct shale_model *model, struct shale_arrangement *result) {
	clear_arrangement(model, result);
	bool *used = shale_xcalloc(model->subspaces.count, sizeof(*used));
	shale_for_each(struct shale_window, window, &model->windows) {
		if (shale_window_has_space(window)) {
			used[shale_id_row(window->subspace)] = true;
		}
	}
	place_subspaces(model, result);
	shale_spans_find(model, result);
	share_use(model, result, used);
	shale_for_each(struct shale_subspace, subspace, &model->subspaces) {
		count_cells(model, result, subspace->root);
	}
	shale_for_each(struct shale_monitor, monitor, &model->monitors) {
		if (monitor->connected) {
			result->monitors[shale_id_row(monitor->id)].workspace =
			    shown_workspace(model, result, monitor->id);
		}
	}
	shale_for_each(struct shale_subspace, subspace, &model->subspaces) {
		struct shale_subspace_place *place = &result->subspaces[shale_id_row(subspace->id)];
		place->visible =
		    place->monitor != 0 &&
		    result->monitors[shale_id_row(place->monitor)].workspace == subspace->workspace;
		share_monitor(model, result, subspace, used);
	}
	place_spans(model, result, SHALE_LAYOUT_COLUMNS);
	shale_for_each(struct shale_subspace, subspace, &model->subspaces) {
		struct shale_subspace_place *place = &result->subspaces[shale_id_row(subspace->id)];
		if (subspace->layout == SHALE_LAYOUT_MONOCLE) {
			place->monocle = monocle_window(model, subspace->id);
		}
		if (subspace->root != 0) {
			struct shale_box measure = shale_subspace_measure(place);
			struct tiling tiling = {model, result,
						shale_subspace_min_size(subspace, measure, false),
						shale_subspace_min_size(subspace, measure, true)};
			if (subspace->layout == SHALE_LAYOUT_COLUMNS) {
				tile_columns(&tiling, subspace);
			} else {
				tile_node(&tiling, subspace->root, place->area);
			}
			if (subspace->layout == SHALE_LAYOUT_CUSTOM) {
				place->arranged =
				    shale_custom_layout_place(model, subspace, result);
			}
		}
	}
	place_spans(model, result, SHALE_LAYOUT_CANVAS); /* after the trees, which it hides */
	shale_for_each(struct shale_window, window, &model->windows) {
		if (window->subspace != 0) {
			place_window(model, window, result);
		}
	}
	free(used);
	shale_for_each(struct shale_window, window, &model->windows) {
		if (window->subspace != 0 && window->maximized != 0) {
			place_maximized(model, window, result);
		}
	}
	place_covers(model, result);
	place_focus(model, result);
	place_targets(model, result);
	place_scratchpad(model, result);
}
