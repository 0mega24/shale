// SPDX-License-Identifier: BSD-2-Clause
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "events.h"

static char **string_of(const struct shale_record_field *field, void *row) {
	return (char **)((char *)row + field->offset);
}

/* The new record gets its own strings, the old one's where they are equal: after this, two records
 * are equal when their bytes are. */
static void own_strings(const struct shale_record_type *type, void *was, void *now) {
	for (size_t i = 0; i < type->field_count && type->fields[i].kind <= SHALE_FIELD_IDS; i++) {
		char **to = string_of(&type->fields[i], now);
		char *old = was != NULL ? *string_of(&type->fields[i], was) : NULL;
		if (*to == NULL) {
			continue;
		}
		if (old != NULL && strcmp(old, *to) == 0) {
			*to = old;
			continue;
		}
		size_t length = strlen(*to) + 1;
		*to = memcpy(shale_xmalloc(length), *to, length);
	}
}

/* The name of the first difference, or NULL. */
static const char *find_difference(const struct shale_record_type *type, const char *was,
				   const char *now) {
	if (was == NULL) {
		return "is new";
	}
	if (memcmp(was, now, type->size) == 0) {
		return NULL;
	}
	for (size_t i = 0; i < type->field_count; i++) {
		const struct shale_record_field *field = &type->fields[i];
		if (memcmp(was + field->offset, now + field->offset, field->size) != 0) {
			return field->name;
		}
	}
	return NULL;
}

/* Frees the strings of a record, but not those that the new one took over. */
static void free_strings(const struct shale_record_type *type, void *row, void *now) {
	for (size_t i = 0; i < type->field_count && type->fields[i].kind <= SHALE_FIELD_IDS; i++) {
		char *string = *string_of(&type->fields[i], row);
		if (now == NULL || *string_of(&type->fields[i], now) != string) {
			free(string);
		}
	}
}

/* When a subspace changes, windows can be on another monitor in the same place, and nobody marks
 * each of them. In a row or on a canvas over several monitors these can be of another subspace. */
static void move_windows(struct shale_events *events) {
	const struct shale_model *model = &events->server->model;
	struct shale_records *windows = &events->records[SHALE_RECORD_WINDOW];
	for (size_t i = 0; i < windows->count; i++) {
		struct shale_window_record *window = shale_records_row(windows, i);
		const struct shale_window *own = shale_window_find(model, window->head.id);
		if (own == NULL || own->subspace == 0) {
			continue;
		}
		uint32_t monitor = shale_live_monitor(
		    events->server, model->now.windows[shale_id_row(own->id)].monitor);
		if (window->monitor != monitor) {
			window->monitor = monitor;
			window->head.revision = events->revision + 1;
		}
	}
}

static void require_mark(bool marked, const struct shale_record_type *type, uint32_t id,
			 const char *what) {
	if (!marked) {
		shale_log_error(
		    "events: %s %u changed (%s), and nobody called shale_events_changed",
		    type->name, id, what);
		abort();
	}
}

/* Takes the strings that the new record needs from the old one, and tells what changed. */
static void compare_record(struct shale_events *events, enum shale_record_kind kind, bool marked,
			   struct shale_record *was, struct shale_record *now) {
	const struct shale_record_type *type = &shale_record_types[kind];
	if (was != NULL) {
		now->revision = was->revision;
	}
	own_strings(type, was, now);
	const char *what = find_difference(type, (char *)was, (char *)now);
	if (what == NULL) {
		return;
	}
	require_mark(marked, type, now->id, what);
	now->revision = events->revision + 1;
	events->changed = true;
	if (kind == SHALE_RECORD_MONITOR) {
		const struct shale_monitor_record *old = (void *)was, *monitor = (void *)now;
		if (monitor->primary && (old == NULL || !old->primary)) {
			shale_session_lock_focus_primary(events->server);
		}
	} else if (kind == SHALE_RECORD_SUBSPACE) {
		move_windows(events);
	}
	if (was != NULL) {
		free_strings(type, was, now);
	}
}

