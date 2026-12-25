// SPDX-License-Identifier: BSD-2-Clause
#ifndef SHALE_EVENTS_RECORDS_H
#define SHALE_EVENTS_RECORDS_H

#include "shale.h"

/* What shale tells others about its state, in the words of docs/roadmap.md: one record for each
 * monitor, workspace, subspace, window, tab and card of the Overview, and one for the focus, the
 * stack, the session, the open Overview and a move with the keys. The strings of a new record are
 * borrowed from the live state. */

/* Each record starts with it. */
struct shale_record {
	uint32_t id;
	uint64_t revision; /* of the turn that changed the record last */
};

/* All 0 when it was never seen. */
struct shale_mode {
	int width, height;
	int refresh; /* mHz; 0 = not known */
};

struct shale_monitor_record {
	struct shale_record head;
	const char *identity, *connector, *name;
	uint32_t mirror_of; /* the monitor whose picture it shows */
	const char *stack; /* the ids of its shown windows with a comma between them, front first */
	bool in_use, awake, primary; /* awake: not asleep by idle or by a power client */
	struct wlr_box box, area;    /* of the last time that it was connected, as the next lines */
	struct wlr_box window_area;  /* the area without the room of the bars */
	struct shale_mode mode;
	float scale;
	enum wl_output_transform transform;
	struct shale_vrr_state vrr;
	float zoom;
};

/* What a number key shows. */
struct shale_workspace_record {
	struct shale_record head;
	uint32_t order; /* in the config */
	const char *name;
};

struct shale_subspace_record {
	struct shale_record head;
	uint32_t workspace;
	uint32_t monitor; /* 0 = parked */
	uint32_t order;	  /* on its monitor */
	const char *name;
	const char *layout;
	bool shown;
};

struct shale_window_record {
	struct shale_record head;
	uint32_t subspace; /* 0 = scratchpad */
	uint32_t monitor;  /* 0 = scratchpad, or its subspace is parked */
	uint32_t parent;   /* the window that it is a dialog of, or 0 */
	const char *title, *app_id, *identifier, *instance;
	const char *scratchpad;	     /* its name, NULL outside of it */
	const char *overrides;	     /* KEY=VALUE with a space between them, NULL for none */
	uint32_t scratchpad_monitor; /* where it shows now, 0 = it hides */
	enum shale_window_state state;
	bool fullscreen, maximized;
	bool visible; /* also while the animation of its hide runs */
	struct wlr_box box;
	enum shale_level level;
	unsigned int flags; /* enum shale_window_flag */
	bool private;	    /* black in each picture of the monitor */
	bool recording, keyboard_grabbed, keeps_awake, monitor_focused, unresponsive;
	uint32_t pid; /* 0 = not known */
};

/* There is always one. Its id is 1. */
struct shale_focus_record {
	struct shale_record head;
	uint32_t window; /* 0 = none, or a layer surface has the keyboard */
	uint32_t monitor, subspace;
};

/* There is always one, as for the focus: the stack of a monitor, but for all of them. */
struct shale_stack_record {
	struct shale_record head;
	const char *windows;
};

/* There is always one, as for the focus. session.c writes the idle stage and the last two from the
 * live state. */
struct shale_session_record {
	struct shale_record head;
	bool locked, held_awake, stay_awake, lid_closed, tablet_mode, on_battery;
	int lock_program; /* 0 none, 1 it runs, 2 it died and the lock stays */
	int idle_stage;	  /* -1 = active */
	uint32_t x11_hangs;
	struct shale_keyboard_shown keyboard;
	uint32_t chain_changes, config_changes;
};

/* Its id is that of the window. */
struct shale_card_record {
	struct shale_record head;
	struct wlr_box box; /* where it rests after the animation */
	bool found;	    /* by the search; without one each is */
};

/* A workspace in the open Overview. Its id is that of the subspace. */
struct shale_thumbnail_record {
	struct shale_record head;
	struct wlr_box box, label; /* the small monitor, and the room for the name */
};

