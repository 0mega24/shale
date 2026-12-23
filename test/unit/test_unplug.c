/* shale-y9w.6: when the last output leaves, each subspace and window stays, whatever its line says,
 * and the outputs that come back take their subspaces again. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/resource.h>
#include <sys/wait.h>
#include <unistd.h>

#include "ipc/ipc.h"
#include "lines.h"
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
	shale_monitor_profile_store_init(server);
	wl_list_init(&server->floating.entries);
	wl_list_init(&server->ipc.connections);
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

/* The only leaf of the tree of d, or its root. */
static shale_id root_of(struct shale_server *server, const struct shale_subspace *d) {
	return shale_core_subspace_find_root(&server->model, d->id).id;
}

/* A tiled window on the subspace m shows. */
static void add_window(struct shale_server *server, struct shale_toplevel *t,
		       struct shale_monitor *m) {
	*t = (struct shale_toplevel){.server = server};
	t->scene_tree = wlr_scene_tree_create(&server->scene->tree);
	t->content_tree = wlr_scene_tree_create(t->scene_tree);
	shale_tree_insert_toplevel_on_subspace(server, t, m->subspace);
}

static bool in_list(struct shale_server *s, struct shale_monitor *want) {
	for (struct shale_monitor *m = s->mon_head; m != NULL; m = m->next) {
		if (m == want) {
			return true;
		}
	}
	return false;
}

/* The focused monitor is in the list, and has an output when any monitor has one. */
static void check_focused_monitor(struct shale_server *s) {
	CHECK(s->mon != NULL && in_list(s, s->mon));
	if (s->mon == NULL) {
		return;
	}
	for (struct shale_monitor *m = s->mon_head; m != NULL; m = m->next) {
		CHECK(m->output == NULL || s->mon->output != NULL);
	}
}

/* What the lines say after the own monitor of a subspace. */
static const struct row {
	const char *name;
	const char *lines;
	bool parks; /* no other monitor takes them */
} rows[] = {
    {"only its own monitor", "1 A; 2 B", true},
    {"then any", "1 A,any; 2 B,any", false},
    {"then the other one", "1 A,B; 2 B,A", false},
    {"a subspace for each external monitor", "1 @any", false},
};

static const char *const names[3] = {"A", "B", "C"}; /* no line names C */

/* Bind output i, which gives it its subspaces. */
static struct shale_monitor *plug(struct shale_server *s, struct shale_output *out, int i) {
	*out = (struct shale_output){0};
	return shale_monitor_bind_output(
	    s, out, names[i], (struct wlr_box){i * 400, 0, 400 - i * 100, 300 - i * 100});
}

/* Remove A and B in the given order, plug in C first when stranger is set, then plug A and B
 * back in the same order. */
