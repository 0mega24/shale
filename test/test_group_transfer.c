/* shale-y9w.1: park, collapse, reclaim and restore move tiled, floating and fullscreen windows
 * between unequal monitors through one transfer path. Setup helpers copied from test_tree.c. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "ipc.h"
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
	shale_monitor_init_single(server);
	server->scene = wlr_scene_create();
	shale_anim_profile_store_init(server);
	shale_workspace_group_store_init(server);
}

static void teardown_server(struct shale_server *server) {
	CHECK(shale_model_check(server));
	struct shale_monitor *m = server->mon_head;
	while (m != NULL) {
		struct shale_monitor *next = m->next;
		struct shale_desktop *d = m->desk_head;
		while (d != NULL) {
			struct shale_desktop *dnext = d->next;
			free_tree(d->root);
			free(d);
			d = dnext;
		}
		free(m);
		m = next;
	}
	wlr_scene_node_destroy(&server->scene->tree.node);
	shale_anim_profile_store_finish(server);
	shale_workspace_group_store_clear(server);
	shale_config_finish(server);
}

enum kind { TILED, FLOATING, FULLSCREEN };

/* A window of the given kind on desktop d. */
static void add_window(struct shale_server *server, struct shale_toplevel *t,
		       struct shale_desktop *d, enum kind kind) {
	struct shale_monitor *m = d->monitor;
	struct shale_desktop *shown = m->desk;
	struct shale_monitor *mon = server->mon;
	m->desk = d;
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
	m->desk = shown;
	server->mon = mon;
	shale_monitor_update_desktop_ownership(server, m);
}

/* A hide animation keeps the node enabled until it ends. */
static bool shown(struct shale_toplevel *t) {
	return t->scene_tree->node.enabled && !shale_toplevel_hiding(t);
}

static bool box_inside(struct wlr_box r, struct wlr_box m) {
	return r.x >= m.x && r.y >= m.y && r.x + r.width <= m.x + m.width &&
	       r.y + r.height <= m.y + m.height;
}

/* Monitors A (home), B (role "side") and C (reclaim target), each of a different size. */
struct fixture {
	struct shale_server server;
	struct shale_output out[3];
	struct shale_monitor *a, *b, *c;
	struct shale_desktop *a1, *b1, *b2, *b3;
	struct shale_toplevel ta, tiled, floating, full;
};

