// SPDX-License-Identifier: BSD-2-Clause
#ifndef SHALE_TEST_POINTER_LOG_H
#define SHALE_TEST_POINTER_LOG_H

#include <wayland-client.h>

/* With SHALE_POINTER_LOG set, prints each pointer event of the client to stderr, with its place in
 * the surface. A press also starts a drag when the value is "drag", and unmaps its surface when it
 * is "unmap". With "selection" it also prints when the client is told of the clipboard. */
void pointer_log_start(struct wl_display *display);

#endif