static void run(const struct row *row, int first, bool stranger) {
	struct shale_server s;
	struct shale_output out[3];
	struct shale_toplevel t[2];
	struct shale_monitor *m[2];
	setup_server(&s);
	set_lines(&s, row->lines);
	for (int i = 0; i < 2; i++) {
		m[i] = plug(&s, &out[i], i);
		add_window(&s, &t[i], m[i]);
	}
	shale_monitor_focus(&s, m[first]);
	CHECK(shale_model_check(&s));

	int order[2] = {first, 1 - first};
	struct wlr_box boxes[2] = {0};
	for (int k = 0; k < 2; k++) {
		boxes[0] = t[0].box;
		boxes[1] = t[1].box;
		shale_monitor_unbind_output(&s, out[order[k]].monitor);
		CHECK(shale_model_check(&s));
		check_focused_monitor(&s);
	}
	/* With no monitor a window keeps its box. */
	CHECK(wlr_box_equal(&boxes[0], &t[0].box));
	CHECK(wlr_box_equal(&boxes[1], &t[1].box));
	/* The placeholder: no output anywhere, every client kept. */
	for (struct shale_monitor *p = s.mon_head; p != NULL; p = p->next) {
		CHECK(p->output == NULL);
		/* A live monitor can have its area now, and a point there is on that one. */
		CHECK(shale_monitor_at(&s, p->rectangle.x + 1, p->rectangle.y + 1) == NULL);
	}
	for (int i = 0; i < 2; i++) {
		struct shale_monitor *tm = shale_toplevel_monitor(&s, &t[i]);
		CHECK(tm != NULL && in_list(&s, tm));
	}

	if (stranger) {
		struct shale_monitor *c = plug(&s, &out[2], 2);
		CHECK(shale_model_check(&s));
		check_focused_monitor(&s);
		/* shale-lee: the only live monitor takes every client of the placeholders. */
		for (int i = 0; i < 2; i++) {
			CHECK(shale_toplevel_monitor(&s, &t[i]) == c);
		}
		CHECK(c->subspace != NULL && root_of(&s, c->subspace) != 0);
	}
	for (int k = 0; k < 2; k++) {
		plug(&s, &out[order[k]], order[k]);
		CHECK(shale_model_check(&s));
		check_focused_monitor(&s);
	}
	/* Every client is on a monitor with an output again. */
	for (int i = 0; i < 2; i++) {
		struct shale_monitor *tm = shale_toplevel_monitor(&s, &t[i]);
		CHECK(tm != NULL && tm->output != NULL);
		CHECK(tm == out[i].monitor);
	}
	teardown_server(&s);
}

/* A subspace that comes to the monitor of another part of its workspace is shown beside it. Each
 * keeps its own tree, so the replug takes it back as it was. */
enum then { REPLUG, SWAP_REPLUG, RELOAD_REPLUG };
static void run_beside(enum then then) {
	static const char lines[] = "1 A; 1 B,A; 2 B,A";
	struct shale_server s;
	struct shale_output out[2];
	struct shale_toplevel t[3];
	struct shale_monitor *m[2];
	setup_server(&s);
	set_lines(&s, lines);
	for (int i = 0; i < 2; i++) {
		m[i] = plug(&s, &out[i], i);
	}
	struct shale_subspace *other = shale_placement_find(&s, "2");
	struct shale_subspace *main1 = m[0]->subspace, *side1 = m[1]->subspace;
	add_window(&s, &t[0], m[0]);
	add_window(&s, &t[1], m[1]);
	add_window(&s, &t[2], m[1]);
	shale_id root = root_of(&s, side1);
	shale_monitor_focus(&s, m[0]);

	shale_monitor_unbind_output(&s, out[1].monitor);
	CHECK(shale_model_check(&s));
	CHECK(main1->monitor == m[0] && side1->monitor == m[0] && other->monitor == m[0]);
	CHECK(shale_subspace_shown(main1) && shale_subspace_shown(side1) &&
	      !shale_subspace_shown(other));
	CHECK(m[0]->subspace == main1 && root_of(&s, side1) == root &&
	      root_of(&s, main1) == t[0].id);
	/* Each has the half of the monitor, and a point there finds it. */
	CHECK(main1->area.width == 200 && side1->area.width == 200 && side1->area.x == 200);
	CHECK(t[1].box.x >= 200 && t[0].box.x < 200);
	CHECK(shale_subspace_at(&s, 10, 10) == main1 && shale_subspace_at(&s, 390, 10) == side1);

	if (then == SWAP_REPLUG) { /* the windows change places, the subspaces stay */
		char err[64];
		CHECK(shale_subspace_swap(&s, main1, side1, err, sizeof(err)));
		CHECK(root_of(&s, main1) == root && root_of(&s, side1) == t[0].id);
		CHECK(t[1].box.x < 200 && t[0].box.x >= 200);
	} else if (then == RELOAD_REPLUG) {
		set_lines(&s, lines);
		CHECK(shale_subspace_shown(main1) && shale_subspace_shown(side1));
		CHECK(root_of(&s, side1) == root && root_of(&s, main1) == t[0].id);
	}
	out[1] = (struct shale_output){0};
	CHECK(plug(&s, &out[1], 1) == m[1]);
	CHECK(shale_model_check(&s));
	CHECK(side1->monitor == m[1] && main1->monitor == m[0]);
	CHECK(shale_subspace_shown(main1) && m[1]->subspace == side1);
	CHECK(root_of(&s, then == SWAP_REPLUG ? main1 : side1) == root);
	CHECK(wlr_box_empty(&main1->area) && wlr_box_empty(&side1->area));
	teardown_server(&s);
}

