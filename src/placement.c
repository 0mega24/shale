// SPDX-License-Identifier: BSD-2-Clause
/* Core decides which section is on which screen (src/core/model.h). This file tells it about
 * screens, config lines and windows, and brings its answer to the monitors and desktops. */
#include <assert.h>
#include <stdlib.h>
#include <string.h>

#include "shale.h"

/* A screen has this name in core for good, whatever the user calls it. */
enum { SCREEN_NAME_SIZE = 16 };

struct line {
	char key[SCREEN_NAME_SIZE];
	char screens[SHALE_PREFERENCES_MAX][SCREEN_NAME_SIZE];
	int count;
};

void shale_placement_init(struct shale_server *server) {
	shale_model_init(&server->model);
	/* The tree of core has no use yet, so it must not float a window that has no room. */
	server->model.layout.min_width = server->model.layout.min_height = 0;
	server->model.layout.min_ratio = 0;
	wl_list_init(&server->known_monitors);
	wl_list_init(&server->sections);
}

void shale_placement_finish(struct shale_server *server) {
	struct shale_desktop *d, *next_desktop;
	wl_list_for_each_safe(d, next_desktop, &server->sections, line) {
		wl_list_remove(&d->line);
		free(d);
	}
	struct shale_monitor *m, *next;
	wl_list_for_each_safe(m, next, &server->known_monitors, known) {
		wl_list_remove(&m->known);
		free(m->desktop_list);
		free(m);
	}
	server->mon = server->mon_head = server->mon_tail = NULL;
	shale_model_finish(&server->model);
}

static bool is_away(const struct shale_monitor *m) {
	return m->screen != 0 && !shale_monitor_live(m);
}

static struct shale_box to_core(struct wlr_box box) {
	return (struct shale_box){box.x, box.y, box.width > 0 ? box.width : 1,
				  box.height > 0 ? box.height : 1};
}

/* The place, the size and the part that panels leave free. */
static shale_id connect_screen(struct shale_server *server, const struct shale_monitor *m) {
	struct shale_display display = {.identity = m->identity,
					.port = m->connector[0] != '\0' ? m->connector : "none",
					.box = to_core(m->rectangle)};
	struct wlr_box area = m->usable_rectangle;
	bool inside = wlr_box_intersection(&area, &area, &m->rectangle);
	display.area = inside ? to_core(area) : display.box;
	return shale_screen_connect(&server->model, display);
}

static struct shale_monitor *monitor_of(struct shale_server *server, shale_id screen) {
	if (screen == 0) {
		return NULL;
	}
	struct shale_monitor *m;
	wl_list_for_each(m, &server->known_monitors, known) {
		if (m->screen == screen) {
			return m;
		}
	}
	return NULL;
}

struct shale_monitor *shale_placement_monitor(struct shale_server *server, shale_id screen) {
	struct shale_monitor *m, *found = monitor_of(server, screen);
	wl_list_for_each(m, &server->known_monitors, known) {
		if (found == NULL && m->screen == 0) {
			found = m;
		}
	}
	return found;
}

/* After a console switch the screen of core is still connected. The same display can come back on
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
		shale_screen_disconnect(&server->model, same->screen);
	}
}

shale_id shale_placement_connect(struct shale_server *server, const struct shale_monitor *seen) {
	end_suspension(server, seen);
	return connect_screen(server, seen);
}

static struct shale_monitor *monitor_with_role(struct shale_server *server, const char *role) {
	struct shale_monitor *m;
	wl_list_for_each(m, &server->known_monitors, known) {
		if (role[0] != '\0' && strcmp(m->role, role) == 0) {
			return m;
		}
	}
	return NULL;
}

/* All known screens are away and an unknown one came: then nobody would see a parked window. */
static bool only_strangers(struct shale_server *server) {
	const struct shale_monitor *m;
	wl_list_for_each(m, &server->known_monitors, known) {
		if (shale_monitor_live(m) && !m->stranger) {
			return false;
		}
	}
	return true;
}

