#include <stdlib.h>
#include <wlr/types/wlr_layer_shell_v1.h>
#include <scenefx/types/wlr_scene.h>
#include <wlr/types/wlr_seat.h>

#include "shale.h"

static bool layer_matches(struct shale_layer_surface *surface,
		enum zwlr_layer_shell_v1_layer layer) {
	return surface->layer_surface != NULL &&
		surface->layer_surface->current.layer == layer;
}

static bool layer_shell_ready(struct shale_server *server) {
	return server != NULL && server->layer_surfaces.next != NULL;
}

static void restack_layer(struct shale_server *server,
		enum zwlr_layer_shell_v1_layer layer) {
	if (!layer_shell_ready(server)) {
		return;
	}
	struct shale_layer_surface *surface;
	wl_list_for_each(surface, &server->layer_surfaces, link) {
		if (layer_matches(surface, layer) &&
				surface->scene_layer_surface != NULL &&
				surface->scene_layer_surface->tree != NULL) {
			wlr_scene_node_raise_to_top(
				&surface->scene_layer_surface->tree->node);
		}
	}
}

void shale_layer_restack_background_bottom(struct shale_server *server) {
	restack_layer(server, ZWLR_LAYER_SHELL_V1_LAYER_BACKGROUND);
	restack_layer(server, ZWLR_LAYER_SHELL_V1_LAYER_BOTTOM);
}

void shale_layer_restack_top_overlay(struct shale_server *server) {
	restack_layer(server, ZWLR_LAYER_SHELL_V1_LAYER_TOP);
	restack_layer(server, ZWLR_LAYER_SHELL_V1_LAYER_OVERLAY);
}

static struct shale_output *output_for_layer_surface(
		struct shale_server *server, struct wlr_layer_surface_v1 *layer_surface) {
	struct shale_output *output;
	if (layer_surface != NULL && layer_surface->output != NULL) {
		wl_list_for_each(output, &server->outputs, link) {
			if (output->wlr_output == layer_surface->output) {
				return output;
			}
		}
	}
	struct shale_monitor *focused = shale_focused_monitor(server);
	if (focused != NULL && focused->output != NULL) {
		return focused->output;
	}
	if (!wl_list_empty(&server->outputs)) {
		return wl_container_of(server->outputs.next, output, link);
	}
	return NULL;
}

static void configure_layer_for_output(struct shale_server *server,
		struct shale_output *output, enum zwlr_layer_shell_v1_layer layer,
		const struct wlr_box *full_area, struct wlr_box *usable_area) {
	struct shale_layer_surface *surface;
	wl_list_for_each(surface, &server->layer_surfaces, link) {
		if (!layer_matches(surface, layer) ||
				!surface->layer_surface->initialized ||
				output_for_layer_surface(server, surface->layer_surface) != output) {
			continue;
		}
		wlr_scene_layer_surface_v1_configure(surface->scene_layer_surface,
			full_area, usable_area);
	}
}

void shale_layer_configure_all(struct shale_server *server) {
	if (!layer_shell_ready(server)) {
		return;
	}
	struct shale_output *output;
	wl_list_for_each(output, &server->outputs, link) {
		if (output->monitor == NULL) {
			continue;
		}
		struct wlr_box full_area = output->monitor->rectangle;
		struct wlr_box usable_area = full_area;
		configure_layer_for_output(server, output,
			ZWLR_LAYER_SHELL_V1_LAYER_BACKGROUND, &full_area, &usable_area);
		configure_layer_for_output(server, output,
			ZWLR_LAYER_SHELL_V1_LAYER_BOTTOM, &full_area, &usable_area);
		configure_layer_for_output(server, output,
			ZWLR_LAYER_SHELL_V1_LAYER_TOP, &full_area, &usable_area);
		configure_layer_for_output(server, output,
			ZWLR_LAYER_SHELL_V1_LAYER_OVERLAY, &full_area, &usable_area);
		output->monitor->usable_rectangle = usable_area;
		shale_tree_relayout_monitor(server, output->monitor);
	}
	shale_scene_restack(server);
}

static void layer_surface_commit(struct wl_listener *listener, void *data) {
	struct shale_layer_surface *surface =
		wl_container_of(listener, surface, commit);
	(void)data;
	shale_layer_configure_all(surface->server);
}

