// SPDX-License-Identifier: BSD-2-Clause
/* A monitor is an id of core. This file joins it with its output, its settings and its names. */
#include <assert.h>
#include <errno.h>
#include <limits.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <wlr/types/wlr_output.h>

#include "shale.h"

bool shale_monitor_has_place(const struct shale_server *server, shale_id m) {
	return shale_monitor_live(server, m) || shale_monitor_subspace(server, m) != 0;
}

shale_id shale_monitor_next_placed(struct shale_server *server, shale_id after, bool forward) {
	shale_id id = after;
	while ((id = shale_monitor_next(&server->model, id, forward)) != 0 &&
	       !shale_monitor_has_place(server, id)) {
	}
	return id;
}

shale_id shale_monitor_attach_output(struct shale_server *server, struct shale_output *output,
				     const char *name, struct wlr_box rect) {
	/* A unit fixture can bind an output that has only a name. */
	const struct wlr_output named = {.name = (char *)name};
	shale_id m = shale_placement_connect(
	    server, output->wlr_output != NULL ? output->wlr_output : &named, rect);
	output->monitor = m;
	shale_placement_set_area(server, m, shale_monitor_content_rect(server, m));
	shale_events_changed(server, SHALE_EVENTS_MONITORS);
	return m;
}

struct shale_output *shale_monitor_output(const struct shale_server *server, shale_id m) {
	struct shale_output *output;
	if (m == 0) {
		return NULL;
	}
	wl_list_for_each(output, &server->outputs, link) {
		if (output->monitor == m) {
			return output;
		}
	}
	return NULL;
}

shale_id shale_focused_monitor(struct shale_server *server) { return server->focused_monitor; }

shale_id shale_monitor_subspace(const struct shale_server *server, shale_id m) {
	return shale_monitor_find(&server->model, m) != NULL
		   ? server->model.now.monitors[shale_id_row(m)].subspace
		   : 0;
}

shale_id shale_monitor_at(struct shale_server *server, double lx, double ly) {
	shale_for_each_monitor(m, server) {
		struct wlr_box box = shale_monitor_box(server, m);
		/* One that is away keeps its box, and a live one can be there now. */
		if (shale_monitor_live(server, m) && wlr_box_contains_point(&box, lx, ly)) {
			return m;
		}
	}
	return 0;
}

/* For a press on no window. A layer that has the keyboard keeps it, so on the same monitor nothing
 * changes and the window that waits for the keyboard goes on waiting. */
void shale_monitor_press(struct shale_server *server, double lx, double ly) {
	shale_id m = shale_monitor_at(server, lx, ly);
	if (m != 0 && (m != server->focused_monitor || !shale_layer_focus_exclusive(server))) {
		shale_focus_monitor(server, m);
	}
}

shale_id shale_toplevel_monitor(const struct shale_server *server,
				const struct shale_toplevel *toplevel) {
	shale_id d = toplevel != NULL ? shale_toplevel_subspace(toplevel) : 0;
	if (d == 0) {
		return 0;
	}
	shale_id m = server->model.now.windows[shale_id_row(toplevel->id)].monitor;
	return m != 0 ? m : shale_subspace_find_home(&server->model, d);
}

/* Insets use transformed, logical output coordinates. Invalid values are
 * ignored and oversized pairs are clamped to leave at least one pixel. */
static int underscan_margin(const struct shale_server *server, shale_id m, const char *key) {
	const char *value = shale_config_get_for_monitor(server, m, key);
	if (value == NULL || value[0] == '\0') {
		return 0;
	}
	char *end;
	errno = 0;
	long n = strtol(value, &end, 10);
	if (errno || *end || n < 0 || n > INT_MAX) {
		return 0;
	}
	return (int)n;
}

struct wlr_box shale_monitor_content_rect(const struct shale_server *server, shale_id m) {
	if (m == 0) {
		return (struct wlr_box){0};
	}
	struct wlr_box box = shale_monitor_box(server, m);
	if (box.width <= 0 || box.height <= 0) {
		return box;
	}
	int left = underscan_margin(server, m, "underscan.left");
	int right = underscan_margin(server, m, "underscan.right");
	int top = underscan_margin(server, m, "underscan.top");
	int bottom = underscan_margin(server, m, "underscan.bottom");
	left = left < box.width ? left : box.width - 1;
	right = right < box.width - left ? right : box.width - left - 1;
	top = top < box.height ? top : box.height - 1;
	bottom = bottom < box.height - top ? bottom : box.height - top - 1;
	box.x += left;
	box.y += top;
	box.width -= left + right;
	box.height -= top + bottom;
	return box;
}

