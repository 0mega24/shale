#include <assert.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <wlr/types/wlr_compositor.h>
#include <wlr/types/wlr_scene.h>
#include <wlr/types/wlr_xdg_shell.h>

#include "shale.h"

struct opacity_ctx {
	float opacity;
};

static void set_buffer_opacity(struct wlr_scene_buffer *buffer,
		int sx, int sy, void *data) {
	struct opacity_ctx *ctx = data;
	(void)sx;
	(void)sy;
	wlr_scene_buffer_set_opacity(buffer, ctx->opacity);
}

static bool shadow_equal(struct shale_shadow_effect a, struct shale_shadow_effect b) {
	return a.enabled == b.enabled &&
		a.radius == b.radius &&
		a.opacity == b.opacity &&
		a.offset_x == b.offset_x &&
		a.offset_y == b.offset_y;
}

static int64_t timespec_elapsed_ms(struct timespec start, struct timespec now) {
	return (now.tv_sec - start.tv_sec) * 1000 +
		(now.tv_nsec - start.tv_nsec) / 1000000;
}

static int open_animation_timer(void *data) {
	struct shale_toplevel *toplevel = data;
	if (toplevel->open_animation_timer == NULL ||
			toplevel->open_animation_duration_ms <= 0) {
		return 0;
	}
	struct timespec now;
	clock_gettime(CLOCK_MONOTONIC, &now);
	int64_t elapsed = timespec_elapsed_ms(toplevel->open_animation_start, now);
	if (elapsed >= toplevel->open_animation_duration_ms) {
		toplevel->open_animation_alpha = 1.0;
		shale_effects_apply_toplevel(toplevel);
		shale_open_animation_stop(toplevel);
		return 0;
	}
	double progress = (double)elapsed / (double)toplevel->open_animation_duration_ms;
	if (progress < 0.0) {
		progress = 0.0;
	}
	toplevel->open_animation_alpha = progress;
	toplevel->server->render_animation_open_ticks++;
	shale_effects_apply_toplevel(toplevel);
	wl_event_source_timer_update(toplevel->open_animation_timer, 16);
	return 0;
}

void shale_open_animation_stop(struct shale_toplevel *toplevel) {
	if (toplevel == NULL) {
		return;
	}
	if (toplevel->open_animation_timer != NULL) {
		wl_event_source_remove(toplevel->open_animation_timer);
		toplevel->open_animation_timer = NULL;
	}
	toplevel->open_animation_duration_ms = 0;
	toplevel->open_animation_alpha = 1.0;
}

void shale_open_animation_start(struct shale_toplevel *toplevel) {
	struct shale_node *n = toplevel != NULL ? toplevel->node : NULL;
	if (n == NULL || toplevel->server == NULL || toplevel->server->wl_display == NULL) {
		return;
	}
	struct shale_desktop *d = shale_node_owning_desktop(toplevel->server, n);
	if (d == NULL) {
		d = shale_focused_desktop(toplevel->server);
	}
	int duration = shale_config_get_int_for_desktop(toplevel->server, d,
		"animation.window_open", 0);
	if (duration <= 0 || n->state == NODE_FULLSCREEN) {
		toplevel->server->render_animation_open_skips++;
		toplevel->open_animation_alpha = 1.0;
		return;
	}
	shale_open_animation_stop(toplevel);
	toplevel->open_animation_duration_ms = duration;
	toplevel->open_animation_alpha = 0.0;
	clock_gettime(CLOCK_MONOTONIC, &toplevel->open_animation_start);
	struct wl_event_loop *loop = wl_display_get_event_loop(toplevel->server->wl_display);
	toplevel->open_animation_timer =
		wl_event_loop_add_timer(loop, open_animation_timer, toplevel);
	if (toplevel->open_animation_timer == NULL) {
		toplevel->open_animation_alpha = 1.0;
		toplevel->open_animation_duration_ms = 0;
		toplevel->server->render_animation_open_skips++;
		return;
	}
	toplevel->server->render_animation_open_runs++;
	shale_effects_apply_toplevel(toplevel);
	wl_event_source_timer_update(toplevel->open_animation_timer, 16);
}