/* shale-abk6.15: a floating window goes back to its place when its monitor returns. Each box is
 * from the corner of its monitor. A is 400x300, B 300x200 and C 200x100, and a box is scaled. */
static const struct place_row {
	const char *name;
	int start;	       /* the monitor of the window */
	int home;	       /* another one: start goes, and a command moves the window there */
	struct wlr_box before; /* there, before home goes and returns; empty: where it is */
	struct wlr_box
	    changed; /* what the client or the user makes of the box on A; empty: nothing */
	struct wlr_box after;
	enum {
		STAYS,
		SWAPS,	/* start is parked, and a swap brings the subspace of the window */
		STICKS, /* it is sticky, so it is in the subspace that A shows, which is at home */
		PARKS,	/* A goes too, while only C is there, which the workspace does not list */
	} way;
} places[] = {
    {"nothing changed", 1, 1, {100, 50, 100, 100}, {0}, {100, 50, 100, 100}, STAYS},
    {"the client took another size",
     1,
     1,
     {100, 50, 100, 100},
     {135, 79, 96, 92}, /* the same centre as its box on A, 133,75 100x100 */
     {102, 54, 96, 92},
     STAYS},
    {"the client of a sticky window took another size",
     1,
     1,
     {100, 50, 100, 100},
     {135, 79, 96, 92},
     {102, 54, 96, 92},
     STICKS},
    {"the client took another size, and then no monitor of the workspace is left",
     1,
     1,
     {100, 50, 100, 100},
     {135, 79, 96, 92},
     {102, 54, 96, 92},
     PARKS},
    {"the user moved it, and then no monitor of the workspace is left",
     1,
     1,
     {100, 50, 100, 100},
     {10, 10, 100, 100},
     {7, 6, 100, 100},
     PARKS},
    {"it hangs over the edge", 1, 1, {-20, 50, 100, 100}, {0}, {-20, 50, 100, 100}, STAYS},
    {"the user moved it", 1, 1, {100, 50, 100, 100}, {10, 10, 100, 100}, {7, 6, 100, 100}, STAYS},
    {"the user moved it to a third monitor",
     1,
     2,
     {60, 0, 100, 100},
     {0},
     {60, 0, 100, 100},
     STAYS},
    {"a third monitor, the same share", 2, 0, {0}, {0}, {100, 0, 100, 100}, STAYS},
    {"swapped to its subspace, the same share", 2, 1, {0}, {0}, {75, 0, 100, 100}, SWAPS},
};

