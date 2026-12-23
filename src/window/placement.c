// SPDX-License-Identifier: BSD-2-Clause
/* Core decides which subspace is on which monitor (src/core/model.h). This file tells it about
 * monitors, config lines and windows, and brings its answer to the live monitors and subspaces. The
 * commands on tiles are in tree.c. */
#include <assert.h>
#include <stdlib.h>
#include <string.h>

#include "base/geometry.h"
#include "shale.h"

/* A monitor has this name in core for good, whatever the user calls it. */
enum { MONITOR_NAME_SIZE = 16 };

struct line {
	char key[MONITOR_NAME_SIZE];
	char monitors[SHALE_PREFERENCES_MAX][MONITOR_NAME_SIZE];
};

static struct shale_monitor *make_monitor(struct shale_server *server, const char *name) {
	struct shale_monitor *m = shale_xcalloc(1, sizeof(*m));
	m->server = server;
	m->id = ++server->next_monitor_id;
	wl_list_insert(server->known_monitors.prev, &m->known);
	snprintf(m->name, sizeof(m->name), "%s", name);
	m->blank.monitor = m;
	m->blank.id = UINT32_MAX - m->id; /* far from the ids of the subspaces */
	shale_events_mark(server, SHALE_EVENTS_MONITORS);
	return m;
}

bool shale_subspace_line_same(const struct shale_subspace_line *a,
			      const struct shale_subspace_line *b) {
	return strcmp(a->workspace, b->workspace) == 0 && a->each_external == b->each_external &&
	       (a->each_external || strcmp(a->monitors[0], b->monitors[0]) == 0);
}

bool shale_placement_has_line(const struct shale_server *server, const char *workspace) {
	for (size_t i = 0; i < server->line_count; i++) {
		if (strcmp(server->lines[i].workspace, workspace) == 0) {
			return true;
		}
	}
	return false;
}

void shale_placement_set_lines(struct shale_server *server, const struct shale_subspace_line *lines,
			       size_t count) {
	static const char *const names[] = {"1", "2", "3", "4", "5", "6", "7", "8", "9", "0"};
	size_t old_count = server->line_count;
	struct shale_subspace_line *old = server->lines;
	server->line_count = count > 0 ? count : sizeof(names) / sizeof(names[0]);
	server->lines = shale_xcalloc(server->line_count, sizeof(*lines));
	for (size_t i = 0; i < server->line_count; i++) {
		struct shale_subspace_line *line = &server->lines[i];
		if (count > 0) {
			*line = lines[i];
		} else {
			snprintf(line->workspace, sizeof(line->workspace), "%s", names[i]);
			snprintf(line->monitors[0], sizeof(line->monitors[0]), "any");
		}
		line->key = 0;
		for (size_t k = 0; k < old_count && line->key == 0; k++) {
			line->key = shale_subspace_line_same(line, &old[k]) ? old[k].key : 0;
		}
		if (line->key == 0) {
			line->key = ++server->next_line_key;
		}
	}
	free(old);
}

void shale_placement_init(struct shale_server *server) {
	shale_model_init(&server->model);
	wl_list_init(&server->known_monitors);
	wl_list_init(&server->subspaces);
	server->nowhere = server->mon = make_monitor(server, "");
	/* A window that waits there needs a size. */
	server->nowhere->rectangle = (struct wlr_box){0, 0, 1920, 1080};
	shale_placement_set_lines(server, NULL, 0);
	shale_placement_update(server);
}

void shale_placement_finish(struct shale_server *server) {
	shale_tree_finish(server);
	free((void *)server->windows);
	server->windows = NULL;
	server->window_count = 0;
	struct shale_subspace *d, *next_subspace;
	wl_list_for_each_safe(d, next_subspace, &server->subspaces, line) {
		wl_list_remove(&d->line);
		free(d);
	}
	struct shale_monitor *m, *next;
	wl_list_for_each_safe(m, next, &server->known_monitors, known) {
		wl_list_remove(&m->known);
		free(m);
	}
	server->nowhere = server->mon = server->mon_head = server->mon_tail = NULL;
	free(server->lines);
	server->lines = NULL;
	server->line_count = 0;
	shale_model_finish(&server->model);
}

static struct shale_box to_core(struct wlr_box box) {
	return (struct shale_box){box.x, box.y, box.width > 0 ? box.width : 1,
				  box.height > 0 ? box.height : 1};
}

/* The panel of a laptop has one of these ports. */
static bool is_external(const char *port) {
	static const char *const panels[] = {"eDP", "LVDS", "DSI"};
	for (size_t i = 0; i < sizeof(panels) / sizeof(panels[0]); i++) {
		if (strncmp(port, panels[i], strlen(panels[i])) == 0) {
			return false;
		}
	}
	return true;
}

static struct wlr_box from_core(struct shale_box box) {
	return (struct wlr_box){box.x, box.y, box.width, box.height};
}

/* What panels, and a display that does not show its edges, leave free. */
static struct shale_box free_area(struct shale_monitor *m) {
	struct wlr_box area = m->usable_rectangle;
	if (wlr_box_empty(&area)) {
		area = shale_monitor_content_rect(m);
	}
	bool inside = wlr_box_intersection(&area, &area, &m->rectangle);
	return to_core(inside ? area : m->rectangle);
}

/* The place, the size and the part that panels leave free. */
static shale_id connect_monitor(struct shale_server *server, struct shale_monitor *m) {
	struct shale_display display = {.identity = m->identity,
					.port = m->connector[0] != '\0' ? m->connector : "none",
					.box = to_core(m->rectangle),
					.area = free_area(m),
					.external = is_external(m->connector)};
	return shale_core_monitor_connect(&server->model, display);
}

