// SPDX-License-Identifier: BSD-2-Clause
/* Random steps for src/core, with the rules that must hold after each one.
 * usage: test_core_random [STEPS [FIRST_SEED]]; test_core_random time measures one calculation. */
#include <limits.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#include "base/log.h"
#include "core/internal.h"
#include "core/model.h"

enum { STEPS_PER_SEED = 2000, WINDOWS_MAX = 60, MONITORS_MAX = 8 };

#define CHECK(rule)                                                                                \
	do {                                                                                       \
		if (!(rule)) {                                                                     \
			fail(#rule, __LINE__);                                                     \
		}                                                                                  \
	} while (0)

static unsigned seed;
static int step;
static uint64_t random_state;
static long round_trips, shared_monitors, parked_windows, empty_cells, preselected_empty_cells;
static long unlisted_only, guests, wide_rows, cut_columns, arranged, refused, edges_moved;
static long spanned_columns, bezel_columns, parts_away, covers_away, maximized_windows,
    maximized_and_back, snapped_windows;
static long tabs_joined, hidden_tabs, canvases_joined;
static long canvas_windows, resting_views, empty_views, canvas_joined, reached;
static int most_children;
static const char *const functions[] = {"columns", "stack"};

static _Noreturn void fail(const char *rule, int line) {
	printf("FAIL line %d: %s\n  seed %u, step %d: test_core_random %d %u\n", line, rule, seed,
	       step, STEPS_PER_SEED, seed);
	exit(1);
}

static int below(int limit) {
	random_state ^= random_state << 13;
	random_state ^= random_state >> 7;
	random_state ^= random_state << 17;
	return (int)(random_state % (uint64_t)limit);
}

/* A random row, or 0 when the table is empty. */
static shale_id pick(const struct shale_table *table) {
	int count = 0;
	shale_for_each(shale_id, row, table) {
		count++;
	}
	if (count == 0) {
		return 0;
	}
	int index = below(count);
	shale_for_each(shale_id, row, table) {
		if (index-- == 0) {
			return *row;
		}
	}
	return 0;
}

static bool inside(struct shale_box inner, struct shale_box outer) {
	return inner.x >= outer.x && inner.y >= outer.y &&
	       inner.x + inner.width <= outer.x + outer.width &&
	       inner.y + inner.height <= outer.y + outer.height;
}

static bool centre_inside(struct shale_box inner, struct shale_box outer) {
	return inside(
	    (struct shale_box){inner.x + inner.width / 2, inner.y + inner.height / 2, 1, 1}, outer);
}

static bool centre_is_shown(const struct shale_model *model, struct shale_box box) {
	shale_for_each(const struct shale_monitor, monitor, &model->monitors) {
		if (monitor->connected && centre_inside(box, monitor->box)) {
			return true;
		}
	}
	return false;
}

static bool overlap(struct shale_box a, struct shale_box b) {
	return a.x < b.x + b.width && b.x < a.x + a.width && a.y < b.y + b.height &&
	       b.y < a.y + a.height;
}

/* The layouts of the test. `stack` has the first window at the left and the others beside it, and
 * `columns` has them side by side. Now and then there is no answer. */
static bool arrange(void *data, const struct shale_layout_question *question,
		    struct shale_box *boxes) {
	(void)data;
	bool stack = strcmp(question->custom_layout, "stack") == 0;
	int count = question->count, first = stack && count > 1 ? 1 : 0, start = 0;
	double total = 0, done = 0;
	CHECK(count > 0 && question->width > 0 && question->height > 0);
	if (count % 8 == 7) {
		refused++;
		return false;
	}
	if (first == 1) {
		double one = question->tiles[0].shares[0], other = question->tiles[1].shares[0];
		start = (int)lround(question->width * one / (one + other));
		boxes[0] = (struct shale_box){0, 0, start, question->height};
	}
	for (int i = first; i < count; i++) {
		CHECK(question->tiles[i].shares[0] > 0 && question->tiles[i].shares[1] > 0);
		total += question->tiles[i].shares[stack];
	}
	int extent = stack ? question->height : question->width;
	for (int i = first; i < count; i++) {
		int from = (int)lround(extent * done / total);
		done += question->tiles[i].shares[stack];
		int size = (int)lround(extent * done / total) - from;
		boxes[i] = stack ? (struct shale_box){start, from, question->width - start, size}
				 : (struct shale_box){from, 0, size, question->height};
		if (boxes[i].width < 1 || boxes[i].height < 1) { /* as shale_lua_arrange */
			refused++;
			return false;
		}
	}
	arranged++;
	return true;
}

/* Returns the number of cells in or below the node, and counts the splits. */
static int check_tree(const struct shale_model *model, const struct shale_node *node,
		      shale_id subspace, int *splits) {
	CHECK(node != NULL && node->share > 0);
	const struct shale_node_place *place = &model->now.nodes[shale_id_row(node->id)];
	if (node->preselected && place->cells > 0 && place->box.width > 1 &&
	    place->box.height > 1) {
		CHECK(place->preselection.width > 0 && place->preselection.height > 0);
		CHECK(inside(place->preselection, place->box));
	}
	if (node->window != 0) {
		const struct shale_window *window = shale_window_find(model, node->window);
		CHECK(window != NULL && window->node == node->id && window->subspace == subspace);
		CHECK(node->first == 0 && !node->waits);
		return 1;
	}
	if (node->first == 0) {
		empty_cells++;
		preselected_empty_cells += node->preselected;
		return 1;
	}
	CHECK(!node->waits && !node->preselected);
	int cells = 0, children = 0, end = 0;
	double shares = 0;
	/* The columns of a row can be on several monitors, see check_row. */
	bool is_split = !shale_node_is_row(node) ||
			shale_subspace_find(model, subspace)->layout != SHALE_LAYOUT_COLUMNS;
	shale_for_each_child(child, model, node) {
		const struct shale_node_place *part = &model->now.nodes[shale_id_row(child->id)];
		CHECK(child->parent == node->id);
		cells += check_tree(model, child, subspace, splits);
		shares += child->share;
		children++;
		if (part->cells > 0) { /* they fill the split, one after the other */
			int start = node->top_bottom ? part->box.y - place->box.y
						     : part->box.x - place->box.x;
			CHECK(!is_split || start == end);
			end += node->top_bottom ? part->box.height : part->box.width;
		}
	}
	CHECK(!is_split || place->cells == 0 ||
	      end == (node->top_bottom ? place->box.height : place->box.width));
	CHECK(children >= 2 && fabs(shares - 1) < 1e-3);
	most_children = children > most_children ? children : most_children;
	++*splits;
	return cells;
}

/* Also true for the window itself. A loop of parents would not end here. */
static bool is_dialog_of(const struct shale_model *model, const struct shale_window *window,
			 shale_id ancestor) {
	for (int depth = 0; window != NULL && window->id != ancestor; depth++) {
		CHECK(depth < WINDOWS_MAX);
		window = shale_window_find(model, window->parent);
	}
	return window != NULL;
}

/* A monitor that is here has a part of its canvas or row. */
static bool is_span_shown(const struct shale_model *model, shale_id subspace) {
	const struct shale_subspace_place *places = model->now.subspaces;
	const shale_id lead = places[shale_id_row(subspace)].span.lead;
	shale_for_each(struct shale_subspace, other, &model->subspaces) {
		const struct shale_subspace_place *place = &places[shale_id_row(other->id)];
		const struct shale_monitor *monitor =
		    shale_monitor_find(model, place->span.monitor);
		if (place->span.lead == lead && monitor != NULL && monitor->connected) {
			return true;
		}
	}
	return false;
}

/* In columns and canvas a window can lie partly beside its subspace, where it does not show. */
static struct shale_box cut_to_subspace(const struct shale_model *model,
					const struct shale_window *window, struct shale_box box) {
	const struct shale_subspace *subspace = shale_subspace_find(model, window->subspace);
	shale_id monitor = model->now.windows[shale_id_row(window->id)].monitor;
	shale_id there = shale_span_member_on(model, &model->now, window->subspace, monitor);
	struct shale_box area = model->now.subspaces[shale_id_row(there)].area;
	if (subspace->layout == SHALE_LAYOUT_COLUMNS) {
		int end = box.x + box.width, area_end = area.x + area.width;
		cut_columns += box.x < area.x || end > area_end;
		box.x = box.x > area.x ? box.x : area.x;
		box.width = (end < area_end ? end : area_end) - box.x;
	}
	if (subspace->layout == SHALE_LAYOUT_CANVAS) {
		int right = box.x + box.width, bottom = box.y + box.height;
		int area_right = area.x + area.width, area_bottom = area.y + area.height;
		box.x = box.x > area.x ? box.x : area.x;
		box.y = box.y > area.y ? box.y : area.y;
		box.width = (right < area_right ? right : area_right) - box.x;
		box.height = (bottom < area_bottom ? bottom : area_bottom) - box.y;
	}
	return box;
}

static void check_windows(const struct shale_model *model) {
	struct shale_box tiled[WINDOWS_MAX];
	int tiled_count = 0;
	shale_for_each(struct shale_window, window, &model->windows) {
		const struct shale_window_place *place =
		    &model->now.windows[shale_id_row(window->id)];
		bool scratch = window->state == SHALE_WINDOW_SCRATCHPAD;
		bool has_cell_mode = window->state == SHALE_WINDOW_TILED ||
				     window->state == SHALE_WINDOW_PSEUDO_TILED;
		CHECK(scratch ? window->subspace == 0
			      : shale_subspace_find(model, window->subspace) != NULL);
		CHECK(!has_cell_mode || window->node != 0);
		CHECK(!scratch ||
		      (window->node == 0 && window->fullscreen == 0 && window->maximized == 0));
		CHECK(!place->maximized || window->maximized != 0);
		CHECK(!window->snapped ||
		      (window->state == SHALE_WINDOW_FLOATING && window->maximized == 0));
		CHECK(!place->behind || (!place->visible && has_cell_mode));
		CHECK(!scratch ||
		      place->visible == is_dialog_of(model,
						     shale_window_find(model, model->now.focus),
						     window->id));
		CHECK(!shale_window_follows(window) ||
		      place->visible == (place->monitor != 0 && !window->minimized));
		CHECK(!window->minimized || !place->visible || scratch);
		CHECK(place->monitor != 0 || scratch || !is_span_shown(model, window->subspace));
		parked_windows += place->monitor == 0;
		if (!place->visible) {
			continue;
		}
		CHECK(place->box.width > 0 && place->box.height > 0);
		const struct shale_monitor *monitor = shale_monitor_find(model, place->monitor);
		shale_id cover = model->now.monitors[shale_id_row(monitor->id)].cover;
		CHECK(place->covered ==
		      (cover != 0 && !is_dialog_of(model, window, cover) && !scratch));
		if (window->fullscreen != 0) {
			CHECK(memcmp(&place->box, &monitor->box, sizeof(place->box)) == 0);
			CHECK(cover != 0);
			continue;
		}
		if (place->maximized) {
			CHECK(memcmp(&place->box, &monitor->area, sizeof(place->box)) == 0);
			CHECK(!has_cell_mode ||
			      model->now.monitors[shale_id_row(monitor->id)].filled);
			maximized_windows++;
		}
		if (place->maximized && !has_cell_mode) {
			continue;
		}
		if (window->state == SHALE_WINDOW_FLOATING) {
			CHECK(centre_inside(place->box, monitor->box) ||
			      (overlap(place->box, monitor->box) &&
			       !centre_is_shown(model, place->box)));
			/* On a monitor of another size all of it can be reached. */
			CHECK((!window->snapped &&
			       window->box_monitor_width == monitor->box.width &&
			       window->box_monitor_height == monitor->box.height) ||
			      inside(place->box, monitor->area));
			snapped_windows += window->snapped;
		} else if (scratch) {
			CHECK(inside(place->box, monitor->area));
		} else {
			struct shale_box shown = cut_to_subspace(model, window, place->box);
			if (shown.width > 0 && shown.height > 0) {
				CHECK(inside(shown, monitor->area));
				/* In monocle this also proves that only one is visible. */
				tiled[tiled_count++] = shown;
			}
		}
	}
	for (int i = 0; i < tiled_count; i++) {
		for (int j = i + 1; j < tiled_count; j++) {
			CHECK(!overlap(tiled[i], tiled[j]));
		}
	}
}

/* A row over several monitors has a part on each one that shows it, else it has one part. Its
 * columns lie side by side, each one is on the monitor with most of it, and the one with the newest
 * focused window is whole on one of them. While it does not rest it begins and ends at the sides or
 * beyond. */
/* Pixels: a row keeps its place as a share of a monitor, and another one can have another size. */
enum { ROUNDED = 2 };

static void check_row(const struct shale_model *model, const struct shale_subspace *lead) {
	const struct shale_arrangement *now = &model->now;
	struct shale_span span = shale_span_find(model, now, lead->id);
	const struct shale_window *newest = shale_span_newest(model, now, lead->id);
	const struct shale_node *front =
	    newest != NULL ? shale_node_find_column(model, newest->node) : NULL;
	/* With the last column at the side of a monitor there can be a gap at an end. */
	bool rests = false, any = false, at_side = false;
	int start = 0, end = 0;
	CHECK(span.part_count > 0);
	for (int i = 1; i < span.part_count; i++) {
		CHECK(span.parts[i].view.x > span.parts[i - 1].view.x);
	}
	for (int i = 0; i < span.member_count; i++) {
		const struct shale_subspace *subspace = shale_subspace_find(model, span.members[i]);
		rests |= shale_pan_rests(subspace, newest);
		/* A monitor came or went, and since then there was no command. */
		shale_id monitor = now->subspaces[shale_id_row(subspace->id)].span.monitor;
		bool has_part = false;
		for (int j = 0; j < span.part_count; j++) {
			has_part |= span.parts[j].monitor == monitor;
		}
		rests |= span.member_count > 1 && subspace->pan.monitor != (has_part ? monitor : 0);
	}
	for (int i = 0; i < span.member_count; i++) {
		const struct shale_subspace *subspace = shale_subspace_find(model, span.members[i]);
		const struct shale_node *root = shale_node_find(model, subspace->root);
		if (root == NULL) {
			continue;
		}
		const struct shale_node *column =
		    shale_node_is_row(root) ? shale_node_find(model, root->first) : root;
		for (; column != NULL; column = shale_node_find(model, column->next)) {
			const struct shale_node_place *place =
			    &now->nodes[shale_id_row(column->id)];
			if (place->cells == 0) {
				continue;
			}
			const struct shale_span_part *part =
			    shale_span_part_at(&span, place->along, place->box.width);
			start = any ? start : place->along;
			CHECK(!any || place->along == end);
			end = place->along + place->box.width;
			any = true;
			CHECK(place->box.width > 0 && place->box.width <= span.unit);
			CHECK(place->box.y == span.y && place->box.height == span.height);
			CHECK(place->monitor == part->monitor);
			CHECK(place->box.x == part->view.x + place->along - part->from);
			CHECK(place->in_view == (place->along < span.width && end > 0));
			CHECK(column != front || rests ||
			      (place->box.x >= part->view.x &&
			       place->box.x + place->box.width <= part->view.x + part->view.width));
			/* A pseudo-tiled one can be narrower than the part of its column in view.
			 */
			CHECK(column != front || newest->fullscreen != 0 ||
			      now->windows[shale_id_row(newest->id)].maximized ||
			      now->windows[shale_id_row(newest->id)].behind ||
			      now->windows[shale_id_row(newest->id)].visible ==
				  (span.visible && place->in_view) ||
			      (newest->state == SHALE_WINDOW_PSEUDO_TILED && place->in_view));
			at_side |= column == front && span.part_count > 1 &&
				   (abs(place->along - part->from) <= ROUNDED ||
				    abs(end - part->from - part->view.width) <= ROUNDED);
			spanned_columns += span.visible && span.part_count > 1 && place->in_view;
			bezel_columns +=
			    span.visible && place->in_view &&
			    (place->along < part->from || end > part->from + part->view.width);
		}
	}
	if (any && (span.member_count == 1 || !rests)) {
		CHECK(at_side ||
		      (end - start > span.width ? start <= 0 && end >= span.width : start == 0));
	}
	CHECK(!any || (start < span.width && end > 0));
	wide_rows += end - start > span.width;
	shale_span_finish(&span);
}

static bool has_spot(const struct shale_model *model, const struct shale_window *window,
		     shale_id lead) {
	return window->subspace != 0 &&
	       model->now.subspaces[shale_id_row(window->subspace)].span.lead == lead &&
	       (window->state == SHALE_WINDOW_TILED ||
		window->state == SHALE_WINDOW_PSEUDO_TILED) &&
	       shale_node_find(model, window->node)->window == window->id;
}

/* A canvas can have a part on each of several monitors. No two windows overlap, also those that are
 * hidden or fullscreen. The newest one is whole in view on one monitor until the user moves the
 * view, and a part of some window always is near it. */
static void check_canvas(const struct shale_model *model, const struct shale_subspace *lead) {
	const struct shale_arrangement *now = &model->now;
	struct shale_span span = shale_span_find(model, now, lead->id);
	const double tiny = 1e-5;
	bool any = false, seen = false;
	struct shale_box all, view;
	shale_subspace_find_pan(model, lead->id, &all, &view);
	const struct shale_window *newest = shale_span_newest(model, now, lead->id);
	bool rests = false;
	for (int i = 0; i < span.member_count; i++) {
		const struct shale_subspace *subspace = shale_subspace_find(model, span.members[i]);
		const struct shale_subspace_place *place =
		    &now->subspaces[shale_id_row(subspace->id)];
		const struct shale_span_part *part =
		    shale_span_find_part(&span, place->span.monitor);
		CHECK(subspace->layout == SHALE_LAYOUT_CANVAS && subspace->plane.id != 0);
		CHECK(subspace->plane.id == lead->plane.id);
		CHECK(place->origin_x == now->subspaces[shale_id_row(lead->id)].origin_x);
		rests |= shale_pan_rests(subspace, newest);
		/* A monitor came or went, and since then there was no command. */
		rests |= span.member_count > 1 &&
			 subspace->plane.monitor != (part != NULL ? part->monitor : 0);
	}
	shale_for_each(struct shale_window, window, &model->windows) {
		if (!has_spot(model, window, lead->id)) {
			continue;
		}
		const struct shale_spot a = window->spot;
		const struct shale_node_place *at = &now->nodes[shale_id_row(window->node)];
		const struct shale_span_part *part = shale_span_find_part(&span, at->monitor);
		const struct shale_box box = shale_canvas_box(model, window->subspace, a);
		canvas_windows++;
		CHECK(a.width >= 0.05 - tiny && a.width <= 1 + tiny);
		CHECK(a.height >= 0.05 - tiny && a.height <= 1 + tiny);
		CHECK(part != NULL && memcmp(&box, &at->content, sizeof(box)) == 0);
		CHECK(box.x == part->view.x + at->along - part->from);
		CHECK(at->in_view == (at->along < span.width && at->along + box.width > 0 &&
				      box.y < span.y + span.height && box.y + box.height > span.y));
		shale_for_each(struct shale_window, other, &model->windows) {
			const struct shale_spot b = other->spot;
			CHECK(other == window || !has_spot(model, other, lead->id) ||
			      a.x + a.width < b.x + tiny || b.x + b.width < a.x + tiny ||
			      a.y + a.height < b.y + tiny || b.y + b.height < a.y + tiny);
		}
		any |= !window->minimized;
		seen |= at->in_view && !window->minimized;
		canvas_joined += span.visible && span.part_count > 1 && at->in_view;
		CHECK(window != newest || rests ||
		      inside(box, (struct shale_box){part->view.x, span.y, part->view.width,
						     span.height}));
	}
	CHECK(!any || overlap(all, view));
	empty_views += any && !seen;
	resting_views += newest != NULL && rests;
	shale_span_finish(&span);
}

/* Each cell shows a window that is there, when one is. The others are in one order. */
static void check_tabs(const struct shale_model *model) {
	shale_for_each(struct shale_window, window, &model->windows) {
		const struct shale_node *cell = shale_node_find(model, window->node);
		if (cell == NULL) {
			continue;
		}
		const struct shale_window *front = shale_window_find(model, cell->window);
		const bool tile = window->state == SHALE_WINDOW_TILED ||
				  window->state == SHALE_WINDOW_PSEUDO_TILED;
		CHECK(front != NULL && front->node == cell->id);
		CHECK(front->subspace == window->subspace);
		CHECK(front == window ||
		      shale_subspace_find(model, window->subspace)->settings.tabs);
		CHECK(!tile || window->minimized || window->focused <= front->focused ||
		      front->maximized > window->focused || front->fullscreen > window->focused);
		CHECK(window == front || !tile || window->fullscreen != 0 ||
		      !model->now.windows[shale_id_row(window->id)].visible);
		CHECK(!tile || window->minimized ||
		      (!front->minimized && front->state != SHALE_WINDOW_FLOATING));
		shale_for_each(struct shale_window, other, &model->windows) {
			CHECK(other == window || other->node != window->node ||
			      other->rank != window->rank);
		}
		hidden_tabs += window != front && tile;
		if (tile && !window->minimized) {
			const shale_id next =
			    shale_node_next_tab(model, cell->id, window->id, true);
			CHECK(next != window->id);
			CHECK(next == 0 ||
			      shale_node_next_tab(model, cell->id, next, false) == window->id);
			CHECK((next != 0 ||
			       shale_node_next_tab(model, cell->id, window->id, false) != 0) ==
			      shale_node_has_tabs(model, cell->id));
		}
	}
}

/* Its line starts with "any", so it has no monitor of its own. */
static bool is_any(const struct shale_subspace *subspace) {
	return subspace->own_monitor == 0 && strcmp(subspace->preferences[0], "any") == 0;
}

static bool is_unopened(const struct shale_subspace *subspace) {
	return subspace->last_monitor == 0 && is_any(subspace);
}

/* Does the line of the subspace have a connected monitor? */
static bool line_fits(const struct shale_model *model, const struct shale_subspace *subspace) {
	bool any = false;
	for (int i = 0; i < subspace->preference_count; i++) {
		any |= strcmp(subspace->preferences[i], "any") == 0;
	}
	shale_for_each(struct shale_monitor, monitor, &model->monitors) {
		bool fits = (any && !is_unopened(subspace)) || subspace->own_monitor == monitor->id;
		for (int i = 0; i < subspace->preference_count; i++) {
			fits |= strcmp(monitor->key, subspace->preferences[i]) == 0;
		}
		if (fits && monitor->connected) {
			return true;
		}
	}
	return false;
}

/* Without a line that has a connected monitor, each subspace in use is on some monitor. */
static void check_places(const struct shale_model *model) {
	bool connected = false, fits = false, blank = true;
	shale_for_each(struct shale_monitor, monitor, &model->monitors) {
		connected |= monitor->connected;
		blank &= model->now.monitors[shale_id_row(monitor->id)].workspace == 0;
	}
	shale_for_each(struct shale_subspace, subspace, &model->subspaces) {
		const struct shale_monitor *opened =
		    shale_monitor_find(model, subspace->last_monitor);
		bool guest = !is_any(subspace) && opened != NULL && opened->connected;
		fits |= !guest && line_fits(model, subspace);
		guests += guest;
	}
	shale_for_each(struct shale_subspace, subspace, &model->subspaces) {
		const struct shale_monitor *opened =
		    shale_monitor_find(model, subspace->last_monitor);
		shale_id monitor = model->now.subspaces[shale_id_row(subspace->id)].monitor;
		bool here = opened != NULL && opened->connected;
		bool can_show = here || line_fits(model, subspace) ||
				(connected && !fits && !is_unopened(subspace));
		CHECK((monitor != 0) == can_show);
		CHECK(!here || monitor == opened->id);
	}
	unlisted_only += connected && !fits;
	shale_for_each(struct shale_window, window, &model->windows) {
		CHECK(!connected || !blank || window->state == SHALE_WINDOW_SCRATCHPAD);
	}
}

/* Down from a part, the leaves are those of shale_subspace_next_part, in its order. Returns
 * the last one. The box of a split goes round those of its sides. */
static shale_id check_parts(const struct shale_model *model, shale_id subspace,
			    struct shale_node_ref part, shale_id last) {
	CHECK(shale_node_ref_find(model, part.id).kind == part.kind);
	CHECK(shale_node_ref_find_subspace(model, part) == subspace);
	if (part.kind != SHALE_NODE_REF_SPLIT) {
		bool found = false;
		struct shale_node_ref next = shale_subspace_next_part(model, subspace, last);
		while (next.node == part.node && next.kind == part.kind) { /* all its tabs */
			found |= next.id == part.id;
			last = next.id;
			next = shale_subspace_next_part(model, subspace, last);
		}
		CHECK(found);
		return last;
	}
	struct shale_node_ref child;
	double share = 0, shares = 0;
	int count = 0;
	bool boxes_of_tree = !model->now.subspaces[shale_id_row(subspace)].arranged;
	for (; (child = shale_node_ref_find_child(model, part, count, &share)).id != 0; count++) {
		shares += share;
		CHECK(!boxes_of_tree ||
		      shale_subspace_find(model, subspace)->layout == SHALE_LAYOUT_CANVAS ||
		      inside(shale_node_ref_box(model, child), shale_node_ref_box(model, part)));
		last = check_parts(model, subspace, child, last);
	}
	CHECK(count >= 2 && shares < 1 + 1e-6); /* less beside a fullscreen window */
	return last;
}

/* A window that floated from the start has no cell, so cells and windows can differ in number. */
static void check_subspaces(const struct shale_model *model) {
	int cells = 0, windows_with_cell = 0, nodes = 0, splits = 0;
	long empty_before = empty_cells;
	shale_for_each(struct shale_subspace, subspace, &model->subspaces) {
		CHECK(!is_unopened(subspace) || subspace->root == 0);
		CHECK(shale_workspace_find(model, subspace->workspace) != NULL);
		if (step % 4 == 0) { /* it is slow with sanitizers */
			struct shale_node_ref top = shale_subspace_find_root(model, subspace->id);
			shale_id last = top.id != 0 ? check_parts(model, subspace->id, top, 0) : 0;
			CHECK(shale_subspace_next_part(model, subspace->id, last).id == 0);
		}
		if (subspace->root != 0) {
			const struct shale_node *root = shale_node_find(model, subspace->root);
			CHECK(root != NULL && root->parent == 0);
			cells += check_tree(model, root, subspace->id, &splits);
		}
	}
	shale_for_each(struct shale_subspace, lead, &model->subspaces) {
		if (model->now.subspaces[shale_id_row(lead->id)].span.lead != lead->id) {
			continue;
		}
		if (lead->layout == SHALE_LAYOUT_COLUMNS) {
			check_row(model, lead);
		} else if (lead->layout == SHALE_LAYOUT_CANVAS) {
			check_canvas(model, lead);
		}
	}
	shale_for_each(struct shale_window, window, &model->windows) {
		const struct shale_node *cell = shale_node_find(model, window->node);
		windows_with_cell += cell != NULL && cell->window == window->id;
	}
	shale_for_each(struct shale_node, node, &model->nodes) {
		nodes++;
	}
	CHECK(cells == windows_with_cell + empty_cells - empty_before);
	CHECK(nodes == cells + splits);
}

static void check_focus(const struct shale_model *model) {
	const struct shale_arrangement *now = &model->now;
	bool connected = false;
	shale_for_each(struct shale_monitor, monitor, &model->monitors) {
		connected |= monitor->connected;
		int used = 0;
		shale_for_each(struct shale_subspace, subspace, &model->subspaces) {
			const struct shale_subspace_place *place =
			    &now->subspaces[shale_id_row(subspace->id)];
			used +=
			    place->visible && place->monitor == monitor->id && subspace->root != 0;
		}
		shared_monitors += used > 1;
		const struct shale_monitor_place *shown = &now->monitors[shale_id_row(monitor->id)];
		const struct shale_subspace_place *target =
		    &now->subspaces[shale_id_row(shown->subspace)];
		if (monitor->connected) {
			CHECK((shown->subspace != 0) == (shown->workspace != 0));
			CHECK(shown->subspace == 0 ||
			      (target->visible && target->monitor == monitor->id));
		} else {
			CHECK(shown->subspace == 0 || target->monitor == 0);
		}
	}
	CHECK((now->focus_monitor != 0) == connected);
	const struct shale_monitor_place *last =
	    &now->monitors[shale_id_row(shale_monitor_find_newest(model))];
	/* A connected one can be blank. */
	CHECK(last->subspace == now->focus_subspace || (connected && last->workspace == 0));
	if (now->focus != 0) {
		CHECK(shale_window_find(model, now->focus) != NULL);
		CHECK(now->windows[shale_id_row(now->focus)].visible);
		CHECK(now->windows[shale_id_row(now->focus)].monitor == now->focus_monitor);
		CHECK(!now->windows[shale_id_row(now->focus)].covered || model->focus_covered);
		return;
	}
	shale_for_each(struct shale_window, window, &model->windows) {
		const struct shale_window_place *place = &now->windows[shale_id_row(window->id)];
		/* The windows beside an empty subspace that the user went to wait for the user. */
		CHECK(!place->visible || place->monitor != now->focus_monitor ||
		      (model->focus_empty && window->subspace != now->focus_subspace));
	}
}

/* The arrangement is what the tables give: a step that changes them calculates again. */
static void check_is_settled(const struct shale_model *model) {
	static struct shale_arrangement again;
	const struct shale_arrangement *now = &model->now;
	shale_arrangement_resolve(model, &again);
	CHECK(again.focus == now->focus && again.focus_monitor == now->focus_monitor);
	CHECK(again.focus_subspace == now->focus_subspace);
	CHECK(memcmp(again.monitors, now->monitors, now->monitor_count * sizeof(*now->monitors)) ==
	      0);
	CHECK(memcmp(again.subspaces, now->subspaces,
		     now->subspace_count * sizeof(*now->subspaces)) == 0);
	CHECK(memcmp(again.windows, now->windows, now->window_count * sizeof(*now->windows)) == 0);
	CHECK(memcmp(again.nodes, now->nodes, now->node_count * sizeof(*now->nodes)) == 0);
}

static void check_model(const struct shale_model *model) {
	check_is_settled(model);
	check_windows(model);
	check_places(model);
	check_tabs(model);
	check_subspaces(model);
	check_focus(model);
}

/* All that a user can see, and all that is stored, as one block to compare. */
struct picture {
	char *bytes;
	size_t size, capacity;
};

static void picture_add(struct picture *picture, const void *bytes, size_t size) {
	if (picture->size + size > picture->capacity) {
		picture->capacity = (picture->size + size) * 2;
		char *grown = realloc(picture->bytes, picture->capacity);
		CHECK(grown != NULL);
		picture->bytes = grown;
	}
	if (size > 0) {
		memcpy(picture->bytes + picture->size, bytes, size);
		picture->size += size;
	}
}

static void take_picture(const struct shale_model *model, struct picture *picture) {
	const struct shale_table *tables[] = {&model->monitors,	  &model->views,
					      &model->workspaces, &model->subspaces,
					      &model->windows,	  &model->nodes};
	const struct shale_arrangement *now = &model->now;
	picture->size = 0;
	for (size_t i = 0; i < sizeof(tables) / sizeof(tables[0]); i++) {
		picture_add(picture, tables[i]->rows, tables[i]->count * tables[i]->row_size);
	}
	picture_add(picture, now->monitors, now->monitor_count * sizeof(*now->monitors));
	picture_add(picture, now->subspaces, now->subspace_count * sizeof(*now->subspaces));
	picture_add(picture, now->windows, now->window_count * sizeof(*now->windows));
	picture_add(picture, now->nodes, now->node_count * sizeof(*now->nodes));
	const shale_id focus[] = {model->focus, now->focus, now->focus_monitor,
				  now->focus_subspace};
	picture_add(picture, focus, sizeof(focus));
	picture_add(picture, &model->primary, sizeof(model->primary));
}

static bool same_picture(const struct picture *a, const struct picture *b) {
	return a->size == b->size && memcmp(a->bytes, b->bytes, a->size) == 0;
}

static struct shale_display display_of(const struct shale_monitor *monitor) {
	return (struct shale_display){monitor->identity, monitor->connector, monitor->box,
				      monitor->area, monitor->external};
}

static void toggle_monitor(struct shale_model *model, shale_id id) {
	const struct shale_monitor *monitor = shale_monitor_find(model, id);
	if (monitor->connected) {
		CHECK(shale_monitor_disconnect(model, id));
	} else {
		CHECK(shale_monitor_connect(model, display_of(monitor)) == id);
	}
}

/* Unplug and replug in a random order, down to no monitor at all: nothing may differ after it. */
static void check_round_trip(struct shale_model *model) {
	static struct picture before, after;
	bool connected[MONITORS_MAX] = {false};
	take_picture(model, &before);
	shale_for_each(struct shale_monitor, monitor, &model->monitors) {
		connected[shale_id_row(monitor->id)] = monitor->connected;
	}
	for (int i = 0; i < 12; i++) {
		toggle_monitor(model, pick(&model->monitors));
		check_model(model);
	}
	shale_for_each(struct shale_monitor, monitor, &model->monitors) {
		if (monitor->connected) {
			toggle_monitor(model, monitor->id);
		}
	}
	check_model(model);
	for (int left = 200; left > 0; left--) {
		const struct shale_monitor *monitor =
		    shale_monitor_find(model, pick(&model->monitors));
		if (!monitor->connected && connected[shale_id_row(monitor->id)]) {
			toggle_monitor(model, monitor->id);
			check_model(model);
		}
	}
	shale_for_each(struct shale_monitor, monitor, &model->monitors) {
		if (monitor->connected != connected[shale_id_row(monitor->id)]) {
			toggle_monitor(model, monitor->id);
		}
	}
	take_picture(model, &after);
	CHECK(same_picture(&before, &after));
	round_trips++;
}

static void add_monitor(struct shale_model *model, const char *name, struct shale_box box) {
	struct shale_display display = {name, name, box, box, strcmp(name, "laptop") != 0};
	display.area.y += 30;
	display.area.height -= 30;
	CHECK(shale_monitor_set_key(model, shale_monitor_connect(model, display), name));
}

enum { LINES_MAX = 40 };

struct config {
	struct shale_workspace_line lines[LINES_MAX];
	uint32_t count;
};

static struct config config;
static bool reloaded;

static void add_line(const char *key, const char *first, const char *second, bool each) {
	static const char *const names[] = {"0", "1", "2", "3", "4", "5", "6", "7", "8", "9"};
	config.lines[config.count++] =
	    (struct shale_workspace_line){key, names[key[0] - '0'], {first, second}, each};
}

/* Two of five seeds have mostly rows or canvases over all monitors of the workspace. */
static bool is_span_seed(void) { return seed % 5 >= 3; }

/* From seed 2501 on some lines name monitors that never come. */
static bool is_absent_seed(void) { return seed > 2500; }

static enum shale_subspace_layout span_layout(void) {
	return seed % 5 == 4 ? SHALE_LAYOUT_COLUMNS : SHALE_LAYOUT_CANVAS;
}

/* The two real layouts: workspaces that span the monitors, and workspaces that divide them. */
static void setup(struct shale_model *model, bool laptop) {
	static char keys[10][4][4];
	shale_model_init(model);
	model->arrange = arrange;
	if (laptop) {
		add_monitor(model, "laptop", (struct shale_box){1280, 0, 1920, 1200});
		add_monitor(model, "primary", (struct shale_box){3200, 0, 3840, 2160});
		add_monitor(model, "secondary", (struct shale_box){7040, 0, 2560, 1440});
		add_monitor(model, "tv", (struct shale_box){-2560, 0, 3840, 2160});
	} else {
		add_monitor(model, "primary", (struct shale_box){0, 0, 2560, 1440});
		add_monitor(model, "secondary", (struct shale_box){2560, 0, 2560, 1440});
		add_monitor(model, "reference",
			    (struct shale_box){6000, 0, 1463, is_span_seed() ? 1440 : 914});
	}
	config.count = 0;
	for (int number = 0; number < 10; number++) {
		for (int i = 0; i < 4; i++) {
			snprintf(keys[number][i], sizeof(keys[0][0]), "%d.%d", number, i);
		}
		if (laptop) {
			add_line(keys[number][0], "laptop", NULL, false);
			add_line(keys[number][1], "laptop", NULL, true);
			add_line(keys[number][2], "tv", "laptop", false);
			continue;
		}
		bool all = number == 4 || number == 5 || number == 0;
		if (all && is_absent_seed()) {
			add_line(keys[number][0], "office-1", "any", false);
			add_line(keys[number][1], "office-2", "any", false);
			continue;
		}
		if (all || number <= 3) {
			add_line(keys[number][0], "primary", NULL, false);
		}
		if (all || number == 6) {
			add_line(keys[number][1], "secondary", "primary", false);
		}
		if (all || number >= 7) {
			add_line(keys[number][2], "reference", "primary", false);
		}
	}
	CHECK(shale_model_configure(model, config.lines, config.count));
	CHECK(shale_workspace_show(model, pick(&model->workspaces)));
	if (is_span_seed() && !laptop && below(4) > 0) { /* the first one that is on all monitors */
		shale_for_each(struct shale_workspace, workspace, &model->workspaces) {
			if (strcmp(workspace->name, "0") == 0) {
				shale_workspace_show(model, workspace->id);
			}
		}
	}
	shale_for_each(struct shale_subspace, subspace, &model->subspaces) {
		if (seed % 4 > 1) {
			shale_subspace_set_layout(model, subspace->id, SHALE_LAYOUT_CUSTOM,
						  functions[seed % 4 - 2]);
		}
		struct shale_subspace_settings settings = {.tabs = seed % 2 == 0};
		if (is_span_seed()) {
			settings.layout = span_layout();
			settings.spans = true;
		}
		shale_subspace_set_settings(model, subspace->id, settings);
	}
	shale_model_take_settings(model);
}

/* Every third seed stays on one workspace and mostly on a canvas, so that its steps meet. */
static bool is_canvas_seed(void) { return seed % 3 == 2; }

static enum shale_subspace_layout random_layout(void) {
	if (is_span_seed() && below(8) > 0) {
		return span_layout();
	}
	return is_canvas_seed() && below(4) > 0 ? SHALE_LAYOUT_CANVAS
						: (enum shale_subspace_layout)below(5);
}

static int window_count(const struct shale_model *model) {
	int count = 0;
	shale_for_each(struct shale_window, window, &model->windows) {
		count++;
	}
	return count;
}

static struct shale_box random_box(const struct shale_model *model) {
	const struct shale_monitor *monitor = shale_monitor_find(model, pick(&model->monitors));
	return (struct shale_box){monitor->area.x + below(4000) - 500, below(3000) - 500,
				  1 + below(5000), 1 + below(3000)};
}

static enum shale_window_state random_mode(void) {
	return below(2) ? SHALE_WINDOW_TILED : (enum shale_window_state)below(4);
}

static shale_id node_subspace(const struct shale_model *model, shale_id id) {
	const struct shale_node *node = shale_node_find(model, id);
	while (node != NULL && node->parent != 0) {
		node = shale_node_find(model, node->parent);
	}
	shale_for_each(struct shale_subspace, subspace, &model->subspaces) {
		if (node != NULL && subspace->root == node->id) {
			return subspace->id;
		}
	}
	return 0;
}

/* The answer changes nothing, and the window that then opens has that box. */
static void check_next_box(struct shale_model *model, shale_id subspace) {
	static struct picture before, after;
	struct shale_box box;
	take_picture(model, &before);
	bool tiled = shale_subspace_find_next_box(model, subspace, &box);
	take_picture(model, &after);
	CHECK(same_picture(&before, &after));
	shale_id id = shale_window_open(
	    model, (struct shale_opening){.subspace = subspace, .leaves_focus = true});
	CHECK((shale_window_find(model, id)->state == SHALE_WINDOW_TILED) == tiled);
	CHECK(!tiled || memcmp(&box, &model->now.windows[shale_id_row(id)].box, sizeof(box)) == 0);
	CHECK(shale_window_close(model, id));
}

/* As a reload, which gives them to all subspaces of the workspace. */
static void set_settings(struct shale_model *model, shale_id id,
			 struct shale_subspace_settings settings) {
	shale_id workspace = shale_subspace_find(model, id)->workspace;
	shale_for_each(struct shale_subspace, subspace, &model->subspaces) {
		if (subspace->id == id || (is_span_seed() && subspace->workspace == workspace)) {
			shale_subspace_set_settings(model, subspace->id, settings);
		}
	}
	shale_model_take_settings(model);
}

static void change_cell(struct shale_model *model) {
	shale_id node = pick(&model->nodes);
	shale_id subspace = pick(&model->subspaces);
	switch (below(12)) {
	case 8:
		CHECK(!shale_node_choose(model, node) ||
		      shale_subspace_find_chosen(model, node_subspace(model, node)).node == node);
		break;
	case 9:
		shale_node_set_ratio(model, node, below(101) / 100.0);
		break;
	case 10:
		set_settings(
		    model, subspace,
		    (struct shale_subspace_settings){.min_width = below(200),
						     .min_height = below(200),
						     .min_width_ratio = below(40) / 100.0,
						     .min_height_ratio = below(40) / 100.0,
						     .column_width = below(101) / 100.0,
						     .canvas_width = below(101) / 100.0,
						     .canvas_height = below(101) / 100.0,
						     .free_placement = below(2) == 0,
						     .row_inset = below(30) - 10,
						     .layout = random_layout(),
						     .custom_layout = "stack",
						     .spans = is_span_seed() || below(2) == 0,
						     .tabs = below(4) > 0,
						     .opens_beside_tabs = below(2) == 0});
		break;
	case 11:
		check_next_box(model, subspace);
		break;
	case 6:
		shale_node_preselect(model, node, (enum shale_direction)below(4),
				     below(101) / 100.0);
		break;
	case 7:
		shale_node_cancel_preselect(model, node);
		break;
	case 0:
		shale_subspace_insert_empty_cell(model, subspace, 0, below(2) == 0);
		break;
	case 1:
		shale_subspace_insert_empty_cell(model, subspace, node, below(2) == 0);
		break;
	case 2:
		shale_node_split_even(model, node, (enum shale_direction)below(4), below(5));
		break;
	case 3:
		shale_node_set_waiting(model, node, below(2) == 0);
		break;
	case 4:
		shale_node_swap(model, pick(&model->nodes), node);
		break;
	default:
		break;
	}
}

/* A reload of the same config may change nothing. Else some lines go, change or swap. */
static void reload(struct shale_model *model) {
	static struct picture before, after;
	static const char *const names[] = {"any",	 "primary", "secondary",
					    "reference", "laptop",  "tv"};
	take_picture(model, &before);
	CHECK(shale_model_configure(model, config.lines, config.count));
	take_picture(model, &after);
	CHECK(same_picture(&before, &after));
	if (below(3) > 0) {
		return;
	}
	struct config changed = {0};
	for (uint32_t i = 0; i < config.count; i++) {
		struct shale_workspace_line line = config.lines[i];
		if (below(8) == 0) {
			line.preferences[below(2)] = names[below(6)];
		}
		if (below(16) == 0) {
			line.each_external = !line.each_external;
		}
		uint32_t place = (uint32_t)below((int)++changed.count);
		changed.lines[changed.count - 1] = changed.lines[place];
		changed.lines[place] = line;
		if (below(4) > 0) { /* most lines stay in order */
			struct shale_workspace_line other = changed.lines[changed.count - 1];
			changed.lines[changed.count - 1] = changed.lines[place];
			changed.lines[place] = other;
		}
		if (below(12) == 0) {
			changed.count--;
		}
	}
	if (changed.count > 0) {
		reloaded = true;
		CHECK(shale_model_configure(model, changed.lines, changed.count));
	}
	if (below(2) == 0) {
		CHECK(shale_model_configure(model, config.lines, config.count));
	} else if (changed.count > 0) {
		config = changed;
	}
}

/* A monitor that shale never saw. */
static void add_unknown_monitor(struct shale_model *model) {
	static const char *const connectors[MONITORS_MAX] = {"P0", "P1", "P2", "P3",
							     "P4", "P5", "P6", "P7"};
	int count = 0;
	shale_for_each(struct shale_monitor, monitor, &model->monitors) {
		count++;
	}
	if (count < MONITORS_MAX) {
		struct shale_box box = {count * 10000, 0, 1000 + below(2000), 1000 + below(2000)};
		CHECK(shale_monitor_connect(model, (struct shale_display){connectors[count],
									  connectors[count], box,
									  box, below(2) == 0}));
	}
}

/* Another layout and back: each window is where it was. */
static void check_layout_and_back(struct shale_model *model, shale_id subspace,
				  enum shale_subspace_layout other) {
	enum shale_subspace_layout layout = shale_subspace_find(model, subspace)->layout;
	bool alike = true;
	shale_model_store_focus(model); /* a monitor can have come or gone since the last command */
	shale_for_each(struct shale_subspace, beside, &model->subspaces) {
		alike &= !shale_subspace_spans_to(model, subspace, beside->id) ||
			 (beside->layout == layout &&
			  strcmp(beside->custom_layout,
				 shale_subspace_find(model, subspace)->custom_layout) == 0);
	}
	struct shale_window_place was[WINDOWS_MAX * 2];
	uint32_t count = model->now.window_count;
	CHECK(count <= WINDOWS_MAX * 2);
	memcpy(was, model->now.windows, count * sizeof(was[0]));
	const char *custom_layout = shale_subspace_find(model, subspace)->custom_layout;
	custom_layout = custom_layout[0] != '\0' ? custom_layout : functions[0];
	bool changed = shale_subspace_set_layout(model, subspace, other, custom_layout);
	check_model(model);
	bool back = shale_subspace_set_layout(model, subspace, layout, custom_layout);
	if (!alike) {
		return; /* the others have this layout now too */
	}
	CHECK(back == changed);
	CHECK(memcmp(was, model->now.windows, count * sizeof(was[0])) == 0);
}

static struct shale_table copy_table(const struct shale_table *table) {
	struct shale_table copy = *table;
	if (table->count == 0) {
		return (struct shale_table){.row_size = table->row_size};
	}
	copy.capacity = table->count;
	copy.rows = shale_xcalloc(table->count, table->row_size);
	copy.generations = shale_xcalloc(table->count, sizeof(*copy.generations));
	memcpy(copy.rows, table->rows, table->count * table->row_size);
	memcpy(copy.generations, table->generations, table->count * sizeof(*copy.generations));
	return copy;
}

/* Each command starts with it. The first one after a monitor came can join canvases, and the second
 * one lets the view follow the focus again. */
static void start_commands(struct shale_model *model) {
	shale_model_store_focus(model);
	shale_model_store_focus(model);
}

/* The view goes so far that the window is at its corner. */
static void check_view_reaches(struct shale_model *model, shale_id id) {
	start_commands(model);
	const struct shale_window *window = shale_window_find(model, id);
	const struct shale_span_place span =
	    model->now.subspaces[shale_id_row(window->subspace)].span;
	const struct shale_node_place at = model->now.nodes[shale_id_row(window->node)];
	shale_for_each(struct shale_subspace, subspace, &model->subspaces) {
		const struct shale_subspace_place *place =
		    &model->now.subspaces[shale_id_row(subspace->id)];
		const struct shale_monitor_place *shown =
		    &model->now.monitors[shale_id_row(place->monitor)];
		if (place->span.lead != span.lead || !place->visible || !place->span.visible ||
		    shown->cover != 0 || shown->filled) {
			continue;
		}
		if (at.along != 0 || at.content.y != span.view.y) {
			CHECK(shale_subspace_move_view(model, subspace->id, at.along,
						       at.content.y - span.view.y));
		}
		const struct shale_node_place *now = &model->now.nodes[shale_id_row(window->node)];
		CHECK(now->in_view && now->along == 0 && now->content.y == span.view.y);
		reached++;
		break;
	}
}

/* No window of a canvas lies where the user cannot go: the focus and the view get to each one. */
static void check_reachable(const struct shale_model *model) {
	struct shale_model copy = *model;
	copy.monitors = copy_table(&model->monitors);
	copy.views = copy_table(&model->views);
	copy.workspaces = copy_table(&model->workspaces);
	copy.subspaces = copy_table(&model->subspaces);
	copy.windows = copy_table(&model->windows);
	copy.nodes = copy_table(&model->nodes);
	copy.rules = NULL;
	copy.rule_count = 0;
	copy.now = (struct shale_arrangement){0};
	shale_model_resolve(&copy);
	shale_for_each(struct shale_window, window, &copy.windows) {
		const struct shale_subspace *subspace =
		    shale_subspace_find(&copy, window->subspace);
		if (subspace == NULL || subspace->layout != SHALE_LAYOUT_CANVAS ||
		    !shale_window_is_tiled(window) || window->minimized ||
		    !copy.now.subspaces[shale_id_row(subspace->id)].span.visible) {
			continue;
		}
		check_view_reaches(&copy, window->id);
		CHECK(shale_window_focus(&copy, window->id) && copy.now.focus == window->id);
		const shale_id lead = copy.now.subspaces[shale_id_row(subspace->id)].span.lead;
		check_canvas(&copy,
			     shale_subspace_find(&copy, lead)); /* it is whole on a monitor */
	}
	shale_model_finish(&copy);
}

/* A row that is wider than its subspace stands still for a window that opens without the focus. The
 * edges are rounded. */
static void check_open_behind(struct shale_model *model, shale_id window) {
	shale_model_store_focus(model); /* a monitor can have come or gone since the last command */
	const struct shale_window *newest = shale_window_find(model, window);
	const struct shale_subspace *subspace = shale_subspace_find(model, newest->subspace);
	if (subspace == NULL || subspace->layout != SHALE_LAYOUT_COLUMNS || newest->node == 0 ||
	    newest->minimized || newest->node != subspace->pan.cell ||
	    newest !=
		shale_span_newest(model, &model->now,
				  model->now.subspaces[shale_id_row(subspace->id)].span.lead) ||
	    shale_node_find(model, newest->node)->preselected ||
	    model->now.subspaces[shale_id_row(subspace->id)].span.all.width <
		model->now.subspaces[shale_id_row(subspace->id)].span.view.width + 20) {
		return;
	}
	int was = model->now.nodes[shale_id_row(newest->node)].box.x;
	if (!model->now.nodes[shale_id_row(newest->node)].in_view) {
		return; /* after an unplug: what is in view stands still, and that is another one */
	}
	shale_id id = shale_window_open(
	    model, (struct shale_opening){.subspace = subspace->id, .leaves_focus = true});
	newest = shale_window_find(model, window);
	CHECK(abs(model->now.nodes[shale_id_row(newest->node)].box.x - was) <= 1);
	CHECK(shale_window_close(model, id));
}

/* Where a window is for the user who looks at one monitor. It can belong to the next one now. */
static int x_seen_from(const struct shale_model *model, const struct shale_window *window,
		       shale_id monitor) {
	const struct shale_window_place *place = &model->now.windows[shale_id_row(window->id)];
	if (place->monitor == monitor) {
		return place->box.x;
	}
	struct shale_span span = shale_span_find(
	    model, &model->now, model->now.subspaces[shale_id_row(window->subspace)].span.lead);
	const struct shale_span_part *of = shale_span_find_part(&span, place->monitor);
	const struct shale_span_part *from = shale_span_find_part(&span, monitor);
	const int x = of != NULL && from != NULL
			  ? place->box.x - of->view.x + of->from - from->from + from->view.x
			  : INT_MAX;
	shale_span_finish(&span);
	return x;
}

/* Where the part on this monitor begins. */
static int left_of_part(const struct shale_model *model, const struct shale_span_place *place,
			shale_id monitor) {
	struct shale_span span = shale_span_find(model, &model->now, place->lead);
	const struct shale_span_part *part = shale_span_find_part(&span, monitor);
	const int left = part != NULL ? part->view.x : INT_MAX;
	shale_span_finish(&span);
	return left;
}

static bool has_guest(const struct shale_model *model, shale_id lead) {
	shale_for_each(struct shale_subspace, subspace, &model->subspaces) {
		const struct shale_subspace_place *place =
		    &model->now.subspaces[shale_id_row(subspace->id)];
		if (place->span.lead == lead && place->monitor != 0 &&
		    place->monitor != shale_subspace_find_home(model, subspace->id)) {
			return true;
		}
	}
	return false;
}

static bool has_only(const struct shale_model *model, const struct shale_span *span) {
	shale_id workspace = shale_subspace_find(model, span->members[0])->workspace;
	int count = 0;
	shale_for_each(struct shale_subspace, subspace, &model->subspaces) {
		count += subspace->workspace == workspace;
	}
	return count == span->member_count;
}

/* One monitor of a row goes and comes back: on the one with the newest window nothing moves. */
static void check_part_away(struct shale_model *model, shale_id subspace) {
	const struct shale_subspace_place *place = &model->now.subspaces[shale_id_row(subspace)];
	if (!place->visible || !shale_subspace_is_joined(model, &model->now, subspace)) {
		return;
	}
	struct shale_window_place was[WINDOWS_MAX * 2];
	uint32_t count = model->now.window_count;
	struct shale_span span = shale_span_find(model, &model->now, place->span.lead);
	const struct shale_window *newest = shale_span_newest(model, &model->now, place->span.lead);
	const bool canvas = shale_subspace_find(model, subspace)->layout == SHALE_LAYOUT_CANVAS;
	const struct shale_node *front = newest == NULL ? NULL
					 : canvas	? shale_node_find(model, newest->node)
						  : shale_node_find_column(model, newest->node);
	shale_id away = place->monitor;
	shale_id stays = front != NULL ? model->now.nodes[shale_id_row(front->id)].monitor : 0;
	const shale_id workspace = shale_subspace_find(model, subspace)->workspace;
	bool runs = has_only(model, &span) && span.part_count > 1 && stays != 0 && stays != away &&
		    model->now.nodes[shale_id_row(front->id)].in_view && count <= WINDOWS_MAX * 2;
	const int unit = span.unit, height = span.height;
	shale_span_finish(&span);
	if (!runs) {
		return;
	}
	const bool guest = has_guest(model, place->span.lead);
	const int left = left_of_part(model, &place->span, stays);
	parts_away++;
	memcpy(was, model->now.windows, count * sizeof(was[0]));
	for (int back = 0; back < 2; back++) {
		if (back == 0) {
			CHECK(shale_monitor_disconnect(model, away));
		} else {
			const struct shale_monitor *monitor = shale_monitor_find(model, away);
			CHECK(shale_monitor_connect(model, display_of(monitor)) == away);
		}
		check_model(model);
		/* The other one can go back to the workspace that it had without this one, and the
		 * widths are for the narrowest monitor, which a guest can be on. The height is what
		 * their gaps leave to all of them, and a guest can bring another one on the left.
		 */
		const struct shale_span_place *now_span =
		    &model->now.subspaces[shale_id_row(subspace)].span;
		if (model->now.monitors[shale_id_row(stays)].workspace != workspace ||
		    now_span->view.height != height ||
		    left_of_part(model, now_span, stays) != left ||
		    (now_span->unit != unit && (guest || has_guest(model, now_span->lead)))) {
			continue;
		}
		shale_for_each(struct shale_window, window, &model->windows) {
			const struct shale_window_place *now =
			    &model->now.windows[shale_id_row(window->id)];
			const struct shale_window_place *then = &was[shale_id_row(window->id)];
			/* One that fills a monitor goes back to that one, and when its own goes it
			 * fills this one. A newer fullscreen one that comes here ends a fill. */
			const bool returns =
			    (window->fullscreen != 0 || window->maximized != 0) &&
			    (window->filled_monitor != stays ||
			     (window->maximized != 0 &&
			      model->now.monitors[shale_id_row(stays)].cover != 0));
			if (then->visible && then->monitor == stays && window->node != 0 &&
			    !returns && !now->behind) {
				struct shale_box box = now->box;
				box.x = x_seen_from(model, window, stays);
				CHECK(now->visible && memcmp(&box, &then->box, sizeof(box)) == 0);
			}
		}
	}
}

/* On a canvas a new window moves no other one. */
static void check_open_on_canvas(struct shale_model *model, shale_id subspace) {
	static struct shale_spot was[WINDOWS_MAX * 2];
	shale_model_store_focus(model); /* it can join canvases */
	/* Without a monitor there is no focus to store, and the open joins them. */
	if (shale_subspace_find(model, subspace)->layout != SHALE_LAYOUT_CANVAS ||
	    model->now.focus_monitor == 0) {
		return;
	}
	shale_for_each(struct shale_window, window, &model->windows) {
		was[shale_id_row(window->id)] = window->spot;
	}
	shale_id id = shale_window_open(
	    model, (struct shale_opening){.subspace = subspace, .leaves_focus = below(2) == 0});
	shale_for_each(struct shale_window, window, &model->windows) {
		const struct shale_spot now = window->spot, before = was[shale_id_row(window->id)];
		CHECK(window->id == id ||
		      (now.x == before.x && now.y == before.y && now.width == before.width &&
		       now.height == before.height));
	}
	CHECK(shale_window_find(model, id)->state == SHALE_WINDOW_TILED);
	check_model(model);
	CHECK(shale_window_close(model, id));
}

/* It goes as far as the limit says, which the fingers of a swipe stop at before. */
static void check_move_view(struct shale_model *model, shale_id subspace) {
	start_commands(model);
	const struct shale_subspace_place before = model->now.subspaces[shale_id_row(subspace)];
	int right = below(3000) - 1500, down = below(3000) - 1500;
	int limit_right = right, limit_down = down;
	shale_subspace_limit_view(model, subspace, &limit_right, &limit_down);
	bool moved = shale_subspace_move_view(model, subspace, right, down);
	const struct shale_subspace_place now = model->now.subspaces[shale_id_row(subspace)];
	CHECK(!moved || (before.origin_x - now.origin_x == limit_right &&
			 before.origin_y - now.origin_y == limit_down));
}

/* The user moves a window or the view of a canvas. */
static void change_canvas(struct shale_model *model, shale_id window) {
	enum shale_direction side = (enum shale_direction)below(4);
	shale_id subspace = shale_window_find(model, window)->subspace;
	if (subspace == 0) {
		return;
	}
	switch (below(7)) {
	case 0:
	case 1:
		check_move_view(model, subspace);
		break;
	case 2:
		shale_window_move_side(model, window, side, below(1200) - 500);
		break;
	case 3:
		check_open_on_canvas(model, subspace);
		check_part_away(model, subspace);
		break;
	case 4:
		shale_window_shift(model, window, below(800) - 400, below(800) - 400);
		break;
	case 5:
		shale_window_place(model, window, random_box(model));
		break;
	default:
		shale_window_drop(model, window, below(3) ? subspace : pick(&model->subspaces),
				  random_box(model));
		break;
	}
}

/* The edge goes where the pointer is, or stops at the smallest window, also in a layout of a
 * function. Only that layout has the same edge for more than two windows. */
static void move_edge(struct shale_model *model, shale_id window, enum shale_direction side) {
	bool top_bottom = side == SHALE_NORTH || side == SHALE_SOUTH;
	shale_id subspace = shale_window_find(model, window)->subspace;
	shale_id edge = shale_node_find_edge(model, window, side, 0);
	int delta = below(800) - 400;
	bool by_function = model->now.subspaces[shale_id_row(subspace)].arranged;
	int was = edge != 0 ? shale_node_edge(model, edge, top_bottom) : 0;
	CHECK(!shale_node_move_edge(model, edge, !top_bottom, delta) || by_function);
	bool moves = shale_node_move_edge(model, edge, top_bottom, delta);
	CHECK(edge != 0 || !moves);
	if (edge != 0 && by_function) {
		int moved = shale_node_edge(model, edge, top_bottom) - was;
		CHECK(model->now.subspaces[shale_id_row(subspace)].arranged);
		/* A share is of whole pixels, so half of one grows with a small window. */
		CHECK((moved != 0) == moves && abs(moved) <= abs(delta) * 3 / 2 + 1);
		CHECK(!moves || (moved > 0) == (delta > 0));
		edges_moved += moves;
	}
}

/* Another size moves a row, but no fullscreen window to another monitor. */
static void check_covers_stay(const struct shale_model *model, const shale_id *monitors) {
	shale_for_each(struct shale_window, window, &model->windows) {
		CHECK(window->fullscreen == 0 ||
		      model->now.windows[shale_id_row(window->id)].monitor ==
			  monitors[shale_id_row(window->id)]);
	}
}

static void change_size(struct shale_model *model, shale_id window) {
	start_commands(model); /* two canvases can join, and a fullscreen window goes back */
	shale_id monitors[WINDOWS_MAX + 1] = {0};
	shale_for_each(struct shale_window, other, &model->windows) {
		CHECK(shale_id_row(other->id) <= WINDOWS_MAX);
		monitors[shale_id_row(other->id)] =
		    model->now.windows[shale_id_row(other->id)].monitor;
	}
	if (below(2) == 0) {
		shale_node_set_column_width(model, window, below(101) / 100.0);
	} else {
		for (int side = 0; side < 4; side++) {
			move_edge(model, window, (enum shale_direction)side);
		}
	}
	check_covers_stay(model, monitors);
}

/* The same while its own monitor is away, so that it covers another one. */
static void check_cover_away(struct shale_model *model, shale_id window) {
	const struct shale_window *full = shale_window_find(model, window);
	const struct shale_window_place *place = &model->now.windows[shale_id_row(window)];
	const shale_id away = place->monitor;
	if (!place->visible || full->node == 0 ||
	    !shale_subspace_is_joined(model, &model->now, full->subspace) ||
	    !shale_window_set_fullscreen(model, window, true)) {
		return;
	}
	toggle_monitor(model, away);
	for (int i = 0; i < 16; i++) {
		change_size(model, pick(&model->windows));
		check_model(model);
	}
	toggle_monitor(model, away);
	CHECK(model->now.windows[shale_id_row(window)].monitor == away);
	covers_away++;
}

/* On and off for the window with the focus: each cell, spot and window is where it was. */
static void check_maximize_and_back(struct shale_model *model) {
	shale_model_store_focus(model); /* a row can move when the first command stores it */
	shale_model_update(model);
	const struct shale_window *focus = shale_window_find(model, model->now.focus);
	if (focus == NULL || focus->state == SHALE_WINDOW_SCRATCHPAD || focus->maximized != 0 ||
	    focus->snapped) { /* maximize ends the half */
		return;
	}
	shale_for_each(struct shale_window, other, &model->windows) {
		if (model->now.windows[shale_id_row(other->id)].behind) {
			return; /* the first step ends another one */
		}
	}
	struct shale_window_place windows[WINDOWS_MAX + 1];
	shale_for_each(struct shale_window, other, &model->windows) {
		windows[shale_id_row(other->id)] = model->now.windows[shale_id_row(other->id)];
	}
	shale_id id = focus->id;
	CHECK(shale_window_set_maximized(model, id, true));
	check_model(model);
	CHECK(model->now.focus == id);
	shale_for_each(struct shale_window, other, &model->windows) {
		const struct shale_box *box = &model->now.windows[shale_id_row(other->id)].box;
		CHECK(other->id == id ||
		      memcmp(box, &windows[shale_id_row(other->id)].box, sizeof(*box)) == 0);
	}
	CHECK(shale_window_set_maximized(model, id, false));
	shale_for_each(struct shale_window, other, &model->windows) {
		const struct shale_window_place *place =
		    &model->now.windows[shale_id_row(other->id)];
		const struct shale_window_place *was = &windows[shale_id_row(other->id)];
		CHECK(memcmp(&place->box, &was->box, sizeof(place->box)) == 0);
		CHECK(place->visible == was->visible && place->monitor == was->monitor);
	}
	CHECK(model->now.focus == id);
	maximized_and_back++;
}

static void change_subspace(struct shale_model *model, shale_id window) {
	const struct shale_subspace *subspace =
	    shale_subspace_find(model, shale_window_find(model, window)->subspace);
	if (subspace == NULL) {
		return;
	}
	switch (below(12)) {
	case 6:
	case 7:
		shale_subspace_set_layout(model, subspace->id, random_layout(),
					  functions[below(2)]);
		break;
	case 8:
		check_layout_and_back(model, subspace->id, random_layout());
		break;
	case 9:
		check_open_behind(model, window);
		break;
	case 10:
		change_size(model, window);
		break;
	case 11:
		check_cover_away(model, window);
		break;
	case 1:
		shale_node_flip(model, subspace->root,
				below(2) ? SHALE_TOP_BOTTOM : SHALE_LEFT_RIGHT);
		break;
	case 2:
		shale_node_equalize(model, subspace->root);
		break;
	case 3:
		shale_node_balance(model, subspace->root);
		break;
	case 4:
		shale_subspace_rotate_windows(model, subspace->id, below(2) == 0);
		break;
	case 5:
		shale_subspace_focus(model, pick(&model->subspaces));
		break;
	default:
		shale_subspace_swap(model, subspace->id, pick(&model->subspaces));
		break;
	}
}

/* Into the cell of another window, or to another place in its own row. */
static void change_tabs(struct shale_model *model, shale_id id) {
	static struct picture before, after;
	const shale_id target = pick(&model->windows);
	const int place = below(5) - 1;
	take_picture(model, &before);
	if (!shale_window_move_to_tabs(model, id, target, place)) {
		take_picture(model, &after);
		CHECK(same_picture(&before, &after));
		return;
	}
	const struct shale_window *window = shale_window_find(model, id);
	CHECK(window->node == shale_window_find(model, target)->node);
	tabs_joined++;
	int at = 0;
	shale_id tab = shale_node_next_tab(model, window->node, 0, true);
	for (; !window->minimized && tab != id; at++) {
		CHECK(tab != 0);
		tab = shale_node_next_tab(model, window->node, tab, true);
	}
	CHECK(window->minimized || place < 0 || at == place ||
	      (at < place && shale_node_next_tab(model, window->node, id, true) == 0));
}

static void change_window(struct shale_model *model, shale_id window) {
	enum shale_direction direction = (enum shale_direction)below(4);
	switch (below(19)) {
	case 16:
	case 17:
	case 18:
		change_tabs(model, window);
		break;
	case 13:
		shale_window_set_parent(model, window, below(2) ? pick(&model->windows) : 0);
		break;
	case 14:
		if (below(4) == 0) {
			check_maximize_and_back(model);
		} else {
			shale_window_set_maximized(model, window, below(3) != 0);
		}
		break;
	case 15:
		shale_window_set_minimized(model, window, below(2) == 0);
		break;
	case 10:
	case 11:
		shale_window_set_fullscreen(model, window, below(2) == 0);
		break;
	case 12:
		if (below(2) == 0) {
			shale_window_set_snapped(model, window, below(3) != 0, direction);
			break;
		}
		shale_window_set_sticky(model, window, below(2) == 0);
		break;
	case 0:
		if (!shale_window_leave_scratchpad(model, window, pick(&model->subspaces))) {
			shale_window_move_to_subspace(model, window, pick(&model->subspaces));
		}
		break;
	case 1:
		shale_window_move_beside(model, window, pick(&model->windows), direction);
		break;
	case 2:
	case 3:
		shale_window_move_toward(model, window, direction);
		break;
	case 4:
		shale_node_swap(model, window, pick(&model->windows));
		break;
	case 5:
	case 6:
		change_size(model, window);
		break;
	case 7:
		shale_window_move_next_to(model, window, pick(&model->nodes));
		break;
	case 8:
		shale_window_set_state(model, window, random_mode());
		break;
	case 9:
		shale_window_set_size(model, window, 1 + below(3000), 1 + below(2000));
		break;
	default:
		shale_window_set_box(model, window, random_box(model));
		break;
	}
}

/* The user gives a monitor another scale. True: two canvases became one. */
static bool set_height(struct shale_model *model, const struct shale_monitor *monitor, int height) {
	struct shale_display display = display_of(monitor);
	display.area.height += height - display.box.height; /* its bar stays */
	display.box.height = height;
	CHECK(shale_monitor_connect(model, display) == monitor->id);
	const bool joined = shale_model_take_monitors(model);
	canvases_joined += joined;
	check_model(model);
	return joined;
}

/* The scale and back moves nothing. With a command in between the canvases can part, and become one
 * with the scale: no window waits for the next command. */
static void check_scale_and_back(struct shale_model *model, const struct shale_monitor *monitor) {
	static struct picture before, after;
	if (!monitor->connected) {
		return;
	}
	const int height = monitor->box.height;
	shale_model_update(model);
	take_picture(model, &before);
	const bool joined = set_height(model, monitor, below(2) == 0 ? 600 : height * 4 / 5);
	if (!joined && below(2) == 0) {
		CHECK(!set_height(model, monitor, height));
		take_picture(model, &after);
		CHECK(same_picture(&before, &after));
		return;
	}
	shale_model_update(model);
	set_height(model, monitor, height);
	struct shale_window_place windows[WINDOWS_MAX + 1];
	memcpy(windows, model->now.windows, model->now.window_count * sizeof(windows[0]));
	shale_model_update(model);
	shale_for_each(struct shale_window, window, &model->windows) {
		const uint32_t row = shale_id_row(window->id);
		const struct shale_subspace *subspace =
		    shale_subspace_find(model, window->subspace);
		CHECK(subspace == NULL || subspace->layout != SHALE_LAYOUT_CANVAS ||
		      memcmp(&windows[row], &model->now.windows[row], sizeof(windows[0])) == 0);
	}
}

/* Returns the change that the step makes to the number of windows. */
static int random_step(struct shale_model *model) {
	shale_id window = pick(&model->windows);
	int action = below(22);
	if (window == 0 || (action < 4 && window_count(model) < WINDOWS_MAX)) {
		shale_id subspace = is_canvas_seed() || below(4) ? 0 : pick(&model->subspaces);
		shale_id parent = below(4) ? 0 : window;
		CHECK(shale_window_open(model,
					(struct shale_opening){subspace, parent, random_mode(),
							       below(8) == 0, below(8) == 0}) != 0);
		return 1;
	}
	if (action < 5) {
		CHECK(shale_window_close(model, window));
		CHECK(shale_window_find(model, window) == NULL);
		CHECK(!shale_window_close(model, window));
		return -1;
	}
	if (action < 7) {
		if (!is_canvas_seed() || below(20) == 0) {
			shale_workspace_show(model, pick(&model->workspaces));
		}
	} else if (action == 7) {
		/* Any window that a connected monitor can show, also a hidden one. */
		if (model->now.windows[shale_id_row(window)].monitor != 0) {
			CHECK((below(2) ? shale_window_focus
					: shale_window_focus_in_place)(model, window) &&
			      model->now.focus == window);
		}
	} else if (action == 8) {
		shale_model_store_focus(
		    model); /* a monitor can have come or gone since the last command */
		shale_id monitor = pick(&model->monitors);
		uint32_t row = shale_id_row(monitor);
		bool other = monitor != 0 && monitor != model->now.focus_monitor;
		shale_id next = other ? model->now.monitors[row].next_focus : 0;
		if (shale_monitor_focus(model, monitor) && other) {
			CHECK(model->now.focus == next);
		}
		if (below(8) == 0) {
			shale_monitor_set_primary(model, pick(&model->monitors));
		}
	} else if (action < 12) {
		change_window(model, window);
	} else if (action == 12) {
		change_subspace(model, window);
	} else if (action < 15) {
		toggle_monitor(model, pick(&model->monitors));
	} else if (action < 17) {
		change_cell(model);
	} else if (action == 17) {
		if (below(100) == 0) {
			add_unknown_monitor(model);
		}
		reload(model);
	} else if (action < 20) {
		change_canvas(model, window);
	} else if (action == 20) {
		check_scale_and_back(model, shale_monitor_find(model, pick(&model->monitors)));
	} else {
		check_round_trip(model);
	}
	return 0;
}

/* What the unplugged monitors showed. */
static size_t unplugged_views(const struct shale_model *model,
			      struct shale_shown_workspace *views) {
	size_t count = 0;
	shale_for_each(struct shale_shown_workspace, view, &model->views) {
		if (!shale_monitor_find(model, view->monitor)->connected) {
			views[count++] = *view;
		}
	}
	return count;
}

static unsigned connected_monitors(const struct shale_model *model) {
	unsigned connected = 0;
	shale_for_each(struct shale_monitor, monitor, &model->monitors) {
		connected |= (unsigned)monitor->connected << shale_id_row(monitor->id);
	}
	return connected;
}

static void run_seed(void) {
	struct shale_model model;
	struct shale_shown_workspace before[MONITORS_MAX * 10], after[MONITORS_MAX * 10];
	random_state = 0x9E3779B97F4A7C15u * (seed + 1);
	setup(&model, seed % 2 == 1);
	int windows = 0;
	for (step = 0; step < STEPS_PER_SEED; step++) {
		size_t count = unplugged_views(&model, before);
		unsigned connected = connected_monitors(&model);
		reloaded = false;
		windows += random_step(&model);
		CHECK(window_count(&model) == windows);
		check_model(&model);
		if (connected_monitors(&model) != connected || step % 32 == 0) {
			check_reachable(&model);
		}
		if (connected_monitors(&model) == connected && !reloaded) {
			/* No step changes the memory of a monitor that is away. */
			CHECK(unplugged_views(&model, after) == count);
			CHECK(memcmp(before, after, count * sizeof(before[0])) == 0);
		}
	}
	shale_model_finish(&model);
}

static void measure(void) {
	enum { ROUNDS = 20000, WINDOWS = 200 };
	struct shale_model model;
	struct timespec start, end;
	random_state = 1;
	setup(&model, true);
	for (int i = 0; i < WINDOWS; i++) {
		shale_window_open(&model,
				  (struct shale_opening){.subspace = pick(&model.subspaces)});
	}
	clock_gettime(CLOCK_MONOTONIC, &start);
	for (int i = 0; i < ROUNDS; i++) {
		shale_model_update(&model);
	}
	clock_gettime(CLOCK_MONOTONIC, &end);
	double elapsed =
	    (double)(end.tv_sec - start.tv_sec) * 1e6 + (double)(end.tv_nsec - start.tv_nsec) / 1e3;
	printf("%.2f us for one calculation: 4 monitors, 40 subspaces, %d windows\n",
	       elapsed / ROUNDS, window_count(&model));
	shale_model_finish(&model);
}

int main(int argc, char **argv) {
	setvbuf(stdout, NULL, _IOLBF, 0);
	if (argc > 1 && strcmp(argv[1], "time") == 0) {
		measure();
		return 0;
	}
	long steps = argc > 1 ? strtol(argv[1], NULL, 10) : 40000;
	seed = argc > 2 ? (unsigned)strtoul(argv[2], NULL, 10) : 1;
	long done = 0;
	while (done < steps) {
		run_seed();
		done += STEPS_PER_SEED;
		seed++;
		if (done % 100000 == 0) {
			printf("%ld/%ld steps\n", done, steps);
		}
	}
	printf("ok: %ld steps, %ld unplug and replug round trips, %ld shared monitors, %ld parked "
	       "windows, %ld empty cells, %ld of them with a preselection, %ld times only unlisted "
	       "monitors, %ld subspaces opened on one, a split of %d, %ld rows wider than the "
	       "subspace, %ld columns cut at its side, %ld answers of a layout function and %ld "
	       "without one, %ld edges moved there, %ld windows on a canvas, %ld views that rest, "
	       "%ld of them without a window, %ld columns in a row over several monitors, %ld at "
	       "the edge of one, %ld times one of them went, %ld with a fullscreen window, %ld "
	       "windows on a canvas over several monitors, "
	       "%ld that the view went to, %ld maximized windows, %ld of them went back at once, "
	       "%ld snapped windows, %ld windows went to tabs, %ld times one was hidden, "
	       "%ld times a scale made one canvas of two\n",
	       done, round_trips, shared_monitors, parked_windows, empty_cells,
	       preselected_empty_cells, unlisted_only, guests, most_children, wide_rows,
	       cut_columns, arranged, refused, edges_moved, canvas_windows, resting_views,
	       empty_views, spanned_columns, bezel_columns, parts_away, covers_away, canvas_joined,
	       reached, maximized_windows, maximized_and_back, snapped_windows, tabs_joined,
	       hidden_tabs, canvases_joined);
	return 0;
}