struct wlr_box shale_box_from_core(struct shale_box box) {
	return (struct wlr_box){box.x, box.y, box.width, box.height};
}

struct wlr_box shale_monitor_box(const struct shale_server *server, shale_id m) {
	const struct shale_monitor *monitor = shale_monitor_find(&server->model, m);
	/* An output without a mode has no size, and core has one pixel for it. */
	if (monitor == NULL || (monitor->box.width == 1 && monitor->box.height == 1)) {
		return (struct wlr_box){0};
	}
	return shale_box_from_core(monitor->box);
}

struct wlr_box shale_monitor_free_rect(const struct shale_server *server, shale_id m) {
	return shale_box_from_core(shale_monitor_find(&server->model, m)->area);
}

bool shale_focus_monitor(struct shale_server *server, shale_id m) {
	/* A parked or suspended monitor shows nothing: focus there would hide new windows. */
	if (shale_monitor_output(server, m) == NULL) {
		return false;
	}
	shale_monitor_focus(&server->model, m);
	shale_focus_update_monitor(server);
	shale_layer_forget_focus(server);
	shale_pointer_follow(server, false);
	shale_focus_give(server);
	shale_tree_relayout_monitor(server, m);
	return true;
}

static int clamp_axis(int pos, int size, int min, int max) {
	if (size >= max - min) {
		return min;
	}
	if (pos < min) {
		return min;
	}
	if (pos + size > max) {
		return max - size;
	}
	return pos;
}

struct wlr_box shale_monitor_visible_part(struct shale_server *server, shale_id home,
					  struct wlr_box box) {
	struct wlr_box part = {0}, on = shale_monitor_box(server, home);
	if (wlr_box_intersection(&part, &box, &on)) {
		return part;
	}
	shale_for_each_monitor(m, server) {
		on = shale_monitor_box(server, m);
		if (shale_monitor_output(server, m) != NULL &&
		    wlr_box_intersection(&part, &box, &on)) {
			return part;
		}
	}
	return (struct wlr_box){0};
}

void shale_monitor_keep_on(struct shale_server *server, shale_id m, struct wlr_box *box) {
	struct wlr_box part, on = shale_monitor_box(server, m);
	if (!wlr_box_empty(&on) && !wlr_box_intersection(&part, box, &on)) {
		box->x = clamp_axis(box->x, box->width, on.x, on.x + on.width);
		box->y = clamp_axis(box->y, box->height, on.y, on.y + on.height);
	}
}

void shale_monitor_keep_reachable(struct shale_server *server, shale_id home, struct wlr_box *box) {
	/* While its own monitor is away the box is for another one, or none is left. */
	if (!shale_monitor_live(server, home)) {
		return;
	}
	struct wlr_box part = shale_monitor_visible_part(server, home, *box);
	if (wlr_box_empty(&part)) {
		shale_monitor_keep_on(server, home, box);
	}
}

/* Also without an output while the console shows another session: that comes back. */
bool shale_monitor_live(const struct shale_server *server, shale_id m) {
	const struct shale_monitor *monitor = shale_monitor_find(&server->model, m);
	return monitor != NULL && monitor->connected;
}

shale_id shale_monitor_showing(struct shale_server *server, struct shale_toplevel *t) {
	if (t == NULL) {
		return 0;
	}
	shale_id m = 0;
	if (shale_placement_is_scratchpad(t)) {
		m = t->scratchpad_monitor;
	} else if (shale_toplevel_workspace_shown(t) && !shale_toplevel_is_minimized(t) &&
		   !shale_toplevel_out_of_view(t)) {
		m = shale_toplevel_monitor(server, t);
	}
	return shale_monitor_live(server, m) ? m : 0;
}

void shale_monitors_place(struct shale_server *server) {
	shale_placement_update(server);
	shale_refocus(server);
}

void shale_monitor_unbind_output(struct shale_server *server, shale_id m) {
	if (m == 0) {
		return;
	}
	shale_placement_disconnect(server, m);
	shale_refocus(server);
}