struct shale_monitor *shale_placement_monitor(struct shale_server *server, shale_id core_monitor) {
	if (core_monitor == 0) {
		return NULL;
	}
	struct shale_monitor *m;
	wl_list_for_each(m, &server->known_monitors, known) {
		if (m->core_monitor == core_monitor) {
			return m;
		}
	}
	return NULL;
}

/* After a console switch the monitor of core is still connected. The same display can come back on
 * another port, and must not count as a second one. */
static void end_suspension(struct shale_server *server, const struct shale_monitor *seen) {
	struct shale_monitor *m, *same = NULL;
	wl_list_for_each(m, &server->known_monitors, known) {
		if (!m->session_suspended || strcmp(m->identity, seen->identity) != 0) {
			continue;
		}
		if (strcmp(m->connector, seen->connector) == 0) {
			return;
		}
		same = m;
	}
	if (same != NULL) {
		shale_core_monitor_disconnect(&server->model, same->core_monitor);
	}
}

static void tell_windows(struct shale_server *server);

struct shale_monitor *shale_placement_connect(struct shale_server *server,
					      struct shale_monitor *seen) {
	tell_windows(server); /* the monitor can come back at another place */
	end_suspension(server, seen);
	shale_id core_monitor = connect_monitor(server, seen);
	struct shale_monitor *m = shale_placement_monitor(server, core_monitor);
	if (m == NULL) {
		m = make_monitor(server, seen->connector);
		m->core_monitor = core_monitor;
	}
	return m;
}

/* The monitor of a name in the config: a name from monitor(), a port or an identity. One that is
 * here comes first, because a port can have had another monitor. */
static struct shale_monitor *monitor_named(struct shale_server *server, const char *name) {
	struct shale_monitor *m, *best = NULL;
	int best_rank = 0;
	wl_list_for_each(m, &server->known_monitors, known) {
		if (m->core_monitor == 0 || !shale_monitor_matches_name(m, name)) {
			continue;
		}
		int rank = 1 + 2 * shale_monitor_live(m) + (strcmp(m->name, name) == 0);
		if (rank > best_rank) {
			best = m;
			best_rank = rank;
		}
	}
	return best;
}

static void name_monitor(struct shale_server *server, const char *name,
			 char out[MONITOR_NAME_SIZE]) {
	const struct shale_monitor *m = monitor_named(server, name);
	if (m != NULL) {
		snprintf(out, MONITOR_NAME_SIZE, "s%u", m->id);
	} else {
		snprintf(out, MONITOR_NAME_SIZE, "%s", strcmp(name, "any") == 0 ? "any" : "-");
	}
}

static bool configure(struct shale_server *server) {
	struct shale_core_subspace_rule *rules = shale_xcalloc(server->line_count, sizeof(*rules));
	struct line *lines = shale_xcalloc(server->line_count, sizeof(*lines));
	for (size_t i = 0; i < server->line_count; i++) {
		const struct shale_subspace_line *line = &server->lines[i];
		snprintf(lines[i].key, sizeof(lines[i].key), "%u", line->key);
		rules[i].key = lines[i].key;
		rules[i].workspace = line->workspace;
		rules[i].each_external = line->each_external;
		for (int k = 0; k < SHALE_PREFERENCES_MAX && line->monitors[k][0] != '\0'; k++) {
			name_monitor(server, line->monitors[k], lines[i].monitors[k]);
			rules[i].preferences[k] = lines[i].monitors[k];
		}
	}
	bool done = shale_model_configure(&server->model, rules, (uint32_t)server->line_count);
	free(lines);
	free(rules);
	return done;
}

/* Windows. Core needs them to give an empty subspace no space. */
typedef void (*window_fn)(struct shale_server *server, struct shale_toplevel *toplevel,
			  const struct shale_subspace *d, void *data);

static void for_each_window(struct shale_server *server, window_fn fn, void *data) {
	struct shale_subspace *d;
	wl_list_for_each(d, &server->subspaces, line) {
		for (struct shale_node *n = shale_first_extrema(d->root); n != NULL;
		     n = shale_next_leaf(n, d->root)) {
			if (n->client != NULL) {
				fn(server, n->client, d, data);
			}
		}
	}
	struct shale_floating_entry *entry;
	wl_list_for_each(entry, &server->floating.entries, link) {
		if (entry->toplevel->node != NULL && entry->subspace != NULL) {
			fn(server, entry->toplevel, entry->subspace, data);
		}
	}
}

static bool same_centre(const struct wlr_box *a, const struct wlr_box *b) {
	return abs((2 * a->x + a->width) - (2 * b->x + b->width)) <= 2 &&
	       abs((2 * a->y + a->height) - (2 * b->y + b->height)) <= 2;
}

/* A pseudo-tiled window that never floated has the size that it would float with. */
static void tell_own_size(struct shale_server *server, struct shale_toplevel *toplevel) {
	const struct shale_window *window =
	    shale_window_find(&server->model, toplevel->core_window);
	if (toplevel->state == NODE_PSEUDO_TILED && window != NULL && window->box.width == 0) {
		struct wlr_box box =
		    default_floating_box(server, toplevel, shale_toplevel_subspace(toplevel));
		shale_window_set_box(&server->model, window->id, to_core(box));
	}
}

static const struct shale_core_monitor *monitor_of(struct shale_toplevel *toplevel) {
	struct shale_model *model = &toplevel->server->model;
	return shale_core_monitor_find(
	    model, model->now.windows[shale_id_row(toplevel->core_window)].monitor);
}

