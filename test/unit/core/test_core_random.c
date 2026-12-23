// SPDX-License-Identifier: BSD-2-Clause
/* Random steps for src/core, with the rules that must hold after each one.
 * usage: test_core_random [STEPS [FIRST_SEED]]; test_core_random time measures one calculation. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#include "core/model.h"

enum { STEPS_PER_SEED = 2000, WINDOWS_MAX = 60, SCREENS_MAX = 8 };

#define CHECK(rule)                                                                                \
	do {                                                                                       \
		if (!(rule)) {                                                                     \
			fail(#rule, __LINE__);                                                     \
		}                                                                                  \
	} while (0)

static unsigned seed;
static int step;
static uint64_t random_state;
static long round_trips, shared_screens, parked_windows, empty_cells, preselected_empty_cells;
static long unlisted_only, guests;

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

static bool overlap(struct shale_box a, struct shale_box b) {
	return a.x < b.x + b.width && b.x < a.x + a.width && a.y < b.y + b.height &&
	       b.y < a.y + a.height;
}

/* Returns the number of cells in or below the node. */
static int check_tree(const struct shale_model *model, const struct shale_node *node,
		      shale_id section) {
	CHECK(node != NULL);
	const struct shale_node_place *place = &model->now.nodes[shale_id_row(node->id)];
	if (node->preselected && place->cells > 0 && place->box.width > 1 &&
	    place->box.height > 1) {
		CHECK(place->preselection.width > 0 && place->preselection.height > 0);
		CHECK(inside(place->preselection, place->box));
	}
	if (node->window != 0) {
		const struct shale_window *window = shale_window_find(model, node->window);
		CHECK(window != NULL && window->node == node->id && window->section == section);
		CHECK(node->child[0] == 0 && node->child[1] == 0 && !node->waits);
		return 1;
	}
	if (node->child[0] == 0) {
		CHECK(node->child[1] == 0);
		empty_cells++;
		preselected_empty_cells += node->preselected;
		return 1;
	}
	CHECK(!node->waits);
	CHECK(node->ratio >= 0 && node->ratio <= 1 && !node->preselected);
	int cells = 0;
	for (int i = 0; i < 2; i++) {
		const struct shale_node *child = shale_node_find(model, node->child[i]);
		CHECK(child != NULL && child->parent == node->id);
		cells += check_tree(model, child, section);
	}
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

static void check_windows(const struct shale_model *model) {
	struct shale_box tiled[WINDOWS_MAX];
	int tiled_count = 0;
	shale_for_each(struct shale_window, window, &model->windows) {
		const struct shale_window_place *place =
		    &model->now.windows[shale_id_row(window->id)];
		bool scratch = window->mode == SHALE_WINDOW_SCRATCH;
		bool has_cell_mode =
		    window->mode == SHALE_WINDOW_TILED || window->mode == SHALE_WINDOW_PSEUDO_TILED;
		CHECK(scratch ? window->section == 0
			      : shale_section_find(model, window->section) != NULL);
		CHECK(!has_cell_mode || window->node != 0);
		CHECK(!window->sticky || window->mode == SHALE_WINDOW_FLOATING);
		CHECK(!scratch || (window->node == 0 && window->fullscreen == 0));
		CHECK(!scratch || place->visible == (model->now.focus == window->id));
		CHECK(!window->sticky || window->fullscreen != 0 ||
		      place->visible == (place->screen != 0 && !window->hidden));
		CHECK(!window->hidden || !place->visible || scratch);
		parked_windows += place->screen == 0;
		if (!place->visible) {
			continue;
		}
		CHECK(place->box.width > 0 && place->box.height > 0);
		const struct shale_screen *screen = shale_screen_find(model, place->screen);
		shale_id cover = model->now.screens[shale_id_row(screen->id)].cover;
		CHECK(place->covered ==
		      (cover != 0 && !is_dialog_of(model, window, cover) && !scratch));
		if (window->fullscreen != 0) {
			CHECK(memcmp(&place->box, &screen->box, sizeof(place->box)) == 0);
			CHECK(cover != 0);
			continue;
		}
		if (window->mode == SHALE_WINDOW_FLOATING) {
			CHECK(centre_inside(place->box, screen->box));
		} else {
			CHECK(inside(place->box, screen->area));
		}
		if (has_cell_mode) {
			/* In monocle this also proves that only one is visible. */
			tiled[tiled_count++] = place->box;
		}
	}
	for (int i = 0; i < tiled_count; i++) {
		for (int j = i + 1; j < tiled_count; j++) {
			CHECK(!overlap(tiled[i], tiled[j]));
		}
	}
}

/* Its line starts with "any", so it has no screen of its own. */
static bool is_any(const struct shale_section *section) {
	return section->own_screen == 0 && strcmp(section->preferences[0], "any") == 0;
}

static bool is_unopened(const struct shale_section *section) {
	return section->last_screen == 0 && is_any(section);
}

/* Does the line of the section have a connected screen? */
static bool line_fits(const struct shale_model *model, const struct shale_section *section) {
	bool any = false;
	for (int i = 0; i < section->preference_count; i++) {
		any |= strcmp(section->preferences[i], "any") == 0;
	}
	shale_for_each(struct shale_screen, screen, &model->screens) {
		bool fits = (any && !is_unopened(section)) || section->own_screen == screen->id;
		for (int i = 0; i < section->preference_count; i++) {
			fits |= strcmp(screen->name, section->preferences[i]) == 0;
		}
		if (fits && screen->connected) {
			return true;
		}
	}
	return false;
}

/* Without a line that has a connected screen, each section in use is on some screen. */
static void check_places(const struct shale_model *model) {
	bool connected = false, fits = false, blank = true;
	shale_for_each(struct shale_screen, screen, &model->screens) {
		connected |= screen->connected;
		blank &= model->now.screens[shale_id_row(screen->id)].workspace == 0;
	}
	shale_for_each(struct shale_section, section, &model->sections) {
		const struct shale_screen *opened = shale_screen_find(model, section->last_screen);
		bool guest = !is_any(section) && opened != NULL && opened->connected;
		fits |= !guest && line_fits(model, section);
		guests += guest;
	}
	shale_for_each(struct shale_section, section, &model->sections) {
		const struct shale_screen *opened = shale_screen_find(model, section->last_screen);
		shale_id screen = model->now.sections[shale_id_row(section->id)].screen;
		bool here = opened != NULL && opened->connected;
		bool can_show = here || line_fits(model, section) ||
				(connected && !fits && !is_unopened(section));
		CHECK((screen != 0) == can_show);
		CHECK(!here || screen == opened->id);
	}
	unlisted_only += connected && !fits;
	shale_for_each(struct shale_window, window, &model->windows) {
		CHECK(!connected || !blank || window->mode == SHALE_WINDOW_SCRATCH);
	}
}

/* A window that floated from the start has no cell, so cells and windows can differ in number. */
static void check_sections(const struct shale_model *model) {
	int cells = 0, windows_with_cell = 0, nodes = 0;
	long empty_before = empty_cells;
	shale_for_each(struct shale_section, section, &model->sections) {
		CHECK(!is_unopened(section) || section->root == 0);
		CHECK(shale_workspace_find(model, section->workspace) != NULL);
		if (section->root != 0) {
			const struct shale_node *root = shale_node_find(model, section->root);
			CHECK(root != NULL && root->parent == 0);
			cells += check_tree(model, root, section->id);
			nodes--; /* n cells have n - 1 splits */
		}
	}
	shale_for_each(struct shale_window, window, &model->windows) {
		windows_with_cell += window->node != 0;
	}
	nodes += cells * 2;
	shale_for_each(struct shale_node, node, &model->nodes) {
		nodes--;
	}
	CHECK(cells == windows_with_cell + empty_cells - empty_before);
	CHECK(nodes == 0);
}

static void check_focus(const struct shale_model *model) {
	const struct shale_arrangement *now = &model->now;
	bool connected = false;
	shale_for_each(struct shale_screen, screen, &model->screens) {
		connected |= screen->connected;
		int used = 0;
		shale_for_each(struct shale_section, section, &model->sections) {
			const struct shale_section_place *place =
			    &now->sections[shale_id_row(section->id)];
			used += place->visible && place->screen == screen->id && section->root != 0;
		}
		shared_screens += used > 1;
	}
	CHECK((now->focus_screen != 0) == connected);
	if (now->focus != 0) {
		CHECK(shale_window_find(model, now->focus) != NULL);
		CHECK(now->windows[shale_id_row(now->focus)].visible);
		CHECK(now->windows[shale_id_row(now->focus)].screen == now->focus_screen);
		CHECK(!now->windows[shale_id_row(now->focus)].covered || model->focus_covered);
		return;
	}
	shale_for_each(struct shale_window, window, &model->windows) {
		const struct shale_window_place *place = &now->windows[shale_id_row(window->id)];
		/* A sticky window of another workspace waits for the user. */
		CHECK(!place->visible || place->screen != now->focus_screen ||
		      (window->sticky && !now->sections[shale_id_row(window->section)].visible));
	}
}

static void check_model(const struct shale_model *model) {
	check_windows(model);
	check_places(model);
	check_sections(model);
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
	const struct shale_table *tables[] = {&model->screens,	&model->views,	 &model->workspaces,
					      &model->sections, &model->windows, &model->nodes};
	const struct shale_arrangement *now = &model->now;
	picture->size = 0;
	for (size_t i = 0; i < sizeof(tables) / sizeof(tables[0]); i++) {
		picture_add(picture, tables[i]->rows, tables[i]->count * tables[i]->row_size);
	}
	picture_add(picture, now->screens, now->screen_count * sizeof(*now->screens));
	picture_add(picture, now->sections, now->section_count * sizeof(*now->sections));
	picture_add(picture, now->windows, now->window_count * sizeof(*now->windows));
	picture_add(picture, now->nodes, now->node_count * sizeof(*now->nodes));
	const shale_id focus[] = {model->focus, now->focus, now->focus_screen, now->focus_section};
	picture_add(picture, focus, sizeof(focus));
	picture_add(picture, &model->primary, sizeof(model->primary));
}

static bool same_picture(const struct picture *a, const struct picture *b) {
	return a->size == b->size && memcmp(a->bytes, b->bytes, a->size) == 0;
}

static struct shale_display display_of(const struct shale_screen *screen) {
	return (struct shale_display){screen->identity, screen->port, screen->box, screen->area,
				      screen->external};
}

static void toggle_screen(struct shale_model *model, shale_id id) {
	const struct shale_screen *screen = shale_screen_find(model, id);
	if (screen->connected) {
		CHECK(shale_screen_disconnect(model, id));
	} else {
		CHECK(shale_screen_connect(model, display_of(screen)) == id);
	}
}

/* Unplug and replug in a random order, down to no screen at all: nothing may differ after it. */
static void check_round_trip(struct shale_model *model) {
	static struct picture before, after;
	bool connected[SCREENS_MAX] = {false};
	take_picture(model, &before);
	shale_for_each(struct shale_screen, screen, &model->screens) {
		connected[shale_id_row(screen->id)] = screen->connected;
	}
	for (int i = 0; i < 12; i++) {
		toggle_screen(model, pick(&model->screens));
		check_model(model);
	}
	shale_for_each(struct shale_screen, screen, &model->screens) {
		if (screen->connected) {
			toggle_screen(model, screen->id);
		}
	}
	check_model(model);
	for (int left = 200; left > 0; left--) {
		const struct shale_screen *screen = shale_screen_find(model, pick(&model->screens));
		if (!screen->connected && connected[shale_id_row(screen->id)]) {
			toggle_screen(model, screen->id);
			check_model(model);
		}
	}
	shale_for_each(struct shale_screen, screen, &model->screens) {
		if (screen->connected != connected[shale_id_row(screen->id)]) {
			toggle_screen(model, screen->id);
		}
	}
	take_picture(model, &after);
	CHECK(same_picture(&before, &after));
	round_trips++;
}

static void add_screen(struct shale_model *model, const char *name, struct shale_box box) {
	struct shale_display display = {name, name, box, box, strcmp(name, "laptop") != 0};
	display.area.y += 30;
	display.area.height -= 30;
	CHECK(shale_screen_set_name(model, shale_screen_connect(model, display), name));
}

enum { LINES_MAX = 40 };

struct config {
	struct shale_section_rule lines[LINES_MAX];
	uint32_t count;
};

static struct config config;
static bool reloaded;

static void add_line(const char *key, const char *first, const char *second, bool each) {
	static const char *const names[] = {"0", "1", "2", "3", "4", "5", "6", "7", "8", "9"};
	config.lines[config.count++] =
	    (struct shale_section_rule){key, names[key[0] - '0'], {first, second}, each};
}

/* The two real layouts: workspaces that span the screens, and workspaces that divide them. */
static void setup(struct shale_model *model, bool laptop) {
	static char keys[10][4][4];
	shale_model_init(model);
	if (laptop) {
		add_screen(model, "laptop", (struct shale_box){1280, 0, 1920, 1200});
		add_screen(model, "primary", (struct shale_box){3200, 0, 3840, 2160});
		add_screen(model, "secondary", (struct shale_box){7040, 0, 2560, 1440});
		add_screen(model, "tv", (struct shale_box){-2560, 0, 3840, 2160});
	} else {
		add_screen(model, "primary", (struct shale_box){0, 0, 2560, 1440});
		add_screen(model, "secondary", (struct shale_box){2560, 0, 2560, 1440});
		add_screen(model, "reference", (struct shale_box){6000, 0, 1463, 914});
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
}

static int window_count(const struct shale_model *model) {
	int count = 0;
	shale_for_each(struct shale_window, window, &model->windows) {
		count++;
	}
	return count;
}

static struct shale_box random_box(const struct shale_model *model) {
	const struct shale_screen *screen = shale_screen_find(model, pick(&model->screens));
	return (struct shale_box){screen->area.x + below(4000) - 500, below(3000) - 500,
				  1 + below(5000), 1 + below(3000)};
}

static enum shale_window_mode random_mode(void) {
	return below(2) ? SHALE_WINDOW_TILED : (enum shale_window_mode)below(4);
}

static void change_cell(struct shale_model *model) {
	shale_id node = pick(&model->nodes);
	shale_id section = pick(&model->sections);
	switch (below(8)) {
	case 6:
		shale_node_preselect(model, node, (enum shale_direction)below(4),
				     below(101) / 100.0);
		break;
	case 7:
		shale_node_cancel_preselect(model, node);
		break;
	case 0:
		shale_section_insert_empty_cell(model, section, 0, below(2) == 0);
		break;
	case 1:
		shale_section_insert_empty_cell(model, section, node, below(2) == 0);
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
		shale_node_remove_empty(model, node);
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
		struct shale_section_rule line = config.lines[i];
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
			struct shale_section_rule other = changed.lines[changed.count - 1];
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

/* A screen that shale never saw. */
static void add_unknown_screen(struct shale_model *model) {
	static const char *const ports[SCREENS_MAX] = {"P0", "P1", "P2", "P3",
						       "P4", "P5", "P6", "P7"};
	int count = 0;
	shale_for_each(struct shale_screen, screen, &model->screens) {
		count++;
	}
	if (count < SCREENS_MAX) {
		struct shale_box box = {count * 10000, 0, 1000 + below(2000), 1000 + below(2000)};
		CHECK(shale_screen_connect(model, (struct shale_display){ports[count], ports[count],
									 box, box, below(2) == 0}));
	}
}

static void change_section(struct shale_model *model, shale_id window) {
	const struct shale_section *section =
	    shale_section_find(model, shale_window_find(model, window)->section);
	if (section == NULL) {
		return;
	}
	switch (below(8)) {
	case 6:
	case 7:
		shale_section_set_layout(model, section->id,
					 below(3) ? SHALE_LAYOUT_TREE : SHALE_LAYOUT_MONOCLE);
		break;
	case 0:
		shale_node_rotate(model, section->root, 90 * (1 + below(3)));
		break;
	case 1:
		shale_node_flip(model, section->root, below(2) ? SHALE_HORIZONTAL : SHALE_VERTICAL);
		break;
	case 2:
		shale_node_equalize(model, section->root);
		break;
	case 3:
		shale_node_balance(model, section->root);
		break;
	case 4:
		shale_section_rotate_windows(model, section->id, below(2) == 0);
		break;
	default:
		shale_section_swap(model, section->id, pick(&model->sections));
		break;
	}
}

static void change_window(struct shale_model *model, shale_id window) {
	enum shale_direction direction = (enum shale_direction)below(4);
	switch (below(16)) {
	case 13:
		shale_window_set_parent(model, window, below(2) ? pick(&model->windows) : 0);
		break;
	case 14:
		shale_window_center(model, window, 1 + below(5000), 1 + below(3000));
		break;
	case 15:
		shale_window_set_hidden(model, window, below(2) == 0);
		break;
	case 10:
	case 11:
		shale_window_set_fullscreen(model, window, below(2) == 0);
		break;
	case 12:
		shale_window_set_sticky(model, window, below(2) == 0);
		break;
	case 0:
		shale_window_move_to_section(model, window, pick(&model->sections));
		break;
	case 1:
		shale_window_move_beside(model, window, pick(&model->windows), direction);
		break;
	case 2:
	case 3:
		shale_window_move_toward(model, window, direction);
		break;
	case 4:
		shale_window_swap(model, window, pick(&model->windows));
		break;
	case 5:
	case 6:
		shale_window_resize(model, window, direction, below(800) - 400);
		break;
	case 7:
		shale_window_move_next_to(model, window, pick(&model->nodes));
		break;
	case 8:
		shale_window_set_mode(model, window, random_mode());
		break;
	default:
		shale_window_set_box(model, window, random_box(model));
		break;
	}
}

/* Returns the change that the step makes to the number of windows. */
static int random_step(struct shale_model *model) {
	shale_id window = pick(&model->windows);
	int action = below(19);
	if (window == 0 || (action < 4 && window_count(model) < WINDOWS_MAX)) {
		shale_id section = below(4) ? 0 : pick(&model->sections);
		shale_id parent = below(4) ? 0 : window;
		CHECK(shale_window_open(model,
					(struct shale_opening){section, parent, random_mode(),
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
		shale_workspace_show(model, pick(&model->workspaces));
	} else if (action == 7) {
		/* Any window that a connected screen can show, also a hidden one. */
		if (model->now.windows[shale_id_row(window)].screen != 0) {
			CHECK(shale_window_focus(model, window) && model->now.focus == window);
		}
	} else if (action == 8) {
		shale_window_focus_toward(model, (enum shale_direction)below(4), below(2) == 0);
		shale_window_focus_next(model, below(2) == 0);
		shale_screen_focus(model, pick(&model->screens));
		if (below(8) == 0) {
			shale_screen_set_primary(model, pick(&model->screens));
		}
	} else if (action < 12) {
		change_window(model, window);
	} else if (action == 12) {
		change_section(model, window);
	} else if (action < 15) {
		toggle_screen(model, pick(&model->screens));
	} else if (action < 17) {
		change_cell(model);
	} else if (action == 17) {
		if (below(100) == 0) {
			add_unknown_screen(model);
		}
		reload(model);
	} else {
		check_round_trip(model);
	}
	return 0;
}

/* What the unplugged screens showed. */
static size_t unplugged_views(const struct shale_model *model, struct shale_view *views) {
	size_t count = 0;
	shale_for_each(struct shale_view, view, &model->views) {
		if (!shale_screen_find(model, view->screen)->connected) {
			views[count++] = *view;
		}
	}
	return count;
}

static unsigned connected_screens(const struct shale_model *model) {
	unsigned connected = 0;
	shale_for_each(struct shale_screen, screen, &model->screens) {
		connected |= (unsigned)screen->connected << shale_id_row(screen->id);
	}
	return connected;
}

static void run_seed(void) {
	struct shale_model model;
	struct shale_view before[SCREENS_MAX * 10], after[SCREENS_MAX * 10];
	random_state = 0x9E3779B97F4A7C15u * (seed + 1);
	setup(&model, seed % 2 == 1);
	int windows = 0;
	for (step = 0; step < STEPS_PER_SEED; step++) {
		size_t count = unplugged_views(&model, before);
		unsigned connected = connected_screens(&model);
		reloaded = false;
		windows += random_step(&model);
		CHECK(window_count(&model) == windows);
		check_model(&model);
		if (connected_screens(&model) == connected && !reloaded) {
			/* No step changes the memory of a screen that is away. */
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
		shale_window_open(&model, (struct shale_opening){.section = pick(&model.sections)});
	}
	clock_gettime(CLOCK_MONOTONIC, &start);
	for (int i = 0; i < ROUNDS; i++) {
		shale_model_update(&model);
	}
	clock_gettime(CLOCK_MONOTONIC, &end);
	double elapsed =
	    (double)(end.tv_sec - start.tv_sec) * 1e6 + (double)(end.tv_nsec - start.tv_nsec) / 1e3;
	printf("%.2f us for one calculation: 4 screens, 40 sections, %d windows\n",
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
	printf("ok: %ld steps, %ld unplug and replug round trips, %ld shared screens, %ld parked "
	       "windows, %ld empty cells, %ld of them with a preselection, %ld times only unlisted "
	       "screens, %ld sections opened on one\n",
	       done, round_trips, shared_screens, parked_windows, empty_cells,
	       preselected_empty_cells, unlisted_only, guests);
	return 0;
}
