// SPDX-License-Identifier: BSD-2-Clause
/* What the files of src/events/ share. */
#ifndef SHALE_EVENTS_EVENTS_H
#define SHALE_EVENTS_EVENTS_H

#include <sys/types.h>

#include "records.h"

struct yyjson_val;
struct yyjson_mut_doc;

/* These have records only while a client of the stream or a hook follows them. */
#define SHALE_EVENTS_ON_DEMAND                                                                     \
	(SHALE_EVENTS_CARDS | SHALE_EVENTS_THUMBNAILS | SHALE_EVENTS_OVERVIEW)

struct changed_window {
	uint32_t id;
	struct shale_toplevel *toplevel; /* NULL = destroyed since */
};

struct shale_events {
	struct shale_server *server;
	uint64_t revision; /* goes up with each turn that changed a record */
	bool changed;	   /* in this turn */
	struct shale_records records[SHALE_RECORD_KINDS]; /* of the last compare step */
	struct shale_records spare[SHALE_RECORD_KINDS];	  /* keeps its memory for the next one */
	unsigned int marked;				  /* bits of enum shale_record_kind */
	struct changed_window *windows;			  /* each marked window once */
	size_t window_count, window_capacity;
	char *stacks;  /* what the records of the kind that is compared borrow */
	int watchers;  /* clients of the stream that get the state */
	bool followed; /* there are records of SHALE_EVENTS_ON_DEMAND */
	struct wl_event_source *idle, *check;
	struct shale_stream *stream; /* NULL: not started */
};

/* The ids that a client got, so that it can be told which are gone. */
struct shale_known_ids {
	uint32_t *ids;
	size_t count, capacity;
};

/* Each gives one line of JSON, which the caller frees. A patch has
 * what changed after the revision "since", and is NULL when that is nothing. */
char *shale_hello_message(size_t *length);
char *shale_error_message(const char *message, size_t *length);
char *shale_full_message(const struct shale_events *events, size_t *length);
char *shale_patch_message(const struct shale_events *events, uint64_t since,
			  const struct shale_known_ids *known, size_t *length);
/* The answer to a command. Its revision is known at the end of the turn, and the second one frees
 * the first. */
struct yyjson_mut_doc *shale_done_message(struct yyjson_val *id, bool ok, const char *text);
char *shale_done_line(struct yyjson_mut_doc *done, uint64_t revision, size_t *length);
void shale_known_ids_update(const struct shale_events *events, struct shale_known_ids *known);
void shale_known_ids_finish(struct shale_known_ids *known);

/* The object of a record. */
struct yyjson_mut_val *shale_record_value(struct yyjson_mut_doc *doc,
					  const struct shale_events *events,
					  const struct shale_record_type *type,
					  const struct shale_record *record);

/* Any bytes as valid UTF-8, cut at SHALE_PROTOCOL_STRING_MAX. */
struct yyjson_mut_val *shale_text_value(struct yyjson_mut_doc *doc, const char *text);
struct yyjson_mut_val *shale_idle_value(struct yyjson_mut_doc *doc, struct shale_server *server);
struct yyjson_mut_val *shale_chain_value(struct yyjson_mut_doc *doc, struct shale_server *server);
struct yyjson_mut_val *shale_keyboard_value(struct yyjson_mut_doc *doc, struct shale_server *server,
					    const struct shale_keyboard_shown *shown);
struct yyjson_mut_val *shale_config_value(struct yyjson_mut_doc *doc, struct shale_server *server);

void shale_stream_finish(struct shale_server *server);
/* Sends the last turn to the clients of the stream. */
void shale_stream_publish(struct shale_events *events);

/* The socket in the runtime folder, or -1. path: where it is; another live shale keeps the plain
 * name. */
int shale_stream_listen(char *path, size_t path_size);

#endif
