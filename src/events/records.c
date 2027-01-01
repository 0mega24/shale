// SPDX-License-Identifier: BSD-2-Clause
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <wlr/types/wlr_ext_foreign_toplevel_list_v1.h>
#include <wlr/types/wlr_output.h>

#include "events.h"
#include "input/input_devices.h"

void *shale_records_add(struct shale_records *records, uint32_t id) {
	if (records->count == records->capacity) {
		records->capacity = records->capacity == 0 ? 16 : records->capacity * 2;
		records->rows = shale_xrealloc(records->rows, records->capacity * records->size);
	}
	void *row = (char *)records->rows + records->count++ * records->size;
	memset(row, 0, records->size);
	((struct shale_record *)row)->id = id;
	return row;
}

void *shale_records_row(const struct shale_records *records, size_t i) {
	return (char *)records->rows + i * records->size;
}

void *shale_records_find(const struct shale_records *records, uint32_t id, size_t *next) {
	for (size_t n = 0; n < records->count; n++, (*next)++) {
		if (*next >= records->count) {
			*next = 0;
		}
		struct shale_record *row = shale_records_row(records, *next);
		if (row->id == id) {
			(*next)++;
			return row;
		}
	}
	return NULL;
}

#define STACK_ENTRY sizeof("4294967295,")

static const char *text_or_empty(const char *s) { return s != NULL ? s : ""; }

uint32_t shale_live_monitor(const struct shale_server *server, shale_id m) {
	return shale_monitor_live(server, m) ? m : 0;
}

/* Space for count lists of all windows. The records borrow it until the next kind is compared. */
static char *stack_space(struct shale_server *server, size_t count, size_t *size) {
	*size = ((size_t)wl_list_length(&server->capture_toplevels) + 1) * STACK_ENTRY;
	return server->events->stacks = shale_xrealloc(server->events->stacks, count * *size);
}

/* As the lookup under the pointer: the top of the scene first, and no window that hides.
 * m = NULL: the windows of all monitors. */
static void write_stack(struct shale_server *server, shale_id m, char *text) {
	*text = '\0';
	for (int i = SHALE_FX_LAYER_COUNT - 1; i >= 0; i--) {
		if (server->fx_layers[i] == NULL) {
			continue; /* a unit test has no scene */
		}
		struct wlr_scene_node *node;
		wl_list_for_each_reverse(node, &server->fx_layers[i]->children, link) {
			struct shale_toplevel *toplevel = node->data;
			if (toplevel == NULL || toplevel->scene_tree == NULL ||
			    node != &toplevel->scene_tree->node || !node->enabled ||
			    shale_toplevel_hiding(toplevel)) {
				continue;
			}
			shale_id on = shale_monitor_showing(server, toplevel);
			if (on != 0 && (m == 0 || on == m)) {
				text += snprintf(text, STACK_ENTRY, "%u,", toplevel->id);
			}
		}
	}
}

/* The monitor whose picture the output of this connector shows, 0 for none. */
static uint32_t mirrored_monitor(const struct shale_server *server, const char *connector) {
	const struct shale_output *output;
	wl_list_for_each(output, &server->outputs, link) {
		if (output->mirror_source != NULL && output->mirror_source->monitor != 0 &&
		    strcmp(output->wlr_output->name, connector) == 0) {
			return output->mirror_source->monitor;
		}
	}
	return 0;
}

static void collect_monitors(struct shale_server *server, const struct shale_records *was,
			     struct shale_records *now) {
	shale_id primary = shale_primary_monitor(server);
	size_t size, monitors = 0;
	shale_for_each_monitor(m, server) {
		monitors++;
	}
	char *stack = stack_space(server, monitors + 1, &size);
	shale_for_each_monitor(m, server) {
		const struct shale_output *output = shale_monitor_output(server, m);
		struct shale_monitor_record *r = shale_records_add(now, m);
		r->identity = shale_monitor_identity(server, m);
		r->connector = shale_monitor_connector(server, m);
		r->name = shale_monitor_label(server, m);
		r->in_use = shale_monitor_live(server, m);
		r->awake = output != NULL && output->wlr_output->enabled;
		r->primary = m == primary;
		write_stack(server, m, stack);
		r->stack = stack;
		stack += size;
		r->zoom = output != NULL ? (float)server->zoom.to : 1;
		if (output != NULL) {
			r->box = shale_monitor_box(server, m);
			r->area = shale_monitor_content_rect(server, m);
			r->window_area = shale_monitor_free_rect(server, m);
			r->mode = (struct shale_mode){output->wlr_output->width,
						      output->wlr_output->height,
						      output->wlr_output->refresh};
			r->scale = output->wlr_output->scale;
			r->transform = output->wlr_output->transform;
			r->vrr = shale_vrr_get_state(output);
			continue;
		}
		r->mirror_of = mirrored_monitor(server, r->connector);
		const struct shale_monitor_record *old = was->rows;
		for (size_t i = 0; i < was->count; i++) {
			if (old[i].head.id == m) {
				r->box = old[i].box;
				r->area = old[i].area;
				r->window_area = old[i].window_area;
				r->mode = old[i].mode;
				r->scale = old[i].scale;
				r->transform = old[i].transform;
			}
		}
	}
}

