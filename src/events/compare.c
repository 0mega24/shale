// SPDX-License-Identifier: BSD-2-Clause
#include <stdlib.h>
#include <string.h>

#include "events/records.h"

struct marked_window {
	uint32_t id;
	struct shale_toplevel *toplevel; /* NULL = destroyed since */
};

struct shale_events {
	struct shale_server *server;
	struct shale_records records[SHALE_RECORD_KINDS]; /* of the last compare step */
	struct shale_records spare[SHALE_RECORD_KINDS];	  /* keeps its memory for the next one */
	unsigned int marked;				  /* bits of enum shale_record_kind */
	struct marked_window *windows;			  /* each marked window once */
	size_t window_count, window_capacity;
	struct wl_event_source *idle, *check;
};

static uint32_t *row_at(const struct shale_records *records, size_t i) {
	return (uint32_t *)((char *)records->rows +
			    i * records->size); /* a record starts with its id */
}

/* The order of the objects rarely changes, so the search goes on after the last hit. */
static void *find(const struct shale_records *records, uint32_t id, size_t *next) {
	for (size_t n = 0; n < records->count; n++, (*next)++) {
		if (*next >= records->count) {
			*next = 0;
		}
		uint32_t *row = row_at(records, *next);
		if (*row == id) {
			(*next)++;
			return row;
		}
	}
	return NULL;
}

static char **string_of(const struct shale_record_field *field, void *row) {
	return (char **)((char *)row + field->offset);
}

/* The new record gets its own strings, the old one's where they are equal: after this, two records
 * are equal when their bytes are. */
static void own_strings(const struct shale_record_type *type, void *was, void *now) {
	for (size_t i = 0; i < type->field_count && type->fields[i].string; i++) {
		char **to = string_of(&type->fields[i], now);
		if (was != NULL && strcmp(*string_of(&type->fields[i], was), *to) == 0) {
			*to = *string_of(&type->fields[i], was);
			continue;
		}
		size_t length = strlen(*to) + 1;
		*to = memcpy(shale_xmalloc(length), *to, length);
	}
}

/* The name of the first difference, or NULL. */
static const char *difference(const struct shale_record_type *type, const char *was,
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
	for (size_t i = 0; i < type->field_count && type->fields[i].string; i++) {
		char *string = *string_of(&type->fields[i], row);
		if (now == NULL || *string_of(&type->fields[i], now) != string) {
			free(string);
		}
	}
}

static void send_geometry(struct shale_server *server, const struct shale_screen_record *was,
			  const struct shale_screen_record *now) {
	if (!now->connected || (was != NULL && wlr_box_equal(&now->box, &was->box) &&
				wlr_box_equal(&now->area, &was->area) && now->scale == was->scale &&
				now->transform == was->transform)) {
		return;
	}
	struct shale_event e = {.type = EVENT_MONITOR_GEOMETRY,
				.monitor_id = now->id,
				.geometry = now->box,
				.content = now->area};
	shale_ipc_emit(server, &e);
}

static void require_mark(bool marked, const struct shale_record_type *type, uint32_t id,
			 const char *what) {
	if (!marked) {
		shale_log_error("events: %s %u changed (%s), and nobody called shale_events_mark",
				type->name, id, what);
		abort();
	}
}

/* Takes the strings that the new record needs from the old one, and tells what changed. */
static void compare_record(struct shale_events *events, enum shale_record_kind kind, bool marked,
			   uint32_t *was, uint32_t *now) {
	const struct shale_record_type *type = &shale_record_types[kind];
	own_strings(type, was, now);
	const char *what = difference(type, (char *)was, (char *)now);
	if (what == NULL) {
		return;
	}
	require_mark(marked, type, *now, what);
	if (kind == SHALE_RECORD_SCREEN) {
		send_geometry(events->server, (void *)was, (void *)now);
	}
	if (was != NULL) {
		free_strings(type, was, now);
	}
}

/* Compares all records of a kind. */
static void compare(struct shale_events *events, enum shale_record_kind kind, bool marked) {
	const struct shale_record_type *type = &shale_record_types[kind];
	struct shale_records *was = &events->records[kind], *now = &events->spare[kind];
	now->count = 0;
	type->collect(events->server, was, now);
	size_t next = 0;
	for (size_t i = 0; i < now->count; i++) {
		uint32_t *row = row_at(now, i);
		uint32_t *old = find(was, *row, &next);
		compare_record(events, kind, marked, old, row);
		if (old != NULL) {
			*old = 0;
		}
	}
	for (size_t i = 0; i < was->count; i++) {
		uint32_t *row = row_at(was, i);
		if (*row != 0) {
			require_mark(marked, type, *row, "is gone");
			free_strings(type, row, NULL);
		}
	}
	struct shale_records swap = *was;
	*was = *now;
	*now = swap;
}

/* A turn changes few of the windows, and to read all of them costs too much. */
static void compare_window(struct shale_events *events, const struct marked_window *marked,
			   size_t *next) {
	struct shale_records *records = &events->records[SHALE_RECORD_WINDOW];
	struct shale_window_record now, *was;
	was = find(records, marked->id, next);
	if (marked->toplevel != NULL && shale_window_record_read(marked->toplevel, &now)) {
		compare_record(events, SHALE_RECORD_WINDOW, true, (void *)was, &now.id);
		if (was == NULL) {
			was = shale_records_add(records, now.id);
		}
		memcpy(was, &now, sizeof(now));
	} else if (was != NULL) {
		free_strings(&shale_record_types[SHALE_RECORD_WINDOW], was, NULL);
		memmove(was, row_at(records, --records->count), sizeof(now));
	}
}

static void end_turn(void *data) {
	struct shale_events *events = data;
	unsigned int marked = events->marked;
	events->marked = 0;
	events->idle = NULL;
	for (int kind = 0; kind < SHALE_RECORD_KINDS; kind++) {
		if (marked & (1U << kind)) {
			compare(events, kind, true);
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
}

/* libwayland calls this after each turn, when all idle sources ran. */
static int check_turn(void *data) {
	struct shale_events *events = data;
	for (int kind = 0; kind < SHALE_RECORD_KINDS; kind++) {
		compare(events, kind, false);
	}
	return 0;
}

static void want_end_turn(struct shale_events *events) {
	if (events->idle == NULL) {
		events->idle = wl_event_loop_add_idle(
		    wl_display_get_event_loop(events->server->wl_display), end_turn, events);
	}
}

void shale_events_mark(struct shale_server *server, unsigned int kinds) {
	if (server->events != NULL) {
		server->events->marked |= kinds;
		want_end_turn(server->events);
	}
}

void shale_events_mark_window(struct shale_toplevel *toplevel) {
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
	events->windows[events->window_count++] = (struct marked_window){toplevel->id, toplevel};
	toplevel->events_marked = true;
	want_end_turn(events);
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
	shale_events_mark(server, (1U << SHALE_RECORD_KINDS) - 1);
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
			free_strings(type, row_at(&events->records[kind], i), NULL);
		}
		free(events->records[kind].rows);
		free(events->spare[kind].rows);
	}
	free(events->windows);
	free(events);
}
