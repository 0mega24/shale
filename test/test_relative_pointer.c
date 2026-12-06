#define _GNU_SOURCE
/* Actual client/server wire test: relative payload, focus and modal guards. */
#include <stdio.h>
#include <stdlib.h>
#include <unistd.h>
#include <wayland-client.h>
#include <wlr/types/wlr_compositor.h>
#include <wlr/types/wlr_idle_notify_v1.h>
#include "shale.h"
#include "client_harness.h"
#include "relative-pointer-unstable-v1-client-protocol.h"

static unsigned events;
static bool valid;
static void motion(void *data, struct zwp_relative_pointer_v1 *relative, uint32_t hi, uint32_t lo,
		   wl_fixed_t dx, wl_fixed_t dy, wl_fixed_t raw_dx, wl_fixed_t raw_dy) {
	(void)data;
	(void)relative;
	events++;
	valid = hi == 0 && lo == 123000 && wl_fixed_to_double(dx) == 2.5 &&
		wl_fixed_to_double(dy) == -1.0 && wl_fixed_to_double(raw_dx) == 5.0 &&
		wl_fixed_to_double(raw_dy) == -2.0;
}
static const struct zwp_relative_pointer_v1_listener relative_listener = {.relative_motion =
									      motion};
/* NOLINTBEGIN(bugprone-easily-swappable-parameters): fixed by libwayland */
static void pointer_enter(void *d, struct wl_pointer *p, uint32_t serial, struct wl_surface *s,
			  wl_fixed_t x, wl_fixed_t y) {
	/* NOLINTEND(bugprone-easily-swappable-parameters) */
	(void)d;
	(void)p;
	(void)serial;
	(void)s;
	(void)x;
	(void)y;
}
static void pointer_leave(void *d, struct wl_pointer *p, uint32_t serial, struct wl_surface *s) {
	(void)d;
	(void)p;
	(void)serial;
	(void)s;
}
static const struct wl_pointer_listener pointer_listener = {.enter = pointer_enter,
							    .leave = pointer_leave};
static int child(struct harness_fds fds) {
	int ready = fds.ready, go = fds.go;
	static struct harness_conn conn = {.seat_version = 1,
					   .extra_interface =
					       &zwp_relative_pointer_manager_v1_interface,
					   .extra_version = 1};
	if (!harness_conn_open(&conn, fds.displays[0])) {
		return 2;
	}
	struct wl_display *display = conn.display;
	struct zwp_relative_pointer_manager_v1 *manager = conn.extra;
	struct wl_pointer *pointer = wl_seat_get_pointer(conn.seat);
	wl_pointer_add_listener(pointer, &pointer_listener, NULL);
	struct zwp_relative_pointer_v1 *relative =
	    zwp_relative_pointer_manager_v1_get_relative_pointer(manager, pointer);
	zwp_relative_pointer_v1_add_listener(relative, &relative_listener, NULL);
	if (wl_display_roundtrip(display) < 0 || write(ready, "r", 1) != 1) {
		return 3;
	}
	char c;
	if (read(go, &c, 1) != 1) {
		return 4;
	}
	if (wl_display_roundtrip(display) < 0) {
		return 5;
	}
	wl_display_disconnect(display);
	return events == 1 && valid ? 0 : 6;
}
int main(void) {
	struct shale_server server = {0};
	server.wl_display = wl_display_create();
	server.seat = wlr_seat_create(server.wl_display, "relative-unit");
	wlr_seat_set_capabilities(server.seat, WL_SEAT_CAPABILITY_POINTER);
	server.compositor = wlr_compositor_create(server.wl_display, 5, NULL);
	server.idle_notifier = wlr_idle_notifier_v1_create(server.wl_display);
	wl_list_init(&server.capture_toplevels);
	wl_list_init(&server.outputs);
	wl_list_init(&server.ipc.connections);
	if (!shale_protocols_init(&server)) {
		return 1;
	}
	struct client_harness h;
	if (!harness_start(&h, &server, 1, child)) {
		return 1;
	}
	if (!harness_wait_ready(&h, server.wl_display) || !h.surface_count) {
		return 2;
	}
	struct wlr_surface *server_surface = h.surfaces[0];
	/* No pointer focus: must not send to another client. */
	shale_protocols_relative_motion(&server, 123, 2.5, -1, 5, -2);
	wlr_seat_pointer_notify_enter(server.seat, server_surface, 0, 0);
	server.session_locked = true;
	shale_protocols_relative_motion(&server, 123, 2.5, -1, 5, -2);
	server.session_locked = false;
	server.overview.phase = SHALE_OVERVIEW_ACTIVE;
	shale_protocols_relative_motion(&server, 123, 2.5, -1, 5, -2);
	server.overview.phase = SHALE_OVERVIEW_HIDDEN;
	server.cursor_mode = SHALE_CURSOR_MOVE;
	shale_protocols_relative_motion(&server, 123, 2.5, -1, 5, -2);
	server.cursor_mode = SHALE_CURSOR_PASSTHROUGH;
	shale_protocols_relative_motion(&server, 123, 2.5, -1, 5, -2);
	if (!harness_go(&h, server.wl_display)) {
		return 3;
	}
	bool ok = harness_finish(&h, server.wl_display);
	wl_display_destroy_clients(server.wl_display);
	shale_protocols_finish(&server);
	wl_display_destroy(server.wl_display);
	if (!ok) {
		return 4;
	}
	puts("relative pointer: wire payload/time, focus, lock, overview and "
	     "grab guards PASS");
	return 0;
}
