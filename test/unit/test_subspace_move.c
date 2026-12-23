/* A subspace brings its tiled, floating and fullscreen windows along when it goes to a monitor of
 * another size: its own one left or came back, or its line changed. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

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

static void free_tree(struct shale_node *n) {
	if (n == NULL) {
		return;
	}
	free_tree(n->first_child);
	free_tree(n->second_child);
	free(n->presel);
	free(n);
}

static void setup_server(struct shale_server *server) {
	*server = (struct shale_server){0};
	shale_config_init(server);
	shale_monitor_profile_store_init(server);
	wl_list_init(&server->floating.entries);
	wl_list_init(&server->ipc.connections);
	wl_list_init(&server->outputs);
	wl_list_init(&server->rules.rules);
	shale_scratchpad_init(server);
	shale_placement_init(server);
	server->scene = wlr_scene_create();
	shale_anim_profile_store_init(server);
}

static void teardown_server(struct shale_server *server) {
	CHECK(shale_model_check(server));
	struct shale_subspace *d;
	wl_list_for_each(d, &server->subspaces, line) {
		free_tree(d->root);
	}
	shale_placement_finish(server);
	wlr_scene_node_destroy(&server->scene->tree.node);
	shale_anim_profile_store_finish(server);
	shale_config_finish(server);
}

enum kind { TILED, FLOATING, FULLSCREEN };

/* A window of the given kind on subspace d. */
static void add_window(struct shale_server *server, struct shale_toplevel *t,
		       struct shale_subspace *d, enum kind kind) {
	struct shale_monitor *m = d->monitor;
	struct shale_subspace *shown = m->subspace;
	struct shale_monitor *mon = server->mon;
	shale_placement_show(server, d);
	server->mon = m;
	shale_tree_insert_receptacle(server);
	*t = (struct shale_toplevel){.server = server, .node = d->root};
	t->node->client = t;
	t->scene_tree = wlr_scene_tree_create(&server->scene->tree);
	if (kind == FLOATING) {
		CHECK(shale_tree_float_toplevel(server, t));
	} else if (kind == FULLSCREEN) {
		shale_tree_set_fullscreen(server, t, true);
	}
	shale_placement_show(server, shown);
	server->mon = mon;
}

/* A hide animation keeps the node enabled until it ends. */
static bool shown(struct shale_toplevel *t) {
	return t->scene_tree->node.enabled && !shale_toplevel_hiding(t);
}

static bool box_inside(struct wlr_box r, struct wlr_box m) {
	return r.x >= m.x && r.y >= m.y && r.x + r.width <= m.x + m.width &&
	       r.y + r.height <= m.y + m.height;
}

/* Monitors A, B and C, each of a different size. */
struct fixture {
	struct shale_server server;
	struct shale_output out[3];
	struct shale_monitor *a, *b, *c;
	struct shale_subspace *a1, *b1, *b2, *b3;
	struct shale_toplevel ta, tiled, floating, full;
};

/* b1 to b3 are on the first monitor of the list that is there. */
static void set_side(struct fixture *f, const char *monitors) {
	char text[256];
	snprintf(text, sizeof(text), "a1 A,any; b1 %s; b2 %s; b3 %s; c1 C,any", monitors, monitors,
		 monitors);
	set_lines(&f->server, text);
	f->a1 = shale_placement_find(&f->server, "a1");
	f->b1 = shale_placement_find(&f->server, "b1");
	f->b2 = shale_placement_find(&f->server, "b2");
	f->b3 = shale_placement_find(&f->server, "b3");
}

static void fixture_init(struct fixture *f, const char *monitors) {
	*f = (struct fixture){0};
	struct shale_server *s = &f->server;
	setup_server(s);
	f->a = shale_monitor_bind_output(s, &f->out[0], "A", (struct wlr_box){0, 0, 400, 300});
	f->b = shale_monitor_bind_output(s, &f->out[1], "B", (struct wlr_box){400, 0, 300, 200});
	f->c = shale_monitor_bind_output(s, &f->out[2], "C", (struct wlr_box){700, 0, 200, 150});
	set_side(f, monitors);
	add_window(s, &f->ta, f->a1, TILED);
	add_window(s, &f->tiled, f->b1, TILED);
	add_window(s, &f->floating, f->b2, FLOATING);
	add_window(s, &f->full, f->b3, FULLSCREEN);
	s->mon = f->a;
	CHECK(shale_model_check(s));
}

static void fixture_finish(struct fixture *f) {
	shale_tree_remove_floating_toplevel(&f->server, &f->floating);
	shale_tree_remove_floating_toplevel(&f->server, &f->full);
	teardown_server(&f->server);
}

/* Show subspace d on its monitor, as 'subspace -f' does without the keyboard. */
static void show(struct shale_server *s, struct shale_subspace *d) { shale_placement_show(s, d); }

/* The side windows sit on m, and show only on the subspace m shows. */
static void check_side_on(struct fixture *f, struct shale_monitor *m) {
	struct shale_server *s = &f->server;
	CHECK(f->b1->monitor == m && f->b2->monitor == m && f->b3->monitor == m);
	CHECK(shale_toplevel_monitor(s, &f->tiled) == m);
	CHECK(shale_toplevel_monitor(s, &f->floating) == m);
	CHECK(shale_toplevel_monitor(s, &f->full) == m);
	CHECK(shown(&f->tiled) == (m->subspace == f->b1));
	CHECK(shown(&f->floating) == (m->subspace == f->b2));
	CHECK(shown(&f->full) == (m->subspace == f->b3));
	show(s, f->b1);
	CHECK(box_inside(f->tiled.node->rectangle, m->rectangle));
	show(s, f->b2);
	CHECK(box_inside(f->floating.node->rectangle, m->rectangle));
	show(s, f->b3);
	struct wlr_box full = shale_monitor_content_rect(m);
	CHECK(wlr_box_equal(&f->full.node->rectangle, &full));
	CHECK(shale_model_check(s));
}

