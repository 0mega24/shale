// SPDX-License-Identifier: BSD-2-Clause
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
static void output_destroyed(struct wl_listener *listener, void *data) {
	(void)data;
	struct workspace_group *group = wl_container_of(listener, group, output_destroy);
	group->output = NULL;
	wl_list_remove(&group->output_destroy.link);
	wl_list_init(&group->output_destroy.link);
}
static struct workspace_group *get_group(struct shale_workspaces *state, uint32_t id) {
	struct workspace_group *group;
	wl_list_for_each(group, &state->groups, link) {
		if (group->id == id) {
			return group;
		}
	}
	group = shale_xcalloc(1, sizeof(*group));
	group->id = id;
	group->handle = wlr_ext_workspace_group_handle_v1_create(state->manager, 0);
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
static struct workspace *get_workspace(struct shale_workspaces *state, uint32_t id) {
	struct workspace *entry;
	wl_list_for_each(entry, &state->workspaces, link) {
		if (entry->id == id) {
			return entry;
		}
	}
	entry = shale_xcalloc(1, sizeof(*entry));
	entry->id = id;
	char stable_id[64];
	snprintf(stable_id, sizeof(stable_id), "shale-subspace-%u", id);
	entry->handle = wlr_ext_workspace_handle_v1_create(
	    state->manager, stable_id, EXT_WORKSPACE_HANDLE_V1_WORKSPACE_CAPABILITIES_ACTIVATE);
	if (!entry->handle) {
		free(entry);
		return NULL;
	}
	entry->handle->data = entry;
	wl_list_insert(&state->workspaces, &entry->link);
	return entry;
}
static bool urgent(struct shale_server *s, shale_id d) {
	struct shale_toplevel *toplevel;
	wl_list_for_each(toplevel, &s->capture_toplevels, capture_link) {
		if (shale_toplevel_subspace(toplevel) == d &&
		    (toplevel->flags & SHALE_WINDOW_FLAG_URGENT)) {
			return true;
		}
	}
	return false;
}
/* Those that are on no monitor have no group. */
static void update_workspaces(struct shale_workspaces *state, shale_id m,
			      struct workspace_group *group) {
	uint32_t index = 0;
	shale_for_each_subspace(d, state->server, m) {
		uint32_t place = index++;
		struct workspace *entry = get_workspace(state, d);
		if (!entry) {
			continue;
		}
		entry->seen = true;
		wlr_ext_workspace_handle_v1_set_group(entry->handle, group ? group->handle : NULL);
		wlr_ext_workspace_handle_v1_set_name(entry->handle,
						     shale_subspace_name(state->server, d));
		wlr_ext_workspace_handle_v1_set_coordinates(entry->handle, &place, 1);
		wlr_ext_workspace_handle_v1_set_active(entry->handle,
						       shale_subspace_shown(state->server, d));
		wlr_ext_workspace_handle_v1_set_urgent(entry->handle, urgent(state->server, d));
	}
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
	shale_for_each_monitor(m, state->server) {
		group = get_group(state, m);
		if (!group) {
			continue;
		}
		const struct shale_output *shown = shale_monitor_output(state->server, m);
		struct wlr_output *output = shown ? shown->wlr_output : NULL;
		group->seen = true;
		if (output != group->output) {
			if (group->output) {
				wlr_ext_workspace_group_handle_v1_output_leave(group->handle,
									       group->output);
				wl_list_remove(&group->output_destroy.link);
				wl_list_init(&group->output_destroy.link);
			}
			group->output = output;
			if (output) {
				wlr_ext_workspace_group_handle_v1_output_enter(group->handle,
									       output);
				wl_signal_add(&output->events.destroy, &group->output_destroy);
			}
		}
		update_workspaces(state, m, group);
	}
	update_workspaces(state, 0, NULL);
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
		    wl_display_get_event_loop(s->wl_display), update, s->workspaces);
	}
}
static shale_id from_handle(struct wlr_ext_workspace_handle_v1 *handle) {
	struct workspace *entry = handle ? handle->data : NULL;
	return entry ? entry->id : 0;
}
static void committed(struct wl_listener *listener, void *data) {
	struct shale_workspaces *state = wl_container_of(listener, state, commit);
	struct shale_server *s = state->server;
	struct wlr_ext_workspace_v1_commit_event *event = data;
	if (s->session_locked) {
		return;
	}
	struct wlr_ext_workspace_v1_request *request;
	wl_list_for_each(request, event->requests, link) {
		shale_id d;
		switch (request->type) {
		case WLR_EXT_WORKSPACE_V1_REQUEST_ACTIVATE:
			d = from_handle(request->activate.workspace);
			if (d) {
				shale_focus_subspace(s, d);
			}
			break;
		case WLR_EXT_WORKSPACE_V1_REQUEST_CREATE_WORKSPACE:
		case WLR_EXT_WORKSPACE_V1_REQUEST_ASSIGN:
		case WLR_EXT_WORKSPACE_V1_REQUEST_REMOVE:
		case WLR_EXT_WORKSPACE_V1_REQUEST_DEACTIVATE:
			break; /* not advertised: only the config has workspaces */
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
