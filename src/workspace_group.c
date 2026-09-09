#include <stdlib.h>
#include <string.h>

#include "shale.h"

struct shale_monitor_role {
	char identity[128];
	char name[64];
	enum shale_monitor_role_policy policy;
	char fallback_role[64];
	bool collapsed;
	uint32_t collapsed_onto_monitor_id;
	struct wl_list link; /* server->monitor_roles */
};

struct shale_workspace_group_member {
	char role_name[64];
	char desktop_name[64];
	struct wl_list link; /* shale_workspace_group.members */
};

struct shale_workspace_group {
	char name[64];
	struct wl_list members; /* shale_workspace_group_member.link */
	struct wl_list link;	/* server->workspace_groups */
};

void shale_workspace_group_store_init(struct shale_server *server) {
	wl_list_init(&server->monitor_roles);
	wl_list_init(&server->workspace_groups);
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
}

struct shale_monitor_role *shale_monitor_role_declare(
    struct shale_server *server, const char *identity, const char *name,
    enum shale_monitor_role_policy policy, const char *fallback_role) {
	struct shale_monitor_role *r;
	wl_list_for_each(r, &server->monitor_roles, link) {
		if (strcmp(r->identity, identity) == 0) {
			goto found;
		}
	}
	r = shale_xcalloc(1, sizeof(*r));
	snprintf(r->identity, sizeof(r->identity), "%s", identity);
	wl_list_insert(server->monitor_roles.prev, &r->link);

found:
	snprintf(r->name, sizeof(r->name), "%s", name);
	r->policy = policy;
	const char *fb = "";
	if (fallback_role != NULL) {
		fb = fallback_role;
	}
	snprintf(r->fallback_role, sizeof(r->fallback_role), "%s", fb);

	/* A role declared after its monitor already connected (e.g. via
	 * shalec, or Lua reload against a live identity) must still get
	 * tagged -- server_new_output() only tags m->role at connect time,
	 * which already happened. */
	for (struct shale_monitor *m = server->mon_head; m != NULL;
	     m = m->next) {
		if (m->output == NULL) {
			continue;
		}
		char mid[128];
		shale_monitor_identity_string(m, mid, sizeof(mid));
		if (strcmp(mid, r->identity) == 0) {
			snprintf(m->role, sizeof(m->role), "%s", r->name);
			break;
		}
	}

	return r;
}

struct shale_monitor_role *
shale_monitor_role_find_by_identity(struct shale_server *server,
				    const char *identity) {
	struct shale_monitor_role *r;
	wl_list_for_each(r, &server->monitor_roles, link) {
		if (strcmp(r->identity, identity) == 0) {
			return r;
		}
	}
	return NULL;
}

