#include <fnmatch.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <wlr/types/wlr_compositor.h>
#include <wlr/types/wlr_layer_shell_v1.h>
#include <scenefx/types/wlr_scene.h>
#include <wlr/types/wlr_seat.h>

#include "shale.h"

/* Namespace-based matching for animation.layer.<namespace-glob>=<profile>
 * config keys -- the layer-shell analogue of the rule engine's app-id
 * matching (layer surfaces have no app_id/instance/title, only a wlroots
 * "namespace" string, e.g. "waybar"/"mako"/"wofi"). */
static bool layer_namespace_profile(struct shale_server *server,
				    const char *namespace, char *out,
				    size_t out_len) {
	if (namespace == NULL || namespace[0] == '\0') {
		return false;
	}
	struct shale_config_entry *e;
	wl_list_for_each(e, &server->config.entries, link) {
		if (strncmp(e->key, "animation.layer.", 16) != 0) {
			continue;
		}
		if (fnmatch(e->key + 16, namespace, 0) == 0) {
			snprintf(out, out_len, "%.63s", e->value);
			return true;
		}
	}
	return false;
}

static const char *layer_resolve_profile(struct shale_layer_surface *surface) {
	if (surface->animation_profile_override[0] != '\0') {
		return surface->animation_profile_override;
	}
	const char *name =
	    shale_config_get(surface->server, "animation.profile");
	return name != NULL && name[0] != '\0' ? name : "default";
}

/* Minimal layer-shell effects: opacity-only open/show fade. No close/
 * teardown animation -- layer-shell teardown is always client-initiated
 * (e.g. waybar exiting), closer to toplevel self-unmap (must stay instant)
 * than a Shale-initiated close, and animating it would require keeping a
 * zombie scene node alive past the wlroots object's destruction. */
static void
layer_surface_start_open_animation(struct shale_layer_surface *surface) {
	const char *profile = layer_resolve_profile(surface);
	const struct shale_anim_kind_spec *spec =
	    shale_anim_profile_resolve_kind(surface->server, profile,
					    SHALE_ANIM_KIND_OPEN);
	if (spec->duration_ms == 0 ||
	    !(spec->tracks & SHALE_ANIM_TRACK_OPACITY)) {
		return;
	}
	surface->anim = (struct shale_animation_state){
	    .active = true,
	    .tracks = SHALE_ANIM_TRACK_OPACITY,
	    .start_ms = shale_now_msec(),
	    .duration_ms = spec->duration_ms,
	    .curve = spec->curve,
	    .opacity_from = 0.0,
	    .opacity_to = 1.0,
	};
	shale_animation_kick(surface->server);
}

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

void shale_layer_forget_toplevel(struct shale_server *server,
				 struct shale_toplevel *toplevel) {
	if (!layer_shell_ready(server)) {
		return;
	}
	struct shale_layer_surface *surface;
	wl_list_for_each(surface, &server->layer_surfaces, link) {
		if (surface->restore_focus == toplevel) {
			surface->restore_focus = NULL;
		}
	}
}

static struct shale_output *
output_for_layer_surface(struct shale_server *server,
			 struct wlr_layer_surface_v1 *layer_surface) {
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
				       struct shale_output *output,
				       enum zwlr_layer_shell_v1_layer layer,
				       const struct wlr_box *full_area,
				       struct wlr_box *usable_area) {
	struct shale_layer_surface *surface;
	wl_list_for_each(surface, &server->layer_surfaces, link) {
		if (!layer_matches(surface, layer) ||
		    !surface->layer_surface->initialized ||
		    output_for_layer_surface(server, surface->layer_surface) !=
			output) {
			continue;
		}
		wlr_scene_layer_surface_v1_configure(
		    surface->scene_layer_surface, full_area, usable_area);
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
					   ZWLR_LAYER_SHELL_V1_LAYER_BACKGROUND,
					   &full_area, &usable_area);
		configure_layer_for_output(server, output,
					   ZWLR_LAYER_SHELL_V1_LAYER_BOTTOM,
					   &full_area, &usable_area);
		configure_layer_for_output(server, output,
					   ZWLR_LAYER_SHELL_V1_LAYER_TOP,
					   &full_area, &usable_area);
		configure_layer_for_output(server, output,
					   ZWLR_LAYER_SHELL_V1_LAYER_OVERLAY,
					   &full_area, &usable_area);
		output->monitor->usable_rectangle = usable_area;
		shale_tree_relayout_monitor(server, output->monitor);
	}
	shale_scene_restack(server);
}

/* Whether the parts of layer_surface->current that shale_layer_configure_all()
 * actually acts on (anchor/margin/exclusive zone/desired size/layer) differ
 * from what we last configured against. Ignores fields like
 * keyboard_interactive and configure_serial that don't affect arrangement. */
static bool layer_arrangement_changed(struct shale_layer_surface *surface) {
	if (!surface->arrangement_cached) {
		return true;
	}
	const struct wlr_layer_surface_v1_state *cur =
	    &surface->layer_surface->current;
	const struct wlr_layer_surface_v1_state *prev =
	    &surface->cached_arrangement;
	struct wlr_output *output = surface->layer_surface->output != NULL
					? surface->layer_surface->output
					: NULL;
	return cur->anchor != prev->anchor ||
	       cur->exclusive_zone != prev->exclusive_zone ||
	       cur->exclusive_edge != prev->exclusive_edge ||
	       cur->margin.top != prev->margin.top ||
	       cur->margin.right != prev->margin.right ||
	       cur->margin.bottom != prev->margin.bottom ||
	       cur->margin.left != prev->margin.left ||
	       cur->desired_width != prev->desired_width ||
	       cur->desired_height != prev->desired_height ||
	       cur->layer != prev->layer || output != surface->cached_output;
}

