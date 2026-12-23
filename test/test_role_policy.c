/* shale-y9w.6: removing the last output under every role policy keeps a placeholder monitor with
 * every desktop and client, and the outputs that come back take their desktops again. Setup
 * helpers copied from test_group_transfer.c. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/resource.h>
#include <sys/wait.h>
#include <unistd.h>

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

/* A tiled window on the desktop m shows. */
static void add_window(struct shale_server *server, struct shale_toplevel *t,
		       struct shale_monitor *m) {
	struct shale_monitor *mon = server->mon;
	server->mon = m;
	shale_tree_insert_receptacle(server);
	*t = (struct shale_toplevel){.server = server, .node = m->desk->focus};
	t->node->client = t;
	t->scene_tree = wlr_scene_tree_create(&server->scene->tree);
	server->mon = mon;
	shale_monitor_update_desktop_ownership(server, m);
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

/* The policy of both roles; NO_ROLE leaves the monitors without a role. */
enum { NO_ROLE = -1 };

struct row {
	const char *name;
	int policy;
	const char *fallback; /* the fallback role of "side" */
};

static const struct row rows[] = {
    {"no role", NO_ROLE, NULL},
    {"park", ROLE_POLICY_PARK, NULL},
    {"park, fallback", ROLE_POLICY_PARK, "main"},
    {"collapse", ROLE_POLICY_COLLAPSE, NULL},
    {"collapse, fallback", ROLE_POLICY_COLLAPSE, "main"},
    {"move-to-fallback, no fallback", ROLE_POLICY_MOVE_TO_FALLBACK, NULL},
    {"move-to-fallback, fallback", ROLE_POLICY_MOVE_TO_FALLBACK, "main"},
};

static const char *const names[3] = {"A", "B", "C"}; /* C: a new identity with no role */
static const char *const roles[3] = {"main", "side", ""};

/* Bind output i, which gives it its role, and restore its desktops as output.c does. */
static struct shale_monitor *plug(struct shale_server *s, struct shale_output *out, int i) {
	*out = (struct shale_output){0};
	struct shale_monitor *m = shale_monitor_bind_output(
	    s, out, names[i], (struct wlr_box){i * 400, 0, 400 - i * 100, 300 - i * 100});
	shale_monitor_restore_home(s, m);
	return m;
}

/* Remove A and B in the given order, plug in C first when stranger is set, then plug A and B
 * back in the same order. */
static void run(const struct row *row, int first, bool stranger) {
	struct shale_server s;
	struct shale_output out[3];
	struct shale_toplevel t[2];
	struct shale_monitor *m[2];
	setup_server(&s);
	for (int i = 0; i < 2; i++) {
		if (row->policy != NO_ROLE) {
			char identity[64];
			snprintf(identity, sizeof(identity), "unknown:unknown:%s", names[i]);
			shale_monitor_role_declare(&s,
						   (struct shale_identity_name){identity, roles[i]},
						   (enum shale_monitor_role_policy)row->policy,
						   i == 1 ? row->fallback : NULL, false);
		}
		m[i] = plug(&s, &out[i], i);
		add_window(&s, &t[i], m[i]);
	}
	s.mon = m[first];
	CHECK(shale_model_check(&s));

	int order[2] = {first, 1 - first};
	for (int k = 0; k < 2; k++) {
		shale_monitor_unbind_output(&s, out[order[k]].monitor);
		CHECK(shale_model_check(&s));
		check_focused_monitor(&s);
	}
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
		CHECK(c->desk != NULL && c->desk->root != NULL && c->desk->root->client != NULL);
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
		/* A desktop goes home by its tag; a permanent move has none. */
		if (stranger && row->policy != ROLE_POLICY_MOVE_TO_FALLBACK) {
			CHECK(tm == out[i].monitor);
		}
	}
	teardown_server(&s);
}

