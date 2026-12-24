// SPDX-License-Identifier: BSD-2-Clause
#include <assert.h>
#include <errno.h>
#include <limits.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <wlr/types/wlr_output.h>

#include "shale.h"

bool shale_monitor_has_place(const struct shale_server *server, shale_id m) {
	return m != 0 &&
	       (shale_monitor_live(server, m) || shale_subspace_next(server, m, 0, true) != 0);
}

shale_id shale_monitor_next(struct shale_server *server, shale_id after, bool forward) {
	shale_id id = after;
	while ((id = shale_core_monitor_next(&server->model, id, forward)) != 0 &&
	       !shale_monitor_has_place(server, id)) {
	}
	return id;
}

shale_id shale_subspace_next(const struct shale_server *server, shale_id m, shale_id after,
			     bool forward) {
	return shale_core_subspace_next_on(&server->model, m, after, forward);
}

shale_id shale_monitor_attach_output(struct shale_server *server, struct shale_output *output,
				     const char *name, struct wlr_box rect) {
	/* A unit fixture can bind an output that has only a name. */
	const struct wlr_output named = {.name = (char *)name};
	shale_id m = shale_placement_connect(
	    server, output->wlr_output != NULL ? output->wlr_output : &named, rect);
	output->monitor = m;
	shale_placement_set_area(server, m, shale_monitor_content_rect(server, m));
	shale_events_mark(server, SHALE_EVENTS_MONITORS);
	if (server->mon == 0) {
		server->mon = m;
	}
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

shale_id shale_focused_monitor(struct shale_server *server) { return server->mon; }

shale_id shale_focused_subspace(struct shale_server *server) {
	const struct shale_arrangement *now = &server->model.now;
	return now->focus_monitor != 0 ? shale_monitor_subspace(server, server->mon)
				       : now->focus_subspace;
}

shale_id shale_monitor_subspace(const struct shale_server *server, shale_id m) {
	return shale_core_monitor_find(&server->model, m) != NULL
		   ? server->model.now.monitors[shale_id_row(m)].subspace
		   : 0;
}

/* Adjacent monitor in `dir`: overlapping spans first, then the nearest edge. */
/* NOLINTNEXTLINE(bugprone-easily-swappable-parameters) */
shale_id shale_monitor_in_direction(struct shale_server *server, shale_id from,
				    enum shale_dir dir) {
	if (from == 0) {
		return 0;
	}
	struct wlr_box f = shale_monitor_box(server, from);
	bool horizontal = dir == DIR_WEST || dir == DIR_EAST;
	shale_id best = 0;
	long best_overlap = 0, best_distance = 0;
	shale_for_each_monitor(m, server) {
		if (m == from || shale_monitor_output(server, m) == NULL) {
			continue;
		}
		struct wlr_box r = shale_monitor_box(server, m);
		long distance;
		switch (dir) {
		case DIR_WEST:
			distance = (long)f.x - (r.x + r.width);
			break;
		case DIR_EAST:
			distance = (long)r.x - (f.x + f.width);
			break;
		case DIR_NORTH:
			distance = (long)f.y - (r.y + r.height);
			break;
		case DIR_SOUTH:
		default:
			distance = (long)r.y - (f.y + f.height);
			break;
		}
		if (distance < 0) {
			continue;
		}
		long a0 = horizontal ? f.y : f.x;
		long a1 = a0 + (horizontal ? f.height : f.width);
		long b0 = horizontal ? r.y : r.x;
		long b1 = b0 + (horizontal ? r.height : r.width);
		long lo = a0 > b0 ? a0 : b0;
		long hi = a1 < b1 ? a1 : b1;
		long overlap = hi > lo ? hi - lo : 0;
		bool better;
		if (best == 0) {
			better = true;
		} else if ((overlap > 0) != (best_overlap > 0)) {
			better = overlap > 0;
		} else {
			better = distance < best_distance;
		}
		if (better) {
			best = m;
			best_overlap = overlap;
			best_distance = distance;
		}
	}
	return best;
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
	if (m != 0 && (m != server->mon || !shale_layer_focus_exclusive(server))) {
		shale_monitor_focus(server, m);
	}
}

bool shale_subspace_shown(const struct shale_server *server, shale_id d) {
	return shale_core_subspace_find(&server->model, d) != NULL &&
	       server->model.now.subspaces[shale_id_row(d)].visible;
}

shale_id shale_subspace_neighbour(struct shale_server *server, shale_id d, bool forward) {
	shale_id m = shale_subspace_monitor(server, d);
	shale_id next = d != 0 ? shale_subspace_next(server, m, d, forward) : 0;
	if (next != 0 || !forward || (d != 0 && m == 0)) {
		return next;
	}
	shale_for_each_subspace(other, server, 0) {
		if (shale_placement_is_unopened(server, other)) {
			return other;
		}
	}
	return 0;
}

shale_id shale_subspace_at(struct shale_server *server, double lx, double ly) {
	shale_id m = shale_monitor_at(server, lx, ly);
	shale_id best = shale_monitor_subspace(server, m);
	if (best == 0) {
		return 0;
	}
	struct wlr_box best_area = shale_subspace_layout_rect(server, best);
	/* The area of one without a tiled window is the whole monitor, below the other ones. */
	shale_for_each_subspace(d, server, m) {
		struct wlr_box area = shale_subspace_layout_rect(server, d);
		if (shale_subspace_shown(server, d) && wlr_box_contains_point(&area, lx, ly) &&
		    (!wlr_box_contains_point(&best_area, lx, ly) ||
		     area.width * area.height < best_area.width * best_area.height)) {
			best = d;
			best_area = area;
		}
	}
	return best;
}

shale_id shale_toplevel_monitor(struct shale_server *server, struct shale_toplevel *toplevel) {
	(void)server;
	shale_id d = toplevel != NULL ? shale_toplevel_subspace(toplevel) : 0;
	return d != 0 ? shale_subspace_monitor(server, d) : 0;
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

static struct wlr_box from_core(struct shale_box box) {
	return (struct wlr_box){box.x, box.y, box.width, box.height};
}

struct wlr_box shale_monitor_box(const struct shale_server *server, shale_id m) {
	const struct shale_core_monitor *monitor = shale_core_monitor_find(&server->model, m);
	/* An output without a mode has no size, and core has one pixel for it. */
	if (monitor == NULL || (monitor->box.width == 1 && monitor->box.height == 1)) {
		return (struct wlr_box){0};
	}
	return from_core(monitor->box);
}

struct wlr_box shale_monitor_free_rect(const struct shale_server *server, shale_id m) {
	return from_core(shale_core_monitor_find(&server->model, m)->area);
}

/* That of core. Without a monitor it is the one that a window gets until there is one. */
static struct wlr_box area_of(const struct shale_server *server, shale_id d) {
	return from_core(server->model.now.subspaces[shale_id_row(d)].area);
}

struct wlr_box shale_subspace_layout_rect(const struct shale_server *server, shale_id d) {
	if (shale_core_subspace_find(&server->model, d) == NULL) {
		return (struct wlr_box){0};
	}
	shale_id m = shale_subspace_monitor(server, d);
	bool waits = server->model.now.subspaces[shale_id_row(d)].monitor == 0;
	return waits && m != 0 ? shale_monitor_free_rect(server, m) : area_of(server, d);
}

struct wlr_box shale_subspace_full_rect(const struct shale_server *server, shale_id d) {
	if (shale_core_subspace_find(&server->model, d) == NULL) {
		return (struct wlr_box){0};
	}
	shale_id m = shale_subspace_monitor(server, d);
	return m != 0 ? shale_monitor_content_rect(server, m) : area_of(server, d);
}

bool shale_monitor_focus(struct shale_server *server, shale_id m) {
	/* A parked or suspended monitor shows nothing: focus there would hide new windows. */
	if (shale_monitor_output(server, m) == NULL) {
		return false;
	}
	shale_core_monitor_focus(&server->model, m);
	shale_focus_sync(server);
	shale_layer_forget_focus(server);
	shale_pointer_follow(server, false);
	shale_focus_give(server);
	shale_tree_relayout_monitor(server, m);
	return true;
}

void shale_subspace_set_visible(struct shale_server *server, shale_id d, bool visible) {
	shale_workspace_swipe_stop(server);
	shale_feedback_update(server);
	shale_for_each_part(part, server, d) {
		struct shale_toplevel *toplevel = shale_placement_window(server, part.window);
		if (toplevel != NULL) {
			shale_toplevel_set_visible(
			    toplevel, visible && !(toplevel->flags & NODE_FLAG_HIDDEN));
		}
	}
	struct shale_floating_entry *entry;
	wl_list_for_each(entry, &server->floating.entries, link) {
		if (shale_toplevel_subspace(entry->toplevel) == d) {
			shale_toplevel_set_visible(
			    entry->toplevel,
			    visible && !(entry->toplevel->flags & NODE_FLAG_HIDDEN));
		}
	}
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

void shale_monitor_keep_reachable(struct shale_server *server, shale_id home, struct wlr_box *box) {
	shale_for_each_monitor(m, server) {
		struct wlr_box part, on = shale_monitor_box(server, m);
		if (shale_monitor_output(server, m) != NULL &&
		    wlr_box_intersection(&part, box, &on)) {
			return;
		}
	}
	struct wlr_box r = shale_monitor_box(server, home);
	box->x = clamp_axis(box->x, box->width, r.x, r.x + r.width);
	box->y = clamp_axis(box->y, box->height, r.y, r.y + r.height);
}

/* Also without an output while the console shows another session: that comes back. */
bool shale_monitor_live(const struct shale_server *server, shale_id m) {
	const struct shale_core_monitor *monitor = shale_core_monitor_find(&server->model, m);
	return monitor != NULL && monitor->connected;
}

shale_id shale_monitor_showing(struct shale_server *server, struct shale_toplevel *t) {
	if (t == NULL) {
		return 0;
	}
	shale_id m = 0;
	shale_id d = shale_toplevel_subspace(t);
	if (t->scratchpad_entry != NULL) {
		struct wlr_box box = t->scratchpad_box;
		m = shale_monitor_at(server, box.x + box.width / 2.0, box.y + box.height / 2.0);
	} else if (shale_subspace_shown(server, d) && !(t->flags & NODE_FLAG_HIDDEN)) {
		m = shale_subspace_monitor(server, d);
	}
	return shale_monitor_live(server, m) ? m : 0;
}

void shale_monitor_place(struct shale_server *server) {
	shale_placement_update(server);
	shale_refocus(server);
}

shale_id shale_monitor_bind_output(struct shale_server *server, struct shale_output *output,
				   const char *name, struct wlr_box rect) {
	shale_id m = shale_monitor_attach_output(server, output, name, rect);
	shale_monitor_place(server);
	return m;
}

void shale_monitor_unbind_output(struct shale_server *server, shale_id m) {
	if (m == 0) {
		return;
	}
	shale_placement_disconnect(server, m);
	shale_refocus(server);
}

bool shale_subspace_show(struct shale_server *server, shale_id d) {
	if (d == 0) {
		return false;
	}
	bool can_open =
	    shale_monitor_live(server, server->mon) && shale_placement_is_unopened(server, d);
	/* With no monitor nobody sees the subspace: the focus stays where it is. */
	if (!shale_monitor_live(server, shale_subspace_monitor(server, d)) && !can_open) {
		return false;
	}
	/* Showing the workspace opens one part of it at most, and that can be another one. */
	shale_placement_open(server, d);
	shale_layer_forget_focus(server);
	shale_pointer_follow(server, false);
	shale_placement_focus_subspace(server, d);
	return true;
}

bool shale_subspace_focus(struct shale_server *server, shale_id d) {
	bool focused = shale_subspace_shown(server, d) &&
		       server->mon == shale_subspace_monitor(server, d) &&
		       shale_focused_subspace(server) == d;
	if (!shale_subspace_show(server, d)) {
		return false;
	}
	if (focused) {
		shale_refocus(server); /* a scratchpad window can have had it; a layer keeps it */
	} else {
		shale_focus_give(server);
	}
	return true;
}

bool shale_workspace_show_all(struct shale_server *server, const char *name) {
	shale_id before = shale_focused_subspace(server);
	if (!shale_placement_show_workspace(server, name)) {
		return false;
	}
	/* The focus stays on its monitor, also when that has no part of the workspace. */
	shale_refocus_monitor(server);
	if (shale_focused_subspace(server) != before) {
		shale_layer_forget_focus(server);
		shale_focus_give(server);
	}
	return true;
}

static void redraw(struct shale_server *server, shale_id d) {
	shale_subspace_set_visible(server, d, shale_subspace_shown(server, d));
	shale_for_each_part(part, server, d) {
		shale_events_mark_window(shale_placement_window(server, part.window));
	}
	shale_tree_relayout_monitor(server, shale_subspace_monitor(server, d));
}

bool shale_subspace_swap(struct shale_server *server, shale_id a, shale_id b, char *err,
			 size_t errlen) {
	if (a == 0 || b == 0) {
		snprintf(err, errlen, "no such subspace");
		return false;
	}
	if (a == b) {
		return true;
	}
	shale_placement_open(server, a);
	shale_placement_open(server, b);
	struct shale_floating_entry *entry;
	wl_list_for_each(entry, &server->floating.entries, link) {
		shale_placement_tell(entry->toplevel); /* their boxes, before they move */
	}
	shale_core_subspace_swap(&server->model, a, b);
	wl_list_for_each(entry, &server->floating.entries, link) {
		shale_events_mark_window(entry->toplevel);
		shale_placement_place(entry->toplevel);
	}
	redraw(server, a);
	redraw(server, b);
	shale_refocus(server);
	return true;
}

const char *shale_monitor_name(const struct shale_server *server, shale_id m) {
	return shale_core_monitor_name(shale_core_monitor_find(&server->model, m));
}

/* One with the name of its port gets the name of its new port when a dock moves it. */
void shale_monitor_set_name(struct shale_server *server, shale_id m, const char *name) {
	bool by_port = strcmp(name, shale_monitor_connector(server, m)) == 0;
	bool set = shale_core_monitor_set_name(&server->model, m, by_port ? "" : name);
	assert(set); /* the config and the commands refuse one that is too long */
	(void)set;
	shale_events_mark(server, SHALE_EVENTS_MONITORS);
}

bool shale_monitor_matches_name(const struct shale_server *server, shale_id m, const char *name) {
	if (m == 0 || name == NULL || name[0] == '\0') {
		return false;
	}
	return strcmp(name, shale_monitor_name(server, m)) == 0 ||
	       strcmp(name, shale_monitor_connector(server, m)) == 0 ||
	       strcmp(name, shale_monitor_identity(server, m)) == 0;
}

/* Names win over connectors, so a monitor renamed to another output's connector stays addressable
 * by its name. */
shale_id shale_monitor_find(struct shale_server *server, const char *name) {
	shale_for_each_monitor(m, server) {
		if (strcmp(name, shale_monitor_name(server, m)) == 0) {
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
	return shale_core_monitor_find(&server->model, m)->port;
}

const char *shale_monitor_identity(const struct shale_server *server, shale_id m) {
	return shale_core_monitor_find(&server->model, m)->identity;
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
