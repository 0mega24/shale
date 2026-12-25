// SPDX-License-Identifier: BSD-2-Clause
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "ipc/ipc.h"
#include "lines.h"

static int failures = 0;

#define CHECK(cond)                                                                                \
	do {                                                                                       \
		if (!(cond)) {                                                                     \
			fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond);            \
			failures++;                                                                \
		}                                                                                  \
	} while (0)

/* Four tiled windows on eDP-1, each 100x100. The first one is chosen. */
enum { NW, SW, NE, SE };
static struct shale_toplevel windows[4], extra;

static void init_window(struct shale_server *server, struct shale_toplevel *window) {
	*window = (struct shale_toplevel){.server = server};
	window->scene_tree = wlr_scene_tree_create(&server->scene->tree);
	wl_list_insert(&server->capture_toplevels, &window->capture_link);
}

static struct shale_node_ref cell_of(struct shale_server *server, int number) {
	shale_for_each_part(part, server, shale_monitor_subspace(server, server->focused_monitor)) {
		if (number-- == 0) {
			return part;
		}
	}
	return (struct shale_node_ref){0};
}

static void build_grid(struct shale_server *server) {
	memset(server, 0, sizeof(*server));
	wl_list_init(&server->capture_toplevels);
	wl_list_init(&server->outputs);
	wl_list_init(&server->rules.rules);
	shale_config_init(server);
	shale_scratchpad_init(server);
	shale_placement_init(server);
	server->scene = wlr_scene_create();
	server->wl_display = wl_display_create();
	shale_resizes_init(server);
	shale_anim_profile_store_init(server);
	set_lines(server, "main A,eDP-1,any; two B,desk-right,any");
	static struct shale_output output;
	output = (struct shale_output){0};
	wl_list_insert(&server->outputs, &output.link);
	bind_output(server, &output, "eDP-1", (struct wlr_box){0, 0, 200, 200});
	shale_tree_insert_slot(server, shale_focused_subspace(server), 0);
	shale_tree_split_cell_even(server, SHALE_EAST, cell_of(server, 0), 2);
	shale_tree_split_cell_even(server, SHALE_SOUTH, cell_of(server, 1), 2);
	shale_tree_split_cell_even(server, SHALE_SOUTH, cell_of(server, 0), 2);
	for (int i = 0; i < 4; i++) {
		init_window(server, &windows[i]);
		shale_tree_insert_toplevel_on_subspace(
		    server, &windows[i], shale_monitor_subspace(server, server->focused_monitor));
	}
	shale_placement_focus_window(&windows[NW], false);
}

/* A window that floats beside the grid. */
static void add_floating(struct shale_server *server, struct wlr_box box) {
	init_window(server, &extra);
	shale_tree_add_floating_toplevel_on_subspace(
	    server, &extra, shale_monitor_subspace(server, server->focused_monitor), box, false);
	shale_placement_focus_window(&windows[NW], false);
}

static void teardown(struct shale_server *server) {
	CHECK(shale_model_check(server));
	if (extra.id != 0) {
		shale_tree_remove_toplevel(server, &extra, false);
	}
	extra = (struct shale_toplevel){0};
	shale_placement_finish(server);
	wlr_scene_node_destroy(&server->scene->tree.node);
	shale_anim_profile_store_finish(server);
	shale_config_finish(server);
	shale_resizes_finish(server);
	wl_display_destroy(server->wl_display);
}

static struct ipc_selector sel_ref(enum ipc_sel_ref ref) {
	struct ipc_selector s = {0};
	s.present = true;
	s.ref = ref;
	return s;
}

static struct ipc_selector sel_dir(enum shale_direction dir) {
	struct ipc_selector s = {0};
	s.present = true;
	s.ref = SEL_DIR;
	s.dir = dir;
	return s;
}

static void test_focused(void) {
	struct shale_server server;
	build_grid(&server);
	struct ipc_selector s = sel_ref(SEL_FOCUSED);
	struct shale_node_ref n = ipc_selector_resolve_node(&server, &s);
	CHECK(n.id == windows[NW].id);
	teardown(&server);
}

