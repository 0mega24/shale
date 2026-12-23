// SPDX-License-Identifier: BSD-2-Clause
/* What the rest of shale needs of src/ipc/. */
#ifndef SHALE_IPC_SERVER_H
#define SHALE_IPC_SERVER_H

#include "shell/shell.h"

enum ipc_status {
	IPC_OK = 0,
	IPC_PARSE_ERROR = 1,
	IPC_EXEC_ERROR = 2,
};

struct ipc_response {
	enum ipc_status status;
	char *payload; /* malloc'd, NULL if none; caller frees */
};

struct shale_ipc_connection {
	struct shale_server *server;
	struct wl_event_source *source;
	unsigned char *inbuf;
	size_t inbuf_len;
	size_t inbuf_cap;
	unsigned char *answer; /* NULL until the command has run */
	size_t answer_len;
	size_t written;
	int fd;
	struct wl_list link;
};

struct shale_ipc {
	int listen_fd;
	struct wl_event_source *listen_source;
	char socket_path[256];
	struct wl_list connections; /* shale_ipc_connection.link */
	bool check_model; /* SHALE_CHECK_MODEL=1: abort on a broken model after each command */
	bool window_ids;  /* of the command that runs */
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

/* server.c */
/* Runs the words of shalec. window_ids: a number names a window by its lasting id, not a node. */
struct ipc_response shale_ipc_run(struct shale_server *server, int argc, char **argv,
				  bool window_ids);
bool shale_ipc_init(struct shale_server *server);
void shale_ipc_finish(struct shale_server *server);

#endif /* SHALE_IPC_SERVER_H */
