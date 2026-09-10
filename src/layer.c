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
	if (name != NULL && name[0] != '\0') {
		return name;
	}
	return "default";
}

static struct wlr_box layer_current_box(struct shale_layer_surface *surface) {
	struct wlr_surface *wl_surface = surface->layer_surface->surface;
	int width = 1;
	if (wl_surface != NULL && wl_surface->current.width > 0) {
		width = wl_surface->current.width;
	} else if (surface->layer_surface->current.actual_width > 0) {
		width = (int)surface->layer_surface->current.actual_width;
	}
	int height = 1;
	if (wl_surface != NULL && wl_surface->current.height > 0) {
		height = wl_surface->current.height;
	} else if (surface->layer_surface->current.actual_height > 0) {
		height = (int)surface->layer_surface->current.actual_height;
	}
	return (struct wlr_box){
	    .x = surface->scene_layer_surface->tree->node.x,
	    .y = surface->scene_layer_surface->tree->node.y,
	    .width = width,
	    .height = height,
	};
}

static void
layer_surface_start_open_animation(struct shale_layer_surface *surface) {
	/* A fullscreen background/wallpaper surface should just appear --
	 * the shrink-toward-center open animation reads as the wallpaper
	 * itself shrinking, not a window opening. */
	if (surface->layer_surface != NULL &&
	    surface->layer_surface->current.layer ==
		ZWLR_LAYER_SHELL_V1_LAYER_BACKGROUND) {
		return;
	}
	const char *profile = layer_resolve_profile(surface);
	const struct shale_anim_kind_spec *spec =
	    shale_anim_profile_resolve_kind(surface->server, profile,
					    SHALE_ANIM_KIND_OPEN);
	if (spec->duration_ms == 0 ||
	    !(spec->tracks & (SHALE_ANIM_TRACK_OPACITY | SHALE_ANIM_TRACK_SCALE))) {
		return;
	}
	uint32_t tracks = spec->tracks &
			  (SHALE_ANIM_TRACK_OPACITY | SHALE_ANIM_TRACK_SCALE);
	surface->anim = (struct shale_animation_state){
	    .active = true,
	    .tracks = tracks,
	    .start_ms = shale_now_msec(),
	    .duration_ms = spec->duration_ms,
	    .curve = spec->curve,
	    .opacity_from = 0.0,
	    .opacity_to = 1.0,
	};
	if (tracks & SHALE_ANIM_TRACK_SCALE) {
		struct wlr_box target = layer_current_box(surface);
		surface->anim.box_from =
		    shale_anim_scaled_offset_box(target, spec);
		surface->anim.box_to = target;
	}
	shale_animation_kick(surface->server);
}

static bool layer_matches(struct shale_layer_surface *surface,
			  enum zwlr_layer_shell_v1_layer layer) {
	return surface->layer_surface != NULL &&
	       surface->layer_surface->current.layer == layer;
}

