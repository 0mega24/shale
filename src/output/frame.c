// SPDX-License-Identifier: BSD-2-Clause
/* The frames of a monitor: the steps of one, its commit, and a new try after a refused one. */
#include <time.h>
#include <wlr/backend/drm.h>
#include <wlr/backend/session.h>
#include <wlr/render/swapchain.h>
#include <wlr/types/wlr_output.h>
#include <wlr/types/wlr_tearing_control_v1.h>

#include "shale.h"

void shale_output_schedule_all_frames(struct shale_server *server) {
	if (server == NULL) {
		return;
	}
	struct shale_output *output;
	wl_list_for_each(output, &server->outputs, link) {
		output->mirror_stale = true;
		wlr_output_schedule_frame(output->wlr_output);
	}
}

static uint64_t timespec_to_ns(struct timespec *ts) {
	return (uint64_t)ts->tv_sec * 1000000000ull + (uint64_t)ts->tv_nsec;
}

#define SHALE_PERF_LOG_INTERVAL_NS (5000000000ull)

struct commit_sample {
	uint64_t commit_ns;
	int render_locks;
};

static void perf_record_commit(struct shale_server *server, struct commit_sample sample) {
	uint64_t commit_ns = sample.commit_ns;
	int render_locks = sample.render_locks;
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
	if (window_elapsed >= SHALE_PERF_LOG_INTERVAL_NS && server->perf.window_frames > 0) {
		double avg_us = (double)server->perf.window_commit_ns_total /
				(double)server->perf.window_frames / 1e3;
		double max_us = (double)server->perf.window_commit_ns_max / 1e3;
		double fps = (double)server->perf.window_frames / ((double)window_elapsed / 1e9);
		shale_log_debug("perf: %.1f fps, commit avg=%.1fus max=%.1fus "
				"over %llu frames, render_locks=%d",
				fps, avg_us, max_us, (unsigned long long)server->perf.window_frames,
				render_locks);
		server->perf.window_start_ns = now_ns;
		server->perf.window_frames = 0;
		server->perf.window_commit_ns_total = 0;
		server->perf.window_commit_ns_max = 0;
	}
}

static bool wants_tearing(struct shale_output *output) {
	struct shale_server *s = output->server;
	shale_id subspace = shale_monitor_subspace(output->server, output->monitor);
	if (!s->tearing_manager || !subspace || shale_input_is_modal(s) ||
	    s->cursor_mode != SHALE_CURSOR_PASSTHROUGH ||
	    !shale_config_get_bool_for_subspace(s, subspace, "render.allow_tearing", false)) {
		return false;
	}
	struct shale_toplevel *toplevel;
	wl_list_for_each(toplevel, &s->capture_toplevels, capture_link) {
		if (!shale_toplevel_is_fullscreen(toplevel) ||
		    shale_toplevel_place(toplevel) != subspace) {
			continue;
		}
		struct wlr_surface *surface = shale_toplevel_surface(toplevel);
		if (surface && surface->mapped &&
		    wlr_tearing_control_manager_v1_surface_hint_from_surface(s->tearing_manager,
									     surface) ==
			WP_TEARING_CONTROL_V1_PRESENTATION_HINT_ASYNC) {
			return true;
		}
	}
	return false;
}

static bool commit_scene(struct shale_output *output) {
	if (output->last_pass) {
		return shale_last_pass_commit(output);
	}
	bool tears = wants_tearing(output) && wlr_backend_is_drm(output->wlr_output->backend);
	if (!tears && !shale_vrr_update(output)) {
		return wlr_scene_output_commit(output->scene_output, NULL);
	}
	if (!wlr_scene_output_needs_frame(output->scene_output)) {
		return true;
	}
	struct wlr_output_state state;
	wlr_output_state_init(&state);
	bool ok = wlr_scene_output_build_state(output->scene_output, &state, NULL);
	if (ok) {
		state.tearing_page_flip = tears;
		if (tears && !wlr_output_test_state(output->wlr_output, &state)) {
			state.tearing_page_flip = false;
		}
		ok = shale_vrr_commit(output, &state);
		if (!ok && state.tearing_page_flip) {
			state.tearing_page_flip = false;
			ok = shale_vrr_commit(output, &state);
		}
	}
	wlr_output_state_finish(&state);
	return ok;
}