/* 0: the first one. */
static shale_id next_in_config(const struct shale_server *server, shale_id after) {
	const struct shale_subspace *last = shale_subspace_find(&server->model, after);
	const struct shale_subspace *next = NULL;
	shale_for_each(struct shale_subspace, subspace, &server->model.subspaces) {
		if ((last == NULL || subspace->order > last->order) &&
		    (next == NULL || subspace->order < next->order)) {
			next = subspace;
		}
	}
	return next != NULL ? next->id : 0;
}

static void collect_workspaces(struct shale_server *server, const struct shale_records *was,
			       struct shale_records *now) {
	(void)was;
	/* As in the config: a workspace has its place from its first subspace. */
	shale_id d = 0;
	while ((d = next_in_config(server, d)) != 0) {
		uint32_t id = shale_subspace_workspace(server, d);
		size_t next = 0;
		if (shale_records_find(now, id, &next) == NULL) {
			struct shale_workspace_record *r = shale_records_add(now, id);
			r->order = (uint32_t)now->count - 1;
			r->name = shale_subspace_name(server, d);
		}
	}
}

static void collect_subspaces_on(struct shale_server *server, shale_id m,
				 struct shale_records *now) {
	uint32_t order = 0;
	shale_for_each_subspace(d, server, m) {
		struct shale_subspace_record *r = shale_records_add(now, d);
		r->workspace = shale_subspace_workspace(server, d);
		r->monitor = shale_live_monitor(server, m);
		r->order = order++;
		r->name = shale_subspace_name(server, d);
		r->layout = shale_subspace_layout_name(server, d);
		r->shown = shale_subspace_shown(server, d) && r->monitor != 0;
	}
}

static void collect_subspaces(struct shale_server *server, const struct shale_records *was,
			      struct shale_records *now) {
	(void)was;
	shale_for_each_monitor(m, server) {
		collect_subspaces_on(server, m, now);
	}
	collect_subspaces_on(server, 0, now);
}

bool shale_window_record_read(struct shale_toplevel *toplevel, struct shale_window_record *r) {
	const struct shale_window *window = shale_toplevel_window(toplevel);
	shale_id d = shale_toplevel_subspace(toplevel);
	if (window == NULL) {
		return false; /* not mapped */
	}
	memset(r, 0, sizeof(*r)); /* records are compared as bytes, so no padding may differ */
	r->head.id = toplevel->id;
	r->title = text_or_empty(shale_toplevel_title(toplevel));
	r->app_id = text_or_empty(shale_toplevel_app_id(toplevel));
	r->overrides = toplevel->overrides;
	r->instance = text_or_empty(shale_toplevel_instance(toplevel));
	if (toplevel->ext_foreign_handle != NULL) {
		r->identifier = toplevel->ext_foreign_handle->identifier;
	}
	r->identifier = text_or_empty(r->identifier);
	r->maximized = shale_toplevel_is_maximized(toplevel);
	r->visible = shale_toplevel_is_visible(toplevel);
	r->level = toplevel->level;
	r->flags = shale_toplevel_flags(toplevel);
	r->private = toplevel->privacy != SHALE_PRIVATE_NO;
	unsigned int shown = toplevel->shown_states;
	r->recording = (shown & SHALE_SHOWN_RECORDING) != 0;
	r->keyboard_grabbed = (shown & SHALE_SHOWN_KEYBOARD_GRABBED) != 0;
	r->keeps_awake = (shown & SHALE_SHOWN_KEEPS_AWAKE) != 0;
	r->monitor_focused = (shown & SHALE_SHOWN_MONITOR_FOCUSED) != 0;
	r->unresponsive = (shown & SHALE_SHOWN_UNRESPONSIVE) != 0;
	r->pid = (uint32_t)shale_toplevel_pid(toplevel);
	r->state = window->state;
	r->parent = window->parent;
	r->fullscreen = window->fullscreen != 0;
	r->box = toplevel->box;
	if (shale_placement_is_scratchpad(toplevel)) {
		r->scratchpad = toplevel->scratchpad_profile;
		r->scratchpad_monitor =
		    r->visible ? shale_monitor_showing(toplevel->server, toplevel) : 0;
	}
	if (d == 0) {
		return true;
	}
	r->subspace = d;
	r->monitor = shale_live_monitor(toplevel->server,
					shale_toplevel_monitor(toplevel->server, toplevel));
	return true;
}