void shale_placement_note(struct shale_toplevel *toplevel, struct wlr_box box) {
	const struct shale_core_monitor *monitor = monitor_of(toplevel);
	toplevel->floating_entry->placed = box;
	toplevel->floating_entry->waits = false;
	if (monitor != NULL) {
		toplevel->floating_entry->placed_on = from_core(monitor->box);
	}
}

/* The user or the client gave the window another box. On a monitor of another size core has scaled
 * the box: a window that only takes another size there, as a terminal at another scale, keeps the
 * box from home, also when it waits for its monitor after that. Core takes no box while the monitor
 * is away, and that can come back at another place: the box moves along with it. */
static void tell_box(struct shale_server *server, struct shale_toplevel *toplevel,
		     const struct shale_subspace *d) {
	struct shale_floating_entry *entry = toplevel->floating_entry;
	const struct shale_window *window =
	    shale_window_find(&server->model, toplevel->core_window);
	const struct wlr_box *box = &toplevel->node->rectangle;
	if (entry == NULL || toplevel->state != NODE_FLOATING || toplevel->maximized) {
		return;
	}
	const struct shale_core_monitor *monitor = monitor_of(toplevel);
	entry->waits |= monitor == NULL;
	bool scaled = window->box_monitor_width != 0 &&
		      (window->box_monitor_width != entry->placed_on.width ||
		       window->box_monitor_height != entry->placed_on.height);
	if (wlr_box_equal(box, &entry->placed) ||
	    (scaled && !wlr_box_empty(&entry->placed) && same_centre(box, &entry->placed))) {
		return;
	}
	if (monitor == NULL) {
		if (wlr_box_empty(&entry->placed_on)) {
			entry->placed_on = d->monitor->rectangle;
		}
		return;
	}
	struct wlr_box told = *box;
	if (entry->waits) {
		told.x += monitor->box.x - entry->placed_on.x;
		told.y += monitor->box.y - entry->placed_on.y;
	}
	if (shale_window_set_box(&server->model, toplevel->core_window, to_core(told))) {
		shale_placement_note(toplevel, *box);
	}
}

struct shale_toplevel *shale_placement_window(const struct shale_server *server, shale_id id) {
	return shale_window_find(&server->model, id) != NULL &&
		       shale_id_row(id) < server->window_count
		   ? server->windows[shale_id_row(id)]
		   : NULL;
}

struct wlr_box shale_placement_node_box(const struct shale_server *server, shale_id node) {
	return from_core(server->model.now.nodes[shale_id_row(node)].box);
}

static const struct shale_window *open_window(struct shale_toplevel *toplevel,
					      struct shale_opening opening) {
	struct shale_server *server = toplevel->server;
	opening.hidden = (toplevel->flags & NODE_FLAG_HIDDEN) != 0;
	/* map.c gives it the focus. While no monitor is here it cannot: core does it then. */
	opening.leaves_focus = server->model.now.focus_monitor != 0;
	toplevel->core_window = shale_window_open(&server->model, opening);
	uint32_t row = shale_id_row(toplevel->core_window);
	if (toplevel->core_window == 0) {
		return NULL;
	}
	if (row >= server->window_count) {
		uint32_t count = server->model.windows.capacity;
		server->windows = (struct shale_toplevel **)shale_xrealloc(
		    (void *)server->windows, count * sizeof(*server->windows));
		memset((void *)(server->windows + server->window_count), 0,
		       (count - server->window_count) * sizeof(*server->windows));
		server->window_count = count;
	}
	server->windows[row] = toplevel;
	return shale_window_find(&server->model, toplevel->core_window);
}

bool shale_placement_open_window(struct shale_toplevel *toplevel, struct shale_subspace *d) {
	struct shale_model *model = &toplevel->server->model;
	const struct shale_window *window;
	if (toplevel->core_window != 0) { /* from the scratchpad */
		shale_window_set_mode(model, toplevel->core_window, SHALE_WINDOW_TILED);
		shale_window_move_to_subspace(model, toplevel->core_window, d->core_subspace);
		window = shale_window_find(model, toplevel->core_window);
	} else {
		window =
		    open_window(toplevel, (struct shale_opening){.subspace = d->core_subspace});
	}
	return window != NULL && window->mode == SHALE_WINDOW_TILED;
}

void shale_placement_close_window(struct shale_toplevel *toplevel) {
	if (shale_placement_window(toplevel->server, toplevel->core_window) == toplevel) {
		toplevel->server->windows[shale_id_row(toplevel->core_window)] = NULL;
		shale_window_close(&toplevel->server->model, toplevel->core_window);
	}
	toplevel->core_window = 0;
}

void shale_placement_tell_parent(struct shale_toplevel *toplevel) {
	const struct shale_toplevel *parent = shale_toplevel_parent(toplevel);
	shale_window_set_parent(&toplevel->server->model, toplevel->core_window,
				parent != NULL ? parent->core_window : 0);
}

bool shale_placement_is_scratch(const struct shale_toplevel *toplevel) {
	const struct shale_window *window =
	    shale_window_find(&toplevel->server->model, toplevel->core_window);
	return window != NULL && window->mode == SHALE_WINDOW_SCRATCH;
}

bool shale_placement_is_visible(const struct shale_toplevel *toplevel) {
	return toplevel->core_window != 0 &&
	       toplevel->server->model.now.windows[shale_id_row(toplevel->core_window)].visible;
}