static void run_place(const struct place_row *row) {
	struct shale_server s;
	struct shale_output out[3];
	struct shale_toplevel t = {.server = &s};
	struct shale_monitor *m[3];
	setup_server(&s);
	set_lines(&s, row->way == SWAPS	  ? "1 A,any; 2 B,any; 3 C"
		      : row->way == PARKS ? "1 A; 2 B,A; 3 C"
					  : "1 A,any; 2 B,any; 3 C,any");
	for (int i = 0; i < 3; i++) {
		m[i] = i < 2 || row->start != row->home ? plug(&s, &out[i], i) : NULL;
	}
	struct shale_monitor *start = m[row->start], *home = m[row->home];
	struct shale_monitor *host = start == home ? m[0] : m[3 - row->start - row->home];
	shale_monitor_focus(&s, host);
	shale_config_set(&s, "monitor.primary", host->name);
	t.scene_tree = wlr_scene_tree_create(&s.scene->tree);
	shale_tree_add_floating_toplevel_on_subspace(
	    &s, &t, start->subspace, (struct wlr_box){start->rectangle.x + 50, 0, 100, 100}, false);
	if (t.subspace == NULL) {
		CHECK(!"the window is missing");
		return;
	}
	if (row->way == SWAPS) {
		char err[64];
		shale_monitor_unbind_output(&s, start);
		CHECK(shale_subspace_swap(&s, start->subspace, home->subspace, err, sizeof(err)));
		CHECK(shale_toplevel_monitor(&s, &t) == home);
	} else if (start != home) {
		shale_monitor_unbind_output(&s, start);
		CHECK(shale_toplevel_monitor(&s, &t) == host);
		CHECK(shale_tree_move_toplevel_to_subspace(&s, &t, home->subspace));
	}
	struct wlr_box *box = &t.box;
	if (!wlr_box_empty(&row->before)) {
		*box = row->before;
		box->x += home->rectangle.x;
	}
	t.flags = row->way == STICKS ? NODE_FLAG_STICKY : 0;
	shale_monitor_unbind_output(&s, home);
	CHECK(shale_toplevel_monitor(&s, &t) == host);
	if (!wlr_box_empty(&row->changed)) {
		*box = row->changed;
	}
	if (row->way == PARKS) {
		plug(&s, &out[2], 2);
		shale_monitor_unbind_output(&s, m[0]);
	}
	struct shale_monitor *back = plug(&s, &out[row->home], row->home);
	CHECK(shale_toplevel_monitor(&s, &t) == back);
	struct wlr_box got = {box->x - back->rectangle.x, box->y, box->width, box->height};
	if (!wlr_box_equal(&got, &row->after)) {
		fprintf(stderr, "FAIL %s: at %d,%d %dx%d\n", row->name, got.x, got.y, got.width,
			got.height);
		failures++;
	}
	shale_tree_remove_toplevel(&s, &t);
	teardown_server(&s);
}

/* shale-y9w.3.1: a dock gives a monitor another connector after a replug. The EDID (make, model,
 * serial) names the monitor, so its windows, shown subspace and focus come home. */
struct replug {
	const char *name;
	bool serials;
	bool both;	     /* the second monitor leaves too, after the first */
	const char *back[2]; /* the connectors after the replug; they were DP-3 and DP-4 */
	const char *home[2]; /* without a serial: who has the windows of the first and second */
};

static const struct replug replugs[] = {
    {"new connector", true, false, {"DP-5", "DP-4"}, {NULL, NULL}},
    {"new connectors, both", true, true, {"DP-5", "DP-6"}, {NULL, NULL}},
    {"swapped connectors", true, true, {"DP-4", "DP-3"}, {NULL, NULL}},
    {"swapped connectors, no serial", false, true, {"DP-4", "DP-3"}, {"DP-3", "DP-4"}},
    {"new connectors, no serial", false, true, {"DP-5", "DP-6"}, {NULL, NULL}},
};

static struct shale_monitor *plug_edid(struct shale_server *s, struct shale_output *out,
				       struct wlr_output *wlr, int i) {
	*out = (struct shale_output){.server = s, .wlr_output = wlr};
	return shale_monitor_bind_output(s, out, wlr->name, (struct wlr_box){i * 400, 0, 400, 300});
}

/* The lines name the identities of the monitors. With `shared` the three have subspaces of the same
 * two workspaces, else each has its own two. */
static void set_replug_lines(struct shale_server *s, const struct row *row, bool shared,
			     char identities[3][256]) {
	char text[1024];
	size_t len = 0;
	for (int w = 1; w < 3; w++) {
		for (int i = 0; i < 3; i++) {
			char workspace[8], next[72] = "";
			snprintf(workspace, sizeof(workspace), shared ? "%d" : "%d%c", w, 'a' + i);
			if (!row->parks && i > 0) {
				snprintf(next, sizeof(next), ",%s", identities[i - 1]);
			}
			len += (size_t)snprintf(text + len, sizeof(text) - len, "%s %s%s%s;",
						workspace, identities[i], next,
						row->parks ? "" : ",any");
		}
	}
	set_lines(s, text);
}