/* The screens of a line: its own one, then the fallbacks, then any. With `park` only its own. */
static void list_screens(struct shale_server *server, const struct shale_monitor *home,
			 struct line *line) {
	for (const struct shale_monitor *m = home;
	     m != NULL && m->screen != 0 && line->count < SHALE_PREFERENCES_MAX - 1;) {
		snprintf(line->screens[line->count++], SCREEN_NAME_SIZE, "s%u", m->id);
		const struct shale_monitor_role *role =
		    shale_monitor_role_find_by_name(server, m->role);
		if (m == home && !only_strangers(server) && role != NULL &&
		    shale_monitor_role_get_policy(role) == ROLE_POLICY_PARK) {
			return;
		}
		m = role != NULL
			? monitor_with_role(server, shale_monitor_role_get_fallback_role(role))
			: NULL;
	}
	snprintf(line->screens[line->count++], SCREEN_NAME_SIZE, "any");
}

static bool configure(struct shale_server *server) {
	size_t count = wl_list_length(&server->sections);
	struct shale_section_rule *rules = shale_xcalloc(count, sizeof(*rules));
	struct line *lines = shale_xcalloc(count, sizeof(*lines));
	size_t i = 0;
	struct shale_desktop *d;
	wl_list_for_each(d, &server->sections, line) {
		struct line *line = &lines[i];
		snprintf(line->key, sizeof(line->key), "d%u", d->id);
		list_screens(server, d->home, line);
		rules[i].key = line->key;
		rules[i].workspace = shale_desktop_workspace_name(server, d);
		for (int k = 0; k < line->count; k++) {
			rules[i].preferences[k] = line->screens[k];
		}
		i++;
	}
	bool done = shale_model_configure(&server->model, rules, (uint32_t)count);
	i = 0;
	wl_list_for_each(d, &server->sections, line) {
		shale_for_each(struct shale_section, section, &server->model.sections) {
			if (done && strcmp(section->key, lines[i].key) == 0) {
				d->section = section->id;
			}
		}
		i++;
	}
	free(lines);
	free(rules);
	return done;
}

/* Windows. Core needs them to give an empty section no space. */
typedef void (*window_fn)(struct shale_server *server, struct shale_toplevel *toplevel,
			  const struct shale_desktop *d, void *data);

static void for_each_window(struct shale_server *server, window_fn fn, void *data) {
	struct shale_desktop *d;
	wl_list_for_each(d, &server->sections, line) {
		for (struct shale_node *n = shale_first_extrema(d->root); n != NULL;
		     n = shale_next_leaf(n, d->root)) {
			if (n->client != NULL) {
				fn(server, n->client, d, data);
			}
		}
	}
	struct shale_floating_entry *entry;
	wl_list_for_each(entry, &server->floating.entries, link) {
		if (entry->toplevel->node != NULL && entry->desktop != NULL) {
			fn(server, entry->toplevel, entry->desktop, data);
		}
	}
}

static void tell_window(struct shale_server *server, struct shale_toplevel *toplevel,
			const struct shale_desktop *d, void *data) {
	(void)data;
	struct shale_model *model = &server->model;
	bool floats = toplevel->state == NODE_FLOATING ||
		      (toplevel->state == NODE_FULLSCREEN && !toplevel->fullscreen_from_tiled);
	enum shale_window_mode mode = floats ? SHALE_WINDOW_FLOATING : SHALE_WINDOW_TILED;
	bool hidden = (toplevel->flags & NODE_FLAG_HIDDEN) != 0;
	const struct shale_window *window = shale_window_find(model, toplevel->core_window);
	if (window == NULL) {
		toplevel->core_window =
		    shale_window_open(model, (struct shale_opening){.section = d->section,
								    .mode = mode,
								    .hidden = hidden,
								    .leaves_focus = true});
		return;
	}
	if (window->section != d->section) {
		shale_window_move_to_section(model, window->id, d->section);
	}
	if (window->mode != mode) {
		shale_window_set_mode(model, window->id, mode);
	}
	shale_window_set_hidden(model, window->id, hidden);
}

