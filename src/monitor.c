// SPDX-License-Identifier: BSD-2-Clause
#include <errno.h>
#include <limits.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <wlr/types/wlr_output.h>

#include "shale.h"

/* The name of the bootstrap monitor until its first output. */
static const char bootstrap_name[] = "Monitor";

static struct shale_monitor *make_monitor(struct shale_server *server, const char *name) {
	struct shale_monitor *m = shale_xcalloc(1, sizeof(*m));
	m->server = server;
	m->id = ++server->next_monitor_id;
	m->ring = m->id;
	const char *safe_name = bootstrap_name;
	if (name != NULL) {
		safe_name = name;
	}
	snprintf(m->name, sizeof(m->name), "%s", safe_name);
	m->usable_rectangle = m->rectangle;
	shale_events_mark(server, SHALE_EVENTS_SCREENS);
	return m;
}

static struct shale_desktop *make_desktop(struct shale_server *server, const char *name) {
	struct shale_desktop *d = shale_xcalloc(1, sizeof(*d));
	d->id = ++server->next_desktop_id;
	const char *safe_name = "Desktop";
	if (name != NULL) {
		safe_name = name;
	}
	snprintf(d->name, sizeof(d->name), "%s", safe_name);
	d->layout = DESKTOP_TILED;
	shale_events_mark(server, SHALE_EVENTS_SECTIONS | SHALE_EVENTS_WORKSPACES);
	return d;
}

void shale_monitor_init_single(struct shale_server *server) {
	struct shale_monitor *m = make_monitor(server, NULL);
	m->output = NULL;
	m->prev = NULL;
	m->next = NULL;

	server->mon = m;
	server->mon_head = m;
	server->mon_tail = m;

	shale_monitor_add_desktop(server, m, NULL);
}

