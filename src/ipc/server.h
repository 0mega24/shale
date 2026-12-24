// SPDX-License-Identifier: BSD-2-Clause
/* What the rest of shale needs of src/ipc/. */
#ifndef SHALE_IPC_SERVER_H
#define SHALE_IPC_SERVER_H

#include "events/socket_path.h"
#include "shell/shell.h"

struct ipc_response {
	bool ok;
	char *payload; /* the output or the error, NULL for none; caller frees */
};

/* names.c */
/* An enum value and its IPC word. Each table ends with a NULL name. */
struct ipc_name {
	int value;
	const char *name;
};

extern const struct ipc_name ipc_node_states[];
extern const struct ipc_name ipc_layers[];
extern const struct ipc_name ipc_node_flags[];
extern const struct ipc_name ipc_dirs[];
extern const struct ipc_name ipc_layouts[];
extern const struct ipc_name ipc_vrr_settings[];
extern const struct ipc_name ipc_filters[];

const char *ipc_name_of(const struct ipc_name *table, int value, const char *fallback);
bool ipc_value_of(const struct ipc_name *table, const char *name, int *value);

/* selector.c */
/* By a selector, as in a command. A plain name comes first, so it can have a dot. NULL for none. */
struct shale_subspace *shale_ipc_find_subspace(struct shale_server *server, const char *selector);
struct shale_monitor *shale_ipc_find_monitor(struct shale_server *server, const char *selector);

/* dispatch.c */
/* Runs the words of shalec. */
struct ipc_response shale_ipc_run(struct shale_server *server, int argc, char **argv);

#endif /* SHALE_IPC_SERVER_H */
