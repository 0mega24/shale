// SPDX-License-Identifier: BSD-2-Clause
#include <scenefx/types/wlr_scene.h>

#include "shale.h"

void shale_scene_finish(struct shale_server *server) {
	/* Pinned SceneFX omits this listener from its scene destructor. Detach
	 * before freeing the scene so display teardown cannot call freed
	 * memory. */
	if (server->scene->color_manager_v1) {
		wl_list_remove(&server->scene->WLR_PRIVATE.color_manager_v1_destroy.link);
		server->scene->color_manager_v1 = NULL;
	}
	shale_scene_close_snapshots_finish(server);
	wlr_scene_node_destroy(&server->scene->tree.node);
}
