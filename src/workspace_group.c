// SPDX-License-Identifier: BSD-2-Clause
#include <stdlib.h>
#include <string.h>

#include "shale.h"

struct shale_monitor_role {
	char identity[SHALE_MONITOR_IDENTITY_SIZE];
	char name[64];
	enum shale_monitor_role_policy policy;
	char fallback_role[64];
	bool collapsed;
	bool from_lua;
	struct wl_list link; /* server->monitor_roles */
};

struct shale_workspace_group_member {
	char role_name[64];
	char desktop_name[64];
	struct wl_list link; /* shale_workspace_group.members */
};

struct shale_workspace_group {
	uint32_t id;
	char name[64];
	bool from_lua;
	struct wl_list members; /* shale_workspace_group_member.link */
	struct wl_list link;	/* server->workspace_groups */
};

void shale_workspace_group_store_init(struct shale_server *server) {
	wl_list_init(&server->monitor_roles);
	wl_list_init(&server->workspace_groups);
	shale_events_mark(server, SHALE_EVENTS_SECTIONS | SHALE_EVENTS_WORKSPACES);
}

static void free_group_members(struct shale_workspace_group *g) {
	struct shale_workspace_group_member *mem, *memtmp;
	wl_list_for_each_safe(mem, memtmp, &g->members, link) {
		wl_list_remove(&mem->link);
		free(mem);
	}
}

void shale_workspace_group_store_clear(struct shale_server *server) {
	struct shale_monitor_role *r, *rtmp;
	wl_list_for_each_safe(r, rtmp, &server->monitor_roles, link) {
		wl_list_remove(&r->link);
		free(r);
	}
	struct shale_workspace_group *g, *gtmp;
	wl_list_for_each_safe(g, gtmp, &server->workspace_groups, link) {
		free_group_members(g);
		wl_list_remove(&g->link);
		free(g);
	}
	wl_list_init(&server->monitor_roles);
	wl_list_init(&server->workspace_groups);
	shale_events_mark(server, SHALE_EVENTS_SECTIONS | SHALE_EVENTS_WORKSPACES);
}

static struct shale_node *find_tagged(struct shale_node *n, const char *role, const char *desktop) {
	if (n == NULL) {
		return NULL;
	}
	if (strcmp(n->home.role, role) == 0 &&
	    (desktop == NULL || strcmp(n->home.desktop, desktop) == 0)) {
		return n;
	}
	struct shale_node *hit = find_tagged(n->first_child, role, desktop);
	return hit != NULL ? hit : find_tagged(n->second_child, role, desktop);
}

static struct shale_node *first_tagged(struct shale_server *server, const char *role) {
	struct shale_floating_entry *entry;
	wl_list_for_each(entry, &server->floating.entries, link) {
		struct shale_toplevel *t = entry->toplevel;
		if (t != NULL && t->node != NULL && strcmp(t->node->home.role, role) == 0) {
			return t->node;
		}
	}
	for (struct shale_monitor *m = server->mon_head; m != NULL; m = m->next) {
		for (struct shale_desktop *d = m->desk_head; d != NULL; d = d->next) {
			struct shale_node *n = find_tagged(d->root, role, NULL);
			if (n != NULL) {
				return n;
			}
		}
	}
	return NULL;
}

/* The name that the role of the same monitor has now. */
static void rename_tag(struct shale_server *server, const struct wl_list *old_roles,
		       char (*tag)[64]) {
	struct shale_monitor_role *old;
	wl_list_for_each(old, old_roles, link) {
		if (strcmp(old->name, *tag) == 0) {
			struct shale_monitor_role *r =
			    shale_monitor_role_find_by_identity(server, old->identity);
			if (r != NULL) {
				snprintf(*tag, sizeof(*tag), "%s", r->name);
			}
			return;
		}
	}
}

static void rename_tree_tags(struct shale_server *server, const struct wl_list *old_roles,
			     struct shale_node *n) {
	if (n != NULL) {
		rename_tag(server, old_roles, &n->home.role);
		rename_tree_tags(server, old_roles, n->first_child);
		rename_tree_tags(server, old_roles, n->second_child);
	}
}