static void collect_windows(struct shale_server *server, const struct shale_records *was,
			    struct shale_records *now) {
	(void)was;
	struct shale_toplevel *toplevel;
	wl_list_for_each(toplevel, &server->capture_toplevels, capture_link) {
		struct shale_window_record r;
		if (shale_window_record_read(toplevel, &r)) {
			memcpy(shale_records_add(now, r.head.id), &r, sizeof(r));
		}
	}
}

static void collect_focus(struct shale_server *server, const struct shale_records *was,
			  struct shale_records *now) {
	(void)was;
	struct shale_focus_record *r = shale_records_add(now, 1);
	const struct shale_toplevel *toplevel = server->focused_toplevel;
	/* An X11 menu can have the focus, and is no window. */
	if (toplevel != NULL) {
		r->window = toplevel->id;
	}
	r->monitor = shale_live_monitor(server, server->focused_monitor);
	shale_id d = shale_focused_subspace(server);
	if (r->monitor != 0 && d != 0) {
		r->subspace = d;
	}
}

static void collect_stack(struct shale_server *server, const struct shale_records *was,
			  struct shale_records *now) {
	(void)was;
	size_t size;
	char *windows = stack_space(server, 1, &size);
	write_stack(server, 0, windows);
	((struct shale_stack_record *)shale_records_add(now, 1))->windows = windows;
}

static void collect_session(struct shale_server *server, const struct shale_records *was,
			    struct shale_records *now) {
	(void)was;
	struct shale_session_record *r = shale_records_add(now, 1);
	r->locked = server->session_locked && server->session_lock_acknowledged;
	r->lock_program = !server->session_locked ? 0 : server->session_lock != NULL ? 1 : 2;
	r->held_awake = shale_protocols_idle_inhibited(server);
	r->stay_awake = shale_protocols_held_by_command(server);
	r->lid_closed = server->lid_closed;
	r->tablet_mode = server->tablet_mode;
	r->on_battery = server->battery.in_use;
	r->x11_hangs = server->x11_hangs;
	r->keyboard = shale_keyboard_shown(server);
	r->idle_stage = server->idle.current_stage;
	r->chain_changes = server->binds.chain_changes;
	r->config_changes = server->config_loads + server->config_call_errors;
}

static void add_card(uint32_t window, const struct wlr_box *box, bool found, void *data) {
	struct shale_card_record *r = shale_records_add(data, window);
	r->box = *box;
	r->found = found;
}

/* NOLINTNEXTLINE(bugprone-easily-swappable-parameters) */
static void add_thumbnail(uint32_t subspace, const struct wlr_box *box, const struct wlr_box *label,
			  void *data) {
	struct shale_thumbnail_record *r = shale_records_add(data, subspace);
	r->box = *box;
	r->label = *label;
}

static void collect_thumbnails(struct shale_server *server, const struct shale_records *was,
			       struct shale_records *now) {
	(void)was;
	shale_overview_for_each_thumbnail(server, add_thumbnail, now);
}

static void collect_cards(struct shale_server *server, const struct shale_records *was,
			  struct shale_records *now) {
	(void)was;
	shale_overview_for_each_card(server, add_card, now);
}

static void collect_overview(struct shale_server *server, const struct shale_records *was,
			     struct shale_records *now) {
	(void)was;
	if (!shale_overview_is_open(server)) {
		return;
	}
	struct shale_overview_record *r = shale_records_add(now, 1);
	r->style = server->overview.style;
	r->filter = server->overview.filter;
	r->search = server->overview.search;
	r->selected = shale_overview_get_selected(server);
	r->card_move_ms = server->overview.move_ms;
}

static void collect_pick_place(struct shale_server *server, const struct shale_records *was,
			       struct shale_records *now) {
	(void)was;
	if (!server->pick_place.active) {
		return;
	}
	struct shale_pick_place_record *r = shale_records_add(now, 1);
	r->window = server->pick_place.window;
	r->step = shale_pick_place_has_target(server);
	for (int zone = 0; zone < SHALE_DROP_ZONES; zone++) {
		r->next[zone] = shale_pick_place_box(server, (enum shale_tiled_drop_zone)zone);
	}
}

