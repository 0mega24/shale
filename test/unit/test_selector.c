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

static struct shale_node *make_leaf(uint32_t id, struct wlr_box box) {
	struct shale_node *n = calloc(1, sizeof(*n));
	n->id = id;
	n->rectangle = box;
	return n;
}

static struct shale_node *make_container(struct shale_node *a, struct shale_node *b,
					 enum shale_split_type type) {
	struct shale_node *n = calloc(1, sizeof(*n));
	n->split_type = type;
	n->split_ratio = 0.5;
	n->first_child = a;
	n->second_child = b;
	a->parent = n;
	b->parent = n;
	return n;
}

static void build_grid(struct shale_server *server) {
	struct shale_node *nw = make_leaf(1, (struct wlr_box){0, 0, 100, 100});
	struct shale_node *ne = make_leaf(2, (struct wlr_box){100, 0, 100, 100});
	struct shale_node *sw = make_leaf(3, (struct wlr_box){0, 100, 100, 100});
	struct shale_node *se = make_leaf(4, (struct wlr_box){100, 100, 100, 100});

	struct shale_node *west = make_container(nw, sw, TYPE_HORIZONTAL);
	struct shale_node *east = make_container(ne, se, TYPE_HORIZONTAL);
	struct shale_node *root = make_container(west, east, TYPE_VERTICAL);

	memset(server, 0, sizeof(*server));
	wl_list_init(&server->floating.entries);
	shale_config_init(server);
	shale_monitor_profile_store_init(server);
	shale_scratchpad_init(server);
	shale_placement_init(server);
	set_lines(server, "main A,eDP-1,any; two B,desk-right,any");
	static struct shale_output output;
	output = (struct shale_output){0};
	shale_monitor_bind_output(server, &output, "eDP-1", (struct wlr_box){0, 0, 200, 200});
	server->mon->subspace->root = root;
	server->mon->subspace->focus = nw;
	struct shale_node *nodes[] = {nw, ne, sw, se, west, east, root};
	for (size_t i = 0; i < sizeof(nodes) / sizeof(*nodes); i++) {
		nodes[i]->subspace = server->mon->subspace;
	}
}

static void free_tree(struct shale_node *n) {
	if (n == NULL) {
		return;
	}
	free_tree(n->first_child);
	free_tree(n->second_child);
	free(n);
}

static void teardown(struct shale_server *server) {
	struct shale_subspace *d;
	wl_list_for_each(d, &server->subspaces, line) {
		free_tree(d->root);
	}
	shale_placement_finish(server);
	shale_config_finish(server);
}

static struct ipc_selector sel_ref(enum ipc_sel_ref ref) {
	struct ipc_selector s = {0};
	s.present = true;
	s.ref = ref;
	return s;
}

static struct ipc_selector sel_dir(enum shale_dir dir) {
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
	struct shale_node *n = ipc_selector_resolve_node(&server, &s);
	CHECK(n != NULL && n->id == 1);
	teardown(&server);
}

static void test_directional(void) {
	struct shale_server server;
	build_grid(&server);
	struct ipc_selector east = sel_dir(DIR_EAST);
	struct shale_node *n = ipc_selector_resolve_node(&server, &east);
	CHECK(n != NULL && n->id == 2);

	struct ipc_selector south = sel_dir(DIR_SOUTH);
	n = ipc_selector_resolve_node(&server, &south);
	CHECK(n != NULL && n->id == 3);
	teardown(&server);
}

static void test_directional_uses_actual_focused_window(void) {
	struct shale_server server;
	build_grid(&server);
	struct shale_node *northeast = shale_tree_find_node(&server, 2);
	struct shale_toplevel focused = {.node = northeast};
	server.focused_toplevel = &focused;

	/* A client swap moves the focused window to a different leaf.
	 * Directional navigation must follow that window, not the subspace's
	 * stale leaf cache. */
	struct ipc_selector west = sel_dir(DIR_WEST);
	struct shale_node *n = ipc_selector_resolve_node(&server, &west);
	CHECK(n != NULL && n->id == 1);

	struct ipc_selector south = sel_dir(DIR_SOUTH);
	n = ipc_selector_resolve_node(&server, &south);
	CHECK(n != NULL && n->id == 4);
	teardown(&server);
}

static void test_directional_filter_is_applied_during_search(void) {
	struct shale_server server;
	build_grid(&server);
	struct shale_node floating_node = {
	    .id = 5,
	    .rectangle = {60, 10, 20, 20},
	};
	struct shale_toplevel floating_toplevel = {
	    .node = &floating_node,
	    .state = NODE_FLOATING,
	};
	struct shale_floating_entry entry = {
	    .toplevel = &floating_toplevel,
	    .subspace = server.mon->subspace,
	};
	floating_node.client = &floating_toplevel;
	floating_toplevel.floating_entry = &entry;
	wl_list_insert(server.floating.entries.prev, &entry.link);

	struct ipc_selector east = sel_dir(DIR_EAST);
	east.filter_count = 1;
	east.filters[0].filt = FILT_TILED;
	struct shale_node *n = ipc_selector_resolve_node(&server, &east);
	CHECK(n != NULL && n->id == 2);
	wl_list_remove(&entry.link);
	teardown(&server);
}

