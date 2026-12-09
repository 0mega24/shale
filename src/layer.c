// SPDX-License-Identifier: BSD-2-Clause
#include <fnmatch.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <wlr/types/wlr_compositor.h>
#include <wlr/types/wlr_layer_shell_v1.h>
#include <scenefx/types/fx/clipped_region.h>
#include <scenefx/types/wlr_scene.h>
#include <wlr/types/wlr_seat.h>

#include "shale.h"

static bool layer_namespace_profile(struct shale_server *server, const char *namespace, char *out,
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
	const char *name = shale_config_get(surface->server, "animation.profile");
	if (name != NULL && name[0] != '\0') {
		return name;
	}
	return "default";
}

static struct wlr_box layer_current_box(struct shale_layer_surface *surface) {
	struct wlr_layer_surface_v1 *layer = surface->layer_surface;
	struct wlr_surface *wl_surface = layer != NULL ? layer->surface : NULL;
	int width = 1;
	if (wl_surface != NULL && wl_surface->current.width > 0) {
		width = wl_surface->current.width;
	} else if (layer != NULL && layer->current.actual_width > 0) {
		width = (int)surface->layer_surface->current.actual_width;
	}
	int height = 1;
	if (wl_surface != NULL && wl_surface->current.height > 0) {
		height = wl_surface->current.height;
	} else if (layer != NULL && layer->current.actual_height > 0) {
		height = (int)surface->layer_surface->current.actual_height;
	}
	return (struct wlr_box){
	    .x = surface->scene_layer_surface->tree->node.x,
	    .y = surface->scene_layer_surface->tree->node.y,
	    .width = width,
	    .height = height,
	};
}

static void layer_surface_start_open_animation(struct shale_layer_surface *surface) {
	/* Background layers appear directly instead of animating as windows. */
	if (surface->layer_surface != NULL &&
	    surface->layer_surface->current.layer == ZWLR_LAYER_SHELL_V1_LAYER_BACKGROUND) {
		return;
	}
	const char *profile = layer_resolve_profile(surface);
	const struct shale_anim_kind_spec *spec =
	    shale_anim_profile_resolve_kind(surface->server, profile, SHALE_ANIM_KIND_OPEN);
	if (spec->duration_ms == 0 ||
	    !(spec->tracks & (SHALE_ANIM_TRACK_OPACITY | SHALE_ANIM_TRACK_SCALE))) {
		return;
	}
	uint32_t tracks = spec->tracks & (SHALE_ANIM_TRACK_OPACITY | SHALE_ANIM_TRACK_SCALE);
	surface->anim = shale_animation_begin(tracks, spec->duration_ms, spec->curve);
	surface->anim.opacity_from = 0.0;
	surface->anim.opacity_to = 1.0;
	if (tracks & SHALE_ANIM_TRACK_SCALE) {
		struct wlr_box target = layer_current_box(surface);
		surface->anim.box_from = shale_anim_scaled_offset_box(target, spec);
		surface->anim.box_to = target;
	}
	shale_layer_animation_apply(surface);
	shale_animation_kick(surface->server);
}

static bool layer_matches(struct shale_layer_surface *surface,
			  enum zwlr_layer_shell_v1_layer layer) {
	return surface->layer_surface != NULL && surface->layer_surface->current.layer == layer;
}

static struct wlr_scene_tree *layer_scene_parent(struct shale_server *server,
						 enum zwlr_layer_shell_v1_layer layer) {
	switch (layer) {
	case ZWLR_LAYER_SHELL_V1_LAYER_BACKGROUND:
		return shale_fx_layer(server, SHALE_FX_BACKGROUND);
	case ZWLR_LAYER_SHELL_V1_LAYER_BOTTOM:
		return shale_fx_layer(server, SHALE_FX_BOTTOM);
	case ZWLR_LAYER_SHELL_V1_LAYER_TOP:
		return shale_fx_layer(server, SHALE_FX_TOP);
	case ZWLR_LAYER_SHELL_V1_LAYER_OVERLAY:
		return shale_fx_layer(server, SHALE_FX_OVERLAY);
	}
	return shale_fx_layer(server, SHALE_FX_TOP);
}