const char *shale_monitor_label(const struct shale_server *server, shale_id m) {
	return shale_monitor_name(shale_monitor_find(&server->model, m));
}

/* One with the name of its connector gets the name of its new connector when a dock moves it. */
void shale_monitor_rename(struct shale_server *server, shale_id m, const char *name) {
	bool by_connector = strcmp(name, shale_monitor_connector(server, m)) == 0;
	bool set = shale_monitor_set_name(&server->model, m, by_connector ? "" : name);
	assert(set); /* the config and the commands refuse one that is too long */
	(void)set;
	shale_events_changed(server, SHALE_EVENTS_MONITORS);
}

bool shale_monitor_matches_name(const struct shale_server *server, shale_id m, const char *name) {
	if (m == 0 || name == NULL || name[0] == '\0') {
		return false;
	}
	return strcmp(name, shale_monitor_label(server, m)) == 0 ||
	       strcmp(name, shale_monitor_connector(server, m)) == 0 ||
	       strcmp(name, shale_monitor_identity(server, m)) == 0;
}

/* Names win over connectors, so a monitor renamed to another output's connector stays addressable
 * by its name. */
shale_id shale_monitor_by_name(struct shale_server *server, const char *name) {
	shale_for_each_monitor(m, server) {
		if (strcmp(name, shale_monitor_label(server, m)) == 0) {
			return m;
		}
	}
	shale_for_each_monitor(m, server) {
		if (shale_monitor_matches_name(server, m, name)) {
			return m;
		}
	}
	return 0;
}

shale_id shale_listed_primary(struct shale_server *server) {
	const char *list = shale_config_get(server, "monitor.primary");
	char name[SHALE_MONITOR_IDENTITY_SIZE];
	while (shale_config_list_next(&list, name, sizeof(name))) {
		shale_for_each_monitor(m, server) {
			if (shale_monitor_output(server, m) != NULL &&
			    shale_monitor_matches_name(server, m, name)) {
				return m;
			}
		}
	}
	return 0;
}

shale_id shale_primary_monitor(struct shale_server *server) {
	shale_id m = shale_listed_primary(server);
	if (m != 0) {
		return m;
	}
	shale_for_each_monitor(first, server) {
		if (shale_monitor_output(server, first) !=
		    NULL) { /* not a mirror and not a disabled one */
			return first;
		}
	}
	return 0;
}

/* It comes first in the list, and is there once. What no longer fits falls off the end. */
void shale_monitor_make_primary(struct shale_server *server, shale_id m) {
	char list[sizeof(((struct shale_config_entry *)NULL)->value)];
	char name[SHALE_MONITOR_IDENTITY_SIZE];
	snprintf(list, sizeof(list), "%s", shale_monitor_identity(server, m));
	if (strchr(list, ';') != NULL) {
		snprintf(list, sizeof(list), "%s", shale_monitor_connector(server, m));
	}
	const char *old = shale_config_get(server, "monitor.primary");
	while (shale_config_list_next(&old, name, sizeof(name))) {
		size_t length = strlen(list);
		if (name[0] == '\0' || shale_monitor_matches_name(server, m, name)) {
			continue;
		}
		size_t room = sizeof(list) - length;
		if ((size_t)snprintf(list + length, room, "; %s", name) >= room) {
			list[length] = '\0';
		}
	}
	shale_config_set(server, "monitor.primary", list);
	shale_config_applied(server, "monitor.primary");
}

/* While it is away, the one that it had. */
const char *shale_monitor_connector(const struct shale_server *server, shale_id m) {
	return shale_monitor_find(&server->model, m)->connector;
}

const char *shale_monitor_identity(const struct shale_server *server, shale_id m) {
	return shale_monitor_find(&server->model, m)->identity;
}

bool shale_string_is_monitor_identity(const char *s) {
	if (s == NULL) {
		return false;
	}
	const char *first = strchr(s, ':');
	if (first == NULL || first == s) {
		return false;
	}
	const char *second = strchr(first + 1, ':');
	if (second == NULL || second == first + 1) {
		return false;
	}
	if (strchr(second + 1, ':') != NULL || second[1] == '\0') {
		return false;
	}
	return true;
}
