#include <stdlib.h>
#include <wlr/types/wlr_output_layout.h>
#include <wlr/types/wlr_seat.h>
#include <wlr/types/wlr_session_lock_v1.h>
#include <scenefx/types/wlr_scene.h>

#include "shale.h"

static struct shale_output *
output_for_lock_surface(struct shale_server *server,
			struct wlr_session_lock_surface_v1 *lock_surface) {
	struct shale_output *output;
	wl_list_for_each(output, &server->outputs, link) {
		if (output->wlr_output == lock_surface->output) {
			return output;
		}
	}
	return NULL;
}

void shale_session_lock_restack(struct shale_server *server) {
	if (server == NULL || server->session_lock_surfaces.next == NULL) {
		return;
	}
	struct shale_session_lock_surface *surface;
	wl_list_for_each(surface, &server->session_lock_surfaces, link) {
		if (surface->scene_tree != NULL) {
			wlr_scene_node_raise_to_top(&surface->scene_tree->node);
		}
	}
}

static void configure_lock_surface(struct shale_session_lock_surface *surface) {
	struct shale_output *output =
	    output_for_lock_surface(surface->server, surface->lock_surface);
	if (output == NULL || output->monitor == NULL) {
		return;
	}
	struct wlr_box box = output->monitor->rectangle;
	if (surface->scene_tree != NULL) {
		wlr_scene_node_set_position(&surface->scene_tree->node, box.x,
					    box.y);
	}
	wlr_session_lock_surface_v1_configure(surface->lock_surface, box.width,
					      box.height);
}

static void lock_surface_map(struct wl_listener *listener, void *data) {
	(void)data;
	struct shale_session_lock_surface *surface =
	    wl_container_of(listener, surface, map);
	struct shale_server *server = surface->server;
	struct wlr_surface *wlr_surface = surface->lock_surface->surface;
	struct shale_toplevel *prev_toplevel = server->focused_toplevel;
	if (prev_toplevel != NULL) {
		shale_toplevel_set_activated(prev_toplevel, false);
		shale_border_update(prev_toplevel, false);
	}
	struct wlr_keyboard *keyboard = wlr_seat_get_keyboard(server->seat);
	if (keyboard != NULL) {
		wlr_seat_keyboard_notify_enter(
		    server->seat, wlr_surface, keyboard->keycodes,
		    keyboard->num_keycodes, &keyboard->modifiers);
	} else {
		wlr_seat_keyboard_notify_enter(server->seat, wlr_surface, NULL,
					       0, NULL);
	}
	server->focused_toplevel = NULL;
	shale_session_lock_restack(server);
}

static void lock_surface_unmap(struct wl_listener *listener, void *data) {
	(void)data;
	struct shale_session_lock_surface *surface =
	    wl_container_of(listener, surface, unmap);
	if (surface->scene_tree != NULL) {
		wlr_scene_node_set_enabled(&surface->scene_tree->node, false);
	}
}

static void lock_surface_commit(struct wl_listener *listener, void *data) {
	(void)data;
	struct shale_session_lock_surface *surface =
	    wl_container_of(listener, surface, commit);
	configure_lock_surface(surface);
}

static void lock_surface_destroy(struct wl_listener *listener, void *data) {
	(void)data;
	struct shale_session_lock_surface *surface =
	    wl_container_of(listener, surface, destroy);
	wl_list_remove(&surface->link);
	wl_list_remove(&surface->map.link);
	wl_list_remove(&surface->unmap.link);
	wl_list_remove(&surface->commit.link);
	wl_list_remove(&surface->destroy.link);
	if (surface->scene_tree != NULL) {
		wlr_scene_node_destroy(&surface->scene_tree->node);
	}
	free(surface);
}

static void session_lock_new_surface(struct wl_listener *listener, void *data) {
	struct shale_server *server =
	    wl_container_of(listener, server, session_lock_new_surface);
	struct wlr_session_lock_surface_v1 *lock_surface = data;
	struct shale_session_lock_surface *surface =
	    shale_xcalloc(1, sizeof(*surface));
	if (surface == NULL) {
		return;
	}
	surface->server = server;
	surface->lock_surface = lock_surface;
	surface->scene_tree = wlr_scene_subsurface_tree_create(
	    &server->scene->tree, lock_surface->surface);
	if (surface->scene_tree == NULL) {
		free(surface);
		return;
	}
	wl_list_insert(&server->session_lock_surfaces, &surface->link);

	surface->map.notify = lock_surface_map;
	wl_signal_add(&lock_surface->surface->events.map, &surface->map);
	surface->unmap.notify = lock_surface_unmap;
	wl_signal_add(&lock_surface->surface->events.unmap, &surface->unmap);
	surface->commit.notify = lock_surface_commit;
	wl_signal_add(&lock_surface->surface->events.commit, &surface->commit);
	surface->destroy.notify = lock_surface_destroy;
	wl_signal_add(&lock_surface->events.destroy, &surface->destroy);

	configure_lock_surface(surface);
	shale_session_lock_restack(server);
}

static void session_lock_unlock(struct wl_listener *listener, void *data) {
	(void)data;
	struct shale_server *server =
	    wl_container_of(listener, server, session_lock_unlock);
	server->session_lock = NULL;
}

static void session_lock_destroy(struct wl_listener *listener, void *data) {
	(void)data;
	struct shale_server *server =
	    wl_container_of(listener, server, session_lock_destroy);
	wl_list_remove(&server->session_lock_new_surface.link);
	wl_list_remove(&server->session_lock_unlock.link);
	wl_list_remove(&server->session_lock_destroy.link);
	server->session_lock = NULL;
}

static void new_session_lock(struct wl_listener *listener, void *data) {
	struct shale_server *server =
	    wl_container_of(listener, server, new_session_lock);
	struct wlr_session_lock_v1 *lock = data;
	if (server->session_lock != NULL) {
		wlr_session_lock_v1_destroy(lock);
		return;
	}
	server->session_lock = lock;
	server->session_lock_new_surface.notify = session_lock_new_surface;
	wl_signal_add(&lock->events.new_surface,
		      &server->session_lock_new_surface);
	server->session_lock_unlock.notify = session_lock_unlock;
	wl_signal_add(&lock->events.unlock, &server->session_lock_unlock);
	server->session_lock_destroy.notify = session_lock_destroy;
	wl_signal_add(&lock->events.destroy, &server->session_lock_destroy);
	wlr_session_lock_v1_send_locked(lock);
}

void shale_session_lock_init(struct shale_server *server) {
	wl_list_init(&server->session_lock_surfaces);
	server->new_session_lock.notify = new_session_lock;
	wl_signal_add(&server->session_lock_manager->events.new_lock,
		      &server->new_session_lock);
}

/* session_lock_manager is a wlroots global torn down by
 * wl_display_destroy(), which asserts events.new_lock's listener list is
 * empty first -- same class of bug as shale_seat_finish()/
 * shale_input_finish(). */
void shale_session_lock_finish(struct shale_server *server) {
	wl_list_remove(&server->new_session_lock.link);
}