/* Capture layer content before unmap so its close animation can outlive the
 * client-owned scene subtree. */
static void layer_surface_start_close_snapshot(struct shale_layer_surface *surface) {
	if (surface->layer_surface != NULL &&
	    surface->layer_surface->current.layer == ZWLR_LAYER_SHELL_V1_LAYER_BACKGROUND) {
		return;
	}
	if (surface->scene_layer_surface == NULL || surface->scene_layer_surface->tree == NULL) {
		return;
	}
	const char *profile = layer_resolve_profile(surface);
	const struct shale_anim_kind_spec *spec =
	    shale_anim_profile_resolve_kind(surface->server, profile, SHALE_ANIM_KIND_CLOSE);
	if (spec->duration_ms == 0 ||
	    !(spec->tracks & (SHALE_ANIM_TRACK_OPACITY | SHALE_ANIM_TRACK_SCALE))) {
		return;
	}
	uint32_t tracks = spec->tracks & (SHALE_ANIM_TRACK_OPACITY | SHALE_ANIM_TRACK_SCALE);
	struct wlr_box box_from = layer_current_box(surface);
	struct wlr_box box_to = (tracks & SHALE_ANIM_TRACK_SCALE)
				    ? shale_anim_scaled_offset_box(box_from, spec)
				    : box_from;
	shale_scene_start_close_snapshot(surface->server,
					 shale_fx_layer(surface->server, SHALE_FX_FADE),
					 &surface->scene_layer_surface->tree->node, box_from,
					 box_to, tracks, 1.0, 0.0, spec->duration_ms, spec->curve);
}

static bool layer_shell_ready(struct shale_server *server) {
	return server != NULL && server->layer_surfaces.next != NULL;
}

/* Reapply effects to mapped layer surfaces after a Lua config reload. */
void shale_layer_effects_reapply_all(struct shale_server *server) {
	if (!layer_shell_ready(server)) {
		return;
	}
	struct shale_layer_surface *surface;
	wl_list_for_each(surface, &server->layer_surfaces, link) {
		shale_fx_blur_layer_update(surface);
	}
}

void shale_layer_forget_toplevel(struct shale_server *server, struct shale_toplevel *toplevel) {
	if (!layer_shell_ready(server)) {
		return;
	}
	struct shale_layer_surface *surface;
	wl_list_for_each(surface, &server->layer_surfaces, link) {
		if (surface->restore_focus == toplevel) {
			surface->restore_focus = NULL;
		}
		if (surface->pending_activation == toplevel) {
			surface->pending_activation = NULL;
		}
	}
}

