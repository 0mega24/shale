#include <stdlib.h>
#include <time.h>
#include <wlr/backend.h>
#include <wlr/render/allocator.h>
#include <wlr/render/wlr_renderer.h>
#include <wlr/types/wlr_output.h>
#include <wlr/types/wlr_output_layout.h>
#include <wlr/util/log.h>
#include <scenefx/types/wlr_scene.h>

#include "shale.h"

/* Matches shale_monitor_identity_string()'s (src/monitor.c) fallback rules
 * so monitor_connect/monitor_disconnect report the same "MAKE:MODEL:SERIAL"
 * shape as query -M --json's identity object and the identity selector form
 * (docs/ipc.md §11). Kept as its own wlr_output-based helper rather than
 * calling shale_monitor_identity_string() directly because disconnect fires
 * with the shale_monitor already unbound in some paths -- see
 * shale_monitor_unbind_output() -- while wlr_output is always still valid
 * here. */
static void build_monitor_identity(struct wlr_output *wlr_output, char *out,
				   size_t outlen) {
	const char *connector =
	    wlr_output->name != NULL ? wlr_output->name : "";
	const char *make =
	    wlr_output->make != NULL ? wlr_output->make : "unknown";
	const char *model =
	    wlr_output->model != NULL ? wlr_output->model : "unknown";
	const char *serial =
	    wlr_output->serial != NULL ? wlr_output->serial : connector;
	snprintf(out, outlen, "%s:%s:%s", make, model, serial);
}

static void emit_monitor_hotplug(struct shale_server *server,
				 enum shale_event_type type,
				 uint32_t monitor_id,
				 struct wlr_output *wlr_output) {
	struct shale_event e = {0};
	e.type = type;
	e.monitor_id = monitor_id;
	build_monitor_identity(wlr_output, e.str_val, sizeof(e.str_val));
	shale_ipc_emit(server, &e);
}

static void output_update_optimized_blur_node(struct shale_output *output) {
	if (output == NULL || output->server == NULL ||
	    output->wlr_output == NULL || output->optimized_blur == NULL) {
		return;
	}
	struct wlr_box box = {0};
	wlr_output_layout_get_box(output->server->output_layout,
				  output->wlr_output, &box);
	if (box.width <= 0 || box.height <= 0) {
		wlr_scene_node_set_enabled(&output->optimized_blur->node,
					   false);
		return;
	}
	bool was_enabled = output->optimized_blur->node.enabled;
	wlr_scene_node_set_enabled(&output->optimized_blur->node, true);
	wlr_scene_node_set_position(&output->optimized_blur->node, box.x,
				    box.y);
	wlr_scene_optimized_blur_set_size(output->optimized_blur, box.width,
					  box.height);
	if (!was_enabled) {
		wlr_scene_optimized_blur_mark_dirty(output->optimized_blur);
	}
}

/* Called whenever the background/wallpaper layer-surface commits new
 * content (initial map and any later frame): the cached optimized_blur
 * backdrop must be recaptured, since it otherwise keeps sampling whatever
 * was on screen the moment it was last enabled -- previously that meant it
 * cached a blur of nothing (black) if it was ever enabled before the
 * wallpaper painted its first frame. */
void shale_output_mark_optimized_blur_dirty(struct shale_output *output) {
	if (output == NULL || output->optimized_blur == NULL) {
		return;
	}
	wlr_scene_optimized_blur_mark_dirty(output->optimized_blur);
}

/* For scene changes that don't go through shale_toplevel_map()/
 * layer_surface_map()'s own frame scheduling -- e.g. an XWayland
 * override-redirect surface (unpatched rofi, dmenu, scrot -s/maim selection
 * overlays) just flips its scene node enabled directly. That damages the
 * scene, but on a fully idle desktop nothing else is scheduled to pick the
 * damage up (see the needs_frame listener above for the general chicken-
 * and-egg problem), so the surface would stay invisible until something
 * unrelated happened to wake the render loop. */
void shale_output_schedule_all_frames(struct shale_server *server) {
	if (server == NULL) {
		return;
	}
	struct shale_output *output;
	wl_list_for_each(output, &server->outputs, link) {
		wlr_output_schedule_frame(output->wlr_output);
	}
}

void shale_output_restack_optimized_blur(struct shale_server *server) {
	if (server == NULL || server->outputs.next == NULL) {
		return;
	}
	struct shale_output *output;
	wl_list_for_each(output, &server->outputs, link) {
		if (output->optimized_blur != NULL) {
			output_update_optimized_blur_node(output);
			wlr_scene_node_raise_to_top(
			    &output->optimized_blur->node);
		}
	}
}

