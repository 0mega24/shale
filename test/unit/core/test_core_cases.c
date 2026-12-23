// SPDX-License-Identifier: BSD-2-Clause
/* Named cases for src/core: each row has a layout, the steps, and where everything is then. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "core/internal.h"
#include "core/model.h"

enum { MAX_WINDOWS = 32 };

struct world {
	struct shale_model model;
	shale_id windows[MAX_WINDOWS];
	char names[MAX_WINDOWS][8];
	int window_count;
};

struct test_case {
	const char *name, *layout, *steps, *expected;
};

/* Screens of 1000x600 and 500x400, side by side. Sections as in the two real configs. */
static const struct shale_display DISPLAYS[] = {
    {"laptop", "eDP-1", {-1000, 0, 1000, 600}},
    {"primary", "DP-1", {0, 0, 1000, 600}},
    {"secondary", "DP-2", {1000, 0, 1000, 600}},
    {"reference", "DP-3", {2000, 0, 500, 400}},
};

/* "*" is the focus, then window, box. A workspace follows its screen; "-" is a blank screen. */
static const struct test_case CASES[] = {
    /* insert, remove, preselect */
    {"windows split the longer side", "one", "open a; open b; open c",
     "primary 1: a 0,0 500x600, b 500,0 500x300, *c 500,300 500x300"},
    {"a new window opens at the newest focused one", "one", "open a; open b; focus a; open c",
     "primary 1: a 0,0 500x300, b 500,0 500x600, *c 0,300 500x300"},
    {"a close gives the space back and focuses the newest", "one",
     "open a; open b; open c; focus a; focus c; close c",
     "primary 1: *a 0,0 500x600, b 500,0 500x600"},
    {"a preselection shows its space", "one", "open a; preselect a west 0.3",
     "primary 1: *a 300,0 700x600"},
    {"a new window takes the preselected space", "one", "open a; preselect a west 0.3; open b",
     "primary 1: a 300,0 700x600, *b 0,0 300x600"},
    {"a preselection to the south", "one", "open a; preselect a south 0.7; open b",
     "primary 1: a 0,0 1000x420, *b 0,420 1000x180"},
    {"a cancelled preselection has no effect", "one",
     "open a; preselect a west 0.3; preselect a cancel; open b",
     "primary 1: a 0,0 500x600, *b 500,0 500x600"},
    {"a full section floats the next window", "small", "open a; open b; open c; open d; open e",
     "primary 1: a 0,0 100x100, b 100,0 100x100, c 100,100 100x100, d 0,100 100x100, "
     "*e 50,40 100x120"},

    /* resize, rotate, flip, balance, equalize */
    {"resize to the east", "one", "open a; open b; resize a east 20",
     "primary 1: a 0,0 520x600, *b 520,0 480x600"},
    {"resize moves the split that borders the side", "one",
     "open a; open b; open c; resize c west -100; resize c north 50",
     "primary 1: a 0,0 400x600, b 400,0 600x350, *c 400,350 600x250"},
    {"resize stops at the minimum and turns at once", "one",
     "open a; open b; resize a east 9000; resize a east -20",
     "primary 1: a 0,0 880x600, *b 880,0 120x600"},
    {"a side at the screen edge does not move", "one", "open a; open b; refused resize a west 20",
     "primary 1: a 0,0 500x600, *b 500,0 500x600"},
    {"rotate by 90 turns clockwise", "one", "open a; open b; resize a east -200; rotate 90",
     "primary 1: a 0,0 1000x180, *b 0,180 1000x420"},
    {"rotate by 270 turns back", "one",
     "open a; open b; open c; resize a east -200; rotate 90; rotate 270",
     "primary 1: a 0,0 300x600, b 300,0 700x300, *c 300,300 700x300"},
    {"rotate takes the preselection along", "one",
     "open a; preselect a west 0.3; rotate 90; open b",
     "primary 1: a 0,180 1000x420, *b 0,0 1000x180"},
    {"flip at the vertical axis", "one", "open a; open b; resize a east -200; flip vertical",
     "primary 1: a 700,0 300x600, *b 0,0 700x600"},
    {"flip at the other axis changes nothing here", "one", "open a; open b; flip horizontal",
     "primary 1: a 0,0 500x600, *b 500,0 500x600"},
    {"balance gives each window the same area", "one",
     "open a; open b; preselect b east 0.5; open c; preselect c east 0.5; open d; balance",
     "primary 1: a 0,0 250x600, b 250,0 250x600, c 500,0 250x600, *d 750,0 250x600"},
    {"equalize halves each split", "one", "open a; open b; resize a east 100; equalize",
     "primary 1: a 0,0 500x600, *b 500,0 500x600"},

    /* swap, rotate windows, move, direction */
    {"swap", "one", "open a; open b; open c; swap a c",
     "primary 1: a 500,300 500x300, b 500,0 500x300, *c 0,0 500x600"},
    {"swap with a window on another screen", "desktop",
     "show 4; open a; open b 4/secondary; swap a b",
     "primary 4: b 0,0 1000x600; secondary 4: *a 1000,0 1000x600; reference 4"},
    {"swap two sections", "desktop",
     "show 4; open a; open b 4/secondary; swap-sections 4/primary 4/secondary",
     "primary 4: b 0,0 1000x600; secondary 4: *a 1000,0 1000x600; reference 4"},
    {"windows go round one cell", "one", "open a; open b; open c; circulate forward",
     "primary 1: a 500,0 500x300, b 500,300 500x300, *c 0,0 500x600"},
    {"and back", "one", "open a; open b; open c; circulate backward",
     "primary 1: a 500,300 500x300, b 0,0 500x600, *c 500,0 500x300"},
    {"move beside", "one", "open a; open b; beside a b south",
     "primary 1: a 0,300 1000x300, *b 0,0 1000x300"},
    {"move takes the facing edge", "one", "open a; open b; open c; move-toward c west",
     "primary 1: a 0,0 250x600, b 500,0 500x600, *c 250,0 250x600"},
    {"move swaps when that order holds", "one", "open a; open b; move-toward b west",
     "primary 1: a 500,0 500x600, *b 0,0 500x600"},
    {"move at the edge joins the next screen", "desktop",
     "show 4; open a; open b; move-toward b east",
     "primary 4: a 0,0 1000x600; secondary 4: *b 1000,0 1000x600; reference 4"},
    {"move at the edge splits the window there", "desktop",
     "show 4; open a; open b 4/secondary; move-toward a east",
     "primary 4; secondary 4: *a 1000,0 500x600, b 1500,0 500x600; reference 4"},
    {"move at the last edge", "one", "open a; refused move-toward a east",
     "primary 1: *a 0,0 1000x600"},
    {"focus by direction prefers a shared edge", "one",
     "open a; open b; open c; focus a; look east",
     "primary 1: a 0,0 500x600, *b 500,0 500x300, c 500,300 500x300"},
    {"focus by direction stays on the screen", "desktop",
     "show 4; open a; open b 4/secondary; refused look east; look-across east",
     "primary 4: a 0,0 1000x600; secondary 4: *b 1000,0 1000x600; reference 4"},
    {"focus the next window, around the end", "one", "open a; open b; open c; next; next",
     "primary 1: a 0,0 500x600, *b 500,0 500x300, c 500,300 500x300"},

    /* workspaces */
    {"a hidden workspace keeps its windows and focus", "one",
     "open a; open b; focus a; show 2; open c; show 1",
     "primary 1: *a 0,0 500x600, b 500,0 500x600; hidden c"},
    {"focus of a hidden window shows its workspace", "one", "open a; show 2; focus a",
     "primary 1: *a 0,0 1000x600"},
    {"a moved window leaves the focus to the rest", "one", "open a; open b; send b 2",
     "primary 1: *a 0,0 1000x600; hidden b"},
    {"a window opened elsewhere does not take the focus", "one", "open a; open b 2/primary",
     "primary 1: *a 0,0 1000x600; hidden b"},
    {"a workspace shows on each of its screens", "desktop", "show 4; show 6",
     "primary 4; secondary 6; reference 4"},

    /* floating */
    {"a floating window gets a default box and its cell closes", "one", "open a; open b; float b",
     "primary 1: a 0,0 1000x600, *b 250,120 500x360"},
    {"a tiled again window returns to its place", "one", "open a; open b; open c; float b; tile b",
     "primary 1: a 0,0 500x600, b 500,0 500x300, *c 500,300 500x300"},
    {"a floating box is scaled to a smaller screen", "desktop",
     "show 4; open a; float a; box a 500,300 400x200; send a 4/reference",
     "primary 4; secondary 4; reference 4: *a 2100,200 400x200"},
    {"a floating box is pulled into view", "one", "open a; float a; box a 900,500 400x200",
     "primary 1: *a 600,400 400x200"},

    /* unplug and replug */
    {"a section moves whole and shares the screen", "desktop",
     "show 4; open a; open b 4/secondary; open c 4/secondary; unplug secondary",
     "primary 4: *a 0,0 500x600, b 500,0 250x600, c 750,0 250x600; reference 4"},
    {"it returns on any port", "desktop",
     "show 4; open a; open b 4/secondary; unplug secondary; plug secondary HDMI-1",
     "primary 4: *a 0,0 1000x600; secondary 4: b 1000,0 1000x600; reference 4"},
    {"a close after the return leaves the focus on that screen", "desktop",
     "show 4; open a; open b 4/secondary; unplug secondary; focus b; plug secondary; close b",
     "primary 4: a 0,0 1000x600; secondary 4; reference 4"},
    {"two displays with one identity stay distinct", "one",
     "twin DP-8 left; twin DP-9 right; unplug left; unplug right; twin DP-9 again; twin DP-8 more",
     "primary 1; more -; again -"},
};