void shale_shadow_update(struct shale_toplevel *toplevel) {
	struct shale_node *n = toplevel != NULL ? toplevel->node : NULL;
	if (n == NULL || toplevel->scene_tree == NULL) {
		if (toplevel != NULL && toplevel->shadow != NULL) {
			wlr_scene_node_set_enabled(&toplevel->shadow->node, false);
		}
		return;
	}
	struct shale_shadow_effect shadow = shale_node_effective_shadow(toplevel->server, n);
	bool visible = shadow.enabled && n->state != NODE_FULLSCREEN &&
		toplevel->scene_tree->node.enabled;
	if (!visible) {
		if (toplevel->shadow != NULL) {
			wlr_scene_node_set_enabled(&toplevel->shadow->node, false);
		}
		return;
	}
	if (toplevel->shadow == NULL) {
		float color[4] = {0.0f, 0.0f, 0.0f, (float)shadow.opacity};
		struct wlr_scene_tree *parent = toplevel->scene_tree->node.parent;
		toplevel->shadow = wlr_scene_rect_create(parent, 1, 1, color);
		wlr_scene_node_lower_to_bottom(&toplevel->shadow->node);
	}
	int spread = shadow.radius;
	int width = n->rectangle.width + spread * 2;
	int height = n->rectangle.height + spread * 2;
	if (width < 1) {
		width = 1;
	}
	if (height < 1) {
		height = 1;
	}
	float color[4] = {0.0f, 0.0f, 0.0f, (float)shadow.opacity};
	wlr_scene_rect_set_color(toplevel->shadow, color);
	wlr_scene_rect_set_size(toplevel->shadow, width, height);
	wlr_scene_node_set_position(&toplevel->shadow->node,
		n->rectangle.x + shadow.offset_x - spread,
		n->rectangle.y + shadow.offset_y - spread);
	wlr_scene_node_set_enabled(&toplevel->shadow->node, true);
}

void shale_effects_apply_toplevel(struct shale_toplevel *toplevel) {
	if (toplevel == NULL || toplevel->node == NULL || toplevel->scene_tree == NULL) {
		return;
	}
	double opacity = shale_node_effective_opacity(toplevel->server, toplevel->node);
	if (toplevel->open_animation_duration_ms > 0) {
		opacity *= toplevel->open_animation_alpha;
	}
	int corner_radius = shale_node_effective_corner_radius(toplevel->server, toplevel->node);
	bool blur = shale_node_effective_blur(toplevel->server, toplevel->node);
	struct shale_shadow_effect shadow =
		shale_node_effective_shadow(toplevel->server, toplevel->node);
	bool opacity_dirty = !toplevel->node->effects_initialized ||
		toplevel->node->applied_opacity != opacity;
	bool corner_dirty = !toplevel->node->effects_initialized ||
		toplevel->node->applied_corner_radius != corner_radius;
	bool blur_dirty = !toplevel->node->effects_initialized ||
		toplevel->node->applied_blur != blur;
	bool shadow_dirty = !toplevel->node->effects_initialized ||
		!shadow_equal(toplevel->node->applied_shadow, shadow);
	struct opacity_ctx ctx = {(float)opacity};
	wlr_scene_node_for_each_buffer(&toplevel->scene_tree->node,
		set_buffer_opacity, &ctx);
	if (opacity < 1.0) {
		toplevel->server->render_opacity_runs++;
	} else {
		toplevel->server->render_opacity_skips++;
	}
	if (opacity_dirty) {
		toplevel->server->render_opacity_dirty++;
	} else {
		toplevel->server->render_opacity_clean++;
	}
	if (corner_radius > 0) {
		toplevel->server->render_corner_runs++;
	} else {
		toplevel->server->render_corner_skips++;
	}
	if (corner_dirty) {
		toplevel->server->render_corner_dirty++;
	} else {
		toplevel->server->render_corner_clean++;
	}
	if (blur) {
		toplevel->server->render_blur_runs++;
	} else {
		toplevel->server->render_blur_skips++;
	}
	if (blur_dirty) {
		toplevel->server->render_blur_dirty++;
	} else {
		toplevel->server->render_blur_clean++;
	}
	if (shadow.enabled) {
		toplevel->server->render_shadow_runs++;
	} else {
		toplevel->server->render_shadow_skips++;
	}
	if (shadow_dirty) {
		toplevel->server->render_shadow_dirty++;
	} else {
		toplevel->server->render_shadow_clean++;
	}
	toplevel->node->effects_initialized = true;
	toplevel->node->applied_opacity = opacity;
	toplevel->node->applied_corner_radius = corner_radius;
	toplevel->node->applied_blur = blur;
	toplevel->node->applied_shadow = shadow;
	shale_shadow_update(toplevel);
}