static void note_window(struct shale_server *server, struct shale_toplevel *toplevel,
			const struct shale_desktop *d, void *data) {
	(void)d;
	bool *open = data;
	if (shale_window_find(&server->model, toplevel->core_window) != NULL) {
		open[shale_id_row(toplevel->core_window)] = true;
	}
}

static void tell_windows(struct shale_server *server) {
	struct shale_model *model = &server->model;
	for_each_window(server, tell_window, NULL);
	bool *open = shale_xcalloc(model->windows.count, sizeof(*open));
	for_each_window(server, note_window, open);
	shale_for_each(struct shale_window, window, &model->windows) {
		if (!open[shale_id_row(window->id)]) {
			shale_window_close(model, window->id);
		}
	}
	free(open);
}

void shale_placement_tell_focus(struct shale_server *server) {
	const struct shale_monitor *m = server->mon;
	if (m != NULL && shale_screen_focus(&server->model, m->screen) && m->desk != NULL) {
		shale_section_touch(&server->model, m->desk->section);
	}
}

struct shale_monitor *shale_placement_last_monitor(struct shale_server *server) {
	shale_placement_tell_focus(server);
	return monitor_of(server, shale_screen_find_last(&server->model));
}

struct shale_desktop *shale_placement_last_desktop(struct shale_server *server) {
	shale_placement_tell_focus(server);
	const struct shale_desktop *focused = shale_focused_desktop(server);
	shale_id last =
	    shale_section_find_last(&server->model, focused != NULL ? focused->section : 0);
	struct shale_desktop *d;
	wl_list_for_each(d, &server->sections, line) {
		if (last != 0 && d->section == last) {
			return d;
		}
	}
	return NULL;
}

/* What can have changed since the last call and has no call of its own. */
static void tell_state(struct shale_server *server) {
	const char *want = shale_config_get(server, "monitor.primary");
	struct shale_monitor *m;
	shale_id primary = 0;
	wl_list_for_each(m, &server->known_monitors, known) {
		if (primary == 0 && shale_monitor_matches_name(m, want)) {
			primary = m->screen;
		}
	}
	shale_screen_set_primary(&server->model, primary);
	shale_placement_tell_focus(server);
	tell_windows(server);
}

static const struct shale_section_place *place_of(const struct shale_server *server,
						  const struct shale_desktop *d) {
	return &server->model.now.sections[shale_id_row(d->section)];
}

static bool all_away(const struct shale_server *server) {
	return server->model.now.focus_screen == 0;
}

static struct shale_monitor *monitor_for(struct shale_server *server,
					 const struct shale_desktop *d) {
	struct shale_monitor *m = monitor_of(server, place_of(server, d)->screen);
	if (m != NULL) {
		return m;
	}
	/* While all screens are away it stays where it was. A parked one waits at home. */
	return all_away(server) && d->monitor != NULL ? d->monitor : d->home;
}

static void append(struct shale_monitor *m, struct shale_desktop *d) {
	d->prev = m->desk_tail;
	d->next = NULL;
	if (m->desk_tail != NULL) {
		m->desk_tail->next = d;
	} else {
		m->desk_head = d;
	}
	m->desk_tail = d;
}

/* The desktops of each monitor: first its own ones, then the guests. */
static void fill_monitors(struct shale_server *server) {
	struct shale_monitor *m;
	wl_list_for_each(m, &server->known_monitors, known) {
		m->desk_head = m->desk_tail = NULL;
	}
	struct shale_desktop *d;
	wl_list_for_each(d, &server->sections, line) {
		d->came_from = d->monitor;
		d->monitor = monitor_for(server, d);
		if (d->monitor == d->home) {
			append(d->monitor, d);
		}
	}
	wl_list_for_each(d, &server->sections, line) {
		if (d->monitor != d->home) {
			append(d->monitor, d);
		}
	}
	/* One that is away and has nothing leaves the list, but keeps its id and its settings. */
	wl_list_for_each(m, &server->known_monitors, known) {
		bool wanted = m->desk_head != NULL || !is_away(m);
		if (wanted != m->listed) {
			shale_monitor_set_listed(server, m, wanted);
		}
	}
}

