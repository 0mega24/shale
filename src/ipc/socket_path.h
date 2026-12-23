// SPDX-License-Identifier: BSD-2-Clause
/* Default IPC socket location, shared by shale (server) and shalec (client). */
#ifndef SHALE_IPC_SOCKET_PATH_H
#define SHALE_IPC_SOCKET_PATH_H

#include <stdlib.h>

/* Both sides must agree on the file names. */
#define IPC_SOCKET_NAME "shale-socket"
#define STREAM_SOCKET_NAME "shale-stream"

static inline const char *ipc_runtime_dir(void) {
	const char *runtime_dir = getenv("XDG_RUNTIME_DIR");
	return runtime_dir != NULL ? runtime_dir : "/tmp";
}

#endif