static void collect_tabs(struct shale_server *server, const struct shale_records *was,
			 struct shale_records *now) {
	(void)was;
	const struct shale_model *model = &server->model;
	struct shale_toplevel *front;
	wl_list_for_each(front, &server->capture_toplevels, capture_link) {
		int order = -1, place = 0;
		if (!shale_toplevel_shows_tabs(front)) {
			continue;
		}
		const int count = shale_toplevel_count_tabs(front, &order);
		const struct wlr_box row = shale_toplevel_tabs_box(front, front->box);
		const shale_id cell = shale_toplevel_window(front)->node;
		shale_id tab = shale_node_next_tab(model, cell, 0, true);
		for (; tab != 0; tab = shale_node_next_tab(model, cell, tab, true)) {
			struct shale_tab_record *r = shale_records_add(now, tab);
			r->group = cell;
			r->order = (uint32_t)place;
			r->box = shale_tab_box(row, place++, count);
			r->shown = tab == front->id;
		}
	}
}

static void collect_devices(struct shale_server *server, const struct shale_records *was,
			    struct shale_records *now) {
	(void)was;
	const struct input_record *record;
	if (server->input_state == NULL) {
		return;
	}
	wl_list_for_each_reverse(record, &server->input_state->devices, link) {
		if (!record->is_virtual) {
			struct shale_device_record *r = shale_records_add(now, record->id);
			r->name = record->device->name != NULL ? record->device->name : "";
			r->identity = record->identity;
			r->type = shale_input_device_type(record->device);
			r->active = record->active;
		}
	}
}

static const struct ipc_name lock_programs[] = {
    {0, "none"}, {1, "running"}, {2, "gone"}, {0, NULL}};
static const struct ipc_name pick_place_steps[] = {{0, "target"}, {1, "edge"}, {0, NULL}};
static const struct ipc_name pick_place_keys[] = {
    {SHALE_DROP_WEST, "h"},
    {SHALE_DROP_SOUTH, "j"},
    {SHALE_DROP_NORTH, "k"},
    {SHALE_DROP_EAST, "l"},
    {SHALE_DROP_CENTER, "space"},
    {SHALE_DROP_TABS, "t"},
    {0, NULL},
};