void shale_output_update_monitor_rect(struct shale_server *server,
				      struct shale_output *output) {
	if (output == NULL || output->monitor == NULL) {
		return;
	}
	wlr_output_layout_get_box(server->output_layout, output->wlr_output,
				  &output->monitor->rectangle);
	output->monitor->usable_rectangle = output->monitor->rectangle;
	output_update_optimized_blur_node(output);
	shale_layer_configure_all(server);
	shale_tree_relayout_monitor(server, output->monitor);
	shale_output_management_update(server);
}

static uint64_t timespec_to_ns(struct timespec *ts) {
	return (uint64_t)ts->tv_sec * 1000000000ull + (uint64_t)ts->tv_nsec;
}

/* Perf window logged roughly every 5s of wall time -- long enough that the
 * log doesn't spam under normal use, short enough to catch a regression
 * within a single manual "open some windows, toggle blur" test pass. */
#define SHALE_PERF_LOG_INTERVAL_NS (5000000000ull)

static void perf_record_commit(struct shale_server *server,
			       uint64_t commit_ns) {
	struct timespec now;
	clock_gettime(CLOCK_MONOTONIC, &now);
	uint64_t now_ns = timespec_to_ns(&now);
	if (server->perf.start_ns == 0) {
		server->perf.start_ns = now_ns;
		server->perf.window_start_ns = now_ns;
	}
	server->perf.frames++;
	server->perf.commit_ns_total += commit_ns;
	if (commit_ns > server->perf.commit_ns_max) {
		server->perf.commit_ns_max = commit_ns;
	}
	server->perf.window_frames++;
	server->perf.window_commit_ns_total += commit_ns;
	if (commit_ns > server->perf.window_commit_ns_max) {
		server->perf.window_commit_ns_max = commit_ns;
	}

	uint64_t window_elapsed = now_ns - server->perf.window_start_ns;
	if (window_elapsed >= SHALE_PERF_LOG_INTERVAL_NS &&
	    server->perf.window_frames > 0) {
		double avg_us = (double)server->perf.window_commit_ns_total /
				(double)server->perf.window_frames / 1e3;
		double max_us = (double)server->perf.window_commit_ns_max / 1e3;
		double fps = (double)server->perf.window_frames /
			     ((double)window_elapsed / 1e9);
		shale_log_info("perf: %.1f fps, commit avg=%.1fus max=%.1fus "
			       "over %llu frames",
			       fps, avg_us, max_us,
			       (unsigned long long)server->perf.window_frames);
		server->perf.window_start_ns = now_ns;
		server->perf.window_frames = 0;
		server->perf.window_commit_ns_total = 0;
		server->perf.window_commit_ns_max = 0;
	}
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
		wlr_output_create_global(output->wlr_output,
					 output->server->wl_display);
	}
	output_update_optimized_blur_node(output);
	shale_easymotion_ensure_on_top(output->server);
	bool animation_active = shale_animation_tick(output->server);
	shale_animation_defer_watchdog(output->server, animation_active);
	struct timespec commit_start;
	clock_gettime(CLOCK_MONOTONIC, &commit_start);
	bool committed = wlr_scene_output_commit(output->scene_output, NULL);
	struct timespec commit_end;
	clock_gettime(CLOCK_MONOTONIC, &commit_end);
	perf_record_commit(output->server, timespec_to_ns(&commit_end) -
					       timespec_to_ns(&commit_start));
	if (committed) {
		struct timespec now;
		clock_gettime(CLOCK_MONOTONIC, &now);
		wlr_scene_output_send_frame_done(output->scene_output, &now);
		if (animation_active) {
			wlr_output_schedule_frame(output->wlr_output);
		}
	}
}

/* wlr_output "needs_frame" fires when something wants a frame rendered
 * (e.g. a screencopy client like grim calling wlr_output_update_needs_frame,
 * or wlr_scene wanting to re-establish a new buffer's primary_output)
 * without itself scheduling one. Without this listener, that request only
 * gets serviced if some *other* already-scheduled frame happens to still be
 * in flight -- on a fully idle desktop (no animation, no already-mapped
 * window driving its own frame_callback loop) nothing was scheduled, so the
 * request would sit forever and the client (grim, a new layer-shell surface
 * like a launcher) would hang waiting for a frame that never comes. */
