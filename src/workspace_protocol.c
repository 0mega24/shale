#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <wlr/types/wlr_ext_workspace_v1.h>
#include "shale.h"

struct workspace_group {
	uint32_t id;
	bool seen;
	struct wlr_ext_workspace_group_handle_v1 *handle;
	struct wlr_output *output;
	struct wl_listener output_destroy;
	struct wl_list link;
};
struct workspace {
	uint32_t id;
	bool seen;
	struct wlr_ext_workspace_handle_v1 *handle;
	struct wl_list link;
};
struct shale_workspaces {
	struct shale_server *server;
	struct wlr_ext_workspace_manager_v1 *manager;
	struct wl_list groups, workspaces;
	struct wl_listener commit;
	struct wl_event_source *idle;
};
static struct shale_monitor *monitor(struct shale_server *s, uint32_t id) {
	for (struct shale_monitor *m = s->mon_head; m; m = m->next) {
		if (m->id == id) {
			return m;
		}
	}
	return NULL;
}
static struct shale_desktop *desktop(struct shale_server *s, uint32_t id) {
	for (struct shale_monitor *m = s->mon_head; m; m = m->next) {
		for (struct shale_desktop *d = m->desk_head; d; d = d->next) {
			if (d->id == id) {
				return d;
			}
		}
	}
	return NULL;
}
static void output_destroyed(struct wl_listener *listener, void *data) {
	(void)data;
	struct workspace_group *group =
	    wl_container_of(listener, group, output_destroy);
	group->output = NULL;
	wl_list_remove(&group->output_destroy.link);
	wl_list_init(&group->output_destroy.link);
}
static struct workspace_group *get_group(struct shale_workspaces *state,
					 uint32_t id) {
	struct workspace_group *group;
	wl_list_for_each(group, &state->groups, link) {
		if (group->id == id) {
			return group;
		}
	}
	group = shale_xcalloc(1, sizeof(*group));
	group->id = id;
	group->handle = wlr_ext_workspace_group_handle_v1_create(
	    state->manager,
	    EXT_WORKSPACE_GROUP_HANDLE_V1_GROUP_CAPABILITIES_CREATE_WORKSPACE);
	if (!group->handle) {
		free(group);
		return NULL;
	}
	group->handle->data = group;
	group->output_destroy.notify = output_destroyed;
	wl_list_init(&group->output_destroy.link);
	wl_list_insert(&state->groups, &group->link);
	return group;
}
static struct workspace *get_workspace(struct shale_workspaces *state,
				       uint32_t id) {
	struct workspace *entry;
	wl_list_for_each(entry, &state->workspaces, link) {
		if (entry->id == id) {
			return entry;
		}
	}
	entry = shale_xcalloc(1, sizeof(*entry));
	entry->id = id;
	char stable_id[64];
	snprintf(stable_id, sizeof(stable_id), "shale-desktop-%u", id);
	entry->handle = wlr_ext_workspace_handle_v1_create(
	    state->manager, stable_id,
	    EXT_WORKSPACE_HANDLE_V1_WORKSPACE_CAPABILITIES_ACTIVATE |
		EXT_WORKSPACE_HANDLE_V1_WORKSPACE_CAPABILITIES_ASSIGN |
		EXT_WORKSPACE_HANDLE_V1_WORKSPACE_CAPABILITIES_REMOVE);
	if (!entry->handle) {
		free(entry);
		return NULL;
	}
	entry->handle->data = entry;
	wl_list_insert(&state->workspaces, &entry->link);
	return entry;
}
static bool urgent(struct shale_server *s, struct shale_desktop *d) {
	for (struct shale_node *n = shale_first_extrema(d->root); n;
	     n = shale_next_leaf(n, d->root)) {
		if (n->flags & NODE_FLAG_URGENT) {
			return true;
		}
	}
	struct shale_floating_entry *entry;
	wl_list_for_each(entry, &s->floating.entries, link) {
		if (entry->desktop == d && entry->toplevel->node &&
		    (entry->toplevel->node->flags & NODE_FLAG_URGENT)) {
			return true;
		}
	}
	return false;
}
static void update(void *data) {
	struct shale_workspaces *state = data;
	state->idle = NULL;
	struct workspace_group *group, *gtmp;
	struct workspace *entry, *tmp;
	wl_list_for_each(group, &state->groups, link) {
		group->seen = false;
	}
	wl_list_for_each(entry, &state->workspaces, link) {
		entry->seen = false;
	}
	for (struct shale_monitor *m = state->server->mon_head; m;
	     m = m->next) {
		group = get_group(state, m->id);
		if (!group) {
			continue;
		}
		group->seen = true;
		struct wlr_output *output =
		    m->output ? m->output->wlr_output : NULL;
		if (output != group->output) {
			if (group->output) {
				wlr_ext_workspace_group_handle_v1_output_leave(
				    group->handle, group->output);
				wl_list_remove(&group->output_destroy.link);
				wl_list_init(&group->output_destroy.link);
			}
			group->output = output;
			if (output) {
				wlr_ext_workspace_group_handle_v1_output_enter(
				    group->handle, output);
				wl_signal_add(&output->events.destroy,
					      &group->output_destroy);
			}
		}
		uint32_t index = 0;
		for (struct shale_desktop *d = m->desk_head; d;
		     d = d->next, index++) {
			entry = get_workspace(state, d->id);
			if (!entry) {
				continue;
			}
			entry->seen = true;
			wlr_ext_workspace_handle_v1_set_group(entry->handle,
							      group->handle);
			wlr_ext_workspace_handle_v1_set_name(entry->handle,
							     d->name);
			wlr_ext_workspace_handle_v1_set_coordinates(
			    entry->handle, &index, 1);
			wlr_ext_workspace_handle_v1_set_active(entry->handle,
							       m->desk == d);
			wlr_ext_workspace_handle_v1_set_urgent(
			    entry->handle, urgent(state->server, d));
		}
	}
	wl_list_for_each_safe(entry, tmp, &state->workspaces, link) {
		if (entry->seen) {
			continue;
		}
		wlr_ext_workspace_handle_v1_destroy(entry->handle);
		wl_list_remove(&entry->link);
		free(entry);
	}
	wl_list_for_each_safe(group, gtmp, &state->groups, link) {
		if (group->seen) {
			continue;
		}
		wl_list_remove(&group->output_destroy.link);
		wlr_ext_workspace_group_handle_v1_destroy(group->handle);
		wl_list_remove(&group->link);
		free(group);
	}
}
void shale_workspaces_schedule(struct shale_server *s) {
	if (s->workspaces && !s->workspaces->idle) {
		s->workspaces->idle = wl_event_loop_add_idle(
		    wl_display_get_event_loop(s->wl_display), update,
		    s->workspaces);
	}
}
static struct shale_desktop *
from_handle(struct shale_server *s,
	    struct wlr_ext_workspace_handle_v1 *handle) {
	struct workspace *entry = handle ? handle->data : NULL;
	return entry ? desktop(s, entry->id) : NULL;
}
static struct shale_monitor *
from_group(struct shale_server *s,
	   struct wlr_ext_workspace_group_handle_v1 *handle) {
	struct workspace_group *entry = handle ? handle->data : NULL;
	return entry ? monitor(s, entry->id) : NULL;
}
static bool has_floating(struct shale_server *s, struct shale_desktop *d) {
	struct shale_floating_entry *entry;
	wl_list_for_each(entry, &s->floating.entries, link) {
		if (entry->desktop == d) {
			return true;
		}
	}
	return false;
}
static void committed(struct wl_listener *listener, void *data) {
	struct shale_workspaces *state =
	    wl_container_of(listener, state, commit);
	struct shale_server *s = state->server;
	struct wlr_ext_workspace_v1_commit_event *event = data;
	if (s->session_locked) {
		return;
	}
	struct wlr_ext_workspace_v1_request *request;
	wl_list_for_each(request, event->requests, link) {
		char err[256];
		struct shale_desktop *d;
		struct shale_monitor *m;
		switch (request->type) {
		case WLR_EXT_WORKSPACE_V1_REQUEST_CREATE_WORKSPACE:
			m = from_group(s, request->create_workspace.group);
			if (!m || !request->create_workspace.name[0] ||
			    strlen(request->create_workspace.name) >= 64) {
				break;
			}
			for (d = m->desk_head; d; d = d->next) {
				if (!strcmp(d->name,
					    request->create_workspace.name)) {
					break;
				}
			}
			if (!d) {
				shale_monitor_add_desktop(
				    s, m, request->create_workspace.name);
			}
			break;
		case WLR_EXT_WORKSPACE_V1_REQUEST_ACTIVATE:
			d = from_handle(s, request->activate.workspace);
			if (d) {
				shale_desktop_focus(s, d);
			}
			break;
		case WLR_EXT_WORKSPACE_V1_REQUEST_ASSIGN:
			d = from_handle(s, request->assign.workspace);
			m = from_group(s, request->assign.group);
			if (d && m) {
				shale_desktop_move_to_monitor(s, d, m, err,
							      sizeof(err));
			}
			break;
		case WLR_EXT_WORKSPACE_V1_REQUEST_REMOVE:
			d = from_handle(s, request->remove.workspace);
			if (d && !has_floating(s, d)) {
				shale_desktop_remove(s, d, err, sizeof(err));
			}
			break;
		case WLR_EXT_WORKSPACE_V1_REQUEST_DEACTIVATE:
			/* A monitor always has an active desktop; not
			 * advertised. */
			break;
		}
	}
	shale_workspaces_schedule(s);
}
bool shale_workspaces_init(struct shale_server *s) {
	struct shale_workspaces *state = shale_xcalloc(1, sizeof(*state));
	state->server = s;
	wl_list_init(&state->groups);
	wl_list_init(&state->workspaces);
	state->manager = wlr_ext_workspace_manager_v1_create(s->wl_display, 1);
	if (!state->manager) {
		free(state);
		return false;
	}
	s->workspaces = state;
	state->commit.notify = committed;
	wl_signal_add(&state->manager->events.commit, &state->commit);
	shale_workspaces_schedule(s);
	return true;
}
void shale_workspaces_finish(struct shale_server *s) {
	struct shale_workspaces *state = s->workspaces;
	if (!state) {
		return;
	}
	if (state->idle) {
		wl_event_source_remove(state->idle);
	}
	wl_list_remove(&state->commit.link);
	struct workspace *entry, *tmp;
	wl_list_for_each_safe(entry, tmp, &state->workspaces, link) {
		wlr_ext_workspace_handle_v1_destroy(entry->handle);
		wl_list_remove(&entry->link);
		free(entry);
	}
	struct workspace_group *group, *gtmp;
	wl_list_for_each_safe(group, gtmp, &state->groups, link) {
		wl_list_remove(&group->output_destroy.link);
		wlr_ext_workspace_group_handle_v1_destroy(group->handle);
		wl_list_remove(&group->link);
		free(group);
	}
	free(state);
	s->workspaces = NULL;
}
