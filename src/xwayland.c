#include <stdlib.h>
#include <string.h>
#include <scenefx/types/wlr_scene.h>
#include <wlr/util/log.h>
#include <wlr/xwayland.h>

#include "shale.h"

static void xwayland_surface_commit(struct wl_listener *listener, void *data) {
	(void)data;
	struct shale_toplevel *toplevel =
	    wl_container_of(listener, toplevel, commit);
	if (toplevel->node != NULL)
		shale_overview_mark_dirty(toplevel->server, toplevel->node->id);
}

static void xwayland_surface_unmap(struct wl_listener *listener, void *data) {
	struct shale_toplevel *toplevel =
	    wl_container_of(listener, toplevel, unmap);
	(void)data;

	if (toplevel->xwayland_surface == NULL) {
		return;
	}
	if (toplevel->xwayland_surface->override_redirect) {
		wlr_scene_node_set_enabled(&toplevel->scene_tree->node, false);
		return;
	}
	if (!toplevel->close_snapshot_started) {
		toplevel->close_snapshot_started =
		    shale_toplevel_start_close_snapshot(toplevel);
	}
	shale_foreign_toplevel_destroy(toplevel);
	shale_toplevel_reset_animation_state(toplevel);
	if (toplevel == toplevel->server->grabbed_toplevel) {
		shale_reset_cursor_mode(toplevel->server);
	}
	shale_layer_forget_toplevel(toplevel->server, toplevel);
	if (toplevel == toplevel->server->focused_toplevel) {
		toplevel->server->focused_toplevel = NULL;
	}
	if (toplevel->scratchpad_entry != NULL) {
		shale_scratchpad_remove(toplevel);
	} else if (toplevel->floating_entry != NULL) {
		shale_tree_remove_floating_toplevel(toplevel->server, toplevel);
	} else {
		shale_tree_remove_toplevel(toplevel->server, toplevel);
	}
	shale_overview_request_rebuild(toplevel->server);
	shale_corner_update(toplevel);
}

static void xwayland_surface_map(struct wl_listener *listener, void *data) {
	struct shale_toplevel *toplevel =
	    wl_container_of(listener, toplevel, map);
	(void)data;

	if (toplevel->xwayland_surface == NULL) {
		return;
	}
	if (toplevel->xwayland_surface->override_redirect) {
		wlr_scene_node_set_position(&toplevel->scene_tree->node,
					    toplevel->xwayland_surface->x,
					    toplevel->xwayland_surface->y);
		wlr_scene_node_set_enabled(&toplevel->scene_tree->node, true);
		if (wlr_xwayland_surface_override_redirect_wants_focus(
			toplevel->xwayland_surface)) {
			shale_focus_toplevel(
			    toplevel, toplevel->xwayland_surface->surface);
		}
		shale_output_schedule_all_frames(toplevel->server);
		return;
	}
	shale_toplevel_map(toplevel);
}

static void xwayland_surface_dissociate(struct wl_listener *listener,
					void *data) {
	struct shale_toplevel *toplevel =
	    wl_container_of(listener, toplevel, dissociate);
	(void)data;

	if (toplevel->xwayland_surface != NULL &&
	    toplevel->xwayland_surface->surface != NULL) {
		wl_list_remove(&toplevel->map.link);
		wl_list_remove(&toplevel->unmap.link);
		wl_list_remove(&toplevel->commit.link);
	}
	if (toplevel->scene_tree != NULL) {
		shale_corner_update(toplevel);
		wlr_scene_node_destroy(&toplevel->scene_tree->node);
		toplevel->scene_tree = NULL;
		toplevel->content_tree = NULL;
		toplevel->blur = NULL;
		for (int i = 0; i < 4; i++) {
			toplevel->border[i] = NULL;
			toplevel->border_corner[i] = NULL;
		}
		toplevel->dim_overlay = NULL;
		toplevel->shadow = NULL;
	}
	if (toplevel->image_capture_tree != NULL) {
		wlr_scene_node_destroy(&toplevel->image_capture_tree->node);
		toplevel->image_capture_tree = NULL;
	}
}

