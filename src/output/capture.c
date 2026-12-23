// SPDX-License-Identifier: BSD-2-Clause
#include <stdlib.h>

#include "shale.h"

struct wlr_scene *shale_capture_scene_create(void) {
	struct wlr_scene *scene = wlr_scene_create();
	if (scene != NULL) {
		scene->restack_xwayland_surfaces = false; /* a capture must not raise the window */
	}
	return scene;
}

bool shale_capture_answers(struct wlr_surface *surface, struct wlr_output *capture) {
	struct wlr_surface_output *shown;
	wl_list_for_each(shown, &surface->current_outputs, link) {
		if (shown->output != capture && !shown->WLR_PRIVATE.suspended) {
			return false; /* the next frame of that monitor answers */
		}
	}
	return true;
}

struct waiting_ctx {
	struct shale_server *server;
	struct wlr_output *capture;
};

static void schedule_waiting_surface(struct wlr_scene_buffer *buffer, int sx, int sy, void *data) {
	(void)sx;
	(void)sy;
	struct waiting_ctx *ctx = data;
	struct wlr_scene_surface *scene_surface = wlr_scene_surface_try_from_buffer(buffer);
	if (scene_surface == NULL) {
		return;
	}
	struct wlr_surface *surface = scene_surface->surface;
	if ((!wl_list_empty(&surface->current.frame_callback_list) ||
	     shale_pacing_waits(ctx->server, surface)) &&
	    shale_capture_answers(surface, ctx->capture)) {
		wlr_output_schedule_frame(ctx->capture);
	}
}

/* wlroots schedules the answer to a frame callback at the commit, on the monitor that shows the
 * surface then. When no monitor shows it any more, the capture has to answer, also a FIFO client.
 * Each frame has to ask, as test/contract/random_session.py proves (check_recorded). */
void shale_capture_answer_waiting(struct shale_server *server) {
	if (server->demand == 0) {
		return;
	}
	struct shale_toplevel *toplevel;
	wl_list_for_each(toplevel, &server->capture_toplevels, capture_link) {
		if (toplevel->demand == 0 || toplevel->image_capture_scene == NULL) {
			continue;
		}
		struct wlr_scene_output *capture;
		wl_list_for_each(capture, &toplevel->image_capture_scene->outputs, link) {
			struct waiting_ctx ctx = {server, capture->output};
			wlr_scene_node_for_each_buffer(&toplevel->image_capture_scene->tree.node,
						       schedule_waiting_surface, &ctx);
		}
	}
}

bool shale_toplevel_capture_create(struct shale_toplevel *toplevel) {
	/* A persistent X11 menu XID can be temporarily dissociated from its
	 * wl_surface. Restore its capture scene on associate, not on unlock. */
	if (toplevel->server->session_locked || toplevel->is_private ||
	    !shale_toplevel_surface(toplevel)) {
		return true;
	}
	toplevel->image_capture_scene = shale_capture_scene_create();
	if (toplevel->image_capture_scene == NULL) {
		return false;
	}
	if (toplevel->xdg_toplevel) {
		toplevel->image_capture_tree = wlr_scene_xdg_surface_create(
		    &toplevel->image_capture_scene->tree, toplevel->xdg_toplevel->base);
	} else {
		toplevel->image_capture_tree = wlr_scene_subsurface_tree_create(
		    &toplevel->image_capture_scene->tree, shale_toplevel_surface(toplevel));
	}
	if (toplevel->image_capture_tree == NULL) {
		wlr_scene_node_destroy(&toplevel->image_capture_scene->tree.node);
		toplevel->image_capture_scene = NULL;
		return false;
	}
	return true;
}

void shale_toplevel_capture_set_locked(struct shale_server *server, bool locked) {
	struct shale_toplevel *toplevel;
	wl_list_for_each(toplevel, &server->capture_toplevels, capture_link) {
		if (locked) {
			shale_toplevel_capture_destroy(toplevel);
		} else if (toplevel->image_capture_scene == NULL) {
			if (!shale_toplevel_capture_create(toplevel)) {
				shale_log_error("failed to restore window capture scene");
			}
		}
	}
}