static struct shale_layer_surface *layer_for_surface(struct shale_server *s,
						     struct wlr_surface *surface) {
	if (!surface || !layer_shell_ready(s)) {
		return NULL;
	}
	struct wlr_surface *root = wlr_surface_get_root_surface(surface);
	struct wlr_xdg_surface *xdg;
	while ((xdg = wlr_xdg_surface_try_from_wlr_surface(root)) &&
	       xdg->role == WLR_XDG_SURFACE_ROLE_POPUP && xdg->popup && xdg->popup->parent) {
		root = wlr_surface_get_root_surface(xdg->popup->parent);
	}
	struct shale_layer_surface *entry;
	wl_list_for_each(entry, &s->layer_surfaces, link) {
		if (entry->layer_surface->surface == root) {
			return entry;
		}
	}
	return NULL;
}
static struct shale_layer_surface *exclusive(struct shale_server *s) {
	if (!layer_shell_ready(s) || s->session_locked) {
		return NULL;
	}
	struct shale_layer_surface *entry, *best = NULL;
	wl_list_for_each(entry, &s->layer_surfaces, link) {
		if (!entry->layer_surface->surface->mapped ||
		    entry->layer_surface->current.keyboard_interactive !=
			ZWLR_LAYER_SURFACE_V1_KEYBOARD_INTERACTIVITY_EXCLUSIVE ||
		    entry->layer_surface->current.layer < ZWLR_LAYER_SHELL_V1_LAYER_TOP) {
			continue;
		}
		if (!best ||
		    entry->layer_surface->current.layer > best->layer_surface->current.layer) {
			best = entry;
		}
	}
	return best;
}
static void focus_layer(struct shale_layer_surface *entry) {
	struct shale_server *s = entry->server;
	if (layer_for_surface(s, s->seat->keyboard_state.focused_surface) == entry) {
		return;
	}
	struct wlr_surface *prev = s->seat->keyboard_state.focused_surface;
	if (s->focused_toplevel) {
		entry->restore_focus = s->focused_toplevel;
		shale_toplevel_set_activated(s->focused_toplevel, false);
		shale_border_update(s->focused_toplevel, false);
	}
	struct wlr_keyboard *keyboard = wlr_seat_get_keyboard(s->seat);
	wlr_seat_keyboard_notify_enter(
	    s->seat, entry->layer_surface->surface, keyboard ? keyboard->keycodes : NULL,
	    keyboard ? keyboard->num_keycodes : 0, keyboard ? &keyboard->modifiers : NULL);
	s->focused_toplevel = NULL;
	shale_scratchpad_blur(s, prev, entry->layer_surface->surface);
}
bool shale_layer_focus_exclusive(struct shale_server *s) {
	struct shale_layer_surface *entry = exclusive(s);
	if (!entry) {
		return false;
	}
	/* A focused launcher must remain visible over fullscreen windows. */
	if (entry->layer_surface->current.layer == ZWLR_LAYER_SHELL_V1_LAYER_TOP) {
		wlr_scene_node_reparent(&entry->scene_layer_surface->tree->node,
					shale_fx_layer(s, SHALE_FX_OVERLAY));
	}
	focus_layer(entry);
	return true;
}

bool shale_layer_defer_activation(struct shale_toplevel *toplevel) {
	struct shale_server *server = toplevel->server;
	struct shale_layer_surface *layer = exclusive(server);
	if (layer == NULL || server->session_locked ||
	    layer_for_surface(server, server->seat->keyboard_state.focused_surface) != layer) {
		return false;
	}
	/* A picker can send activation before its keyboard-interactivity
	 * commit. Keep exclusive focus until that layer releases it, then honor
	 * the last selection rather than restoring the window behind the
	 * picker. */
	layer->pending_activation = toplevel;
	return true;
}
bool shale_layer_focus_surface(struct shale_server *s, struct wlr_surface *surface) {
	struct shale_layer_surface *entry = layer_for_surface(s, surface);
	if (!entry || !entry->layer_surface->surface->mapped || s->session_locked ||
	    entry->layer_surface->current.keyboard_interactive ==
		ZWLR_LAYER_SURFACE_V1_KEYBOARD_INTERACTIVITY_NONE) {
		return false;
	}
	if (shale_layer_focus_exclusive(s)) {
		return true;
	}
	focus_layer(entry);
	return true;
}
static void restore_layer_focus(struct shale_layer_surface *surface);

static struct shale_output *output_for_layer_surface(struct shale_server *server,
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
	struct shale_monitor *primary = shale_primary_monitor(server);
	if (primary != NULL) {
		return primary->output;
	}
	if (!wl_list_empty(&server->outputs)) {
		return wl_container_of(server->outputs.next, output, link);
	}
	return NULL;
}

/* The output blur cache holds what lies below the windows: these layers. */
static bool layer_under_blur_cache(enum zwlr_layer_shell_v1_layer layer) {
	return layer == ZWLR_LAYER_SHELL_V1_LAYER_BACKGROUND ||
	       layer == ZWLR_LAYER_SHELL_V1_LAYER_BOTTOM;
}

