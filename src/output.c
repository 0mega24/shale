#include <stdlib.h>
#include <time.h>
#include <wlr/backend.h>
#include <wlr/render/allocator.h>
#include <wlr/render/wlr_renderer.h>
#include <wlr/types/wlr_output.h>
#include <wlr/types/wlr_output_layout.h>
#include <wlr/util/log.h>

#include "shale.h"

static void count_scene_buffer(struct wlr_scene_buffer *buffer,
		int sx, int sy, void *data) {
	uint64_t *count = data;
	(void)buffer;
	(void)sx;
	(void)sy;
	(*count)++;
}

void shale_output_update_monitor_rect(struct shale_server *server, struct shale_output *output) {
	if (output == NULL || output->monitor == NULL) {
		return;
	}
	wlr_output_layout_get_box(server->output_layout, output->wlr_output, &output->monitor->rectangle);
	shale_tree_relayout_monitor(server, output->monitor);
	shale_output_management_update(server);
}

static void output_frame(struct wl_listener *listener, void *data) {
	struct shale_output *output = wl_container_of(listener, output, frame);
	struct shale_server *server = output->server;
	struct wlr_scene *scene = server->scene;

	struct wlr_scene_output *scene_output = wlr_scene_get_scene_output(
		scene, output->wlr_output);

	uint64_t buffer_count = 0;
	wlr_scene_output_for_each_buffer(scene_output, count_scene_buffer, &buffer_count);
	server->render_scene_last_buffers = buffer_count;
	server->render_scene_total_buffers += buffer_count;
	if (buffer_count > server->render_scene_max_buffers) {
		server->render_scene_max_buffers = buffer_count;
	}
	uint64_t damage_rects = pixman_region32_n_rects(&scene_output->damage_ring.current);
	server->render_scene_last_damage_rects = damage_rects;
	if (damage_rects > 0) {
		server->render_scene_damage_frames++;
		if (damage_rects > server->render_scene_max_damage_rects) {
			server->render_scene_max_damage_rects = damage_rects;
		}
	} else {
		server->render_scene_empty_damage_frames++;
	}

	server->render_frames++;
	struct wlr_scene_timer timer = {0};
	struct wlr_scene_output_state_options options = {0};
	struct wlr_scene_output_state_options *options_ptr = NULL;
	if (server->render_timer != NULL) {
		timer.render_timer = server->render_timer;
		options.timer = &timer;
		options_ptr = &options;
	}
	if (wlr_scene_output_commit(scene_output, options_ptr)) {
		server->render_scene_commits++;
	} else {
		server->render_scene_commit_failures++;
	}
	if (server->render_timer != NULL) {
		int64_t duration = wlr_scene_timer_get_duration_ns(&timer);
		if (duration >= 0) {
			server->render_scene_last_duration_ns = (uint64_t)duration;
			server->render_scene_total_duration_ns += (uint64_t)duration;
			server->render_scene_timer_samples++;
		}
		wlr_scene_timer_finish(&timer);
	}

	struct timespec now;
	clock_gettime(CLOCK_MONOTONIC, &now);
	wlr_scene_output_send_frame_done(scene_output, &now);
}

static void output_damage(struct wl_listener *listener, void *data) {
	struct shale_output *output = wl_container_of(listener, output, damage);
	(void)data;
	output->server->render_output_damage_events++;
}

static void output_needs_frame(struct wl_listener *listener, void *data) {
	struct shale_output *output = wl_container_of(listener, output, needs_frame);
	(void)data;
	output->server->render_output_needs_frame_events++;
}

static void output_request_state(struct wl_listener *listener, void *data) {
	struct shale_output *output = wl_container_of(listener, output, request_state);
	const struct wlr_output_event_request_state *event = data;
	wlr_output_commit_state(output->wlr_output, event->state);
	shale_output_update_monitor_rect(output->server, output);
}

static void output_destroy(struct wl_listener *listener, void *data) {
	struct shale_output *output = wl_container_of(listener, output, destroy);

	if (output->monitor != NULL && output->monitor->output == output) {
		shale_monitor_unbind_output(output->server, output->monitor);
		output->monitor = NULL;
	}
	wl_list_remove(&output->frame.link);
	wl_list_remove(&output->damage.link);
	wl_list_remove(&output->needs_frame.link);
	wl_list_remove(&output->request_state.link);
	wl_list_remove(&output->destroy.link);
	wl_list_remove(&output->link);
	shale_output_management_update(output->server);
	free(output);
}

static void server_new_output(struct wl_listener *listener, void *data) {
	struct shale_server *server = wl_container_of(listener, server, new_output);
	struct wlr_output *wlr_output = data;

	wlr_output_init_render(wlr_output, server->allocator, server->renderer);

	struct wlr_output_state state;
	wlr_output_state_init(&state);
	wlr_output_state_set_enabled(&state, true);

	struct wlr_output_mode *mode = wlr_output_preferred_mode(wlr_output);
	if (mode != NULL) {
		wlr_output_state_set_mode(&state, mode);
	}

	wlr_output_commit_state(wlr_output, &state);
	wlr_output_state_finish(&state);

	struct shale_output *output = calloc(1, sizeof(*output));
	output->wlr_output = wlr_output;
	output->server = server;

	output->frame.notify = output_frame;
	wl_signal_add(&wlr_output->events.frame, &output->frame);

	output->damage.notify = output_damage;
	wl_signal_add(&wlr_output->events.damage, &output->damage);

	output->needs_frame.notify = output_needs_frame;
	wl_signal_add(&wlr_output->events.needs_frame, &output->needs_frame);

	output->request_state.notify = output_request_state;
	wl_signal_add(&wlr_output->events.request_state, &output->request_state);

	output->destroy.notify = output_destroy;
	wl_signal_add(&wlr_output->events.destroy, &output->destroy);

	wl_list_insert(&server->outputs, &output->link);

	struct wlr_output_layout_output *l_output =
		wlr_output_layout_add_auto(server->output_layout, wlr_output);
	struct wlr_scene_output *scene_output =
		wlr_scene_output_create(server->scene, wlr_output);
	wlr_scene_output_layout_add_output(server->scene_layout, l_output, scene_output);

	struct wlr_box rect;
	wlr_output_layout_get_box(server->output_layout, wlr_output, &rect);
	shale_monitor_bind_output(server, output, wlr_output->name, rect);
	shale_tree_relayout_monitor(server, output->monitor);
}

void shale_output_init(struct shale_server *server) {
	wl_list_init(&server->outputs);
	server->new_output.notify = server_new_output;
	wl_signal_add(&server->backend->events.new_output, &server->new_output);
}