void shale_placement_make_scratch(struct shale_toplevel *toplevel) {
	if (toplevel->core_window == 0) {
		open_window(toplevel, (struct shale_opening){.mode = SHALE_WINDOW_SCRATCH});
	} else {
		shale_window_set_mode(&toplevel->server->model, toplevel->core_window,
				      SHALE_WINDOW_SCRATCH);
	}
	shale_placement_tell_parent(toplevel);
}

/* It pauses while the window is fullscreen. */
static bool is_sticky(const struct shale_toplevel *toplevel) {
	return (toplevel->flags & NODE_FLAG_STICKY) && toplevel->state == NODE_FLOATING;
}

static void tell_window(struct shale_server *server, struct shale_toplevel *toplevel,
			const struct shale_subspace *d, void *data) {
	(void)data;
	struct shale_model *model = &server->model;
	bool floats = toplevel->state == NODE_FLOATING ||
		      (toplevel->state == NODE_FULLSCREEN && !toplevel->fullscreen_from_tiled);
	enum shale_window_mode mode = floats ? SHALE_WINDOW_FLOATING
				      : toplevel->state == NODE_PSEUDO_TILED
					  ? SHALE_WINDOW_PSEUDO_TILED
					  : SHALE_WINDOW_TILED;
	struct shale_floating_entry *entry = toplevel->floating_entry;
	bool sticky = entry != NULL && is_sticky(toplevel);
	const struct shale_window *window = shale_window_find(model, toplevel->core_window);
	if (window == NULL) {
		window = open_window(
		    toplevel, (struct shale_opening){.subspace = d->core_subspace, .mode = mode});
	}
	if (window == NULL) {
		return; /* the tables are full */
	}
	/* First the subspace: there it gets its cell. */
	shale_placement_tell_parent(toplevel);
	shale_window_set_sticky(model, window->id, sticky);
	if (entry != NULL && !sticky) {
		entry->visits = 0;
	}
	if (window->subspace != d->core_subspace &&
	    !(sticky && entry->visits == d->core_subspace)) {
		shale_window_move_to_subspace(model, window->id, d->core_subspace);
	}
	if (window->mode != mode) {
		shale_window_set_mode(model, window->id, mode);
	}
	shale_window_set_fullscreen(model, window->id, toplevel->state == NODE_FULLSCREEN);
	shale_window_set_hidden(model, window->id, (toplevel->flags & NODE_FLAG_HIDDEN) != 0);
	tell_box(server, toplevel, d);
	tell_own_size(server, toplevel);
}

static void tell_windows(struct shale_server *server) {
	for_each_window(server, tell_window, NULL);
}

static struct shale_subspace *subspace_of(struct shale_server *server, shale_id core_subspace) {
	struct shale_subspace *d;
	wl_list_for_each(d, &server->subspaces, line) {
		if (d->core_subspace == core_subspace) {
			return d;
		}
	}
	return NULL;
}

struct shale_monitor *shale_placement_last_monitor(struct shale_server *server) {
	return shale_placement_monitor(server, shale_core_monitor_find_last(&server->model));
}

struct shale_subspace *shale_placement_last_subspace(struct shale_server *server) {
	const struct shale_subspace *focused = shale_focused_subspace(server);
	return subspace_of(
	    server, shale_core_subspace_find_last(&server->model,
						  focused != NULL ? focused->core_subspace : 0));
}

/* The monitor that it goes back to, also while that is away. NULL: it has none so far. */
static struct shale_monitor *home_of(struct shale_server *server,
				     const struct shale_core_subspace *core_subspace) {
	if (core_subspace->own_monitor != 0) {
		return shale_placement_monitor(server, core_subspace->own_monitor);
	}
	if (shale_core_subspace_is_any(core_subspace)) {
		return shale_placement_monitor(server, core_subspace->last_monitor);
	}
	unsigned int id = 0;
	struct shale_monitor *m;
	wl_list_for_each(m, &server->known_monitors, known) {
		if (sscanf(core_subspace->preferences[0], "s%u", &id) == 1 && m->id == id) {
			return m;
		}
	}
	return NULL;
}

/* A window of a subspace that core has no more. Core has it in another one, which is new, or has a
 * place already. */
static void give_window(struct shale_server *server, struct shale_toplevel *toplevel,
			const struct shale_subspace *d, void *data) {
	(void)data;
	const struct shale_window *window =
	    shale_window_find(&server->model, toplevel->core_window);
	struct shale_floating_entry *entry = toplevel->floating_entry;
	if (shale_core_subspace_find(&server->model, d->core_subspace) != NULL || window == NULL ||
	    (entry != NULL && entry->visits != 0)) {
		return;
	}
	struct shale_subspace *heir = subspace_of(server, window->subspace);
	if (heir->monitor == NULL) {
		/* It starts where they are, and apply() moves it. */
		heir->monitor = d->monitor;
		heir->drawn = d->drawn;
	}
	d->monitor->rearranged = heir->monitor->rearranged = true;
	if (entry != NULL) {
		entry->subspace = heir;
		shale_events_mark_window(toplevel);
	}
}

