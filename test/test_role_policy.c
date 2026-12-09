/* shale-y9w.6: removing the last output under every role policy keeps a placeholder monitor with
 * every desktop and client, and the outputs that come back take their desktops again. Setup
 * helpers copied from test_group_transfer.c. */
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
	*t = (struct shale_toplevel){.server = server, .node = m->desk->root};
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

/* Bind output i, give the monitor its role, and restore its desktops as output.c does. */
static struct shale_monitor *plug(struct shale_server *s, const struct row *row,
				  struct shale_output *out, int i) {
	*out = (struct shale_output){0};
	struct shale_monitor *m = shale_monitor_bind_output(
	    s, out, names[i], (struct wlr_box){i * 400, 0, 400 - i * 100, 300 - i * 100});
	if (row->policy != NO_ROLE) {
		snprintf(m->role, sizeof(m->role), "%s", roles[i]);
	}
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
						   i == 1 ? row->fallback : NULL);
		}
		m[i] = plug(&s, row, &out[i], i);
		add_window(&s, &t[i], m[i]);
	}
	s.mon = m[1 - first]; /* The unit server has no seat to move the focus with. */
	CHECK(shale_model_check(&s));

	int order[2] = {first, 1 - first};
	for (int k = 0; k < 2; k++) {
		shale_monitor_unbind_output(&s, out[order[k]].monitor);
		CHECK(shale_model_check(&s));
	}
	/* The placeholder: a focused monitor in the list, no output anywhere, every client kept. */
	CHECK(s.mon_head != NULL && s.mon != NULL && in_list(&s, s.mon));
	for (struct shale_monitor *p = s.mon_head; p != NULL; p = p->next) {
		CHECK(p->output == NULL);
	}
	for (int i = 0; i < 2; i++) {
		struct shale_monitor *tm = shale_toplevel_monitor(&s, &t[i]);
		CHECK(tm != NULL && in_list(&s, tm));
	}

	s.mon = NULL; /* The unit server has no seat to move the focus with. */
	if (stranger) {
		struct shale_monitor *c = plug(&s, row, &out[2], 2);
		CHECK(shale_model_check(&s));
		/* shale-lee: the only live monitor takes every client of the placeholders. */
		for (int i = 0; i < 2; i++) {
			CHECK(shale_toplevel_monitor(&s, &t[i]) == c);
		}
		CHECK(c->desk != NULL && c->desk->root != NULL && c->desk->root->client != NULL);
	}
	for (int k = 0; k < 2; k++) {
		plug(&s, row, &out[order[k]], order[k]);
		CHECK(shale_model_check(&s));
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

int main(void) {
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
	if (failures != 0) {
		fprintf(stderr, "%d failure(s)\n", failures);
		return 1;
	}
	return 0;
}