/* shale-y9w.17: a collapse merges each desktop that shares a group with a desktop of the fallback
 * into it as one subtree; the replug takes back what still carries the tag. */
enum then { REPLUG, RENAME_REPLUG, RENAME_ROLE_REPLUG, REMOVE_REPLUG, RECLAIM_REPLUG };
static void run_merge(enum then then) {
	static const char roles_1[2][64] = {"main", "side"};
	static const char desks_1[2][64] = {"1", "1"};
	static const char desks_3[2][64] = {"3", "3"};
	struct shale_server s;
	struct shale_output out[2];
	struct shale_toplevel t[7];
	struct shale_monitor *m[2];
	setup_server(&s);
	for (int i = 0; i < 2; i++) {
		char identity[64];
		snprintf(identity, sizeof(identity), "unknown:unknown:%s", names[i]);
		shale_monitor_role_declare(&s, (struct shale_identity_name){identity, roles[i]},
					   ROLE_POLICY_COLLAPSE, i == 1 ? "main" : NULL, false);
		m[i] = plug(&s, &out[i], i);
		snprintf(m[i]->desk->name, sizeof(m[i]->desk->name), "1");
	}
	shale_workspace_group_declare(&s, "1", roles_1, 2, desks_1, false);
	shale_workspace_group_declare(&s, "3", roles_1, 2, desks_3, false);
	add_window(&s, &t[0], m[0]);
	add_window(&s, &t[1], m[1]);
	add_window(&s, &t[2], m[1]);
	struct shale_desktop *side1 = m[1]->desk;
	struct shale_desktop *side2 = shale_monitor_add_desktop(&s, m[1], "2"); /* no group */
	m[1]->desk = side2;
	add_window(&s, &t[3], m[1]);
	m[1]->desk = shale_monitor_add_desktop(&s, m[1], "3");
	add_window(&s, &t[5], m[1]);
	add_window(&s, &t[6], m[1]);
	m[1]->desk = side1;
	struct shale_desktop *main3 = shale_monitor_add_desktop(&s, m[0], "3");
	struct shale_desktop *main1 = m[0]->desk;
	struct shale_desktop *main9 = shale_monitor_add_desktop(&s, m[0], "9");
	m[0]->desk = main9;
	add_window(&s, &t[4], m[0]);
	m[0]->desk = main1;
	s.mon = m[0];

	shale_monitor_unbind_output(&s, out[1].monitor);
	CHECK(shale_model_check(&s));
	/* One subtree on the peer: both windows under one split that carries the home. */
	struct shale_node *sub = t[1].node->parent;
	CHECK(sub != NULL && sub == t[2].node->parent && strcmp(sub->home.role, "side") == 0);
	CHECK(shale_node_owning_desktop(&s, t[1].node) == main1);
	CHECK(shale_node_owning_desktop(&s, t[0].node) == main1);
	/* No shared group: spliced as before. */
	CHECK(shale_toplevel_monitor(&s, &t[3]) == m[0] &&
	      shale_node_owning_desktop(&s, t[3].node) == side2 && side2->monitor == m[0]);
	/* A window the user moves out while collapsed stays out, also when it is the whole subtree.
	 */
	CHECK(shale_tree_move_toplevel_to_desktop(&s, &t[2], main9));
	CHECK(shale_node_owning_desktop(&s, t[5].node) == main3);
	/* The tag of the split goes to the split of the preselection, and not on to t[5]. */
	t[5].node->presel = calloc(1, sizeof(*t[5].node->presel));
	t[5].node->presel->split_ratio = 0.5;
	shale_presel_update(&s, t[5].node);
	CHECK(shale_tree_move_toplevel_to_desktop(&s, &t[6], main9));
	CHECK(shale_tree_move_toplevel_to_desktop(&s, &t[5], main9));

	if (then == RECLAIM_REPLUG) { /* onto the monitor that has them already: they stay there */
		CHECK(shale_workspace_role_reclaim(&s, "side", m[0], NULL, 0));
		CHECK(shale_model_check(&s));
		CHECK(shale_node_owning_desktop(&s, t[1].node) == side1);
		CHECK(shale_node_owning_desktop(&s, t[0].node) == main1);
		out[1] = (struct shale_output){0};
		plug(&s, &out[1], 1);
		CHECK(shale_model_check(&s));
		CHECK(shale_node_owning_desktop(&s, t[1].node) == side1 && side1->monitor == m[0]);
		teardown_server(&s);
		return;
	}
	if (then == REMOVE_REPLUG) { /* with no desktop left, and no output when side returns */
		CHECK(shale_tree_move_toplevel_to_desktop(&s, &t[3], main9));
		for (struct shale_desktop *d = m[0]->desk_head, *next; d != NULL; d = next) {
			char err[128];
			next = d->next;
			if (shale_desktop_is_guest(d)) {
				CHECK(shale_desktop_remove(&s, d, err, sizeof(err)));
			}
		}
		shale_monitor_unbind_output(&s, out[0].monitor);
		out[1] = (struct shale_output){0};
		m[1] = plug(&s, &out[1], 1);
		CHECK(shale_model_check(&s));
		CHECK(shale_toplevel_monitor(&s, &t[1]) == m[1]);
		CHECK(strcmp(shale_node_owning_desktop(&s, t[1].node)->name, "1") == 0);
		teardown_server(&s);
		return;
	}
	if (then == RENAME_REPLUG) {
		snprintf(side1->name, sizeof(side1->name), "x");
	}
	if (then == RENAME_ROLE_REPLUG) { /* as 'group -r' does (shale-9b6) */
		shale_monitor_role_declare(&s,
					   (struct shale_identity_name){"unknown:unknown:B", "new"},
					   ROLE_POLICY_COLLAPSE, "main", false);
	}
	out[1] = (struct shale_output){0};
	m[1] = plug(&s, &out[1], 1);
	CHECK(shale_model_check(&s));
	CHECK(shale_toplevel_monitor(&s, &t[1]) == m[1] && m[1]->desk == side1);
	CHECK(shale_node_owning_desktop(&s, t[1].node) == side1);
	CHECK(shale_node_owning_desktop(&s, t[2].node) == main9);
	CHECK(shale_node_owning_desktop(&s, t[5].node) == main9);
	CHECK(shale_node_owning_desktop(&s, t[0].node) == main1);
	CHECK(shale_toplevel_monitor(&s, &t[3]) == m[1]);
	CHECK(t[1].node->home.role[0] == '\0');
	teardown_server(&s);
}