struct shale_monitor_role *
shale_monitor_role_find_by_name(struct shale_server *server, const char *name) {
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

const char *
shale_monitor_role_get_identity(const struct shale_monitor_role *role) {
	return role->identity;
}

const char *
shale_monitor_role_get_fallback_role(const struct shale_monitor_role *role) {
	return role->fallback_role;
}

uint32_t shale_monitor_role_get_collapsed_onto_monitor_id(
    const struct shale_monitor_role *role) {
	return role->collapsed_onto_monitor_id;
}

void shale_monitor_role_for_each(struct shale_server *server,
				 void (*fn)(struct shale_monitor_role *role,
					    void *data),
				 void *data) {
	if (fn == NULL) {
		return;
	}
	struct shale_monitor_role *r;
	wl_list_for_each(r, &server->monitor_roles, link) { fn(r, data); }
}

bool shale_monitor_role_set_policy(struct shale_server *server,
				   const char *name,
				   enum shale_monitor_role_policy policy,
				   const char *fallback_role) {
	struct shale_monitor_role *r =
	    shale_monitor_role_find_by_name(server, name);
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
			      const char (*member_roles)[64],
			      const char (*member_desktops)[64],
			      int member_count) {
	struct shale_workspace_group *g;
	wl_list_for_each(g, &server->workspace_groups, link) {
		if (strcmp(g->name, name) == 0) {
			goto found;
		}
	}
	g = shale_xcalloc(1, sizeof(*g));
	snprintf(g->name, sizeof(g->name), "%s", name);
	wl_list_init(&g->members);
	wl_list_insert(server->workspace_groups.prev, &g->link);
	goto populate;

found:
	free_group_members(g);

populate:
	if (member_count > 32) {
		member_count = 32;
	}
	for (int i = 0; i < member_count; i++) {
		struct shale_workspace_group_member *mem =
		    shale_xcalloc(1, sizeof(*mem));
		snprintf(mem->role_name, sizeof(mem->role_name), "%s",
			 member_roles[i]);
		snprintf(mem->desktop_name, sizeof(mem->desktop_name), "%s",
			 member_desktops[i]);
		wl_list_insert(g->members.prev, &mem->link);
	}
	return g;
}

struct shale_workspace_group *
shale_workspace_group_find(struct shale_server *server, const char *name) {
	struct shale_workspace_group *g;
	wl_list_for_each(g, &server->workspace_groups, link) {
		if (strcmp(g->name, name) == 0) {
			return g;
		}
	}
	return NULL;
}

const char *
shale_workspace_group_get_name(const struct shale_workspace_group *group) {
	return group->name;
}

void shale_workspace_group_for_each(
    struct shale_server *server,
    void (*fn)(struct shale_workspace_group *group, void *data), void *data) {
	if (fn == NULL) {
		return;
	}
	struct shale_workspace_group *g;
	wl_list_for_each(g, &server->workspace_groups, link) { fn(g, data); }
}

void shale_workspace_group_member_for_each(struct shale_workspace_group *group,
					   void (*fn)(const char *role_name,
						      const char *desktop_name,
						      void *data),
					   void *data) {
	if (fn == NULL) {
		return;
	}
	struct shale_workspace_group_member *mem;
	wl_list_for_each(mem, &group->members, link) {
		fn(mem->role_name, mem->desktop_name, data);
	}
}

void shale_workspace_role_park(struct shale_server *server,
			       struct shale_monitor *m) {
	m->output = NULL;

	struct shale_event e = {0};
	e.type = EVENT_ROLE_PARK;
	e.monitor_id = m->id;
	snprintf(e.str_val, sizeof(e.str_val), "%s", m->role);
	shale_ipc_emit(server, &e);
}

/* fallback_monitor() in monitor.c is static; reimplemented here since this
 * file cannot reach it. */
static struct shale_monitor *
local_fallback_monitor(struct shale_server *server,
		       struct shale_monitor *removed) {
	for (struct shale_monitor *m = server->mon_head; m != NULL;
	     m = m->next) {
		if (m != removed && m->output != NULL) {
			return m;
		}
	}
	for (struct shale_monitor *m = server->mon_head; m != NULL;
	     m = m->next) {
		if (m != removed) {
			return m;
		}
	}
	return NULL;
}

static void unlink_monitor_local(struct shale_server *server,
				 struct shale_monitor *m) {
	if (m->prev != NULL) {
		m->prev->next = m->next;
	} else {
		server->mon_head = m->next;
	}
	if (m->next != NULL) {
		m->next->prev = m->prev;
	} else {
		server->mon_tail = m->prev;
	}
	m->prev = NULL;
	m->next = NULL;
}

void shale_workspace_role_collapse(struct shale_server *server,
				   struct shale_monitor *m, bool permanent) {
	struct shale_monitor_role *role =
	    shale_monitor_role_find_by_name(server, m->role);
	if (role == NULL) {
		return;
	}

	struct shale_monitor *dest = NULL;
	if (role->fallback_role[0] != '\0') {
		struct shale_monitor_role *fbrole =
		    shale_monitor_role_find_by_name(server,
						    role->fallback_role);
		if (fbrole != NULL) {
			for (struct shale_monitor *cand = server->mon_head;
			     cand != NULL; cand = cand->next) {
				if (cand->output != NULL &&
				    strcmp(cand->role, fbrole->name) == 0) {
					dest = cand;
					break;
				}
			}
		}
	}
	if (dest == NULL) {
		dest = local_fallback_monitor(server, m);
	}
	if (dest == NULL) {
		shale_log_warn(
		    "workspace_group: no destination monitor for role '%s' "
		    "collapse",
		    m->role);
		return;
	}

	char role_name[64];
	snprintf(role_name, sizeof(role_name), "%s", m->role);

	for (struct shale_desktop *d = m->desk_head; d != NULL; d = d->next) {
		d->monitor = dest;
		if (d->role[0] == '\0') {
			snprintf(d->role, sizeof(d->role), "%s", role_name);
		}
	}

	if (dest->desk_tail != NULL) {
		dest->desk_tail->next = m->desk_head;
		if (m->desk_head != NULL) {
			m->desk_head->prev = dest->desk_tail;
		}
	} else {
		dest->desk_head = m->desk_head;
	}
	if (m->desk_tail != NULL) {
		dest->desk_tail = m->desk_tail;
	}
	if (dest->desk == NULL) {
		dest->desk = m->desk_head;
	}

	uint32_t dest_id = dest->id;
	unlink_monitor_local(server, m);
	m->desk = NULL;
	m->desk_head = NULL;
	m->desk_tail = NULL;
	if (server->mon == m) {
		server->mon = dest;
	}
	free(m);

	role->collapsed = true;
	role->collapsed_onto_monitor_id = dest_id;

	shale_tree_relayout_monitor(server, dest);

	struct shale_event e = {0};
	e.type = permanent ? EVENT_ROLE_MOVE_TO_FALLBACK : EVENT_ROLE_COLLAPSE;
	e.monitor_id = dest_id;
	snprintf(e.str_val, sizeof(e.str_val), "%s", role_name);
	shale_ipc_emit(server, &e);
}

static void splice_desktop_onto(struct shale_monitor *dest,
				struct shale_desktop *d) {
	d->monitor = dest;
	d->prev = dest->desk_tail;
	d->next = NULL;
	if (dest->desk_tail != NULL) {
		dest->desk_tail->next = d;
	} else {
		dest->desk_head = d;
	}
	dest->desk_tail = d;
}

void shale_workspace_role_restore(struct shale_server *server,
				  struct shale_monitor_role *role,
				  struct shale_monitor *reconnected) {
	if (!role->collapsed) {
		return;
	}

	struct shale_monitor *src = NULL;
	for (struct shale_monitor *m = server->mon_head; m != NULL;
	     m = m->next) {
		if (m->id == role->collapsed_onto_monitor_id) {
			src = m;
			break;
		}
	}
	if (src == NULL) {
		role->collapsed = false;
		return;
	}

	struct shale_desktop *first_restored = NULL;
	struct shale_desktop *d = src->desk_head;
	while (d != NULL) {
		struct shale_desktop *next = d->next;
		if (strcmp(d->role, role->name) == 0) {
			if (d->prev != NULL) {
				d->prev->next = d->next;
			} else {
				src->desk_head = d->next;
			}
			if (d->next != NULL) {
				d->next->prev = d->prev;
			} else {
				src->desk_tail = d->prev;
			}
			if (src->desk == d) {
				src->desk = d->next;
				if (d->prev != NULL) {
					src->desk = d->prev;
				}
			}
			splice_desktop_onto(reconnected, d);
			if (first_restored == NULL) {
				first_restored = d;
			}
		}
		d = next;
	}

	if (reconnected->desk == NULL) {
		reconnected->desk = first_restored;
	}

	role->collapsed = false;
	shale_tree_relayout_monitor(server, reconnected);

	struct shale_event e = {0};
	e.type = EVENT_ROLE_RESTORE;
	e.monitor_id = reconnected->id;
	snprintf(e.str_val, sizeof(e.str_val), "%s", role->name);
	shale_ipc_emit(server, &e);
}

bool shale_workspace_role_reclaim(struct shale_server *server,
				  const char *role_name,
				  struct shale_monitor *dest, char *err,
				  size_t errlen) {
	struct shale_monitor_role *role =
	    shale_monitor_role_find_by_name(server, role_name);
	if (role == NULL) {
		snprintf(err, errlen, "no such role '%s'", role_name);
		return false;
	}

	/* A purely parked (never collapsed) role's monitor keeps its whole
	 * ring intact with no per-desktop d->role tags -- unlike collapse,
	 * park never tags them. Splice that entire ring onto dest first,
	 * tagging as we go, before the tagged-desktop scan below (which only
	 * finds desktops left behind by a prior collapse). */
	for (struct shale_monitor *m = server->mon_head; m != NULL;
	     m = m->next) {
		if (m == dest || m->output != NULL ||
		    strcmp(m->role, role_name) != 0) {
			continue;
		}
		for (struct shale_desktop *d = m->desk_head; d != NULL;
		     d = d->next) {
			if (d->role[0] == '\0') {
				snprintf(d->role, sizeof(d->role), "%s",
					 role_name);
			}
		}
		if (m->desk_head != NULL) {
			if (dest->desk_tail != NULL) {
				dest->desk_tail->next = m->desk_head;
				m->desk_head->prev = dest->desk_tail;
			} else {
				dest->desk_head = m->desk_head;
			}
			dest->desk_tail = m->desk_tail;
			if (dest->desk == NULL) {
				dest->desk = m->desk_head;
			}
		}
		m->desk = NULL;
		m->desk_head = NULL;
		m->desk_tail = NULL;
		break;
	}

	for (struct shale_monitor *m = server->mon_head; m != NULL;
	     m = m->next) {
		if (m == dest) {
			continue;
		}
		struct shale_desktop *d = m->desk_head;
		while (d != NULL) {
			struct shale_desktop *next = d->next;
			if (strcmp(d->role, role_name) == 0) {
				if (d->prev != NULL) {
					d->prev->next = d->next;
				} else {
					m->desk_head = d->next;
				}
				if (d->next != NULL) {
					d->next->prev = d->prev;
				} else {
					m->desk_tail = d->prev;
				}
				if (m->desk == d) {
					m->desk = d->next;
					if (d->prev != NULL) {
						m->desk = d->prev;
					}
				}
				splice_desktop_onto(dest, d);
			}
			d = next;
		}
	}

	struct shale_monitor *empty_parked = NULL;
	for (struct shale_monitor *m = server->mon_head; m != NULL;
	     m = m->next) {
		if (m != dest && m->output == NULL &&
		    strcmp(m->role, role_name) == 0 && m->desk_head == NULL) {
			empty_parked = m;
			break;
		}
	}
	if (empty_parked != NULL) {
		unlink_monitor_local(server, empty_parked);
		if (server->mon == empty_parked) {
			server->mon = dest;
		}
		free(empty_parked);
	}

	role->collapsed = false;

	shale_tree_relayout_monitor(server, dest);

	struct shale_event e = {0};
	e.type = EVENT_ROLE_RESTORE;
	e.monitor_id = dest->id;
	snprintf(e.str_val, sizeof(e.str_val), "%s", role_name);
	shale_ipc_emit(server, &e);
	return true;
}

bool shale_workspace_group_activate(struct shale_server *server,
				    struct shale_workspace_group *group,
				    char *err, size_t errlen) {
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
		for (struct shale_monitor *m = server->mon_head; m != NULL;
		     m = m->next) {
			if (m->output != NULL &&
			    strcmp(m->role, role->name) == 0) {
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
			d = shale_monitor_add_desktop(server, live,
						      mem->desktop_name);
		}

		if (pair_count < 32) {
			pair_monitor[pair_count] = live;
			pair_desktop[pair_count] = d;
			pair_count++;
		}
	}

	for (int i = 0; i < pair_count; i++) {
		(void)pair_monitor[i];
		shale_desktop_focus(server, pair_desktop[i]);
	}

	return true;
}
