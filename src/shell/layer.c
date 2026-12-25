// SPDX-License-Identifier: BSD-2-Clause
#include <fnmatch.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <wlr/types/wlr_compositor.h>
#include <wlr/types/wlr_layer_shell_v1.h>
#include <wlr/types/wlr_seat.h>

#include "shale.h"
#include "render/fx/scene.h"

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

struct wlr_box shale_layer_box(struct shale_layer_surface *surface) {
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

/* NULL when the surface appears and goes without an animation, as the background layer does. */
static const struct shale_anim_kind_spec *
layer_anim_spec(struct shale_layer_surface *surface, enum shale_anim_kind kind, uint32_t *tracks) {
	if (surface->layer_surface != NULL &&
	    surface->layer_surface->current.layer == ZWLR_LAYER_SHELL_V1_LAYER_BACKGROUND) {
		return NULL;
	}
	const struct shale_anim_kind_spec *spec =
	    shale_anim_profile_resolve_kind(surface->server, layer_resolve_profile(surface), kind);
	*tracks = spec->tracks & (SHALE_ANIM_TRACK_OPACITY | SHALE_ANIM_TRACK_SCALE);
	return spec->duration_ms == 0 || *tracks == 0 ? NULL : spec;
}

static void layer_surface_start_open_animation(struct shale_layer_surface *surface) {
	uint32_t tracks;
	const struct shale_anim_kind_spec *spec =
	    layer_anim_spec(surface, SHALE_ANIM_KIND_OPEN, &tracks);
	if (spec == NULL) {
		return;
	}
	surface->anim = shale_animation_begin(tracks, spec->duration_ms, spec->curve);
	surface->anim.opacity_from = 0.0;
	surface->anim.opacity_to = 1.0;
	if (tracks & SHALE_ANIM_TRACK_SCALE) {
		struct wlr_box target = shale_layer_box(surface);
		surface->anim.box_from = shale_anim_scaled_offset_box(target, spec);
		surface->anim.box_to = target;
	}
	shale_layer_animation_apply(surface);
	shale_animation_schedule(surface->server);
}

static bool layer_matches(struct shale_layer_surface *surface,
			  enum zwlr_layer_shell_v1_layer layer) {
	return surface->layer_surface != NULL && surface->layer_surface->current.layer == layer;
}

bool shale_layer_rule_bool(struct shale_layer_surface *surface, const char *key, bool *value) {
	char text[32];
	if (!shale_rule_match_layer_option(surface->server, surface->layer_surface->namespace, key,
					   text, sizeof(text))) {
		return false;
	}
	return shale_config_parse_bool(text, value);
}

static struct wlr_scene_tree *layer_scene_parent(struct shale_layer_surface *surface,
						 enum zwlr_layer_shell_v1_layer layer) {
	struct shale_server *server = surface->server;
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

static bool layer_shell_ready(struct shale_server *server) {
	return server != NULL && server->layer_surfaces.next != NULL;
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

static void place_in_scene(struct shale_layer_surface *surface) {
	if (surface->scene_layer_surface == NULL || surface->scene_layer_surface->tree == NULL) {
		return;
	}
	/* A focused launcher must remain visible over fullscreen windows. */
	enum zwlr_layer_shell_v1_layer layer = surface == exclusive(surface->server)
						   ? ZWLR_LAYER_SHELL_V1_LAYER_OVERLAY
						   : surface->layer_surface->current.layer;
	wlr_scene_node_reparent(&surface->scene_layer_surface->tree->node,
				layer_scene_parent(surface, layer));
}

/* Capture layer content before unmap so its close animation can outlive the
 * client-owned scene subtree. */
static void layer_surface_start_close_snapshot(struct shale_layer_surface *surface) {
	if (surface->scene_layer_surface == NULL || surface->scene_layer_surface->tree == NULL) {
		return;
	}
	uint32_t tracks;
	const struct shale_anim_kind_spec *spec =
	    layer_anim_spec(surface, SHALE_ANIM_KIND_CLOSE, &tracks);
	if (spec == NULL) {
		return;
	}
	struct wlr_box box_from = shale_layer_box(surface);
	struct wlr_box box_to = (tracks & SHALE_ANIM_TRACK_SCALE)
				    ? shale_anim_scaled_offset_box(box_from, spec)
				    : box_from;
	shale_scene_start_close_snapshot(surface->server,
					 shale_fx_layer(surface->server, SHALE_FX_FADE),
					 &surface->scene_layer_surface->tree->node, box_from,
					 box_to, tracks, 1.0, 0.0, spec->duration_ms, spec->curve);
}

/* Reapply rules to mapped layer surfaces after a rule or a setting changed. */
void shale_layer_effects_apply_all(struct shale_server *server) {
	if (!layer_shell_ready(server)) {
		return;
	}
	struct shale_layer_surface *surface;
	wl_list_for_each(surface, &server->layer_surfaces, link) {
		place_in_scene(surface);
		shale_fx_blur_layer_update(surface);
	}
	shale_layer_focus_exclusive(server);
}

void shale_layer_forget_toplevel(struct shale_server *server, struct shale_toplevel *toplevel) {
	if (server->pending_activation == toplevel) {
		server->pending_activation = NULL;
	}
}

static struct shale_layer_surface *layer_for_surface(struct shale_server *s,
						     struct wlr_surface *surface) {
	if (!surface || !layer_shell_ready(s)) {
		return NULL;
	}
	struct wlr_surface *root = shale_popup_owner(surface);
	struct shale_layer_surface *entry;
	wl_list_for_each(entry, &s->layer_surfaces, link) {
		if (entry->layer_surface->surface == root) {
			return entry;
		}
	}
	return NULL;
}
bool shale_layer_takes_keyboard(struct shale_server *server) {
	struct shale_layer_surface *entry = exclusive(server);
	return entry != NULL &&
	       layer_for_surface(server, server->seat->keyboard_state.focused_surface) == entry;
}

static void focus_layer(struct shale_layer_surface *entry) {
	struct shale_server *s = entry->server;
	if (layer_for_surface(s, s->seat->keyboard_state.focused_surface) == entry) {
		return;
	}
	struct wlr_surface *prev = s->seat->keyboard_state.focused_surface;
	if (s->focused_toplevel) {
		shale_toplevel_set_activated(s->focused_toplevel, false);
		shale_border_update(s->focused_toplevel, false);
	}
	shale_keyboard_enter(s, entry->layer_surface->surface);
	s->focused_toplevel = NULL;
	shale_scratchpad_blur(s, prev, entry->layer_surface->surface);
}
bool shale_layer_has_keyboard(struct shale_server *server) {
	return layer_for_surface(server, server->seat->keyboard_state.focused_surface) != NULL;
}
bool shale_layer_focus_exclusive(struct shale_server *s) {
	struct shale_layer_surface *entry = exclusive(s);
	if (!entry) {
		return false;
	}
	place_in_scene(entry);
	focus_layer(entry);
	return true;
}

bool shale_layer_defer_activation(struct shale_toplevel *toplevel) {
	if (!shale_layer_focus_exclusive(toplevel->server)) {
		return false;
	}
	/* A picker can send activation before its keyboard-interactivity
	 * commit. Keep exclusive focus until that layer releases it, then honor
	 * the last selection rather than restoring the window behind the
	 * picker. */
	toplevel->server->pending_activation = toplevel;
	return true;
}

void shale_layer_forget_focus(struct shale_server *server) { server->pending_activation = NULL; }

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
	output = shale_monitor_output(server, shale_focused_monitor(server));
	if (output == NULL) {
		output = shale_monitor_output(server, shale_primary_monitor(server));
	}
	if (output != NULL) {
		return output;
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

/* One direction of a layer surface. */
struct layer_line {
	int from, size;	   /* of the space that it has */
	int before, after; /* its margins */
	bool first, last;  /* its anchors */
};

/* A size of 0 fills the space. */
static void place_on_line(struct layer_line line, int *at, int *size) {
	const int end = line.from + line.size;
	if (*size == 0) {
		*at = line.from + line.before;
		*size = positive_or_zero(line.size - line.before - line.after);
	} else if (line.first == line.last) {
		*at = line.from + line.size / 2 - *size / 2;
	} else {
		*at = line.first ? line.from + line.before : end - line.after - *size;
	}
}

static struct wlr_box layer_box(const struct wlr_layer_surface_v1_state *state,
				struct wlr_box space) {
	struct wlr_box box = {.width = (int)state->desired_width,
			      .height = (int)state->desired_height};
	const uint32_t anchor = state->anchor;
	place_on_line((struct layer_line){space.x, space.width, state->margin.left,
					  state->margin.right,
					  (anchor & ZWLR_LAYER_SURFACE_V1_ANCHOR_LEFT) != 0,
					  (anchor & ZWLR_LAYER_SURFACE_V1_ANCHOR_RIGHT) != 0},
		      &box.x, &box.width);
	place_on_line((struct layer_line){space.y, space.height, state->margin.top,
					  state->margin.bottom,
					  (anchor & ZWLR_LAYER_SURFACE_V1_ANCHOR_TOP) != 0,
					  (anchor & ZWLR_LAYER_SURFACE_V1_ANCHOR_BOTTOM) != 0},
		      &box.y, &box.height);
	return box;
}

static void take_exclusive_zone(struct wlr_layer_surface_v1 *layer, struct wlr_box *space) {
	const struct wlr_layer_surface_v1_state *state = &layer->current;
	const int zone = state->exclusive_zone;
	if (!layer->surface->mapped || zone <= 0) {
		return;
	}
	const enum wlr_edges edge = wlr_layer_surface_v1_get_exclusive_edge(layer);
	int left = edge == WLR_EDGE_LEFT ? zone + state->margin.left : 0;
	int top = edge == WLR_EDGE_TOP ? zone + state->margin.top : 0;
	int right = edge == WLR_EDGE_RIGHT ? zone + state->margin.right : 0;
	int bottom = edge == WLR_EDGE_BOTTOM ? zone + state->margin.bottom : 0;
	space->x += left;
	space->y += top;
	space->width = positive_or_zero(space->width - left - right);
	space->height = positive_or_zero(space->height - top - bottom);
}

/* The last size that its client got, whether it has answered or not. */
static bool has_size(const struct wlr_layer_surface_v1 *layer, struct wlr_box box) {
	uint32_t width = layer->pending.actual_width, height = layer->pending.actual_height;
	if (!wl_list_empty(&layer->configure_list)) {
		const struct wlr_layer_surface_v1_configure *last =
		    wl_container_of(layer->configure_list.prev, last, link);
		width = last->width;
		height = last->height;
	}
	return width == (uint32_t)box.width && height == (uint32_t)box.height;
}

/* As wlr_scene_layer_surface_v1_configure, but that one sends a size also when nothing is new, and
 * a client draws for each. */
shale_id shale_layer_monitor(const struct shale_layer_surface *surface) {
	const struct wlr_layer_surface_v1 *layer = surface->layer_surface;
	const struct shale_output *output;
	wl_list_for_each(output, &surface->server->outputs, link) {
		if (layer != NULL && layer->surface->mapped &&
		    output->wlr_output == layer->output) {
			return output->monitor;
		}
	}
	return 0;
}

static void place_layer(struct shale_layer_surface *surface, const struct wlr_box *full_area,
			struct wlr_box *usable_area) {
	struct wlr_layer_surface_v1 *layer = surface->layer_surface;
	const struct wlr_box box = layer_box(
	    &layer->current, layer->current.exclusive_zone == -1 ? *full_area : *usable_area);
	wlr_scene_node_set_position(&surface->scene_layer_surface->tree->node, box.x, box.y);
	if (surface->waits || !has_size(layer, box)) {
		surface->waits = false;
		wlr_layer_surface_v1_configure(layer, (uint32_t)box.width, (uint32_t)box.height);
	}
	take_exclusive_zone(layer, usable_area);
}

static void configure_layer_for_output(struct shale_server *server, struct shale_output *output,
				       enum zwlr_layer_shell_v1_layer layer,
				       const struct wlr_box *full_area, struct wlr_box *usable_area,
				       bool reserving) {
	struct shale_layer_surface *surface;
	wl_list_for_each(surface, &server->layer_surfaces, link) {
		if ((surface->layer_surface->current.exclusive_zone > 0) != reserving ||
		    !layer_matches(surface, layer) || !surface->layer_surface->initialized ||
		    surface->unmapping ||
		    output_for_layer_surface(server, surface->layer_surface) != output) {
			continue;
		}
		/* One that came while there was no monitor belongs to the first that it shows on.
		 */
		surface->layer_surface->output = output->wlr_output;
		struct wlr_box before = shale_layer_box(surface);
		place_layer(surface, full_area, usable_area);
		/* Another surface's exclusive zone can move this one without its own commit. */
		struct wlr_box after = shale_layer_box(surface);
		bool moves = !wlr_box_equal(&before, &after);
		if (moves) {
			shale_pointer_schedule_lookup(server);
		}
		if (layer_under_blur_cache(layer) && moves) {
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
		if (output->monitor == 0) {
			continue;
		}
		struct wlr_box full_area = shale_monitor_content_rect(server, output->monitor);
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
		shale_placement_set_area(server, output->monitor, usable_area);
		struct shale_toplevel *toplevel;
		wl_list_for_each(toplevel, &server->capture_toplevels, capture_link) {
			if (shale_toplevel_monitor(server, toplevel) != output->monitor ||
			    shale_toplevel_is_tiled(toplevel)) {
				continue;
			}
			shale_placement_place(toplevel);
			shale_toplevel_update_window_state(toplevel);
		}
		shale_tree_relayout_monitor(server, output->monitor);
	}
	shale_scene_restack(server);
	shale_events_changed(server, SHALE_EVENTS_MONITORS);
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

	place_in_scene(surface);
	shale_pointer_cover_changed(surface->server, surface->layer_surface->surface,
				    (struct wlr_box){0}, &surface->covered);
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
	surface->waits = true;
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

static void restore_layer_focus(struct shale_layer_surface *surface) {
	struct shale_server *server = surface->server;
	if (shale_layer_focus_exclusive(server)) {
		return;
	}
	struct wlr_surface *layer_wlr_surface = surface->layer_surface->surface;
	struct wlr_surface *focused = server->seat->keyboard_state.focused_surface;
	if (focused != NULL && wlr_surface_get_root_surface(focused) != layer_wlr_surface) {
		return;
	}
	struct shale_toplevel *pending = server->pending_activation;
	shale_layer_forget_focus(server);
	if (pending == NULL || !shale_toplevel_activate_visible(pending)) {
		shale_focus_give(server);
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
	/* wlroots forgets what it sends to this one now, and an answer to that ends the client. */
	surface->unmapping = true;
	shale_layer_configure_all(surface->server);
	surface->unmapping = false;
	shale_pointer_schedule_lookup(surface->server);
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
	surface->server = server;
	surface->layer_surface = layer_surface;
	layer_namespace_profile(server, layer_surface->namespace,
				surface->animation_profile_override,
				sizeof(surface->animation_profile_override));
	shale_log_debug("layer %s: open animation profile=%s",
			layer_surface->namespace != NULL ? layer_surface->namespace : "<unnamed>",
			layer_resolve_profile(surface));
	surface->scene_layer_surface = wlr_scene_layer_surface_v1_create(
	    layer_scene_parent(surface, layer_surface->pending.layer), layer_surface);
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