/* One live subspace for each one of core, in the order of the config. */
static void copy_subspaces(struct shale_server *server, struct wl_list *dropped) {
	struct shale_subspace *d, *next;
	bool given = false;
	shale_for_each(struct shale_core_subspace, core_subspace, &server->model.subspaces) {
		d = subspace_of(server, core_subspace->id);
		if (d == NULL) {
			d = shale_xcalloc(1, sizeof(*d));
			d->id = ++server->next_subspace_id;
			d->core_subspace = core_subspace->id;
			wl_list_init(&d->line);
		}
		const struct shale_workspace *workspace =
		    shale_workspace_find(&server->model, core_subspace->workspace);
		snprintf(d->name, sizeof(d->name), "%s", workspace->name);
		d->order = core_subspace->order;
		wl_list_remove(&d->line);
		struct shale_subspace *other;
		struct wl_list *place = &server->subspaces;
		wl_list_for_each_reverse(other, &server->subspaces, line) {
			if (other->order <= d->order) {
				place = &other->line;
				break;
			}
		}
		wl_list_insert(place, &d->line);
	}
	for_each_window(server, give_window, NULL);
	shale_tree_sync(server);
	wl_list_for_each_safe(d, next, &server->subspaces, line) {
		if (shale_core_subspace_find(&server->model, d->core_subspace) == NULL) {
			wl_list_remove(&d->line);
			wl_list_insert(dropped, &d->line);
			given = true;
		}
	}
	if (given) {
		wl_list_for_each(d, &server->subspaces, line) {
			shale_subspace_set_visible(server, d, d->drawn);
		}
	}
}

/* What can have changed since the last call and has no call of its own. */
static void tell_state(struct shale_server *server) {
	/* Not the top-left one: after a replug that can be another one, and the windows would move.
	 */
	const struct shale_monitor *primary = shale_listed_primary(server);
	shale_core_monitor_set_primary(&server->model, primary != NULL ? primary->core_monitor : 0);
	tell_windows(server);
}

static const struct shale_core_subspace_place *place_of(const struct shale_server *server,
							const struct shale_subspace *d) {
	return &server->model.now.subspaces[shale_id_row(d->core_subspace)];
}

static bool all_away(const struct shale_server *server) {
	return server->model.now.focus_monitor == 0;
}

/* No window is visible for the stream then. */
static void mark_all_away(struct shale_server *server) {
	if (all_away(server) != server->all_away) {
		server->all_away = all_away(server);
		shale_events_mark_windows(server);
	}
}

static struct shale_monitor *monitor_for(struct shale_server *server,
					 const struct shale_subspace *d) {
	struct shale_monitor *m = shale_placement_monitor(server, place_of(server, d)->monitor);
	if (m != NULL) {
		return m;
	}
	/* While all monitors are away it stays where it was. A parked one waits at home. */
	if (all_away(server) && d->monitor != NULL) {
		return d->monitor;
	}
	return d->home != NULL ? d->home : server->nowhere;
}

struct wlr_box shale_placement_box(const struct shale_toplevel *toplevel) {
	struct shale_model *model = &toplevel->server->model;
	if (shale_window_find(model, toplevel->core_window) == NULL) {
		return toplevel->node->rectangle;
	}
	return from_core(model->now.windows[shale_id_row(toplevel->core_window)].box);
}

/* The subspace that its monitor shows. Side by side with a guest, the one from the same home. */
static struct shale_subspace *shown_instead_of(struct shale_server *server,
					       const struct shale_subspace *own) {
	for (struct shale_subspace *d = own->monitor->subspace_head; d != NULL; d = d->next) {
		if (d->home == own->home && place_of(server, d)->visible) {
			return d;
		}
	}
	return own->monitor->subspace;
}

/* A sticky window is in the subspace that its monitor shows. */
static void place_sticky(struct shale_server *server, struct shale_toplevel *toplevel,
			 const struct shale_subspace *d, void *data) {
	(void)data;
	struct shale_floating_entry *entry = toplevel->floating_entry;
	const struct shale_window *window =
	    shale_window_find(&server->model, toplevel->core_window);
	if (entry == NULL || window == NULL || !window->sticky) {
		return;
	}
	struct shale_subspace *dest = subspace_of(server, window->subspace);
	entry->visits = 0;
	if (dest != NULL && !place_of(server, dest)->visible && shale_monitor_live(dest->monitor) &&
	    dest->monitor->subspace != NULL) {
		dest = shown_instead_of(server, dest);
		entry->visits = dest->core_subspace;
	}
	if (dest == NULL || dest == d) {
		return;
	}
	entry->subspace = dest;
	shale_events_mark_window(toplevel);
	shale_toplevel_set_visible(toplevel, shale_node_drawn(dest, toplevel->node));
	shale_scene_restack(server);
}

/* The window takes the box that core gives it. */
static void place_box(struct shale_server *server, struct shale_toplevel *toplevel,
		      const struct shale_subspace *d, void *data) {
	(void)data;
	struct shale_floating_entry *entry = toplevel->floating_entry;
	if (entry == NULL || shale_window_find(&server->model, toplevel->core_window) == NULL ||
	    server->model.now.windows[shale_id_row(toplevel->core_window)].monitor == 0 ||
	    d->monitor == NULL || wlr_box_empty(&d->monitor->rectangle)) {
		return; /* without a monitor, or before it has a size, a window waits where it is */
	}
	struct wlr_box box = shale_placement_box(toplevel);
	struct wlr_box content = shale_monitor_content_rect(d->monitor);
	if (!wlr_box_equal(&content, &d->monitor->rectangle)) {
		/* The display does not show its edges. */
		const struct wlr_box *usable = &d->monitor->usable_rectangle;
		box = fit_box_to_bounds(box, wlr_box_empty(usable) ? content : *usable);
	}
	const struct wlr_box *now = &toplevel->node->rectangle;
	bool moved = !wlr_box_equal(&box, &entry->placed);
	bool resized = !wlr_box_equal(now, &entry->placed) && same_centre(now, &entry->placed);
	if (toplevel->state != NODE_FULLSCREEN) {
		shale_placement_note(toplevel, box);
	}
	if (moved && resized && toplevel->state == NODE_FLOATING && !toplevel->maximized) {
		/* The client chose this size while it was a guest: it keeps it. */
		box = (struct wlr_box){box.x + (box.width - now->width) / 2,
				       box.y + (box.height - now->height) / 2, now->width,
				       now->height};
	}
	if (toplevel->state == NODE_FULLSCREEN) {
		box = shale_subspace_full_rect(entry->subspace);
		moved = !wlr_box_equal(&box, &toplevel->node->rectangle);
	} else if (toplevel->maximized) {
		shale_toplevel_update_window_state(toplevel);
		return;
	}
	if (!moved) {
		return;
	}
	toplevel->node->rectangle = box;
	shale_events_mark_window(toplevel);
	if (toplevel->scene_tree != NULL) {
		shale_toplevel_apply_outer_box(toplevel, box);
		shale_border_update(toplevel, shale_toplevel_is_focused(server, toplevel));
	}
}