/* shale-abk6.15: a floating window goes back to its place when its monitor returns. Each box is
 * from the corner of its monitor. */
static const struct place_row {
	const char *name;
	int start;	       /* the monitor of the window */
	int home;	       /* another one: start goes, and a command moves the window there */
	struct wlr_box before; /* there, before home goes and returns; empty: where it is */
	struct wlr_box
	    changed; /* what the client or the user makes of the box on A; empty: nothing */
	struct wlr_box after;
	bool swap; /* start is parked, and a swap brings the desktop of the window */
} places[] = {
    {"nothing changed", 1, 1, {100, 50, 100, 100}, {0}, {100, 50, 100, 100}, false},
    {"the client took another size",
     1,
     1,
     {100, 50, 100, 100},
     {302, 54, 96, 92},
     {102, 54, 96, 92},
     false},
    {"it hangs over the edge", 1, 1, {-20, 50, 100, 100}, {0}, {-20, 50, 100, 100}, false},
    {"the user moved it", 1, 1, {100, 50, 100, 100}, {10, 10, 100, 100}, {0, 10, 100, 100}, false},
    {"the user moved it to a third monitor",
     1,
     2,
     {60, 0, 100, 100},
     {0},
     {60, 0, 100, 100},
     false},
    {"a third monitor, the same offset", 2, 0, {0}, {0}, {200, 0, 100, 100}, false},
    {"its desktop swapped, the same offset", 2, 1, {0}, {0}, {200, 0, 100, 100}, true},
};

