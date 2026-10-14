/* Desktop protocol policy. Wire objects belong to wlroots; policy to Shale. */
#include <stdlib.h>
#include <wlr/types/wlr_ext_data_control_v1.h>
#include "shale.h"

struct shale_protocols {
	struct shale_server *server;
};

bool shale_protocols_init(struct shale_server *server) {
	server->protocols = shale_xcalloc(1, sizeof(*server->protocols));
	server->protocols->server = server;
	if (wlr_ext_data_control_manager_v1_create(server->wl_display, 1) == NULL) {
		free(server->protocols);
		server->protocols = NULL;
		return false;
	}
	return true;
}

void shale_protocols_finish(struct shale_server *server) {
	free(server->protocols);
	server->protocols = NULL;
}
