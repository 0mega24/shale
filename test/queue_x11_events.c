// SPDX-License-Identifier: BSD-2-Clause
/* LD_PRELOAD shim for contract_xwayland_wake.sh. A reply or a flush of wlroots moves X events from
 * the socket to the queue of xcb only when the timing is bad; this shim does it each time, twice:
 * - After the xwm has read a map or configure request, one round trip brings the events of the
 *   answer (MapNotify, WL_SURFACE_SERIAL, ConfigureNotify) to the queue.
 * - After shale has then sent its wake event, one flush brings that event to the queue too. */
#define _GNU_SOURCE
#include <dlfcn.h>
#include <poll.h>
#include <stdbool.h>
#include <stdlib.h>
#include <sys/epoll.h>
#include <xcb/xcb.h>

static bool queued;
static xcb_connection_t *woken;

xcb_generic_event_t *xcb_poll_for_event(xcb_connection_t *c) {
	static bool request;
	xcb_generic_event_t *(*next)(xcb_connection_t *) = dlsym(RTLD_NEXT, "xcb_poll_for_event");
	xcb_generic_event_t *event = next(c);
	int type = event != NULL ? event->response_type & 0x7f : 0;
	if (type == XCB_MAP_REQUEST || type == XCB_CONFIGURE_REQUEST) {
		request = true;
	} else if (event == NULL && request) {
		request = false;
		queued = true;
		free(xcb_get_input_focus_reply(c, xcb_get_input_focus(c), NULL));
	}
	return event;
}

xcb_void_cookie_t xcb_send_event(xcb_connection_t *c, uint8_t propagate, xcb_window_t destination,
				 uint32_t event_mask, const char *event) {
	xcb_void_cookie_t (*next)(xcb_connection_t *, uint8_t, xcb_window_t, uint32_t,
				  const char *) = dlsym(RTLD_NEXT, "xcb_send_event");
	if (queued && event[0] == XCB_MAP_NOTIFY) {
		queued = false;
		woken = c;
	}
	return next(c, propagate, destination, event_mask, event);
}

int epoll_wait(int epoll_fd, struct epoll_event *events, int count, int timeout) {
	int (*next)(int, struct epoll_event *, int, int) = dlsym(RTLD_NEXT, "epoll_wait");
	if (woken != NULL) {
		struct pollfd socket = {.fd = xcb_get_file_descriptor(woken), .events = POLLIN};
		poll(&socket, 1, 1000);
		xcb_no_operation(woken); /* a flush with nothing to send does not read */
		xcb_flush(woken);
		woken = NULL;
	}
	return next(epoll_fd, events, count, timeout);
}