static uint64_t region_area(const pixman_region32_t *region) {
	int count;
	const pixman_box32_t *rects = pixman_region32_rectangles(region, &count);
	uint64_t area = 0;
	for (int i = 0; i < count; i++) {
		area +=
		    (uint64_t)(rects[i].x2 - rects[i].x1) * (uint64_t)(rects[i].y2 - rects[i].y1);
	}
	return area;
}

static void output_frame(struct wl_listener *listener, void *data) {
	struct shale_output *output = wl_container_of(listener, output, frame);
	(void)data;
	if ((output->scene_output == NULL && output->mirror_source == NULL) ||
	    output->retry_waits) {
		return;
	}
	if (output->server->session != NULL && !output->server->session->active) {
		return;
	}
	if (output->wlr_output->width > 0 && output->wlr_output->height > 0 &&
	    output->mirror_source == NULL) {
		wlr_output_create_global(output->wlr_output, output->server->wl_display);
	}
	bool animation_active = shale_animation_tick(output->server);
	bool fades = shale_idle_tick(output->server, shale_now_msec());
	fades |= shale_output_power_tick(output, shale_now_msec());
	if (!output->wlr_output->enabled) {
		return;
	}
	shale_animation_defer_watchdog(output->server, animation_active || fades);
	shale_border_turn_start(output->server);
	if (output->mirror_source != NULL) {
		shale_mirror_render(output);
		return;
	}
	struct timespec commit_start;
	clock_gettime(CLOCK_MONOTONIC, &commit_start);
	bool lock_attempt = output->server->session_locked && !output->lock_presented &&
			    !output->lock_frame_pending;
	if (lock_attempt) {
		output->lock_frame_pending = true;
		output->lock_commit_seq = output->wlr_output->commit_seq + 1;
	}
	shale_fx_blur_prepare_output(output);
	bool needs_render = wlr_scene_output_needs_frame(output->scene_output);
	pixman_region32_t drawn;
	pixman_region32_init(&drawn);
	if (needs_render) {
		/* A buffer that is new in the scene always has damage. */
		shale_syncobj_track_scene(output->server);
		fx_scene_output_widen_damage(output->scene_output);
		pixman_region32_copy(&drawn,
				     &output->scene_output->WLR_PRIVATE.pending_commit_damage);
	}
	shale_session_lock_leave_out_windows(output->server, true);
	bool committed = commit_scene(output);
	shale_session_lock_leave_out_windows(output->server, false);
	if (committed && needs_render) {
		shale_context_keep(output->server);
		output->frames_rendered++;
		output->server->perf.frames_rendered++;
		fx_scene_output_add_drawn(output->scene_output, &drawn);
		output->server->perf.damage_px += region_area(&drawn);
	}
	pixman_region32_fini(&drawn);
	if (!committed && lock_attempt) {
		output->lock_frame_pending = false;
	}
	struct timespec commit_end;
	clock_gettime(CLOCK_MONOTONIC, &commit_end);
	perf_record_commit(
	    output->server,
	    (struct commit_sample){timespec_to_ns(&commit_end) - timespec_to_ns(&commit_start),
				   output->wlr_output->attach_render_locks});
	if (committed) {
		shale_output_commit_succeeded(output);
		if (output->power_off_pending && !output->power_animation.active) {
			output->power_black_committed = true;
		}
		shale_pacing_latched(output->server, output->wlr_output);
		struct timespec now;
		clock_gettime(CLOCK_MONOTONIC, &now);
		wlr_scene_output_send_frame_done(output->scene_output, &now);
		shale_overview_send_frame_done(output);
		shale_capture_answer_waiting(output->server);
		if (fades) {
			wlr_output_schedule_frame(output->wlr_output);
		}
		return;
	}

	shale_output_retry_frame(output);
}