/* Compares all records of a kind. */
static void compare_kind(struct shale_events *events, enum shale_record_kind kind, bool marked) {
	const struct shale_record_type *type = &shale_record_types[kind];
	struct shale_records *was = &events->records[kind], *now = &events->spare[kind];
	now->count = 0;
	if (events->followed || !(SHALE_EVENTS_ON_DEMAND & (1U << kind))) {
		type->collect(events->server, was, now);
	}
	size_t next = 0;
	for (size_t i = 0; i < now->count; i++) {
		struct shale_record *row = shale_records_row(now, i);
		struct shale_record *old = shale_records_find(was, row->id, &next);
		compare_record(events, kind, marked, old, row);
		if (old != NULL) {
			old->id = 0;
		}
	}
	for (size_t i = 0; i < was->count; i++) {
		struct shale_record *row = shale_records_row(was, i);
		if (row->id != 0) {
			require_mark(marked, type, row->id, "is gone");
			events->changed = true;
			free_strings(type, row, NULL);
		}
	}
	struct shale_records swap = *was;
	*was = *now;
	*now = swap;
}

/* A turn changes few of the windows, and to read all of them costs too much. */
static void compare_window(struct shale_events *events, const struct changed_window *marked,
			   size_t *next) {
	struct shale_records *records = &events->records[SHALE_RECORD_WINDOW];
	struct shale_window_record now, *was;
	was = shale_records_find(records, marked->id, next);
	if (marked->toplevel != NULL && shale_window_record_read(marked->toplevel, &now)) {
		compare_record(events, SHALE_RECORD_WINDOW, true, (void *)was, &now.head);
		if (was == NULL) {
			was = shale_records_add(records, now.head.id);
		}
		memcpy(was, &now, sizeof(now));
	} else if (was != NULL) {
		events->changed = true;
		free_strings(&shale_record_types[SHALE_RECORD_WINDOW], was, NULL);
		memmove(was, shale_records_row(records, --records->count), sizeof(now));
	}
}

/* What follows the windows and the input. True: something was behind. */
static bool update_followers(struct shale_server *server) {
	bool changed = shale_popups_update(server);
	changed |= shale_pick_place_update(server);
	changed |= shale_input_method_update_popups(server);
	changed |= shale_transient_seats_update(server);
	changed |= shale_shown_states_update(server);
	return shale_protocols_update_idle(server) || changed;
}

/* Before the records are compared. */
static void update_marked(struct shale_events *events) {
	struct shale_toplevel *toplevel;
	/* First: a window that gets or loses the keyboard of such a seat has news too. */
	shale_transient_seats_update(events->server);
	/* Any tile that gets newer ends it, also below fullscreen, where no box changes. */
	wl_list_for_each(toplevel, &events->server->capture_toplevels, capture_link) {
		if (toplevel->told_maximized != shale_toplevel_is_maximized(toplevel)) {
			shale_events_changed_window(toplevel);
		}
	}
	if (events->marked & (SHALE_EVENTS_MONITORS | SHALE_EVENTS_SUBSPACES)) {
		wl_list_for_each(toplevel, &events->server->capture_toplevels, capture_link) {
			shale_toplevel_update(toplevel);
		}
	}
	/* The list can grow here. */
	for (size_t i = 0; i < events->window_count; i++) {
		if (events->windows[i].toplevel != NULL) {
			shale_toplevel_update(events->windows[i].toplevel);
		}
	}
	update_followers(events->server);
}

/* When the first one starts to follow or the last one stops, these records come or go. */
static void update_followed(struct shale_events *events) {
	bool followed =
	    events->watchers > 0 || shale_lua_has_hook(events->server, SHALE_EVENTS_ON_DEMAND);
	if (followed != events->followed) {
		events->followed = followed;
		events->marked |= SHALE_EVENTS_ON_DEMAND;
	}
}

static void take_turn(struct shale_events *events) {
	shale_resizes_settle(events->server); /* it can hide a window */
	update_marked(events);
	update_followed(events);
	/* These are few, and any other change can move the focus, change a stack, move a row of
	 * tabs or change what a key of a move takes. */
	unsigned int marked = events->marked | SHALE_EVENTS_FOCUS | SHALE_EVENTS_STACK |
			      SHALE_EVENTS_MONITORS | SHALE_EVENTS_PICK_PLACE | SHALE_EVENTS_TABS;
	events->marked = 0;
	events->idle = NULL;
	for (int kind = 0; kind < SHALE_RECORD_KINDS; kind++) {
		if (marked & (1U << kind)) {
			compare_kind(events, kind, true);
		}
	}
	size_t next = 0;
	for (size_t i = 0; i < events->window_count; i++) {
		if (events->windows[i].toplevel != NULL) {
			events->windows[i].toplevel->events_marked = false;
		}
		compare_window(events, &events->windows[i], &next);
	}
	events->window_count = 0;
	if (events->changed) {
		events->changed = false;
		events->revision++;
		shale_workspaces_schedule(events->server);
	}
	shale_private_end_turn(events->server);
	shale_stream_publish(events); /* also without a change: a command can wait for its answer */
}