static void layer_surface_map(struct wl_listener *listener, void *data) {
	struct shale_layer_surface *surface =
		wl_container_of(listener, surface, map);
	(void)data;
	shale_layer_configure_all(surface->server);
	if (surface->layer_surface->current.keyboard_interactive !=
			ZWLR_LAYER_SURFACE_V1_KEYBOARD_INTERACTIVITY_NONE) {
		struct shale_server *server = surface->server;
		struct wlr_surface *wlr_surface = surface->layer_surface->surface;
		struct wlr_surface *prev_surface =
			server->seat->keyboard_state.focused_surface;
		struct shale_toplevel *prev_toplevel = server->focused_toplevel;
		if (prev_toplevel != NULL) {
			shale_toplevel_set_activated(prev_toplevel, false);
			shale_border_update(prev_toplevel, false);
		}
		struct wlr_keyboard *keyboard = wlr_seat_get_keyboard(server->seat);
		if (keyboard != NULL) {
			wlr_seat_keyboard_notify_enter(server->seat, wlr_surface,
				keyboard->keycodes, keyboard->num_keycodes,
				&keyboard->modifiers);
		} else {
			wlr_seat_keyboard_notify_enter(server->seat, wlr_surface,
				NULL, 0, NULL);
		}
		server->focused_toplevel = NULL;
		shale_scratchpad_blur(server, prev_surface, wlr_surface);
	}
}

static void layer_surface_unmap(struct wl_listener *listener, void *data) {
	struct shale_layer_surface *surface =
		wl_container_of(listener, surface, unmap);
	(void)data;
	shale_layer_configure_all(surface->server);
}

static void layer_surface_destroy(struct wl_listener *listener, void *data) {
	struct shale_layer_surface *surface =
		wl_container_of(listener, surface, destroy);
	(void)data;
	struct shale_server *server = surface->server;
	wl_list_remove(&surface->link);
	wl_list_remove(&surface->commit.link);
	wl_list_remove(&surface->map.link);
	wl_list_remove(&surface->unmap.link);
	wl_list_remove(&surface->new_popup.link);
	wl_list_remove(&surface->destroy.link);
	free(surface);
	shale_layer_configure_all(server);
}

static void layer_surface_new_popup(struct wl_listener *listener, void *data) {
	struct shale_layer_surface *surface =
		wl_container_of(listener, surface, new_popup);
	struct wlr_xdg_popup *xdg_popup = data;
	if (surface->scene_layer_surface == NULL ||
			surface->scene_layer_surface->tree == NULL) {
		return;
	}
	xdg_popup->base->data = wlr_scene_xdg_surface_create(
		surface->scene_layer_surface->tree, xdg_popup->base);
}

static void server_new_layer_surface(struct wl_listener *listener, void *data) {
	struct shale_server *server =
		wl_container_of(listener, server, new_layer_surface);
	struct wlr_layer_surface_v1 *layer_surface = data;
	struct shale_output *output = output_for_layer_surface(server, layer_surface);
	if (layer_surface->output == NULL && output != NULL) {
		layer_surface->output = output->wlr_output;
	}

	struct shale_layer_surface *surface = calloc(1, sizeof(*surface));
	if (surface == NULL) {
		wlr_layer_surface_v1_destroy(layer_surface);
		return;
	}
	surface->server = server;
	surface->layer_surface = layer_surface;
	surface->scene_layer_surface =
		wlr_scene_layer_surface_v1_create(&server->scene->tree, layer_surface);
	if (surface->scene_layer_surface == NULL) {
		free(surface);
		wlr_layer_surface_v1_destroy(layer_surface);
		return;
	}
	layer_surface->surface->data = surface->scene_layer_surface->tree;

	surface->commit.notify = layer_surface_commit;
	wl_signal_add(&layer_surface->surface->events.commit, &surface->commit);
	surface->map.notify = layer_surface_map;
	wl_signal_add(&layer_surface->surface->events.map, &surface->map);
	surface->unmap.notify = layer_surface_unmap;
	wl_signal_add(&layer_surface->surface->events.unmap, &surface->unmap);
	surface->new_popup.notify = layer_surface_new_popup;
	wl_signal_add(&layer_surface->events.new_popup, &surface->new_popup);
	surface->destroy.notify = layer_surface_destroy;
	wl_signal_add(&layer_surface->events.destroy, &surface->destroy);
	wl_list_insert(&server->layer_surfaces, &surface->link);

	shale_layer_configure_all(server);
}

void shale_layer_shell_init(struct shale_server *server) {
	wl_list_init(&server->layer_surfaces);
	server->layer_shell = wlr_layer_shell_v1_create(server->wl_display, 5);
	server->new_layer_surface.notify = server_new_layer_surface;
	wl_signal_add(&server->layer_shell->events.new_surface,
		&server->new_layer_surface);
}
