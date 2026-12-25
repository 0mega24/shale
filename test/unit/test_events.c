// SPDX-License-Identifier: BSD-2-Clause
/* With SHALE_CHECK_MODEL a turn that changed something without a mark aborts. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/resource.h>
#include <sys/wait.h>
#include <unistd.h>
#include <wlr/xwayland.h>

#include "lines.h"
#include "ipc/ipc.h"
#include "shale.h"

static int failures = 0;

#define CHECK(cond)                                                                                \
	do {                                                                                       \
		if (!(cond)) {                                                                     \
			fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond);            \
			failures++;                                                                \
		}                                                                                  \
	} while (0)

static void setup_server(struct shale_server *server) {
	*server = (struct shale_server){0};
	shale_config_init(server);
	wl_list_init(&server->capture_toplevels);
	wl_list_init(&server->recordings);
	wl_list_init(&server->copiers);
	wl_list_init(&server->outputs);
	shale_scratchpad_init(server);
	shale_placement_init(server);
	server->scene = wlr_scene_create();
	shale_anim_profile_store_init(server);
}

static void teardown_server(struct shale_server *server) {
	CHECK(shale_model_check(server));
	shale_placement_finish(server);
	wlr_scene_node_destroy(&server->scene->tree.node);
	shale_anim_profile_store_finish(server);
	shale_config_finish(server);
}

/* A tiled window on the subspace m shows. */
static void add_window(struct shale_server *server, struct shale_toplevel *t, shale_id m) {
	*t = (struct shale_toplevel){.server = server};
	t->scene_tree = wlr_scene_tree_create(&server->scene->tree);
	t->content_tree = wlr_scene_tree_create(t->scene_tree);
	shale_tree_insert_toplevel_on_subspace(server, t, shale_monitor_subspace(server, m));
}

/* A change for each kind of state record. Each one goes past the functions that mark. */
struct unmarked {
	const char *name;
	void (*change)(struct shale_server *server, struct shale_toplevel *window);
	unsigned int kinds;
	bool window;
};
static struct wlr_xwayland_surface client = {.class = (char *)"app"}; /* has no Wayland client */
static void change_nothing(struct shale_server *server, struct shale_toplevel *window) {
	(void)server;
	(void)window;
}
/* A name that no line has. */
static void rename_workspace(struct shale_server *server, shale_id subspace, const char *name) {
	struct shale_workspace *workspace =
	    shale_workspace_find(&server->model, shale_subspace_workspace(server, subspace));
	snprintf(workspace->name, sizeof(workspace->name), "%s", name);
}

static void change_monitor(struct shale_server *server, struct shale_toplevel *window) {
	(void)window;
	shale_monitor_set_name(&server->model, server->focused_monitor, "renamed");
}
static void change_workspace(struct shale_server *server, struct shale_toplevel *window) {
	(void)window;
	rename_workspace(server, shale_monitor_subspace(server, server->focused_monitor),
			 "renamed");
}
static void change_subspace(struct shale_server *server, struct shale_toplevel *window) {
	(void)window;
	shale_subspace_set_layout(&server->model,
				  shale_monitor_subspace(server, server->focused_monitor),
				  SHALE_LAYOUT_MONOCLE, NULL);
}
static void change_box(struct shale_server *server, struct shale_toplevel *window) {
	(void)server;
	window->box.x++;
}
static void change_title(struct shale_server *server, struct shale_toplevel *window) {
	(void)server;
	(void)window;
	client.title = (char *)"title";
}
static void unmap_window(struct shale_server *server, struct shale_toplevel *window) {
	(void)server;
	shale_placement_close_window(window);
}
static void destroy_window(struct shale_server *server, struct shale_toplevel *window) {
	(void)server;
	wl_list_remove(&window->capture_link);
	wl_list_init(&window->capture_link);
}
static const struct unmarked unmarked[] = {
    {"nothing", change_nothing, 0, false},
    {"monitor", change_monitor, SHALE_EVENTS_MONITORS, false},
    {"workspace", change_workspace, SHALE_EVENTS_WORKSPACES | SHALE_EVENTS_SUBSPACES, false},
    {"subspace", change_subspace, SHALE_EVENTS_SUBSPACES, false},
    {"box", change_box, 0, true},
    {"title", change_title, 0, true},
    {"window unmapped", unmap_window, 0, true},
    {"window destroyed", destroy_window, 0, true},
};

