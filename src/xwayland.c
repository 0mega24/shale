#include <stdlib.h>
#include <string.h>
#include <wlr/util/log.h>
#include <wlr/xwayland.h>

#include "shale.h"

static void new_xwayland_surface(struct wl_listener *listener, void *data) {
	struct shale_server *server = wl_container_of(listener, server, new_xwayland_surface);
	(void)server;
	struct wlr_xwayland_surface *surface = data;
	wlr_log(WLR_INFO, "xwayland: new surface class=%s title=%s is not managed yet",
		surface->class != NULL ? surface->class : "",
		surface->title != NULL ? surface->title : "");
}

static bool start_xwayland(struct shale_server *server) {
	if (server->xwayland != NULL) {
		return true;
	}
	if (server->compositor == NULL || server->seat == NULL) {
		wlr_log(WLR_ERROR, "xwayland: compositor/seat not ready");
		return false;
	}
	server->xwayland = wlr_xwayland_create(server->wl_display, server->compositor, true);
	if (server->xwayland == NULL) {
		wlr_log(WLR_ERROR, "xwayland: failed to create lazy server");
		return true;
	}
	wlr_xwayland_set_seat(server->xwayland, server->seat);
	server->new_xwayland_surface.notify = new_xwayland_surface;
	wl_signal_add(&server->xwayland->events.new_surface, &server->new_xwayland_surface);
	if (server->xwayland->display_name != NULL) {
		setenv("DISPLAY", server->xwayland->display_name, true);
		wlr_log(WLR_INFO, "xwayland: DISPLAY=%s", server->xwayland->display_name);
	}
	return true;
}

static void unset_xwayland_display(struct shale_server *server) {
	if (server->xwayland == NULL || server->xwayland->display_name == NULL) {
		return;
	}
	const char *display = getenv("DISPLAY");
	if (display != NULL && strcmp(display, server->xwayland->display_name) == 0) {
		unsetenv("DISPLAY");
	}
}

void shale_xwayland_finish(struct shale_server *server) {
	if (server->xwayland == NULL) {
		return;
	}
	unset_xwayland_display(server);
	wl_list_remove(&server->new_xwayland_surface.link);
	wlr_xwayland_destroy(server->xwayland);
	server->xwayland = NULL;
}

bool shale_xwayland_update(struct shale_server *server) {
	if (shale_config_get_bool(server, "xwayland.enabled", true)) {
		return start_xwayland(server);
	}
	unset_xwayland_display(server);
	return true;
}
