// SPDX-License-Identifier: BSD-2-Clause
/* Core decides which subspace is on which monitor (src/core/model.h). This file tells it about
 * monitors, config lines and windows, and brings its answer to the live monitors and subspaces. The
 * commands on tiles are in tree.c. */
#include <stdio.h>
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
	wl_list_init(&server->feedbacks);
	shale_placement_set_lines(server, NULL, 0);
	shale_placement_update(server);
}

void shale_placement_finish(struct shale_server *server) {
	shale_feedback_finish(server);
	free((void *)server->windows);
	server->windows = NULL;
	server->window_count = 0;
	server->focused_monitor = 0;
	free(server->lines);
	server->lines = NULL;
	server->line_count = 0;
	shale_model_finish(&server->model);
}

static struct shale_box to_core(struct wlr_box box) {
	return (struct shale_box){box.x, box.y, box.width > 0 ? box.width : 1,
				  box.height > 0 ? box.height : 1};
}

/* The panel of a laptop has one of these connectors. */
static bool is_external(const char *connector) {
	static const char *const panels[] = {"eDP", "LVDS", "DSI"};
	for (size_t i = 0; i < sizeof(panels) / sizeof(panels[0]); i++) {
		if (strncmp(connector, panels[i], strlen(panels[i])) == 0) {
			return false;
		}
	}
	return true;
}

/* A part of the box that is not inside it, or empty, is all of it. */
static struct shale_box part_of(struct wlr_box area, struct wlr_box box) {
	return to_core(wlr_box_intersection(&area, &area, &box) ? area : box);
}

static shale_id connect_display(struct shale_server *server, const char *identity,
				const char *connector, struct wlr_box rect, struct wlr_box area) {
	return shale_monitor_connect(&server->model,
				     (struct shale_display){.identity = identity,
							    .connector = connector,
							    .box = to_core(rect),
							    .area = part_of(area, rect),
							    .external = is_external(connector)});
}

/* After a console switch the monitor of core is still connected. The same display can come back on
 * another connector, and must not count as a second one. */
static void end_suspension(struct shale_server *server, const char *identity,
			   const char *connector) {
	shale_id same = 0;
	shale_for_each(struct shale_monitor, monitor, &server->model.monitors) {
		if (!monitor->connected || strcmp(monitor->identity, identity) != 0 ||
		    shale_monitor_output(server, monitor->id) != NULL) {
			continue;
		}
		if (strcmp(monitor->connector, connector) == 0) {
			return;
		}
		if (!monitor->by_connector) { /* else it is the other of two that look the same */
			same = monitor->id;
		}
	}
	shale_monitor_disconnect(&server->model, same);
}

shale_id shale_placement_connect(struct shale_server *server, const struct wlr_output *output,
				 struct wlr_box rect) {
	const char *connector = output->name != NULL ? output->name : "none";
	char identity[SHALE_MONITOR_IDENTITY_SIZE];
	shale_output_identity_string(output, identity, sizeof(identity));
	end_suspension(server, identity, connector);
	return connect_display(server, identity, connector, rect, rect);
}

/* The monitor of a name in the config: a name from monitor(), a connector or an identity. One that
 * is here comes first, because a connector can have had another monitor. */
static shale_id monitor_named(struct shale_server *server, const char *name) {
	shale_id best = 0;
	int best_rank = 0;
	shale_for_each(struct shale_monitor, monitor, &server->model.monitors) {
		if (!shale_monitor_matches_name(server, monitor->id, name)) {
			continue;
		}
		int rank =
		    1 + 2 * monitor->connected + (strcmp(shale_monitor_name(monitor), name) == 0);
		if (rank > best_rank) {
			best = monitor->id;
			best_rank = rank;
		}
	}
	return best;
}

static void name_monitor(struct shale_server *server, const char *name,
			 char out[MONITOR_NAME_SIZE]) {
	shale_id m = monitor_named(server, name);
	if (m != 0) {
		snprintf(out, MONITOR_NAME_SIZE, "s%u", m);
	} else {
		snprintf(out, MONITOR_NAME_SIZE, "%s", strcmp(name, "any") == 0 ? "any" : "-");
	}
}