static void configure_layer_for_output(struct shale_server *server, struct shale_output *output,
				       enum zwlr_layer_shell_v1_layer layer,
				       const struct wlr_box *full_area, struct wlr_box *usable_area,
				       bool reserving) {
	struct shale_layer_surface *surface;
	wl_list_for_each(surface, &server->layer_surfaces, link) {
		if ((surface->layer_surface->current.exclusive_zone > 0) != reserving ||
		    !layer_matches(surface, layer) || !surface->layer_surface->initialized ||
		    output_for_layer_surface(server, surface->layer_surface) != output) {
			continue;
		}
		struct wlr_box before = layer_current_box(surface);
		wlr_scene_layer_surface_v1_configure(surface->scene_layer_surface, full_area,
						     usable_area);
		/* Another surface's exclusive zone can move this one without its own commit. */
		struct wlr_box after = layer_current_box(surface);
		if (layer_under_blur_cache(layer) && !wlr_box_equal(&before, &after)) {
			shale_fx_blur_output_dirty(output);
		}
		/* A running open animation must end at the new box, not the old one. */
		if (surface->anim.active && (surface->anim.tracks & SHALE_ANIM_TRACK_SCALE)) {
			surface->anim.box_to = after;
			shale_layer_animation_apply(surface);
		}
	}
}

void shale_layer_close_output(struct shale_server *server, struct wlr_output *output) {
	struct shale_layer_surface *surface, *tmp;
	wl_list_for_each_safe(surface, tmp, &server->layer_surfaces, link) {
		if (surface->layer_surface->output == output) {
			wlr_layer_surface_v1_destroy(surface->layer_surface);
		}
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
		struct wlr_box full_area = shale_monitor_content_rect(output->monitor);
		struct wlr_box usable_area = full_area;
		const enum zwlr_layer_shell_v1_layer layers[] = {
		    ZWLR_LAYER_SHELL_V1_LAYER_OVERLAY, ZWLR_LAYER_SHELL_V1_LAYER_TOP,
		    ZWLR_LAYER_SHELL_V1_LAYER_BOTTOM, ZWLR_LAYER_SHELL_V1_LAYER_BACKGROUND};
		for (int pass = 0; pass < 2; pass++) {
			for (size_t i = 0; i < sizeof(layers) / sizeof(layers[0]); i++) {
				configure_layer_for_output(server, output, layers[i], &full_area,
							   &usable_area, pass == 0);
			}
		}
		output->monitor->usable_rectangle = usable_area;
		struct shale_floating_entry *entry;
		wl_list_for_each(entry, &server->floating.entries, link) {
			if (entry->desktop == NULL || entry->desktop->monitor != output->monitor ||
			    entry->toplevel == NULL || entry->toplevel->node == NULL) {
				continue;
			}
			struct shale_toplevel *top = entry->toplevel;
			struct wlr_box box = top->node->rectangle;
			if (top->node->state == NODE_FULLSCREEN) {
				box = full_area;
			} else if (memcmp(&full_area, &output->monitor->rectangle,
					  sizeof(full_area)) != 0) {
				if (box.width > usable_area.width) {
					box.width = usable_area.width;
				}
				if (box.height > usable_area.height) {
					box.height = usable_area.height;
				}
				if (box.x + box.width > usable_area.x + usable_area.width) {
					box.x = usable_area.x + usable_area.width - box.width;
				}
				if (box.y + box.height > usable_area.y + usable_area.height) {
					box.y = usable_area.y + usable_area.height - box.height;
				}
				if (box.x < usable_area.x) {
					box.x = usable_area.x;
				}
				if (box.y < usable_area.y) {
					box.y = usable_area.y;
				}
			}
			if (memcmp(&box, &top->node->rectangle, sizeof(box)) != 0) {
				shale_toplevel_apply_outer_box_immediate(top, box);
			}
			shale_toplevel_update_window_state(top);
		}
		shale_tree_relayout_monitor(server, output->monitor);
	}
	shale_scene_restack(server);
}