static struct shale_display display_for(const char *name) {
	for (size_t i = 0; i < sizeof(DISPLAYS) / sizeof(DISPLAYS[0]); i++) {
		if (strcmp(DISPLAYS[i].identity, name) == 0) {
			return DISPLAYS[i];
		}
	}
	fprintf(stderr, "no display %s\n", name);
	exit(1);
}

static shale_id screen_named(const struct shale_model *model, const char *name) {
	shale_for_each(struct shale_screen, screen, &model->screens) {
		if (strcmp(screen->name, name) == 0) {
			return screen->id;
		}
	}
	return 0;
}

static shale_id workspace_named(const struct shale_model *model, const char *name) {
	shale_for_each(struct shale_workspace, workspace, &model->workspaces) {
		if (strcmp(workspace->name, name) == 0) {
			return workspace->id;
		}
	}
	return 0;
}

/* "4/secondary": the section of workspace 4 that prefers secondary. */
static shale_id section_named(const struct shale_model *model, const char *path) {
	const char *slash = strchr(path, '/');
	if (slash == NULL) {
		return 0;
	}
	shale_for_each(struct shale_section, section, &model->sections) {
		const char *name = shale_workspace_find(model, section->workspace)->name;
		if (strncmp(name, path, (size_t)(slash - path)) == 0 &&
		    strcmp(section->preferences[0], slash + 1) == 0) {
			return section->id;
		}
	}
	return 0;
}