static void apply_effects_leaf(struct shale_node *n, void *data) {
	(void)data;
	if (n->client != NULL) {
		shale_effects_apply_toplevel(n->client);
	}
}

void shale_effects_apply_all(struct shale_server *server) {
	for (struct shale_monitor *m = server->mon_head; m != NULL; m = m->next) {
		for (struct shale_desktop *d = m->desk_head; d != NULL; d = d->next) {
			shale_tree_for_each_leaf(d->root, apply_effects_leaf, NULL);
		}
	}
	struct shale_floating_entry *entry;
	wl_list_for_each(entry, &server->floating.entries, link) {
		shale_effects_apply_toplevel(entry->toplevel);
	}
	struct shale_scratchpad_entry *scratch;
	wl_list_for_each(scratch, &server->scratchpad.entries, link) {
		shale_effects_apply_toplevel(scratch->toplevel);
	}
}

struct wlr_surface *shale_toplevel_surface(struct shale_toplevel *toplevel) {
	if (toplevel == NULL) {
		return NULL;
	}
	if (toplevel->xdg_toplevel != NULL) {
		return toplevel->xdg_toplevel->base->surface;
	}
	if (toplevel->xwayland_surface != NULL) {
		return toplevel->xwayland_surface->surface;
	}
	return NULL;
}

const char *shale_toplevel_app_id(struct shale_toplevel *toplevel) {
	if (toplevel == NULL) {
		return NULL;
	}
	if (toplevel->xdg_toplevel != NULL) {
		return toplevel->xdg_toplevel->app_id;
	}
	if (toplevel->xwayland_surface != NULL) {
		return toplevel->xwayland_surface->class;
	}
	return NULL;
}

const char *shale_toplevel_instance(struct shale_toplevel *toplevel) {
	return toplevel != NULL && toplevel->xwayland_surface != NULL ?
		toplevel->xwayland_surface->instance : "";
}

const char *shale_toplevel_title(struct shale_toplevel *toplevel) {
	if (toplevel == NULL) {
		return NULL;
	}
	if (toplevel->xdg_toplevel != NULL) {
		return toplevel->xdg_toplevel->title;
	}
	if (toplevel->xwayland_surface != NULL) {
		return toplevel->xwayland_surface->title;
	}
	return NULL;
}

void shale_toplevel_get_geometry(struct shale_toplevel *toplevel, struct wlr_box *box) {
	if (toplevel->xdg_toplevel != NULL) {
		wlr_xdg_surface_get_geometry(toplevel->xdg_toplevel->base, box);
		return;
	}
	*box = (struct wlr_box){
		.x = 0,
		.y = 0,
		.width = toplevel->xwayland_surface != NULL ? toplevel->xwayland_surface->width : 1,
		.height = toplevel->xwayland_surface != NULL ? toplevel->xwayland_surface->height : 1,
	};
}

void shale_toplevel_set_size(struct shale_toplevel *toplevel, int width, int height) {
	if (width < 1) width = 1;
	if (height < 1) height = 1;
	if (toplevel->xdg_toplevel != NULL) {
		wlr_xdg_toplevel_set_size(toplevel->xdg_toplevel, width, height);
	} else if (toplevel->xwayland_surface != NULL) {
		wlr_xwayland_surface_configure(toplevel->xwayland_surface,
			toplevel->scene_tree->node.x, toplevel->scene_tree->node.y,
			width, height);
	}
}

void shale_toplevel_set_activated(struct shale_toplevel *toplevel, bool activated) {
	if (toplevel == NULL) {
		return;
	}
	if (toplevel->xdg_toplevel != NULL) {
		wlr_xdg_toplevel_set_activated(toplevel->xdg_toplevel, activated);
	} else if (toplevel->xwayland_surface != NULL) {
		wlr_xwayland_surface_activate(toplevel->xwayland_surface, activated);
	}
}