/* What waits for a monitor waits for its new role name. Each tag is renamed once, because a role
 * can get the old name of another one. */
static void rename_tags(struct shale_server *server, const struct wl_list *old_roles) {
	for (struct shale_monitor *m = server->mon_head; m != NULL; m = m->next) {
		for (struct shale_desktop *d = m->desk_head; d != NULL; d = d->next) {
			rename_tag(server, old_roles, &d->role);
			rename_tree_tags(server, old_roles, d->root);
		}
	}
	struct shale_floating_entry *entry;
	wl_list_for_each(entry, &server->floating.entries, link) {
		rename_tree_tags(server, old_roles, entry->toplevel->node);
	}
}

/* Each monitor has the role with its identity, or none. */
static void tag_monitors(struct shale_server *server) {
	shale_events_mark(server,
			  SHALE_EVENTS_SCREENS | SHALE_EVENTS_SECTIONS | SHALE_EVENTS_WORKSPACES);
	for (struct shale_monitor *m = server->mon_head; m != NULL; m = m->next) {
		char identity[SHALE_MONITOR_IDENTITY_SIZE];
		shale_monitor_identity_string(m, identity, sizeof(identity));
		struct shale_monitor_role *r =
		    shale_monitor_role_find_by_identity(server, identity);
		snprintf(m->role, sizeof(m->role), "%s", r != NULL ? r->name : "");
	}
}

void shale_workspace_group_store_keep(struct shale_server *server, struct wl_list *old_roles,
				      struct wl_list *old_groups) {
	rename_tags(server, old_roles);
	struct shale_monitor_role *old, *tmp;
	wl_list_for_each_safe(old, tmp, old_roles, link) {
		wl_list_remove(&old->link);
		struct shale_monitor_role *r =
		    shale_monitor_role_find_by_identity(server, old->identity);
		if (r == NULL) {
			r = shale_monitor_role_find_by_name(server, old->name);
		}
		if (r == NULL && !old->from_lua) {
			wl_list_insert(server->monitor_roles.prev, &old->link);
			continue;
		}
		if (r != NULL && old->collapsed) {
			r->collapsed = true;
		}
		free(old);
	}
	tag_monitors(server);
	struct shale_workspace_group *g, *gtmp;
	wl_list_for_each_safe(g, gtmp, old_groups, link) {
		wl_list_remove(&g->link);
		struct shale_workspace_group *now = shale_workspace_group_find(server, g->name);
		if (!g->from_lua && now == NULL) {
			wl_list_insert(server->workspace_groups.prev, &g->link);
			continue;
		}
		if (now != NULL) {
			now->id = g->id;
		}
		free_group_members(g);
		free(g);
	}
}

struct shale_monitor_role *shale_monitor_role_declare(struct shale_server *server,
						      struct shale_identity_name id,
						      enum shale_monitor_role_policy policy,
						      const char *fallback_role, bool from_lua) {
	const char *identity = id.identity, *name = id.name;
	struct shale_monitor_role *r;
	wl_list_for_each(r, &server->monitor_roles, link) {
		if (strcmp(r->identity, identity) == 0) {
			goto found;
		}
	}
	r = shale_xcalloc(1, sizeof(*r));
	snprintf(r->identity, sizeof(r->identity), "%s", identity);
	wl_list_insert(server->monitor_roles.prev, &r->link);

found:;
	struct shale_monitor_role was = *r;
	snprintf(r->name, sizeof(r->name), "%s", name);
	/* Not for a new role. A reload has its own old roles: shale_workspace_group_store_keep. */
	if (!from_lua && was.name[0] != '\0') {
		struct wl_list renamed;
		wl_list_init(&renamed);
		wl_list_insert(&renamed, &was.link);
		rename_tags(server, &renamed);
		struct shale_monitor_role *other;
		wl_list_for_each(other, &server->monitor_roles, link) {
			rename_tag(server, &renamed, &other->fallback_role);
		}
		struct shale_workspace_group *g;
		wl_list_for_each(g, &server->workspace_groups, link) {
			struct shale_workspace_group_member *mem;
			wl_list_for_each(mem, &g->members, link) {
				rename_tag(server, &renamed, &mem->role_name);
			}
		}
		if (strcmp(was.name, r->name) != 0) {
			shale_config_rename_role(server, was.name, r->name);
		}
	}
	r->policy = policy;
	r->from_lua = from_lua;
	const char *fb = "";
	if (fallback_role != NULL) {
		fb = fallback_role;
	}
	snprintf(r->fallback_role, sizeof(r->fallback_role), "%s", fb);

	tag_monitors(server); /* a role can be declared after its monitor connected */
	return r;
}

