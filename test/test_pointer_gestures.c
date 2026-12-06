#define _GNU_SOURCE
/* Actual client/server wire test: gesture payload, focus and modal guards. */
#include <stdio.h>
#include <stdlib.h>
#include <unistd.h>
#include <wayland-client.h>
#include <wlr/types/wlr_compositor.h>
#include <wlr/types/wlr_idle_notify_v1.h>
#include "shale.h"
#include "client_harness.h"
#include "pointer-gestures-unstable-v1-client-protocol.h"
#include <wlr/types/wlr_pointer.h>

static unsigned begins, updates, ends, cancellations;
static bool valid = true;
/* NOLINTBEGIN(bugprone-easily-swappable-parameters): fixed by libwayland */
static void swipe_begin(void *d, struct zwp_pointer_gesture_swipe_v1 *g, uint32_t serial,
			uint32_t time, struct wl_surface *surface, uint32_t fingers) {
	/* NOLINTEND(bugprone-easily-swappable-parameters) */
	(void)d;
	(void)g;
	(void)serial;
	(void)time;
	(void)surface;
	begins++;
	valid &= fingers == 3;
}
/* NOLINTBEGIN(bugprone-easily-swappable-parameters): fixed by libwayland */
static void swipe_update(void *d, struct zwp_pointer_gesture_swipe_v1 *g, uint32_t time,
			 wl_fixed_t dx, wl_fixed_t dy) {
	/* NOLINTEND(bugprone-easily-swappable-parameters) */
	(void)d;
	(void)g;
	(void)time;
	updates++;
	valid &= wl_fixed_to_double(dx) == 2.5 && wl_fixed_to_double(dy) == -1;
}
/* NOLINTBEGIN(bugprone-easily-swappable-parameters): fixed by libwayland */
static void swipe_end(void *d, struct zwp_pointer_gesture_swipe_v1 *g, uint32_t serial,
		      uint32_t time, int32_t cancel) {
	/* NOLINTEND(bugprone-easily-swappable-parameters) */
	(void)d;
	(void)g;
	(void)serial;
	(void)time;
	ends++;
	cancellations += cancel;
}
/* NOLINTBEGIN(bugprone-easily-swappable-parameters): fixed by libwayland */
static void pinch_begin(void *d, struct zwp_pointer_gesture_pinch_v1 *g, uint32_t serial,
			uint32_t time, struct wl_surface *surface, uint32_t fingers) {
	/* NOLINTEND(bugprone-easily-swappable-parameters) */
	(void)d;
	(void)g;
	(void)serial;
	(void)time;
	(void)surface;
	begins++;
	valid &= fingers == 2;
}
/* NOLINTBEGIN(bugprone-easily-swappable-parameters): fixed by libwayland */
static void pinch_update(void *d, struct zwp_pointer_gesture_pinch_v1 *g, uint32_t time,
			 wl_fixed_t dx, wl_fixed_t dy, wl_fixed_t scale, wl_fixed_t rotation) {
	/* NOLINTEND(bugprone-easily-swappable-parameters) */
	(void)d;
	(void)g;
	(void)time;
	updates++;
	valid &= wl_fixed_to_double(dx) == 2.5 && wl_fixed_to_double(dy) == -1 &&
		 wl_fixed_to_double(scale) == 1.5 && wl_fixed_to_double(rotation) == 30;
}
/* NOLINTBEGIN(bugprone-easily-swappable-parameters): fixed by libwayland */
static void pinch_end(void *d, struct zwp_pointer_gesture_pinch_v1 *g, uint32_t serial,
		      uint32_t time, int32_t cancel) {
	/* NOLINTEND(bugprone-easily-swappable-parameters) */
	(void)d;
	(void)g;
	(void)serial;
	(void)time;
	ends++;
	cancellations += cancel;
}
/* NOLINTBEGIN(bugprone-easily-swappable-parameters): fixed by libwayland */
static void hold_begin(void *d, struct zwp_pointer_gesture_hold_v1 *g, uint32_t serial,
		       uint32_t time, struct wl_surface *surface, uint32_t fingers) {
	/* NOLINTEND(bugprone-easily-swappable-parameters) */
	(void)d;
	(void)g;
	(void)serial;
	(void)time;
	(void)surface;
	begins++;
	valid &= fingers == 2;
}
/* NOLINTBEGIN(bugprone-easily-swappable-parameters): fixed by libwayland */
static void hold_end(void *d, struct zwp_pointer_gesture_hold_v1 *g, uint32_t serial, uint32_t time,
		     int32_t cancel) {
	/* NOLINTEND(bugprone-easily-swappable-parameters) */
	(void)d;
	(void)g;
	(void)serial;
	(void)time;
	ends++;
	cancellations += cancel;
}
static const struct zwp_pointer_gesture_swipe_v1_listener swipe_listener = {
    .begin = swipe_begin, .update = swipe_update, .end = swipe_end};
