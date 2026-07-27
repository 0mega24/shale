#include <stdlib.h>
#include <time.h>
#include <wlr/backend.h>
#include <wlr/render/allocator.h>
#include <wlr/render/wlr_renderer.h>
#include <wlr/types/wlr_output.h>
#include <wlr/types/wlr_output_layout.h>
#include <wlr/util/log.h>

#include "shale.h"

/* Matches shale_monitor_identity_string()'s (src/monitor.c) fallback rules
 * so monitor_connect/monitor_disconnect report the same "MAKE:MODEL:SERIAL"
 * shape as query -M --json's identity object and the identity selector form
 * (docs/ipc.md §11). Kept as its own wlr_output-based helper rather than
 * calling shale_monitor_identity_string() directly because disconnect fires
 * with the shale_monitor already unbound in some paths -- see
 * shale_monitor_unbind_output() -- while wlr_output is always still valid
 * here. */
static void build_monitor_identity(struct wlr_output *wlr_output, char *out, size_t outlen) {
	const char *connector = wlr_output->name != NULL ? wlr_output->name : "";
	const char *make = wlr_output->make != NULL ? wlr_output->make : "unknown";
	const char *model = wlr_output->model != NULL ? wlr_output->model : "unknown";
	const char *serial = wlr_output->serial != NULL ? wlr_output->serial : connector;
	snprintf(out, outlen, "%s:%s:%s", make, model, serial);
}

static void emit_monitor_hotplug(struct shale_server *server, enum shale_event_type type,
		uint32_t monitor_id, struct wlr_output *wlr_output) {
	struct shale_event e = {0};
	e.type = type;
	e.monitor_id = monitor_id;
	build_monitor_identity(wlr_output, e.str_val, sizeof(e.str_val));
	shale_ipc_emit(server, &e);
}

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
	/*
	 * wlr_output_layout ties the wl_output global's lifecycle to
	 * output->width/height at each commit (destroyed whenever a commit
	 * reports a non-positive size, e.g. during an early/async DRM modeset
	 * race before the real mode lands, and only ever recreated by a
	 * later commit -- found via a real DRM-backend manual smoke test:
	 * grim/any real wl_output client saw zero wl_output globals for the
	 * whole session even though the compositor was rendering real frames
	 * with a valid, correctly-sized output the entire time). Re-assert it
	 * every frame once we're actually compositing: cheap (a single NULL
	 * check when it already exists) and guarantees it exists whenever
	 * output->width/height are valid, regardless of the exact commit
	 * that raced it away.
	 */
	if (output->wlr_output->width > 0 && output->wlr_output->height > 0) {
		wlr_output_create_global(output->wlr_output, output->server->wl_display);
	}
	shale_easymotion_ensure_on_top(output->server);
	bool animation_active = shale_animation_tick(output->server);
	if (wlr_scene_output_commit(output->scene_output, NULL)) {
		struct timespec now;
		clock_gettime(CLOCK_MONOTONIC, &now);
		wlr_scene_output_send_frame_done(output->scene_output, &now);
		if (animation_active) {
			wlr_output_schedule_frame(output->wlr_output);
		}
	}
}

static void output_request_state(struct wl_listener *listener, void *data) {
	struct shale_output *output = wl_container_of(listener, output, request_state);
	const struct wlr_output_event_request_state *event = data;
	wlr_output_commit_state(output->wlr_output, event->state);
	shale_output_update_monitor_rect(output->server, output);
}

static void output_destroy(struct wl_listener *listener, void *data) {
	struct shale_output *output = wl_container_of(listener, output, destroy);
	(void)data;

	if (output->monitor != NULL && output->monitor->output == output) {
		uint32_t monitor_id = output->monitor->id;
		emit_monitor_hotplug(output->server, EVENT_MONITOR_DISCONNECT, monitor_id,
			output->wlr_output);
		shale_monitor_unbind_output(output->server, output->monitor);
		output->monitor = NULL;
	}
	wl_list_remove(&output->frame.link);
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
	if (output->monitor != NULL) {
		emit_monitor_hotplug(server, EVENT_MONITOR_CONNECT, output->monitor->id, wlr_output);
	}
}

void shale_output_init(struct shale_server *server) {
	wl_list_init(&server->outputs);
	server->new_output.notify = server_new_output;
	wl_signal_add(&server->backend->events.new_output, &server->new_output);
}