struct shale_monitor_role *shale_monitor_role_find_by_identity(struct shale_server *server,
							       const char *identity) {
	struct shale_monitor_role *r;
	wl_list_for_each(r, &server->monitor_roles, link) {
		if (strcmp(r->identity, identity) == 0) {
			return r;
		}
	}
	return NULL;
}

struct shale_monitor_role *shale_monitor_role_find_by_name(struct shale_server *server,
							   const char *name) {
	struct shale_monitor_role *r;
	wl_list_for_each(r, &server->monitor_roles, link) {
		if (strcmp(r->name, name) == 0) {
			return r;
		}
	}
	return NULL;
}

enum shale_monitor_role_policy
shale_monitor_role_get_policy(const struct shale_monitor_role *role) {
	return role->policy;
}

const char *shale_monitor_role_get_name(const struct shale_monitor_role *role) {
	return role->name;
}

bool shale_monitor_role_is_collapsed(const struct shale_monitor_role *role) {
	return role->collapsed;
}

const char *shale_monitor_role_get_identity(const struct shale_monitor_role *role) {
	return role->identity;
}

const char *shale_monitor_role_get_fallback_role(const struct shale_monitor_role *role) {
	return role->fallback_role;
}

void shale_monitor_role_for_each(struct shale_server *server,
				 void (*fn)(struct shale_monitor_role *role, void *data),
				 void *data) {
	if (fn == NULL) {
		return;
	}
	struct shale_monitor_role *r;
	wl_list_for_each(r, &server->monitor_roles, link) {
		fn(r, data);
	}
}

bool shale_monitor_role_set_policy(struct shale_server *server, const char *name,
				   enum shale_monitor_role_policy policy,
				   const char *fallback_role) {
	struct shale_monitor_role *r = shale_monitor_role_find_by_name(server, name);
	if (r == NULL) {
		return false;
	}
	r->policy = policy;
	const char *fb = "";
	if (fallback_role != NULL) {
		fb = fallback_role;
	}
	snprintf(r->fallback_role, sizeof(r->fallback_role), "%s", fb);
	return true;
}

struct shale_workspace_group *
shale_workspace_group_declare(struct shale_server *server, const char *name,
			      const char (*member_roles)[64], int member_count,
			      const char (*member_desktops)[64], bool from_lua) {
	struct shale_workspace_group *g;
	wl_list_for_each(g, &server->workspace_groups, link) {
		if (strcmp(g->name, name) == 0) {
			goto found;
		}
	}
	g = shale_xcalloc(1, sizeof(*g));
	g->id = ++server->next_desktop_id;
	snprintf(g->name, sizeof(g->name), "%s", name);
	wl_list_init(&g->members);
	wl_list_insert(server->workspace_groups.prev, &g->link);
	goto populate;

found:
	free_group_members(g);

populate:
	g->from_lua = from_lua;
	if (member_count > SHALE_MAX_GROUP_MEMBERS) {
		member_count = SHALE_MAX_GROUP_MEMBERS;
	}
	for (int i = 0; i < member_count; i++) {
		struct shale_workspace_group_member *mem = shale_xcalloc(1, sizeof(*mem));
		snprintf(mem->role_name, sizeof(mem->role_name), "%s", member_roles[i]);
		snprintf(mem->desktop_name, sizeof(mem->desktop_name), "%s", member_desktops[i]);
		wl_list_insert(g->members.prev, &mem->link);
	}
	shale_events_mark(server, SHALE_EVENTS_SECTIONS | SHALE_EVENTS_WORKSPACES);
	return g;
}

struct shale_workspace_group *shale_workspace_group_find(struct shale_server *server,
							 const char *name) {
	struct shale_workspace_group *g;
	wl_list_for_each(g, &server->workspace_groups, link) {
		if (strcmp(g->name, name) == 0) {
			return g;
		}
	}
	return NULL;
}