static void fixture_init(struct fixture *f, enum shale_monitor_role_policy policy) {
	*f = (struct fixture){0};
	struct shale_server *s = &f->server;
	setup_server(s);
	f->a = shale_monitor_bind_output(s, &f->out[0], "A", (struct wlr_box){0, 0, 400, 300});
	f->b = shale_monitor_bind_output(s, &f->out[1], "B", (struct wlr_box){400, 0, 300, 200});
	f->c = shale_monitor_bind_output(s, &f->out[2], "C", (struct wlr_box){700, 0, 200, 150});
	shale_monitor_role_declare(s, (struct shale_identity_name){"x:y:B", "side"}, policy, NULL,
				   false);
	snprintf(f->b->role, sizeof(f->b->role), "%s", "side");
	f->a1 = f->a->desk;
	f->b1 = f->b->desk;
	f->b2 = shale_monitor_add_desktop(s, f->b, "b2");
	f->b3 = shale_monitor_add_desktop(s, f->b, "b3");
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

/* Show desktop d on its monitor, as 'desktop -f' does without the keyboard. */
static void show(struct shale_server *s, struct shale_desktop *d) {
	d->monitor->desk = d;
	shale_monitor_update_desktop_ownership(s, d->monitor);
	shale_tree_relayout_monitor(s, d->monitor);
}

/* The side windows sit on m, and show only on the desktop m shows. */
static void check_side_on(struct fixture *f, struct shale_monitor *m) {
	struct shale_server *s = &f->server;
	CHECK(f->b1->monitor == m && f->b2->monitor == m && f->b3->monitor == m);
	CHECK(shale_toplevel_monitor(s, &f->tiled) == m);
	CHECK(shale_toplevel_monitor(s, &f->floating) == m);
	CHECK(shale_toplevel_monitor(s, &f->full) == m);
	CHECK(shown(&f->tiled) == (m->desk == f->b1));
	CHECK(shown(&f->floating) == (m->desk == f->b2));
	CHECK(shown(&f->full) == (m->desk == f->b3));
	show(s, f->b1);
	CHECK(box_inside(f->tiled.node->rectangle, m->rectangle));
	show(s, f->b2);
	CHECK(box_inside(f->floating.node->rectangle, m->rectangle));
	show(s, f->b3);
	struct wlr_box full = shale_monitor_content_rect(m);
	CHECK(wlr_box_equal(&f->full.node->rectangle, &full));
	CHECK(shale_model_check(s));
}

/* y9w.13: reclaim of a collapsed role from the monitor that shows one of its desktops. The
 * source shows its next desktop with its windows; the moved windows hide on the target. */
static void test_reclaim_collapsed_fixes_source(void) {
	struct fixture f;
	fixture_init(&f, ROLE_POLICY_COLLAPSE);
	struct shale_server *s = &f.server;
	shale_monitor_unbind_output(s, f.b);
	CHECK(shale_model_check(s));
	CHECK(shown(&f.ta) && !shown(&f.tiled) && !shown(&f.floating) && !shown(&f.full));
	show(s, f.b1);
	CHECK(!shown(&f.ta) && shown(&f.tiled));

	char err[128] = "";
	struct shale_desktop *c1 = f.c->desk;
	CHECK(shale_workspace_role_reclaim(s, "side", f.c, err, sizeof(err)));
	CHECK(shale_model_check(s));
	CHECK(f.a->desk == f.a1 && f.a->desk_head == f.a1 && f.a->desk_tail == f.a1);
	CHECK(shown(&f.ta));
	CHECK(f.c->desk == c1);
	check_side_on(&f, f.c);
	fixture_finish(&f);
}

/* Collapse and replug: the windows go home and the source shows its own desktop again. */
static void test_restore_collapsed_fixes_source(void) {
	struct fixture f;
	fixture_init(&f, ROLE_POLICY_COLLAPSE);
	struct shale_server *s = &f.server;
	shale_monitor_unbind_output(s, f.b);
	show(s, f.b2);
	struct shale_output out = {0};
	struct shale_monitor *b =
	    shale_monitor_bind_output(s, &out, "B", (struct wlr_box){400, 0, 300, 200});
	shale_monitor_restore_home(s, b);
	CHECK(shale_model_check(s));
	CHECK(f.a->desk == f.a1 && f.a->desk_tail == f.a1);
	CHECK(shown(&f.ta));
	CHECK(b->desk == f.b1 && b->desk_head == f.b1 && b->desk_tail == f.b3);
	check_side_on(&f, b);
	fixture_finish(&f);
}

/* Park, then reclaim the parked ring onto C; C keeps its own desktop shown. */
static void test_reclaim_parked(void) {
	struct fixture f;
	fixture_init(&f, ROLE_POLICY_PARK);
	struct shale_server *s = &f.server;
	shale_monitor_unbind_output(s, f.b);
	CHECK(shale_model_check(s));
	CHECK(f.b->output == NULL);
	CHECK(shown(&f.ta) && !shown(&f.tiled) && !shown(&f.floating) && !shown(&f.full));
	char err[128] = "";
	/* A monitor with no output cannot take the focus or show the ring. */
	CHECK(!shale_workspace_role_reclaim(s, "side", f.b, err, sizeof(err)));
	CHECK(strstr(err, "no output") != NULL);
	CHECK(f.b->desk_head == f.b1 && s->mon != f.b);
	struct shale_desktop *c1 = f.c->desk;
	CHECK(shale_workspace_role_reclaim(s, "side", f.c, err, sizeof(err)));
	CHECK(shale_model_check(s));
	CHECK(s->mon_head == f.a && f.a->next == f.c && f.c->next == NULL);
	CHECK(f.c->desk == c1 && f.c->desk_tail == f.b3);
	check_side_on(&f, f.c);
	fixture_finish(&f);
}

/* Move to fallback: the ring stays on A for good, with no home tag. */
static void test_move_to_fallback(void) {
	struct fixture f;
	fixture_init(&f, ROLE_POLICY_MOVE_TO_FALLBACK);
	struct shale_server *s = &f.server;
	shale_monitor_unbind_output(s, f.b);
	CHECK(shale_model_check(s));
	CHECK(f.b1->home[0] == '\0' && strcmp(f.b1->role, "side") == 0);
	CHECK(f.a->desk == f.a1 && shown(&f.ta));
	check_side_on(&f, f.a);
	fixture_finish(&f);
}

/* shale-kog: a collapse with no live monitor left (shutdown) drops the output all the same. */
static void test_collapse_without_destination(void) {
	struct fixture f;
	fixture_init(&f, ROLE_POLICY_COLLAPSE);
	struct shale_server *s = &f.server;
	s->mon = f.a;
	shale_monitor_unbind_output(s, f.a);
	shale_monitor_unbind_output(s, f.c);
	shale_monitor_unbind_output(s, f.b);
	CHECK(s->mon_head == f.b && s->mon == f.b && f.b->output == NULL);
	fixture_finish(&f);
}

/* shale-laz: 'desktop -m' and 'desktop -s' refit fullscreen and maximized windows and bring
 * floating windows along. */
static void test_desktop_move_and_swap_refit(void) {
	struct fixture f;
	fixture_init(&f, ROLE_POLICY_PARK);
	struct shale_server *s = &f.server;
	struct shale_desktop *c1 = f.c->desk;
	char err[128] = "";
	CHECK(shale_desktop_move_to_monitor(s, f.b3, f.c, err, sizeof(err)));
	CHECK(shale_desktop_move_to_monitor(s, f.b2, f.c, err, sizeof(err)));
	struct wlr_box full = shale_monitor_content_rect(f.c);
	CHECK(wlr_box_equal(&f.full.node->rectangle, &full));
	CHECK(box_inside(f.floating.node->rectangle, f.c->rectangle));

	CHECK(shale_desktop_swap(s, f.b3, f.a1, err, sizeof(err)));
	full = shale_monitor_content_rect(f.a);
	CHECK(wlr_box_equal(&f.full.node->rectangle, &full));

	shale_toplevel_set_maximized(&f.floating, true);
	CHECK(shale_desktop_swap(s, f.b2, c1, err, sizeof(err)));
	CHECK(shale_desktop_move_to_monitor(s, f.b2, f.b, err, sizeof(err)));
	struct wlr_box usable = shale_desktop_layout_rect(f.b2);
	CHECK(wlr_box_equal(&f.floating.node->rectangle, &usable));
	fixture_finish(&f);
}

/* shale-4jf: the box a fullscreen or maximized window returns to moves with it. */
static void test_saved_geometry_moves_along(void) {
	struct fixture f;
	fixture_init(&f, ROLE_POLICY_MOVE_TO_FALLBACK);
	struct shale_server *s = &f.server;
	char err[128] = "";
	CHECK(shale_desktop_move_to_monitor(s, f.b2, f.c, err, sizeof(err)));
	shale_tree_set_fullscreen(s, &f.floating, true);
	shale_monitor_unbind_output(s, f.c);
	shale_tree_set_fullscreen(s, &f.floating, false);
	CHECK(box_inside(f.floating.node->rectangle, f.a->rectangle));

	shale_toplevel_set_maximized(&f.floating, true);
	CHECK(shale_desktop_move_to_monitor(s, f.b2, f.b, err, sizeof(err)));
	shale_toplevel_set_maximized(&f.floating, false);
	CHECK(box_inside(f.floating.node->rectangle, f.b->rectangle));
	fixture_finish(&f);
}

int main(void) {
	test_saved_geometry_moves_along();
	test_desktop_move_and_swap_refit();
	test_reclaim_collapsed_fixes_source();
	test_restore_collapsed_fixes_source();
	test_reclaim_parked();
	test_move_to_fallback();
	test_collapse_without_destination();
	if (failures != 0) {
		fprintf(stderr, "%d failure(s)\n", failures);
		return 1;
	}
	return 0;
}