/* The line changes while its monitor is away. The monitor that showed one of its subspaces shows
 * its own one again, and the windows are hidden on the new one. */
static void test_line_changes_while_away(bool parked) {
	struct fixture f;
	fixture_init(&f, parked ? "B" : "B,any");
	struct shale_server *s = &f.server;
	shale_monitor_unbind_output(s, f.b);
	CHECK(shale_model_check(s));
	CHECK(shown(&f.ta) && !shown(&f.tiled) && !shown(&f.floating) && !shown(&f.full));
	CHECK(f.b1->monitor == (parked ? f.b : f.a));
	if (!parked) {
		show(s, f.b1);
		CHECK(!shown(&f.ta) && shown(&f.tiled));
	}
	struct shale_subspace *c1 = f.c->subspace;
	show(s, c1);
	set_side(&f, "C");
	CHECK(shale_model_check(s));
	CHECK(s->mon_head == f.a && f.a->next == f.c && f.c->next == NULL);
	CHECK(f.a->subspace == f.a1 && f.a->subspace_head == f.a1 && f.a->subspace_tail == f.a1);
	CHECK(shown(&f.ta));
	CHECK(f.c->subspace == c1);
	check_side_on(&f, f.c);
	fixture_finish(&f);
}

/* Collapse and replug: the windows go home and the source shows its own subspace again. */
static void test_restore_collapsed_fixes_source(void) {
	struct fixture f;
	fixture_init(&f, "B,any");
	struct shale_server *s = &f.server;
	shale_monitor_unbind_output(s, f.b);
	show(s, f.b2);
	struct shale_output out = {0};
	struct shale_monitor *b =
	    shale_monitor_bind_output(s, &out, "B", (struct wlr_box){400, 0, 300, 200});
	CHECK(shale_model_check(s));
	CHECK(f.a->subspace == f.a1 && f.a->subspace_tail == f.a1);
	CHECK(shown(&f.ta));
	CHECK(b->subspace == f.b1 && b->subspace_head == f.b1 && b->subspace_tail == f.b3);
	check_side_on(&f, b);
	fixture_finish(&f);
}

/* shale-kog: a collapse with no live monitor left (shutdown) drops the output all the same. */
static void test_collapse_without_destination(void) {
	struct fixture f;
	fixture_init(&f, "B,any");
	struct shale_server *s = &f.server;
	s->mon = f.a;
	shale_monitor_unbind_output(s, f.a);
	shale_monitor_unbind_output(s, f.c);
	shale_monitor_unbind_output(s, f.b);
	CHECK(s->mon_head == f.b && s->mon == f.b && f.b->output == NULL);
	fixture_finish(&f);
}

/* shale-laz: a changed line and 'subspace -s' refit fullscreen and maximized windows and bring
 * floating windows along. */
static void test_move_and_swap_refit(void) {
	struct fixture f;
	fixture_init(&f, "B");
	struct shale_server *s = &f.server;
	char err[128] = "";
	set_side(&f, "C");
	struct wlr_box full = shale_monitor_content_rect(f.c);
	CHECK(wlr_box_equal(&f.full.node->rectangle, &full));
	CHECK(box_inside(f.floating.node->rectangle, f.c->rectangle));

	CHECK(shale_subspace_swap(s, f.b3, f.a1, err, sizeof(err)));
	full = shale_monitor_content_rect(f.a);
	CHECK(wlr_box_equal(&f.full.node->rectangle, &full));

	shale_toplevel_set_maximized(&f.floating, true);
	set_side(&f, "B");
	struct wlr_box usable = shale_subspace_layout_rect(f.b2);
	CHECK(wlr_box_equal(&f.floating.node->rectangle, &usable));
	fixture_finish(&f);
}

/* shale-4jf: the box a fullscreen or maximized window returns to moves with it. */
static void test_saved_geometry_moves_along(void) {
	struct fixture f;
	fixture_init(&f, "B");
	struct shale_server *s = &f.server;
	set_side(&f, "C,A");
	shale_tree_set_fullscreen(s, &f.floating, true);
	shale_monitor_unbind_output(s, f.c);
	shale_tree_set_fullscreen(s, &f.floating, false);
	CHECK(box_inside(f.floating.node->rectangle, f.a->rectangle));

	shale_toplevel_set_maximized(&f.floating, true);
	set_side(&f, "B");
	shale_toplevel_set_maximized(&f.floating, false);
	CHECK(box_inside(f.floating.node->rectangle, f.b->rectangle));
	fixture_finish(&f);
}

int main(void) {
	test_saved_geometry_moves_along();
	test_move_and_swap_refit();
	test_line_changes_while_away(false);
	test_line_changes_while_away(true);
	test_restore_collapsed_fixes_source();
	test_collapse_without_destination();
	if (failures != 0) {
		fprintf(stderr, "%d failure(s)\n", failures);
		return 1;
	}
	return 0;
}