const char *shale_workspace_group_get_name(const struct shale_workspace_group *group) {
	return group->name;
}

uint32_t shale_workspace_group_get_id(const struct shale_workspace_group *group) {
	return group->id;
}

uint32_t shale_desktop_workspace(struct shale_server *server, const struct shale_desktop *d) {
	const char *role = d->role[0] != '\0' ? d->role : d->monitor->role;
	if (role[0] == '\0') {
		return d->id;
	}
	struct shale_workspace_group *g;
	wl_list_for_each(g, &server->workspace_groups, link) {
		struct shale_workspace_group_member *mem;
		wl_list_for_each(mem, &g->members, link) {
			if (strcmp(mem->role_name, role) == 0 &&
			    strcmp(mem->desktop_name, d->name) == 0) {
				return g->id;
			}
		}
	}
	return d->id;
}

void shale_workspace_group_for_each(struct shale_server *server,
				    void (*fn)(struct shale_workspace_group *group, void *data),
				    void *data) {
	if (fn == NULL) {
		return;
	}
	struct shale_workspace_group *g;
	wl_list_for_each(g, &server->workspace_groups, link) {
		fn(g, data);
	}
}

void shale_workspace_group_member_for_each(struct shale_workspace_group *group,
					   void (*fn)(struct shale_group_member_ref member,
						      void *data),
					   void *data) {
	if (fn == NULL) {
		return;
	}
	struct shale_workspace_group_member *mem;
	wl_list_for_each(mem, &group->members, link) {
		fn((struct shale_group_member_ref){mem->role_name, mem->desktop_name}, data);
	}
}

void shale_workspace_role_park(struct shale_server *server, struct shale_monitor *m) {
	m->output = NULL;

	struct shale_event e = {0};
	e.type = EVENT_ROLE_PARK;
	e.monitor_id = m->id;
	snprintf(e.str_val, sizeof(e.str_val), "%s", m->role);
	shale_ipc_emit(server, &e);
}

/* The desktop of dest that shares a group with d (d is on role's ring), or NULL. */
static struct shale_desktop *group_peer(struct shale_server *server, const char *role,
					const struct shale_desktop *d, struct shale_monitor *dest) {
	struct shale_workspace_group *g;
	wl_list_for_each(g, &server->workspace_groups, link) {
		struct shale_workspace_group_member *mem;
		bool member = false;
		wl_list_for_each(mem, &g->members, link) {
			member |= strcmp(mem->role_name, role) == 0 &&
				  strcmp(mem->desktop_name, d->name) == 0;
		}
		if (!member) {
			continue;
		}
		wl_list_for_each(mem, &g->members, link) {
			if (strcmp(mem->role_name, dest->role) != 0) {
				continue;
			}
			for (struct shale_desktop *f = dest->desk_head; f != NULL; f = f->next) {
				if (strcmp(f->name, mem->desktop_name) == 0 &&
				    !shale_desktop_is_guest(f)) {
					return f;
				}
			}
		}
	}
	return NULL;
}

/* A window that waits for another output keeps that home through a chained unplug. The tag of a
 * role that is gone or is not collapsed brings nothing back: replace it. */
static void tag_home(struct shale_server *server, struct shale_node *n, const char *role,
		     const struct shale_desktop *d) {
	const struct shale_monitor_role *waits =
	    shale_monitor_role_find_by_name(server, n->home.role);
	if (waits != NULL && waits->collapsed) {
		return;
	}
	snprintf(n->home.role, sizeof(n->home.role), "%s", role);
	snprintf(n->home.desktop, sizeof(n->home.desktop), "%s", d->name);
}

/* Merge each desktop of m that has a group peer on dest into the peer: the tiled root becomes one
 * split next to the peer's windows, floating windows move over. The desktop stays, empty. */