static void test_directional(void) {
	struct shale_server server;
	build_grid(&server);
	struct ipc_selector east = sel_dir(SHALE_EAST);
	struct shale_node_ref n = ipc_selector_resolve_node(&server, &east);
	CHECK(n.id == windows[NE].id);

	struct ipc_selector south = sel_dir(SHALE_SOUTH);
	n = ipc_selector_resolve_node(&server, &south);
	CHECK(n.id == windows[SW].id);
	teardown(&server);
}

static void test_directional_uses_actual_focused_window(void) {
	struct shale_server server;
	build_grid(&server);
	/* The keyboard is with another window than the one that core chose: a grab holds it. */
	server.focused_toplevel = &windows[NE];
	struct ipc_selector west = sel_dir(SHALE_WEST);
	CHECK(ipc_selector_resolve_node(&server, &west).id == windows[NW].id);
	struct ipc_selector south = sel_dir(SHALE_SOUTH);
	CHECK(ipc_selector_resolve_node(&server, &south).id == windows[SE].id);
	teardown(&server);
}

static void test_directional_filter_is_applied_during_search(void) {
	struct shale_server server;
	build_grid(&server);
	add_floating(&server, (struct wlr_box){60, 40, 20, 20});
	struct ipc_selector east = sel_dir(SHALE_EAST);
	CHECK(ipc_selector_resolve_node(&server, &east).id == extra.id);
	east.filter_count = 1;
	east.filters[0].filt = FILT_TILED;
	CHECK(ipc_selector_resolve_node(&server, &east).id == windows[NE].id);
	teardown(&server);
}

static void test_directional_crosses_active_monitors(void) {
	struct shale_server server;
	build_grid(&server);
	struct shale_output output = {0};
	wl_list_insert(&server.outputs, &output.link);
	shale_id right = bind_output(&server, &output, "B", (struct wlr_box){200, 0, 200, 200});
	struct shale_toplevel east;
	init_window(&server, &east);
	shale_tree_insert_toplevel_on_subspace(&server, &east,
					       shale_monitor_subspace(&server, right));
	shale_placement_focus_window(&windows[NE], false);

	struct ipc_selector selector = sel_dir(SHALE_EAST);
	CHECK(ipc_selector_resolve_node(&server, &selector).id == 0);
	shale_config_set(&server, "navigation.cross_monitor", "true");
	CHECK(ipc_selector_resolve_node(&server, &selector).id == east.id);
	teardown(&server);
}

static void test_next_prev(void) {
	struct shale_server server;
	build_grid(&server);
	struct ipc_selector next = sel_ref(SEL_NEXT);
	struct shale_node_ref n = ipc_selector_resolve_node(&server, &next);
	CHECK(n.id == windows[SW].id);

	struct ipc_selector prev = sel_ref(SEL_PREV);
	n = ipc_selector_resolve_node(&server, &prev);
	CHECK(n.id == windows[SE].id);
	teardown(&server);
}

static void test_biggest_with_filter(void) {
	struct shale_server server;
	build_grid(&server);
	add_floating(&server, (struct wlr_box){10, 10, 180, 180});
	struct ipc_selector big = sel_ref(SEL_BIGGEST);
	CHECK(ipc_selector_resolve_node(&server, &big).id == extra.id);
	big.filter_count = 1;
	big.filters[0].filt = FILT_TILED;
	CHECK(ipc_selector_resolve_node(&server, &big).id == windows[NW].id);
	teardown(&server);
}

/* A preselected space is as old as its cell, so it is not the newest one. */
static void test_newest(void) {
	struct shale_server server;
	build_grid(&server);
	enum shale_direction side = SHALE_EAST;
	shale_tree_preselect(&server, shale_toplevel_part(&windows[NW]), &side, NULL);
	struct ipc_selector newest = sel_ref(SEL_NEWEST);
	CHECK(ipc_selector_resolve_node(&server, &newest).id == windows[SE].id);
	add_floating(&server, (struct wlr_box){10, 10, 50, 50});
	CHECK(ipc_selector_resolve_node(&server, &newest).id == extra.id);
	teardown(&server);
}

static void test_negated_filter(void) {
	struct shale_server server;
	build_grid(&server);
	struct ipc_selector s = sel_ref(SEL_FOCUSED);
	s.filter_count = 1;
	s.filters[0].filt = FILT_URGENT;
	s.filters[0].negate = true;
	CHECK(ipc_selector_resolve_node(&server, &s).id == windows[NW].id);
	windows[NW].flags = SHALE_WINDOW_FLAG_URGENT;
	CHECK(ipc_selector_resolve_node(&server, &s).id == 0);
	teardown(&server);
}