void shale_toplevel_set_fullscreen(struct shale_toplevel *toplevel, bool fullscreen) {
	if (toplevel->xdg_toplevel != NULL) {
		wlr_xdg_toplevel_set_fullscreen(toplevel->xdg_toplevel, fullscreen);
	} else if (toplevel->xwayland_surface != NULL) {
		wlr_xwayland_surface_set_fullscreen(toplevel->xwayland_surface, fullscreen);
	}
}

void shale_toplevel_close(struct shale_toplevel *toplevel) {
	if (toplevel->xdg_toplevel != NULL) {
		wlr_xdg_toplevel_send_close(toplevel->xdg_toplevel);
	} else if (toplevel->xwayland_surface != NULL) {
		wlr_xwayland_surface_close(toplevel->xwayland_surface);
	}
}

void shale_toplevel_kill(struct shale_toplevel *toplevel) {
	pid_t pid = 0;
	if (toplevel->xdg_toplevel != NULL) {
		struct wl_client *client = wl_resource_get_client(
			toplevel->xdg_toplevel->base->resource);
		wl_client_get_credentials(client, &pid, NULL, NULL);
	} else if (toplevel->xwayland_surface != NULL) {
		pid = toplevel->xwayland_surface->pid;
	}
	if (pid > 0) {
		kill(pid, SIGKILL);
	}
}

static bool rule_bool(struct shale_server *server, struct shale_toplevel *toplevel,
		const char *key, bool *out) {
	char value[32];
	if (!shale_rule_match_option(server, toplevel, key, value, sizeof(value))) {
		return false;
	}
	if (strcmp(value, "on") == 0) {
		*out = true;
		return true;
	}
	if (strcmp(value, "off") == 0) {
		*out = false;
		return true;
	}
	return false;
}

static void apply_rule_flag(struct shale_toplevel *toplevel,
		const char *key, unsigned int bit) {
	bool value;
	if (rule_bool(toplevel->server, toplevel, key, &value)) {
		shale_tree_set_flag(toplevel, bit, value);
	}
}

static void apply_rule_border(struct shale_toplevel *toplevel) {
	bool value;
	if (rule_bool(toplevel->server, toplevel, "border", &value)) {
		shale_tree_set_flag(toplevel, NODE_FLAG_BORDERLESS, !value);
	}
}

static void apply_rule_center(struct shale_toplevel *toplevel,
		struct shale_desktop *dest) {
	bool value;
	if (!rule_bool(toplevel->server, toplevel, "center", &value) ||
			!value || toplevel->node == NULL ||
			toplevel->node->state != NODE_FLOATING) {
		return;
	}

	struct wlr_box layout = shale_desktop_layout_rect(dest);
	struct wlr_box box = toplevel->node->rectangle;
	box.x = layout.x + (layout.width - box.width) / 2;
	box.y = layout.y + (layout.height - box.height) / 2;
	toplevel->node->rectangle = box;
	wlr_scene_node_set_position(&toplevel->scene_tree->node, box.x, box.y);
	shale_border_update(toplevel, false);
}

void shale_toplevel_apply_rule_effects(struct shale_toplevel *toplevel) {
	struct shale_node *n = toplevel != NULL ? toplevel->node : NULL;
	if (n == NULL) {
		return;
	}

	char value[64];
	if (shale_rule_match_option(toplevel->server, toplevel,
			"opacity", value, sizeof(value))) {
		double opacity = 1.0;
		if (sscanf(value, "%lf", &opacity) == 1) {
			if (opacity < 0.0) opacity = 0.0;
			if (opacity > 1.0) opacity = 1.0;
			n->opacity = opacity;
			n->opacity_override = true;
		}
	}
	if (shale_rule_match_option(toplevel->server, toplevel,
			"corner", value, sizeof(value))) {
		int radius = 0;
		if (sscanf(value, "%d", &radius) == 1) {
			n->corner_radius = radius < 0 ? 0 : radius;
			n->corner_radius_override = true;
		}
	}
	bool blur;
	if (rule_bool(toplevel->server, toplevel, "blur", &blur)) {
		n->blur = blur;
	}
	shale_effects_apply_toplevel(toplevel);
}

