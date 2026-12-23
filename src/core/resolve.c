// SPDX-License-Identifier: BSD-2-Clause
/* The one calculation of where everything is. It reads the model and writes the arrangement. */
#include <math.h>
#include <stdlib.h>
#include <string.h>

#include "internal.h"
#include "base/log.h"

/* A parked section is laid out as on this screen, so that commands on it have boxes to work with.
 */
static const struct shale_box PARKED_AREA = {0, 0, 1920, 1080};

static void *clear_places(void *places, uint32_t count, size_t size) {
	places = shale_xrealloc(places, (count + 1) * size);
	memset(places, 0, (count + 1) * size);
	return places;
}

static void clear_arrangement(const struct shale_model *model, struct shale_arrangement *result) {
	result->screen_count = model->screens.count;
	result->section_count = model->sections.count;
	result->window_count = model->windows.count;
	result->node_count = model->nodes.count;
	result->screens =
	    clear_places(result->screens, result->screen_count, sizeof(*result->screens));
	result->sections =
	    clear_places(result->sections, result->section_count, sizeof(*result->sections));
	result->windows =
	    clear_places(result->windows, result->window_count, sizeof(*result->windows));
	result->nodes = clear_places(result->nodes, result->node_count, sizeof(*result->nodes));
	result->focus = result->focus_screen = result->focus_section = 0;
}

void shale_arrangement_finish(struct shale_arrangement *arrangement) {
	free(arrangement->screens);
	free(arrangement->sections);
	free(arrangement->windows);
	free(arrangement->nodes);
	*arrangement = (struct shale_arrangement){0};
}

/* For "any": the primary screen, or the first connected one. Neither changes with the focus. */
static shale_id place_anywhere(const struct shale_model *model,
			       const struct shale_section *section) {
	if (shale_section_is_unopened(section)) {
		return 0;
	}
	const struct shale_screen *primary = shale_screen_find(model, model->primary);
	if (primary != NULL && primary->connected) {
		return primary->id;
	}
	shale_for_each(struct shale_screen, screen, &model->screens) {
		if (screen->connected) {
			return screen->id;
		}
	}
	return 0;
}

static shale_id place_by_name(const struct shale_model *model, const char *name) {
	shale_for_each(struct shale_screen, screen, &model->screens) {
		if (screen->connected && strcmp(screen->name, name) == 0) {
			return screen->id;
		}
	}
	return 0;
}

/* 1. Each section goes to the screen where the user opened it, or to the first connected screen on
 * its list. False: no line put it on a screen. */
static bool place_section(const struct shale_model *model, const struct shale_section *section,
			  struct shale_section_place *place) {
	const struct shale_screen *opened = shale_screen_find(model, section->last_screen);
	const struct shale_screen *own = shale_screen_find(model, section->own_screen);
	if (opened != NULL && opened->connected) {
		place->screen = opened->id;
		return shale_section_is_any(section);
	}
	if (own != NULL && own->connected) {
		place->screen = own->id;
		return true;
	}
	for (int i = 0; i < section->preference_count && place->screen == 0; i++) {
		const char *name = section->preferences[i];
		place->preference = i + (own != NULL);
		if (strcmp(name, "any") == 0) {
			place->screen = place_anywhere(model, section);
			place->preference += place->screen != 0;
		} else {
			place->screen = place_by_name(model, name);
		}
	}
	return place->screen != 0;
}

static void place_sections(const struct shale_model *model, struct shale_arrangement *result) {
	bool placed = false;
	shale_for_each(struct shale_section, section, &model->sections) {
		placed |=
		    place_section(model, section, &result->sections[shale_id_row(section->id)]);
	}
	/* No line has a connected screen: all act as if they end with "any". */
	shale_for_each(struct shale_section, section, &model->sections) {
		struct shale_section_place *place = &result->sections[shale_id_row(section->id)];
		if (!placed && place->screen == 0) {
			place->screen = place_anywhere(model, section);
			place->preference++;
		}
	}
}

/* 2. Each screen shows the newest workspace that has a section on it. When none was opened there,
 * it is the first one that is at home, and a guest only without such a one. */
