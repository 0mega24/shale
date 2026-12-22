// SPDX-License-Identifier: BSD-2-Clause
#define _GNU_SOURCE
/* Test pointer constraints, focus and modal guards over client connections. */
#include <stdio.h>
#include <stdlib.h>
#include <unistd.h>
#include <wayland-client.h>
#include <wlr/types/wlr_compositor.h>
#include <wlr/types/wlr_idle_notify_v1.h>
#include "shale.h"
#include "client_harness.h"
#include "pointer-constraints-unstable-v1-client-protocol.h"
#include <wlr/types/wlr_pointer.h>

static unsigned locks, unlocks, confines, unconfines;
static void locked(void *d, struct zwp_locked_pointer_v1 *p) {
	(void)d;
	(void)p;
	locks++;
}
static void unlocked(void *d, struct zwp_locked_pointer_v1 *p) {
	(void)d;
	(void)p;
	unlocks++;
}
static void confined(void *d, struct zwp_confined_pointer_v1 *p) {
	(void)d;
	(void)p;
	confines++;
}
static void unconfined(void *d, struct zwp_confined_pointer_v1 *p) {
	(void)d;
	(void)p;
	unconfines++;
}
static const struct zwp_locked_pointer_v1_listener lock_listener = {.locked = locked,
								    .unlocked = unlocked};
static const struct zwp_confined_pointer_v1_listener confine_listener = {.confined = confined,
									 .unconfined = unconfined};
static int child(struct harness_fds fds) {
	int ready = fds.ready, go = fds.go;
	static struct harness_conn conn = {.seat_version = 1,
					   .extra_interface = &zwp_pointer_constraints_v1_interface,
					   .extra_version = 1};
	if (!harness_conn_open(&conn, fds.displays[0])) {
		return 2;
	}
	struct wl_display *display = conn.display;
	struct wl_surface *surface = conn.surface;
	struct zwp_pointer_constraints_v1 *manager = conn.extra;
	struct wl_pointer *pointer = wl_seat_get_pointer(conn.seat);
	wl_pointer_add_listener(pointer, &harness_pointer_listener, NULL);
	struct wl_region *region = wl_compositor_create_region(conn.compositor);
	wl_region_add(region, 20, 20, 20, 20);
	struct zwp_locked_pointer_v1 *lock = zwp_pointer_constraints_v1_lock_pointer(
	    manager, surface, pointer, region, ZWP_POINTER_CONSTRAINTS_V1_LIFETIME_PERSISTENT);
	zwp_locked_pointer_v1_add_listener(lock, &lock_listener, NULL);
	if (wl_display_roundtrip(display) < 0 || write(ready, "r", 1) != 1) {
		return 3;
	}
	char c;
	if (read(go, &c, 1) != 1 || wl_display_roundtrip(display) < 0) {
		return 4;
	}
	if (locks != 1 || unlocks != 1) {
		return 5;
	}
	zwp_locked_pointer_v1_destroy(lock);
	struct zwp_confined_pointer_v1 *confine = zwp_pointer_constraints_v1_confine_pointer(
	    manager, surface, pointer, region, ZWP_POINTER_CONSTRAINTS_V1_LIFETIME_ONESHOT);
	zwp_confined_pointer_v1_add_listener(confine, &confine_listener, NULL);
	if (wl_display_roundtrip(display) < 0 || write(ready, "r", 1) != 1) {
		return 6;
	}
	if (read(go, &c, 1) != 1 || wl_display_roundtrip(display) < 0) {
		return 7;
	}
	bool ok = confines == 1 && unconfines == 1;
	zwp_confined_pointer_v1_destroy(confine);
	/* The region of a one-shot constraint leaves the pointer. */
	confine = zwp_pointer_constraints_v1_confine_pointer(
	    manager, surface, pointer, NULL, ZWP_POINTER_CONSTRAINTS_V1_LIFETIME_ONESHOT);
	zwp_confined_pointer_v1_add_listener(confine, &confine_listener, NULL);
	wl_region_subtract(region, 20, 20, 20, 20);
	wl_region_add(region, 60, 60, 20, 20);
	zwp_confined_pointer_v1_set_region(confine, region);
	wl_surface_commit(surface);
	if (wl_display_roundtrip(display) < 0 || wl_display_roundtrip(display) < 0) {
		return 9;
	}
	ok = ok && confines == 2 && unconfines == 2;
	zwp_confined_pointer_v1_destroy(confine);
	wl_region_destroy(region);
	wl_display_roundtrip(display);
	wl_display_disconnect(display);
	return ok ? 0 : 8;
}

int main(void) {
	struct shale_server server = {0};
	server.wl_display = wl_display_create();
	server.seat = wlr_seat_create(server.wl_display, "relative-unit");
	wlr_seat_set_capabilities(server.seat, WL_SEAT_CAPABILITY_POINTER);
	server.compositor = wlr_compositor_create(server.wl_display, 5, NULL);
	server.cursor = wlr_cursor_create();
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
	pixman_region32_union_rect(&server_surface->input_region, &server_surface->input_region, 0,
				   0, 100, 100);
	wlr_seat_pointer_notify_enter(server.seat, server_surface, 30, 30);
	wlr_seat_keyboard_notify_enter(server.seat, server_surface, NULL, 0, NULL);
	double dx = 100, dy = 0;
	if (shale_constraints_motion(&server, &dx, &dy)) {
		return 10;
	}
	shale_constraints_release(&server);
	dx = 1;
	if (!shale_constraints_motion(&server, &dx, &dy)) {
		return 11;
	}
	if (!harness_go(&h, server.wl_display)) {
		return 3;
	}
	if (!harness_wait_ready(&h, server.wl_display)) {
		return 12;
	}
	wlr_seat_pointer_clear_focus(server.seat);
	wlr_seat_pointer_notify_enter(server.seat, server_surface, 30, 30);
	dx = 100;
	if (!shale_constraints_motion(&server, &dx, &dy) || dx <= 0 || dx >= 10) {
		return 13;
	}
	wlr_seat_pointer_clear_focus(server.seat);
	/* One-shot constraints must not reactivate on re-entry. */
	wlr_seat_pointer_notify_enter(server.seat, server_surface, 30, 30);
	dx = 100;
	if (!shale_constraints_motion(&server, &dx, &dy) || dx != 100) {
		return 14;
	}
	if (!harness_go(&h, server.wl_display)) {
		return 3;
	}
	bool ok = harness_finish(&h, server.wl_display);
	wl_display_destroy_clients(server.wl_display);
	shale_protocols_finish(&server);
	wlr_cursor_destroy(server.cursor);
	wl_display_destroy(server.wl_display);
	if (!ok) {
		return 4;
	}
	puts("constraints: lock, emergency release, confinement clipping and "
	     "one-shot focus and region lifecycle PASS");
	return 0;
}
