// SPDX-License-Identifier: BSD-2-Clause
/* LD_PRELOAD shim for stream_connection.py: the backend does not start, as with no DRM
 * master (shale-l9p). */
#include <stdbool.h>

struct wlr_backend;
bool wlr_backend_start(struct wlr_backend *backend);

bool wlr_backend_start(struct wlr_backend *backend) {
	(void)backend;
	return false;
}