static const struct zwp_pointer_gesture_pinch_v1_listener pinch_listener = {
    .begin = pinch_begin, .update = pinch_update, .end = pinch_end};
static const struct zwp_pointer_gesture_hold_v1_listener hold_listener = {.begin = hold_begin,
									  .end = hold_end};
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
					   .extra_interface = &zwp_pointer_gestures_v1_interface,
					   .extra_version = 3};
	if (!harness_conn_open(&conn, fds.displays[0])) {
		return 2;
	}
	struct wl_display *display = conn.display;
	struct zwp_pointer_gestures_v1 *manager = conn.extra;
	struct wl_pointer *pointer = wl_seat_get_pointer(conn.seat);
	wl_pointer_add_listener(pointer, &pointer_listener, NULL);
	struct zwp_pointer_gesture_swipe_v1 *swipe =
	    zwp_pointer_gestures_v1_get_swipe_gesture(manager, pointer);
	zwp_pointer_gesture_swipe_v1_add_listener(swipe, &swipe_listener, NULL);
	struct zwp_pointer_gesture_pinch_v1 *pinch =
	    zwp_pointer_gestures_v1_get_pinch_gesture(manager, pointer);
	zwp_pointer_gesture_pinch_v1_add_listener(pinch, &pinch_listener, NULL);
	struct zwp_pointer_gesture_hold_v1 *hold =
	    zwp_pointer_gestures_v1_get_hold_gesture(manager, pointer);
	zwp_pointer_gesture_hold_v1_add_listener(hold, &hold_listener, NULL);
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
	return begins == 4 && updates == 2 && ends == 4 && cancellations == 1 && valid ? 0 : 6;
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
	wlr_seat_pointer_notify_enter(server.seat, server_surface, 0, 0);
	struct wlr_pointer_swipe_begin_event sb = {.time_msec = 10, .fingers = 3};
	struct wlr_pointer_swipe_update_event su = {
	    .time_msec = 11, .fingers = 3, .dx = 2.5, .dy = -1};
	struct wlr_pointer_swipe_end_event se = {.time_msec = 12};
	struct wlr_pointer_pinch_begin_event pb = {.time_msec = 13, .fingers = 2};
	struct wlr_pointer_pinch_update_event pu = {
	    .time_msec = 14, .fingers = 2, .dx = 2.5, .dy = -1, .scale = 1.5, .rotation = 30};
	struct wlr_pointer_pinch_end_event pe = {.time_msec = 15};
	struct wlr_pointer_hold_begin_event hb = {.time_msec = 16, .fingers = 2};
	struct wlr_pointer_hold_end_event he = {.time_msec = 17};
	wl_signal_emit_mutable(&server.cursor->events.swipe_begin, &sb);
	wl_signal_emit_mutable(&server.cursor->events.swipe_update, &su);
	wl_signal_emit_mutable(&server.cursor->events.swipe_end, &se);
	wl_signal_emit_mutable(&server.cursor->events.pinch_begin, &pb);
	wl_signal_emit_mutable(&server.cursor->events.pinch_update, &pu);
	wl_signal_emit_mutable(&server.cursor->events.pinch_end, &pe);
	wl_signal_emit_mutable(&server.cursor->events.hold_begin, &hb);
	wl_signal_emit_mutable(&server.cursor->events.hold_end, &he);
	wl_signal_emit_mutable(&server.cursor->events.swipe_begin, &sb);
	wlr_seat_pointer_clear_focus(server.seat);
	server.session_locked = true;
	wl_signal_emit_mutable(&server.cursor->events.swipe_begin, &sb);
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
	puts("gestures: swipe/pinch/hold payload, focus cancellation and lock "
	     "suppression PASS");
	return 0;
}