static void run_place(const struct place_row *row) {
	struct shale_server s;
	struct shale_output out[3];
	struct shale_toplevel t = {.server = &s};
	struct shale_monitor *m[3];
	setup_server(&s);
	if (row->swap) {
		char identity[64];
		snprintf(identity, sizeof(identity), "unknown:unknown:%s", names[row->start]);
		shale_monitor_role_declare(&s, (struct shale_identity_name){identity, "start"},
					   ROLE_POLICY_PARK, NULL, false);
	}
	for (int i = 0; i < 3; i++) {
		m[i] = i < 2 || row->start != row->home ? plug(&s, &out[i], i) : NULL;
	}
	struct shale_monitor *start = m[row->start], *home = m[row->home];
	struct shale_monitor *host = start == home ? m[0] : m[3 - row->start - row->home];
	s.mon = host;
	shale_config_set(&s, "monitor.primary", host->name);
	t.scene_tree = wlr_scene_tree_create(&s.scene->tree);
	shale_tree_add_floating_toplevel_on_desktop(
	    &s, &t, start->desk, (struct wlr_box){start->rectangle.x + 50, 0, 100, 100}, false);
	if (t.node == NULL) {
		CHECK(!"the window is missing");
		return;
	}
	if (row->swap) {
		char err[64];
		shale_monitor_unbind_output(&s, start);
		CHECK(shale_desktop_swap(&s, start->desk, home->desk, err, sizeof(err)));
		CHECK(shale_toplevel_monitor(&s, &t) == home);
	} else if (start != home) {
		shale_monitor_unbind_output(&s, start);
		CHECK(shale_toplevel_monitor(&s, &t) == host);
		CHECK(shale_tree_move_toplevel_to_desktop(&s, &t, home->desk));
	}
	struct wlr_box *box = &t.node->rectangle;
	if (!wlr_box_empty(&row->before)) {
		*box = row->before;
		box->x += home->rectangle.x;
	}
	shale_monitor_unbind_output(&s, home);
	CHECK(shale_toplevel_monitor(&s, &t) == host);
	if (!wlr_box_empty(&row->changed)) {
		*box = row->changed;
	}
	struct shale_monitor *back = plug(&s, &out[row->home], row->home);
	CHECK(shale_toplevel_monitor(&s, &t) == back);
	struct wlr_box got = {box->x - back->rectangle.x, box->y, box->width, box->height};
	if (!wlr_box_equal(&got, &row->after)) {
		fprintf(stderr, "FAIL %s: at %d,%d %dx%d\n", row->name, got.x, got.y, got.width,
			got.height);
		failures++;
	}
	wl_list_remove(&t.floating_entry->link);
	free(t.floating_entry);
	free(t.node);
	teardown_server(&s);
}

/* shale-d5c: a parked ring can hold the desktops of a third output. A reclaim of the parked role
 * takes them along, and they still go home. */
static void run_reclaim_with_guests(void) {
	struct shale_server s;
	struct shale_output out[3];
	struct shale_toplevel t[2];
	struct shale_monitor *m[3];
	setup_server(&s);
	shale_monitor_role_declare(&s, (struct shale_identity_name){"unknown:unknown:B", "side"},
				   ROLE_POLICY_PARK, NULL, false);
	for (int i = 0; i < 3; i++) {
		m[i] = plug(&s, &out[i], i);
	}
	add_window(&s, &t[0], m[1]);
	add_window(&s, &t[1], m[2]);
	s.mon = m[1];
	shale_config_set(&s, "monitor.primary", m[1]->name);
	shale_monitor_unbind_output(&s, m[2]);
	CHECK(shale_toplevel_monitor(&s, &t[1]) == m[1]);
	shale_monitor_unbind_output(&s, m[1]);
	CHECK(shale_workspace_role_reclaim(&s, "side", m[0], NULL, 0));
	CHECK(shale_model_check(&s));
	CHECK(shale_toplevel_monitor(&s, &t[0]) == m[0] &&
	      shale_toplevel_monitor(&s, &t[1]) == m[0]);
	for (int i = 2; i > 0; i--) {
		m[i] = plug(&s, &out[i], i);
		CHECK(shale_model_check(&s));
	}
	CHECK(shale_toplevel_monitor(&s, &t[1]) == m[2]);
	CHECK(shale_toplevel_monitor(&s, &t[0]) == m[0]); /* the reclaim is for good */
	teardown_server(&s);
}

