// SPDX-License-Identifier: BSD-2-Clause
#include <assert.h>
#include <stdio.h>
#include <string.h>

/* Exercise the event callback itself, including the addon-destruction order
 * observed in the real Wine crash. No X server or display session is needed. */
/* Count what a ConfigureRequest costs: configures sent and layout passes. */
#define wlr_xwayland_surface_configure test_configure
#define shale_tree_relayout test_relayout
#include "shale.h"
/* NOLINTBEGIN(bugprone-suspicious-include): includes unit under test */
#include "window/xwayland_order.c"
#include "window/xwayland_surface.c"
/* NOLINTEND(bugprone-suspicious-include) */

static int configures, relayouts;
static struct wlr_box configured;

void test_configure(struct wlr_xwayland_surface *surface, int16_t x, int16_t y, uint16_t width,
		    uint16_t height) {
	(void)surface;
	configures++;
	configured = (struct wlr_box){x, y, width, height};
}

void test_relayout(struct shale_server *server) {
	(void)server;
	relayouts++;
}

/* shale-bf9.35: a tiled window's request is answered with its box, to that client only. */
static void test_tiled_configure_request(void) {
	struct shale_server server = {0};
	shale_config_init(&server);
	shale_rule_init(&server);
	struct wlr_xwayland_surface surface = {0};
	wl_list_init(&server.outputs);
	shale_placement_init(&server);
	struct shale_toplevel top = {
	    .server = &server, .xwayland_surface = &surface, .box = {100, 50, 300, 200}};
	shale_placement_open_window(&top, shale_focused_subspace(&server), SHALE_WINDOW_TILED);
	struct wlr_xwayland_surface_configure_event event = {.width = 40, .height = 30};
	struct wl_signal request;
	wl_signal_init(&request);
	top.request_configure.notify = xwayland_surface_request_configure;
	wl_signal_add(&request, &top.request_configure);
	wl_signal_emit(&request, &event);
	int bw = shale_toplevel_border_width(&top);
	struct wlr_box want = {100 + bw, 50 + bw, 300 - 2 * bw, 200 - 2 * bw};
	assert(configures == 1 && relayouts == 0 && wlr_box_equal(&configured, &want));
	shale_placement_finish(&server);
	shale_rule_remove_all(&server);
	shale_config_finish(&server);
}

int main(void) {
	test_tiled_configure_request();
	struct shale_server server = {0};
	struct wlr_xwayland_surface surface = {0};
	struct shale_toplevel top = {.server = &server, .xwayland_surface = &surface};
	for (unsigned cycle = 1; cycle <= 64; cycle++) {
		top.image_capture_scene = wlr_scene_create();
		assert(top.image_capture_scene);
		top.image_capture_tree = wlr_scene_tree_create(&top.image_capture_scene->tree);
		assert(top.image_capture_tree);
		/* wl_surface addons can disappear before Xwayland's dissociate
		 * callback; alternate with dissociate owning the intact
		 * subtree. */
		if (cycle % 2) {
			wlr_scene_node_destroy(&top.image_capture_tree->node);
		}
		xwayland_toplevel_dissociate(&top);
		assert(!top.image_capture_scene && !top.image_capture_tree &&
		       !top.image_capture_source);
	}
	wl_list_init(&server.capture_toplevels);
	wl_list_insert(&server.capture_toplevels, &top.capture_link);
	shale_toplevel_capture_set_locked(&server, true);
	shale_toplevel_capture_set_locked(&server, false);
	assert(!top.image_capture_scene && !top.image_capture_tree);
	wl_list_remove(&top.capture_link);
	shale_rule_init(&server);
	surface.override_redirect = true;
	xcb_icccm_wm_hints_t hints = {.flags = XCB_ICCCM_WM_HINT_INPUT, .input = false};
	surface.hints = &hints;
	assert(!shale_xwayland_wants_focus(&top));
	/* Managed palettes keep their ordinary focus path. */
	surface.override_redirect = false;
	assert(shale_xwayland_wants_focus(&top));
	shale_rule_remove_all(&server);
	/* X11 titles have no length limit: the cut drops a straddling character. */
	char title[SHALE_PROTOCOL_STRING_MAX + 8];
	memset(title, 'x', sizeof(title) - 1);
	title[sizeof(title) - 1] = '\0';
	memcpy(title + SHALE_PROTOCOL_STRING_MAX - 1, "\xe2\x82\xac", 3);
	char buf[SHALE_PROTOCOL_STRING_MAX + 1];
	assert(shale_protocol_string(title, buf) == buf);
	assert(strlen(buf) == SHALE_PROTOCOL_STRING_MAX - 1 && buf[0] == 'x');
	title[SHALE_PROTOCOL_STRING_MAX] = '\0';
	assert(shale_protocol_string(title, buf) == title);
	assert(strcmp(shale_protocol_string(NULL, buf), "") == 0);
	puts("PASS: 64 menu capture teardown/remap cycles, both addon orders; "
	     "no-input popup focus policy; protocol title cut");
	return 0;
}