static void run_replug(const struct row *row, const struct replug *r, bool shared, int order) {
	static const char *const connectors[3] = {"eDP-1", "DP-3", "DP-4"};
	struct shale_server s;
	struct shale_output out[3];
	struct wlr_output wlr[3];
	struct shale_toplevel t[3][2];
	struct shale_monitor *m[3];
	struct shale_subspace *shown[3];
	char identities[3][256];
	setup_server(&s);
	for (int i = 0; i < 3; i++) {
		char *serial = i == 1 ? "S1" : "S2";
		wlr[i] = (struct wlr_output){.name = (char *)connectors[i],
					     .make = "DEL",
					     .model = i == 0 ? "PANEL" : "U2720Q",
					     .serial = r->serials || i == 0 ? serial : NULL,
					     .enabled = true};
		snprintf(identities[i], sizeof(identities[i]), "DEL:%s:%s", wlr[i].model,
			 wlr[i].serial != NULL ? wlr[i].serial : wlr[i].name);
	}
	set_replug_lines(&s, row, shared, identities);
	for (int i = 0; i < 3; i++) {
		m[i] = plug_edid(&s, &out[i], &wlr[i], i);
	}
	for (int i = 0; i < 3; i++) {
		shale_placement_focus_subspace(&s, m[i]->subspace_head);
		add_window(&s, &t[i][0], m[i]);
	}
	for (int i = 0; i < 3; i++) {
		shown[i] = m[i]->subspace_head->next;
		shale_placement_focus_subspace(&s, shown[i]);
		add_window(&s, &t[i][1], m[i]);
	}
	bool named = shared && r->serials && row->parks;
	if (named) {
		snprintf(m[2]->name, sizeof(m[2]->name), "mine");
	}
	shale_monitor_focus(&s, m[1]);
	shale_placement_focus_window(&t[1][1]);

	for (int i = 1; i < 2 + r->both; i++) {
		shale_monitor_unbind_output(&s, out[i].monitor);
		CHECK(shale_model_check(&s));
		check_focused_monitor(&s);
	}
	for (int k = 0; k < 1 + r->both; k++) {
		int i = r->both && order == 1 ? 2 - k : 1 + k;
		wlr[i].name = (char *)r->back[i - 1];
		m[i] = plug_edid(&s, &out[i], &wlr[i], i);
		CHECK(shale_model_check(&s));
		check_focused_monitor(&s);
		/* The name is the connector, unless the user gave one. */
		CHECK(strcmp(m[i]->name, named && i == 2 ? "mine" : r->back[i - 1]) == 0);
	}
	for (int i = 1; i < 3; i++) {
		/* A monitor with another identity is a new one: the subspaces wait for the old one,
		 * until the lines name the new one. */
		if (!r->serials && r->home[i - 1] == NULL && row->parks) {
			CHECK(shale_toplevel_monitor(&s, &t[i][0])->output == NULL);
			snprintf(identities[i], sizeof(identities[i]), "%s", m[i]->identity);
			set_replug_lines(&s, row, shared, identities);
			CHECK(shale_toplevel_monitor(&s, &t[i][0]) == m[shared ? 0 : i]);
		}
		for (int w = 0; w < 2; w++) {
			struct shale_monitor *tm = shale_toplevel_monitor(&s, &t[i][w]);
			CHECK(tm != NULL && in_list(&s, tm) && tm->output != NULL);
			if (r->serials) {
				CHECK(tm == m[i]);
			} else if (r->home[i - 1] != NULL) {
				CHECK(tm != NULL && strcmp(tm->connector, r->home[i - 1]) == 0);
			}
		}
		if (r->serials) {
			CHECK(m[i]->subspace == shown[i]);
			CHECK(shale_core_subspace_find_chosen(&s.model, shown[i]->id).id ==
			      t[i][1].id);
		}
	}
	teardown_server(&s);
}

/* shale-b56h.1: with SHALE_CHECK_MODEL a turn that changed something without a mark aborts, for
 * each kind of state record. Each change below goes past the functions that mark. */