/* shale-y9w.3.1: a dock gives a monitor another connector after a replug. The EDID (make, model,
 * serial) names the monitor, so its windows, shown desktop, focus and role come home. */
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
	struct shale_monitor *m =
	    shale_monitor_bind_output(s, out, wlr->name, (struct wlr_box){i * 400, 0, 400, 300});
	shale_monitor_restore_home(s, m);
	return m;
}

static void run_replug(const struct row *row, const struct replug *r, bool groups, int order) {
	static const char role_names[3][64] = {"laptop", "primary", "secondary"};
	static const char *const connectors[3] = {"eDP-1", "DP-3", "DP-4"};
	static const char group_desktops[2][3][64] = {{"1", "1", "1"}, {"2", "2", "2"}};
	bool stays = row->policy == ROLE_POLICY_MOVE_TO_FALLBACK;
	struct shale_server s;
	struct shale_output out[3];
	struct wlr_output wlr[3];
	struct shale_toplevel t[3][2];
	struct shale_monitor *m[3];
	struct shale_desktop *shown[3];
	setup_server(&s);
	for (int i = 0; i < 3; i++) {
		char *serial = i == 1 ? "S1" : "S2";
		wlr[i] = (struct wlr_output){.name = (char *)connectors[i],
					     .make = "DEL",
					     .model = i == 0 ? "PANEL" : "U2720Q",
					     .serial = r->serials || i == 0 ? serial : NULL,
					     .enabled = true};
		if (row->policy != NO_ROLE) {
			char identity[64];
			snprintf(identity, sizeof(identity), "DEL:%s:%s", wlr[i].model,
				 wlr[i].serial != NULL ? wlr[i].serial : wlr[i].name);
			const char *fallback =
			    row->fallback != NULL && i > 0 ? role_names[i - 1] : NULL;
			shale_monitor_role_declare(
			    &s, (struct shale_identity_name){identity, role_names[i]},
			    i == 0 ? ROLE_POLICY_PARK : (enum shale_monitor_role_policy)row->policy,
			    fallback, false);
		}
		m[i] = plug_edid(&s, &out[i], &wlr[i], i);
		snprintf(m[i]->desk->name, sizeof(m[i]->desk->name), "1");
		add_window(&s, &t[i][0], m[i]);
		m[i]->desk = shown[i] = shale_monitor_add_desktop(&s, m[i], "2");
		add_window(&s, &t[i][1], m[i]);
	}
	for (int g = 0; groups && g < 2; g++) {
		shale_workspace_group_declare(&s, g == 0 ? "1" : "2", role_names, 3,
					      group_desktops[g], false);
	}
	bool named = groups && r->serials && row->policy == ROLE_POLICY_PARK;
	if (named) {
		snprintf(m[2]->name, sizeof(m[2]->name), "mine");
	}
	s.mon = m[1];
	s.focused_toplevel = &t[1][1];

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
		/* A monitor with another identity is a new one: its role waits, and can be fetched.
		 */
		if (!r->serials && r->home[i - 1] == NULL && row->policy == ROLE_POLICY_PARK) {
			CHECK(shale_toplevel_monitor(&s, &t[i][0])->output == NULL);
			CHECK(shale_workspace_role_reclaim(&s, role_names[i], m[i], NULL, 0));
			CHECK(shale_toplevel_monitor(&s, &t[i][0]) == m[i]);
		}
		for (int w = 0; w < 2; w++) {
			struct shale_monitor *tm = shale_toplevel_monitor(&s, &t[i][w]);
			CHECK(tm != NULL && in_list(&s, tm) && tm->output != NULL);
			if (r->serials && !stays) {
				CHECK(tm == m[i]);
			} else if (r->home[i - 1] != NULL && !stays) {
				CHECK(tm != NULL && strcmp(tm->connector, r->home[i - 1]) == 0);
			}
		}
		if (r->serials && !stays) {
			CHECK(m[i]->desk == shown[i] && shown[i]->focus == t[i][1].node);
		}
		if (r->serials && row->policy != NO_ROLE) {
			CHECK(strcmp(m[i]->role, role_names[i]) == 0);
		}
	}
	if (r->serials && !stays) {
		CHECK(s.mon == m[1]); /* the monitor of the focused window */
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
static void change_screen(struct shale_server *server, struct shale_toplevel *window) {
	(void)window;
	snprintf(server->mon->name, sizeof(server->mon->name), "renamed");
}
static void change_workspace(struct shale_server *server, struct shale_toplevel *window) {
	(void)window;
	snprintf(server->mon->desk->name, sizeof(server->mon->desk->name), "renamed");
}
static void change_section(struct shale_server *server, struct shale_toplevel *window) {
	(void)window;
	server->mon->desk->layout = DESKTOP_MONOCLE;
}
static void change_box(struct shale_server *server, struct shale_toplevel *window) {
	(void)server;
	window->node->rectangle.x++;
}
static void change_title(struct shale_server *server, struct shale_toplevel *window) {
	(void)server;
	(void)window;
	client.title = (char *)"title";
}
static void unmap_window(struct shale_server *server, struct shale_toplevel *window) {
	(void)server;
	window->node = NULL;
}
static void destroy_window(struct shale_server *server, struct shale_toplevel *window) {
	(void)server;
	wl_list_remove(&window->capture_link);
	wl_list_init(&window->capture_link);
}
static const struct unmarked unmarked[] = {
    {"nothing", change_nothing, 0, false},
    {"screen", change_screen, SHALE_EVENTS_SCREENS, false},
    {"workspace", change_workspace, SHALE_EVENTS_WORKSPACES | SHALE_EVENTS_SECTIONS, false},
    {"section", change_section, SHALE_EVENTS_SECTIONS, false},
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
	setup_server(&s);
	struct shale_toplevel window;
	add_window(&s, &window, s.mon);
	window.id = 1;
	window.xdg_toplevel = &client;
	/* The client is not real: it has its size already, so shale sends it nothing. */
	struct wlr_box bounds = shale_desktop_layout_rect(s.mon->desk);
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
	run_reclaim_with_guests();
	run_merge(REPLUG);
	run_merge(RENAME_REPLUG);
	run_merge(RENAME_ROLE_REPLUG);
	run_merge(REMOVE_REPLUG);
	run_merge(RECLAIM_REPLUG);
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
	for (size_t n = 0; n < sizeof(rows) / sizeof(rows[0]) * 20; n++) {
		const struct row *row = &rows[n / 20];
		const struct replug *replug = &replugs[n % 5];
		bool groups = n / 5 % 2 != 0;
		int order = (int)(n / 10 % 2), before = failures;
		run_replug(row, replug, groups, order);
		if (failures != before) {
			fprintf(stderr, "^ %s, %s%s, order %d\n", row->name, replug->name,
				groups ? ", groups" : "", order);
		}
	}
	if (failures != 0) {
		fprintf(stderr, "%d failure(s)\n", failures);
		return 1;
	}
	return 0;
}
