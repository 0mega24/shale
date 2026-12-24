// SPDX-License-Identifier: BSD-2-Clause
#include <wlr/types/wlr_color_management_v1.h>
#include <wlr/types/wlr_gamma_control_v1.h>
#include <wlr/types/wlr_linux_dmabuf_v1.h>

#include "shale.h"
#include "render/fx/scene.h"

bool shale_fx_scene_init(struct shale_server *server) {
	if (server == NULL || server->scene == NULL) {
		return false;
	}
	for (int i = 0; i < SHALE_FX_LAYER_COUNT; i++) {
		server->fx_layers[i] = wlr_scene_tree_create(&server->scene->tree);
		if (server->fx_layers[i] == NULL) {
			return false;
		}
	}
	return true;
}

struct wlr_scene_tree *shale_fx_layer(struct shale_server *server, enum shale_fx_layer layer) {
	if (server == NULL || layer < 0 || layer >= SHALE_FX_LAYER_COUNT) {
		return NULL;
	}
	if (server->fx_layers[layer] != NULL) {
		return server->fx_layers[layer];
	}
	/* Small unit fixtures may construct only a bare scene.  Production
	 * startup always calls shale_fx_scene_init() before creating nodes. */
	return server->scene != NULL ? &server->scene->tree : NULL;
}

void shale_fx_raise_shell(struct shale_server *server, bool above_modal) {
	struct wlr_scene_tree *top = shale_fx_layer(server, SHALE_FX_TOP);
	struct wlr_scene_tree *overlay = shale_fx_layer(server, SHALE_FX_OVERLAY);
	enum shale_fx_layer below_top = above_modal ? SHALE_FX_MODAL : SHALE_FX_SCRATCHPAD;
	enum shale_fx_layer below_overlay = above_modal ? SHALE_FX_TOP : SHALE_FX_FADE;
	wlr_scene_node_place_above(&top->node, &shale_fx_layer(server, below_top)->node);
	wlr_scene_node_place_above(&overlay->node, &shale_fx_layer(server, below_overlay)->node);
}

bool shale_scene_init(struct shale_server *server) {
	server->scene = wlr_scene_create();
	if (server->scene == NULL || !shale_fx_scene_init(server)) {
		shale_log_error("failed to create the layers of the scene");
		return false;
	}
	server->scene->restack_xwayland_surfaces = false; /* shale_xwayland_restack does it */
	if (server->linux_dmabuf != NULL) {
		wlr_scene_set_linux_dmabuf_v1(server->scene, server->linux_dmabuf);
	}
	if (server->gamma_control_manager != NULL) {
		wlr_scene_set_gamma_control_manager_v1(server->scene,
						       server->gamma_control_manager);
	}
	server->scene_layout = wlr_scene_attach_output_layout(server->scene, server->output_layout);
	return true;
}

bool shale_scene_colors_init(struct shale_server *server) {
	/* The others are for a monitor in HDR, so a session without one does not offer them. No ICC
	 * and no transformations: the renderer cannot do them. */
	const enum wp_color_manager_v1_render_intent intents[] = {
	    WP_COLOR_MANAGER_V1_RENDER_INTENT_PERCEPTUAL};
	const enum wp_color_manager_v1_transfer_function functions[] = {
	    WP_COLOR_MANAGER_V1_TRANSFER_FUNCTION_GAMMA22,
	    WP_COLOR_MANAGER_V1_TRANSFER_FUNCTION_ST2084_PQ};
	const enum wp_color_manager_v1_primaries primaries[] = {
	    WP_COLOR_MANAGER_V1_PRIMARIES_SRGB, WP_COLOR_MANAGER_V1_PRIMARIES_BT2020};
	size_t count = shale_lua_turns_on(server, "hdr") ? 2 : 1;
	struct wlr_color_manager_v1 *manager =
	    wlr_color_manager_v1_create(server->wl_display, 1,
					&(struct wlr_color_manager_v1_options){
					    .features.parametric = true,
					    .features.set_mastering_display_primaries = count == 2,
					    .render_intents = intents,
					    .render_intents_len = 1,
					    .transfer_functions = functions,
					    .transfer_functions_len = count,
					    .primaries = primaries,
					    .primaries_len = count});
	if (manager == NULL) {
		shale_log_error("failed to initialize color management");
		return false;
	}
	wlr_scene_set_color_manager_v1(server->scene, manager);
	return true;
}

void shale_scene_finish(struct shale_server *server) {
	/* Pinned wlroots omits this listener from its scene destructor. Detach
	 * before freeing the scene so display teardown cannot call freed
	 * memory. */
	if (server->scene->color_manager_v1) {
		wl_list_remove(&server->scene->WLR_PRIVATE.color_manager_v1_destroy.link);
		server->scene->color_manager_v1 = NULL;
	}
	shale_scene_close_snapshots_finish(server);
	wlr_scene_node_destroy(&server->scene->tree.node);
}