static shale_id shown_workspace(const struct shale_model *model,
				const struct shale_arrangement *result, shale_id screen) {
	shale_id shown = 0;
	uint64_t newest = 0;
	uint32_t first = 0;
	int preference = 0;
	shale_for_each(struct shale_section, section, &model->sections) {
		const struct shale_section_place *place =
		    &result->sections[shale_id_row(section->id)];
		if (place->screen != screen) {
			continue;
		}
		if (newest == 0 && (shown == 0 || place->preference < preference ||
				    (place->preference == preference && section->order < first))) {
			shown = section->workspace;
			first = section->order;
			preference = place->preference;
		}
		shale_for_each(struct shale_view, view, &model->views) {
			if (view->screen == screen && view->workspace == section->workspace &&
			    view->shown > newest) {
				shown = view->workspace;
				newest = view->shown;
			}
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
		count = count_cells(model, result, node->child[0]) +
			count_cells(model, result, node->child[1]);
	}
	result->nodes[shale_id_row(id)].cells = count;
	return count;
}

/* 3. The sections of one workspace share the screen along its longer side. One without a tiled
 * window takes no space while another one has some. */
static void share_screen(const struct shale_model *model, struct shale_arrangement *result,
			 const struct shale_section *section, const bool *used) {
	struct shale_section_place *place = &result->sections[shale_id_row(section->id)];
	place->takes_space = true;
	place->area = PARKED_AREA;
	if (place->screen == 0) {
		return;
	}
	place->area = shale_screen_find(model, place->screen)->area;
	int index = 0, count = 0;
	shale_for_each(struct shale_section, other, &model->sections) {
		uint32_t row = shale_id_row(other->id);
		if (used[row] && other->workspace == section->workspace &&
		    result->sections[row].screen == place->screen) {
			index += other->order < section->order;
			count++;
		}
	}
	place->takes_space = count == 0 || used[shale_id_row(section->id)];
	if (count == 0 || !place->takes_space) {
		return;
	}
	bool stacked = place->area.height > place->area.width;
	long extent = shale_box_extent(place->area, stacked);
	int from = (int)(extent * index / count);
	int to = (int)(extent * (index + 1) / count);
	if (stacked) {
		place->area.y += from;
		place->area.height = to - from;
	} else {
		place->area.x += from;
		place->area.width = to - from;
	}
}

int shale_section_min_size(const struct shale_model *model, struct shale_box area, bool stacked) {
	int pixels = stacked ? model->layout.min_height : model->layout.min_width;
	int share = (int)ceil(shale_box_extent(area, stacked) * model->layout.min_ratio);
	return pixels > share ? pixels : share;
}

void shale_box_split(struct shale_box box, struct split split, const int cells[2],
		     struct shale_box parts[2]) {
	int extent = shale_box_extent(box, split.stacked);
	int minimum = extent >= split.minimum * 2 ? split.minimum : 0;
	int low = minimum > cells[0] ? minimum : cells[0];
	int high = extent - (minimum > cells[1] ? minimum : cells[1]);
	int first = (int)lround(extent * split.ratio);
	if (first < low) {
		first = low;
	}
	if (first > high) {
		first = high > 0 ? high : 0;
	}
	parts[0] = parts[1] = box;
	if (split.stacked) {
		parts[0].height = first;
		parts[1].y += first;
		parts[1].height -= first;
	} else {
		parts[0].width = first;
		parts[1].x += first;
		parts[1].width -= first;
	}
}

/* 4. The tree of a section gives its tiled windows their boxes. */
struct tiling {
	const struct shale_model *model;
	struct shale_arrangement *result;
	int min_width, min_height;
};

static int tiling_minimum(const struct tiling *tiling, bool stacked) {
	return stacked ? tiling->min_height : tiling->min_width;
}

static void tile_node(const struct tiling *tiling, shale_id id, struct shale_box box) {
	const struct shale_node *node = shale_node_find(tiling->model, id);
	struct shale_node_place *place = &tiling->result->nodes[shale_id_row(id)];
	if (place->cells == 0) {
		return;
	}
	place->box = box;
	struct shale_box parts[2];
	if (node->child[0] == 0) {
		if (node->preselected) {
			bool stacked = shale_direction_is_stacked(node->preselect_direction);
			bool first = shale_direction_is_first(node->preselect_direction);
			/* Each part keeps a pixel; when there is only one, the window has it. */
			bool room = shale_box_extent(box, stacked) > 1;
			const int cells[2] = {room || !first, room || first};
			shale_box_split(box,
					(struct split){stacked, node->preselect_ratio,
						       tiling_minimum(tiling, stacked)},
					cells, parts);
			place->preselection = parts[first ? 0 : 1];
			box = parts[first ? 1 : 0];
		}
		if (node->window != 0) {
			tiling->result->windows[shale_id_row(node->window)].box = box;
		}
		return;
	}
	const struct shale_node_place *nodes = tiling->result->nodes;
	parts[0] = parts[1] = box;
	const int cells[2] = {nodes[shale_id_row(node->child[0])].cells,
			      nodes[shale_id_row(node->child[1])].cells};
	if (cells[0] > 0 && cells[1] > 0) {
		shale_box_split(box,
				(struct split){node->stacked, node->ratio,
					       tiling_minimum(tiling, node->stacked)},
				cells, parts);
	}
	tile_node(tiling, node->child[0], parts[0]);
	tile_node(tiling, node->child[1], parts[1]);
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

struct shale_box shale_box_pull_in(struct shale_box box, struct shale_box area) {
	box.width = clamp_position(box.width, 1, area.width - 1);
	box.height = clamp_position(box.height, 1, area.height - 1);
	box.x = clamp_position(box.x, area.x, area.width - box.width);
	box.y = clamp_position(box.y, area.y, area.height - box.height);
	return box;
}

/* On the screen size that it was set on, a floating box can lie partly outside, but its centre is
 * on the screen. On another size it keeps its relative position and is pulled into view. */
static struct shale_box float_window(const struct shale_model *model,
				     const struct shale_window *window, struct shale_box area,
				     struct shale_box screen) {
	struct shale_box box = window->box;
	if (box.width == 0) {
		box.width = (int)(area.width * model->layout.floating_width);
		box.height = (int)(area.height * model->layout.floating_height);
		return center_box(box, area);
	}
	if (screen.width == window->box_screen_width &&
	    screen.height == window->box_screen_height) {
		int half_width = box.width / 2, half_height = box.height / 2;
		box.x = clamp_position((long)screen.x + box.x + half_width, screen.x,
				       screen.width - 1) -
			half_width;
		box.y = clamp_position((long)screen.y + box.y + half_height, screen.y,
				       screen.height - 1) -
			half_height;
		return box;
	}
	box.x = clamp_position(screen.x + (long)box.x * screen.width / window->box_screen_width,
			       area.x, area.width);
	box.y = clamp_position(screen.y + (long)box.y * screen.height / window->box_screen_height,
			       area.y, area.height);
	return shale_box_pull_in(box, area);
}

/* In monocle the newest focused tiled window is in front. */
static shale_id monocle_window(const struct shale_model *model, shale_id section) {
	const struct shale_window *front = NULL;
	shale_for_each(struct shale_window, window, &model->windows) {
		if (window->section == section && shale_window_is_tiled(window) &&
		    !window->hidden && (front == NULL || window->focused > front->focused)) {
			front = window;
		}
	}
	return front != NULL ? front->id : 0;
}

/* 5. Each window gets the box of its mode. The tree gave the tiled ones their cells before. */
static void place_window(const struct shale_model *model, const struct shale_window *window,
			 struct shale_arrangement *result) {
	const struct shale_section_place *section =
	    &result->sections[shale_id_row(window->section)];
	const struct shale_screen *screen = shale_screen_find(model, section->screen);
	struct shale_window_place *place = &result->windows[shale_id_row(window->id)];
	place->screen = section->screen;
	place->visible = section->visible && !window->hidden;
	if (window->fullscreen != 0) {
		place->box = screen != NULL ? screen->box : PARKED_AREA;
		return;
	}
	if (window->mode == SHALE_WINDOW_FLOATING) {
		place->visible =
		    !window->hidden && (section->visible || (window->sticky && screen != NULL));
		place->box =
		    float_window(model, window, screen != NULL ? screen->area : PARKED_AREA,
				 screen != NULL ? screen->box : PARKED_AREA);
		return;
	}
	if (section->monocle != 0) {
		place->visible = place->visible && section->monocle == window->id;
		place->box = section->area;
	}
	if (window->mode == SHALE_WINDOW_PSEUDO_TILED && window->box.width != 0) {
		place->box = center_box(window->box, place->box);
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

/* The newest fullscreen window of a screen covers the other ones, but not its dialogs. */
static void place_covers(const struct shale_model *model, struct shale_arrangement *result) {
	shale_for_each(struct shale_window, window, &model->windows) {
		const struct shale_window_place *place = &result->windows[shale_id_row(window->id)];
		if (window->fullscreen == 0 || !place->visible) {
			continue;
		}
		shale_id *cover = &result->screens[shale_id_row(place->screen)].cover;
		const struct shale_window *other = shale_window_find(model, *cover);
		if (other == NULL || front_since(window) > front_since(other)) {
			*cover = window->id;
		}
	}
	shale_for_each(struct shale_window, window, &model->windows) {
		struct shale_window_place *place = &result->windows[shale_id_row(window->id)];
		if (place->visible) {
			shale_id cover = result->screens[shale_id_row(place->screen)].cover;
			place->covered =
			    cover != 0 && !shale_window_is_in_family(model, window, cover);
		}
	}
}

static const struct shale_screen *newest_screen(const struct shale_model *model) {
	const struct shale_screen *newest = NULL;
	shale_for_each(struct shale_screen, screen, &model->screens) {
		if (screen->connected &&
		    (newest == NULL || screen->focused > newest->focused ||
		     (screen->focused == newest->focused && screen->id == model->primary))) {
			newest = screen;
		}
	}
	return newest;
}

/* The newest window of the workspace that the screen shows, not below a fullscreen one. A sticky
 * window of another workspace is only a guest there. */
static const struct shale_window *newest_window(const struct shale_model *model,
						const struct shale_arrangement *result,
						shale_id screen) {
	const struct shale_window *newest = NULL;
	shale_for_each(struct shale_window, window, &model->windows) {
		const struct shale_window_place *place = &result->windows[shale_id_row(window->id)];
		if (place->visible && !place->covered && place->screen == screen &&
		    result->sections[shale_id_row(window->section)].visible &&
		    (newest == NULL || window->focused > newest->focused)) {
			newest = window;
		}
	}
	return newest;
}

/* 6. The stored focus if it is visible, else the newest screen: its newest window. */
static void place_focus(const struct shale_model *model, struct shale_arrangement *result) {
	const struct shale_screen *screen = newest_screen(model);
	const struct shale_window *focus = shale_window_find(model, model->focus);
	if (screen == NULL) {
		/* Nothing is visible, so a new window joins the last focused one. */
		result->focus_section = focus != NULL && focus->section != 0
					    ? focus->section
					    : shale_section_find_for(model, result, 0, 0);
		return;
	}
	result->focus_screen = screen->id;
	if (focus != NULL) {
		const struct shale_window_place *place = &result->windows[shale_id_row(focus->id)];
		if (focus->mode == SHALE_WINDOW_SCRATCH) {
			result->focus = focus->id;
		} else if (place->visible && (!place->covered || model->focus_covered)) {
			result->focus = focus->id;
			result->focus_screen = place->screen;
		} else if (place->visible) {
			result->focus_screen = place->screen;
		}
	}
	const struct shale_screen_place *shown =
	    &result->screens[shale_id_row(result->focus_screen)];
	const struct shale_window *newest = newest_window(model, result, result->focus_screen);
	if (result->focus == 0 && newest != NULL) {
		result->focus = newest->id;
	}
	focus = shale_window_find(model, result->focus);
	if (focus != NULL && focus->section != 0 &&
	    result->sections[shale_id_row(focus->section)].visible) {
		result->focus_section = focus->section;
	} else if (newest != NULL) {
		result->focus_section = newest->section;
	} else {
		result->focus_section =
		    shale_section_find_for(model, result, shown->workspace, result->focus_screen);
	}
}

/* 7. Scratch windows wait on the focused screen, and the focused one is visible. */
static void place_scratch(const struct shale_model *model, struct shale_arrangement *result) {
	const struct shale_screen *screen = shale_screen_find(model, result->focus_screen);
	struct shale_box area = screen != NULL ? screen->area : PARKED_AREA;
	struct shale_box box = {0, 0, (int)(area.width * model->layout.scratch_width),
				(int)(area.height * model->layout.scratch_height)};
	shale_for_each(struct shale_window, window, &model->windows) {
		if (window->mode == SHALE_WINDOW_SCRATCH) {
			result->windows[shale_id_row(window->id)] =
			    (struct shale_window_place){.screen = result->focus_screen,
							.visible = window->id == result->focus,
							.box = center_box(box, area)};
		}
	}
}

void shale_arrangement_resolve(const struct shale_model *model, struct shale_arrangement *result) {
	clear_arrangement(model, result);
	bool *used = shale_xcalloc(model->sections.count, sizeof(*used));
	shale_for_each(struct shale_window, window, &model->windows) {
		if (shale_window_has_space(window)) {
			used[shale_id_row(window->section)] = true;
		}
	}
	place_sections(model, result);
	shale_for_each(struct shale_section, section, &model->sections) {
		count_cells(model, result, section->root);
	}
	shale_for_each(struct shale_screen, screen, &model->screens) {
		if (screen->connected) {
			result->screens[shale_id_row(screen->id)].workspace =
			    shown_workspace(model, result, screen->id);
		}
	}
	shale_for_each(struct shale_section, section, &model->sections) {
		struct shale_section_place *place = &result->sections[shale_id_row(section->id)];
		place->visible =
		    place->screen != 0 &&
		    result->screens[shale_id_row(place->screen)].workspace == section->workspace;
		share_screen(model, result, section, used);
		if (section->layout == SHALE_LAYOUT_MONOCLE) {
			place->monocle = monocle_window(model, section->id);
		}
		if (section->root != 0) {
			struct tiling tiling = {model, result,
						shale_section_min_size(model, place->area, false),
						shale_section_min_size(model, place->area, true)};
			tile_node(&tiling, section->root, place->area);
		}
	}
	shale_for_each(struct shale_window, window, &model->windows) {
		if (window->section != 0) {
			place_window(model, window, result);
		}
	}
	free(used);
	place_covers(model, result);
	place_focus(model, result);
	place_scratch(model, result);
}