static void test_name_lookup_by_id(void) {
	struct shale_server server;
	build_grid(&server);
	/* The id of a window, and that of an empty cell, which are never the same. */
	shale_tree_remove_toplevel(&server, &windows[SE], false);
	shale_tree_insert_spacer(&server, 0, shale_toplevel_part(&windows[NE]));
	struct shale_node_ref cell = cell_of(&server, 3);
	CHECK(cell.kind == SHALE_NODE_REF_EMPTY && cell.id == cell.node);
	shale_id ids[] = {windows[SW].id, cell.id};
	for (int i = 0; i < 2; i++) {
		struct ipc_selector s = {.present = true, .ref = SEL_NAME};
		snprintf(s.name, sizeof(s.name), "0x%x", ids[i]);
		CHECK(ipc_selector_resolve_node(&server, &s).id == ids[i]);
	}
	teardown(&server);
}

static void test_subspace_monitor_selectors(void) {
	struct shale_server server;
	build_grid(&server);

	struct ipc_selector focused = sel_ref(SEL_FOCUSED);
	CHECK(ipc_selector_resolve_subspace(&server, &focused));
	CHECK(ipc_selector_resolve_monitor(&server, &focused));
	struct ipc_selector newest = sel_ref(SEL_NEWEST); /* only of a node */
	CHECK(!ipc_selector_resolve_subspace(&server, &newest));
	CHECK(!ipc_selector_resolve_monitor(&server, &newest));
	CHECK(shale_focused_monitor(&server) == server.focused_monitor);
	CHECK(shale_focused_subspace(&server) ==
	      shale_monitor_subspace(&server, server.focused_monitor));
	CHECK(shale_subspace_monitor(&server,
				     shale_monitor_subspace(&server, server.focused_monitor)) ==
	      server.focused_monitor);

	struct ipc_selector by_name = {0};
	by_name.present = true;
	by_name.ref = SEL_NAME;
	snprintf(by_name.name, sizeof(by_name.name), "main");
	CHECK(ipc_selector_resolve_subspace(&server, &by_name));

	struct ipc_selector wrong_name = {0};
	wrong_name.present = true;
	wrong_name.ref = SEL_NAME;
	snprintf(wrong_name.name, sizeof(wrong_name.name), "nonexistent");
	CHECK(!ipc_selector_resolve_subspace(&server, &wrong_name));
	teardown(&server);
}

static void test_subspace_index_selector(void) {
	struct shale_server server;
	build_grid(&server);
	shale_id first = shale_subspace_next(&server, server.focused_monitor, 0, true);
	shale_id second = shale_placement_find(&server, "two");

	struct ipc_selector one = {0};
	one.present = true;
	one.ref = SEL_NAME;
	snprintf(one.name, sizeof(one.name), "^1");
	CHECK(ipc_selector_resolve_subspace(&server, &one) == first);

	struct ipc_selector two = {0};
	two.present = true;
	two.ref = SEL_NAME;
	snprintf(two.name, sizeof(two.name), "^2");
	CHECK(ipc_selector_resolve_subspace(&server, &two) == second);

	struct ipc_selector missing = {0};
	missing.present = true;
	missing.ref = SEL_NAME;
	snprintf(missing.name, sizeof(missing.name), "^3");
	CHECK(ipc_selector_resolve_subspace(&server, &missing) == 0);
	teardown(&server);
}

/* A name that no line has. */
static void rename_workspace(struct shale_server *server, shale_id subspace, const char *name) {
	struct shale_workspace *workspace =
	    shale_workspace_find(&server->model, shale_subspace_workspace(server, subspace));
	snprintf(workspace->name, sizeof(workspace->name), "%s", name);
}