void shale_output_redraw(struct shale_output *output) {
	struct shale_server *server = output->server;
	struct wlr_box box;
	wlr_output_layout_get_box(server->output_layout, output->wlr_output, &box);
	struct wlr_scene_rect *rect = wlr_scene_rect_create(&server->scene->tree, box.width,
							    box.height, (float[4]){0, 0, 0, 0});
	if (rect != NULL) {
		wlr_scene_node_set_position(&rect->node, box.x, box.y);
		wlr_scene_node_destroy(&rect->node);
	}
}

bool shale_output_match_swapchain(struct wlr_output *output, struct wlr_swapchain **chain,
				  int width, int height, const struct wlr_drm_format *format) {
	if (format == NULL && output->swapchain != NULL) {
		format = &output->swapchain->format;
	}
	if (*chain != NULL && (*chain)->width == width && (*chain)->height == height &&
	    (format == NULL || (*chain)->format.format == format->format)) {
		return true;
	}
	wlr_swapchain_destroy(*chain);
	*chain =
	    format != NULL ? wlr_swapchain_create(output->allocator, width, height, format) : NULL;
	return *chain != NULL;
}

static uint64_t frame_ns(const struct shale_output *output) {
	int32_t mhz = output->wlr_output->refresh;
	return 1000000000000ull / (uint64_t)(mhz > 0 ? mhz : 60000);
}

/* A refused frame had to show at the refresh after now. handle_present looks when one does. */
static void count_refused(struct shale_output *output) {
	output->commits_refused++;
	if (output->refused_due_ns != 0) {
		return;
	}
	struct timespec now;
	clock_gettime(CLOCK_MONOTONIC, &now);
	uint64_t flip = timespec_to_ns(&output->last_flip), step = frame_ns(output);
	output->refused_due_ns = flip + ((timespec_to_ns(&now) - flip) / step + 1) * step;
}

static int retry_timer_cb(void *data) {
	struct shale_output *output = data;
	output->retry_waits = false;
	if (output->server->session == NULL || output->server->session->active) {
		wlr_output_schedule_frame(output->wlr_output);
	}
	return 0;
}

void shale_output_retry_frame(struct shale_output *output) {
	/* A rejected commit needs an explicit retry to keep the frame loop
	 * alive, but an immediate one spins when the failure persists (e.g.
	 * DRM master lost after a VT switch). Back off 16ms .. 1s and log
	 * only at powers of two. The first retry comes at once and is no error: the kernel can be
	 * busy for a moment after a flip (docs/known-issues.md). */
	uint32_t n = ++output->commit_failures;
	count_refused(output);
	if (n > 1 && (n & (n - 1)) == 0) {
		shale_log_error("monitor %s: commit failed %u times, retrying (render_locks=%d)",
				output->wlr_output->name, n,
				output->wlr_output->attach_render_locks);
	}
	if (output->server->session != NULL && !output->server->session->active) {
		return;
	}
	if (output->retry_timer == NULL) {
		output->retry_timer = wl_event_loop_add_timer(
		    wl_display_get_event_loop(output->server->wl_display), retry_timer_cb, output);
	}
	int delay = n <= 1 ? 1 : 16 << (n < 8 ? n - 2 : 6);
	if (output->retry_timer != NULL) {
		output->retry_waits = true;
		wl_event_source_timer_update(output->retry_timer, delay > 1000 ? 1000 : delay);
	} else {
		wlr_output_schedule_frame(output->wlr_output);
	}
}

void shale_output_commit_succeeded(struct shale_output *output) {
	if (output->commit_failures == 0) {
		return;
	}
	shale_log_info("monitor %s: commits recovered after %u failure%s", output->wlr_output->name,
		       output->commit_failures, output->commit_failures == 1 ? "" : "s");
	output->commit_failures = 0;
	output->retry_waits = false;
	if (output->retry_timer != NULL) {
		wl_event_source_timer_update(output->retry_timer, 0);
	}
}