static bool graft_into_peers(struct shale_server *server, struct shale_monitor *m,
			     const char *role_name, struct shale_monitor *dest) {
	bool grafted = false;
	for (struct shale_desktop *d = m->desk_head; d != NULL; d = d->next) {
		/* A guest on m goes back to its own role. */
		const char *role = shale_desktop_is_guest(d) ? d->role : role_name;
		struct shale_desktop *f = group_peer(server, role, d, dest);
		if (f == NULL) {
			continue;
		}
		struct shale_floating_entry *entry;
		wl_list_for_each(entry, &server->floating.entries, link) {
			struct shale_toplevel *t = entry->toplevel;
			if (entry->desktop != d || t == NULL || t->node == NULL) {
				continue;
			}
			struct shale_node_home home = t->node->home; /* the move clears it */
			if (shale_tree_move_toplevel_to_desktop(server, t, f)) {
				t->node->home = home;
				tag_home(server, t->node, role, d);
			}
		}
		struct shale_node *r = d->root;
		if (r != NULL) {
			d->root = NULL;
			d->focus = NULL;
			/* The root keeps the layout, each window its own way home. */
			tag_home(server, r, role, d);
			for (struct shale_node *n = shale_first_extrema(r); n != NULL;
			     n = shale_next_leaf(n, r)) {
				if (n->client != NULL) {
					tag_home(server, n, role, d);
				}
			}
			shale_tree_graft_subtree(server, f, r);
		}
		grafted = true;
	}
	return grafted;
}

/* The subtree r is home on d. A window in it with no tag opened there while r was away: it goes
 * back to away. */
static void settle_subtree(struct shale_server *server, struct shale_desktop *d,
			   struct shale_node *r, struct shale_desktop *away) {
	const struct shale_node_home home = r->home;
	memset(&r->home, 0, sizeof(r->home));
	if (shale_is_leaf(r)) {
		return;
	}
	struct shale_node *n = shale_first_extrema(r), *next;
	int count = 0; /* of leaves, because r is freed when only one stays */
	for (next = n; next != NULL; next = shale_next_leaf(next, r)) {
		count++;
	}
	for (; count > 0; count--, n = next) {
		next = shale_next_leaf(n, d->root);
		if (strcmp(n->home.role, home.role) == 0 &&
		    strcmp(n->home.desktop, home.desktop) == 0) {
			memset(&n->home, 0, sizeof(n->home));
		} else if (n->client != NULL && n->home.role[0] == '\0') {
			shale_tree_move_toplevel_to_desktop(server, n->client, away);
		}
	}
}

/* The end of a preselection frees leaves and splits, also r: look for r again after it. */
static bool end_preselection_in(struct shale_server *server, struct shale_node *r) {
	for (struct shale_node *n = shale_first_extrema(r); n != NULL; n = shale_next_leaf(n, r)) {
		if (n->presel != NULL) {
			shale_presel_free(server, n);
			return true;
		}
	}
	return false;
}

/* Return what carries the home tag of role's desktop name (NULL: any), wherever it is, into d. */
static void return_to_desktop(struct shale_server *server, struct shale_desktop *d,
			      const char *role, const char *name) {
	for (struct shale_monitor *m = server->mon_head; m != NULL; m = m->next) {
		for (struct shale_desktop *f = m->desk_head; f != NULL; f = f->next) {
			struct shale_node *r;
			while (f != d && (r = find_tagged(f->root, role, name)) != NULL) {
				if (end_preselection_in(server, r)) {
					continue;
				}
				shale_tree_take_subtree(server, f, r);
				shale_tree_graft_subtree(server, d, r);
				settle_subtree(server, d, r, f);
			}
		}
	}
	struct shale_floating_entry *entry;
	wl_list_for_each(entry, &server->floating.entries, link) {
		struct shale_toplevel *t = entry->toplevel;
		if (t != NULL && t->node != NULL && strcmp(t->node->home.role, role) == 0 &&
		    (name == NULL || strcmp(t->node->home.desktop, name) == 0)) {
			memset(&t->node->home, 0, sizeof(t->node->home));
			shale_tree_move_toplevel_to_desktop(server, t, d);
		}
	}
	/* A window that floats and stays can have its place in a subtree that went. */
	shale_tree_drop_places(server, NULL);
}