static bool is_visible(const struct shale_server *server, const struct shale_desktop *d) {
	return place_of(server, d)->visible || (all_away(server) && d->monitor->desk == d);
}

/* Where a new window goes: the same desktop as before, else one with a window. */
static void choose_desk(struct shale_server *server, struct shale_monitor *m) {
	struct shale_desktop *was = m->desk, *best = NULL;
	bool waits = !shale_monitor_live(m), best_used = false;
	m->desk = NULL;
	for (struct shale_desktop *d = m->desk_head; d != NULL; d = d->next) {
		const struct shale_section_place *place = place_of(server, d);
		if (d == was && (waits || place->visible)) {
			m->desk = was;
			return;
		}
		if ((waits || place->visible) &&
		    (best == NULL || (place->takes_space && !best_used))) {
			best = d;
			best_used = place->takes_space;
		}
	}
	m->desk = best;
}

/* Its client and the bars see the screen and the area of a window. */
static void mark_window(struct shale_server *server, struct shale_toplevel *toplevel,
			const struct shale_desktop *d, void *data) {
	(void)server;
	if (d == data) {
		shale_events_mark_window(toplevel);
	}
}

/* Side by side with another desktop it has a part of the screen, else all of it. */
static void set_area(struct shale_server *server, struct shale_desktop *d) {
	struct shale_box place = place_of(server, d)->area;
	struct wlr_box area = {0};
	assert(d->monitor != NULL);
	if (d->monitor->shares) {
		area = (struct wlr_box){place.x, place.y, place.width, place.height};
	}
	if (memcmp(&area, &d->area, sizeof(area)) != 0) {
		d->area = area;
		for_each_window(server, mark_window, d);
	}
}

static void show_desktops(struct shale_server *server) {
	struct shale_monitor *m;
	wl_list_for_each(m, &server->known_monitors, known) {
		m->shares = false;
		choose_desk(server, m);
	}
	struct shale_desktop *d;
	wl_list_for_each(d, &server->sections, line) {
		d->beside = d->monitor->desk != d && place_of(server, d)->visible;
		d->monitor->shares |= d->beside;
	}
	for (int visible = 0; visible < 2; visible++) {
		wl_list_for_each(d, &server->sections, line) {
			bool moved = d->came_from != d->monitor;
			set_area(server, d);
			if (is_visible(server, d) == visible && (moved || d->drawn != visible)) {
				d->drawn = visible;
				d->monitor->rearranged = true;
				shale_desktop_set_visible(server, d, visible);
			}
		}
	}
}

/* The one step that writes which desktop a monitor has and shows. */
static void apply(struct shale_server *server) {
	shale_events_mark(server,
			  SHALE_EVENTS_SCREENS | SHALE_EVENTS_SECTIONS | SHALE_EVENTS_WORKSPACES);
	struct shale_monitor *m;
	wl_list_for_each(m, &server->known_monitors, known) {
		m->rearranged = false;
	}
	fill_monitors(server);
	struct shale_desktop *d;
	wl_list_for_each(d, &server->sections, line) {
		if (d->came_from != NULL && d->came_from != d->monitor) {
			d->came_from->rearranged = true;
			shale_monitor_carry_floating(server, d);
			for_each_window(server, mark_window, d);
		}
	}
	show_desktops(server);
	wl_list_for_each(m, &server->known_monitors, known) {
		if (m->rearranged || m->shares) {
			shale_tree_relayout_monitor(server, m);
		}
	}
}