static void shale_node_reset_rule_effects(struct shale_node *n) {
	n->opacity = 1.0;
	n->opacity_override = false;
	n->corner_radius = 0;
	n->corner_radius_override = false;
	n->blur = false;
}

static void reapply_rule_effects_leaf(struct shale_node *n, void *data) {
	(void)data;
	if (n->client != NULL) {
		shale_node_reset_rule_effects(n);
		shale_toplevel_apply_rule_effects(n->client);
	}
}

static void reapply_rule_effects_toplevel(struct shale_toplevel *toplevel) {
	struct shale_node *n = toplevel != NULL ? toplevel->node : NULL;
	if (n == NULL) {
		return;
	}
	shale_node_reset_rule_effects(n);
	shale_toplevel_apply_rule_effects(toplevel);
}

void shale_rule_effects_reapply_all(struct shale_server *server) {
	for (struct shale_monitor *m = server->mon_head; m != NULL; m = m->next) {
		for (struct shale_desktop *d = m->desk_head; d != NULL; d = d->next) {
			shale_tree_for_each_leaf(d->root, reapply_rule_effects_leaf, NULL);
		}
	}
	struct shale_floating_entry *entry;
	wl_list_for_each(entry, &server->floating.entries, link) {
		reapply_rule_effects_toplevel(entry->toplevel);
	}
	struct shale_scratchpad_entry *scratch;
	wl_list_for_each(scratch, &server->scratchpad.entries, link) {
		reapply_rule_effects_toplevel(scratch->toplevel);
	}
}

static struct shale_desktop *rule_desktop(struct shale_server *server, const char *value) {
	struct shale_monitor *m = shale_focused_monitor(server);
	if (strcmp(value, "focused") == 0 || strcmp(value, "last") == 0 ||
			strcmp(value, "newest") == 0) {
		return shale_focused_desktop(server);
	}
	if (strcmp(value, "next") == 0) {
		return m->desk != NULL && m->desk->next != NULL ? m->desk->next : m->desk_head;
	}
	if (strcmp(value, "prev") == 0) {
		return m->desk != NULL && m->desk->prev != NULL ? m->desk->prev : m->desk_tail;
	}
	for (struct shale_monitor *mon = server->mon_head; mon != NULL; mon = mon->next) {
		for (struct shale_desktop *d = mon->desk_head; d != NULL; d = d->next) {
			if (strcmp(value, d->name) == 0) {
				return d;
			}
		}
	}
	return NULL;
}

static struct shale_monitor *rule_monitor(struct shale_server *server, const char *value) {
	if (strcmp(value, "focused") == 0 || strcmp(value, "last") == 0 ||
			strcmp(value, "newest") == 0) {
		return shale_focused_monitor(server);
	}
	if (strcmp(value, "next") == 0) {
		return server->mon != NULL && server->mon->next != NULL ? server->mon->next : server->mon_head;
	}
	if (strcmp(value, "prev") == 0) {
		return server->mon != NULL && server->mon->prev != NULL ? server->mon->prev : server->mon_tail;
	}
	for (struct shale_monitor *m = server->mon_head; m != NULL; m = m->next) {
		if (strcmp(value, m->name) == 0) {
			return m;
		}
	}
	return NULL;
}