/* The desktop of these windows got another name or is gone: they go to the one that m shows. */
static void return_rest(struct shale_server *server, struct shale_monitor *m, const char *role) {
	struct shale_node *n = first_tagged(server, role);
	if (n == NULL) {
		return;
	}
	if (m->desk == NULL) {
		shale_monitor_add_desktop(server, m, n->home.desktop);
	}
	return_to_desktop(server, m->desk, role, NULL);
	while ((n = first_tagged(server, role)) != NULL) {
		memset(&n->home, 0, sizeof(n->home)); /* it was there already */
	}
}

void shale_workspace_role_collapse(struct shale_server *server, struct shale_monitor *m,
				   bool permanent) {
	struct shale_monitor_role *role = shale_monitor_role_find_by_name(server, m->role);
	if (role == NULL) {
		return;
	}

	struct shale_monitor *dest = NULL;
	if (role->fallback_role[0] != '\0') {
		struct shale_monitor_role *fbrole =
		    shale_monitor_role_find_by_name(server, role->fallback_role);
		if (fbrole != NULL) {
			for (struct shale_monitor *cand = server->mon_head; cand != NULL;
			     cand = cand->next) {
				if (cand->output != NULL && strcmp(cand->role, fbrole->name) == 0) {
					dest = cand;
					break;
				}
			}
		}
	}
	if (dest == NULL) {
		dest = shale_monitor_fallback(server, m);
	}
	if (dest == NULL) {
		shale_log_warn("workspace_group: no destination monitor for role '%s' "
			       "collapse",
			       m->role);
		return;
	}

	char role_name[64];
	snprintf(role_name, sizeof(role_name), "%s", m->role);

	for (struct shale_desktop *d = m->desk_head; d != NULL; d = d->next) {
		if (d->role[0] == '\0') {
			snprintf(d->role, sizeof(d->role), "%s", role_name);
		}
	}
	shale_events_mark(server, SHALE_EVENTS_SECTIONS | SHALE_EVENTS_WORKSPACES);
	if (!permanent && graft_into_peers(server, m, role_name, dest)) {
		shale_monitor_update_desktop_ownership(server, dest);
	}
	shale_monitor_hand_over(server, m, dest, !permanent);

	uint32_t dest_id = dest->id;
	shale_monitor_unlink(server, m);
	free(m);

	role->collapsed = true;

	struct shale_event e = {0};
	e.type = permanent ? EVENT_ROLE_MOVE_TO_FALLBACK : EVENT_ROLE_COLLAPSE;
	e.monitor_id = dest_id;
	snprintf(e.str_val, sizeof(e.str_val), "%s", role_name);
	shale_ipc_emit(server, &e);
}

void shale_desktop_splice_onto(struct shale_monitor *dest, struct shale_desktop *d) {
	d->monitor = dest;
	/* Back home or reclaimed: no guest any more. */
	d->guest = false;
	d->home[0] = '\0';
	d->home_visible = false;
	d->prev = dest->desk_tail;
	d->next = NULL;
	if (dest->desk_tail != NULL) {
		dest->desk_tail->next = d;
	} else {
		dest->desk_head = d;
	}
	dest->desk_tail = d;
}

void shale_workspace_role_restore(struct shale_server *server, struct shale_monitor_role *role,
				  struct shale_monitor *reconnected) {
	if (!role->collapsed) {
		return;
	}
	role->collapsed = false;
	for (struct shale_desktop *d = reconnected->desk_head; d != NULL; d = d->next) {
		if (!shale_desktop_is_guest(d)) {
			return_to_desktop(server, d, role->name, d->name);
		}
	}
	return_rest(server, reconnected, role->name);
	shale_monitor_update_desktop_ownership(server, reconnected);
	shale_tree_relayout_monitor(server, reconnected);
	for (struct shale_monitor *m = server->mon_head; m != NULL; m = m->next) {
		shale_tree_relayout_monitor(server, m);
	}

	struct shale_event e = {0};
	e.type = EVENT_ROLE_RESTORE;
	e.monitor_id = reconnected->id;
	snprintf(e.str_val, sizeof(e.str_val), "%s", role->name);
	shale_ipc_emit(server, &e);
}