struct unmarked {
	const char *name;
	void (*change)(struct shale_server *server, struct shale_toplevel *window);
	unsigned int kinds;
	bool window;
};
static struct wlr_xdg_toplevel client = {.app_id = (char *)"app"};
static void change_nothing(struct shale_server *server, struct shale_toplevel *window) {
	(void)server;
	(void)window;
}
static void change_monitor(struct shale_server *server, struct shale_toplevel *window) {
	(void)window;
	snprintf(server->mon->name, sizeof(server->mon->name), "renamed");
}
static void change_workspace(struct shale_server *server, struct shale_toplevel *window) {
	(void)window;
	snprintf(server->mon->subspace->name, sizeof(server->mon->subspace->name), "renamed");
}
static void change_subspace(struct shale_server *server, struct shale_toplevel *window) {
	(void)window;
	shale_core_subspace_set_layout(&server->model, server->mon->subspace->id,
				       SHALE_LAYOUT_MONOCLE);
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
	window->subspace = NULL;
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
		row->change(server, window);
		if (mark && row->window) {
			shale_events_mark_window(window);
			if (row->change == destroy_window) {
				shale_events_forget_window(window);
				memset(window, 0xff, sizeof(*window));
			}
		} else if (mark) {
			shale_events_mark(server, row->kinds);
		}
		wl_event_loop_dispatch(wl_display_get_event_loop(server->wl_display), 0);
		_exit(0);
	}
	int status = 0;
	CHECK(waitpid(child, &status, 0) == child);
	return WIFSIGNALED(status) && WTERMSIG(status) == SIGABRT;
}

static void run_unmarked(void) {
	struct shale_server s;
	struct shale_output out;
	struct wlr_output wlr = {.name = "A", .enabled = true, .scale = 1};
	setup_server(&s);
	plug_edid(&s, &out, &wlr, 0);
	struct shale_toplevel window;
	add_window(&s, &window, s.mon);
	window.xdg_toplevel = &client;
	/* The client is not real: it has its size already, so shale sends it nothing. */
	struct wlr_box bounds = shale_subspace_layout_rect(s.mon->subspace);
	window.last_bounds_width = bounds.width;
	window.last_bounds_height = bounds.height;
	wl_list_init(&s.popups);
	s.wl_display = wl_display_create();
	setenv("SHALE_CHECK_MODEL", "1", 1);
	shale_events_init(&s);
	wl_list_init(&s.capture_toplevels);
	wl_list_insert(&s.capture_toplevels, &window.capture_link);
	shale_events_mark_window(&window);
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
	shale_events_finish(&s);
	wl_display_destroy(s.wl_display);
	teardown_server(&s);
}

int main(void) {
	for (size_t i = 0; i < sizeof(places) / sizeof(places[0]); i++) {
		run_place(&places[i]);
	}
	run_unmarked();
	run_beside(REPLUG);
	run_beside(SWAP_REPLUG);
	run_beside(RELOAD_REPLUG);
	for (size_t r = 0; r < sizeof(rows) / sizeof(rows[0]); r++) {
		for (int first = 0; first < 2; first++) {
			for (int stranger = 0; stranger < 2; stranger++) {
				int before = failures;
				run(&rows[r], first, stranger);
				if (failures != before) {
					fprintf(stderr, "^ %s, %s first%s\n", rows[r].name,
						names[first], stranger ? ", stranger" : "");
				}
			}
		}
	}
	/* Without the line for each monitor: that one is for ports, not for identities. */
	for (size_t n = 0; n < 60; n++) {
		const struct row *row = &rows[n / 20];
		const struct replug *replug = &replugs[n % 5];
		bool shared = n / 5 % 2 != 0;
		int order = (int)(n / 10 % 2), before = failures;
		run_replug(row, replug, shared, order);
		if (failures != before) {
			fprintf(stderr, "^ %s, %s%s, order %d\n", row->name, replug->name,
				shared ? ", shared workspaces" : "", order);
		}
	}
	if (failures != 0) {
		fprintf(stderr, "%d failure(s)\n", failures);
		return 1;
	}
	return 0;
}
