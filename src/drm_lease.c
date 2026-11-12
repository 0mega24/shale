#include <wlr/types/wlr_drm_lease_v1.h>
#include "shale.h"

bool shale_drm_lease_allowed(struct shale_server *server,
			     struct wlr_drm_lease_request_v1 *request) {
	if (server->session_locked || request->invalid ||
	    !request->n_connectors) {
		return false;
	}
	for (size_t i = 0; i < request->n_connectors; i++) {
		if (!request->connectors[i] ||
		    !request->connectors[i]->output ||
		    !request->connectors[i]->output->non_desktop) {
			return false;
		}
	}
	return true;
}
static void requested(struct wl_listener *listener, void *data) {
	struct shale_server *server =
	    wl_container_of(listener, server, drm_lease_request);
	struct wlr_drm_lease_request_v1 *request = data;
	if (!shale_drm_lease_allowed(server, request)) {
		wlr_drm_lease_request_v1_reject(request);
		return;
	}
	if (!wlr_drm_lease_request_v1_grant(request)) {
		shale_log_error("DRM lease could not be granted");
	}
}
void shale_drm_lease_init(struct shale_server *server) {
	/* Unit fixtures and headless sessions have no leaseable DRM device. */
	if (!server->backend) {
		return;
	}
	server->drm_lease_manager = wlr_drm_lease_v1_manager_create(
	    server->wl_display, server->backend);
	if (!server->drm_lease_manager) {
		return;
	}
	server->drm_lease_request.notify = requested;
	wl_signal_add(&server->drm_lease_manager->events.request,
		      &server->drm_lease_request);
}
bool shale_drm_lease_offer(struct shale_server *server,
			   struct wlr_output *output) {
	if (!output->non_desktop) {
		return false;
	}
	/* Never turn a headset into a desktop monitor, even if leasing failed.
	 */
	if (!server->drm_lease_manager ||
	    !wlr_drm_lease_v1_manager_offer_output(server->drm_lease_manager,
						   output)) {
		shale_log_error(
		    "cannot offer non-desktop output %s for DRM lease",
		    output->name);
	}
	return true;
}
void shale_drm_lease_lock(struct shale_server *server) {
	if (!server->drm_lease_manager) {
		return;
	}
	struct wlr_drm_lease_device_v1 *device;
	wl_list_for_each(device, &server->drm_lease_manager->devices, link) {
		struct wlr_drm_lease_v1 *lease, *tmp;
		wl_list_for_each_safe(lease, tmp, &device->leases, link) {
			wlr_drm_lease_v1_revoke(lease);
		}
	}
}
void shale_drm_lease_finish(struct shale_server *server) {
	if (server->drm_lease_manager) {
		wl_list_remove(&server->drm_lease_request.link);
	}
	server->drm_lease_manager = NULL;
}