static shale_id window_named(const struct world *world, const char *name) {
	for (int i = 0; i < world->window_count; i++) {
		if (strcmp(world->names[i], name) == 0) {
			return world->windows[i];
		}
	}
	return 0;
}

static bool plug(struct shale_model *model, struct shale_display display, const char *name) {
	shale_id id = shale_screen_connect(model, display);
	return id != 0 && shale_screen_set_name(model, id, name);
}

static void add_section(struct shale_model *model, shale_id workspace, const char *first,
			const char *second) {
	const char *preferences[] = {first, second};
	shale_section_add(model, workspace, preferences, second == NULL ? 1 : 2);
}

static void setup(struct shale_model *model, const char *layout) {
	shale_model_init(model);
	if (strcmp(layout, "one") == 0 || strcmp(layout, "small") == 0) {
		struct shale_display display = display_for("primary");
		if (strcmp(layout, "small") == 0) {
			display.area = (struct shale_box){0, 0, 200, 200};
		}
		plug(model, display, "primary");
		add_section(model, shale_workspace_add(model, "1"), "primary", NULL);
		add_section(model, shale_workspace_add(model, "2"), "primary", NULL);
	} else if (strcmp(layout, "desktop") == 0) {
		plug(model, display_for("primary"), "primary");
		plug(model, display_for("secondary"), "secondary");
		plug(model, display_for("reference"), "reference");
		for (const char *name = "1234567890"; *name != '\0'; name++) {
			shale_id id = shale_workspace_add(model, (char[]){*name, '\0'});
			bool all = strchr("450", *name) != NULL;
			if (all || strchr("123", *name) != NULL) {
				add_section(model, id, "primary", NULL);
			}
			if (all || *name == '6') {
				add_section(model, id, "secondary", "primary");
			}
			if (all || strchr("789", *name) != NULL) {
				add_section(model, id, "reference", "primary");
			}
		}
	}
	shale_workspace_show(model, workspace_named(model, "1"));
}

