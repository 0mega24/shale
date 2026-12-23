// SPDX-License-Identifier: BSD-2-Clause
#include <stdlib.h>
#include <string.h>

#include "shale.h"

struct shale_monitor_role {
	char identity[SHALE_MONITOR_IDENTITY_SIZE];
	char name[64];
	enum shale_monitor_role_policy policy;
	char fallback_role[64];
	bool from_lua;
	struct wl_list link; /* server->monitor_roles */
};

struct shale_workspace_group_member {
	char role_name[64];
	char desktop_name[64];
	struct wl_list link; /* shale_workspace_group.members */
};

struct shale_workspace_group {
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

/* A desktop that was reclaimed from a role has its new name. Each tag is renamed once, because a
 * role can get the old name of another one. */
static void rename_tags(struct shale_server *server, const struct wl_list *old_roles) {
	struct shale_desktop *d;
	wl_list_for_each(d, &server->sections, line) {
		rename_tag(server, old_roles, &d->role);
	}
}

/* Each monitor has the role with its identity, or none. */
static void tag_monitors(struct shale_server *server) {
	shale_events_mark(server,
			  SHALE_EVENTS_SCREENS | SHALE_EVENTS_SECTIONS | SHALE_EVENTS_WORKSPACES);
	struct shale_monitor *m;
	wl_list_for_each(m, &server->known_monitors, known) {
		struct shale_monitor_role *r =
		    shale_monitor_role_find_by_identity(server, m->identity);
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
		free(old);
	}
	tag_monitors(server);
	struct shale_workspace_group *g, *gtmp;
	wl_list_for_each_safe(g, gtmp, old_groups, link) {
		wl_list_remove(&g->link);
		if (!g->from_lua && shale_workspace_group_find(server, g->name) == NULL) {
			wl_list_insert(server->workspace_groups.prev, &g->link);
			continue;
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

bool shale_monitor_role_is_collapsed(struct shale_server *server,
				     const struct shale_monitor_role *role) {
	const struct shale_monitor *m;
	wl_list_for_each(m, &server->known_monitors, known) {
		if (strcmp(m->identity, role->identity) == 0) {
			return m->left && role->policy != ROLE_POLICY_PARK;
		}
	}
	return false;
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

uint32_t shale_desktop_workspace(struct shale_server *server, const struct shale_desktop *d) {
	const struct shale_section *section = shale_section_find(&server->model, d->section);
	return section != NULL ? section->workspace : 0;
}

/* The role of its screen, also after `group -m` brought it to another one. */
static const char *role_of(const struct shale_desktop *d) {
	if (d->role[0] != '\0') {
		return d->role;
	}
	return d->home->role;
}

/* The group that it is a member of, else its own name. */
const char *shale_desktop_workspace_name(struct shale_server *server,
					 const struct shale_desktop *d) {
	const char *role = role_of(d);
	struct shale_workspace_group *g;
	wl_list_for_each(g, &server->workspace_groups, link) {
		struct shale_workspace_group_member *mem;
		wl_list_for_each(mem, &g->members, link) {
			if (strcmp(mem->role_name, role) == 0 &&
			    strcmp(mem->desktop_name, d->name) == 0) {
				return g->name;
			}
		}
	}
	return d->name[0] != '\0' ? d->name : "0";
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

	struct shale_desktop *d;
	wl_list_for_each(d, &server->sections, line) {
		if (strcmp(role_of(d), role_name) != 0) {
			continue;
		}
		snprintf(d->role, sizeof(d->role), "%s", role_name);
		shale_placement_settle_on(server, d, dest);
	}
	shale_placement_update(server);
	shale_refocus(server);

	struct shale_event e = {0};
	e.type = EVENT_ROLE_RESTORE;
	e.monitor_id = dest->id;
	snprintf(e.str_val, sizeof(e.str_val), "%s", role_name);
	shale_ipc_emit(server, &e);
	return true;
}

static bool has_desktop(struct shale_server *server, const struct shale_monitor *m,
			const char *name) {
	const struct shale_desktop *d;
	wl_list_for_each(d, &server->sections, line) {
		if ((d->home == m || d->monitor == m) && strcmp(d->name, name) == 0) {
			return true;
		}
	}
	return false;
}

bool shale_workspace_group_activate(struct shale_server *server,
				    struct shale_workspace_group *group, char *err, size_t errlen) {
	(void)err;
	(void)errlen;

	struct shale_workspace_group_member *mem;
	wl_list_for_each(mem, &group->members, link) {
		struct shale_monitor *m = server->mon_head;
		while (m != NULL && (m->output == NULL || strcmp(m->role, mem->role_name) != 0)) {
			m = m->next;
		}
		if (m != NULL && !has_desktop(server, m, mem->desktop_name)) {
			shale_monitor_add_desktop(server, m, mem->desktop_name);
		}
	}
	shale_placement_show_workspace(server, group->name);
	/* The focus stays on its screen, also when that has no part of the workspace. */
	if (server->mon != NULL) {
		shale_desktop_focus(server, server->mon->desk);
	}
	shale_refocus(server);

	return true;
}