static void layer_surface_commit(struct wl_listener *listener, void *data) {
	struct shale_layer_surface *surface =
	    wl_container_of(listener, surface, commit);
	(void)data;
	if (layer_matches(surface, ZWLR_LAYER_SHELL_V1_LAYER_BACKGROUND)) {
		shale_output_mark_optimized_blur_dirty(output_for_layer_surface(
		    surface->server, surface->layer_surface));
	}
	if (!surface->layer_surface->initial_commit &&
	    !layer_arrangement_changed(surface)) {
		return;
	}
	surface->cached_arrangement = surface->layer_surface->current;
	surface->cached_output = surface->layer_surface->output;
	surface->arrangement_cached = true;
	shale_layer_configure_all(surface->server);
}

static void layer_surface_map(struct wl_listener *listener, void *data) {
	struct shale_layer_surface *surface =
	    wl_container_of(listener, surface, map);
	(void)data;
	shale_layer_configure_all(surface->server);
	/* Unconditional, not just when an open animation kicks a frame: on a
	 * fully idle desktop (nothing animating, no already-mapped window
	 * driving its own frame_callback loop) nothing else guarantees this
	 * output ever renders again, so a newly mapped layer surface (e.g. a
	 * launcher) would sit invisible/hung forever without this -- its scene
	 * buffer needs at least one real commit to get a primary_output before
	 * wlroots' own commit-driven scheduling can take over. */
	struct shale_output *output =
	    output_for_layer_surface(surface->server, surface->layer_surface);
	if (output != NULL) {
		wlr_output_schedule_frame(output->wlr_output);
	}
	layer_surface_start_open_animation(surface);
	if (surface->layer_surface->current.keyboard_interactive !=
	    ZWLR_LAYER_SURFACE_V1_KEYBOARD_INTERACTIVITY_NONE) {
		struct shale_server *server = surface->server;
		struct wlr_surface *wlr_surface =
		    surface->layer_surface->surface;
		struct wlr_surface *prev_surface =
		    server->seat->keyboard_state.focused_surface;
		struct shale_toplevel *prev_toplevel = server->focused_toplevel;
		surface->restore_focus = prev_toplevel;
		if (prev_toplevel != NULL) {
			shale_toplevel_set_activated(prev_toplevel, false);
			shale_border_update(prev_toplevel, false);
		}
		struct wlr_keyboard *keyboard =
		    wlr_seat_get_keyboard(server->seat);
		if (keyboard != NULL) {
			wlr_seat_keyboard_notify_enter(
			    server->seat, wlr_surface, keyboard->keycodes,
			    keyboard->num_keycodes, &keyboard->modifiers);
		} else {
			wlr_seat_keyboard_notify_enter(
			    server->seat, wlr_surface, NULL, 0, NULL);
		}
		server->focused_toplevel = NULL;
		shale_scratchpad_blur(server, prev_surface, wlr_surface);
	}
}

static void restore_layer_focus(struct shale_layer_surface *surface) {
	struct shale_server *server = surface->server;
	struct wlr_surface *layer_wlr_surface = surface->layer_surface->surface;
	struct wlr_surface *focused =
	    server->seat->keyboard_state.focused_surface;
	if (focused != NULL &&
	    wlr_surface_get_root_surface(focused) != layer_wlr_surface) {
		surface->restore_focus = NULL;
		return;
	}

	struct shale_toplevel *restore = surface->restore_focus;
	surface->restore_focus = NULL;
	if (restore == NULL || restore->node == NULL ||
	    restore->scene_tree == NULL) {
		struct shale_desktop *d = shale_focused_desktop(server);
		restore =
		    d != NULL && d->focus != NULL ? d->focus->client : NULL;
	}
	if (restore != NULL && restore->node != NULL &&
	    restore->scene_tree != NULL) {
		shale_focus_toplevel(restore, shale_toplevel_surface(restore));
	}
}

static void layer_surface_unmap(struct wl_listener *listener, void *data) {
	struct shale_layer_surface *surface =
	    wl_container_of(listener, surface, unmap);
	(void)data;
	restore_layer_focus(surface);
	shale_layer_configure_all(surface->server);
}

static void layer_surface_destroy(struct wl_listener *listener, void *data) {
	struct shale_layer_surface *surface =
	    wl_container_of(listener, surface, destroy);
	(void)data;
	struct shale_server *server = surface->server;
	restore_layer_focus(surface);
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
	struct shale_output *output =
	    output_for_layer_surface(server, layer_surface);
	if (layer_surface->output == NULL && output != NULL) {
		layer_surface->output = output->wlr_output;
	}

	struct shale_layer_surface *surface =
	    shale_xcalloc(1, sizeof(*surface));
	if (surface == NULL) {
		wlr_layer_surface_v1_destroy(layer_surface);
		return;
	}
	surface->server = server;
	surface->layer_surface = layer_surface;
	layer_namespace_profile(server, layer_surface->namespace,
				surface->animation_profile_override,
				sizeof(surface->animation_profile_override));
	surface->scene_layer_surface = wlr_scene_layer_surface_v1_create(
	    &server->scene->tree, layer_surface);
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

/* layer_shell is a wlroots global torn down by wl_display_destroy(), which
 * asserts events.new_surface's listener list is empty first -- same class
 * of bug as shale_seat_finish()/shale_input_finish(). */
void shale_layer_shell_finish(struct shale_server *server) {
	wl_list_remove(&server->new_layer_surface.link);
}