void shale_toplevel_map(struct shale_toplevel *toplevel) {
	if (shale_rule_match_state(toplevel->server, toplevel, "scratch")) {
		shale_scratchpad_add(toplevel->server, toplevel);
		return;
	}

	struct shale_desktop *mapped_from = shale_focused_desktop(toplevel->server);
	struct shale_desktop *dest = mapped_from;
	bool allow_focus = true;
	bool follow = false;
	rule_bool(toplevel->server, toplevel, "follow", &follow);
	char monitor[128];
	if (shale_rule_match_option(toplevel->server, toplevel,
			"monitor", monitor, sizeof(monitor))) {
		struct shale_monitor *dest_m = rule_monitor(toplevel->server, monitor);
		if (dest_m != NULL && dest_m->desk != NULL) {
			dest = dest_m->desk;
		}
	}
	char desktop[128];
	if (shale_rule_match_option(toplevel->server, toplevel,
			"desktop", desktop, sizeof(desktop))) {
		struct shale_desktop *rule_dest = rule_desktop(toplevel->server, desktop);
		if (rule_dest != NULL) {
			dest = rule_dest;
		}
	}
	if (dest != mapped_from) {
		allow_focus = false;
	}
	shale_tree_insert_toplevel_on_desktop(toplevel->server, toplevel, dest);
	bool visible = dest->monitor != NULL && dest->monitor->desk == dest;
	wlr_scene_node_set_enabled(&toplevel->scene_tree->node, visible);
	if (shale_rule_match_state(toplevel->server, toplevel, "floating")) {
		shale_tree_float_toplevel(toplevel->server, toplevel);
		apply_rule_center(toplevel, dest);
	} else if (shale_rule_match_state(toplevel->server, toplevel, "fullscreen")) {
		shale_tree_set_fullscreen(toplevel->server, toplevel, true);
	}
	char layer[32];
	if (shale_rule_match_option(toplevel->server, toplevel,
			"layer", layer, sizeof(layer))) {
		if (strcmp(layer, "below") == 0) {
			shale_tree_set_layer(toplevel, LAYER_BELOW);
		} else if (strcmp(layer, "above") == 0) {
			shale_tree_set_layer(toplevel, LAYER_ABOVE);
		} else if (strcmp(layer, "normal") == 0) {
			shale_tree_set_layer(toplevel, LAYER_NORMAL);
		}
	}
	apply_rule_flag(toplevel, "sticky", NODE_FLAG_STICKY);
	apply_rule_flag(toplevel, "private", NODE_FLAG_PRIVATE);
	apply_rule_flag(toplevel, "locked", NODE_FLAG_LOCKED);
	apply_rule_flag(toplevel, "marked", NODE_FLAG_MARKED);
	apply_rule_flag(toplevel, "urgent", NODE_FLAG_URGENT);
	apply_rule_flag(toplevel, "hidden", NODE_FLAG_HIDDEN);
	apply_rule_border(toplevel);
	shale_toplevel_apply_rule_effects(toplevel);
	shale_open_animation_start(toplevel);
	struct shale_desktop *owner = shale_node_owning_desktop(toplevel->server, toplevel->node);
	if (!allow_focus && follow && owner != NULL) {
		shale_desktop_focus(toplevel->server, owner);
		allow_focus = true;
	}
	if (allow_focus && (owner == NULL || owner->monitor == NULL || owner->monitor->desk == owner)) {
		shale_focus_toplevel(toplevel, shale_toplevel_surface(toplevel));
	}
}

static void toplevel_map(struct wl_listener *listener, void *data) {
	struct shale_toplevel *toplevel = wl_container_of(listener, toplevel, map);
	(void)data;
	shale_toplevel_map(toplevel);
}

static void unmanage_toplevel(struct shale_toplevel *toplevel) {
	shale_open_animation_stop(toplevel);
	if (toplevel == toplevel->server->grabbed_toplevel) {
		shale_reset_cursor_mode(toplevel->server);
	}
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
	if (toplevel->shadow != NULL) {
		wlr_scene_node_set_enabled(&toplevel->shadow->node, false);
	}
}

static void xdg_toplevel_unmap(struct wl_listener *listener, void *data) {
	struct shale_toplevel *toplevel = wl_container_of(listener, toplevel, unmap);
	unmanage_toplevel(toplevel);
}

static void xdg_toplevel_commit(struct wl_listener *listener, void *data) {
	struct shale_toplevel *toplevel = wl_container_of(listener, toplevel, commit);

	if (toplevel->xdg_toplevel->base->initial_commit) {
		wlr_xdg_toplevel_set_size(toplevel->xdg_toplevel, 0, 0);
		if (toplevel->xdg_decoration != NULL) {
			wlr_xdg_toplevel_decoration_v1_set_mode(toplevel->xdg_decoration,
				WLR_XDG_TOPLEVEL_DECORATION_V1_MODE_SERVER_SIDE);
		}
	} else if (toplevel->node != NULL) {
		shale_effects_apply_toplevel(toplevel);
	}
}

