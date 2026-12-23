// SPDX-License-Identifier: BSD-2-Clause
/* The overview never eats a button release, so wlr_seat never keeps a button
 * held after a click (shale-bf9.18). */
#include <linux/input-event-codes.h>
#include <stdio.h>
#include <wayland-server-core.h>
#include <wlr/types/wlr_seat.h>

#include "shale.h"

static int failures;
#define CHECK(cond)                                                                                \
	do {                                                                                       \
		if (!(cond)) {                                                                     \
			fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond);            \
			failures++;                                                                \
		}                                                                                  \
	} while (0)

/* The button path of input/pointer.c: the overview may consume the event first. */
static void button(struct shale_server *server, bool pressed) {
	if (shale_overview_handle_button(server, BTN_LEFT, pressed)) {
		return;
	}
	enum wl_pointer_button_state state = WL_POINTER_BUTTON_STATE_RELEASED;
	if (pressed) {
		state = WL_POINTER_BUTTON_STATE_PRESSED;
	}
	wlr_seat_pointer_notify_button(server->seat, 0, BTN_LEFT, state);
}

int main(void) {
	struct shale_server server = {0};
	server.wl_display = wl_display_create();
	server.seat = wlr_seat_create(server.wl_display, "overview-button");
	wlr_seat_set_capabilities(server.seat, WL_SEAT_CAPABILITY_POINTER);

	/* A release during the close animation is not consumed. */
	server.overview.active = true;
	server.overview.phase = SHALE_OVERVIEW_CLOSING;
	CHECK(shale_overview_handle_button(&server, BTN_LEFT, true));
	CHECK(!shale_overview_handle_button(&server, BTN_LEFT, false));
	server.overview.phase = SHALE_OVERVIEW_ACTIVE;
	CHECK(!shale_overview_handle_button(&server, BTN_LEFT, false));

	/* Press before the overview opens, release while it is open. */
	server.overview.active = false;
	server.overview.phase = SHALE_OVERVIEW_HIDDEN;
	button(&server, true);
	server.overview.active = true;
	server.overview.phase = SHALE_OVERVIEW_CLOSING;
	button(&server, false);
	CHECK(server.seat->pointer_state.button_count == 0);

	/* After the overview closes, each click is a full press and release. */
	server.overview.active = false;
	server.overview.phase = SHALE_OVERVIEW_HIDDEN;
	for (int i = 0; i < 2; i++) {
		button(&server, true);
		CHECK(server.seat->pointer_state.button_count == 1);
		button(&server, false);
		CHECK(server.seat->pointer_state.button_count == 0);
	}

	wlr_seat_destroy(server.seat);
	wl_display_destroy(server.wl_display);
	if (failures != 0) {
		return 1;
	}
	puts("overview button: releases reach the seat PASS");
	return 0;
}
