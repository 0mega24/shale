// SPDX-License-Identifier: BSD-2-Clause
#ifndef SHALE_EVENTS_RECORDS_H
#define SHALE_EVENTS_RECORDS_H

#include "shale.h"

/* What shale tells others about its state, in the words of docs/roadmap.md: one record for each
 * screen, workspace, section and window. The strings of a new record are borrowed from the live
 * state. */

/* Each record starts with it. */
struct shale_record {
	uint32_t id;
	uint64_t revision; /* of the turn that changed the record last */
};

struct shale_screen_record {
	struct shale_record head;
	const char *identity, *connector, *name, *role;
	bool connected;
	struct wlr_box box, area; /* of the last time that it was connected, as the next line */
	float scale;
	enum wl_output_transform transform;
};

/* A group, or a desktop that is in no group. */
struct shale_workspace_record {
	struct shale_record head;
	const char *name;
};

struct shale_section_record {
	struct shale_record head;
	uint32_t workspace;
	uint32_t screen; /* 0 = parked */
	uint32_t order;	 /* on its screen */
	const char *name;
	enum shale_desktop_layout layout;
	bool shown;
};

enum shale_window_record_mode {
	SHALE_MODE_TILED,
	SHALE_MODE_PSEUDO_TILED,
	SHALE_MODE_FLOATING,
	SHALE_MODE_SCRATCH,
};

struct shale_window_record {
	struct shale_record head;
	uint32_t section; /* 0 = scratch */
	uint32_t node;	  /* what a command takes, until stage 6; 0 = scratch */
	const char *title, *app_id;
	enum shale_window_record_mode mode;
	bool fullscreen, maximized;
	struct wlr_box box;
	enum shale_layer layer;
	unsigned int flags; /* enum shale_node_flag */
};

enum shale_record_kind {
	SHALE_RECORD_SCREEN,
	SHALE_RECORD_WORKSPACE,
	SHALE_RECORD_SECTION,
	SHALE_RECORD_WINDOW,
	SHALE_RECORD_KINDS,
};

struct shale_records {
	void *rows;
	size_t size; /* of a row */
	size_t count, capacity;
};

struct shale_record_field {
	const char *name;
	size_t offset, size;
	bool string;
};

struct shale_record_type {
	const char *name;
	size_t size;
	const struct shale_record_field *fields; /* all but the head; strings first */
	size_t field_count;

	/* Adds a record for each object of the live state. was: the records before. */
	void (*collect)(struct shale_server *server, const struct shale_records *was,
			struct shale_records *now);
};

/* A new empty record. */
void *shale_records_add(struct shale_records *records, uint32_t id);
void *shale_records_row(const struct shale_records *records, size_t i);
/* The order of the objects rarely changes, so the search goes on at *next, after the last hit. */
void *shale_records_find(const struct shale_records *records, uint32_t id, size_t *next);
/* False when the window has no record, because it is not mapped. */
bool shale_window_record_read(struct shale_toplevel *toplevel, struct shale_window_record *r);

extern const struct shale_record_type shale_record_types[SHALE_RECORD_KINDS];

#endif