static bool turn_aborts(struct shale_server *server, struct shale_toplevel *window,
			const struct unmarked *row, bool mark) {
	pid_t child = fork();
	if (child == 0) {
		setrlimit(RLIMIT_CORE, &(struct rlimit){0});
		if (mark && row->window) { /* first: an unmap takes the id */
			shale_events_changed_window(window);
		} else if (mark) {
			shale_events_changed(server, row->kinds);
		}
		row->change(server, window);
		if (mark && row->change == destroy_window) {
			shale_events_forget_window(window);
			memset(window, 0xff, sizeof(*window));
		}
		wl_event_loop_dispatch(wl_display_get_event_loop(server->wl_display), 0);
		_exit(0);
	}
	int status = 0;
	CHECK(waitpid(child, &status, 0) == child);
	return WIFSIGNALED(status) && WTERMSIG(status) == SIGABRT;
}

int main(void) {
	struct shale_server s;
	struct wlr_output wlr = {.name = "A", .enabled = true, .scale = 1};
	struct shale_output out = {.server = &s, .wlr_output = &wlr};
	setup_server(&s);
	wl_list_insert(&s.outputs, &out.link);
	bind_output(&s, &out, wlr.name, (struct wlr_box){0, 0, 400, 300});
	struct wlr_output wlr_beside = {.name = "B", .enabled = true, .scale = 1};
	struct shale_output beside = {.server = &s, .wlr_output = &wlr_beside};
	wl_list_insert(&s.outputs, &beside.link);
	shale_id second =
	    bind_output(&s, &beside, wlr_beside.name, (struct wlr_box){400, 0, 400, 300});
	struct shale_toplevel window;
	add_window(&s, &window, s.focused_monitor);
	window.xwayland_surface = &client;
	/* The client is not real: it has its size already, so shale sends it nothing. */
	struct wlr_box bounds =
	    shale_subspace_layout_rect(&s, shale_monitor_subspace(&s, s.focused_monitor));
	window.last_bounds_width = bounds.width;
	window.last_bounds_height = bounds.height;
	wl_list_init(&s.popups);
	s.wl_display = wl_display_create();
	setenv("SHALE_CHECK_MODEL", "1", 1);
	shale_events_init(&s);
	wl_list_init(&s.capture_toplevels);
	wl_list_init(&s.recordings);
	wl_list_init(&s.copiers);
	wl_list_insert(&s.capture_toplevels, &window.capture_link);
	shale_events_changed_window(&window);
	wl_event_loop_dispatch(wl_display_get_event_loop(s.wl_display), 0);
	for (size_t i = 0; i < sizeof(unmarked) / sizeof(unmarked[0]); i++) {
		const struct unmarked *row = &unmarked[i];
		bool aborts = turn_aborts(&s, &window, row, false);
		if (aborts != (row->kinds != 0 || row->window) ||
		    turn_aborts(&s, &window, row, true)) {
			fprintf(stderr, "FAIL unmarked change: %s\n", row->name);
			failures++;
		}
	}
	/* In a row over two monitors a window is on another one than its subspace. */
	s.model.now.windows[shale_id_row(window.id)].monitor = second;
	shale_events_changed_window(&window);
	wl_event_loop_dispatch(wl_display_get_event_loop(s.wl_display), 0);
	CHECK(!turn_aborts(&s, &window, &unmarked[2], true));
	shale_model_update(&s.model);
	shale_events_finish(&s);
	wl_display_destroy(s.wl_display);
	teardown_server(&s);
	return failures != 0;
}