static void xdg_toplevel_destroy(struct wl_listener *listener, void *data) {
	struct shale_toplevel *toplevel = wl_container_of(listener, toplevel, destroy);
	unmanage_toplevel(toplevel);

	for (int i = 0; i < 4; i++) {
		if (toplevel->border[i] != NULL) {
			wlr_scene_node_destroy(&toplevel->border[i]->node);
		}
	}
	if (toplevel->shadow != NULL) {
		wlr_scene_node_destroy(&toplevel->shadow->node);
	}

	wl_list_remove(&toplevel->map.link);
	wl_list_remove(&toplevel->unmap.link);
	wl_list_remove(&toplevel->commit.link);
	wl_list_remove(&toplevel->destroy.link);
	wl_list_remove(&toplevel->request_move.link);
	wl_list_remove(&toplevel->request_resize.link);
	wl_list_remove(&toplevel->request_maximize.link);
	wl_list_remove(&toplevel->request_fullscreen.link);

	free(toplevel);
}

/*
 * Floating/fullscreen state is IPC-driven (`shalec node -t`), not
 * client-initiated: interactive move/resize requests from clients are
 * ignored so the tree/floating-list keeps owning geometry.
 */
static void xdg_toplevel_request_move(struct wl_listener *listener, void *data) {
	(void)listener;
	(void)data;
}

static void xdg_toplevel_request_resize(struct wl_listener *listener, void *data) {
	(void)listener;
	(void)data;
}

static void xdg_toplevel_request_maximize(struct wl_listener *listener, void *data) {
	struct shale_toplevel *toplevel =
		wl_container_of(listener, toplevel, request_maximize);
	if (toplevel->xdg_toplevel->base->initialized) {
		wlr_xdg_surface_schedule_configure(toplevel->xdg_toplevel->base);
	}
}

static void xdg_toplevel_request_fullscreen(struct wl_listener *listener, void *data) {
	struct shale_toplevel *toplevel =
		wl_container_of(listener, toplevel, request_fullscreen);
	if (toplevel->xdg_toplevel->base->initialized) {
		wlr_xdg_surface_schedule_configure(toplevel->xdg_toplevel->base);
	}
}

static void server_new_xdg_toplevel(struct wl_listener *listener, void *data) {
	struct shale_server *server = wl_container_of(listener, server, new_xdg_toplevel);
	struct wlr_xdg_toplevel *xdg_toplevel = data;

	struct shale_toplevel *toplevel = calloc(1, sizeof(*toplevel));
	toplevel->server = server;
	toplevel->xdg_toplevel = xdg_toplevel;
	toplevel->scene_tree =
		wlr_scene_xdg_surface_create(&toplevel->server->scene->tree, xdg_toplevel->base);
	toplevel->scene_tree->node.data = toplevel;
	xdg_toplevel->base->data = toplevel->scene_tree;

	toplevel->map.notify = toplevel_map;
	wl_signal_add(&xdg_toplevel->base->surface->events.map, &toplevel->map);
	toplevel->unmap.notify = xdg_toplevel_unmap;
	wl_signal_add(&xdg_toplevel->base->surface->events.unmap, &toplevel->unmap);
	toplevel->commit.notify = xdg_toplevel_commit;
	wl_signal_add(&xdg_toplevel->base->surface->events.commit, &toplevel->commit);

	toplevel->destroy.notify = xdg_toplevel_destroy;
	wl_signal_add(&xdg_toplevel->events.destroy, &toplevel->destroy);

	toplevel->request_move.notify = xdg_toplevel_request_move;
	wl_signal_add(&xdg_toplevel->events.request_move, &toplevel->request_move);
	toplevel->request_resize.notify = xdg_toplevel_request_resize;
	wl_signal_add(&xdg_toplevel->events.request_resize, &toplevel->request_resize);
	toplevel->request_maximize.notify = xdg_toplevel_request_maximize;
	wl_signal_add(&xdg_toplevel->events.request_maximize, &toplevel->request_maximize);
	toplevel->request_fullscreen.notify = xdg_toplevel_request_fullscreen;
	wl_signal_add(&xdg_toplevel->events.request_fullscreen, &toplevel->request_fullscreen);
}

static void xdg_popup_commit(struct wl_listener *listener, void *data) {
	struct shale_popup *popup = wl_container_of(listener, popup, commit);

	if (popup->xdg_popup->base->initial_commit) {
		wlr_xdg_surface_schedule_configure(popup->xdg_popup->base);
	}
}