static enum shale_direction direction_of(const char *word) {
	switch (word[0]) {
	case 'n':
		return SHALE_NORTH;
	case 'e':
		return SHALE_EAST;
	case 's':
		return SHALE_SOUTH;
	default:
		return SHALE_WEST;
	}
}

/* Runs one step. False: the model refused it. */
static bool run_words(struct world *world, char words[5][16]) {
	struct shale_model *model = &world->model;
	const char *verb = words[0];
	shale_id window = window_named(world, words[1]);
	shale_id other = window_named(world, words[2]);
	shale_id focused = model->now.focus_section;
	struct shale_section *section = shale_section_find(model, focused);
	shale_id root = section != NULL ? section->root : 0;

	if (strcmp(verb, "open") == 0) {
		shale_id id = shale_window_open(model, section_named(model, words[2]));
		snprintf(world->names[world->window_count], sizeof(world->names[0]), "%.7s",
			 words[1]);
		world->windows[world->window_count++] = id;
		return id != 0;
	}
	if (strcmp(verb, "close") == 0) {
		return shale_window_close(model, window);
	}
	if (strcmp(verb, "focus") == 0) {
		return shale_window_focus(model, window);
	}
	if (strcmp(verb, "look") == 0) {
		return shale_window_focus_toward(model, direction_of(words[1]), false);
	}
	if (strcmp(verb, "look-across") == 0) {
		return shale_window_focus_toward(model, direction_of(words[1]), true);
	}
	if (strcmp(verb, "next") == 0) {
		return shale_window_focus_next(model, true);
	}
	if (strcmp(verb, "preselect") == 0) {
		if (strcmp(words[2], "cancel") == 0) {
			return shale_window_cancel_preselect(model, window);
		}
		return shale_window_preselect(model, window, direction_of(words[2]),
					      strtod(words[3], NULL));
	}
	if (strcmp(verb, "resize") == 0) {
		return shale_window_resize(model, window, direction_of(words[2]),
					   (int)strtol(words[3], NULL, 10));
	}
	if (strcmp(verb, "rotate") == 0) {
		return shale_node_rotate(model, root, (int)strtol(words[1], NULL, 10));
	}
	if (strcmp(verb, "flip") == 0) {
		return shale_node_flip(model, root,
				       words[1][0] == 'h' ? SHALE_HORIZONTAL : SHALE_VERTICAL);
	}
	if (strcmp(verb, "balance") == 0) {
		return shale_node_balance(model, root);
	}
	if (strcmp(verb, "equalize") == 0) {
		return shale_node_equalize(model, root);
	}
	if (strcmp(verb, "circulate") == 0) {
		return shale_section_rotate_windows(model, focused, words[1][0] == 'f');
	}
	if (strcmp(verb, "swap") == 0) {
		return shale_window_swap(model, window, other);
	}
	if (strcmp(verb, "swap-sections") == 0) {
		return shale_section_swap(model, section_named(model, words[1]),
					  section_named(model, words[2]));
	}
	if (strcmp(verb, "beside") == 0) {
		return shale_window_move_beside(model, window, other, direction_of(words[3]));
	}
	if (strcmp(verb, "move-toward") == 0) {
		return shale_window_move_toward(model, window, direction_of(words[2]));
	}
	if (strcmp(verb, "send") == 0) {
		shale_id target = section_named(model, words[2]);
		if (target == 0) {
			target = shale_section_find_for(model, &model->now,
							workspace_named(model, words[2]),
							model->now.focus_screen);
		}
		return shale_window_move_to_section(model, window, target);
	}
	if (strcmp(verb, "show") == 0) {
		return shale_workspace_show(model, workspace_named(model, words[1]));
	}
	if (strcmp(verb, "float") == 0) {
		return shale_window_set_mode(model, window, SHALE_WINDOW_FLOATING);
	}
	if (strcmp(verb, "tile") == 0) {
		return shale_window_set_mode(model, window, SHALE_WINDOW_TILED);
	}
	if (strcmp(verb, "box") == 0) {
		struct shale_box box;
		if (sscanf(words[2], "%d,%d", &box.x, &box.y) != 2 ||
		    sscanf(words[3], "%dx%d", &box.width, &box.height) != 2) {
			return false;
		}
		return shale_window_set_box(model, window, box);
	}
	if (strcmp(verb, "unplug") == 0) {
		return shale_screen_disconnect(model, screen_named(model, words[1]));
	}
	if (strcmp(verb, "plug") == 0) {
		struct shale_display display = display_for(words[1]);
		if (words[2][0] != '\0') {
			display.port = words[2];
		}
		return plug(model, display, words[1]);
	}
	if (strcmp(verb, "twin") == 0) {
		struct shale_display display = {"twin", words[1], {3000, 0, 1000, 600}};
		return plug(model, display, words[2]);
	}
	fprintf(stderr, "unknown step: %s\n", verb);
	exit(1);
}