static void test_directional_crosses_active_monitors(void) {
	struct shale_server server;
	build_grid(&server);
	struct shale_subspace *grid = server.mon->subspace;
	struct shale_node *root = grid->root;
	struct shale_output output_a = {0};
	struct shale_output output_b = {0};
	struct shale_monitor *monitor_a =
	    shale_monitor_bind_output(&server, &output_a, "A", (struct wlr_box){0, 0, 200, 200});
	struct shale_monitor *monitor_b =
	    shale_monitor_bind_output(&server, &output_b, "B", (struct wlr_box){200, 0, 200, 200});
	struct shale_node *east = make_leaf(5, (struct wlr_box){200, 0, 200, 200});
	grid->root = root; /* core has no such tree, so the monitors took it away */
	monitor_b->subspace->root = east;
	east->subspace = monitor_b->subspace;
	monitor_b->subspace->focus = east;
	server.mon = monitor_a;
	server.mon->subspace->focus = shale_tree_find_node(&server, 2);

	struct ipc_selector selector = sel_dir(DIR_EAST);
	struct shale_node *n = ipc_selector_resolve_node(&server, &selector);
	CHECK(n == NULL);
	shale_config_set(&server, "navigation.cross_monitor", "true");
	n = ipc_selector_resolve_node(&server, &selector);
	CHECK(n == east);
	teardown(&server);
}

static void test_next_prev(void) {
	struct shale_server server;
	build_grid(&server);
	struct ipc_selector next = sel_ref(SEL_NEXT);
	struct shale_node *n = ipc_selector_resolve_node(&server, &next);
	CHECK(n != NULL && n->id == 3);

	struct ipc_selector prev = sel_ref(SEL_PREV);
	n = ipc_selector_resolve_node(&server, &prev);
	CHECK(n != NULL && n->id == 4);
	teardown(&server);
}

static void test_biggest_with_filter(void) {
	struct shale_server server;
	build_grid(&server);
	struct shale_node *se = shale_tree_find_node(&server, 4);
	se->rectangle.width = 500;
	se->rectangle.height = 500;

	struct ipc_selector big = sel_ref(SEL_BIGGEST);
	struct shale_node *n = ipc_selector_resolve_node(&server, &big);
	CHECK(n != NULL && n->id == 4);

	struct shale_toplevel window = {.node = se, .state = NODE_FLOATING};
	se->client = &window;
	struct ipc_selector big_tiled = sel_ref(SEL_BIGGEST);
	big_tiled.filter_count = 1;
	big_tiled.filters[0].filt = FILT_TILED;
	n = ipc_selector_resolve_node(&server, &big_tiled);
	CHECK(n != NULL && n->id != 4);
	teardown(&server);
}

static void test_negated_filter(void) {
	struct shale_server server;
	build_grid(&server);
	struct shale_node *se = shale_tree_find_node(&server, 4);
	struct shale_toplevel window = {.node = se, .flags = NODE_FLAG_URGENT};
	se->client = &window;

	struct ipc_selector s = sel_ref(SEL_FOCUSED);
	s.filter_count = 1;
	s.filters[0].filt = FILT_URGENT;
	s.filters[0].negate = true;
	struct shale_node *n = ipc_selector_resolve_node(&server, &s);
	CHECK(n != NULL && n->id == 1);
	teardown(&server);
}

static void test_name_lookup_by_id(void) {
	struct shale_server server;
	build_grid(&server);
	struct ipc_selector s = {0};
	s.present = true;
	s.ref = SEL_NAME;
	snprintf(s.name, sizeof(s.name), "0x3");
	struct shale_node *n = ipc_selector_resolve_node(&server, &s);
	CHECK(n != NULL && n->id == 3);
	teardown(&server);
}

static void test_subspace_monitor_selectors(void) {
	struct shale_server server;
	build_grid(&server);

	struct ipc_selector focused = sel_ref(SEL_FOCUSED);
	CHECK(ipc_selector_resolve_subspace_ptr(&server, &focused));
	CHECK(ipc_selector_resolve_monitor_ptr(&server, &focused));
	struct ipc_selector newest = sel_ref(SEL_NEWEST); /* only of a node */
	CHECK(!ipc_selector_resolve_subspace_ptr(&server, &newest));
	CHECK(!ipc_selector_resolve_monitor_ptr(&server, &newest));
	CHECK(shale_focused_monitor(&server) == server.mon);
	CHECK(shale_focused_subspace(&server) == server.mon->subspace);
	CHECK(server.mon->subspace->monitor == server.mon);

	struct ipc_selector by_name = {0};
	by_name.present = true;
	by_name.ref = SEL_NAME;
	snprintf(by_name.name, sizeof(by_name.name), "main");
	CHECK(ipc_selector_resolve_subspace_ptr(&server, &by_name));

	struct ipc_selector wrong_name = {0};
	wrong_name.present = true;
	wrong_name.ref = SEL_NAME;
	snprintf(wrong_name.name, sizeof(wrong_name.name), "nonexistent");
	CHECK(!ipc_selector_resolve_subspace_ptr(&server, &wrong_name));
	teardown(&server);
}