static void xdg_popup_destroy(struct wl_listener *listener, void *data) {
	struct shale_popup *popup = wl_container_of(listener, popup, destroy);

	wl_list_remove(&popup->commit.link);
	wl_list_remove(&popup->destroy.link);

	free(popup);
}

static void server_new_xdg_popup(struct wl_listener *listener, void *data) {
	struct wlr_xdg_popup *xdg_popup = data;

	struct shale_popup *popup = calloc(1, sizeof(*popup));
	popup->xdg_popup = xdg_popup;

	struct wlr_xdg_surface *parent = wlr_xdg_surface_try_from_wlr_surface(xdg_popup->parent);
	assert(parent != NULL);
	struct wlr_scene_tree *parent_tree = parent->data;
	xdg_popup->base->data = wlr_scene_xdg_surface_create(parent_tree, xdg_popup->base);

	popup->commit.notify = xdg_popup_commit;
	wl_signal_add(&xdg_popup->base->surface->events.commit, &popup->commit);

	popup->destroy.notify = xdg_popup_destroy;
	wl_signal_add(&xdg_popup->events.destroy, &popup->destroy);
}

/*
 * The tree owns every window's border, so clients are always forced into
 * server-side decoration mode: no client-drawn titlebar, no close button.
 */
struct shale_decoration {
	struct wlr_xdg_toplevel_decoration_v1 *deco;
	struct shale_toplevel *toplevel;
	struct wl_listener request_mode;
	struct wl_listener destroy;
};

static void decoration_request_mode(struct wl_listener *listener, void *data) {
	struct shale_decoration *decoration = wl_container_of(listener, decoration, request_mode);
	/*
	 * Calling set_mode before the xdg_surface's initial commit schedules a
	 * configure on an uninitialized surface. If that's the case here,
	 * xdg_toplevel_commit's initial_commit branch applies the mode instead
	 * once the surface is ready (matches sway's xdg_decoration.c).
	 */
	if (decoration->deco->toplevel->base->initialized) {
		wlr_xdg_toplevel_decoration_v1_set_mode(decoration->deco,
			WLR_XDG_TOPLEVEL_DECORATION_V1_MODE_SERVER_SIDE);
	}
}

static void decoration_destroy(struct wl_listener *listener, void *data) {
	struct shale_decoration *decoration = wl_container_of(listener, decoration, destroy);
	if (decoration->toplevel != NULL) {
		decoration->toplevel->xdg_decoration = NULL;
	}
	wl_list_remove(&decoration->request_mode.link);
	wl_list_remove(&decoration->destroy.link);
	free(decoration);
}

static void server_new_toplevel_decoration(struct wl_listener *listener, void *data) {
	struct wlr_xdg_toplevel_decoration_v1 *deco = data;
	struct wlr_scene_tree *tree = deco->toplevel->base->data;
	struct shale_toplevel *toplevel = tree->node.data;

	struct shale_decoration *decoration = calloc(1, sizeof(*decoration));
	decoration->deco = deco;
	decoration->toplevel = toplevel;
	toplevel->xdg_decoration = deco;

	decoration->request_mode.notify = decoration_request_mode;
	wl_signal_add(&deco->events.request_mode, &decoration->request_mode);
	decoration->destroy.notify = decoration_destroy;
	wl_signal_add(&deco->events.destroy, &decoration->destroy);
}

void shale_surface_init(struct shale_server *server) {
	server->xdg_shell = wlr_xdg_shell_create(server->wl_display, 3);
	server->new_xdg_toplevel.notify = server_new_xdg_toplevel;
	wl_signal_add(&server->xdg_shell->events.new_toplevel, &server->new_xdg_toplevel);
	server->new_xdg_popup.notify = server_new_xdg_popup;
	wl_signal_add(&server->xdg_shell->events.new_popup, &server->new_xdg_popup);

	server->xdg_decoration_manager = wlr_xdg_decoration_manager_v1_create(server->wl_display);
	server->new_toplevel_decoration.notify = server_new_toplevel_decoration;
	wl_signal_add(&server->xdg_decoration_manager->events.new_toplevel_decoration,
		&server->new_toplevel_decoration);
}
