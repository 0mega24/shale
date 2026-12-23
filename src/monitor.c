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
	shale_events_mark(server, SHALE_EVENTS_SCREENS);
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

/* Each place that a floating window has or returns to. */
void shale_floating_boxes(struct shale_toplevel *t, struct wlr_box *boxes[SHALE_FLOATING_BOXES]) {
	boxes[0] = &t->node->rectangle;
	boxes[1] = &t->saved_geometry;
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
	shale_monitor_set_rect(server, m, rect);
	m->usable_rectangle = (struct wlr_box){0};
	output->monitor_resumed = m->session_suspended;
	/* A dock gives a monitor another connector. Its name follows, unless the user gave one. */
	bool named_by_connector = m->connector[0] == '\0' || strcmp(m->name, m->connector) == 0;
	cache_output_identity(m, wlr_output);
	if (named_by_connector) {
		snprintf(m->name, sizeof(m->name), "%s", m->connector);
	}
	m->session_suspended = false;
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
	return d != NULL && d->monitor != NULL && (d->beside || d->monitor->desk == d);
}

struct shale_desktop *shale_desktop_at(struct shale_server *server, double lx, double ly) {
	struct shale_monitor *m = shale_monitor_at(server, lx, ly);
	if (m == NULL || m->desk == NULL) {
		return m != NULL ? &m->blank : NULL;
	}
	struct shale_desktop *best = m->desk;
	/* The area of one without a tiled window is the whole screen, below the other ones. */
	for (struct shale_desktop *d = m->desk_head; d != NULL; d = d->next) {
		if (wlr_box_contains_point(&d->area, lx, ly) && shale_desktop_shown(d) &&
		    (!wlr_box_contains_point(&best->area, lx, ly) ||
		     d->area.width * d->area.height < best->area.width * best->area.height)) {
			best = d;
		}
	}
	return best;
}

void shale_desktop_set_current(struct shale_server *server, struct shale_desktop *d) {
	struct shale_monitor *m = d->monitor;
	if (d->beside) {
		m->desk->beside = true;
		d->beside = false;
		m->desk = d;
	}
	server->mon = m;
	shale_placement_tell_focus(server);
	shale_events_mark(server, SHALE_EVENTS_FOCUS);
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
	if (!wlr_box_empty(&d->area)) {
		return d->area;
	}
	if (d->monitor->usable_rectangle.width > 0 && d->monitor->usable_rectangle.height > 0) {
		return d->monitor->usable_rectangle;
	}
	return shale_monitor_content_rect(d->monitor);
}

struct shale_desktop *shale_desktop_neighbour(struct shale_server *server, struct shale_desktop *d,
					      bool forward) {
	struct shale_desktop *next = d == NULL ? NULL : forward ? d->next : d->prev;
	if (next != NULL || !forward || (d != NULL && d->monitor == server->nowhere)) {
		return next;
	}
	for (next = server->nowhere->desk_head; next != NULL; next = next->next) {
		if (shale_placement_is_unopened(server, next)) {
			return next;
		}
	}
	return NULL;
}

struct wlr_box shale_desktop_full_rect(struct shale_desktop *d) {
	if (d == NULL || d->monitor == NULL) {
		return (struct wlr_box){0};
	}
	return shale_monitor_content_rect(d->monitor);
}

void shale_desktop_merge(struct shale_server *server, struct shale_desktop *d,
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
	}
	shale_desktop_set_visible(server, dest, dest->drawn);
}

static void focus_desktop_window(struct shale_server *server, struct shale_desktop *d);
static void clear_keyboard_focus(struct shale_server *server);