static bool layer_arrangement_changed(struct shale_layer_surface *surface) {
	if (!surface->arrangement_cached) {
		return true;
	}
	const struct wlr_layer_surface_v1_state *cur = &surface->layer_surface->current;
	const struct wlr_layer_surface_v1_state *prev = &surface->cached_arrangement;
	struct wlr_output *output = NULL;
	if (surface->layer_surface->output != NULL) {
		output = surface->layer_surface->output;
	}
	return cur->anchor != prev->anchor || cur->exclusive_zone != prev->exclusive_zone ||
	       cur->exclusive_edge != prev->exclusive_edge || cur->margin.top != prev->margin.top ||
	       cur->margin.right != prev->margin.right ||
	       cur->margin.bottom != prev->margin.bottom || cur->margin.left != prev->margin.left ||
	       cur->desired_width != prev->desired_width ||
	       cur->desired_height != prev->desired_height || cur->layer != prev->layer ||
	       output != surface->cached_output;
}

static void layer_surface_commit(struct wl_listener *listener, void *data) {
	struct shale_layer_surface *surface = wl_container_of(listener, surface, commit);
	(void)data;
	if (surface->layer_surface->current.keyboard_interactive ==
		ZWLR_LAYER_SURFACE_V1_KEYBOARD_INTERACTIVITY_NONE &&
	    layer_for_surface(surface->server,
			      surface->server->seat->keyboard_state.focused_surface) == surface) {
		restore_layer_focus(surface);
	}

	if (surface->scene_layer_surface != NULL && surface->scene_layer_surface->tree != NULL) {
		wlr_scene_node_reparent(
		    &surface->scene_layer_surface->tree->node,
		    layer_scene_parent(surface->server, surface->layer_surface->current.layer));
	}
	shale_fx_blur_layer_update(surface);
	bool arranged =
	    surface->layer_surface->initial_commit || layer_arrangement_changed(surface);
	/* A widget that commits each frame without new pixels must not rebuild the cache.
	 * shortcut: only the root surface's damage counts; check subsurfaces if a widget needs it.
	 */
	if ((arranged ||
	     pixman_region32_not_empty(&surface->layer_surface->surface->buffer_damage)) &&
	    (layer_under_blur_cache(surface->layer_surface->current.layer) ||
	     layer_under_blur_cache(surface->cached_arrangement.layer))) {
		struct shale_output *output =
		    output_for_layer_surface(surface->server, surface->layer_surface);
		shale_fx_blur_output_dirty(output);
	}
	shale_layer_focus_exclusive(surface->server);
	if (!arranged) {
		return;
	}
	surface->cached_arrangement = surface->layer_surface->current;
	surface->cached_output = surface->layer_surface->output;
	surface->arrangement_cached = true;
	shale_layer_configure_all(surface->server);
}

static void layer_surface_map(struct wl_listener *listener, void *data) {
	struct shale_layer_surface *surface = wl_container_of(listener, surface, map);
	(void)data;
	shale_layer_configure_all(surface->server);
	shale_fx_blur_layer_update(surface);
	struct shale_output *output =
	    output_for_layer_surface(surface->server, surface->layer_surface);
	if (output != NULL) {
		wlr_output_schedule_frame(output->wlr_output);
	}
	layer_surface_start_open_animation(surface);
	shale_layer_focus_exclusive(surface->server);
}

/* A desktop switch can still be animating the old windows out, so they are
 * enabled and not HIDDEN yet; check the owning desktop is actually shown. */
static bool toplevel_on_shown_desktop(struct shale_toplevel *top) {
	struct shale_desktop *d = top->floating_entry
				      ? top->floating_entry->desktop
				      : shale_node_owning_desktop(top->server, top->node);
	return d != NULL && d->monitor != NULL && d->monitor->desk == d;
}

