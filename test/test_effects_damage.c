// SPDX-License-Identifier: BSD-2-Clause
/* Exercise real scene-surface commit listeners without a GPU. Synthetic
 * surfaces omit protocol resources and output enter/leave notifications.
 * This measures compositor damage before blur expansion, not GPU time. */
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <time.h>
#include <wlr/backend/headless.h>
#include <wlr/interfaces/wlr_buffer.h>
#include <wlr/types/wlr_buffer.h>
#include <wlr/types/wlr_compositor.h>
#include "shale.h"

static void buffer_destroy(struct wlr_buffer *buffer) {
	struct wlr_client_buffer *client = wl_container_of(buffer, client, base);
	wlr_buffer_finish(buffer);
	free(client);
}

static const struct wlr_buffer_impl buffer_impl = {.destroy = buffer_destroy};

static uint64_t cpu_time(void) {
	struct timespec time;
	assert(clock_gettime(CLOCK_THREAD_CPUTIME_ID, &time) == 0);
	return (uint64_t)time.tv_sec * 1000000000 + time.tv_nsec;
}

static uint64_t area(pixman_region32_t *region) {
	int count;
	pixman_box32_t *rects = pixman_region32_rectangles(region, &count);
	uint64_t total = 0;
	for (int i = 0; i < count; i++) {
		total += (uint64_t)(rects[i].x2 - rects[i].x1) * (rects[i].y2 - rects[i].y1);
	}
	return total;
}

static void toplevel_committed(struct wl_listener *listener, void *data) {
	(void)data;
	struct shale_toplevel *top = wl_container_of(listener, top, commit);
	shale_effects_apply_toplevel(top);
}

static void run_case(int margin, double opacity) {
	const int width = 1000, height = 700, iterations = 200;
	struct shale_server server = {0};
	wl_list_init(&server.ipc.connections);
	wl_list_init(&server.popups);
	shale_config_init(&server);
	shale_config_set(&server, "border_width", "0");
	shale_config_set(&server, "corner.radius", "0");
	wl_list_init(&server.outputs);
	wl_list_init(&server.floating.entries);
	shale_monitor_profile_store_init(&server);
	shale_workspace_group_store_init(&server);
	shale_scratchpad_init(&server);
	shale_monitor_init_single(&server);
	server.scene = wlr_scene_create();
	assert(shale_fx_scene_init(&server));

	struct wlr_surface surface = {0};
	surface.mapped = true;
	surface.current.width = surface.current.buffer_width = width + 2 * margin;
	surface.current.height = surface.current.buffer_height = height + 2 * margin;
	surface.current.scale = 1;
	wl_list_init(&surface.current.subsurfaces_above);
	wl_list_init(&surface.current.subsurfaces_below);
	wl_list_init(&surface.current.frame_callback_list);
	wl_list_init(&surface.current_outputs);
	wlr_addon_set_init(&surface.addons);
	wl_signal_init(&surface.events.commit);
	wl_signal_init(&surface.events.destroy);
	pixman_region32_init(&surface.opaque_region);
	pixman_region32_init_rect(&surface.input_region, 0, 0, width + 2 * margin,
				  height + 2 * margin);
	pixman_region32_init_rect(&surface.buffer_damage, 100, 80, 8, 16);

	struct wlr_xdg_surface xdg = {.surface = &surface,
				      .geometry = {margin, margin, width, height}};
	struct wlr_xdg_toplevel xdg_top = {.base = &xdg};
	struct shale_toplevel top = {.server = &server,
				     .xdg_toplevel = &xdg_top,
				     .scratchpad_box = {40, 40, width, height},
				     .rule_effects = {.opacity_set = true, .opacity = opacity}};
	top.scene_tree = wlr_scene_tree_create(&server.scene->tree);
	wlr_scene_node_set_position(&top.scene_tree->node, 40, 40);
	top.content_tree = wlr_scene_tree_create(top.scene_tree);
	wlr_scene_node_set_position(&top.content_tree->node, -margin, -margin);
	struct wlr_scene_surface *helper = wlr_scene_surface_create(top.content_tree, &surface);
	assert(helper);
	/* Match the compositor's root-listener ordering: scene helper,
	 * toplevel effects, then Shale's per-buffer effects/content listeners.
	 */
	top.commit.notify = toplevel_committed;
	wl_signal_add(&surface.events.commit, &top.commit);
	struct wl_list *listeners = &helper->buffer->events.outputs_update.listener_list;
	while (!wl_list_empty(listeners)) {
		struct wl_list *link = listeners->next;
		wl_list_remove(link);
		wl_list_init(link);
	}

	struct wl_display *display = wl_display_create();
	struct wlr_backend *backend =
	    wlr_headless_backend_create(wl_display_get_event_loop(display));
	struct wlr_output *output = wlr_headless_add_output(backend, 1280, 800);
	assert(output);
	output->enabled = true;
	struct wlr_scene_output *scene_output = wlr_scene_output_create(server.scene, output);
	assert(scene_output);
	surface.buffer = calloc(1, sizeof(*surface.buffer));
	assert(surface.buffer);
	wlr_buffer_init(&surface.buffer->base, &buffer_impl, width + 2 * margin,
			height + 2 * margin);
	/* Installs Shale's crop and content listeners after the real helper. */
	shale_effects_apply_toplevel(&top);
	wl_signal_emit_mutable(&surface.events.commit, &surface);

	uint64_t total = 0, start = cpu_time();
	for (int i = 0; i < iterations; i++) {
		pixman_region32_clear(&scene_output->damage_ring.current);
		wl_signal_emit_mutable(&surface.events.commit, &surface);
		total += area(&scene_output->damage_ring.current);
		assert(helper->buffer->opacity == (float)opacity);
		assert(helper->buffer->dst_width == width);
		assert(helper->buffer->dst_height == height);
		assert(helper->buffer->src_box.x == margin);
		assert(helper->buffer->src_box.width == width);
	}
	double commit_us = (double)(cpu_time() - start) / (1000.0 * iterations);
	pixman_region32_clear(&scene_output->damage_ring.current);
	start = cpu_time();
	for (int i = 0; i < iterations; i++) {
		shale_effects_apply_toplevel(&top);
	}
	double refresh_us = (double)(cpu_time() - start) / (1000.0 * iterations);
	assert(area(&scene_output->damage_ring.current) == 0);
	printf("surface damage: margin=%d opacity=%.1f cursor=128px "
	       "commit=%.1fpx (%.2f%% of window) commit_cpu=%.2fus "
	       "unchanged_refresh_cpu=%.2fus refresh_damage=0px\n",
	       margin, opacity, (double)total / iterations,
	       100.0 * (double)total / ((double)iterations * width * height), commit_us,
	       refresh_us);

	wlr_scene_node_destroy(&server.scene->tree.node);
	wl_list_remove(&top.commit.link);
	wlr_buffer_drop(&surface.buffer->base);
	pixman_region32_fini(&surface.opaque_region);
	pixman_region32_fini(&surface.input_region);
	pixman_region32_fini(&surface.buffer_damage);
	wlr_backend_destroy(backend);
	wl_display_destroy(display);
	shale_placement_finish(&server);
	struct shale_config_entry *entry, *tmp;
	wl_list_for_each_safe(entry, tmp, &server.config.entries, link) {
		wl_list_remove(&entry->link);
		free(entry);
	}
}

int main(void) {
	run_case(0, 1.0);
	run_case(0, .8);
	run_case(8, 1.0);
	run_case(8, .8);
	return 0;
}