/* None while the Overview is closed. Its id is 1. */
struct shale_overview_record {
	struct shale_record head;
	const char *style, *filter, *search;
	uint32_t selected;     /* a window; 0 = none */
	uint32_t card_move_ms; /* ms that a card takes to a new box */
};

/* An input device, but no virtual one. */
struct shale_device_record {
	struct shale_record head;
	const char *name, *identity, *type;
	bool active;
};

/* A window in a row of tabs that a monitor shows. Its id is that of the window. */
struct shale_tab_record {
	struct shale_record head;
	uint32_t group; /* the same for each tab of the row */
	uint32_t order; /* from the left */
	struct wlr_box box;
	bool shown;
};

/* None while no key moves a window (pick_place.c). Its id is 1. */
struct shale_pick_place_record {
	struct shale_record head;
	uint32_t window;
	int step;			       /* 0: the keys take a target; 1: a part of it */
	struct wlr_box next[SHALE_DROP_ZONES]; /* by the zone; empty: its key does nothing */
};

enum shale_record_kind {
	SHALE_RECORD_MONITOR,
	SHALE_RECORD_WORKSPACE,
	SHALE_RECORD_SUBSPACE,
	SHALE_RECORD_WINDOW,
	SHALE_RECORD_FOCUS,
	SHALE_RECORD_SESSION,
	SHALE_RECORD_CARD,
	SHALE_RECORD_OVERVIEW,
	SHALE_RECORD_STACK,
	SHALE_RECORD_THUMBNAIL,
	SHALE_RECORD_PICK_PLACE,
	SHALE_RECORD_TAB,
	SHALE_RECORD_DEVICE,
	SHALE_RECORD_KINDS,
};

struct shale_records {
	void *rows;
	size_t size; /* of a row */
	size_t count, capacity;
};

enum shale_field_kind {
	SHALE_FIELD_TEXT,
	SHALE_FIELD_NAME,    /* a text or NULL */
	SHALE_FIELD_OPTIONS, /* the text of shale_toplevel.overrides */
	SHALE_FIELD_IDS,     /* the text of a list. Up to here the record owns a string */
	SHALE_FIELD_ID,	     /* of another record; 0 = none */
	SHALE_FIELD_NUMBER,
	SHALE_FIELD_SCALE,
	SHALE_FIELD_BOOL,
	SHALE_FIELD_BOX,
	SHALE_FIELD_NEXT, /* a box for each key: the words are the keys, a value is an index */
	SHALE_FIELD_TRANSFORM,
	SHALE_FIELD_VRR,
	SHALE_FIELD_MODE,
	SHALE_FIELD_WORD,  /* an enum */
	SHALE_FIELD_FLAGS, /* bits */
	SHALE_FIELD_IDLE,  /* from here on: changes with what session.c writes */
	SHALE_FIELD_CHAIN,
	SHALE_FIELD_KEYBOARD,
	SHALE_FIELD_CONFIG,
};

struct shale_record_field {
	const char *name;
	size_t offset, size;
	enum shale_field_kind kind;
	const struct ipc_name *words; /* of WORD, FLAGS and NEXT */
};

struct shale_record_type {
	const char *name;
	size_t size;
	const struct shale_record_field *fields; /* all but the head; strings first */
	size_t field_count;
	bool single; /* one record or none, not a set */

	/* Adds a record for each object of the live state. was: the records before. */
	void (*collect)(struct shale_server *server, const struct shale_records *was,
			struct shale_records *now);
};

/* A new empty record. */
void *shale_records_add(struct shale_records *records, uint32_t id);
void *shale_records_row(const struct shale_records *records, size_t i);
/* The order of the objects rarely changes, so the search goes on at *next, after the last hit. */
void *shale_records_find(const struct shale_records *records, uint32_t id, size_t *next);
uint32_t shale_live_monitor(const struct shale_server *server, shale_id m); /* 0: it is gone */
/* False when the window has no record, because it is not mapped. */
bool shale_window_record_read(struct shale_toplevel *toplevel, struct shale_window_record *r);

extern const struct shale_record_type shale_record_types[SHALE_RECORD_KINDS];

#endif