/* What the last commit has, for the log: wlroots does not say which one the kernel refused. */
static struct {
	struct shale_output *output;
	uint32_t fields;
	bool reconfigures;
} tried;

static void handle_precommit(struct wl_listener *listener, void *data) {
	const struct wlr_output_event_precommit *event = data;
	tried.output = wl_container_of(listener, tried.output, precommit);
	tried.fields = event->state->committed;
	tried.reconfigures = event->state->allow_reconfiguration;
	shale_recording_precommit(tried.output);
}

static void handle_present(struct wl_listener *listener, void *data) {
	struct shale_output *output = wl_container_of(listener, output, present);
	const struct wlr_output_event_present *event = data;
	if (event->presented) {
		output->last_flip = event->when;
		if (output->refused_due_ns != 0 &&
		    timespec_to_ns(&output->last_flip) >
			output->refused_due_ns + frame_ns(output) / 2) {
			output->refreshes_missed++;
		}
		output->refused_due_ns = 0;
	}
}

void shale_output_log_busy(void) {
	const struct shale_output *output = tried.output;
	if (output == NULL || output->commit_failures > 0) {
		return; /* the first of a row is enough */
	}
	const struct wlr_output_cursor *cursor = output->wlr_output->hardware_cursor;
	struct timespec now;
	clock_gettime(CLOCK_MONOTONIC, &now);
	uint64_t flip = (uint64_t)output->last_flip.tv_sec * 1000000 +
			(uint64_t)output->last_flip.tv_nsec / 1000;
	uint64_t now_us = (uint64_t)now.tv_sec * 1000000 + (uint64_t)now.tv_nsec / 1000;
	uint32_t fields = tried.fields;
	shale_log_info(
	    "monitor %s: the kernel is busy and refuses a commit:%s%s%s%s%s%s, state 0x%x, "
	    "pointer plane %s, last flip %.3f ms ago",
	    output->wlr_output->name, fields & WLR_OUTPUT_STATE_BUFFER ? " buffer" : "",
	    fields & WLR_OUTPUT_STATE_MODE ? " mode" : "",
	    fields & WLR_OUTPUT_STATE_ENABLED ? " power" : "",
	    fields & WLR_OUTPUT_STATE_ADAPTIVE_SYNC_ENABLED ? " vrr" : "",
	    fields & WLR_OUTPUT_STATE_COLOR_TRANSFORM ? " gamma" : "",
	    tried.reconfigures ? ", as a new configuration" : "", fields,
	    cursor != NULL && cursor->enabled && cursor->visible ? "on" : "off",
	    (double)(now_us - flip) / 1000);
}

static void handle_needs_frame(struct wl_listener *listener, void *data) {
	struct shale_output *output = wl_container_of(listener, output, needs_frame);
	(void)data;
	if (output->server->session != NULL && !output->server->session->active) {
		return;
	}
	wlr_output_schedule_frame(output->wlr_output);
}

void shale_output_frame_init(struct shale_output *output) {
	output->frame.notify = output_frame;
	wl_signal_add(&output->wlr_output->events.frame, &output->frame);

	output->needs_frame.notify = handle_needs_frame;
	wl_signal_add(&output->wlr_output->events.needs_frame, &output->needs_frame);

	output->precommit.notify = handle_precommit;
	wl_signal_add(&output->wlr_output->events.precommit, &output->precommit);
	output->present.notify = handle_present;
	wl_signal_add(&output->wlr_output->events.present, &output->present);
}

void shale_output_frame_finish(struct shale_output *output) {
	if (output->retry_timer != NULL) {
		wl_event_source_remove(output->retry_timer);
	}
	shale_recording_output_finish(output);
	wl_list_remove(&output->frame.link);
	wl_list_remove(&output->needs_frame.link);
	wl_list_remove(&output->precommit.link);
	wl_list_remove(&output->present.link);
	if (tried.output == output) {
		tried.output = NULL;
	}
}