static void output_handle_needs_frame(struct wl_listener *listener,
				      void *data) {
	struct shale_output *output =
	    wl_container_of(listener, output, needs_frame);
	(void)data;
	/* scenefx's own wlr_scene_output_create() already installs an
	 * equivalent needs_frame -> wlr_output_schedule_frame listener
	 * (scene_output_handle_needs_frame in subprojects/scenefx/types/scene/
	 * wlr_scene.c), registered after this one on the same signal, so this
	 * call is redundant in the common case -- kept as a second line of
	 * defense and logged at DEBUG so a stuck screencopy/layer-shell client
	 * (docs/perf-plan-2026-07-29.md Open Item 1) shows whether needs_frame
	 * fired at all, which narrows the bug to either "never fired" (this
	 * line missing from the log) or "fired but the scene never produced a
	 * WLR_OUTPUT_STATE_BUFFER commit" (this line present, client still
	 * stuck -- look at wlr_scene_output_build_state()/direct scanout
	 * instead). */
	shale_log_debug("output %s: needs_frame fired, scheduling",
			output->wlr_output->name);
	wlr_output_schedule_frame(output->wlr_output);
}

static void output_request_state(struct wl_listener *listener, void *data) {
	struct shale_output *output =
	    wl_container_of(listener, output, request_state);
	const struct wlr_output_event_request_state *event = data;
	wlr_output_commit_state(output->wlr_output, event->state);
	shale_output_update_monitor_rect(output->server, output);
}

static void output_destroy(struct wl_listener *listener, void *data) {
	struct shale_output *output =
	    wl_container_of(listener, output, destroy);
	(void)data;

	if (output->monitor != NULL && output->monitor->output == output) {
		uint32_t monitor_id = output->monitor->id;
		emit_monitor_hotplug(output->server, EVENT_MONITOR_DISCONNECT,
				     monitor_id, output->wlr_output);
		shale_monitor_unbind_output(output->server, output->monitor);
		output->monitor = NULL;
	}
	wl_list_remove(&output->frame.link);
	wl_list_remove(&output->request_state.link);
	wl_list_remove(&output->needs_frame.link);
	wl_list_remove(&output->destroy.link);
	if (output->scene_output != NULL) {
		wlr_scene_output_destroy(output->scene_output);
	}
	if (output->optimized_blur != NULL) {
		wlr_scene_node_destroy(&output->optimized_blur->node);
		output->optimized_blur = NULL;
	}
	wl_list_remove(&output->link);
	shale_output_management_update(output->server);
	free(output);
}

static void server_new_output(struct wl_listener *listener, void *data) {
	struct shale_server *server =
	    wl_container_of(listener, server, new_output);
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

	struct shale_output *output = shale_xcalloc(1, sizeof(*output));
	output->wlr_output = wlr_output;
	output->server = server;

	output->frame.notify = output_frame;
	wl_signal_add(&wlr_output->events.frame, &output->frame);

	output->request_state.notify = output_request_state;
	wl_signal_add(&wlr_output->events.request_state,
		      &output->request_state);

	output->needs_frame.notify = output_handle_needs_frame;
	wl_signal_add(&wlr_output->events.needs_frame, &output->needs_frame);

	output->destroy.notify = output_destroy;
	wl_signal_add(&wlr_output->events.destroy, &output->destroy);

	wl_list_insert(&server->outputs, &output->link);

	struct wlr_output_layout_output *l_output =
	    wlr_output_layout_add_auto(server->output_layout, wlr_output);
	output->scene_output =
	    wlr_scene_output_create(server->scene, wlr_output);
	wlr_scene_output_layout_add_output(server->scene_layout, l_output,
					   output->scene_output);
	output->optimized_blur =
	    wlr_scene_optimized_blur_create(&server->scene->tree, 1, 1);
	if (output->optimized_blur != NULL) {
		output_update_optimized_blur_node(output);
		wlr_scene_node_lower_to_bottom(&output->optimized_blur->node);
	}

	struct wlr_box rect;
	wlr_output_layout_get_box(server->output_layout, wlr_output, &rect);
	shale_monitor_bind_output(server, output, wlr_output->name, rect);
	shale_monitor_profile_apply(server, output->monitor);
	shale_layer_configure_all(server);
	shale_tree_relayout_monitor(server, output->monitor);
	if (output->monitor != NULL) {
		emit_monitor_hotplug(server, EVENT_MONITOR_CONNECT,
				     output->monitor->id, wlr_output);
	}
}

void shale_output_init(struct shale_server *server) {
	wl_list_init(&server->outputs);
	server->new_output.notify = server_new_output;
	wl_signal_add(&server->backend->events.new_output, &server->new_output);
}

/* Same class of bug as shale_input_finish(): wlr_backend_finish() asserts
 * backend->events.new_output's listener list is empty and never removes
 * listeners itself. */
void shale_output_finish(struct shale_server *server) {
	wl_list_remove(&server->new_output.link);
}
