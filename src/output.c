#include <stdlib.h>
#include <time.h>
#include <wlr/backend.h>
#include <wlr/render/allocator.h>
#include <wlr/render/wlr_renderer.h>
#include <wlr/types/wlr_output.h>
#include <wlr/types/wlr_output_layout.h>
#include <wlr/util/log.h>

#include "shale.h"

void shale_output_update_monitor_rect(struct shale_server *server, struct shale_output *output) {
	if (output == NULL || output->monitor == NULL) {
		return;
	}
	wlr_output_layout_get_box(server->output_layout, output->wlr_output, &output->monitor->rectangle);
	output->monitor->usable_rectangle = output->monitor->rectangle;
	shale_layer_configure_all(server);
	shale_tree_relayout_monitor(server, output->monitor);
	shale_output_management_update(server);
}

static void output_frame(struct wl_listener *listener, void *data) {
	struct shale_output *output = wl_container_of(listener, output, frame);
	(void)data;
	if (output->scene_output == NULL) {
		return;
	}
	output->server->render_frames++;
	bool animation_active = shale_animation_tick(output->server);
	if (wlr_scene_output_commit(output->scene_output, NULL)) {
		output->server->render_scene_commits++;
		struct timespec now;
		clock_gettime(CLOCK_MONOTONIC, &now);
		wlr_scene_output_send_frame_done(output->scene_output, &now);
		if (animation_active) {
			wlr_output_schedule_frame(output->wlr_output);
		}
	} else {
		output->server->render_scene_commit_failures++;
	}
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
	if (output->scene_output != NULL) {
		wlr_scene_output_destroy(output->scene_output);
	}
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
	output->scene_output = wlr_scene_output_create(server->scene, wlr_output);
	wlr_scene_output_layout_add_output(server->scene_layout, l_output,
		output->scene_output);

	struct wlr_box rect;
	wlr_output_layout_get_box(server->output_layout, wlr_output, &rect);
	shale_monitor_bind_output(server, output, wlr_output->name, rect);
	shale_layer_configure_all(server);
	shale_tree_relayout_monitor(server, output->monitor);
}

void shale_output_init(struct shale_server *server) {
	wl_list_init(&server->outputs);
	server->new_output.notify = server_new_output;
	wl_signal_add(&server->backend->events.new_output, &server->new_output);
}