static void xwayland_surface_associate(struct wl_listener *listener,
				       void *data) {
	struct shale_toplevel *toplevel =
	    wl_container_of(listener, toplevel, associate);
	(void)data;

	if (toplevel->xwayland_surface == NULL ||
	    toplevel->xwayland_surface->surface == NULL) {
		return;
	}
	toplevel->scene_tree = wlr_scene_tree_create(
	    shale_fx_layer(toplevel->server, SHALE_FX_TILED_NORMAL));
	if (toplevel->scene_tree == NULL) {
		return;
	}
	if (!shale_fx_blur_toplevel_create(toplevel)) {
		wlr_scene_node_destroy(&toplevel->scene_tree->node);
		toplevel->scene_tree = NULL;
		return;
	}
	toplevel->unmap.notify = xwayland_surface_unmap;
	wl_signal_add(&toplevel->xwayland_surface->surface->events.unmap,
		      &toplevel->unmap);
	toplevel->content_tree = wlr_scene_subsurface_tree_create(
	    toplevel->scene_tree, toplevel->xwayland_surface->surface);
	if (toplevel->content_tree == NULL) {
		wl_list_remove(&toplevel->unmap.link);
		wlr_scene_node_destroy(&toplevel->scene_tree->node);
		toplevel->scene_tree = NULL;
		toplevel->blur = NULL;
		return;
	}
	toplevel->image_capture_tree = wlr_scene_subsurface_tree_create(
	    &toplevel->image_capture_scene->tree,
	    toplevel->xwayland_surface->surface);
	if (toplevel->image_capture_tree == NULL) {
		wl_list_remove(&toplevel->unmap.link);
		wlr_scene_node_destroy(&toplevel->scene_tree->node);
		toplevel->scene_tree = NULL;
		toplevel->content_tree = NULL;
		toplevel->blur = NULL;
		return;
	}
	toplevel->scene_tree->node.data = toplevel;
	toplevel->content_tree->node.data = toplevel;
	wlr_scene_node_set_enabled(&toplevel->scene_tree->node, false);

	toplevel->map.notify = xwayland_surface_map;
	wl_signal_add(&toplevel->xwayland_surface->surface->events.map,
		      &toplevel->map);
	toplevel->commit.notify = xwayland_surface_commit;
	wl_signal_add(&toplevel->xwayland_surface->surface->events.commit,
		      &toplevel->commit);
}

static void xwayland_surface_request_configure(struct wl_listener *listener,
					       void *data) {
	struct shale_toplevel *toplevel =
	    wl_container_of(listener, toplevel, request_configure);
	struct wlr_xwayland_surface_configure_event *event = data;

	if (toplevel->xwayland_surface == NULL) {
		return;
	}
	if (toplevel->node != NULL && toplevel->node->state != NODE_FLOATING) {
		shale_tree_relayout(toplevel->server);
		return;
	}

	if (toplevel->node != NULL) {
		shale_toplevel_apply_outer_box(
		    toplevel, (struct wlr_box){event->x, event->y, event->width,
					       event->height});
		shale_border_update(
		    toplevel,
		    toplevel->server->seat->keyboard_state.focused_surface ==
			shale_toplevel_surface(toplevel));
	}
}

static void xwayland_surface_request_activate(struct wl_listener *listener,
					      void *data) {
	struct shale_toplevel *toplevel =
	    wl_container_of(listener, toplevel, request_activate);
	(void)data;
	shale_focus_toplevel(toplevel, shale_toplevel_surface(toplevel));
}

static void xwayland_surface_request_fullscreen(struct wl_listener *listener,
						void *data) {
	struct shale_toplevel *toplevel =
	    wl_container_of(listener, toplevel, request_fullscreen);
	(void)data;
	shale_tree_set_fullscreen(toplevel->server, toplevel,
				  toplevel->xwayland_surface->fullscreen);
	shale_foreign_toplevel_update(toplevel);
}

static void xwayland_surface_set_title(struct wl_listener *listener,
				       void *data) {
	(void)data;
	struct shale_toplevel *toplevel =
	    wl_container_of(listener, toplevel, set_title);
	shale_foreign_toplevel_update(toplevel);
}

static void xwayland_surface_set_class(struct wl_listener *listener,
				       void *data) {
	(void)data;
	struct shale_toplevel *toplevel =
	    wl_container_of(listener, toplevel, set_class);
	shale_foreign_toplevel_update(toplevel);
}