static bool run_step(struct world *world, const char *step) {
	char words[5][16] = {{0}};
	sscanf(step, "%15s %15s %15s %15s %15s", words[0], words[1], words[2], words[3], words[4]);
	bool refused = strcmp(words[0], "refused") == 0;
	if (refused) {
		memmove(words[0], words[1], sizeof(words) - sizeof(words[0]));
	}
	return run_words(world, words) != refused;
}

static void append(char *text, size_t size, const char *part) {
	size_t length = strlen(text);
	snprintf(text + length, size - length, "%s", part);
}

static void list_windows(const struct world *world, char *text, size_t size, bool parked) {
	const char *before = parked ? "; parked " : "; hidden ";
	for (int i = 0; i < world->window_count; i++) {
		if (shale_window_find(&world->model, world->windows[i]) == NULL) {
			continue;
		}
		const struct shale_window_place *place =
		    &world->model.now.windows[shale_id_row(world->windows[i])];
		if (!place->visible && (place->screen == 0) == parked) {
			append(text, size, before);
			append(text, size, world->names[i]);
			before = " ";
		}
	}
}

static void describe(const struct world *world, char *text, size_t size) {
	const struct shale_model *model = &world->model;
	const char *before = "";
	text[0] = '\0';
	shale_for_each(struct shale_screen, screen, &model->screens) {
		if (!screen->connected) {
			continue;
		}
		const struct shale_workspace *workspace = shale_workspace_find(
		    model, model->now.screens[shale_id_row(screen->id)].workspace);
		append(text, size, before);
		append(text, size, screen->name);
		append(text, size, " ");
		append(text, size, workspace != NULL ? workspace->name : "-");
		before = ": ";
		for (int i = 0; i < world->window_count; i++) {
			shale_id id = world->windows[i];
			if (shale_window_find(model, id) == NULL ||
			    !model->now.windows[shale_id_row(id)].visible ||
			    model->now.windows[shale_id_row(id)].screen != screen->id) {
				continue;
			}
			struct shale_box box = model->now.windows[shale_id_row(id)].box;
			char part[64];
			snprintf(part, sizeof(part), "%s%s%s %d,%d %dx%d", before,
				 id == model->now.focus ? "*" : "", world->names[i], box.x, box.y,
				 box.width, box.height);
			append(text, size, part);
			before = ", ";
		}
		before = "; ";
	}
	list_windows(world, text, size, false);
	list_windows(world, text, size, true);
}

