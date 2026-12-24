// SPDX-License-Identifier: BSD-2-Clause
#include <errno.h>
#include <limits.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <wlr/types/wlr_output.h>

#include "shale.h"

static void insert_monitor_sorted(struct shale_server *server, struct shale_monitor *m) {
	struct shale_monitor *cur = m == server->nowhere ? NULL : server->mon_head;
	while (cur != NULL && cur != server->nowhere) {
		bool before =
		    m->rectangle.y < cur->rectangle.y ||
		    (m->rectangle.y == cur->rectangle.y && m->rectangle.x < cur->rectangle.x);
		if (before) {
			break;
		}
		cur = cur->next;
	}
	if (cur == NULL) { /* server->nowhere is always the last one */
		m->prev = server->mon_tail;
		m->next = NULL;
		if (server->mon_tail != NULL) {
			server->mon_tail->next = m;
		} else {
			server->mon_head = m;
		}
		server->mon_tail = m;
	} else {
		m->next = cur;
		m->prev = cur->prev;
		if (cur->prev != NULL) {
			cur->prev->next = m;
		} else {
			server->mon_head = m;
		}
		cur->prev = m;
	}
}

static void unlink_monitor(struct shale_server *server, struct shale_monitor *m) {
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

void shale_monitor_set_listed(struct shale_server *server, struct shale_monitor *m, bool listed) {
	shale_events_mark(server, SHALE_EVENTS_MONITORS);
	if (m->listed) {
		unlink_monitor(server, m);
	}
	m->listed = listed;
	if (listed) {
		insert_monitor_sorted(server, m);
	}
}

static void cache_output_identity(struct shale_monitor *m, const struct wlr_output *output) {
	struct shale_monitor_identity id = shale_output_identity_parts(output);
	snprintf(m->connector, sizeof(m->connector), "%s",
		 output->name != NULL ? output->name : "");
	snprintf(m->make, sizeof(m->make), "%s", id.make);
	snprintf(m->model, sizeof(m->model), "%s", id.model);
	snprintf(m->serial, sizeof(m->serial), "%s", id.serial);
	shale_output_identity_string(output, m->identity, sizeof(m->identity));
}

/* The floating windows of m keep their place on it when it moves. A new output has an automatic
 * position when it binds, and its profile moves it after that. */
void shale_monitor_set_rect(struct shale_server *server, struct shale_monitor *m,
			    struct wlr_box rect) {
	shale_events_mark(server, SHALE_EVENTS_MONITORS);
	shale_placement_move_monitor(server, m, rect);
}

struct shale_monitor *shale_monitor_attach_output(struct shale_server *server,
						  struct shale_output *output, const char *name,
						  struct wlr_box rect) {
	/* A unit fixture can bind an output that has only a name. */
	const struct wlr_output named = {.name = (char *)name};
	const struct wlr_output *wlr_output =
	    output->wlr_output != NULL ? output->wlr_output : &named;
	struct shale_monitor seen = {.rectangle = rect};
	cache_output_identity(&seen, wlr_output);
	struct shale_monitor *m = shale_placement_connect(server, &seen);
	m->rectangle = rect;
	m->usable_rectangle = (struct wlr_box){0};
	/* A dock gives a monitor another connector. Its name follows, unless the user gave one. */
	bool named_by_connector = m->connector[0] == '\0' || strcmp(m->name, m->connector) == 0;
	cache_output_identity(m, wlr_output);
	if (named_by_connector) {
		snprintf(m->name, sizeof(m->name), "%s", m->connector);
	}
	m->output = output;
	output->monitor = m;
	shale_monitor_set_listed(server, m, true);
	if (server->mon == NULL || server->mon == server->nowhere) {
		server->mon = m;
	}
	return m;
}

struct shale_monitor *shale_focused_monitor(struct shale_server *server) {
	if (server->mon != NULL) {
		return server->mon;
	}
	return server->mon_head;
}

struct shale_subspace *shale_focused_subspace(struct shale_server *server) {
	if (server->model.now.focus_monitor == 0) { /* no monitor is here */
		return shale_placement_subspace(server, server->model.now.focus_subspace);
	}
	return shale_monitor_subspace(shale_focused_monitor(server));
}

static const struct shale_arrangement *arrangement_of(const struct shale_monitor *m) {
	return &m->server->model.now;
}

struct shale_subspace *shale_monitor_subspace(const struct shale_monitor *m) {
	return m->core_monitor == 0
		   ? NULL
		   : shale_placement_subspace(
			 m->server,
			 arrangement_of(m)->monitors[shale_id_row(m->core_monitor)].subspace);
}

void shale_monitor_set_usable(struct shale_monitor *m, struct wlr_box usable) {
	m->usable_rectangle = usable;
	shale_placement_measure(m->server, m);
}

/* Adjacent monitor in `dir`: overlapping spans first, then the nearest edge. */
struct shale_monitor *shale_monitor_in_direction(struct shale_server *server,
						 struct shale_monitor *from, enum shale_dir dir) {
	if (from == NULL) {
		return NULL;
	}
	struct wlr_box f = from->rectangle;
	bool horizontal = dir == DIR_WEST || dir == DIR_EAST;
	struct shale_monitor *best = NULL;
	long best_overlap = 0, best_distance = 0;
	for (struct shale_monitor *m = server->mon_head; m != NULL; m = m->next) {
		if (m == from || m->output == NULL) {
			continue;
		}
		struct wlr_box r = m->rectangle;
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
		if (best == NULL) {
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

struct shale_monitor *shale_monitor_at(struct shale_server *server, double lx, double ly) {
	for (struct shale_monitor *m = server->mon_head; m != NULL; m = m->next) {
		/* One that is away keeps its rectangle, and a live one can be there now. */
		if (shale_monitor_live(m) && wlr_box_contains_point(&m->rectangle, lx, ly)) {
			return m;
		}
	}
	return NULL;
}

/* For a press on no window. A layer that has the keyboard keeps it, so on the same monitor nothing
 * changes and the window that waits for the keyboard goes on waiting. */
void shale_monitor_press(struct shale_server *server, double lx, double ly) {
	struct shale_monitor *m = shale_monitor_at(server, lx, ly);
	if (m != NULL && (m != server->mon || !shale_layer_focus_exclusive(server))) {
		shale_monitor_focus(server, m);
	}
}

bool shale_subspace_shown(const struct shale_subspace *d) {
	return d != NULL && d->monitor != NULL &&
	       shale_core_subspace_find(&d->monitor->server->model, d->id) != NULL &&
	       arrangement_of(d->monitor)->subspaces[shale_id_row(d->id)].visible;
}

struct shale_subspace *shale_subspace_neighbour(struct shale_server *server,
						struct shale_subspace *d, bool forward) {
	struct shale_subspace *next = d == NULL ? NULL : forward ? d->next : d->prev;
	if (next != NULL || !forward || (d != NULL && d->monitor == server->nowhere)) {
		return next;
	}
	next = server->nowhere->subspace_head;
	while (next != NULL && !shale_placement_is_unopened(server, next)) {
		next = next->next;
	}
	return next;
}

struct shale_subspace *shale_subspace_at(struct shale_server *server, double lx, double ly) {
	struct shale_monitor *m = shale_monitor_at(server, lx, ly);
	struct shale_subspace *best = m != NULL ? shale_monitor_subspace(m) : NULL;
	if (best == NULL) {
		return m != NULL ? &m->blank : NULL;
	}
	struct wlr_box best_area = shale_subspace_layout_rect(best);
	/* The area of one without a tiled window is the whole monitor, below the other ones. */
	for (struct shale_subspace *d = m->subspace_head; d != NULL; d = d->next) {
		struct wlr_box area = shale_subspace_layout_rect(d);
		if (shale_subspace_shown(d) && wlr_box_contains_point(&area, lx, ly) &&
		    (!wlr_box_contains_point(&best_area, lx, ly) ||
		     area.width * area.height < best_area.width * best_area.height)) {
			best = d;
			best_area = area;
		}
	}
	return best;
}

struct shale_monitor *shale_toplevel_monitor(struct shale_server *server,
					     struct shale_toplevel *toplevel) {
	(void)server;
	return toplevel != NULL && toplevel->subspace != NULL ? toplevel->subspace->monitor : NULL;
}

/* Insets use transformed, logical output coordinates. Invalid values are
 * ignored and oversized pairs are clamped to leave at least one pixel. */
static int underscan_margin(struct shale_monitor *m, const char *key) {
	if (m->server == NULL) {
		return 0;
	}
	const char *value = shale_config_get_for_monitor(m->server, m, key);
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

struct wlr_box shale_monitor_content_rect(struct shale_monitor *m) {
	if (m == NULL) {
		return (struct wlr_box){0};
	}
	struct wlr_box box = m->rectangle;
	if (box.width <= 0 || box.height <= 0) {
		return box;
	}
	int left = underscan_margin(m, "underscan.left");
	int right = underscan_margin(m, "underscan.right");
	int top = underscan_margin(m, "underscan.top");
	int bottom = underscan_margin(m, "underscan.bottom");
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

struct wlr_box shale_subspace_layout_rect(struct shale_subspace *d) {
	if (d == NULL || d->monitor == NULL) {
		return (struct wlr_box){0};
	}
	if (shale_core_subspace_find(&d->monitor->server->model, d->id) != NULL) {
		const struct shale_core_subspace_place *place =
		    &arrangement_of(d->monitor)->subspaces[shale_id_row(d->id)];
		if (place->monitor != 0) {
			return (struct wlr_box){place->area.x, place->area.y, place->area.width,
						place->area.height};
		}
	}
	if (d->monitor->usable_rectangle.width > 0 && d->monitor->usable_rectangle.height > 0) {
		return d->monitor->usable_rectangle;
	}
	return shale_monitor_content_rect(d->monitor);
}

struct wlr_box shale_subspace_full_rect(struct shale_subspace *d) {
	if (d == NULL || d->monitor == NULL) {
		return (struct wlr_box){0};
	}
	return shale_monitor_content_rect(d->monitor);
}

bool shale_monitor_focus(struct shale_server *server, struct shale_monitor *m) {
	/* A parked or suspended monitor shows nothing: focus there would hide new windows. */
	if (m == NULL || m->output == NULL) {
		return false;
	}
	shale_core_monitor_focus(&server->model, m->core_monitor);
	shale_focus_sync(server);
	shale_layer_forget_focus(server);
	shale_pointer_follow(server, false);
	shale_focus_give(server);
	shale_tree_relayout_monitor(server, m);
	return true;
}

void shale_subspace_set_visible(struct shale_server *server, struct shale_subspace *d,
				bool visible) {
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
		if (entry->toplevel->subspace == d) {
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

void shale_monitor_keep_reachable(struct shale_server *server, const struct shale_monitor *home,
				  struct wlr_box *box) {
	for (struct shale_monitor *m = server->mon_head; m != NULL; m = m->next) {
		struct wlr_box part;
		if (m->output != NULL && wlr_box_intersection(&part, box, &m->rectangle)) {
			return;
		}
	}
	struct wlr_box r = home->rectangle;
	box->x = clamp_axis(box->x, box->width, r.x, r.x + r.width);
	box->y = clamp_axis(box->y, box->height, r.y, r.y + r.height);
}

/* Also without an output while the console shows another session: that comes back. */
bool shale_monitor_live(const struct shale_monitor *m) {
	const struct shale_core_monitor *monitor =
	    m != NULL ? shale_core_monitor_find(&m->server->model, m->core_monitor) : NULL;
	return monitor != NULL && monitor->connected;
}

struct shale_monitor *shale_monitor_showing(struct shale_server *server, struct shale_toplevel *t) {
	if (t == NULL) {
		return NULL;
	}
	struct shale_monitor *m = NULL;
	struct shale_subspace *d = t->subspace;
	if (t->scratchpad_entry != NULL) {
		struct wlr_box box = t->scratchpad_box;
		m = shale_monitor_at(server, box.x + box.width / 2.0, box.y + box.height / 2.0);
	} else if (shale_subspace_shown(d) && !(t->flags & NODE_FLAG_HIDDEN)) {
		m = d->monitor;
	}
	return shale_monitor_live(m) ? m : NULL;
}

void shale_monitor_place(struct shale_server *server) {
	shale_placement_update(server);
	shale_refocus(server);
}

struct shale_monitor *shale_monitor_bind_output(struct shale_server *server,
						struct shale_output *output, const char *name,
						struct wlr_box rect) {
	struct shale_monitor *m = shale_monitor_attach_output(server, output, name, rect);
	shale_monitor_place(server);
	return m;
}

void shale_monitor_unbind_output(struct shale_server *server, struct shale_monitor *m) {
	if (m == NULL) {
		return;
	}
	shale_placement_disconnect(server, m);
	shale_refocus(server);
}

bool shale_subspace_show(struct shale_server *server, struct shale_subspace *d) {
	if (d == NULL) {
		return false;
	}
	bool can_open = shale_monitor_live(server->mon) && shale_placement_is_unopened(server, d);
	/* With no monitor nobody sees the subspace: the focus stays where it is. */
	if (!shale_monitor_live(d->monitor) && !can_open) {
		return false;
	}
	/* Showing the workspace opens one part of it at most, and that can be another one. */
	shale_placement_open(server, d);
	shale_layer_forget_focus(server);
	shale_pointer_follow(server, false);
	shale_placement_focus_subspace(server, d);
	return true;
}

bool shale_subspace_focus(struct shale_server *server, struct shale_subspace *d) {
	bool focused = shale_subspace_shown(d) && server->mon == d->monitor &&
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
	const struct shale_subspace *before = shale_focused_subspace(server);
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

/* A floating window keeps its place on the monitor. */
static void swap_floating(struct shale_server *server, struct shale_subspace *a,
			  struct shale_subspace *b) {
	struct shale_floating_entry *entry;
	wl_list_for_each(entry, &server->floating.entries, link) {
		struct shale_toplevel *toplevel = entry->toplevel;
		if (toplevel->subspace == NULL ||
		    (toplevel->subspace != a && toplevel->subspace != b)) {
			continue;
		}
		toplevel->subspace = toplevel->subspace == a ? b : a;
		shale_events_mark_window(entry->toplevel);
		shale_placement_place(entry->toplevel);
	}
}

static void redraw(struct shale_server *server, struct shale_subspace *d) {
	shale_subspace_set_visible(server, d, shale_subspace_shown(d));
	shale_for_each_part(part, server, d) {
		shale_events_mark_window(shale_placement_window(server, part.window));
	}
	shale_tree_relayout_monitor(server, d->monitor);
}

bool shale_subspace_swap(struct shale_server *server, struct shale_subspace *a,
			 struct shale_subspace *b, char *err, size_t errlen) {
	if (a == NULL || b == NULL || a->monitor == NULL || b->monitor == NULL) {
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
	shale_core_subspace_swap(&server->model, a->id, b->id);
	shale_tree_sync(server);
	swap_floating(server, a, b);
	redraw(server, a);
	redraw(server, b);
	shale_refocus(server);
	return true;
}

bool shale_monitor_matches_name(struct shale_monitor *m, const char *name) {
	if (m == NULL || name == NULL || name[0] == '\0') {
		return false;
	}
	char identity[SHALE_MONITOR_IDENTITY_SIZE];
	shale_monitor_identity_string(m, identity, sizeof(identity));
	return strcmp(name, m->name) == 0 || strcmp(name, shale_monitor_connector(m)) == 0 ||
	       strcmp(name, identity) == 0;
}

/* Names win over connectors, so a monitor renamed to another output's connector stays addressable
 * by its name. */
struct shale_monitor *shale_monitor_find(struct shale_server *server, const char *name) {
	for (struct shale_monitor *m = server->mon_head; m != NULL; m = m->next) {
		if (strcmp(name, m->name) == 0) {
			return m;
		}
	}
	for (struct shale_monitor *m = server->mon_head; m != NULL; m = m->next) {
		if (shale_monitor_matches_name(m, name)) {
			return m;
		}
	}
	return NULL;
}

struct shale_monitor *shale_listed_primary(struct shale_server *server) {
	const char *list = shale_config_get(server, "monitor.primary");
	char name[SHALE_MONITOR_IDENTITY_SIZE];
	while (shale_config_list_next(&list, name, sizeof(name))) {
		for (struct shale_monitor *m = server->mon_head; m != NULL; m = m->next) {
			if (m->output != NULL && shale_monitor_matches_name(m, name)) {
				return m;
			}
		}
	}
	return NULL;
}

struct shale_monitor *shale_primary_monitor(struct shale_server *server) {
	struct shale_monitor *m = shale_listed_primary(server);
	if (m != NULL) {
		return m;
	}
	m = server->mon_head;
	while (m != NULL && m->output == NULL) { /* also a mirror and a disabled one */
		m = m->next;
	}
	return m;
}

/* It comes first in the list, and is there once. What no longer fits falls off the end. */
void shale_monitor_make_primary(struct shale_server *server, struct shale_monitor *m) {
	char list[sizeof(((struct shale_config_entry *)NULL)->value)];
	char name[SHALE_MONITOR_IDENTITY_SIZE];
	shale_monitor_identity_string(m, list, sizeof(list));
	if (strchr(list, ';') != NULL) {
		snprintf(list, sizeof(list), "%s", shale_monitor_connector(m));
	}
	const char *old = shale_config_get(server, "monitor.primary");
	while (shale_config_list_next(&old, name, sizeof(name))) {
		size_t length = strlen(list);
		if (name[0] == '\0' || shale_monitor_matches_name(m, name)) {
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

const char *shale_monitor_connector(struct shale_monitor *m) {
	struct wlr_output *o = NULL;
	if (m != NULL && m->output != NULL) {
		o = m->output->wlr_output;
	}
	if (o != NULL && o->name != NULL && o->name[0] != '\0') {
		return o->name;
	}
	return m != NULL ? m->connector : "";
}

struct shale_monitor_identity shale_monitor_identity_parts(struct shale_monitor *m) {
	if (m->output != NULL && m->output->wlr_output != NULL) {
		return shale_output_identity_parts(m->output->wlr_output);
	}
	return (struct shale_monitor_identity){
	    .make = m->make[0] != '\0' ? m->make : "unknown",
	    .model = m->model[0] != '\0' ? m->model : "unknown",
	    .serial = m->serial[0] != '\0' ? m->serial : m->connector,
	};
}

/* Without an output it is the stored one: the stored parts can be cut. */
void shale_monitor_identity_string(struct shale_monitor *m, char *out, size_t outlen) {
	if (m->output != NULL && m->output->wlr_output != NULL) {
		shale_output_identity_string(m->output->wlr_output, out, outlen);
	} else if (m->identity[0] != '\0') {
		snprintf(out, outlen, "%s", m->identity);
	} else {
		struct shale_monitor_identity id = shale_monitor_identity_parts(m);
		snprintf(out, outlen, "%s:%s:%s", id.make, id.model, id.serial);
	}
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