static bool configure(struct shale_server *server) {
	struct shale_workspace_line *rules = shale_xcalloc(server->line_count, sizeof(*rules));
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

/* The windows that core has in a subspace. */
typedef void (*window_fn)(struct shale_server *server, struct shale_toplevel *toplevel,
			  const void *data);

static void for_each_window(struct shale_server *server, window_fn fn, const void *data) {
	for (uint32_t row = 0; row < server->window_count; row++) {
		struct shale_toplevel *toplevel = server->windows[row];
		if (toplevel != NULL && shale_toplevel_subspace(toplevel) != 0) {
			fn(server, toplevel, data);
		}
	}
}

const struct shale_window *shale_toplevel_window(const struct shale_toplevel *toplevel) {
	return shale_window_find(&toplevel->server->model, toplevel->id);
}

bool shale_toplevel_is_tiled(const struct shale_toplevel *toplevel) {
	const struct shale_window *window = shale_toplevel_window(toplevel);
	return window != NULL && window->fullscreen == 0 &&
	       (window->state == SHALE_WINDOW_TILED || window->state == SHALE_WINDOW_PSEUDO_TILED);
}

bool shale_toplevel_is_floating(const struct shale_toplevel *toplevel) {
	const struct shale_window *window = shale_toplevel_window(toplevel);
	return window != NULL && window->fullscreen == 0 && window->state == SHALE_WINDOW_FLOATING;
}

bool shale_toplevel_is_fullscreen(const struct shale_toplevel *toplevel) {
	const struct shale_window *window = shale_toplevel_window(toplevel);
	return window != NULL && window->fullscreen != 0;
}

bool shale_toplevel_is_minimized(const struct shale_toplevel *toplevel) {
	const struct shale_window *window = shale_toplevel_window(toplevel);
	return window != NULL && window->minimized;
}

static const struct shale_window_place *place_of(const struct shale_toplevel *toplevel) {
	return &toplevel->server->model.now.windows[shale_id_row(toplevel->id)];
}

bool shale_toplevel_is_maximized(const struct shale_toplevel *toplevel) {
	return shale_toplevel_subspace(toplevel) != 0 && place_of(toplevel)->maximized;
}

bool shale_toplevel_is_snapped(const struct shale_toplevel *toplevel) {
	const struct shale_window *window = shale_toplevel_window(toplevel);
	return window != NULL && window->snapped;
}

bool shale_toplevel_is_behind(const struct shale_toplevel *toplevel) {
	return shale_toplevel_subspace(toplevel) != 0 && place_of(toplevel)->behind;
}

unsigned int shale_toplevel_flags(const struct shale_toplevel *toplevel) {
	const struct shale_window *window = shale_toplevel_window(toplevel);
	return toplevel->flags |
	       (window != NULL && window->minimized ? (unsigned int)SHALE_WINDOW_FLAG_MINIMIZED
						    : 0) |
	       (window != NULL && window->sticky ? (unsigned int)SHALE_WINDOW_FLAG_STICKY : 0);
}

struct wlr_box shale_placement_box(const struct shale_toplevel *toplevel) {
	struct shale_model *model = &toplevel->server->model;
	if (shale_window_find(model, toplevel->id) == NULL) {
		return toplevel->box;
	}
	return shale_box_from_core(model->now.windows[shale_id_row(toplevel->id)].box);
}

/* It is on a monitor of the size that its box is for. */
static bool at_home(const struct shale_toplevel *toplevel) {
	const struct shale_model *model = &toplevel->server->model;
	const struct shale_window *window = shale_toplevel_window(toplevel);
	const struct shale_monitor *monitor =
	    shale_monitor_find(model, model->now.windows[shale_id_row(toplevel->id)].monitor);
	return window != NULL && monitor != NULL &&
	       monitor->box.width == window->box_monitor_width &&
	       monitor->box.height == window->box_monitor_height;
}

/* A client that drew `got` for `asked` draws that for each length between them too. One that drew
 * more than it was asked for cannot be smaller. */
static int drawn_length(int asked, int got, int length) {
	bool same = asked < got ? length <= got : length >= got && length <= asked;
	return same ? got : length;
}

/* A terminal draws a little less than what it is asked for. */
static struct shale_isize drawn_size(struct shale_toplevel *toplevel, struct wlr_box box) {
	int borders = 2 * shale_toplevel_border_width(toplevel);
	const struct shale_isize most = toplevel->rounded.asked, got = toplevel->rounded.got;
	const struct shale_isize asked = {box.width - borders, box.height - borders};
	int width = drawn_length(most.width, got.width, asked.width);
	int height = drawn_length(most.height, got.height, asked.height);
	if (toplevel->xdg_toplevel != NULL) {
		const struct wlr_xdg_toplevel *xdg = toplevel->xdg_toplevel;
		const struct wlr_box *picture = &xdg->base->geometry;
		/* While the user makes a terminal larger, its box waits for the picture: it draws
		 * whole cells, so the box of the asked size would go back with each answer. */
		bool waits = toplevel->rounded.cells && toplevel->rounded.edges != 0;
		if (waits && width == asked.width && picture->width > 0) {
			width = min_int(width, picture->width);
		}
		if (waits && height == asked.height && picture->height > 0) {
			height = min_int(height, picture->height);
		}
		width = max_int(width, shale_least_length(xdg->current.min_width));
		height = max_int(height, shale_least_length(xdg->current.min_height));
	}
	return (struct shale_isize){width + borders, height + borders};
}

void shale_placement_learn_drawn(struct shale_toplevel *toplevel, struct shale_isize drawn) {
	const struct shale_isize asked = toplevel->answer.asked;
	struct shale_isize *most = &toplevel->rounded.asked, *got = &toplevel->rounded.got;
	/* A smaller size with the same answer teaches nothing new. */
	if (got->width != drawn.width ||
	    drawn_length(most->width, got->width, asked.width) != drawn.width) {
		most->width = asked.width;
	}
	if (got->height != drawn.height ||
	    drawn_length(most->height, got->height, asked.height) != drawn.height) {
		most->height = asked.height;
	}
	*got = drawn;
}

struct wlr_box shale_placement_drawn_box(struct shale_toplevel *toplevel, struct wlr_box box) {
	struct wlr_box drawn = shale_placement_resize(toplevel, box, drawn_size(toplevel, box));
	uint32_t edges = toplevel->rounded.edges;
	if (edges & (WLR_EDGE_LEFT | WLR_EDGE_RIGHT)) {
		drawn.x = edges & WLR_EDGE_RIGHT ? box.x : box.x + box.width - drawn.width;
	}
	if (edges & (WLR_EDGE_TOP | WLR_EDGE_BOTTOM)) {
		drawn.y = edges & WLR_EDGE_BOTTOM ? box.y : box.y + box.height - drawn.height;
	}
	return drawn;
}

struct wlr_box shale_placement_start_resize(struct shale_toplevel *toplevel, uint32_t edges,
					    bool grab) {
	const uint32_t across = WLR_EDGE_LEFT | WLR_EDGE_RIGHT,
		       down = WLR_EDGE_TOP | WLR_EDGE_BOTTOM;
	const struct wlr_xdg_toplevel *xdg = toplevel->xdg_toplevel;
	uint32_t *held = &toplevel->rounded.edges;
	if (xdg != NULL && (xdg->scheduled.width != xdg->current.width ||
			    xdg->scheduled.height != xdg->current.height)) {
		/* The client has yet to answer the resize before, which counts too. An axis that
		 * these edges do not move keeps the edge that stays. */
		*held = (edges & across ? edges & across : *held & across) |
			(edges & down ? edges & down : *held & down);
		return toplevel->given;
	}
	if (*held == edges && !grab) {
		return toplevel->given;
	}
	if (xdg != NULL && (xdg->base->geometry.width < xdg->current.width ||
			    xdg->base->geometry.height < xdg->current.height)) {
		toplevel->rounded.cells = true;
	}
	/* It starts from what the user sees. */
	*held = edges;
	toplevel->given = toplevel->box;
	shale_placement_set_box(toplevel, toplevel->box);
	return toplevel->box;
}

struct wlr_box shale_placement_move(const struct shale_toplevel *toplevel, struct wlr_box corner) {
	struct wlr_box box = toplevel->given;
	box.x += corner.x - toplevel->box.x;
	box.y += corner.y - toplevel->box.y;
	return box;
}

/* As large as the client wants to be, around the same middle. What has room in bounds is inside. */
struct wlr_box shale_placement_limit_size(struct shale_toplevel *toplevel, struct wlr_box box,
					  struct wlr_box bounds) {
	struct wlr_box limited = box;
	shale_xwayland_constrain_box(toplevel, &limited);
	if (toplevel->xdg_toplevel != NULL) {
		const struct wlr_xdg_toplevel_state *hints = &toplevel->xdg_toplevel->current;
		/* A hint can be the largest number, so the borders are not added to it. */
		const int borders = 2 * shale_toplevel_border_width(toplevel);
		int width = box.width - borders, height = box.height - borders;
		if (hints->max_width > 0) {
			width = min_int(width, hints->max_width);
		}
		if (hints->max_height > 0) {
			height = min_int(height, hints->max_height);
		}
		limited.width = max_int(width, shale_least_length(hints->min_width)) + borders;
		limited.height = max_int(height, shale_least_length(hints->min_height)) + borders;
	}
	if (limited.width == box.width && limited.height == box.height) {
		return box;
	}
	limited = box_center_in(limited, box);
	limited.x = min_int(limited.x, bounds.x + bounds.width - limited.width);
	limited.y = min_int(limited.y, bounds.y + bounds.height - limited.height);
	limited.x = max_int(limited.x, bounds.x);
	limited.y = max_int(limited.y, bounds.y);
	return limited;
}

/* The box of core, for this monitor. */
static struct wlr_box floating_box(struct shale_toplevel *toplevel, shale_id m) {
	struct shale_server *server = toplevel->server;
	struct wlr_box box = shale_placement_box(toplevel);
	if (shale_toplevel_is_snapped(toplevel)) {
		box = shale_snapped_rect(
		    server, (struct shale_half){m, shale_toplevel_window(toplevel)->snapped_side});
		return shale_placement_limit_size(toplevel, box,
						  shale_monitor_free_rect(server, m));
	}
	const struct wlr_box all = shale_monitor_box(server, m);
	const struct wlr_box content = shale_monitor_content_rect(server, m);
	if (!wlr_box_equal(&content, &all)) { /* the display does not show its edges */
		box = fit_box_to_bounds(box, shale_monitor_free_rect(server, m));
	}
	/* It can be smaller here than at home. A Wayland client answers with a size of its own. */
	shale_xwayland_constrain_box(toplevel, &box);
	return box;
}

struct wlr_box shale_placement_floating_box(struct shale_toplevel *toplevel) {
	const struct shale_window *window = shale_toplevel_window(toplevel);
	shale_id m = shale_toplevel_monitor(toplevel->server, toplevel);
	if (window == NULL || window->box.width == 0) {
		return (struct wlr_box){0};
	}
	return m != 0 ? floating_box(toplevel, m) : shale_placement_box(toplevel);
}

/* A window whose monitor is away can be told the box that it has here. The one at home stays. At
 * home core learns a size that the hints of an X11 window ask for. */
static bool has_box(struct shale_toplevel *toplevel, struct wlr_box box) {
	const struct shale_window *window = shale_toplevel_window(toplevel);
	shale_id m = toplevel->server->model.now.windows[shale_id_row(toplevel->id)].monitor;
	if (window == NULL || window->box.width == 0 || m == 0 ||
	    !shale_toplevel_is_floating(toplevel)) {
		return false;
	}
	struct wlr_box now = floating_box(toplevel, m);
	if (window->snapped) {
		return wlr_box_equal(&now, &box);
	}
	const struct wlr_box asked = shale_placement_box(toplevel);
	struct wlr_box taken = asked;
	shale_xwayland_constrain_box(toplevel, &taken);
	bool learns = at_home(toplevel) && !wlr_box_equal(&asked, &taken);
	return !learns && wlr_box_equal(&now, &box);
}

void shale_placement_set_box(struct shale_toplevel *toplevel, struct wlr_box box) {
	if (!shale_toplevel_is_maximized(toplevel) && !has_box(toplevel, box)) {
		shale_window_set_box(&toplevel->server->model, toplevel->id, to_core(box));
	}
}

void shale_placement_take_size(struct shale_toplevel *toplevel, struct wlr_box box) {
	if (at_home(toplevel)) {
		shale_placement_set_box(toplevel, box);
	} else if (!shale_toplevel_is_maximized(toplevel)) {
		shale_window_set_size(&toplevel->server->model, toplevel->id, box.width,
				      box.height);
	}
}

struct wlr_box shale_placement_resize(struct shale_toplevel *toplevel, struct wlr_box box,
				      struct shale_isize size) {
	struct wlr_box sized = {.x = box.x + box.width / 2 - size.width / 2,
				.y = box.y + box.height / 2 - size.height / 2,
				.width = size.width,
				.height = size.height};
	/* The buttons of a dialog are often at its edges. */
	struct wlr_box bounds =
	    shale_subspace_layout_rect(toplevel->server, shale_toplevel_place(toplevel));
	bool grows = (size.width > bounds.width && size.width > box.width) ||
		     (size.height > bounds.height && size.height > box.height);
	return bounds.width > 0 && grows ? fit_box_to_bounds(sized, bounds) : sized;
}

shale_id shale_toplevel_subspace(const struct shale_toplevel *toplevel) {
	return shale_window_find_subspace(&toplevel->server->model, toplevel->id);
}

shale_id shale_toplevel_place(const struct shale_toplevel *toplevel) {
	const struct shale_model *model = &toplevel->server->model;
	shale_id d = shale_toplevel_subspace(toplevel);
	return d == 0 ? 0
		      : shale_subspace_find_beside(
			    model, d, model->now.windows[shale_id_row(toplevel->id)].monitor);
}

struct shale_toplevel *shale_placement_window(const struct shale_server *server, shale_id id) {
	return shale_window_find(&server->model, id) != NULL &&
		       shale_id_row(id) < server->window_count
		   ? server->windows[shale_id_row(id)]
		   : NULL;
}

static const struct shale_window *open_window(struct shale_toplevel *toplevel,
					      struct shale_opening opening) {
	struct shale_server *server = toplevel->server;
	/* map.c gives it the focus. While no monitor is here it cannot: core does it then. */
	opening.leaves_focus = server->model.now.focus_monitor != 0;
	toplevel->id = shale_window_open(&server->model, opening);
	uint32_t row = shale_id_row(toplevel->id);
	if (toplevel->id == 0) {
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
	for (row = 0; row < server->window_count; row++) { /* a dialog can map before its parent */
		if (server->windows[row] != NULL) {
			shale_placement_tell_parent(server->windows[row]);
		}
	}
	return shale_window_find(&server->model, toplevel->id);
}

bool shale_placement_open_window(struct shale_toplevel *toplevel, shale_id d,
				 enum shale_window_state state) {
	struct shale_model *model = &toplevel->server->model;
	const struct shale_window *window;
	if (toplevel->id != 0) { /* from the scratchpad */
		shale_window_leave_scratchpad(model, toplevel->id, d);
		window = shale_window_find(model, toplevel->id);
	} else {
		window =
		    open_window(toplevel, (struct shale_opening){.subspace = d, .state = state});
	}
	return window != NULL && window->state == SHALE_WINDOW_TILED;
}

void shale_placement_close_window(struct shale_toplevel *toplevel) {
	if (shale_placement_window(toplevel->server, toplevel->id) == toplevel) {
		toplevel->server->windows[shale_id_row(toplevel->id)] = NULL;
		shale_for_each(struct shale_window, dialog, &toplevel->server->model.windows) {
			if (dialog->parent == toplevel->id) { /* it gets another parent */
				shale_events_changed_window(
				    shale_placement_window(toplevel->server, dialog->id));
			}
		}
		shale_window_close(&toplevel->server->model, toplevel->id);
	}
	toplevel->id = 0;
}

void shale_placement_tell_parent(struct shale_toplevel *toplevel) {
	const struct shale_toplevel *parent = shale_toplevel_parent(toplevel);
	if (shale_window_set_parent(&toplevel->server->model, toplevel->id,
				    parent != NULL ? parent->id : 0)) {
		shale_events_changed_window(toplevel);
	}
}

bool shale_placement_is_scratchpad(const struct shale_toplevel *toplevel) {
	const struct shale_window *window =
	    shale_window_find(&toplevel->server->model, toplevel->id);
	return window != NULL && window->state == SHALE_WINDOW_SCRATCHPAD;
}

bool shale_placement_is_visible(const struct shale_toplevel *toplevel) {
	return toplevel->id != 0 &&
	       toplevel->server->model.now.windows[shale_id_row(toplevel->id)].visible;
}

void shale_placement_make_scratch(struct shale_toplevel *toplevel) {
	if (toplevel->id == 0) {
		open_window(toplevel, (struct shale_opening){.state = SHALE_WINDOW_SCRATCHPAD});
	} else {
		shale_window_set_state(&toplevel->server->model, toplevel->id,
				       SHALE_WINDOW_SCRATCHPAD);
	}
}

shale_id shale_placement_last_monitor(struct shale_server *server) {
	return shale_monitor_find_last(&server->model);
}

shale_id shale_placement_last_subspace(struct shale_server *server) {
	return shale_subspace_find_last(&server->model, shale_focused_subspace(server));
}

static bool all_away(const struct shale_server *server) {
	return server->model.now.focus_monitor == 0;
}

shale_id shale_subspace_monitor(const struct shale_server *server, shale_id d) {
	const struct shale_model *model = &server->model;
	if (shale_subspace_find(model, d) == NULL) {
		return 0;
	}
	shale_id monitor = model->now.subspaces[shale_id_row(d)].monitor;
	return monitor != 0 ? monitor : shale_subspace_find_home(model, d);
}

const char *shale_subspace_name(const struct shale_server *server, shale_id d) {
	const struct shale_workspace *workspace =
	    shale_workspace_find(&server->model, shale_subspace_workspace(server, d));
	return workspace != NULL ? workspace->name : "";
}

/* A window outside the tree takes its box. Without a monitor, or before that has a size, it waits
 * where it is. */
static void place_window(struct shale_server *server, struct shale_toplevel *toplevel,
			 const void *data) {
	(void)data;
	shale_id m = server->model.now.windows[shale_id_row(toplevel->id)].monitor;
	const struct wlr_box all = shale_monitor_box(server, m);
	bool fullscreen = shale_toplevel_is_fullscreen(toplevel);
	if (shale_toplevel_is_tiled(toplevel) || m == 0 || wlr_box_empty(&all)) {
		return;
	}
	struct wlr_box box;
	if (fullscreen) {
		box = shale_monitor_content_rect(server, m);
	} else if (shale_toplevel_is_maximized(toplevel)) {
		box = shale_maximized_rect(server, shale_toplevel_place(toplevel));
	} else {
		box = floating_box(toplevel, m);
	}
	if (wlr_box_equal(&box, &toplevel->given)) {
		return;
	}
	shale_events_changed_window(toplevel);
	shale_toplevel_apply_outer_box(toplevel, box);
	if (toplevel->scene_tree != NULL) {
		shale_border_update(toplevel, shale_toplevel_is_focused(server, toplevel));
	}
}

/* Where the column was in the picture before the workspaces changed. */
static struct shale_output *find_last_output(const struct shale_toplevel *toplevel) {
	struct shale_output *output, *found = NULL;
	int most = 0;
	wl_list_for_each(output, &toplevel->server->outputs, link) {
		const struct wlr_box monitor = shale_monitor_box(toplevel->server, output->monitor);
		struct wlr_box part;
		if (shale_subspace_shares_row(&toplevel->server->model,
					      shale_toplevel_subspace(toplevel), output->showed) &&
		    wlr_box_intersection(&part, &toplevel->box, &monitor) && part.width > most) {
			found = output;
			most = part.width;
		}
	}
	return found;
}

/* A window that fades out or in goes on. While no monitor is here the picture stays as it was. The
 * columns of a row go and come with its part on their monitor; else the row moves them. */
static void show_window(struct shale_server *server, struct shale_toplevel *toplevel,
			const void *data) {
	const bool *visible = data;
	bool shown = shale_toplevel_is_visible(toplevel) && !shale_toplevel_hiding(toplevel);
	bool out = shale_toplevel_out_of_view(toplevel);
	const struct shale_output *last = out ? find_last_output(toplevel) : NULL;
	if (shale_toplevel_drawn(toplevel) != *visible ||
	    (out && (last == NULL ||
		     shale_subspace_shares_row(&server->model, shale_toplevel_subspace(toplevel),
					       shale_monitor_subspace(server, last->monitor))))) {
		return;
	}
	if (shown != *visible) {
		shale_toplevel_set_visible(toplevel, *visible);
		if (last != NULL && toplevel->scene_tree->node.enabled) {
			toplevel->slide.leaves = last->monitor;
		}
	}
}

void shale_placement_place(struct shale_toplevel *toplevel) {
	struct shale_server *server = toplevel->server;
	if (shale_toplevel_subspace(toplevel) == 0) {
		return;
	}
	if (shale_toplevel_window(toplevel)->sticky) { /* seen on another subspace now */
		shale_events_changed_window(toplevel);
		show_window(server, toplevel, &(bool){shale_toplevel_drawn(toplevel)});
		shale_scene_restack(server);
	}
	place_window(server, toplevel, NULL);
}

struct wlr_box shale_placement_fit(struct shale_toplevel *toplevel, struct wlr_box cell) {
	const struct shale_window *window =
	    shale_window_find(&toplevel->server->model, toplevel->id);
	if (window == NULL || window->box.width == 0) {
		return cell;
	}
	struct wlr_box own = {.width = window->box.width, .height = window->box.height};
	const struct shale_isize size = drawn_size(toplevel, own);
	own = (struct wlr_box){.width = size.width, .height = size.height};
	return box_center_in(fit_box_to_bounds(own, cell), cell);
}

void shale_placement_move_monitor(struct shale_server *server, shale_id m, struct wlr_box rect) {
	if (shale_monitor_live(server, m)) {
		connect_display(server, shale_monitor_identity(server, m),
				shale_monitor_connector(server, m), rect,
				shale_monitor_free_rect(server, m));
		for_each_window(server, place_window, NULL);
	}
}

/* What core says, for the live windows. animates: the user changed the workspace. */
static void apply(struct shale_server *server, bool animates) {
	shale_events_changed(server, SHALE_EVENTS_MONITORS | SHALE_EVENTS_SUBSPACES |
					 SHALE_EVENTS_WORKSPACES | SHALE_EVENTS_FOCUS);
	shale_events_changed_windows(server); /* their monitors */
	shale_workspace_change_before(server, animates);
	for (int visible = 0; visible < 2 && !all_away(server); visible++) {
		for_each_window(server, show_window, &(bool){visible});
	}
	for_each_window(server, place_window, NULL);
	shale_tree_relayout(server);
	shale_workspace_change_after(server);
}

void shale_placement_relayout(struct shale_server *server) {
	for_each_window(server, place_window, NULL);
	shale_tree_relayout(server);
	for (int visible = 0; visible < 2 && !all_away(server); visible++) {
		for_each_window(server, show_window, &(bool){visible});
	}
	const struct shale_toplevel *focused = server->focused_toplevel;
	if (shale_placement_focused(server) != server->focused_monitor ||
	    (focused != NULL && focused->id != 0 && focused->id != server->model.now.focus)) {
		shale_refocus(server);
	}
}

void shale_placement_take_monitors(struct shale_server *server) {
	if (shale_model_take_monitors(&server->model)) {
		shale_events_changed(server, SHALE_EVENTS_SUBSPACES | SHALE_EVENTS_FOCUS);
		shale_events_changed_windows(server); /* their monitors */
		shale_placement_relayout(server);
	}
}

/* At least one monitor shows a workspace. */
static void open_first(struct shale_server *server) {
	const struct shale_model *model = &server->model;
	shale_for_each(struct shale_monitor, monitor, &model->monitors) {
		if (model->now.monitors[shale_id_row(monitor->id)].workspace != 0) {
			return;
		}
	}
	shale_workspace_fill_blank(&server->model);
}

void shale_placement_update(struct shale_server *server) {
	shale_for_each(struct shale_monitor, monitor, &server->model.monitors) {
		char name[MONITOR_NAME_SIZE];
		snprintf(name, sizeof(name), "s%u", monitor->id);
		if (strcmp(monitor->key, name) != 0) {
			shale_monitor_set_key(&server->model, monitor->id, name);
		}
	}
	if (!configure(server)) {
		shale_log_error("placement: core refused the workspaces");
		return;
	}
	/* Not the top-left one: after a replug that can be another one, and the windows would move.
	 */
	shale_monitor_set_primary(&server->model, shale_listed_primary(server));
	open_first(server);
	apply(server, false);
}

void shale_placement_disconnect(struct shale_server *server, shale_id m) {
	struct shale_output *output = shale_monitor_output(server, m);
	if (output != NULL) {
		output->monitor = 0;
	}
	shale_monitor_disconnect(&server->model, m);
	shale_placement_update(server);
}

static void apply_shown(struct shale_server *server) {
	apply(server, true);
	shale_protocols_update_idle(server);
	shale_pointer_schedule_lookup(server); /* another window is below it */
}

void shale_placement_focus_subspace(struct shale_server *server, shale_id d) {
	bool shown = shale_subspace_shown(server, d);
	shale_subspace_focus(&server->model, d);
	if (!shown) {
		apply_shown(server);
	}
	shale_focus_update_monitor(server);
}

void shale_placement_focus_window(struct shale_toplevel *toplevel, bool in_place) {
	struct shale_server *server = toplevel->server;
	shale_id d = shale_toplevel_subspace(toplevel);
	bool shown = d == 0 || shale_toplevel_workspace_shown(toplevel);
	struct shale_box was, all, view;
	bool scrolls = shale_subspace_find_pan(&server->model, d, &was, &view);
	shale_placement_tell_parent(toplevel); /* a press ends one that the client took away */
	if (in_place) {
		shale_window_focus_in_place(&server->model, toplevel->id);
	} else {
		shale_window_focus(&server->model, toplevel->id);
	}
	if (!shown) {
		apply_shown(server);
	} else if (shale_tree_follow_fill(server) ||
		   (scrolls && shale_subspace_find_pan(&server->model, d, &all, &view) &&
		    (all.x != was.x ||
		     all.y != was.y))) { /* also when the window itself is fullscreen and stays */
		shale_tree_relayout_subspace(server, d);
	}
	shale_focus_update_monitor(server);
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
	shale_workspace_show(&server->model, workspace);
	apply(server, true);
	return true;
}

/* A monitor in use shows it, or can. */
static bool is_reachable(const struct shale_server *server, shale_id workspace) {
	const struct shale_model *model = &server->model;
	shale_id d =
	    shale_subspace_find_for(model, &model->now, workspace, server->focused_monitor);
	return d != 0 && (model->now.subspaces[shale_id_row(d)].monitor != 0 ||
			  shale_placement_is_unopened(server, d));
}

/* A workspace has its place in the config from its first subspace. */
static uint32_t config_order(const struct shale_model *model, shale_id workspace) {
	uint32_t order = UINT32_MAX;
	shale_for_each(struct shale_subspace, subspace, &model->subspaces) {
		if (subspace->workspace == workspace && subspace->order < order) {
			order = subspace->order;
		}
	}
	return order;
}

const char *shale_workspace_name_beside(struct shale_server *server, bool forward) {
	const struct shale_model *model = &server->model;
	shale_id focused = shale_subspace_workspace(server, shale_focused_subspace(server));
	const uint32_t from = config_order(model, focused);
	const struct shale_workspace *beside = NULL;
	uint32_t least = 0;
	shale_for_each(struct shale_workspace, workspace, &model->workspaces) {
		if (workspace->id == focused || !is_reachable(server, workspace->id)) {
			continue;
		}
		/* The way to it, round the end. */
		uint32_t order = config_order(model, workspace->id);
		uint32_t way = forward ? order - from : from - order;
		if (beside == NULL || way < least) {
			beside = workspace;
			least = way;
		}
	}
	return beside != NULL ? beside->name : NULL;
}

shale_id shale_placement_find(struct shale_server *server, const char *name) {
	shale_id workspace = workspace_named(server, name);
	return workspace != 0 ? shale_subspace_find_for(&server->model, &server->model.now,
							workspace, server->focused_monitor)
			      : 0;
}

bool shale_placement_is_unopened(const struct shale_server *server, shale_id d) {
	const struct shale_subspace *subspace = shale_subspace_find(&server->model, d);
	return subspace != NULL && shale_subspace_is_unopened(subspace);
}

void shale_placement_open(struct shale_server *server, shale_id d) {
	if (d != 0 && shale_placement_is_unopened(server, d)) {
		shale_subspace_open(&server->model, d);
		apply(server, true);
	}
}

shale_id shale_placement_open_blank(struct shale_server *server, shale_id m) {
	shale_id shown = shale_monitor_subspace(server, m);
	if (m == 0 || shown != 0) {
		return shown;
	}
	const struct shale_arrangement *now = &server->model.now;
	shale_id window = now->focus, monitor = now->focus_monitor;
	shale_monitor_focus(&server->model, m);
	shale_workspace_fill_blank(&server->model);
	/* On a monitor that a line names: one that nobody opened so far. */
	shale_id opened = now->focus_subspace;
	shale_subspace_open(&server->model, opened);
	if (now->focus_monitor != monitor) { /* the user stays where they are */
		shale_monitor_focus(&server->model, monitor);
	}
	if (now->focus != window) {
		shale_window_focus(&server->model, window);
	}
	apply(server, true);
	shown = shale_monitor_subspace(server, m);
	/* No hidden workspace: the window joins one on another monitor. */
	return shown != 0 ? shown : opened;
}

static double minimum_ratio(struct shale_server *server, shale_id d, const char *key) {
	double ratio = shale_config_get_double_for_subspace(server, d, key, 0.1);
	return ratio < 0 ? 0 : ratio > 0.5 ? 0.5 : ratio;
}

/* A word that shale does not have is the name of a layout() function. */
static void read_layout(struct shale_server *server, shale_id d,
			struct shale_subspace_settings *settings) {
	const char *name = shale_config_get_for_subspace(server, d, "layout.default");
	int layout = SHALE_LAYOUT_TREE;
	if (name != NULL && name[0] != '\0' && !ipc_value_of(ipc_layouts, name, &layout)) {
		layout = SHALE_LAYOUT_CUSTOM;
		snprintf(settings->custom_layout, sizeof(settings->custom_layout), "%s", name);
	}
	settings->layout = (enum shale_subspace_layout)layout;
}

/* What the ends of a row leave free beside the gap that each column has. */
static int row_inset(struct shale_server *server, shale_id d) {
	return positive_or_zero(shale_config_get_int_for_subspace(server, d, "outer_gap", 0) -
				shale_config_get_int_for_subspace(server, d, "inner_gap", 0) / 2);
}

static bool tell_settings(struct shale_server *server, shale_id d) {
	const char *new_window = shale_config_get_for_subspace(server, d, "tabs.new_window");
	struct shale_subspace_settings settings = {
	    .min_width =
		shale_config_get_int_for_subspace(server, d, "layout.min_window_width", 80),
	    .min_height =
		shale_config_get_int_for_subspace(server, d, "layout.min_window_height", 60),
	    .min_width_ratio = minimum_ratio(server, d, "layout.min_window_width_ratio"),
	    .min_height_ratio = minimum_ratio(server, d, "layout.min_window_height_ratio"),
	    .column_width = shale_config_get_double_for_subspace(server, d, "columns.width", 0.5),
	    .canvas_width = shale_config_get_double_for_subspace(server, d, "canvas.width", 0.5),
	    .canvas_height = shale_config_get_double_for_subspace(server, d, "canvas.height", 1),
	    .free_placement =
		shale_config_get_bool_for_subspace(server, d, "canvas.free_placement", false),
	    .row_inset = row_inset(server, d),
	    .tabs = shale_config_get_bool_for_subspace(server, d, "tabs.enabled", false),
	    .opens_beside_tabs = new_window != NULL && strcmp(new_window, "beside") == 0,
	    .spans = shale_config_get_bool_for_subspace(server, d, "layout.span", false)};
	read_layout(server, d, &settings);
	return shale_subspace_set_settings(&server->model, d, settings);
}

/* Its client knows the size of the area of its subspace. */
static void mark_on_monitor(struct shale_server *server, struct shale_toplevel *toplevel,
			    const void *data) {
	if (shale_toplevel_monitor(server, toplevel) == *(const shale_id *)data) {
		shale_events_changed_window(toplevel);
	}
}

void shale_placement_set_area(struct shale_server *server, shale_id m, struct wlr_box area) {
	shale_monitor_set_area(&server->model, m, part_of(area, shale_monitor_box(server, m)));
	shale_placement_measure(server, m);
}

void shale_placement_measure(struct shale_server *server, shale_id m) {
	server->model.split_ratio = shale_config_get_double(server, "split_ratio", 0.5);
	bool changes = false;
	shale_for_each_subspace(d, server, m) {
		changes |= tell_settings(server, d);
	}
	if (changes) {
		shale_for_each_monitor(other, server) {
			shale_for_each_subspace(d, server, other) {
				tell_settings(server, d);
			}
		}
		shale_model_take_settings(&server->model);
		shale_events_changed(server, SHALE_EVENTS_SUBSPACES); /* maybe another layout */
	}
	for_each_window(server, mark_on_monitor, &m);
}

shale_id shale_placement_focused(struct shale_server *server) {
	return server->model.now.focus_monitor;
}

uint32_t shale_subspace_workspace(const struct shale_server *server, shale_id d) {
	const struct shale_subspace *subspace = shale_subspace_find(&server->model, d);
	return subspace != NULL ? subspace->workspace : 0;
}