/* Focus a window that the focused monitor shows, or none. */
static void focus_monitor_window(struct shale_server *server) {
	struct shale_monitor *m = server->mon;
	for (struct shale_desktop *d = m->desk_head; d != NULL; d = d->next) {
		if (d->beside && shale_desktop_focus_target(server, m->desk) == NULL &&
		    shale_desktop_focus_target(server, d) != NULL) {
			shale_desktop_set_current(server, d);
		}
	}
	if (m->desk != NULL) {
		focus_desktop_window(server, m->desk);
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
	shale_placement_tell_focus(server);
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

void shale_desktop_set_visible(struct shale_server *server, struct shale_desktop *d, bool visible) {
	shale_desktop_feedback_set_visible(d, visible);
	for (struct shale_node *n = shale_first_extrema(d->root); n != NULL;
	     n = shale_next_leaf(n, d->root)) {
		if (n->client != NULL) {
			shale_toplevel_set_visible(
			    n->client, visible && !(n->client->flags & NODE_FLAG_HIDDEN));
		}
	}
	struct shale_floating_entry *entry;
	wl_list_for_each(entry, &server->floating.entries, link) {
		if (entry->desktop != d || entry->toplevel == NULL) {
			continue;
		}
		shale_toplevel_set_visible(entry->toplevel,
					   visible && !(entry->toplevel->flags & NODE_FLAG_HIDDEN));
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

static void clamp_box(struct wlr_box *box, struct wlr_box bounds) {
	box->x = clamp_axis(box->x, box->width, bounds.x, bounds.x + bounds.width);
	box->y = clamp_axis(box->y, box->height, bounds.y, bounds.y + bounds.height);
}

/* Gives the window the boxes that its node has now. */
static void place_floating_toplevel(struct shale_server *server, struct shale_toplevel *toplevel,
				    struct shale_monitor *dest) {
	struct shale_node *n = toplevel->node;
	if (toplevel->state == NODE_FULLSCREEN) {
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

/* The same place on m as it had at home, also when the client has another size now. */
static void place_as_home(struct wlr_box *box, const struct wlr_box *home,
			  const struct shale_monitor *m) {
	box->x = m->rectangle.x + home->x + (home->width - box->width) / 2;
	box->y = m->rectangle.y + home->y + (home->height - box->height) / 2;
}

/* Nobody moved the guest since its desktop came to m. */
static bool is_guest(struct shale_floating_entry *entry, const struct shale_monitor *m) {
	struct wlr_box place = box_on(&entry->toplevel->node->rectangle, m);
	return entry->home[0] != '\0' && same_place(&place, &entry->guest_boxes[0]);
}

/* The window waits on dest, and keeps its place for the return. */
static void lodge_floating(struct shale_server *server, struct shale_floating_entry *entry,
			   const struct shale_monitor *removed, struct shale_monitor *dest) {
	struct wlr_box *boxes[SHALE_FLOATING_BOXES];
	shale_floating_boxes(entry->toplevel, boxes);
	if (!is_guest(entry, removed)) {
		snprintf(entry->home, sizeof(entry->home), "%s", removed->identity);
		for (int i = 0; i < SHALE_FLOATING_BOXES; i++) {
			entry->home_boxes[i] = box_on(boxes[i], removed);
		}
	}
	for (int i = 0; i < SHALE_FLOATING_BOXES; i++) {
		place_as_home(boxes[i], &entry->home_boxes[i], dest);
	}
	clamp_floating_toplevel(server, entry->toplevel, dest);
	for (int i = 0; i < SHALE_FLOATING_BOXES; i++) {
		entry->guest_boxes[i] = box_on(boxes[i], dest);
	}
}

/* The window is home on m. */
static void unlodge_floating(struct shale_server *server, struct shale_floating_entry *entry,
			     const struct shale_monitor *from, struct shale_monitor *m) {
	struct wlr_box *boxes[SHALE_FLOATING_BOXES];
	shale_floating_boxes(entry->toplevel, boxes);
	for (int i = 0; i < SHALE_FLOATING_BOXES; i++) {
		struct wlr_box *box = boxes[i], place = box_on(box, from);
		if (same_place(&place, &entry->guest_boxes[i])) {
			place_as_home(box, &entry->home_boxes[i], m);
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

void shale_monitor_carry_floating(struct shale_server *server, struct shale_desktop *d) {
	const struct shale_monitor *from = d->came_from;
	struct shale_floating_entry *entry;
	wl_list_for_each(entry, &server->floating.entries, link) {
		if (entry->desktop != d || entry->toplevel->node == NULL) {
			continue;
		}
		if (is_guest(entry, from) && strcmp(entry->home, d->monitor->identity) == 0) {
			unlodge_floating(server, entry, from, d->monitor);
		} else {
			lodge_floating(server, entry, from, d->monitor);
		}
	}
}

/* m can have another size than before. A window that is home, or that the user keeps on another
 * monitor, does not wait for it any more. */
static void settle_floating(struct shale_server *server, struct shale_monitor *m) {
	struct shale_floating_entry *entry;
	wl_list_for_each(entry, &server->floating.entries, link) {
		if (strcmp(entry->home, m->identity) == 0) {
			entry->home[0] = '\0';
		}
		if (entry->desktop == NULL || entry->desktop->monitor != m ||
		    entry->toplevel->node == NULL || wlr_box_empty(&m->rectangle)) {
			continue;
		}
		struct wlr_box box = entry->toplevel->node->rectangle;
		if (!wlr_box_contains_point(&m->rectangle, box.x + box.width / 2.0,
					    box.y + box.height / 2.0)) {
			clamp_floating_toplevel(server, entry->toplevel, m);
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
	} else if (shale_desktop_shown(d) && !(t->flags & NODE_FLAG_HIDDEN)) {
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
		m = shale_placement_focused(server);
		if (m != NULL) {
			server->mon = m;
		} else if (server->mon == NULL || !server->mon->listed) {
			server->mon = server->mon_head;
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

void shale_monitor_place(struct shale_server *server, struct shale_monitor *m) {
	shale_placement_update(server);
	/* A window that opened while no screen was here is not drawn yet. */
	for (struct shale_desktop *d = m->desk_head; d != NULL; d = d->next) {
		shale_desktop_set_visible(server, d, d->drawn);
	}
	settle_floating(server, m);
	shale_refocus(server);
}

struct shale_monitor *shale_monitor_bind_output(struct shale_server *server,
						struct shale_output *output, const char *name,
						struct wlr_box rect) {
	struct shale_monitor *m = shale_monitor_attach_output(server, output, name, rect);
	shale_monitor_place(server, m);
	return m;
}

void shale_monitor_unbind_output(struct shale_server *server, struct shale_monitor *m) {
	if (m == NULL) {
		return;
	}
	shale_placement_disconnect(server, m);
	shale_refocus(server);
}

static struct shale_toplevel *last_floating_toplevel(struct shale_server *server,
						     struct shale_desktop *d) {
	struct shale_floating_entry *entry;
	wl_list_for_each_reverse(entry, &server->floating.entries, link) {
		if (entry->desktop == d && entry->toplevel != NULL &&
		    entry->toplevel->node != NULL && !(entry->toplevel->flags & NODE_FLAG_HIDDEN)) {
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
		if (n == NULL || n->client == NULL || (n->client->flags & NODE_FLAG_HIDDEN)) {
			for (n = shale_first_extrema(d->root); n != NULL;
			     n = shale_next_leaf(n, d->root)) {
				if (n->client != NULL && !(n->client->flags & NODE_FLAG_HIDDEN)) {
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
	if (d == NULL) {
		return false;
	}
	bool can_open = shale_monitor_live(server->mon) && shale_placement_is_unopened(server, d);
	/* With no screen nobody sees the desktop: the focus stays where it is. */
	if (!shale_monitor_live(d->monitor) && !can_open) {
		return false;
	}
	shale_layer_forget_focus(server);
	shale_pointer_follow(server, false);
	if (shale_desktop_shown(d)) {
		shale_desktop_set_current(server, d);
		return true;
	}
	shale_placement_show(server, d);
	shale_desktop_set_current(server, d);
	shale_protocols_update_idle(server);
	shale_pointer_rebase(server);
	return true;
}

bool shale_desktop_focus(struct shale_server *server, struct shale_desktop *d) {
	bool focused = shale_desktop_shown(d) && server->mon == d->monitor && d->monitor->desk == d;
	if (!shale_desktop_show(server, d)) {
		return false;
	}
	if (!focused) {
		focus_desktop_window(server, d);
	}
	return true;
}

bool shale_workspace_show_all(struct shale_server *server, const char *name) {
	if (!shale_placement_show_workspace(server, name)) {
		return false;
	}
	/* The focus stays on its screen, also when that has no part of the workspace. */
	if (server->mon != NULL) {
		shale_desktop_focus(server, server->mon->desk);
	}
	shale_refocus(server);
	return true;
}

/* A floating window keeps its place on the screen. */
static void swap_floating(struct shale_server *server, struct shale_desktop *a,
			  struct shale_desktop *b) {
	struct shale_floating_entry *entry;
	wl_list_for_each(entry, &server->floating.entries, link) {
		if (entry->toplevel->node == NULL || (entry->desktop != a && entry->desktop != b)) {
			continue;
		}
		struct wlr_box from = entry->desktop->monitor->rectangle;
		entry->desktop = entry->desktop == a ? b : a;
		struct shale_monitor *m = entry->desktop->monitor;
		struct wlr_box *boxes[SHALE_FLOATING_BOXES];
		shale_floating_boxes(entry->toplevel, boxes);
		for (int i = 0; i < SHALE_FLOATING_BOXES; i++) {
			boxes[i]->x += m->rectangle.x - from.x;
			boxes[i]->y += m->rectangle.y - from.y;
		}
		entry->home[0] = '\0';
		clamp_floating_toplevel(server, entry->toplevel, m);
	}
}

static void redraw(struct shale_server *server, struct shale_desktop *d) {
	shale_desktop_set_visible(server, d, d->drawn);
	for (struct shale_node *n = shale_first_extrema(d->root); n != NULL;
	     n = shale_next_leaf(n, d->root)) {
		shale_events_mark_window(n->client);
	}
	shale_tree_relayout_monitor(server, d->monitor);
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
	shale_placement_open(server, a);
	shale_placement_open(server, b);
	struct shale_node *root = a->root, *focus = a->focus;
	bool focus_floating = a->focus_floating;
	a->root = b->root;
	a->focus = b->focus;
	a->focus_floating = b->focus_floating;
	b->root = root;
	b->focus = focus;
	b->focus_floating = focus_floating;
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