static void test_subspace_index_selector(void) {
	struct shale_server server;
	build_grid(&server);
	struct shale_subspace *first = server.mon->subspace_head;
	struct shale_subspace *second = shale_placement_find(&server, "two");

	struct ipc_selector one = {0};
	one.present = true;
	one.ref = SEL_NAME;
	snprintf(one.name, sizeof(one.name), "^1");
	CHECK(ipc_selector_resolve_subspace_ptr(&server, &one) == first);

	struct ipc_selector two = {0};
	two.present = true;
	two.ref = SEL_NAME;
	snprintf(two.name, sizeof(two.name), "^2");
	CHECK(ipc_selector_resolve_subspace_ptr(&server, &two) == second);

	struct ipc_selector missing = {0};
	missing.present = true;
	missing.ref = SEL_NAME;
	snprintf(missing.name, sizeof(missing.name), "^3");
	CHECK(ipc_selector_resolve_subspace_ptr(&server, &missing) == NULL);
	teardown(&server);
}

static void test_monitor_qualified_subspace_selector(void) {
	struct shale_server server;
	build_grid(&server);
	struct shale_node *root = server.mon->subspace->root;
	struct shale_monitor *left = server.mon;
	struct shale_output out_right = {0};
	struct shale_monitor *right = shale_monitor_bind_output(&server, &out_right, "desk-right",
								(struct wlr_box){200, 0, 200, 200});
	left->subspace->root = root; /* core has no such tree, so the monitor took it away */
	struct shale_subspace *right_two = right->subspace;
	snprintf(left->subspace->name, sizeof(left->subspace->name), "3");
	snprintf(right_two->name, sizeof(right_two->name), "2");

	struct ipc_selector qualified = {
	    .present = true,
	    .ref = SEL_NAME,
	};
	snprintf(qualified.name, sizeof(qualified.name), "desk-right/2");
	CHECK(ipc_selector_resolve_subspace_ptr(&server, &qualified) == right_two);
	snprintf(qualified.name, sizeof(qualified.name), "next/2");
	CHECK(ipc_selector_resolve_subspace_ptr(&server, &qualified) == right_two);
	snprintf(qualified.name, sizeof(qualified.name), "focused/3");
	CHECK(ipc_selector_resolve_subspace_ptr(&server, &qualified) == left->subspace);
	snprintf(qualified.name, sizeof(qualified.name), "^2/2");
	CHECK(ipc_selector_resolve_subspace_ptr(&server, &qualified) == right_two);
	snprintf(qualified.name, sizeof(qualified.name), "^1/3");
	CHECK(ipc_selector_resolve_subspace_ptr(&server, &qualified) == left->subspace);

	/* .local must disambiguate duplicate names in favor of the focused
	 * monitor rather than returning the first global match. */
	snprintf(left->subspace->name, sizeof(left->subspace->name), "2");
	server.mon = right;
	struct ipc_selector local = {
	    .present = true,
	    .ref = SEL_NAME,
	    .local = true,
	};
	snprintf(local.name, sizeof(local.name), "2");
	CHECK(ipc_selector_resolve_subspace_ptr(&server, &local) == right_two);
	teardown(&server);
}

/* All outputs gone: relative subspace selectors resolve to nothing instead of crashing. */
static void test_next_prev_subspace_without_monitor(void) {
	struct shale_server server;
	memset(&server, 0, sizeof(server));
	struct ipc_selector next = sel_ref(SEL_NEXT);
	struct ipc_selector prev = sel_ref(SEL_PREV);
	CHECK(ipc_selector_resolve_subspace_ptr(&server, &next) == NULL);
	CHECK(ipc_selector_resolve_subspace_ptr(&server, &prev) == NULL);
}

/* All outputs gone: commands on the focused subspace fail, and the state dump shows an empty tree.
 */
static void test_commands_without_monitor(void) {
	struct shale_server server;
	memset(&server, 0, sizeof(server));
	wl_list_init(&server.floating.entries);
	shale_config_init(&server);
	shale_rule_init(&server);
	wl_list_init(&server.hkd.bindings); /* the dump only lists them */
	struct {
		char *argv[3];
		int argc;
		enum ipc_status status;
	} cases[] = {
	    {{"subspace", "-l", "monocle"}, 3, IPC_EXEC_ERROR},
	    {{"node", "-f", "last"}, 3, IPC_EXEC_ERROR},
	    {{"node", "-f", "next"}, 3, IPC_EXEC_ERROR},
	    {{"node", "-f", "prev"}, 3, IPC_EXEC_ERROR},
	    {{"wm", "-d"}, 2, IPC_OK},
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
		if (resp.status != cases[i].status) {
			fprintf(stderr, "FAIL case %zu (%s %s): status %d\n", i, cases[i].argv[0],
				cases[i].argv[1], resp.status);
			failures++;
		}
		if (cases[i].status == IPC_OK) {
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