void shale_placement_tell(struct shale_toplevel *toplevel) {
	shale_placement_tell_on(toplevel, shale_toplevel_subspace(toplevel));
}

void shale_placement_tell_on(struct shale_toplevel *toplevel, struct shale_subspace *d) {
	if (d != NULL && d->core_subspace != 0) {
		tell_window(toplevel->server, toplevel, d, NULL);
	}
}

void shale_placement_place(struct shale_toplevel *toplevel) {
	shale_placement_tell(toplevel);
	struct shale_subspace *d = shale_toplevel_subspace(toplevel);
	if (d != NULL) {
		place_sticky(toplevel->server, toplevel, d, NULL);
		place_box(toplevel->server, toplevel, shale_toplevel_subspace(toplevel), NULL);
	}
}

struct wlr_box shale_placement_fit(struct shale_toplevel *toplevel, struct wlr_box cell) {
	const struct shale_window *window =
	    shale_window_find(&toplevel->server->model, toplevel->core_window);
	if (window == NULL || window->box.width == 0) {
		return cell;
	}
	struct wlr_box own = {.width = window->box.width, .height = window->box.height};
	return box_center_in(fit_box_to_bounds(own, cell), cell);
}

void shale_placement_move_monitor(struct shale_server *server, struct shale_monitor *m,
				  struct wlr_box rect) {
	bool known = m->core_monitor != 0 && !wl_list_empty(&server->subspaces);
	if (known) {
		tell_windows(server); /* while the boxes are those of the old place */
	}
	m->rectangle = rect;
	if (known && shale_monitor_live(m)) {
		connect_monitor(server, m);
		for_each_window(server, place_box, NULL);
	}
}

static void append(struct shale_monitor *m, struct shale_subspace *d) {
	d->prev = m->subspace_tail;
	d->next = NULL;
	if (m->subspace_tail != NULL) {
		m->subspace_tail->next = d;
	} else {
		m->subspace_head = d;
	}
	m->subspace_tail = d;
}

/* The subspaces of each monitor: first its own ones, then the guests. */
static void fill_monitors(struct shale_server *server) {
	struct shale_monitor *m;
	wl_list_for_each(m, &server->known_monitors, known) {
		m->subspace_head = m->subspace_tail = NULL;
	}
	struct shale_subspace *d;
	wl_list_for_each(d, &server->subspaces, line) {
		d->home =
		    home_of(server, shale_core_subspace_find(&server->model, d->core_subspace));
		d->came_from = d->monitor;
		d->monitor = monitor_for(server, d);
		assert(d->monitor != NULL);
		if (d->monitor == d->home) {
			append(d->monitor, d);
		}
	}
	wl_list_for_each(d, &server->subspaces, line) {
		if (d->monitor != d->home) {
			append(d->monitor, d);
		}
	}
	/* One that is away and has nothing leaves the list, but keeps its id and its settings. */
	wl_list_for_each(m, &server->known_monitors, known) {
		bool wanted = m->subspace_head != NULL || shale_monitor_live(m);
		if (wanted != m->listed) {
			shale_monitor_set_listed(server, m, wanted);
		}
	}
}

static bool is_visible(const struct shale_server *server, const struct shale_subspace *d) {
	return place_of(server, d)->visible || (all_away(server) && d->monitor->subspace == d);
}

/* Where a new window goes: the same subspace as before, else one with a window. */
static void choose_subspace(struct shale_server *server, struct shale_monitor *m) {
	struct shale_subspace *was = m->subspace, *best = NULL;
	bool waits = !shale_monitor_live(m), best_used = false;
	m->subspace = NULL;
	if (m == server->nowhere && !all_away(server)) {
		return;
	}
	for (struct shale_subspace *d = m->subspace_head; d != NULL; d = d->next) {
		const struct shale_core_subspace_place *place = place_of(server, d);
		if (d == was && (waits || place->visible)) {
			m->subspace = was;
			return;
		}
		if ((waits || place->visible) &&
		    (best == NULL || (place->takes_space && !best_used))) {
			best = d;
			best_used = place->takes_space;
		}
	}
	m->subspace = best;
}

/* Its client and the bars see the monitor and the area of a window. */
static void mark_window(struct shale_server *server, struct shale_toplevel *toplevel,
			const struct shale_subspace *d, void *data) {
	(void)server;
	if (d == data) {
		shale_events_mark_window(toplevel);
	}
}