static void xwayland_surface_destroy(struct wl_listener *listener, void *data) {
	struct shale_toplevel *toplevel =
	    wl_container_of(listener, toplevel, destroy);
	(void)data;

	if (toplevel->scene_tree != NULL) {
		xwayland_surface_unmap(&toplevel->unmap, NULL);
		wl_list_remove(&toplevel->commit.link);
		shale_corner_update(toplevel);
		wlr_scene_node_destroy(&toplevel->scene_tree->node);
		toplevel->scene_tree = NULL;
		toplevel->content_tree = NULL;
		toplevel->blur = NULL;
		for (int i = 0; i < 4; i++) {
			toplevel->border[i] = NULL;
			toplevel->border_corner[i] = NULL;
		}
		toplevel->dim_overlay = NULL;
		toplevel->shadow = NULL;
	}
	for (int i = 0; i < 4; i++) {
		if (toplevel->border[i] != NULL) {
			wlr_scene_node_destroy(&toplevel->border[i]->node);
		}
		if (toplevel->border_corner[i] != NULL) {
			wlr_scene_node_destroy(
			    &toplevel->border_corner[i]->node);
		}
	}
	if (toplevel->image_capture_scene != NULL) {
		wlr_scene_node_destroy(
		    &toplevel->image_capture_scene->tree.node);
		toplevel->image_capture_scene = NULL;
		toplevel->image_capture_tree = NULL;
		toplevel->image_capture_source = NULL;
	}
	wl_list_remove(&toplevel->destroy.link);
	wl_list_remove(&toplevel->associate.link);
	wl_list_remove(&toplevel->dissociate.link);
	wl_list_remove(&toplevel->request_configure.link);
	wl_list_remove(&toplevel->request_move.link);
	wl_list_remove(&toplevel->request_resize.link);
	wl_list_remove(&toplevel->request_fullscreen.link);
	wl_list_remove(&toplevel->request_activate.link);
	wl_list_remove(&toplevel->set_title.link);
	wl_list_remove(&toplevel->set_class.link);
	free(toplevel);
}

static void xwayland_surface_ignore(struct wl_listener *listener, void *data) {
	(void)listener;
	(void)data;
}

static void new_xwayland_surface(struct wl_listener *listener, void *data) {
	struct shale_server *server =
	    wl_container_of(listener, server, new_xwayland_surface);
	struct wlr_xwayland_surface *surface = data;

	struct shale_toplevel *toplevel = shale_xcalloc(1, sizeof(*toplevel));
	toplevel->server = server;
	toplevel->xwayland_surface = surface;
	toplevel->image_capture_scene = wlr_scene_create();
	if (toplevel->image_capture_scene == NULL) {
		free(toplevel);
		return;
	}
	wl_list_init(&toplevel->corner_masks);
	toplevel->corner_masks_initialized = true;
	surface->data = toplevel;

	toplevel->destroy.notify = xwayland_surface_destroy;
	wl_signal_add(&surface->events.destroy, &toplevel->destroy);
	toplevel->associate.notify = xwayland_surface_associate;
	wl_signal_add(&surface->events.associate, &toplevel->associate);
	toplevel->dissociate.notify = xwayland_surface_dissociate;
	wl_signal_add(&surface->events.dissociate, &toplevel->dissociate);
	toplevel->request_configure.notify = xwayland_surface_request_configure;
	wl_signal_add(&surface->events.request_configure,
		      &toplevel->request_configure);
	toplevel->request_move.notify = xwayland_surface_ignore;
	wl_signal_add(&surface->events.request_move, &toplevel->request_move);
	toplevel->request_resize.notify = xwayland_surface_ignore;
	wl_signal_add(&surface->events.request_resize,
		      &toplevel->request_resize);
	toplevel->request_fullscreen.notify =
	    xwayland_surface_request_fullscreen;
	wl_signal_add(&surface->events.request_fullscreen,
		      &toplevel->request_fullscreen);
	toplevel->request_activate.notify = xwayland_surface_request_activate;
	wl_signal_add(&surface->events.request_activate,
		      &toplevel->request_activate);
	toplevel->set_title.notify = xwayland_surface_set_title;
	wl_signal_add(&surface->events.set_title, &toplevel->set_title);
	toplevel->set_class.notify = xwayland_surface_set_class;
	wl_signal_add(&surface->events.set_class, &toplevel->set_class);
}

static bool start_xwayland(struct shale_server *server) {
	if (server->xwayland != NULL) {
		return true;
	}
	if (server->compositor == NULL || server->seat == NULL) {
		shale_log_error("xwayland: compositor/seat not ready");
		return false;
	}
	server->xwayland =
	    wlr_xwayland_create(server->wl_display, server->compositor, true);
	if (server->xwayland == NULL) {
		shale_log_error("xwayland: failed to create lazy server");
		return true;
	}
	wlr_xwayland_set_seat(server->xwayland, server->seat);
	server->new_xwayland_surface.notify = new_xwayland_surface;
	wl_signal_add(&server->xwayland->events.new_surface,
		      &server->new_xwayland_surface);
	if (server->xwayland->display_name != NULL) {
		setenv("DISPLAY", server->xwayland->display_name, true);
		shale_session_import_environment();
		shale_log_info("xwayland: DISPLAY=%s",
			       server->xwayland->display_name);
	}
	return true;
}

static void unset_xwayland_display(struct shale_server *server) {
	if (server->xwayland == NULL ||
	    server->xwayland->display_name == NULL) {
		return;
	}
	const char *display = getenv("DISPLAY");
	if (display != NULL &&
	    strcmp(display, server->xwayland->display_name) == 0) {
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