bool shale_workspace_role_reclaim(struct shale_server *server, const char *role_name,
				  struct shale_monitor *dest, char *err, size_t errlen) {
	struct shale_monitor_role *role = shale_monitor_role_find_by_name(server, role_name);
	if (role == NULL) {
		snprintf(err, errlen, "no such role '%s'", role_name);
		return false;
	}
	if (dest->output == NULL) {
		snprintf(err, errlen, "monitor has no output");
		return false;
	}

	/* An intact parked ring goes first, then the desktops tagged with the role elsewhere. */
	for (struct shale_monitor *m = server->mon_head; m != NULL; m = m->next) {
		if (m == dest || m->output != NULL || strcmp(m->role, role_name) != 0) {
			continue;
		}
		for (struct shale_desktop *d = m->desk_head; d != NULL; d = d->next) {
			if (shale_desktop_is_guest(d)) {
				continue; /* of another output: it still goes home */
			}
			if (d->role[0] == '\0') {
				snprintf(d->role, sizeof(d->role), "%s", role_name);
			}
			d->home[0] = '\0';
			d->home_visible = false;
		}
		struct shale_desktop *first = m->desk_head;
		shale_monitor_hand_over(server, m, dest, false);
		for (struct shale_desktop *d = first; d != NULL; d = d->next) {
			d->guest = d->home[0] != '\0'; /* the others are reclaimed */
		}
		shale_monitor_unlink(server, m);
		free(m);
		break;
	}
	shale_monitor_take_desktops(server, dest, NULL, role_name);
	for (struct shale_desktop *d = dest->desk_head; d != NULL; d = d->next) {
		if (strcmp(d->role, role_name) == 0) {
			/* It stays here, also when it was a guest on dest before. */
			d->guest = false;
			d->home[0] = '\0';
			d->home_visible = false;
			return_to_desktop(server, d, role_name, d->name);
		}
	}
	return_rest(server, dest, role_name);
	shale_monitor_update_desktop_ownership(server, dest);
	for (struct shale_monitor *m = server->mon_head; m != NULL; m = m->next) {
		shale_tree_relayout_monitor(server, m);
	}

	role->collapsed = false;
	shale_refocus(server);

	struct shale_event e = {0};
	e.type = EVENT_ROLE_RESTORE;
	e.monitor_id = dest->id;
	snprintf(e.str_val, sizeof(e.str_val), "%s", role_name);
	shale_ipc_emit(server, &e);
	return true;
}

bool shale_workspace_group_activate(struct shale_server *server,
				    struct shale_workspace_group *group, char *err, size_t errlen) {
	(void)err;
	(void)errlen;

	struct shale_monitor *pair_monitor[32];
	struct shale_desktop *pair_desktop[32];
	int pair_count = 0;

	struct shale_workspace_group_member *mem;
	wl_list_for_each(mem, &group->members, link) {
		struct shale_monitor_role *role =
		    shale_monitor_role_find_by_name(server, mem->role_name);
		if (role == NULL) {
			continue;
		}

		struct shale_monitor *live = NULL;
		for (struct shale_monitor *m = server->mon_head; m != NULL; m = m->next) {
			if (m->output != NULL && strcmp(m->role, role->name) == 0) {
				live = m;
				break;
			}
		}
		if (live == NULL) {
			continue;
		}

		struct shale_desktop *d = NULL;
		for (struct shale_desktop *cand = live->desk_head; cand != NULL;
		     cand = cand->next) {
			if (strcmp(cand->name, mem->desktop_name) == 0) {
				d = cand;
				break;
			}
		}
		if (d == NULL) {
			d = shale_monitor_add_desktop(server, live, mem->desktop_name);
		}

		if (pair_count < 32) {
			pair_monitor[pair_count] = live;
			pair_desktop[pair_count] = d;
			pair_count++;
		}
	}

	/* Focus lands on the initiating monitor: its member desktop, else the desktop it shows. */
	struct shale_monitor *initiator = server->mon;
	struct shale_desktop *keep = NULL;
	if (initiator != NULL) {
		keep = initiator->desk;
	}
	for (int i = 0; i < pair_count; i++) {
		if (pair_monitor[i] == initiator) {
			keep = pair_desktop[i];
			continue;
		}
		shale_desktop_focus(server, pair_desktop[i]);
	}
	shale_desktop_focus(server, keep);
	shale_refocus(server);

	return true;
}