/* Side by side with another subspace it has a part of the monitor, else all of it. */
static void set_area(struct shale_server *server, struct shale_subspace *d) {
	struct wlr_box area = {0};
	assert(d->monitor != NULL);
	if (d->monitor->shares) {
		area = from_core(place_of(server, d)->area);
	}
	if (memcmp(&area, &d->area, sizeof(area)) != 0) {
		d->area = area;
		for_each_window(server, mark_window, d);
	}
}

static void show_subspaces(struct shale_server *server) {
	struct shale_monitor *m;
	wl_list_for_each(m, &server->known_monitors, known) {
		m->shares = false;
		choose_subspace(server, m);
	}
	for_each_window(server, place_sticky, NULL); /* first: it does not fade out and in */
	struct shale_subspace *d;
	wl_list_for_each(d, &server->subspaces, line) {
		d->beside = d->monitor->subspace != d && place_of(server, d)->visible;
		d->monitor->shares |= d->beside;
	}
	for (int visible = 0; visible < 2; visible++) {
		wl_list_for_each(d, &server->subspaces, line) {
			bool moved = d->came_from != d->monitor;
			set_area(server, d);
			if (is_visible(server, d) == visible && (moved || d->drawn != visible)) {
				d->drawn = visible;
				d->monitor->rearranged = true;
				shale_subspace_set_visible(server, d, visible);
			}
		}
	}
}

/* The one step that writes which subspace a monitor has and shows. */
static void apply(struct shale_server *server) {
	shale_events_mark(server,
			  SHALE_EVENTS_MONITORS | SHALE_EVENTS_SUBSPACES | SHALE_EVENTS_WORKSPACES);
	fill_monitors(server);
	struct shale_subspace *d;
	wl_list_for_each(d, &server->subspaces, line) {
		if (d->came_from != NULL && d->came_from != d->monitor) {
			d->came_from->rearranged = true;
			for_each_window(server, mark_window, d);
		}
	}
	mark_all_away(server);
	show_subspaces(server);
	for_each_window(server, place_box, NULL);
	struct shale_monitor *m;
	wl_list_for_each(m, &server->known_monitors, known) {
		if (m->rearranged || m->shares) {
			shale_tree_relayout_monitor(server, m);
		}
		m->rearranged = false;
	}
}

/* At least one monitor shows a workspace. */
static void open_first(struct shale_server *server) {
	const struct shale_model *model = &server->model;
	shale_for_each(struct shale_core_monitor, core_monitor, &model->monitors) {
		if (model->now.monitors[shale_id_row(core_monitor->id)].workspace != 0) {
			return;
		}
	}
	shale_workspace_fill_blank(&server->model);
}

void shale_placement_update(struct shale_server *server) {
	struct shale_monitor *m;
	wl_list_for_each(m, &server->known_monitors, known) {
		char name[MONITOR_NAME_SIZE];
		snprintf(name, sizeof(name), "s%u", m->id);
		const struct shale_core_monitor *core_monitor =
		    shale_core_monitor_find(&server->model, m->core_monitor);
		if (core_monitor != NULL && strcmp(core_monitor->name, name) != 0) {
			shale_core_monitor_set_name(&server->model, m->core_monitor, name);
		}
	}
	/* The windows of a dropped subspace go to another one. */
	tell_windows(server);
	if (!configure(server)) {
		shale_log_error("placement: core refused the workspaces");
		return;
	}
	struct wl_list dropped;
	wl_list_init(&dropped);
	copy_subspaces(server, &dropped);
	tell_state(server);
	open_first(server);
	apply(server);
	struct shale_subspace *d, *next;
	wl_list_for_each_safe(d, next, &dropped, line) {
		wl_list_remove(&d->line);
		free(d);
	}
}

void shale_placement_disconnect(struct shale_server *server, struct shale_monitor *m) {
	tell_state(server);
	m->output = NULL;
	shale_core_monitor_disconnect(&server->model, m->core_monitor);
	shale_placement_update(server);
}

static void apply_shown(struct shale_server *server) {
	apply(server);
	shale_protocols_update_idle(server);
	shale_pointer_rebase(server); /* another window is below it */
}

void shale_placement_focus_subspace(struct shale_server *server, struct shale_subspace *d) {
	bool shown = shale_subspace_shown(d);
	if (!shown) {
		tell_state(server);
	}
	if (d == &d->monitor->blank) {
		shale_core_monitor_focus(&server->model, d->monitor->core_monitor);
	} else {
		shale_core_subspace_focus(&server->model, d->core_subspace);
	}
	if (!shown) {
		apply_shown(server);
	}
	shale_focus_sync(server);
}

void shale_placement_focus_window(struct shale_toplevel *toplevel) {
	struct shale_server *server = toplevel->server;
	const struct shale_subspace *d = shale_toplevel_subspace(toplevel);
	bool shown = d == NULL || shale_subspace_shown(d);
	if (!shown) {
		tell_state(server);
	}
	shale_window_focus(&server->model, toplevel->core_window);
	if (toplevel->node != NULL && toplevel->floating_entry == NULL) {
		toplevel->node->subspace->focus = toplevel->node; /* as in core */
	}
	if (!shown) {
		apply_shown(server);
	}
	shale_focus_sync(server);
}

static shale_id workspace_named(const struct shale_server *server, const char *name) {
	shale_for_each(struct shale_workspace, workspace, &server->model.workspaces) {
		if (strcmp(workspace->name, name) == 0) {
			return workspace->id;
		}
	}
	return 0;
}

bool shale_placement_show_workspace(struct shale_server *server, const char *name) {
	shale_id workspace = workspace_named(server, name);
	if (workspace == 0) {
		return false;
	}
	tell_state(server);
	shale_workspace_show(&server->model, workspace);
	apply(server);
	return true;
}