static void insert_monitor_sorted(struct shale_server *server, struct shale_monitor *m) {
	struct shale_monitor *cur = server->mon_head;
	while (cur != NULL) {
		bool before =
		    m->rectangle.y < cur->rectangle.y ||
		    (m->rectangle.y == cur->rectangle.y && m->rectangle.x < cur->rectangle.x);
		if (before) {
			break;
		}
		cur = cur->next;
	}
	if (cur == NULL) {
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

static void cache_output_identity(struct shale_monitor *m, const struct wlr_output *output) {
	struct shale_monitor_identity id = shale_output_identity_parts(output);
	snprintf(m->connector, sizeof(m->connector), "%s",
		 output->name != NULL ? output->name : "");
	snprintf(m->make, sizeof(m->make), "%s", id.make);
	snprintf(m->model, sizeof(m->model), "%s", id.model);
	snprintf(m->serial, sizeof(m->serial), "%s", id.serial);
	shale_output_identity_string(output, m->identity, sizeof(m->identity));
}

static struct shale_monitor *find_output_less_monitor(struct shale_server *server,
						      const char *identity) {
	/* A suspended or parked monitor must reclaim only its own recreated
	 * output. DRM connector enumeration order is not stable across resume.
	 */
	for (struct shale_monitor *m = server->mon_head; m != NULL; m = m->next) {
		if (m->output == NULL && m->identity[0] != '\0' &&
		    strcmp(m->identity, identity) == 0) {
			return m;
		}
	}
	/* The single bootstrap monitor has no identity until the first output.
	 */
	for (struct shale_monitor *m = server->mon_head; m != NULL; m = m->next) {
		if (m->output == NULL && m->identity[0] == '\0') {
			return m;
		}
	}
	return NULL;
}

void shale_floating_boxes(struct shale_toplevel *t, struct wlr_box *boxes[SHALE_FLOATING_BOXES]) {
	boxes[0] = &t->node->rectangle;
	boxes[1] = &t->node->saved_geometry;
	boxes[2] = &t->maximize_restore_box;
}

/* The floating windows of m keep their place on it when it moves. A new output has an automatic
 * position when it binds, and its profile moves it after that. */
void shale_monitor_set_rect(struct shale_server *server, struct shale_monitor *m,
			    struct wlr_box rect) {
	int dx = rect.x - m->rectangle.x, dy = rect.y - m->rectangle.y;
	m->rectangle = rect;
	shale_events_mark(server, SHALE_EVENTS_SCREENS);
	if (dx == 0 && dy == 0) {
		return;
	}
	struct shale_floating_entry *entry;
	wl_list_for_each(entry, &server->floating.entries, link) {
		struct shale_toplevel *t = entry->toplevel;
		if (t == NULL || t->node == NULL || entry->desktop == NULL ||
		    entry->desktop->monitor != m) {
			continue;
		}
		struct wlr_box *boxes[SHALE_FLOATING_BOXES];
		shale_floating_boxes(t, boxes);
		for (int i = 0; i < SHALE_FLOATING_BOXES; i++) {
			boxes[i]->x += dx;
			boxes[i]->y += dy;
		}
		shale_toplevel_apply_outer_box_immediate(t, t->node->rectangle);
		shale_border_update(t, shale_toplevel_is_focused(server, t));
	}
}

static bool has_guest_from(struct shale_server *server, const struct shale_monitor *home) {
	for (struct shale_monitor *src = server->mon_head; src != NULL; src = src->next) {
		if (src == home) {
			continue; /* take_desktops skips home too: guests already there stay */
		}
		for (struct shale_desktop *d = src->desk_head; d != NULL; d = d->next) {
			if (strcmp(d->home, home->identity) == 0) {
				return true;
			}
		}
	}
	return false;
}

static void adopt_placeholders(struct shale_server *server, struct shale_monitor *m);

struct shale_monitor *shale_monitor_bind_output(struct shale_server *server,
						struct shale_output *output, const char *name,
						struct wlr_box rect) {
	/* A unit fixture can bind an output that has only a name. */
	const struct wlr_output named = {.name = (char *)name};
	const struct wlr_output *wlr_output =
	    output->wlr_output != NULL ? output->wlr_output : &named;
	char identity[SHALE_MONITOR_IDENTITY_SIZE];
	shale_output_identity_string(wlr_output, identity, sizeof(identity));
	struct shale_monitor *m = find_output_less_monitor(server, identity);
	/* After zero outputs, a new monitor takes the placeholders' rings instead of an empty
	 * desktop (shale-lee). */
	bool adopt = false, created = m == NULL;
	if (created) {
		adopt = server->mon_head != NULL;
		for (struct shale_monitor *p = server->mon_head; p != NULL; p = p->next) {
			adopt = adopt && p->output == NULL;
		}
		m = make_monitor(server, name);
		if (!adopt) {
			shale_monitor_add_desktop(server, m, NULL);
		}
		m->rectangle = rect;
		insert_monitor_sorted(server, m);
	} else {
		shale_monitor_set_rect(server, m, rect);
		/* It may come back elsewhere; the layout change came before this bind. */
		shale_monitor_sort(server, m);
		/* Park hid the desktops of this monitor; a session resume or the identity-less
		 * bootstrap monitor never did. */
		if (!m->session_suspended && m->identity[0] != '\0') {
			shale_monitor_update_desktop_ownership(server, m);
		}
	}
	output->monitor_resumed = m->session_suspended;
	/* A dock gives a monitor another connector. Its name follows, unless the user gave one. */
	bool named_by_connector =
	    strcmp(m->name, m->connector[0] != '\0' ? m->connector : bootstrap_name) == 0;
	cache_output_identity(m, wlr_output);
	if (named_by_connector) {
		snprintf(m->name, sizeof(m->name), "%s", m->connector);
	}
	m->session_suspended = false;
	m->output = output;
	shale_events_mark(server,
			  SHALE_EVENTS_SCREENS | SHALE_EVENTS_SECTIONS | SHALE_EVENTS_WORKSPACES);
	output->monitor = m;
	struct shale_monitor_role *role = shale_monitor_role_find_by_identity(server, m->identity);
	if (role != NULL) {
		snprintf(m->role, sizeof(m->role), "%s", shale_monitor_role_get_name(role));
	}
	if (created && !has_guest_from(server, m)) {
		shale_monitor_profile_forget_desktops(server, m->identity);
	}
	if (adopt) {
		adopt_placeholders(server, m);
	}
	if (server->mon == NULL) {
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

struct shale_desktop *shale_focused_desktop(struct shale_server *server) {
	struct shale_monitor *m = shale_focused_monitor(server);
	if (m == NULL) {
		return NULL;
	}
	return m->desk;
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
		/* One with no screen keeps its rectangle, and a live one can be there now. */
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

bool shale_desktop_shown(const struct shale_desktop *d) {
	return d != NULL && d->monitor != NULL && d->monitor->desk == d;
}

struct shale_desktop *shale_desktop_at(struct shale_server *server, double lx, double ly) {
	struct shale_monitor *m = shale_monitor_at(server, lx, ly);
	return m != NULL ? m->desk : NULL;
}

struct shale_monitor *shale_toplevel_monitor(struct shale_server *server,
					     struct shale_toplevel *toplevel) {
	if (toplevel == NULL || toplevel->node == NULL) {
		return NULL;
	}
	struct shale_desktop *d = shale_node_owning_desktop(server, toplevel->node);
	if (d != NULL) {
		return d->monitor;
	}
	if (toplevel->floating_entry != NULL && toplevel->floating_entry->desktop != NULL) {
		return toplevel->floating_entry->desktop->monitor;
	}
	struct wlr_box r = toplevel->node->rectangle;
	return shale_monitor_at(server, r.x + r.width / 2.0, r.y + r.height / 2.0);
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

struct wlr_box shale_desktop_layout_rect(struct shale_desktop *d) {
	if (d == NULL || d->monitor == NULL) {
		return (struct wlr_box){0};
	}
	if (d->monitor->usable_rectangle.width > 0 && d->monitor->usable_rectangle.height > 0) {
		return d->monitor->usable_rectangle;
	}
	return shale_monitor_content_rect(d->monitor);
}

struct wlr_box shale_desktop_full_rect(struct shale_desktop *d) {
	if (d == NULL || d->monitor == NULL) {
		return (struct wlr_box){0};
	}
	return shale_monitor_content_rect(d->monitor);
}

struct shale_desktop *shale_monitor_add_desktop(struct shale_server *server,
						struct shale_monitor *m, const char *name) {
	struct shale_desktop *d = make_desktop(server, name);
	d->monitor = m;
	if (m->desk_head == NULL) {
		m->desk = d;
		m->desk_head = d;
		m->desk_tail = d;
	} else {
		m->desk_tail->next = d;
		d->prev = m->desk_tail;
		m->desk_tail = d;
	}
	return d;
}

/* Floating windows are outside the tree, so an empty tree alone is not an empty desktop. */
static bool require_empty_desktop(struct shale_server *server, const struct shale_desktop *d,
				  char *err, size_t errlen) {
	bool empty = d->root == NULL;
	struct shale_floating_entry *entry;
	wl_list_for_each(entry, &server->floating.entries, link) {
		if (entry->desktop == d) {
			empty = false;
			break;
		}
	}
	if (!empty) {
		snprintf(err, errlen, "desktop '%s' is not empty, cannot remove",
			 d->name[0] != '\0' ? d->name : "0");
	}
	return empty;
}

/* The desktop m shows when d leaves it: the last one it showed, else the ring neighbour. */
static struct shale_desktop *desktop_after(struct shale_monitor *m, struct shale_desktop *d) {
	struct shale_desktop *best = d->prev != NULL ? d->prev : d->next;
	uint64_t seq = 0;
	for (struct shale_desktop *c = m->desk_head; c != NULL; c = c->next) {
		if (c != d && c->left_on == m->ring && c->left_seq > seq) {
			best = c;
			seq = c->left_seq;
		}
	}
	return best;
}

/* Call before m stops to show its desktop: desktop_after finds it again. */
static void note_desktop_left(struct shale_server *server, struct shale_monitor *m) {
	m->desk->left_seq = ++server->desktop_switches;
	m->desk->left_on = m->ring;
}

static void unlink_desktop(struct shale_monitor *m, struct shale_desktop *d) {
	if (m->desk == d) {
		m->desk = desktop_after(m, d);
	}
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
	d->prev = NULL;
	d->next = NULL;
}

static bool remove_empty_desktop(struct shale_server *server, struct shale_monitor *m,
				 struct shale_desktop *d, char *err, size_t errlen) {
	if (!require_empty_desktop(server, d, err, errlen)) {
		return false;
	}
	unlink_desktop(m, d);
	free(d);
	shale_events_mark(server, SHALE_EVENTS_SECTIONS | SHALE_EVENTS_WORKSPACES);
	return true;
}

bool shale_monitor_reset_desktops(struct shale_server *server, struct shale_monitor *m,
				  const char names[][64], int name_count, char *err,
				  size_t errlen) {
	if (name_count <= 0) {
		snprintf(err, errlen, "monitor reset-desktops requires at least one desktop");
		return false;
	}

	struct shale_desktop *d = m->desk_head;
	for (int i = 0; i < name_count; i++) {
		if (d == NULL) {
			shale_monitor_add_desktop(server, m, names[i]);
		} else {
			snprintf(d->name, sizeof(d->name), "%s", names[i]);
			d = d->next;
		}
	}

	shale_events_mark(server, SHALE_EVENTS_SECTIONS | SHALE_EVENTS_WORKSPACES);
	uint32_t shown = m->desk->id;
	bool removed = true;
	while (d != NULL && removed) {
		struct shale_desktop *next = d->next;
		removed = remove_empty_desktop(server, m, d, err, errlen);
		d = next;
	}
	if (m->desk->id != shown) {
		shale_monitor_update_desktop_ownership(server, m);
		shale_tree_relayout_monitor(server, m);
		shale_refocus(server);
	}
	return removed;
}

bool shale_desktop_is_guest(const struct shale_desktop *d) {
	/* A swap or a placeholder can bring it back to its home without a restore. */
	return d->guest && strcmp(d->home, d->monitor->identity) != 0;
}

static bool on_ring(struct shale_desktop *const *ring, int count, const struct shale_desktop *d) {
	for (int i = 0; i < count; i++) {
		if (ring[i] == d) {
			return true;
		}
	}
	return false;
}

/* The windows of d go to dest on the same monitor, which is shown if d was. */
static void merge_desktop(struct shale_server *server, struct shale_desktop *d,
			  struct shale_desktop *dest) {
	bool shown = shale_desktop_shown(d);
	bool take_focus = shown || shale_first_extrema(dest->root) == NULL;
	struct shale_floating_entry *entry;
	wl_list_for_each(entry, &server->floating.entries, link) {
		if (entry->desktop == d) {
			entry->desktop = dest;
			shale_events_mark_window(entry->toplevel);
		}
	}
	if (d->root != NULL) {
		shale_tree_graft_subtree(server, dest, d->root);
	}
	if (take_focus && d->focus != NULL) {
		dest->focus = d->focus;
	}
	if (shown) {
		dest->focus_floating = d->focus_floating;
		dest->monitor->desk = dest;
	}
}

void shale_monitor_apply_desktop_list(struct shale_server *server, struct shale_monitor *m,
				      const char names[][64], int count) {
	struct shale_desktop **ring = (struct shale_desktop **)shale_xcalloc(count, sizeof(*ring));
	struct shale_desktop *d, *next;
	for (int i = 0; i < count; i++) {
		for (d = m->desk_head; d != NULL && ring[i] == NULL; d = d->next) {
			if (strcmp(d->name, names[i]) == 0 && !shale_desktop_is_guest(d) &&
			    !on_ring(ring, i, d)) {
				ring[i] = d;
			}
		}
	}
	for (int i = 0; i < count; i++) {
		if (ring[i] == NULL) {
			ring[i] = shale_monitor_add_desktop(server, m, names[i]);
		}
	}

	struct shale_desktop *dest = ring[0], *dropped = NULL;
	for (d = m->desk_head; d != NULL; d = next) {
		next = d->next;
		if (on_ring(ring, count, d)) {
			dest = d;
		} else if (!shale_desktop_is_guest(d)) {
			merge_desktop(server, d, dest);
			unlink_desktop(m, d);
			d->next = dropped;
			dropped = d;
		}
	}
	struct shale_desktop *shown = m->desk;
	for (int i = count - 1; i >= 0; i--) {
		unlink_desktop(m, ring[i]);
		ring[i]->next = m->desk_head;
		if (m->desk_head != NULL) {
			m->desk_head->prev = ring[i];
		} else {
			m->desk_tail = ring[i];
		}
		m->desk_head = ring[i];
	}
	m->desk = shown;
	for (d = dropped; d != NULL; d = next) {
		next = d->next;
		free(d);
	}
	free((void *)ring);
	shale_events_mark(server, SHALE_EVENTS_SECTIONS | SHALE_EVENTS_WORKSPACES);

	shale_monitor_update_desktop_ownership(server, m);
	shale_tree_relayout_monitor(server, m);
	shale_refocus(server);
	/* Bars get a report with it, and ext-workspace clients the new desktops. */
	struct shale_event e = {
	    .type = EVENT_DESKTOP_FOCUS, .monitor_id = m->id, .desktop_id = m->desk->id};
	shale_ipc_emit(server, &e);
}

static int desktop_count(struct shale_monitor *m) {
	int count = 0;
	for (struct shale_desktop *d = m->desk_head; d != NULL; d = d->next) {
		count++;
	}
	return count;
}

static struct shale_desktop *find_desktop_by_name(struct shale_monitor *m, const char *name) {
	for (struct shale_desktop *d = m->desk_head; d != NULL; d = d->next) {
		if (strcmp(d->name, name) == 0) {
			return d;
		}
	}
	return NULL;
}

bool shale_monitor_reorder_desktops(struct shale_monitor *m, const char names[][64], int name_count,
				    char *err, size_t errlen) {
	int count = desktop_count(m);
	if (name_count != count) {
		snprintf(err, errlen, "reorder requires exactly %d desktop names", count);
		return false;
	}

	struct shale_desktop **ordered =
	    (struct shale_desktop **)shale_xcalloc(count, sizeof(*ordered));
	for (int i = 0; i < name_count; i++) {
		struct shale_desktop *d = find_desktop_by_name(m, names[i]);
		if (d == NULL) {
			snprintf(err, errlen, "no such desktop '%s'", names[i]);
			free((void *)ordered);
			return false;
		}
		for (int j = 0; j < i; j++) {
			if (ordered[j] == d) {
				snprintf(err, errlen, "duplicate desktop '%s'", names[i]);
				free((void *)ordered);
				return false;
			}
		}
		ordered[i] = d;
	}

	shale_events_mark(m->server, SHALE_EVENTS_SECTIONS);
	m->desk_head = ordered[0];
	m->desk_tail = ordered[count - 1];
	for (int i = 0; i < count; i++) {
		ordered[i]->prev = NULL;
		if (i > 0) {
			ordered[i]->prev = ordered[i - 1];
		}
		ordered[i]->next = NULL;
		if (i + 1 < count) {
			ordered[i]->next = ordered[i + 1];
		}
	}
	free((void *)ordered);
	return true;
}

static void focus_desktop_window(struct shale_server *server, struct shale_desktop *d);
static void clear_keyboard_focus(struct shale_server *server);

/* Focus a window of the focused monitor's desktop, or none. */
static void focus_monitor_window(struct shale_server *server) {
	if (server->mon->desk != NULL) {
		focus_desktop_window(server, server->mon->desk);
	} else {
		clear_keyboard_focus(server);
	}
}

bool shale_monitor_focus(struct shale_server *server, struct shale_monitor *m) {
	/* A parked or suspended monitor has no screen: focus there would hide new windows. */
	if (m == NULL || m->output == NULL) {
		return false;
	}
	server->mon = m;
	shale_layer_forget_focus(server);
	shale_events_mark(server, SHALE_EVENTS_FOCUS);
	shale_pointer_follow(server, false);
	/* An open Overview or a grabbed window keeps the keyboard when m has no window for it. */
	bool busy = server->overview.active || server->cursor_mode != SHALE_CURSOR_PASSTHROUGH;
	if (!busy || (m->desk != NULL && shale_desktop_focus_target(server, m->desk) != NULL)) {
		focus_monitor_window(server);
	}
	shale_tree_relayout_monitor(server, m);
	return true;
}

static void set_desktop_visible(struct shale_server *server, struct shale_desktop *d,
				bool visible) {
	shale_desktop_feedback_set_visible(d, visible);
	for (struct shale_node *n = shale_first_extrema(d->root); n != NULL;
	     n = shale_next_leaf(n, d->root)) {
		if (n->client != NULL) {
			shale_toplevel_set_visible(n->client,
						   visible && !(n->flags & NODE_FLAG_HIDDEN));
		}
	}
	struct shale_floating_entry *entry;
	wl_list_for_each(entry, &server->floating.entries, link) {
		if (entry->desktop != d || entry->toplevel == NULL) {
			continue;
		}
		struct shale_node *n = entry->toplevel->node;
		shale_toplevel_set_visible(
		    entry->toplevel, visible && (n == NULL || !(n->flags & NODE_FLAG_HIDDEN)));
	}
}

struct shale_monitor *shale_monitor_fallback(struct shale_server *server,
					     struct shale_monitor *removed) {
	for (struct shale_monitor *m = server->mon_head; m != NULL; m = m->next) {
		if (m != removed && m->output != NULL) {
			return m;
		}
	}
	for (struct shale_monitor *m = server->mon_head; m != NULL; m = m->next) {
		if (m != removed) {
			return m;
		}
	}
	return NULL;
}

void shale_monitor_unlink(struct shale_server *server, struct shale_monitor *m) {
	shale_events_mark(server, SHALE_EVENTS_SCREENS);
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

void shale_monitor_sort(struct shale_server *server, struct shale_monitor *m) {
	shale_monitor_unlink(server, m);
	insert_monitor_sorted(server, m);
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

static void clamp_box(struct wlr_box *box, struct wlr_box bounds) {
	box->x = clamp_axis(box->x, box->width, bounds.x, bounds.x + bounds.width);
	box->y = clamp_axis(box->y, box->height, bounds.y, bounds.y + bounds.height);
}

/* Gives the window the boxes that its node has now. */
static void place_floating_toplevel(struct shale_server *server, struct shale_toplevel *toplevel,
				    struct shale_monitor *dest) {
	struct shale_node *n = toplevel->node;
	if (n->state == NODE_FULLSCREEN) {
		n->rectangle = shale_monitor_content_rect(dest);
		shale_events_mark_window(toplevel);
	}
	/* A maximized window takes the new monitor's size, not only a place on it. */
	if (toplevel->maximized) {
		shale_toplevel_update_window_state(toplevel);
	}
	if (toplevel->scene_tree != NULL) {
		shale_toplevel_apply_outer_box(toplevel, n->rectangle);
		shale_border_update(toplevel, server->seat != NULL &&
						  server->seat->keyboard_state.focused_surface ==
						      shale_toplevel_surface(toplevel));
	}
}

static void clamp_floating_toplevel(struct shale_server *server, struct shale_toplevel *toplevel,
				    struct shale_monitor *dest) {
	struct wlr_box *boxes[SHALE_FLOATING_BOXES];
	shale_floating_boxes(toplevel, boxes);
	for (int i = 0; i < SHALE_FLOATING_BOXES; i++) {
		clamp_box(boxes[i], dest->rectangle);
	}
	place_floating_toplevel(server, toplevel, dest);
}

static struct wlr_box box_on(const struct wlr_box *box, const struct shale_monitor *m) {
	return (struct wlr_box){box->x - m->rectangle.x, box->y - m->rectangle.y, box->width,
				box->height};
}

/* The same centre: a client that takes another size, as a terminal at another scale, keeps it. */
static bool same_place(const struct wlr_box *a, const struct wlr_box *b) {
	return abs((2 * a->x + a->width) - (2 * b->x + b->width)) <= 2 &&
	       abs((2 * a->y + a->height) - (2 * b->y + b->height)) <= 2;
}

/* Its monitor went away: the window waits on dest, and keeps its place for the return. */
static void lodge_floating(struct shale_server *server, struct shale_floating_entry *entry,
			   const struct shale_monitor *removed, struct shale_monitor *dest) {
	struct wlr_box *boxes[SHALE_FLOATING_BOXES];
	shale_floating_boxes(entry->toplevel, boxes);
	/* A guest that nobody moved keeps its first home. */
	struct wlr_box place = box_on(boxes[0], removed);
	if (entry->home[0] == '\0' || !same_place(&place, &entry->guest_boxes[0])) {
		snprintf(entry->home, sizeof(entry->home), "%s", removed->identity);
		for (int i = 0; i < SHALE_FLOATING_BOXES; i++) {
			entry->home_boxes[i] = box_on(boxes[i], removed);
		}
	}
	clamp_floating_toplevel(server, entry->toplevel, dest);
	for (int i = 0; i < SHALE_FLOATING_BOXES; i++) {
		entry->guest_boxes[i] = box_on(boxes[i], dest);
	}
}

/* The window is home on m. Where the user moved it since, it stays. */
static void unlodge_floating(struct shale_server *server, struct shale_floating_entry *entry,
			     const struct shale_monitor *from, struct shale_monitor *m) {
	struct wlr_box *boxes[SHALE_FLOATING_BOXES];
	shale_floating_boxes(entry->toplevel, boxes);
	for (int i = 0; i < SHALE_FLOATING_BOXES; i++) {
		struct wlr_box *box = boxes[i], place = box_on(box, from);
		const struct wlr_box *home = &entry->home_boxes[i], *guest = &entry->guest_boxes[i];
		if (same_place(&place, guest)) {
			box->x = m->rectangle.x + home->x + (home->width - box->width) / 2;
			box->y = m->rectangle.y + home->y + (home->height - box->height) / 2;
		}
		/* Its monitor can be smaller now. */
		if (!wlr_box_contains_point(&m->rectangle, box->x + box->width / 2.0,
					    box->y + box->height / 2.0)) {
			clamp_box(box, m->rectangle);
		}
	}
	entry->home[0] = '\0';
	place_floating_toplevel(server, entry->toplevel, m);
}

static void migrate_floating_toplevels(struct shale_server *server,
				       const struct shale_monitor *removed,
				       struct shale_monitor *dest, bool restorable) {
	struct shale_floating_entry *entry;
	wl_list_for_each(entry, &server->floating.entries, link) {
		struct shale_toplevel *toplevel = entry->toplevel;
		if (toplevel == NULL || toplevel->node == NULL ||
		    shale_toplevel_monitor(server, toplevel) != removed) {
			continue;
		}
		if (restorable) {
			lodge_floating(server, entry, removed, dest);
		} else {
			entry->home[0] = '\0';
			clamp_floating_toplevel(server, toplevel, dest);
		}
	}
}

/* The monitor whose area holds the window: m if it does, else also one with no screen. */
static struct shale_monitor *monitor_under(struct shale_server *server, struct shale_monitor *m,
					   struct shale_toplevel *toplevel) {
	struct wlr_box r = toplevel->node->rectangle;
	double x = r.x + r.width / 2.0, y = r.y + r.height / 2.0;
	if (wlr_box_contains_point(&m->rectangle, x, y)) {
		return m;
	}
	for (m = server->mon_head; m != NULL; m = m->next) {
		if (wlr_box_contains_point(&m->rectangle, x, y)) {
			return m;
		}
	}
	return NULL;
}

/* A floating window belongs to a monitor by position: move the ones of m's desktops that sit
 * elsewhere onto m. A monitor with no size yet has no place to move them to. */
static void clamp_desktop_floating_toplevels(struct shale_server *server, struct shale_monitor *m) {
	if (wlr_box_empty(&m->rectangle)) {
		return;
	}
	struct shale_floating_entry *entry;
	wl_list_for_each(entry, &server->floating.entries, link) {
		struct shale_toplevel *toplevel = entry->toplevel;
		if (toplevel == NULL || toplevel->node == NULL || entry->desktop == NULL ||
		    entry->desktop->monitor != m) {
			continue;
		}
		const struct shale_monitor *from = monitor_under(server, m, toplevel);
		if (from != NULL && entry->home[0] != '\0' &&
		    strcmp(entry->home, m->identity) == 0) {
			unlodge_floating(server, entry, from, m);
		} else if (from != NULL && from != m && from->output == NULL &&
			   toplevel->node->home.role[0] != '\0') {
			/* Its desktop merged into one of m. */
			lodge_floating(server, entry, from, m);
		} else if (from != m) {
			clamp_floating_toplevel(server, toplevel, m);
		}
	}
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

void shale_monitor_update_desktop_ownership(struct shale_server *server, struct shale_monitor *m) {
	shale_events_mark(server, SHALE_EVENTS_SECTIONS | SHALE_EVENTS_WORKSPACES);
	for (struct shale_desktop *d = m->desk_head; d != NULL; d = d->next) {
		d->monitor = m;
	}
	/* Before the visibility pass, which shows the moved windows where they now are. */
	clamp_desktop_floating_toplevels(server, m);
	for (struct shale_desktop *d = m->desk_head; d != NULL; d = d->next) {
		set_desktop_visible(server, d, d == m->desk);
	}
}

/* A suspended monitor counts as live: its output comes back when the session resumes. */
bool shale_monitor_live(const struct shale_monitor *m) {
	return m != NULL && (m->output != NULL || m->session_suspended);
}

struct shale_monitor *shale_monitor_showing(struct shale_server *server, struct shale_toplevel *t) {
	if (t == NULL) {
		return NULL;
	}
	struct shale_monitor *m = NULL;
	struct shale_desktop *d = shale_toplevel_desktop(t);
	if (t->scratchpad_entry != NULL) {
		struct wlr_box box = t->scratchpad_box;
		m = shale_monitor_at(server, box.x + box.width / 2.0, box.y + box.height / 2.0);
	} else if (shale_desktop_shown(d) && !(t->node->flags & NODE_FLAG_HIDDEN)) {
		m = d->monitor;
	}
	return shale_monitor_live(m) ? m : NULL;
}

void shale_refocus(struct shale_server *server) {
	shale_pointer_follow(server, false);
	struct shale_monitor *m = shale_monitor_showing(server, server->focused_toplevel);
	if (m != NULL) {
		server->mon = m;
		/* A fullscreen window that came to this desktop can cover the focused one. */
		struct shale_toplevel *cover =
		    server->focused_toplevel->scratchpad_entry == NULL
			? shale_toplevel_covered_by(server, server->focused_toplevel)
			: NULL;
		if (cover != NULL) {
			shale_focus_toplevel(cover, shale_toplevel_surface(cover));
		}
		return;
	}
	if (!shale_monitor_live(server->mon)) {
		m = shale_monitor_fallback(server, server->mon);
		if (m != NULL && m->output != NULL) {
			server->mon = m;
		}
	}
	/* Without a focused window, a focused surface is a layer surface: it keeps the keyboard. */
	if (server->seat == NULL || (server->focused_toplevel == NULL &&
				     server->seat->keyboard_state.focused_surface != NULL)) {
		return;
	}
	if (server->mon == NULL || server->mon->output == NULL) {
		clear_keyboard_focus(server);
	} else {
		focus_monitor_window(server);
	}
}

void shale_refocus_hidden(struct shale_server *server) {
	if (shale_monitor_showing(server, server->focused_toplevel) == NULL) {
		shale_refocus(server);
	}
}

void shale_monitor_hand_over(struct shale_server *server, struct shale_monitor *m,
			     struct shale_monitor *dest, bool restorable) {
	struct shale_desktop *visible = m->desk;
	migrate_floating_toplevels(server, m, dest, restorable);
	/* After the migration, which shows the floating windows it moves. */
	for (struct shale_desktop *d = m->desk_head; d != NULL; d = d->next) {
		set_desktop_visible(server, d, false);
		d->monitor = dest;
		d->guest = true;
		/* A desktop already tagged keeps its first home through a chained unplug. */
		if (restorable && d->home[0] == '\0') {
			snprintf(d->home, sizeof(d->home), "%s", m->identity);
			d->home_ring = m->ring;
			d->home_visible = d == m->desk;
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
		dest->desk = visible != NULL ? visible : m->desk_head;
		if (dest->desk != NULL) {
			set_desktop_visible(server, dest->desk, true);
		}
	}
	m->desk = NULL;
	m->desk_head = NULL;
	m->desk_tail = NULL;
	shale_events_mark(server, SHALE_EVENTS_SECTIONS | SHALE_EVENTS_WORKSPACES);
	shale_tree_relayout_monitor(server, dest);
	if (server->mon == m) {
		server->mon = dest;
	}
}

void shale_monitor_take_desktops(struct shale_server *server, struct shale_monitor *m,
				 const char *home, const char *role) {
	struct shale_desktop *visible = NULL;
	for (struct shale_monitor *src = server->mon_head; src != NULL; src = src->next) {
		if (src == m) {
			continue;
		}
		struct shale_desktop *src_desk = src->desk;
		struct shale_desktop *d = src->desk_head;
		while (d != NULL) {
			struct shale_desktop *next = d->next;
			if ((home != NULL && strcmp(d->home, home) == 0) ||
			    (role != NULL && strcmp(d->role, role) == 0)) {
				if (d->home_visible) {
					visible = d;
				}
				if (home != NULL) {
					m->ring = d->home_ring;
				}
				unlink_desktop(src, d);
				shale_desktop_splice_onto(m, d);
			}
			d = next;
		}
		if (src->desk == src_desk) {
			continue;
		}
		/* src lost its visible desktop or every desktop; it needs one to show now or on
		 * return. */
		if (src->desk_head == NULL) {
			src->desk = shale_monitor_add_desktop(server, src, NULL);
		}
		if (src->output != NULL) {
			shale_monitor_update_desktop_ownership(server, src);
			shale_tree_relayout_monitor(server, src);
		}
	}
	/* A monitor that comes home shows the desktop it showed when it left. */
	if (home != NULL || m->desk == NULL) {
		m->desk = visible != NULL ? visible : m->desk_head;
	}
	shale_monitor_update_desktop_ownership(server, m);
	shale_tree_relayout_monitor(server, m);
}

/* The desktops and windows of m come back from the other monitors. */
static void take_home(struct shale_server *server, struct shale_monitor *m) {
	if (m->identity[0] != '\0' && has_guest_from(server, m)) {
		struct shale_desktop *d = m->desk_head;
		while (d != NULL) {
			struct shale_desktop *next = d->next;
			char err[128];
			/* A desktop with windows stays; only the empty bootstrap or profile ones
			 * go. */
			(void)remove_empty_desktop(server, m, d, err, sizeof(err));
			d = next;
		}
		shale_monitor_take_desktops(server, m, m->identity, NULL);
	}
	struct shale_monitor_role *role = NULL;
	if (m->role[0] != '\0') {
		role = shale_monitor_role_find_by_name(server, m->role);
	}
	if (role != NULL && shale_monitor_role_get_policy(role) != ROLE_POLICY_MOVE_TO_FALLBACK) {
		shale_workspace_role_restore(server, role, m);
	}
	/* After the desktops and their windows are back: the list can be new since then. */
	shale_monitor_profile_apply_desktops(server, m);
}

void shale_monitor_restore_home(struct shale_server *server, struct shale_monitor *m) {
	take_home(server, m);
	/* A profile can also give m another size than it had when its windows came home. */
	shale_monitor_update_desktop_ownership(server, m);
	struct shale_floating_entry *entry;
	wl_list_for_each(entry, &server->floating.entries, link) {
		if (strcmp(entry->home, m->identity) == 0) {
			entry->home[0] = '\0'; /* the user keeps it on another monitor */
		}
	}
	shale_refocus(server);
}

static bool has_windows(struct shale_server *server, const struct shale_monitor *m) {
	char err[128];
	for (struct shale_desktop *d = m->desk_head; d != NULL; d = d->next) {
		if (!require_empty_desktop(server, d, err, sizeof(err))) {
			return true;
		}
	}
	return false;
}

/* m gets its own desktops and windows first, as on each return. Then each placeholder hands its
 * ring to m as an unplug does, a parked one too, so its own output takes everything back later. A
 * suspended monitor waits for its session to resume. */
static void adopt_placeholders(struct shale_server *server, struct shale_monitor *m) {
	take_home(server, m);
	for (struct shale_monitor *p = server->mon_head, *next; p != NULL; p = next) {
		next = p->next;
		if (p == m || p->session_suspended) {
			continue;
		}
		struct shale_monitor_role *role = shale_monitor_role_find_by_name(server, p->role);
		if (role != NULL &&
		    shale_monitor_role_get_policy(role) != ROLE_POLICY_MOVE_TO_FALLBACK) {
			shale_workspace_role_collapse(server, p, false);
			continue;
		}
		/* Without a window of its own, m shows the last desktop of p. */
		if (m->desk != NULL && !has_windows(server, m)) {
			set_desktop_visible(server, m->desk, false);
			m->desk = NULL;
		}
		shale_monitor_hand_over(server, p, m, true);
		shale_monitor_unlink(server, p);
		free(p);
	}
	if (m->desk_head == NULL) {
		shale_monitor_add_desktop(server, m, NULL);
	}
}

/* Park m, or give its desktops to another monitor and free it. Each way, also a collapse with no
 * destination, leaves m without the output. */
static void release_monitor(struct shale_server *server, struct shale_monitor *m) {
	struct shale_monitor *primary = shale_primary_monitor(server);
	m->output = NULL;
	if (m->role[0] != '\0') {
		struct shale_monitor_role *role = shale_monitor_role_find_by_name(server, m->role);
		if (role != NULL) {
			shale_tree_drop_places(server, m);
			switch (shale_monitor_role_get_policy(role)) {
			case ROLE_POLICY_PARK:
				shale_workspace_role_park(server, m);
				/* Parked windows have no screen. */
				for (struct shale_desktop *d = m->desk_head; d != NULL;
				     d = d->next) {
					set_desktop_visible(server, d, false);
				}
				return;
			case ROLE_POLICY_COLLAPSE:
				shale_workspace_role_collapse(server, m, false);
				return;
			case ROLE_POLICY_MOVE_TO_FALLBACK:
				shale_workspace_role_collapse(server, m, true);
				return;
			}
		}
	}

	/* When the primary is the one leaving, the focused monitor gets the ring. */
	struct shale_monitor *dest = server->mon;
	if (primary != NULL && primary != m) {
		dest = primary;
	}
	if (dest == NULL || dest == m || dest->output == NULL) {
		dest = shale_monitor_fallback(server, m);
	}
	if (dest == NULL) {
		server->mon = m;
		return;
	}

	shale_monitor_hand_over(server, m, dest, true);
	shale_monitor_unlink(server, m);
	free(m);
}

void shale_monitor_unbind_output(struct shale_server *server, struct shale_monitor *m) {
	if (m == NULL) {
		return;
	}
	shale_events_mark(server, SHALE_EVENTS_SCREENS | SHALE_EVENTS_SECTIONS);
	release_monitor(server, m);
	shale_refocus(server);
}

bool shale_monitor_swap_desktops(struct shale_server *server, struct shale_monitor *a,
				 struct shale_monitor *b, char *err, size_t errlen) {
	if (a == NULL || b == NULL) {
		snprintf(err, errlen, "no such monitor");
		return false;
	}
	if (a == b) {
		return true;
	}

	struct shale_desktop *desk = a->desk;
	struct shale_desktop *head = a->desk_head;
	struct shale_desktop *tail = a->desk_tail;
	a->desk = b->desk;
	a->desk_head = b->desk_head;
	a->desk_tail = b->desk_tail;
	b->desk = desk;
	b->desk_head = head;
	b->desk_tail = tail;
	uint32_t ring = a->ring;
	a->ring = b->ring;
	b->ring = ring;

	shale_monitor_update_desktop_ownership(server, a);
	shale_monitor_update_desktop_ownership(server, b);
	shale_tree_relayout_monitor(server, a);
	shale_tree_relayout_monitor(server, b);
	shale_refocus(server);
	return true;
}

static struct shale_toplevel *last_floating_toplevel(struct shale_server *server,
						     struct shale_desktop *d) {
	struct shale_floating_entry *entry;
	wl_list_for_each_reverse(entry, &server->floating.entries, link) {
		if (entry->desktop == d && entry->toplevel != NULL &&
		    entry->toplevel->node != NULL &&
		    !(entry->toplevel->node->flags & NODE_FLAG_HIDDEN)) {
			return entry->toplevel;
		}
	}
	return NULL;
}

struct shale_toplevel *shale_desktop_focus_target(struct shale_server *server,
						  struct shale_desktop *d) {
	struct shale_toplevel *target = last_floating_toplevel(server, d);
	if (!d->focus_floating || target == NULL) {
		struct shale_node *n = d->focus;
		if (n == NULL || n->client == NULL || (n->flags & NODE_FLAG_HIDDEN)) {
			for (n = shale_first_extrema(d->root); n != NULL;
			     n = shale_next_leaf(n, d->root)) {
				if (n->client != NULL && !(n->flags & NODE_FLAG_HIDDEN)) {
					break;
				}
			}
		}
		if (n != NULL) {
			target = n->client;
		}
	}
	struct shale_toplevel *cover =
	    target != NULL ? shale_toplevel_covered_by(server, target) : NULL;
	return cover != NULL ? cover : target;
}

static void focus_desktop_window(struct shale_server *server, struct shale_desktop *d) {
	struct shale_toplevel *target = shale_desktop_focus_target(server, d);
	if (target != NULL) {
		shale_focus_toplevel(target, shale_toplevel_surface(target));
		return;
	}
	clear_keyboard_focus(server);
}

static void clear_keyboard_focus(struct shale_server *server) {
	if (server->seat == NULL || server->session_locked || shale_layer_focus_exclusive(server)) {
		return;
	}
	struct shale_toplevel *previous = server->focused_toplevel;
	server->focused_toplevel = NULL;
	shale_keyboard_enter(server, NULL);
	if (previous != NULL) {
		shale_toplevel_set_activated(previous, false);
		shale_border_update(previous, false);
		shale_effects_apply_toplevel(previous);
	}
	shale_scratchpad_hide_others(server, NULL);
}

bool shale_desktop_show(struct shale_server *server, struct shale_desktop *d) {
	/* With no screen nobody sees the desktop: the focus stays where it is. */
	if (d == NULL || !shale_monitor_live(d->monitor)) {
		return false;
	}
	shale_layer_forget_focus(server);
	shale_pointer_follow(server, false);
	struct shale_monitor *m = d->monitor;
	server->mon = m;
	if (m->desk == d) {
		shale_events_mark(server, SHALE_EVENTS_FOCUS);
		return true;
	}
	if (m->desk != NULL) {
		set_desktop_visible(server, m->desk, false);
		note_desktop_left(server, m);
	}
	m->desk = d;
	shale_events_mark(server, SHALE_EVENTS_SECTIONS);
	set_desktop_visible(server, d, true);
	shale_protocols_update_idle(server);
	shale_tree_relayout_monitor(server, m);
	shale_pointer_rebase(server);
	return true;
}

bool shale_desktop_focus(struct shale_server *server, struct shale_desktop *d) {
	bool focused = d != NULL && server->mon == d->monitor && d->monitor->desk == d;
	if (!shale_desktop_show(server, d)) {
		return false;
	}
	if (!focused) {
		focus_desktop_window(server, d);
	}
	return true;
}

/* The user chose its monitor: it is no guest any more. */
static void forget_home(struct shale_server *server, struct shale_desktop *d) {
	d->guest = false;
	d->home[0] = '\0';
	d->home_visible = false;
	struct shale_floating_entry *entry;
	wl_list_for_each(entry, &server->floating.entries, link) {
		if (entry->desktop == d) {
			entry->home[0] = '\0';
		}
	}
}

bool shale_desktop_move_to_monitor(struct shale_server *server, struct shale_desktop *d,
				   struct shale_monitor *dest, char *err, size_t errlen) {
	if (d == NULL || d->monitor == NULL || dest == NULL) {
		snprintf(err, errlen, "no such desktop or monitor");
		return false;
	}
	struct shale_monitor *src = d->monitor;
	if (src == dest) {
		return true;
	}
	if (d->prev == NULL && d->next == NULL) {
		snprintf(err, errlen, "cannot move the only desktop");
		return false;
	}

	bool was_focused_monitor = server->mon == src;
	shale_events_mark(server, SHALE_EVENTS_SECTIONS | SHALE_EVENTS_WORKSPACES);
	bool was_active = src->desk == d;
	struct shale_desktop *fallback = desktop_after(src, d);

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
	if (was_active) {
		note_desktop_left(server, src);
		set_desktop_visible(server, d, false);
		src->desk = fallback;
		set_desktop_visible(server, src->desk, true);
	}

	d->monitor = dest;
	forget_home(server, d);
	d->prev = dest->desk_tail;
	d->next = NULL;
	if (dest->desk_tail != NULL) {
		dest->desk_tail->next = d;
	} else {
		dest->desk_head = d;
		dest->desk = d;
	}
	dest->desk_tail = d;

	if (dest->desk != d) {
		set_desktop_visible(server, d, false);
	}
	if (was_focused_monitor) {
		server->mon = src;
	}
	clamp_desktop_floating_toplevels(server, dest);
	shale_tree_relayout_monitor(server, src);
	shale_tree_relayout_monitor(server, dest);
	if (was_active) {
		shale_refocus(server);
	}
	return true;
}

bool shale_desktop_swap(struct shale_server *server, struct shale_desktop *a,
			struct shale_desktop *b, char *err, size_t errlen) {
	if (a == NULL || b == NULL || a->monitor == NULL || b->monitor == NULL) {
		snprintf(err, errlen, "no such desktop");
		return false;
	}
	if (a == b) {
		return true;
	}

	struct shale_monitor *ma = a->monitor;
	struct shale_monitor *mb = b->monitor;
	struct shale_desktop *ap = a->prev;
	struct shale_desktop *an = a->next;
	struct shale_desktop *bp = b->prev;
	struct shale_desktop *bn = b->next;
	shale_events_mark(server, SHALE_EVENTS_SECTIONS | SHALE_EVENTS_WORKSPACES);

	if (ma->desk == a) {
		note_desktop_left(server, ma);
	}
	if (mb->desk == b) {
		note_desktop_left(server, mb);
	}
	if (ma == mb) {
		if (ma->desk == a) {
			ma->desk = b;
		} else if (ma->desk == b) {
			ma->desk = a;
		}
	} else {
		if (ma->desk == a) {
			ma->desk = b;
		}
		if (mb->desk == b) {
			mb->desk = a;
		}
	}

	if (ma->desk_head == a) {
		ma->desk_head = b;
	} else if (ma == mb && ma->desk_head == b) {
		ma->desk_head = a;
	}
	if (ma->desk_tail == a) {
		ma->desk_tail = b;
	} else if (ma == mb && ma->desk_tail == b) {
		ma->desk_tail = a;
	}
	if (ma != mb) {
		if (mb->desk_head == b) {
			mb->desk_head = a;
		}
		if (mb->desk_tail == b) {
			mb->desk_tail = a;
		}
	}

	if (ap != NULL && ap != b) {
		ap->next = b;
	}
	if (an != NULL && an != b) {
		an->prev = b;
	}
	if (bp != NULL && bp != a) {
		bp->next = a;
	}
	if (bn != NULL && bn != a) {
		bn->prev = a;
	}

	a->prev = bp;
	if (bp == a) {
		a->prev = b;
	}
	a->next = bn;
	if (bn == a) {
		a->next = b;
	}
	b->prev = ap;
	if (ap == b) {
		b->prev = a;
	}
	b->next = an;
	if (an == b) {
		b->next = a;
	}

	a->monitor = mb;
	b->monitor = ma;
	if (ma != mb) {
		forget_home(server, a);
		forget_home(server, b);
	}
	set_desktop_visible(server, a, mb->desk == a);
	set_desktop_visible(server, b, ma->desk == b);
	clamp_desktop_floating_toplevels(server, ma);
	clamp_desktop_floating_toplevels(server, mb);
	shale_tree_relayout_monitor(server, ma);
	if (mb != ma) {
		shale_tree_relayout_monitor(server, mb);
	}
	if (ma->desk == b || mb->desk == a) {
		shale_refocus(server);
	}
	return true;
}

bool shale_desktop_remove(struct shale_server *server, struct shale_desktop *d, char *err,
			  size_t errlen) {
	if (d == NULL || d->monitor == NULL) {
		snprintf(err, errlen, "no such desktop");
		return false;
	}
	struct shale_monitor *m = d->monitor;
	if (!require_empty_desktop(server, d, err, errlen)) {
		return false;
	}
	if (d->prev == NULL && d->next == NULL) {
		snprintf(err, errlen, "cannot remove the only desktop");
		return false;
	}
	if (m->desk == d) {
		shale_desktop_focus(server, desktop_after(m, d));
	}
	unlink_desktop(m, d);
	free(d);
	shale_events_mark(server, SHALE_EVENTS_SECTIONS | SHALE_EVENTS_WORKSPACES);
	if (shale_monitor_live(m)) {
		server->mon = m;
	}
	shale_pointer_follow(server, false);
	shale_tree_relayout_monitor(server, m);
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

struct shale_monitor *shale_primary_monitor(struct shale_server *server) {
	const char *want = shale_config_get(server, "monitor.primary");
	struct shale_monitor *first = NULL;
	for (struct shale_monitor *m = server->mon_head; m != NULL; m = m->next) {
		if (m->output == NULL) { /* also a mirror and a disabled one */
			continue;
		}
		if (shale_monitor_matches_name(m, want)) {
			return m;
		}
		if (first == NULL) {
			first = m;
		}
	}
	return first;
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
