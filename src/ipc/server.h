// SPDX-License-Identifier: BSD-2-Clause
/* What the rest of shale needs of src/ipc/. */
#ifndef SHALE_IPC_SERVER_H
#define SHALE_IPC_SERVER_H

#include "shell/shell.h"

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

/* server.c */
bool shale_ipc_init(struct shale_server *server);
void shale_ipc_finish(struct shale_server *server);

#endif /* SHALE_IPC_SERVER_H */