static bool run_case(const struct test_case *test) {
	struct world world = {0};
	char steps[512], text[1024];
	bool passed = true;
	setup(&world.model, test->layout);
	snprintf(steps, sizeof(steps), "%s", test->steps);
	char *rest = NULL;
	for (char *step = strtok_r(steps, ";", &rest); step != NULL;
	     step = strtok_r(NULL, ";", &rest)) {
		if (!run_step(&world, step)) {
			printf("FAIL %s: unexpected answer to:%s\n", test->name, step);
			passed = false;
		}
	}
	describe(&world, text, sizeof(text));
	if (strcmp(text, test->expected) != 0) {
		printf("FAIL %s\n  steps    %s\n  expected %s\n  got      %s\n", test->name,
		       test->steps, test->expected, text);
		passed = false;
	}
	shale_model_finish(&world.model);
	return passed;
}

/* Names and identities at and over the limit, and a table that is full. */
static bool check_limits(void) {
	struct shale_model model;
	char text[SHALE_IDENTITY_SIZE + 1];
	memset(text, 'x', sizeof(text));
	text[SHALE_IDENTITY_SIZE] = '\0';
	shale_model_init(&model);
	struct shale_display display = {text, "DP-1", {0, 0, 100, 100}};
	bool passed = shale_screen_connect(&model, display) == 0;
	display.identity = text + 1;
	passed = passed && shale_screen_connect(&model, display) != 0;
	passed = passed && shale_workspace_add(&model, text + SHALE_IDENTITY_SIZE - 64) == 0;
	passed = passed && shale_workspace_add(&model, text + SHALE_IDENTITY_SIZE - 63) != 0;
	passed = passed && shale_workspace_add(&model, text + SHALE_IDENTITY_SIZE - 63) == 0;

	shale_id first = *(shale_id *)shale_table_add(&model.nodes);
	for (int i = 1; i < SHALE_ROWS_MAX; i++) {
		passed = passed && shale_table_add(&model.nodes) != NULL;
	}
	passed = passed && shale_table_add(&model.nodes) == NULL;
	shale_table_remove(&model.nodes, first);
	passed = passed && shale_table_add(&model.nodes) != NULL;
	passed = passed && shale_node_find(&model, first) == NULL;
	shale_model_finish(&model);
	if (!passed) {
		printf("FAIL limits\n");
	}
	return passed;
}

int main(void) {
	int failed = check_limits() ? 0 : 1;
	int count = (int)(sizeof(CASES) / sizeof(CASES[0]));
	for (int i = 0; i < count; i++) {
		if (!run_case(&CASES[i])) {
			failed++;
		}
	}
	printf("%d cases, %d failed\n", count + 1, failed);
	return failed == 0 ? 0 : 1;
}