void shale_placement_update(struct shale_server *server) {
	if (wl_list_empty(&server->sections)) {
		return;
	}
	struct shale_monitor *m;
	wl_list_for_each(m, &server->known_monitors, known) {
		char name[SCREEN_NAME_SIZE];
		snprintf(name, sizeof(name), "s%u", m->id);
		const struct shale_screen *screen = shale_screen_find(&server->model, m->screen);
		if (screen != NULL && strcmp(screen->name, name) != 0) {
			shale_screen_set_name(&server->model, m->screen, name);
		}
	}
	if (!configure(server)) {
		shale_log_error("placement: core refused the desktops");
		return;
	}
	tell_state(server);
	apply(server);
}

void shale_placement_disconnect(struct shale_server *server, struct shale_monitor *m) {
	tell_state(server);
	m->output = NULL;
	shale_screen_disconnect(&server->model, m->screen);
	shale_placement_update(server);
}

void shale_placement_show(struct shale_server *server, struct shale_desktop *d) {
	tell_state(server);
	bool blank = shale_monitor_live(server->mon) && server->mon->desk == NULL;
	if (!blank) {
		shale_screen_focus(&server->model, d->monitor->screen);
	}
	const struct shale_section *section = shale_section_find(&server->model, d->section);
	if (section != NULL) {
		shale_workspace_show(&server->model, section->workspace);
	}
	apply(server);
}

void shale_placement_show_workspace(struct shale_server *server, const char *name) {
	tell_state(server);
	shale_for_each(struct shale_workspace, workspace, &server->model.workspaces) {
		if (strcmp(workspace->name, name) == 0) {
			shale_workspace_show(&server->model, workspace->id);
			break;
		}
	}
	apply(server);
}

struct shale_desktop *shale_placement_open_blank(struct shale_server *server,
						 struct shale_monitor *m) {
	if (m == NULL || m->desk != NULL) {
		return m != NULL ? m->desk : NULL;
	}
	tell_state(server);
	shale_screen_focus(&server->model, m->screen);
	shale_workspace_fill_blank(&server->model);
	apply(server);
	struct shale_desktop *d;
	wl_list_for_each(d, &server->sections, line) {
		/* No hidden workspace: the window joins one on another screen. */
		if (m->desk == NULL && d->section == server->model.now.focus_section) {
			return d;
		}
	}
	return m->desk;
}

void shale_placement_share(struct shale_server *server, struct shale_monitor *m) {
	if (!m->shares) {
		return;
	}
	connect_screen(server, m);
	tell_windows(server);
	for (struct shale_desktop *d = m->desk_head; d != NULL; d = d->next) {
		set_area(server, d);
	}
}

struct shale_monitor *shale_placement_focused(struct shale_server *server) {
	return monitor_of(server, server->model.now.focus_screen);
}

void shale_placement_settle_on(struct shale_server *server, struct shale_desktop *d,
			       struct shale_monitor *home) {
	d->home = home;
	/* The user can have opened it on a screen that no line lists. */
	struct shale_section *section = shale_section_find(&server->model, d->section);
	if (section != NULL) {
		section->last_screen = 0;
	}
}

/* What each of the two showed before. */
void shale_placement_swap_history(struct shale_server *server, const struct shale_monitor *a,
				  const struct shale_monitor *b) {
	shale_for_each(struct shale_view, view, &server->model.views) {
		if (view->screen == a->screen) {
			view->screen = b->screen;
		} else if (view->screen == b->screen) {
			view->screen = a->screen;
		}
	}
}

/* For shale_model_check: the copy is what core says. */
bool shale_placement_check(struct shale_server *server) {
	if (server->sections.next == NULL) {
		return true; /* a test without core */
	}
	struct shale_desktop *d;
	wl_list_for_each(d, &server->sections, line) {
		if (shale_section_find(&server->model, d->section) == NULL) {
			shale_log_error("model: desktop %u has no section", d->id);
			return false;
		}
		if (d->monitor != monitor_for(server, d)) {
			shale_log_error("model: desktop %u is not on the screen of its section",
					d->id);
			return false;
		}
		if (!all_away(server) && !is_away(d->monitor) &&
		    shale_desktop_shown(d) != place_of(server, d)->visible) {
			shale_log_error("model: desktop %u is shown, or not, against core", d->id);
			return false;
		}
	}
	return true;
}