struct shale_subspace *shale_placement_find(struct shale_server *server, const char *name) {
	shale_id workspace = workspace_named(server, name);
	shale_id core_monitor = server->mon != NULL ? server->mon->core_monitor : 0;
	return workspace == 0
		   ? NULL
		   : subspace_of(server,
				 shale_core_subspace_find_for(&server->model, &server->model.now,
							      workspace, core_monitor));
}

bool shale_placement_is_unopened(const struct shale_server *server,
				 const struct shale_subspace *d) {
	const struct shale_core_subspace *core_subspace =
	    shale_core_subspace_find(&server->model, d->core_subspace);
	return core_subspace != NULL && shale_core_subspace_is_unopened(core_subspace);
}

void shale_placement_open(struct shale_server *server, struct shale_subspace *d) {
	if (d != NULL && !all_away(server) && shale_placement_is_unopened(server, d)) {
		tell_state(server);
		shale_core_subspace_open(&server->model, d->core_subspace);
		apply(server);
	}
}

struct shale_subspace *shale_placement_open_blank(struct shale_server *server,
						  struct shale_monitor *m) {
	if (m == NULL || m->subspace != NULL) {
		return m != NULL ? m->subspace : NULL;
	}
	tell_state(server);
	const struct shale_arrangement *now = &server->model.now;
	shale_id window = now->focus, monitor = now->focus_monitor;
	shale_core_monitor_focus(&server->model, m->core_monitor);
	shale_workspace_fill_blank(&server->model);
	/* On a monitor that a line names: one that nobody opened so far. */
	shale_id opened = now->focus_subspace;
	shale_core_subspace_open(&server->model, opened);
	if (now->focus_monitor != monitor) { /* the user stays where they are */
		shale_core_monitor_focus(&server->model, monitor);
	}
	if (now->focus != window) {
		shale_window_focus(&server->model, window);
	}
	apply(server);
	struct shale_subspace *d;
	wl_list_for_each(d, &server->subspaces, line) {
		/* No hidden workspace: the window joins one on another monitor. */
		if (m->subspace == NULL && d->core_subspace == opened) {
			return d;
		}
	}
	return m->subspace;
}

struct shale_subspace *shale_placement_target(struct shale_server *server,
					      struct shale_subspace *d) {
	bool blank = d != NULL && d->monitor != NULL && d == &d->monitor->blank;
	return blank ? shale_placement_open_blank(server, d->monitor) : d;
}

static double minimum_ratio(struct shale_server *server, struct shale_subspace *d,
			    const char *key) {
	double ratio = shale_config_get_double_for_subspace(server, d, key, 0.1);
	return ratio < 0 ? 0 : ratio > 0.5 ? 0.5 : ratio;
}

static void tell_settings(struct shale_server *server, struct shale_subspace *d) {
	const char *preselection = shale_config_get_for_subspace(server, d, "presel_feedback_mode");
	shale_core_subspace_set_settings(
	    &server->model, d->core_subspace,
	    (struct shale_core_subspace_settings){
		.min_width =
		    shale_config_get_int_for_subspace(server, d, "layout.min_window_width", 80),
		.min_height =
		    shale_config_get_int_for_subspace(server, d, "layout.min_window_height", 60),
		.min_width_ratio = minimum_ratio(server, d, "layout.min_window_width_ratio"),
		.min_height_ratio = minimum_ratio(server, d, "layout.min_window_height_ratio"),
		.preselect_covers = preselection != NULL && strcmp(preselection, "overlay") == 0});
}

void shale_placement_measure(struct shale_server *server, struct shale_monitor *m) {
	server->model.layout.split_ratio = shale_config_get_double(server, "split_ratio", 0.5);
	shale_core_monitor_set_area(&server->model, m->core_monitor, free_area(m));
	for (struct shale_subspace *d = m->subspace_head; d != NULL; d = d->next) {
		tell_settings(server, d);
	}
	for (struct shale_subspace *d = m->subspace_head; d != NULL; d = d->next) {
		set_area(server, d);
	}
}

struct shale_monitor *shale_placement_focused(struct shale_server *server) {
	return shale_placement_monitor(server, server->model.now.focus_monitor);
}

struct shale_subspace *shale_placement_focused_subspace(struct shale_server *server) {
	return subspace_of(server, server->model.now.focus_subspace);
}

uint32_t shale_subspace_workspace(const struct shale_server *server,
				  const struct shale_subspace *d) {
	const struct shale_core_subspace *core_subspace =
	    shale_core_subspace_find(&server->model, d->core_subspace);
	return core_subspace != NULL ? core_subspace->workspace : 0;
}

/* For shale_model_check: the copy is what core says. */
bool shale_placement_check(struct shale_server *server) {
	if (server->subspaces.next == NULL) {
		return true; /* a test without core */
	}
	struct shale_subspace *d;
	wl_list_for_each(d, &server->subspaces, line) {
		if (shale_core_subspace_find(&server->model, d->core_subspace) == NULL) {
			shale_log_error("model: subspace %u is not in core", d->id);
			return false;
		}
		if (d->monitor != monitor_for(server, d)) {
			shale_log_error("model: subspace %u is not on the monitor that core says",
					d->id);
			return false;
		}
		if (shale_monitor_live(d->monitor) &&
		    shale_subspace_shown(d) != place_of(server, d)->visible) {
			shale_log_error("model: subspace %u is shown, or not, against core", d->id);
			return false;
		}
	}
	return true;
}