static void test_monitor_qualified_subspace_selector(void) {
	struct shale_server server;
	build_grid(&server);
	shale_id left = server.focused_monitor;
	struct shale_output out_right = {0};
	wl_list_insert(&server.outputs, &out_right.link);
	shale_id right =
	    bind_output(&server, &out_right, "desk-right", (struct wlr_box){200, 0, 200, 200});
	shale_id right_two = shale_monitor_subspace(&server, right);
	shale_id left_three = shale_monitor_subspace(&server, left);
	rename_workspace(&server, left_three, "3");
	rename_workspace(&server, right_two, "2");

	struct ipc_selector qualified = {
	    .present = true,
	    .ref = SEL_NAME,
	};
	snprintf(qualified.name, sizeof(qualified.name), "desk-right/2");
	CHECK(ipc_selector_resolve_subspace(&server, &qualified) == right_two);
	snprintf(qualified.name, sizeof(qualified.name), "next/2");
	CHECK(ipc_selector_resolve_subspace(&server, &qualified) == right_two);
	snprintf(qualified.name, sizeof(qualified.name), "focused/3");
	CHECK(ipc_selector_resolve_subspace(&server, &qualified) == left_three);
	snprintf(qualified.name, sizeof(qualified.name), "^2/2");
	CHECK(ipc_selector_resolve_subspace(&server, &qualified) == right_two);
	snprintf(qualified.name, sizeof(qualified.name), "^1/3");
	CHECK(ipc_selector_resolve_subspace(&server, &qualified) == left_three);

	/* .local must disambiguate duplicate names in favor of the focused
	 * monitor rather than returning the first global match. */
	rename_workspace(&server, left_three, "2");
	shale_focus_monitor(&server, right);
	struct ipc_selector local = {
	    .present = true,
	    .ref = SEL_NAME,
	    .local = true,
	};
	snprintf(local.name, sizeof(local.name), "2");
	CHECK(ipc_selector_resolve_subspace(&server, &local) == right_two);
	teardown(&server);
}

/* All outputs gone: relative subspace selectors resolve to nothing instead of crashing. */
static void test_next_prev_subspace_without_monitor(void) {
	struct shale_server server;
	memset(&server, 0, sizeof(server));
	struct ipc_selector next = sel_ref(SEL_NEXT);
	struct ipc_selector prev = sel_ref(SEL_PREV);
	CHECK(ipc_selector_resolve_subspace(&server, &next) == 0);
	CHECK(ipc_selector_resolve_subspace(&server, &prev) == 0);
}

/* All outputs gone: commands on the focused subspace fail, and the tree is empty. */
static void test_commands_without_monitor(void) {
	struct shale_server server;
	memset(&server, 0, sizeof(server));
	wl_list_init(&server.capture_toplevels);
	shale_config_init(&server);
	shale_rule_init(&server);
	struct {
		char *argv[3];
		int argc;
		bool ok;
	} cases[] = {
	    {{"subspace", "-l", "monocle"}, 3, false},
	    {{"node", "-f", "last"}, 3, false},
	    {{"node", "-f", "next"}, 3, false},
	    {{"node", "-f", "prev"}, 3, false},
	    {{"query", "-T"}, 2, true},
	};
	for (size_t i = 0; i < sizeof(cases) / sizeof(cases[0]); i++) {
		struct ipc_command cmd;
		char err[256];
		if (!ipc_parse(cases[i].argc, cases[i].argv, &cmd, err, sizeof(err))) {
			fprintf(stderr, "FAIL case %zu: parse: %s\n", i, err);
			failures++;
			continue;
		}
		struct ipc_response resp = ipc_exec(&server, &cmd);
		if (resp.ok != cases[i].ok) {
			fprintf(stderr, "FAIL case %zu (%s %s): ok %d\n", i, cases[i].argv[0],
				cases[i].argv[1], resp.ok);
			failures++;
		}
		if (cases[i].ok) {
			CHECK(resp.payload != NULL &&
			      strstr(resp.payload, "\"root\":null") != NULL);
		}
		free(resp.payload);
	}
	shale_rule_remove_all(&server);
	shale_config_finish(&server);
}

int main(void) {
	test_focused();
	test_directional();
	test_directional_uses_actual_focused_window();
	test_directional_filter_is_applied_during_search();
	test_directional_crosses_active_monitors();
	test_next_prev();
	test_biggest_with_filter();
	test_newest();
	test_negated_filter();
	test_name_lookup_by_id();
	test_subspace_monitor_selectors();
	test_subspace_index_selector();
	test_monitor_qualified_subspace_selector();
	test_next_prev_subspace_without_monitor();
	test_commands_without_monitor();

	if (failures > 0) {
		fprintf(stderr, "%d failure(s)\n", failures);
		return 1;
	}
	printf("test_selector: all tests passed\n");
	return 0;
}