#define FIELD(record, member, kind)                                                                \
	{#member, offsetof(struct shale_##record##_record, member),                                \
	 sizeof(((struct shale_##record##_record *)NULL)->member), SHALE_FIELD_##kind, NULL}
#define WORDS(record, member, kind, words)                                                         \
	{#member, offsetof(struct shale_##record##_record, member),                                \
	 sizeof(((struct shale_##record##_record *)NULL)->member), SHALE_FIELD_##kind, words}

#define NAMED(record, member, kind, name)                                                          \
	{name, offsetof(struct shale_##record##_record, member),                                   \
	 sizeof(((struct shale_##record##_record *)NULL)->member), SHALE_FIELD_##kind, NULL}

static const struct shale_record_field monitor_fields[] = {
    FIELD(monitor, identity, TEXT),   FIELD(monitor, connector, TEXT),
    FIELD(monitor, name, TEXT),	      FIELD(monitor, stack, IDS),
    FIELD(monitor, in_use, BOOL),     FIELD(monitor, mirror_of, ID),
    FIELD(monitor, awake, BOOL),      FIELD(monitor, primary, BOOL),
    FIELD(monitor, box, BOX),	      FIELD(monitor, area, BOX),
    FIELD(monitor, window_area, BOX), FIELD(monitor, mode, MODE),
    FIELD(monitor, scale, SCALE),     FIELD(monitor, transform, TRANSFORM),
    FIELD(monitor, vrr, VRR),	      FIELD(monitor, zoom, SCALE),
};
static const struct shale_record_field workspace_fields[] = {
    FIELD(workspace, name, TEXT),
    FIELD(workspace, order, NUMBER),
};
static const struct shale_record_field subspace_fields[] = {
    FIELD(subspace, name, TEXT),  FIELD(subspace, layout, TEXT),  FIELD(subspace, workspace, ID),
    FIELD(subspace, monitor, ID), FIELD(subspace, order, NUMBER), FIELD(subspace, shown, BOOL),
};
static const struct shale_record_field window_fields[] = {
    FIELD(window, title, TEXT),
    FIELD(window, app_id, TEXT),
    FIELD(window, identifier, TEXT),
    FIELD(window, instance, TEXT),
    FIELD(window, scratchpad, NAME),
    FIELD(window, overrides, OPTIONS),
    FIELD(window, scratchpad_monitor, ID),
    FIELD(window, subspace, ID),
    FIELD(window, monitor, ID),
    FIELD(window, parent, ID),
    WORDS(window, state, WORD, ipc_window_states),
    FIELD(window, fullscreen, BOOL),
    FIELD(window, maximized, BOOL),
    FIELD(window, visible, BOOL),
    FIELD(window, box, BOX),
    WORDS(window, level, WORD, ipc_levels),
    WORDS(window, flags, FLAGS, ipc_node_flags),
    FIELD(window, private, BOOL),
    FIELD(window, recording, BOOL),
    FIELD(window, keyboard_grabbed, BOOL),
    FIELD(window, keeps_awake, BOOL),
    FIELD(window, monitor_focused, BOOL),
    FIELD(window, unresponsive, BOOL),
    FIELD(window, pid, NUMBER),
};
static const struct shale_record_field focus_fields[] = {
    FIELD(focus, window, ID),
    FIELD(focus, monitor, ID),
    FIELD(focus, subspace, ID),
};

static const struct shale_record_field stack_fields[] = {
    FIELD(stack, windows, IDS),
};

static const struct shale_record_field session_fields[] = {
    FIELD(session, locked, BOOL),
    WORDS(session, lock_program, WORD, lock_programs),
    NAMED(session, x11_hangs, NUMBER, "xwayland_hangs"),
    NAMED(session, idle_stage, IDLE, "idle"),
    FIELD(session, held_awake, BOOL),
    FIELD(session, stay_awake, BOOL),
    FIELD(session, keyboard, KEYBOARD),
    FIELD(session, lid_closed, BOOL),
    FIELD(session, tablet_mode, BOOL),
    FIELD(session, on_battery, BOOL),
    NAMED(session, chain_changes, CHAIN, "chain"),
    NAMED(session, config_changes, CONFIG, "config"),
};

static const struct shale_record_field card_fields[] = {
    FIELD(card, box, BOX),
    FIELD(card, found, BOOL),
};
static const struct shale_record_field thumbnail_fields[] = {
    FIELD(thumbnail, box, BOX),
    FIELD(thumbnail, label, BOX),
};
static const struct shale_record_field overview_fields[] = {
    FIELD(overview, style, TEXT),	   FIELD(overview, filter, TEXT),
    FIELD(overview, search, TEXT),	   FIELD(overview, selected, ID),
    FIELD(overview, card_move_ms, NUMBER),
};

static const struct shale_record_field pick_place_fields[] = {
    FIELD(pick_place, window, ID),
    WORDS(pick_place, step, WORD, pick_place_steps),
    WORDS(pick_place, next, NEXT, pick_place_keys),
};

static const struct shale_record_field device_fields[] = {
    FIELD(device, name, TEXT),
    FIELD(device, identity, TEXT),
    FIELD(device, type, TEXT),
    FIELD(device, active, BOOL),
};
static const struct shale_record_field tab_fields[] = {
    FIELD(tab, group, ID),
    FIELD(tab, order, NUMBER),
    FIELD(tab, box, BOX),
    FIELD(tab, shown, BOOL),
};

#define TYPE(word, single, collect)                                                                \
	{#word,		sizeof(struct shale_##word##_record),                                      \
	 word##_fields, sizeof(word##_fields) / sizeof(word##_fields[0]),                          \
	 single,	collect}

const struct shale_record_type shale_record_types[SHALE_RECORD_KINDS] = {
    [SHALE_RECORD_MONITOR] = TYPE(monitor, false, collect_monitors),
    [SHALE_RECORD_WORKSPACE] = TYPE(workspace, false, collect_workspaces),
    [SHALE_RECORD_SUBSPACE] = TYPE(subspace, false, collect_subspaces),
    [SHALE_RECORD_WINDOW] = TYPE(window, false, collect_windows),
    [SHALE_RECORD_FOCUS] = TYPE(focus, true, collect_focus),
    [SHALE_RECORD_SESSION] = TYPE(session, true, collect_session),
    [SHALE_RECORD_CARD] = TYPE(card, false, collect_cards),
    [SHALE_RECORD_THUMBNAIL] = TYPE(thumbnail, false, collect_thumbnails),
    [SHALE_RECORD_OVERVIEW] = TYPE(overview, true, collect_overview),
    [SHALE_RECORD_STACK] = TYPE(stack, true, collect_stack),
    [SHALE_RECORD_PICK_PLACE] = TYPE(pick_place, true, collect_pick_place),
    [SHALE_RECORD_TAB] = TYPE(tab, false, collect_tabs),
    [SHALE_RECORD_DEVICE] = TYPE(device, false, collect_devices),
};
