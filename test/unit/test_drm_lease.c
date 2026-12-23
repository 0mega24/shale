// SPDX-License-Identifier: BSD-2-Clause
#include <assert.h>
#include <stdio.h>
#include <wlr/types/wlr_drm_lease_v1.h>
#include "shale.h"
int main(void) {
	struct shale_server server = {0};
	struct wlr_output headset = {.non_desktop = true}, monitor = {0};
	struct wlr_drm_lease_connector_v1 a = {.output = &headset}, b = {.output = &monitor};
	struct wlr_drm_lease_connector_v1 *connectors[] = {&a, &b};
	struct wlr_drm_lease_request_v1 request = {.connectors = connectors, .n_connectors = 1};
	assert(shale_drm_lease_allowed(&server, &request));
	server.session_locked = true;
	assert(!shale_drm_lease_allowed(&server, &request));
	server.session_locked = false;
	request.n_connectors = 2;
	assert(!shale_drm_lease_allowed(&server, &request));
	request.n_connectors = 0;
	assert(!shale_drm_lease_allowed(&server, &request));
	request.n_connectors = 1;
	request.invalid = true;
	assert(!shale_drm_lease_allowed(&server, &request));
	puts("DRM lease admission: headset accepted; lock, desktop, empty and "
	     "invalid requests denied PASS; no hardware lease was exercised");
	return 0;
}
