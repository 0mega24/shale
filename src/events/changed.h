// SPDX-License-Identifier: BSD-2-Clause
/* What the rest of shale tells src/events/. */
#ifndef SHALE_EVENTS_MARK_H
#define SHALE_EVENTS_MARK_H

#include "ipc/server.h"

/* The state records of src/events/, as bits. A window (1 << 3) has a mark of its own. */
enum shale_events_kind {
	SHALE_EVENTS_MONITORS = 1 << 0,
	SHALE_EVENTS_WORKSPACES = 1 << 1,
	SHALE_EVENTS_SUBSPACES = 1 << 2,
	SHALE_EVENTS_FOCUS = 1 << 4,
	SHALE_EVENTS_SESSION = 1 << 5,
	SHALE_EVENTS_CARDS = 1 << 6,
	SHALE_EVENTS_OVERVIEW = 1 << 7,
	SHALE_EVENTS_STACK = 1 << 8,
	SHALE_EVENTS_THUMBNAILS = 1 << 9,
	SHALE_EVENTS_PICK_PLACE = 1 << 10,
	SHALE_EVENTS_TABS = 1 << 11,
	SHALE_EVENTS_DEVICES = 1 << 12,
};

/* compare.c */
void shale_events_init(struct shale_server *server);
void shale_events_finish(struct shale_server *server);
/* Call after a change of something that a record holds. The records are compared once, when the
 * turn of the event loop ends. With SHALE_CHECK_MODEL=1 a change that nobody marked aborts. */
void shale_events_changed(struct shale_server *server, unsigned int kinds);
void shale_events_changed_window(struct shale_toplevel *toplevel); /* NULL: no window */
void shale_events_changed_windows(struct shale_server *server);	   /* all of them */
void shale_events_forget_window(struct shale_toplevel *toplevel);  /* before its memory is freed */

/* messages.c */
bool shale_is_text(const char *bytes); /* false when they are not UTF-8 */

/* stream.c */
bool shale_stream_init(struct shale_server *server); /* finishes with the events */

#endif /* SHALE_EVENTS_MARK_H */
