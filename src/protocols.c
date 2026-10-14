/* Desktop protocol policy. Wire objects belong to wlroots; policy to Shale. */
#include <stdlib.h>
#include <wlr/types/wlr_ext_data_control_v1.h>
#include <wlr/types/wlr_primary_selection.h>
#include <wlr/types/wlr_primary_selection_v1.h>
#include "shale.h"

struct shale_protocols {
	struct shale_server *server;
	struct wl_listener primary_selection;
};

static void primary_selection(struct wl_listener *listener, void *data) {
	struct shale_protocols *p = wl_container_of(listener, p, primary_selection);
	struct wlr_seat_request_set_primary_selection_event *event = data;
	/* wlroots validates the originating seat client's serial. */
	if (!p->server->session_locked)
		wlr_seat_set_primary_selection(p->server->seat, event->source,
					       event->serial);
}

bool shale_protocols_init(struct shale_server *server) {
	server->protocols = shale_xcalloc(1, sizeof(*server->protocols));
	server->protocols->server = server;
	if (wlr_ext_data_control_manager_v1_create(server->wl_display, 1) == NULL ||
	    wlr_primary_selection_v1_device_manager_create(server->wl_display) == NULL) {
		free(server->protocols);
		server->protocols = NULL;
		return false;
	}
	server->protocols->primary_selection.notify = primary_selection;
	wl_signal_add(&server->seat->events.request_set_primary_selection,
		      &server->protocols->primary_selection);
	return true;
}

void shale_protocols_finish(struct shale_server *server) {
	if (server->protocols != NULL)
		wl_list_remove(&server->protocols->primary_selection.link);
	free(server->protocols);
	server->protocols = NULL;
}
