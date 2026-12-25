// SPDX-License-Identifier: BSD-2-Clause
/* What the rest of shale needs of src/ipc/. */
#ifndef SHALE_IPC_SERVER_H
#define SHALE_IPC_SERVER_H

#include "events/socket_path.h"
#include "shell/shell.h"

struct ipc_response {
	bool ok;
	char *payload;	  /* the output or the error, NULL for none; caller frees */
	bool wrong_words; /* the error is in the command: it can never work */
};

/* names.c */
/* An enum value and its IPC word. Each table ends with a NULL name. */
struct ipc_name {
	int value;
	const char *name;
};

extern const struct ipc_name ipc_node_states[];	  /* of node -t */
extern const struct ipc_name ipc_window_states[]; /* enum shale_window_state */
extern const struct ipc_name ipc_levels[];
extern const struct ipc_name ipc_node_flags[];
extern const struct ipc_name ipc_dirs[];
extern const struct ipc_name ipc_edges[];
extern const struct ipc_name ipc_layouts[];
extern const struct ipc_name ipc_vrr_settings[];
extern const struct ipc_name ipc_filters[];

const char *ipc_name_of(const struct ipc_name *table, int value, const char *fallback);
bool ipc_value_of(const struct ipc_name *table, const char *name, int *value);

/* renamed.c */
/* The end of an error, ": it is NEW now", for a word of before the renaming, or "". The place is
 * what the word is for: "setting", "rule", a subject of shalec, the key of a choice. */
const char *ipc_renamed(const char *place, const char *word);

/* selector.c */
/* By a selector, as in a command. A plain name comes first, so it can have a dot. 0 or NULL for
 * none. */
shale_id shale_ipc_find_subspace(struct shale_server *server, const char *selector);
shale_id shale_ipc_find_monitor(struct shale_server *server, const char *selector);

/* dispatch.c */
/* Runs the words of shalec. */
struct ipc_response shale_ipc_run(struct shale_server *server, int argc, char **argv);

#endif /* SHALE_IPC_SERVER_H */