static struct wlr_scene_tree *
layer_scene_parent(struct shale_server *server,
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

/* Mirrors layer_surface_start_open_animation(), but for unmap: without this,
 * layer-shell surfaces (launchers, notification popups, bar dropdowns) would
 * animate opening but vanish with a hard cut on close. Snapshots into an
 * independent scene subtree (shale_scene_start_close_snapshot(), same
 * mechanism as shale_toplevel_start_close_snapshot()) since the live
 * scene_layer_surface tree is about to be reparented/destroyed by the
 * caller. Must run before that teardown, while content is still there to
 * capture. */
static void
layer_surface_start_close_snapshot(struct shale_layer_surface *surface) {
	if (surface->layer_surface != NULL &&
	    surface->layer_surface->current.layer ==
		ZWLR_LAYER_SHELL_V1_LAYER_BACKGROUND) {
		return;
	}
	if (surface->scene_layer_surface == NULL ||
	    surface->scene_layer_surface->tree == NULL) {
		return;
	}
	const char *profile = layer_resolve_profile(surface);
	const struct shale_anim_kind_spec *spec =
	    shale_anim_profile_resolve_kind(surface->server, profile,
					    SHALE_ANIM_KIND_CLOSE);
	if (spec->duration_ms == 0 ||
	    !(spec->tracks & (SHALE_ANIM_TRACK_OPACITY | SHALE_ANIM_TRACK_SCALE))) {
		return;
	}
	uint32_t tracks = spec->tracks &
			  (SHALE_ANIM_TRACK_OPACITY | SHALE_ANIM_TRACK_SCALE);
	struct wlr_box box_from = layer_current_box(surface);
	struct wlr_box box_to = (tracks & SHALE_ANIM_TRACK_SCALE)
				     ? shale_anim_scaled_offset_box(box_from, spec)
				     : box_from;
	shale_scene_start_close_snapshot(
	    surface->server,
	    shale_fx_layer(surface->server, SHALE_FX_FADE),
	    &surface->scene_layer_surface->tree->node, box_from, box_to, tracks,
	    1.0, 0.0, spec->duration_ms, spec->curve);
}

/* Mirrors rule_bool() in surface.c, against a namespace instead of a
 * toplevel's app_id/instance/title. */
static bool layer_rule_bool(struct shale_layer_surface *surface,
			    const char *key, bool *out) {
	char value[32];
	if (!shale_rule_match_layer_option(surface->server,
					   surface->layer_surface->namespace,
					   key, value, sizeof(value))) {
		return false;
	}
	if (strcmp(value, "on") == 0 || strcmp(value, "true") == 0) {
		*out = true;
		return true;
	}
	if (strcmp(value, "off") == 0 || strcmp(value, "false") == 0) {
		*out = false;
		return true;
	}
	return false;
}

static bool layer_effective_blur(struct shale_layer_surface *surface) {
	if (!shale_config_get_bool(surface->server, "blur.enabled", false)) {
		return false;
	}
	bool blur = false;
	layer_rule_bool(surface, "blur", &blur);
	return blur;
}

static bool layer_effective_blur_xray(struct shale_layer_surface *surface) {
	bool xray = false;
	if (layer_rule_bool(surface, "blur_xray", &xray)) {
		return xray;
	}
	return shale_config_get_bool(surface->server, "blur.xray", false);
}

static bool
layer_effective_blur_ignore_transparent(struct shale_layer_surface *surface) {
	bool ignore = false;
	if (layer_rule_bool(surface, "blur_ignore_transparent", &ignore)) {
		return ignore;
	}
	return shale_config_get_bool(surface->server, "blur.ignore_transparent",
				     false);
}

struct layer_buffer_find_ctx {
	struct wlr_surface *surface;
	struct wlr_scene_buffer *found;
};

static void find_layer_surface_buffer(struct wlr_scene_buffer *buffer, int sx,
				      int sy, void *data) {
	(void)sx;
	(void)sy;
	struct layer_buffer_find_ctx *ctx = data;
	struct wlr_scene_surface *scene_surface =
	    wlr_scene_surface_try_from_buffer(buffer);
	if (scene_surface != NULL && scene_surface->surface == ctx->surface) {
		ctx->found = buffer;
	}
}

/* Same scenefx primitive/strength convention as shale_blur_update() in
 * surface.c, minus the toplevel-only concerns (border width, corner
 * radius): a layer surface is one opaque panel rect, not a stack of
 * resizable/roundable client buffers -- but it can still have transparent
 * pixels within that one rect (e.g. a launcher whose theme visually splits
 * it into sections with a gap between them), so it gets the same
 * transparency-mask wiring shale_blur_update() gives toplevels, just
 * without the rest. */
static void layer_blur_update(struct shale_layer_surface *surface) {
	if (surface->scene_layer_surface == NULL ||
	    surface->scene_layer_surface->tree == NULL) {
		return;
	}
	bool visible = layer_effective_blur(surface) &&
		       surface->scene_layer_surface->tree->node.enabled;
	if (!visible) {
		if (surface->blur != NULL) {
			wlr_scene_node_set_enabled(&surface->blur->node, false);
		}
		return;
	}
	if (surface->blur == NULL) {
		surface->blur = wlr_scene_blur_create(
		    surface->scene_layer_surface->tree, 1, 1);
		wlr_scene_node_lower_to_bottom(&surface->blur->node);
	}
	wlr_scene_blur_set_transparency_mask_source(surface->blur, NULL);
	struct wlr_surface *wl_surface = surface->layer_surface->surface;
	int width = 1;
	if (wl_surface != NULL && wl_surface->current.width > 0) {
		width = wl_surface->current.width;
	} else if (surface->layer_surface->current.actual_width > 0) {
		width = (int)surface->layer_surface->current.actual_width;
	}
	int height = 1;
	if (wl_surface != NULL && wl_surface->current.height > 0) {
		height = wl_surface->current.height;
	} else if (surface->layer_surface->current.actual_height > 0) {
		height = (int)surface->layer_surface->current.actual_height;
	}
	int configured_strength =
	    shale_config_get_int(surface->server, "blur.strength", -1);
	float strength = 1.0f;
	if (configured_strength >= 0) {
		strength = (float)configured_strength / 10.0f;
	}
	if (strength > 1.0f) {
		strength = 1.0f;
	}
	if (strength < 0.0f) {
		strength = 0.0f;
	}
	wlr_scene_blur_set_size(surface->blur, width, height);
	wlr_scene_blur_set_corner_radii(surface->blur, corner_radii_none());
	wlr_scene_blur_set_strength(surface->blur, strength);
	/* A bar sits over live-changing content (windows, other panels
	 * moving underneath); by default it must live-render like
	 * floating/scratchpad toplevel blur does, not sample a cached bottom
	 * layer -- blur_xray opts a namespace out of that when the user knows
	 * nothing will ever occlude it. */
	wlr_scene_blur_set_should_only_blur_bottom_layer(
	    surface->blur, layer_effective_blur_xray(surface));
	wlr_scene_node_set_position(&surface->blur->node, 0, 0);
	wlr_scene_node_set_enabled(&surface->blur->node, true);
	if (wl_surface != NULL && layer_effective_blur_ignore_transparent(surface)) {
		struct layer_buffer_find_ctx find_ctx = {.surface = wl_surface};
		wlr_scene_node_for_each_buffer(
		    &surface->scene_layer_surface->tree->node,
		    find_layer_surface_buffer, &find_ctx);
		if (find_ctx.found != NULL) {
			wlr_scene_blur_set_transparency_mask_source(
			    surface->blur, find_ctx.found);
		}
	}
}

static bool layer_shell_ready(struct shale_server *server) {
	return server != NULL && server->layer_surfaces.next != NULL;
}

/* Called after a Lua config/rule reload (config_lua.c), same trigger as
 * shale_rule_effects_reapply_all() for toplevels -- a mapped panel like
 * quickshell that was already blurred (or not) before the reload should
 * pick up a changed rule immediately, not just on its next commit. */
void shale_layer_effects_reapply_all(struct shale_server *server) {
	if (!layer_shell_ready(server)) {
		return;
	}
	struct shale_layer_surface *surface;
	wl_list_for_each(surface, &server->layer_surfaces, link) {
		layer_blur_update(surface);
	}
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

static bool layer_arrangement_changed(struct shale_layer_surface *surface) {
	if (!surface->arrangement_cached) {
		return true;
	}
	const struct wlr_layer_surface_v1_state *cur =
	    &surface->layer_surface->current;
	const struct wlr_layer_surface_v1_state *prev =
	    &surface->cached_arrangement;
	struct wlr_output *output = NULL;
	if (surface->layer_surface->output != NULL) {
		output = surface->layer_surface->output;
	}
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
	if (layer_matches(surface, ZWLR_LAYER_SHELL_V1_LAYER_BACKGROUND) ||
	    layer_matches(surface, ZWLR_LAYER_SHELL_V1_LAYER_BOTTOM)) {
		shale_output_mark_optimized_blur_dirty(output_for_layer_surface(
		    surface->server, surface->layer_surface));
	}
	if (surface->scene_layer_surface != NULL &&
	    surface->scene_layer_surface->tree != NULL) {
		wlr_scene_node_reparent(
		    &surface->scene_layer_surface->tree->node,
		    layer_scene_parent(surface->server,
				       surface->layer_surface->current.layer));
	}
	layer_blur_update(surface);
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
	layer_blur_update(surface);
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
		restore = NULL;
		if (d != NULL && d->focus != NULL) {
			restore = d->focus->client;
		}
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
	layer_surface_start_close_snapshot(surface);
	if (layer_matches(surface, ZWLR_LAYER_SHELL_V1_LAYER_BACKGROUND) ||
	    layer_matches(surface, ZWLR_LAYER_SHELL_V1_LAYER_BOTTOM)) {
		shale_output_mark_optimized_blur_dirty(output_for_layer_surface(
		    surface->server, surface->layer_surface));
	}
	restore_layer_focus(surface);
	shale_layer_configure_all(surface->server);
}

static void layer_surface_destroy(struct wl_listener *listener, void *data) {
	struct shale_layer_surface *surface =
	    wl_container_of(listener, surface, destroy);
	(void)data;
	struct shale_server *server = surface->server;
	if (layer_matches(surface, ZWLR_LAYER_SHELL_V1_LAYER_BACKGROUND) ||
	    layer_matches(surface, ZWLR_LAYER_SHELL_V1_LAYER_BOTTOM)) {
		shale_output_mark_optimized_blur_dirty(
		    output_for_layer_surface(server, surface->layer_surface));
	}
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
	    layer_scene_parent(server, layer_surface->pending.layer),
	    layer_surface);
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

void shale_layer_shell_finish(struct shale_server *server) {
	wl_list_remove(&server->new_layer_surface.link);
}