static void end_turn(void *data) {
	struct shale_events *events = data;
	take_turn(events);
	shale_lua_run_hooks(events->server, true);
	if (events->idle != NULL) {
		/* What a hook changed is a turn of its own and calls no hook, or it could go on
		 * for ever. */
		wl_event_source_remove(events->idle);
		take_turn(events);
		shale_lua_run_hooks(events->server, false);
	}
}

/* libwayland calls this after each turn, when all idle sources ran. */
static int check_turn(void *data) {
	struct shale_events *events = data;
	for (int kind = 0; kind < SHALE_RECORD_KINDS; kind++) {
		compare_kind(events, kind, false);
	}
	struct shale_toplevel *toplevel;
	wl_list_for_each(toplevel, &events->server->capture_toplevels, capture_link) {
		if (shale_toplevel_update(toplevel)) {
			shale_log_error("events: window %u changed for its client or the bars, and "
					"nobody called shale_events_changed",
					toplevel->id);
			abort();
		}
	}
	if (update_followers(events->server)) {
		shale_log_error(
		    "events: what follows the windows (update_followers) is behind, and nobody "
		    "called shale_events_changed");
		abort();
	}
	return 0;
}

static void want_end_turn(struct shale_events *events) {
	if (events->idle == NULL) {
		events->idle = wl_event_loop_add_idle(
		    wl_display_get_event_loop(events->server->wl_display), end_turn, events);
	}
}

void shale_events_changed(struct shale_server *server, unsigned int kinds) {
	if (server->events != NULL) {
		server->events->marked |= kinds;
		want_end_turn(server->events);
	}
}

void shale_events_changed_window(struct shale_toplevel *toplevel) {
	if (toplevel == NULL || toplevel->events_marked || toplevel->server->events == NULL) {
		return;
	}
	struct shale_events *events = toplevel->server->events;
	if (events->window_count == events->window_capacity) {
		events->window_capacity =
		    events->window_capacity == 0 ? 16 : events->window_capacity * 2;
		events->windows = shale_xrealloc(events->windows, events->window_capacity *
								      sizeof(*events->windows));
	}
	events->windows[events->window_count++] = (struct changed_window){toplevel->id, toplevel};
	toplevel->events_marked = true;
	want_end_turn(events);
}

void shale_events_changed_windows(struct shale_server *server) {
	struct shale_toplevel *toplevel;
	if (server->events == NULL) {
		return;
	}
	wl_list_for_each(toplevel, &server->capture_toplevels, capture_link) {
		shale_events_changed_window(toplevel);
	}
}

void shale_events_forget_window(struct shale_toplevel *toplevel) {
	struct shale_events *events = toplevel->server->events;
	for (size_t i = 0; toplevel->events_marked && events != NULL && i < events->window_count;
	     i++) {
		if (events->windows[i].toplevel == toplevel) {
			events->windows[i].toplevel = NULL;
		}
	}
}

void shale_events_init(struct shale_server *server) {
	struct shale_events *events = shale_xcalloc(1, sizeof(*events));
	events->server = server;
	server->events = events;
	for (int kind = 0; kind < SHALE_RECORD_KINDS; kind++) {
		events->records[kind].size = events->spare[kind].size =
		    shale_record_types[kind].size;
	}
	shale_events_changed(server, (1U << SHALE_RECORD_KINDS) - 1);
	const char *check = getenv("SHALE_CHECK_MODEL");
	if (check != NULL && strcmp(check, "1") == 0) {
		events->check = wl_event_loop_add_timer(
		    wl_display_get_event_loop(server->wl_display), check_turn, events);
		wl_event_source_check(events->check);
	}
}

void shale_events_finish(struct shale_server *server) {
	struct shale_events *events = server->events;
	if (events == NULL) {
		return;
	}
	shale_stream_finish(server);
	server->events = NULL;
	if (events->idle != NULL) {
		wl_event_source_remove(events->idle);
	}
	if (events->check != NULL) {
		wl_event_source_remove(events->check);
	}
	for (int kind = 0; kind < SHALE_RECORD_KINDS; kind++) {
		const struct shale_record_type *type = &shale_record_types[kind];
		for (size_t i = 0; i < events->records[kind].count; i++) {
			free_strings(type, shale_records_row(&events->records[kind], i), NULL);
		}
		free(events->records[kind].rows);
		free(events->spare[kind].rows);
	}
	free(events->windows);
	free(events->stacks);
	free(events);
}
