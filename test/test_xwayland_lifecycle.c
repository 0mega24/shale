#include <assert.h>
#include <stdio.h>

/* Exercise the event callback itself, including the addon-destruction order
 * observed in the real Wine crash. No X server or display session is needed. */
/* NOLINTNEXTLINE(bugprone-suspicious-include): includes unit under test */
#include "../src/xwayland.c"

int main(void) {
	struct shale_server server = {0};
	struct wlr_xwayland_surface surface = {0};
	struct shale_toplevel top = {.server = &server,
				     .xwayland_surface = &surface};
	for (unsigned cycle = 1; cycle <= 64; cycle++) {
		top.image_capture_scene = wlr_scene_create();
		assert(top.image_capture_scene);
		top.image_capture_tree =
		    wlr_scene_tree_create(&top.image_capture_scene->tree);
		assert(top.image_capture_tree);
		/* wl_surface addons can disappear before Xwayland's dissociate
		 * callback; alternate with dissociate owning the intact
		 * subtree. */
		if (cycle % 2) {
			wlr_scene_node_destroy(&top.image_capture_tree->node);
		}
		xwayland_surface_dissociate(&top.dissociate, NULL);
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
	xcb_icccm_wm_hints_t hints = {.flags = XCB_ICCCM_WM_HINT_INPUT,
				      .input = false};
	surface.hints = &hints;
	assert(!shale_xwayland_wants_focus(&top));
	/* Managed palettes keep their ordinary focus path. */
	surface.override_redirect = false;
	assert(shale_xwayland_wants_focus(&top));
	shale_rule_remove_all(&server);
	puts("PASS: 64 menu capture teardown/remap cycles, both addon orders; "
	     "no-input popup focus policy");
	return 0;
}
