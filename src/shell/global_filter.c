// SPDX-License-Identifier: BSD-2-Clause
#include <string.h>
#include <wlr/types/wlr_ext_image_capture_source_v1.h>
#include <wlr/types/wlr_ext_image_copy_capture_v1.h>
#include <wlr/types/wlr_screencopy_v1.h>
#include <wlr/types/wlr_security_context_v1.h>
#include <wlr/types/wlr_xdg_output_v1.h>
#include <wlr/xwayland.h>

#include "shale.h"

static bool is_privileged(struct shale_server *server, const struct wl_global *global) {
	/* Desktop controllers and injection APIs are trusted session services.
	 * Sandboxed applications use portals or their focused seat objects. */
	const char *name = wl_global_get_interface(global)->name;
	const char *privileged[] = {
	    "zwlr_data_control_manager_v1",    "ext_data_control_manager_v1",
	    "zwlr_output_manager_v1",	       "zwlr_output_power_manager_v1",
	    "zwlr_gamma_control_manager_v1",   "zwlr_layer_shell_v1",
	    "ext_session_lock_manager_v1",     "zwp_virtual_keyboard_manager_v1",
	    "zwlr_virtual_pointer_manager_v1", "zwp_input_method_manager_v2",
	    "ext_transient_seat_manager_v1",   "wp_drm_lease_device_v1",
	    "ext_workspace_manager_v1",	       "zwlr_foreign_toplevel_manager_v1",
	    "ext_foreign_toplevel_list_v1",
	};
	for (size_t i = 0; i < sizeof(privileged) / sizeof(privileged[0]); i++) {
		if (strcmp(name, privileged[i]) == 0) {
			return true;
		}
	}
	return (server->screencopy_manager != NULL &&
		global == server->screencopy_manager->global) ||
	       (server->ext_image_copy_capture_manager != NULL &&
		global == server->ext_image_copy_capture_manager->global) ||
	       (server->ext_output_image_capture_source_manager != NULL &&
		global == server->ext_output_image_capture_source_manager->global) ||
	       (server->ext_foreign_toplevel_image_capture_source_manager != NULL &&
		global == server->ext_foreign_toplevel_image_capture_source_manager->global) ||
	       (server->security_context_manager != NULL &&
		global == server->security_context_manager->global);
}

/* Sandboxed applications must obtain privileged desktop services through
 * portals, including capture through the desktop portal, which remains an
 * unsandboxed Wayland client. Without this filter they can bind the compositor
 * capture globals directly and bypass user consent. */
static bool filter_global(const struct wl_client *client, const struct wl_global *global,
			  void *data) {
	struct shale_server *server = data;
	/* Each client sees one xdg-output manager: Xwayland the shifted layout, the rest the real.
	 */
	bool xwayland_client = server->xwayland != NULL && server->xwayland->server != NULL &&
			       client == server->xwayland->server->client;
	if (global == server->xdg_output_manager->global) {
		return !xwayland_client;
	}
	if (global == server->xwayland_xdg_output_manager->global) {
		return xwayland_client;
	}
	if (!is_privileged(server, global)) {
		return true;
	}
	if (server->security_context_manager == NULL) {
		return true;
	}
	return wlr_security_context_manager_v1_lookup_client(server->security_context_manager,
							     client) == NULL;
}

void shale_global_filter_init(struct shale_server *server) {
	wl_display_set_global_filter(server->wl_display, filter_global, server);
}
