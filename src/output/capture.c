// SPDX-License-Identifier: BSD-2-Clause
#include <stdlib.h>
#include <wlr/types/wlr_ext_foreign_toplevel_list_v1.h>
#include <wlr/types/wlr_ext_image_capture_source_v1.h>
#include <wlr/types/wlr_ext_image_copy_capture_v1.h>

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
	if (toplevel->server->session_locked || toplevel->privacy != SHALE_PRIVATE_NO ||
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
				shale_log_error(
				    "the picture of a window: its scene is not back in place");
			}
		}
	}
}

static void handle_source_request(struct wl_listener *listener, void *data) {
	struct shale_server *server =
	    wl_container_of(listener, server, ext_foreign_toplevel_image_capture_source_request);
	struct wlr_ext_foreign_toplevel_image_capture_source_manager_v1_request *request = data;
	struct shale_toplevel *toplevel = NULL;
	if (request->toplevel_handle != NULL) {
		toplevel = request->toplevel_handle->data;
	}
	struct wlr_ext_image_capture_source_v1 *source = NULL;
	if (!server->session_locked && toplevel != NULL && toplevel->image_capture_scene != NULL) {
		if (toplevel->image_capture_source == NULL) {
			toplevel->image_capture_source =
			    wlr_ext_image_capture_source_v1_create_with_scene_node(
				&toplevel->image_capture_scene->tree.node,
				wl_display_get_event_loop(server->wl_display), server->allocator,
				server->renderer);
		}
		source = toplevel->image_capture_source;
	}
	wlr_ext_foreign_toplevel_image_capture_source_manager_v1_request_accept(request, source);
}

struct capture_session {
	struct shale_toplevel *toplevel;
	struct wl_listener destroy, frame;
};

/* A recording lets a FIFO client go on when no monitor does. */
static void capture_session_frame(struct wl_listener *listener, void *data) {
	struct capture_session *session = wl_container_of(listener, session, frame);
	struct wlr_surface *surface = shale_toplevel_surface(session->toplevel);
	if (surface != NULL && shale_capture_answers(surface, data)) {
		shale_pacing_latched(session->toplevel->server, data);
	}
}

/* The window outlives its sessions: it destroys its capture source, which ends them, before it is
 * freed. */
static void capture_session_destroyed(struct wl_listener *listener, void *data) {
	(void)data;
	struct capture_session *session = wl_container_of(listener, session, destroy);
	shale_toplevel_demand(session->toplevel, -1);
	wl_list_remove(&session->destroy.link);
	wl_list_remove(&session->frame.link);
	free(session);
}

static void handle_new_session(struct wl_listener *listener, void *data) {
	struct shale_server *server = wl_container_of(listener, server, new_capture_session);
	struct wlr_ext_image_copy_capture_session_v1 *wlr_session = data;
	struct shale_toplevel *toplevel;
	wl_list_for_each(toplevel, &server->capture_toplevels, capture_link) {
		if (toplevel->image_capture_source != wlr_session->source) {
			continue;
		}
		struct capture_session *session = shale_xcalloc(1, sizeof(*session));
		session->toplevel = toplevel;
		session->destroy.notify = capture_session_destroyed;
		wl_signal_add(&wlr_session->events.destroy, &session->destroy);
		struct wlr_scene_output *capture =
		    wl_container_of(toplevel->image_capture_scene->outputs.next, capture, link);
		session->frame.notify = capture_session_frame;
		wl_signal_add(&capture->output->events.frame, &session->frame);
		shale_toplevel_demand(toplevel, 1);
		shale_recording_watch(server, wlr_session, capture->output, toplevel);
		return;
	}
	struct wlr_output *output =
	    wlr_output_try_from_ext_image_capture_source_v1(wlr_session->source);
	if (output != NULL) {
		shale_recording_watch(server, wlr_session, output, NULL);
	}
}

void shale_capture_init(struct shale_server *server) {
	wl_list_init(&server->recordings);
	wl_list_init(&server->copiers);
	server->ext_image_copy_capture_manager =
	    wlr_ext_image_copy_capture_manager_v1_create(server->wl_display, 1);
	if (server->ext_image_copy_capture_manager != NULL) {
		server->new_capture_session.notify = handle_new_session;
		wl_signal_add(&server->ext_image_copy_capture_manager->events.new_session,
			      &server->new_capture_session);
	}
	server->ext_output_image_capture_source_manager =
	    wlr_ext_output_image_capture_source_manager_v1_create(server->wl_display, 1);
	server->ext_foreign_toplevel_image_capture_source_manager =
	    wlr_ext_foreign_toplevel_image_capture_source_manager_v1_create(server->wl_display, 1);
	if (server->ext_foreign_toplevel_image_capture_source_manager != NULL) {
		server->ext_foreign_toplevel_image_capture_source_request.notify =
		    handle_source_request;
		wl_signal_add(
		    &server->ext_foreign_toplevel_image_capture_source_manager->events.new_request,
		    &server->ext_foreign_toplevel_image_capture_source_request);
	}
}

void shale_capture_finish(struct shale_server *server) {
	if (server->ext_image_copy_capture_manager != NULL) {
		wl_list_remove(&server->new_capture_session.link);
		server->ext_image_copy_capture_manager = NULL;
	}
	if (server->ext_foreign_toplevel_image_capture_source_manager != NULL) {
		wl_list_remove(&server->ext_foreign_toplevel_image_capture_source_request.link);
		server->ext_foreign_toplevel_image_capture_source_manager = NULL;
	}
}