static void restore_layer_focus(struct shale_layer_surface *surface) {
	if (shale_layer_focus_exclusive(surface->server)) {
		surface->restore_focus = NULL;
		surface->pending_activation = NULL;
		return;
	}
	struct shale_server *server = surface->server;
	struct wlr_surface *layer_wlr_surface = surface->layer_surface->surface;
	struct wlr_surface *focused = server->seat->keyboard_state.focused_surface;
	if (focused != NULL && wlr_surface_get_root_surface(focused) != layer_wlr_surface) {
		surface->restore_focus = NULL;
		surface->pending_activation = NULL;
		return;
	}
	struct shale_toplevel *pending = surface->pending_activation;
	surface->pending_activation = NULL;
	if (pending != NULL && shale_toplevel_activate_visible(pending)) {
		surface->restore_focus = NULL;
		return;
	}

	struct shale_toplevel *restore = surface->restore_focus;
	surface->restore_focus = NULL;
	if (restore == NULL || restore->node == NULL || restore->scene_tree == NULL ||
	    !restore->scene_tree->node.enabled || (restore->node->flags & NODE_FLAG_HIDDEN) ||
	    !toplevel_on_shown_desktop(restore)) {
		struct shale_desktop *d = shale_focused_desktop(server);
		restore = NULL;
		if (d != NULL && d->focus != NULL && !(d->focus->flags & NODE_FLAG_HIDDEN)) {
			restore = d->focus->client;
		}
	}
	if (restore != NULL && restore->node != NULL && restore->scene_tree != NULL &&
	    !(restore->node->flags & NODE_FLAG_HIDDEN)) {
		shale_focus_toplevel(restore, shale_toplevel_surface(restore));
	} else {
		wlr_seat_keyboard_clear_focus(server->seat);
		server->focused_toplevel = NULL;
	}
}

static void layer_surface_unmap(struct wl_listener *listener, void *data) {
	struct shale_layer_surface *surface = wl_container_of(listener, surface, unmap);
	(void)data;
	layer_surface_start_close_snapshot(surface);
	shale_fx_blur_layer_update(surface);
	struct shale_output *output =
	    output_for_layer_surface(surface->server, surface->layer_surface);
	if (layer_under_blur_cache(surface->layer_surface->current.layer)) {
		shale_fx_blur_output_dirty(output);
	}
	restore_layer_focus(surface);
	shale_layer_configure_all(surface->server);
}

static void layer_surface_destroy(struct wl_listener *listener, void *data) {
	struct shale_layer_surface *surface = wl_container_of(listener, surface, destroy);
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
	struct shale_layer_surface *surface = wl_container_of(listener, surface, new_popup);
	struct wlr_xdg_popup *xdg_popup = data;
	if (surface->scene_layer_surface == NULL || surface->scene_layer_surface->tree == NULL) {
		return;
	}
	xdg_popup->base->data =
	    wlr_scene_xdg_surface_create(surface->scene_layer_surface->tree, xdg_popup->base);
	shale_popup_unconstrain(surface->server, xdg_popup);
}

static void server_new_layer_surface(struct wl_listener *listener, void *data) {
	struct shale_server *server = wl_container_of(listener, server, new_layer_surface);
	struct wlr_layer_surface_v1 *layer_surface = data;
	struct shale_output *output = output_for_layer_surface(server, layer_surface);
	if (layer_surface->output == NULL && output != NULL) {
		layer_surface->output = output->wlr_output;
	}
	/* A mirror only shows its source's pixels; it hosts no shell. */
	if (output != NULL && output->mirror_source != NULL) {
		wlr_layer_surface_v1_destroy(layer_surface);
		return;
	}

	struct shale_layer_surface *surface = shale_xcalloc(1, sizeof(*surface));
	if (surface == NULL) {
		wlr_layer_surface_v1_destroy(layer_surface);
		return;
	}
	surface->server = server;
	surface->layer_surface = layer_surface;
	layer_namespace_profile(server, layer_surface->namespace,
				surface->animation_profile_override,
				sizeof(surface->animation_profile_override));
	shale_log_debug("layer %s: open animation profile=%s",
			layer_surface->namespace != NULL ? layer_surface->namespace : "<unnamed>",
			layer_resolve_profile(surface));
	surface->scene_layer_surface = wlr_scene_layer_surface_v1_create(
	    layer_scene_parent(server, layer_surface->pending.layer), layer_surface);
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
	wl_signal_add(&server->layer_shell->events.new_surface, &server->new_layer_surface);
}

void shale_layer_shell_finish(struct shale_server *server) {
	wl_list_remove(&server->new_layer_surface.link);
}
