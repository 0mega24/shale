// SPDX-License-Identifier: BSD-2-Clause
#include <wlr/backend/drm.h>
#include <wlr/backend/headless.h>
#include <wlr/types/wlr_tearing_control_v1.h>
#include <limits.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <wlr/backend.h>
#include <wlr/backend/session.h>
#include <wlr/render/allocator.h>
#include <wlr/render/swapchain.h>
#include <wlr/render/wlr_renderer.h>
#include <wlr/types/wlr_output.h>
#include <wlr/types/wlr_output_layout.h>
#include <wlr/util/log.h>
#include <scenefx/types/wlr_scene.h>

#include "shale.h"
#include "ipc.h"

bool shale_fx_scene_init(struct shale_server *server) {
	if (server == NULL || server->scene == NULL) {
		return false;
	}
	for (int i = 0; i < SHALE_FX_LAYER_COUNT; i++) {
		server->fx_layers[i] = wlr_scene_tree_create(&server->scene->tree);
		if (server->fx_layers[i] == NULL) {
			return false;
		}
	}
	return true;
}

struct wlr_scene_tree *shale_fx_layer(struct shale_server *server, enum shale_fx_layer layer) {
	if (server == NULL || layer < 0 || layer >= SHALE_FX_LAYER_COUNT) {
		return NULL;
	}
	if (server->fx_layers[layer] != NULL) {
		return server->fx_layers[layer];
	}
	/* Small unit fixtures may construct only a bare scene.  Production
	 * startup always calls shale_fx_scene_init() before creating nodes. */
	return server->scene != NULL ? &server->scene->tree : NULL;
}

static const char *text_or(const char *text, const char *fallback) {
	return text != NULL && text[0] != '\0' ? text : fallback;
}

struct shale_monitor_identity shale_output_identity_parts(const struct wlr_output *output) {
	return (struct shale_monitor_identity){
	    .make = text_or(output->make, "unknown"),
	    .model = text_or(output->model, "unknown"),
	    .serial = text_or(output->serial, text_or(output->name, "")),
	};
}

void shale_output_identity_string(const struct wlr_output *output, char *out, size_t outlen) {
	struct shale_monitor_identity id = shale_output_identity_parts(output);
	snprintf(out, outlen, "%s:%s:%s", id.make, id.model, id.serial);
}

static void emit_monitor_hotplug(struct shale_server *server, enum shale_event_type type,
				 struct wlr_output *wlr_output, uint32_t monitor_id) {
	struct shale_event e = {0};
	e.type = type;
	e.monitor_id = monitor_id;
	shale_output_identity_string(wlr_output, e.str_val, sizeof(e.str_val));
	shale_ipc_emit(server, &e);
}

static void emit_cached_monitor_disconnect(struct shale_server *server,
					   struct shale_monitor *monitor) {
	struct shale_event e = {0};
	e.type = EVENT_MONITOR_DISCONNECT;
	e.monitor_id = monitor->id;
	shale_monitor_identity_string(monitor, e.str_val, sizeof(e.str_val));
	shale_ipc_emit(server, &e);
}

bool shale_output_transform_parse(const char *value, enum wl_output_transform *transform) {
	static const struct {
		const char *name;
		enum wl_output_transform transform;
	} values[] = {
	    {"normal", WL_OUTPUT_TRANSFORM_NORMAL},
	    {"0", WL_OUTPUT_TRANSFORM_NORMAL},
	    {"90", WL_OUTPUT_TRANSFORM_90},
	    {"180", WL_OUTPUT_TRANSFORM_180},
	    {"270", WL_OUTPUT_TRANSFORM_270},
	    {"flipped", WL_OUTPUT_TRANSFORM_FLIPPED},
	    {"flipped-90", WL_OUTPUT_TRANSFORM_FLIPPED_90},
	    {"flipped-180", WL_OUTPUT_TRANSFORM_FLIPPED_180},
	    {"flipped-270", WL_OUTPUT_TRANSFORM_FLIPPED_270},
	};
	for (size_t i = 0; i < sizeof(values) / sizeof(values[0]); i++) {
		if (strcmp(value, values[i].name) == 0) {
			*transform = values[i].transform;
			return true;
		}
	}
	return false;
}

const char *shale_output_transform_name(enum wl_output_transform transform) {
	switch (transform) {
	case WL_OUTPUT_TRANSFORM_NORMAL:
		return "normal";
	case WL_OUTPUT_TRANSFORM_90:
		return "90";
	case WL_OUTPUT_TRANSFORM_180:
		return "180";
	case WL_OUTPUT_TRANSFORM_270:
		return "270";
	case WL_OUTPUT_TRANSFORM_FLIPPED:
		return "flipped";
	case WL_OUTPUT_TRANSFORM_FLIPPED_90:
		return "flipped-90";
	case WL_OUTPUT_TRANSFORM_FLIPPED_180:
		return "flipped-180";
	case WL_OUTPUT_TRANSFORM_FLIPPED_270:
		return "flipped-270";
	}
	return "normal";
}

static bool output_matches_name(struct shale_output *output, const char *name) {
	if (output->monitor != NULL && strcmp(output->monitor->name, name) == 0) {
		return true;
	}
	if (output->wlr_output->name != NULL && strcmp(output->wlr_output->name, name) == 0) {
		return true;
	}
	char identity[SHALE_MONITOR_IDENTITY_SIZE];
	shale_output_identity_string(output->wlr_output, identity, sizeof(identity));
	return strcmp(identity, name) == 0;
}

struct shale_output *shale_output_resolve(struct shale_server *server,
					  const struct ipc_selector *sel) {
	if (sel->ref == SEL_NAME) {
		struct shale_output *output;
		wl_list_for_each(output, &server->outputs, link) {
			if (output_matches_name(output, sel->name)) {
				return output;
			}
		}
		wl_list_for_each(output, &server->outputs, link) {
			if (output->monitor == NULL && strcmp(output->name, sel->name) == 0) {
				return output;
			}
		}
		return NULL;
	}
	struct shale_monitor *monitor = ipc_selector_resolve_monitor_ptr(server, sel);
	return monitor != NULL ? monitor->output : NULL;
}

void shale_output_reconcile_session_resume(struct shale_server *server) {
	server->session_resume_idle = NULL;

	/* Recreated outputs clear session_suspended; remaining entries
	 * represent physical removals that occurred while the VT was inactive.
	 */
	struct shale_monitor *monitor = server->mon_head;
	while (monitor != NULL) {
		struct shale_monitor *next = monitor->next;
		if (monitor->session_suspended && monitor->output == NULL) {
			monitor->session_suspended = false;
			shale_events_mark(server, SHALE_EVENTS_SCREENS | SHALE_EVENTS_SECTIONS);
			shale_log_info("session resume: monitor %s did not "
				       "return; applying "
				       "disconnect policy",
				       monitor->identity);
			emit_cached_monitor_disconnect(server, monitor);
			shale_monitor_unbind_output(server, monitor);
		}
		monitor = next;
	}
	shale_output_management_update(server);
}

static void session_resume_reconcile(void *data) { shale_output_reconcile_session_resume(data); }

static void handle_session_active(struct wl_listener *listener, void *data) {
	(void)data;
	struct shale_server *server = wl_container_of(listener, server, session_active);
	if (!server->session->active) {
		if (server->session_resume_idle != NULL) {
			wl_event_source_remove(server->session_resume_idle);
			server->session_resume_idle = NULL;
		}
		shale_log_info("session inactive: preserving monitor desktop "
			       "rings for VT switch");
		return;
	}

	shale_log_info("session active: reconciling recreated DRM outputs");
	if (server->session_resume_idle == NULL) {
		server->session_resume_idle =
		    wl_event_loop_add_idle(wl_display_get_event_loop(server->wl_display),
					   session_resume_reconcile, server);
	}
}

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

/* The advertised mode for a request: the nearest rate within 0.5 Hz (a "120 Hz" mode is often
 * 119.88 or 119.999). Without a rate the preferred mode, then the highest rate. */
static struct wlr_output_mode *find_mode(struct wlr_output *output,
					 const struct shale_output_config *config) {
	struct wlr_output_mode *mode, *match = NULL;
	wl_list_for_each(mode, &output->modes, link) {
		if (mode->width != config->width || mode->height != config->height) {
			continue;
		}
		if (config->refresh_mhz > 0) {
			int off = abs(mode->refresh - config->refresh_mhz);
			if (off <= 500 &&
			    (match == NULL || off < abs(match->refresh - config->refresh_mhz))) {
				match = mode;
			}
		} else if (match == NULL || (mode->preferred && !match->preferred) ||
			   (mode->preferred == match->preferred &&
			    mode->refresh > match->refresh)) {
			match = mode;
		}
	}
	return match;
}

static void set_mode(struct wlr_output_state *state, struct wlr_output *output,
		     const struct shale_output_config *config) {
	struct wlr_output_mode *match = find_mode(output, config);
	if (match != NULL) {
		wlr_output_state_set_mode(state, match);
	} else {
		wlr_output_state_set_custom_mode(state, config->width, config->height,
						 config->refresh_mhz);
	}
}

struct shale_output *shale_output_from_wlr(struct shale_server *server,
					   const struct wlr_output *wlr_output) {
	struct shale_output *output;
	wl_list_for_each(output, &server->outputs, link) {
		if (output->wlr_output == wlr_output) {
			return output;
		}
	}
	return NULL;
}

/* Also while it is dark, by idle or by a power client: then it keeps its monitor and its windows.
 */
bool shale_output_in_use(const struct shale_output *output) {
	return output->wlr_output->enabled || output->monitor != NULL ||
	       output->mirror_source != NULL;
}

static bool commit_enabled(struct shale_output *output, bool enabled, bool with_mode) {
	struct wlr_output_state state;
	wlr_output_state_init(&state);
	wlr_output_state_set_enabled(&state, enabled);
	if (with_mode) {
		set_mode(&state, output->wlr_output,
			 &(struct shale_output_config){.width = output->wake_width,
						       .height = output->wake_height,
						       .refresh_mhz = output->wake_refresh_mhz});
		if (output->wlr_output->adaptive_sync_supported && shale_vrr_is_active(output)) {
			/* The mode could fail with it. The next frame gets it back. */
			wlr_output_state_set_adaptive_sync_enabled(&state, false);
		}
	}
	bool ok = wlr_output_commit_state(output->wlr_output, &state);
	wlr_output_state_finish(&state);
	return ok;
}

/* With the mode that it was given while it was dark. If the screen refuses that, with the old one.
 */
static bool wake(struct shale_output *output) {
	bool with_mode = output->wake_width > 0;
	bool ok = commit_enabled(output, true, with_mode);
	if (!ok && with_mode) {
		shale_log_error("mode %dx%d rejected for %s", output->wake_width,
				output->wake_height, output->wlr_output->name);
		ok = commit_enabled(output, true, false);
	}
	output->wake_width = 0;
	if (ok && with_mode) {
		/* The layout follows a new size by itself; a new refresh rate alone is no change to
		 * it. */
		shale_output_management_update(output->server);
	}
	return ok;
}

static bool commit_power(struct shale_output *output, bool enabled) {
	bool ok = enabled ? wake(output) : commit_enabled(output, false, false);
	if (!ok) {
		shale_log_error("output power change rejected for %s", output->wlr_output->name);
	} else if (enabled) {
		shale_session_lock_output_update(output);
	}
	shale_capture_answer_waiting(output->server);
	shale_protocols_update_idle(output->server);
	return ok;
}

bool shale_output_power_tick(struct shale_output *output, uint32_t now) {
	if (output->power_overlay == NULL) {
		return false;
	}
	/* The previous frame reached black. Switch off only on the following
	 * frame, so the black scene has been committed before disabling. */
	if (output->power_off_pending && output->power_black_committed) {
		output->power_off_pending = false;
		if (!commit_power(output, false)) {
			shale_output_set_power(output, true);
			return output->power_animation.active;
		}
		return output->power_animation.active;
	}
	float color[4] = {0, 0, 0,
			  (float)shale_animation_opacity_at(&output->power_animation, now)};
	struct wlr_box box;
	wlr_output_layout_get_box(output->server->output_layout, output->wlr_output, &box);
	wlr_scene_node_set_position(&output->power_overlay->node, box.x, box.y);
	wlr_scene_rect_set_size(output->power_overlay, box.width, box.height);
	wlr_scene_rect_set_color(output->power_overlay, color);
	/* Black may cover lock surfaces, but never reveals content below them.
	 */
	wlr_scene_node_raise_to_top(&output->power_overlay->node);
	if (!output->power_animation.active && output->power_animation.opacity_to == 0.0) {
		wlr_scene_node_destroy(&output->power_overlay->node);
		output->power_overlay = NULL;
	}
	return output->power_animation.active || output->power_off_pending;
}

/* The output is disabled: no input wakes it, and it is not black when it is enabled again. */
void shale_output_forget_power(struct shale_output *output) {
	output->idle_power_off = false;
	output->power_off_pending = false;
	output->power_animation.active = false;
	output->wake_width = 0;
	if (output->power_overlay != NULL) {
		wlr_scene_node_destroy(&output->power_overlay->node);
		output->power_overlay = NULL;
	}
}

void shale_output_set_power(struct shale_output *output, bool enabled) {
	if ((!enabled && (output->power_off_pending || !output->wlr_output->enabled)) ||
	    (enabled && output->wlr_output->enabled && !output->power_off_pending &&
	     output->power_overlay == NULL)) {
		return;
	}
	uint32_t now = shale_now_msec();
	double from = output->wlr_output->enabled
			  ? shale_animation_opacity_at(&output->power_animation, now)
			  : 1.0;
	int duration = shale_config_get_int(output->server, "idle.power_fade_duration_ms", 500);
	if (duration < 0) {
		duration = 0;
	}
	if (duration > 60000) {
		duration = 60000;
	}
	if (output->power_overlay == NULL) {
		float color[4] = {0, 0, 0, (float)from};
		output->power_overlay =
		    wlr_scene_rect_create(&output->server->scene->tree, 0, 0, color);
		if (output->power_overlay == NULL) {
			commit_power(output, enabled);
			return;
		}
		output->power_overlay->accepts_input = false;
	}
	output->power_off_pending = !enabled;
	output->power_black_committed = false;
	output->power_animation = (struct shale_animation_state){
	    .active = duration > 0,
	    .start_ms = now,
	    .duration_ms = (uint32_t)duration,
	    .curve = {.kind = SHALE_CURVE_EASE_OUT_SMOOTHSTEP},
	    .opacity_from = from,
	    .opacity_to = enabled ? 0.0 : 1.0,
	};
	/* Install the black cover before waking the output. */
	shale_output_power_tick(output, now);
	if (!enabled && duration == 0) {
		output->power_black_committed = true;
		shale_output_power_tick(output, now);
	}
	if (enabled && !output->wlr_output->enabled && !commit_power(output, true)) {
		output->power_animation.active = false;
		return;
	}
	output->mirror_stale = true;
	wlr_output_schedule_frame(output->wlr_output);
}

static void shale_output_update_monitor_rect(struct shale_server *server,
					     struct shale_output *output) {
	if (output == NULL || output->monitor == NULL) {
		return;
	}
	struct wlr_box rect;
	wlr_output_layout_get_box(server->output_layout, output->wlr_output, &rect);
	shale_monitor_set_rect(server, output->monitor, rect);
	shale_monitor_set_listed(server, output->monitor, true);
	shale_fx_blur_output_update(output);
	shale_session_lock_output_update(output);
	output->monitor->usable_rectangle = output->monitor->rectangle;
	shale_layer_configure_all(server);
	shale_tree_relayout_monitor(server, output->monitor);
	shale_output_management_update(server);
}

static void bind_enabled_output(struct shale_server *server, struct shale_output *output,
				bool has_position, int x, int y) {
	struct wlr_output_layout_output *layout_output =
	    wlr_output_layout_get(server->output_layout, output->wlr_output);
	if (has_position) {
		layout_output =
		    wlr_output_layout_add(server->output_layout, output->wlr_output, x, y);
	} else if (layout_output == NULL) {
		layout_output =
		    wlr_output_layout_add_auto(server->output_layout, output->wlr_output);
	}
	if (layout_output == NULL) {
		return;
	}
	if (output->scene_output == NULL) {
		output->scene_output = wlr_scene_output_create(server->scene, output->wlr_output);
		if (output->scene_output == NULL) {
			shale_log_error("cannot allocate scene output");
			abort();
		}
	}
	wlr_scene_output_layout_add_output(server->scene_layout, layout_output,
					   output->scene_output);
	struct wlr_box rect;
	wlr_output_layout_get_box(server->output_layout, output->wlr_output, &rect);
	/* A profile applied by server_new_output also lands here; it restores after the profile. */
	bool bound_here = output->monitor == NULL;
	if (bound_here) {
		shale_monitor_attach_output(server, output, output->wlr_output->name, rect);
	}
	if (output->monitor == NULL) {
		return;
	}
	if (bound_here) {
		shale_monitor_place(server, output->monitor);
	}
	shale_output_update_monitor_rect(server, output);
}

void shale_output_sync_configuration(struct shale_server *server, struct shale_output *output,
				     bool enabled, bool has_position, int x, int y) {
	if (output->mirror_region) {
		/* A region mirror stays out of the layout; only remember where
		 * it was moved so the overlap reconcile can re-evaluate it. */
		if (!enabled) {
			shale_output_unmirror(server, output);
		} else {
			if (has_position) {
				output->mirror_x = x;
				output->mirror_y = y;
			}
			return;
		}
	}
	if (!enabled) {
		shale_zoom_off(output);
		if (output->monitor != NULL) {
			struct shale_monitor *monitor = output->monitor;
			snprintf(output->name, sizeof(output->name), "%s", monitor->name);
			shale_monitor_unbind_output(server, monitor);
			output->monitor = NULL;
		}
		shale_fx_blur_output_update(output);
		wlr_output_layout_remove(server->output_layout, output->wlr_output);
		shale_output_management_update(server);
		shale_session_lock_output_update(output);
		shale_session_lock_maybe_acknowledge(server);
		return;
	}
	bind_enabled_output(server, output, has_position, x, y);
}

static void place_auto(struct shale_server *server, struct shale_output *output) {
	if (output->mirror_region) {
		shale_output_unmirror(server, output);
	}
	if (wlr_output_layout_get(server->output_layout, output->wlr_output) != NULL) {
		wlr_output_layout_add_auto(server->output_layout, output->wlr_output);
	}
}

bool shale_output_parse_mode(const char *text, struct shale_output_config *config) {
	int width, height, end = 0;
	double rate = 0;
	if (sscanf(text, "%dx%d%n", &width, &height, &end) != 2 || width <= 0 || height <= 0) {
		return false;
	}
	text += end;
	if (*text == '@') {
		if (sscanf(text + 1, "%lf%n", &rate, &end) != 1 || !isfinite(rate) ||
		    rate < 0.001 || rate > INT_MAX / 1000.0) {
			return false;
		}
		text += 1 + end;
		text += strcmp(text, "Hz") == 0 ? 2 : 0;
	}
	if (*text != '\0') {
		return false;
	}
	config->has_mode = true;
	config->width = width;
	config->height = height;
	config->refresh_mhz = (int)lround(rate * 1000);
	return true;
}

/* A dark output that the configuration does not disable stays dark. */
static bool stays_dark(const struct shale_output *output, const struct wlr_output_state *state) {
	bool disables = (state->committed & WLR_OUTPUT_STATE_ENABLED) != 0 && !state->enabled;
	return output != NULL && !output->wlr_output->enabled && shale_output_in_use(output) &&
	       !disables;
}

static void keep_mode(struct shale_output *output, const struct wlr_output_state *state) {
	if (state->mode_type == WLR_OUTPUT_STATE_MODE_FIXED) {
		output->wake_width = state->mode->width;
		output->wake_height = state->mode->height;
		output->wake_refresh_mhz = state->mode->refresh;
	} else {
		output->wake_width = state->custom_mode.width;
		output->wake_height = state->custom_mode.height;
		output->wake_refresh_mhz = state->custom_mode.refresh;
	}
}

/* A mode is worth more than a variable refresh rate. The next frame tries to get that again. */
static bool test_states(struct shale_server *server, struct wlr_backend_output_state *states,
			size_t count) {
	if (wlr_backend_test(server->backend, states, count)) {
		return true;
	}
	bool changed = false;
	for (size_t i = 0; i < count; i++) {
		const struct shale_output *output = shale_output_from_wlr(server, states[i].output);
		if (output != NULL && output->wlr_output->adaptive_sync_supported &&
		    shale_vrr_is_active(output)) {
			wlr_output_state_set_adaptive_sync_enabled(&states[i].base, false);
			changed = true;
		}
	}
	return changed && wlr_backend_test(server->backend, states, count);
}

/* wlroots takes a scale and a transform for a dark output, but a mode only together with the power.
 * So the test has both, and the mode waits until the output wakes. */
bool shale_output_commit_states(struct shale_server *server,
				struct wlr_backend_output_state *states, size_t count,
				bool test_only) {
	if (count == 0) {
		return true;
	}
	for (size_t i = 0; i < count; i++) {
		struct wlr_output_state *state = &states[i].base;
		if ((state->committed & WLR_OUTPUT_STATE_MODE) != 0 &&
		    stays_dark(shale_output_from_wlr(server, states[i].output), state)) {
			wlr_output_state_set_enabled(state, true);
		}
	}
	if (server->backend == NULL || !test_states(server, states, count)) {
		return false;
	}
	if (test_only) {
		return true;
	}
	for (size_t i = 0; i < count; i++) {
		struct wlr_output_state *state = &states[i].base;
		struct shale_output *output = shale_output_from_wlr(server, states[i].output);
		if (output != NULL && (state->committed & WLR_OUTPUT_STATE_MODE) != 0) {
			output->vrr_refused = false;
		}
		if (!stays_dark(output, state)) {
			continue;
		}
		if ((state->committed & WLR_OUTPUT_STATE_MODE) != 0) {
			keep_mode(output, state);
		}
		state->committed &= ~(uint32_t)(WLR_OUTPUT_STATE_ENABLED | WLR_OUTPUT_STATE_MODE |
						WLR_OUTPUT_STATE_ADAPTIVE_SYNC_ENABLED);
	}
	return wlr_backend_commit(server->backend, states, count);
}

bool shale_output_configure(struct shale_server *server, struct shale_output *output,
			    const struct shale_output_config *config, char *err, size_t errlen) {
	struct shale_output *outputs[] = {output};
	return shale_output_configure_many(server, outputs, config, 1, err, errlen);
}

bool shale_output_configure_many(struct shale_server *server, struct shale_output **outputs,
				 const struct shale_output_config *configs, size_t count, char *err,
				 size_t errlen) {
	if (count == 0) {
		return true;
	}
	for (size_t i = 0; i < count; i++) {
		if (outputs[i] == NULL) {
			snprintf(err, errlen, "no such output");
			return false;
		}
	}
	int enabled_count = 0;
	struct shale_output *candidate;
	wl_list_for_each(candidate, &server->outputs, link) {
		bool enabled = shale_output_in_use(candidate);
		for (size_t i = 0; i < count; i++) {
			if (outputs[i] == candidate && configs[i].has_enabled) {
				enabled = configs[i].enabled;
				break;
			}
		}
		if (enabled) {
			enabled_count++;
		}
	}
	if (enabled_count == 0) {
		snprintf(err, errlen, "cannot disable the last enabled output");
		return false;
	}

	struct wlr_backend_output_state *states = shale_xcalloc(count, sizeof(*states));
	size_t state_count = 0;
	for (size_t i = 0; i < count; i++) {
		const struct shale_output_config *config = &configs[i];
		bool has_hardware_state = config->has_enabled || config->has_mode ||
					  config->has_scale || config->has_transform;
		if (!has_hardware_state) {
			continue;
		}
		bool enabled =
		    config->has_enabled ? config->enabled : shale_output_in_use(outputs[i]);
		struct wlr_backend_output_state *state = &states[state_count++];
		state->output = outputs[i]->wlr_output;
		wlr_output_state_init(&state->base);
		if (config->has_enabled) {
			wlr_output_state_set_enabled(&state->base, config->enabled);
		}
		if (enabled && config->has_mode) {
			set_mode(&state->base, state->output, config);
		}
		if (enabled && config->has_scale) {
			wlr_output_state_set_scale(&state->base,
						   (float)shale_output_scale_round(config->scale));
		}
		if (enabled && config->has_transform) {
			wlr_output_state_set_transform(&state->base, config->transform);
		}
	}
	bool ok = shale_output_commit_states(server, states, state_count, false);
	for (size_t i = 0; i < state_count; i++) {
		wlr_output_state_finish(&states[i].base);
	}
	free(states);
	if (!ok) {
		snprintf(err, errlen, "backend rejected output configuration");
		return false;
	}
	/* Bind newly-enabled destinations before disconnect-policy migration
	 * runs for outputs disabled by the same transaction. */
	for (int enabled_pass = 1; enabled_pass >= 0; enabled_pass--) {
		for (size_t i = 0; i < count; i++) {
			bool enabled = configs[i].has_enabled ? configs[i].enabled
							      : shale_output_in_use(outputs[i]);
			if (enabled != (enabled_pass != 0)) {
				continue;
			}
			if (!enabled) {
				shale_output_forget_power(outputs[i]);
			}
			shale_output_sync_configuration(server, outputs[i], enabled,
							configs[i].has_position, configs[i].x,
							configs[i].y);
			if (configs[i].auto_position) {
				place_auto(server, outputs[i]);
			}
		}
	}
	for (size_t i = 0; i < count; i++) {
		if (configs[i].has_vrr) {
			shale_vrr_set(outputs[i], configs[i].vrr);
		}
	}
	shale_mirror_overlap_reconcile(server);
	return true;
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
	struct shale_desktop *desktop = output->monitor ? output->monitor->desk : NULL;
	if (!s->tearing_manager || !desktop || shale_input_is_modal(s) ||
	    s->cursor_mode != SHALE_CURSOR_PASSTHROUGH ||
	    !shale_config_get_bool_for_desktop(s, desktop, "render.allow_tearing", false)) {
		return false;
	}
	struct shale_toplevel *toplevel;
	wl_list_for_each(toplevel, &s->capture_toplevels, capture_link) {
		if (!toplevel->node || toplevel->state != NODE_FULLSCREEN ||
		    (shale_toplevel_desktop(toplevel)) != desktop) {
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
	if (output->zoom > 1) {
		return shale_zoom_commit(output);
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
	bool needs_render =
	    output->scene_output != NULL && wlr_scene_output_needs_frame(output->scene_output);
	uint64_t damage_px = 0;
	if (needs_render) {
		/* A buffer that is new in the scene always has damage. */
		shale_syncobj_track_scene(output->server);
		int n = 0;
		const pixman_box32_t *rects = pixman_region32_rectangles(
		    &output->scene_output->WLR_PRIVATE.pending_commit_damage, &n);
		for (int i = 0; i < n; i++) {
			damage_px += (uint64_t)(rects[i].x2 - rects[i].x1) *
				     (uint64_t)(rects[i].y2 - rects[i].y1);
		}
	}
	bool committed = commit_scene(output);
	if (committed && needs_render) {
		shale_context_keep(output->wlr_output);
		output->frames_rendered++;
		output->server->perf.frames_rendered++;
		output->server->perf.damage_px += damage_px;
	}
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
				  int width, int height) {
	if (*chain != NULL && (*chain)->width == width && (*chain)->height == height) {
		return true;
	}
	wlr_swapchain_destroy(*chain);
	*chain = output->swapchain != NULL ? wlr_swapchain_create(output->allocator, width, height,
								  &output->swapchain->format)
					   : NULL;
	return *chain != NULL;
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
	if (n > 1 && (n & (n - 1)) == 0) {
		shale_log_error("output %s: commit failed %u times, retrying (render_locks=%d)",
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
	shale_log_info("output %s: commits recovered after %u failure%s", output->wlr_output->name,
		       output->commit_failures, output->commit_failures == 1 ? "" : "s");
	output->commit_failures = 0;
	output->retry_waits = false;
	if (output->retry_timer != NULL) {
		wl_event_source_timer_update(output->retry_timer, 0);
	}
}

static void output_handle_needs_frame(struct wl_listener *listener, void *data) {
	struct shale_output *output = wl_container_of(listener, output, needs_frame);
	(void)data;
	if (output->server->session != NULL && !output->server->session->active) {
		return;
	}
	wlr_output_schedule_frame(output->wlr_output);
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
	/* First: each step below can show a window. A surface that enters the output now would keep
	 * its listeners on it, because this signal does not reach listeners added while it runs
	 * (shale-ib0). */
	if (output->scene_output != NULL) {
		wlr_scene_output_destroy(output->scene_output);
		output->scene_output = NULL;
	}
	shale_overview_abort(output->server);
	shale_fx_blur_output_destroy(output);
	if (output->power_overlay != NULL) {
		wlr_scene_node_destroy(&output->power_overlay->node);
	}
	shale_session_lock_output_finish(output);
	shale_mirror_output_finish(output);
	shale_private_output_finish(output);
	wlr_swapchain_destroy(output->zoom_swapchain);
	if (output->retry_timer != NULL) {
		wl_event_source_remove(output->retry_timer);
	}

	if (output->monitor != NULL && output->monitor->output == output) {
		struct shale_monitor *monitor = output->monitor;
		if (output->server->session != NULL && !output->server->session->active) {
			/* VT suspension destroys wlr_output objects but not
			 * logical monitors; resume reconciliation handles
			 * missing connectors. */
			monitor->output = NULL;
			monitor->session_suspended = true;
			shale_events_mark(output->server,
					  SHALE_EVENTS_SCREENS | SHALE_EVENTS_SECTIONS);
			shale_log_debug("output %s suspended; preserving monitor %s",
					output->wlr_output->name, monitor->identity);
		} else {
			emit_monitor_hotplug(output->server, EVENT_MONITOR_DISCONNECT,
					     output->wlr_output, monitor->id);
			shale_monitor_unbind_output(output->server, monitor);
		}
		output->monitor = NULL;
	}
	wl_list_remove(&output->frame.link);
	wl_list_remove(&output->request_state.link);
	wl_list_remove(&output->needs_frame.link);
	wl_list_remove(&output->destroy.link);
	wl_list_remove(&output->link);
	struct shale_server *server = output->server;
	free(output);
	shale_mirror_overlap_reconcile(server);
	shale_session_lock_maybe_acknowledge(server);
	shale_output_management_update(server);
}

/* wlroots numbers headless outputs from a counter that never goes back, so a headless monitor
 * that leaves and returns would get a new identity. The lowest free number keeps it, which lets
 * the contract tests reach the reconnect paths. */
static void name_headless_output(struct shale_server *server, struct wlr_output *wlr_output) {
	char name[32];
	for (int n = 1;; n++) {
		snprintf(name, sizeof(name), "HEADLESS-%d", n);
		bool taken = false;
		struct shale_output *output;
		wl_list_for_each(output, &server->outputs, link) {
			if (strcmp(output->wlr_output->name, name) == 0) {
				taken = true;
				break;
			}
		}
		if (!taken) {
			break;
		}
	}
	wlr_output_set_name(wlr_output, name);
}

static void server_new_output(struct wl_listener *listener, void *data) {
	struct shale_server *server = wl_container_of(listener, server, new_output);
	struct wlr_output *wlr_output = data;
	if (wlr_output_is_headless(wlr_output)) {
		name_headless_output(server, wlr_output);
	}
	if (shale_drm_lease_offer(server, wlr_output)) {
		return;
	}
	if (!shale_syncobj_output_allowed(server, wlr_output)) {
		shale_log_error("output %s lacks timelines required by active "
				"explicit synchronization",
				wlr_output->name);
		return;
	}

	wlr_output_init_render(wlr_output, server->allocator, server->renderer);
	/* A headless output offers a hardware cursor with no size limit, so wlroots renders the
	 * cursor into a buffer of the cursor's own size (10x16) from the udmabuf allocator, and
	 * llvmpipe writes past its end. The fake cursor plane shows nowhere: draw it in the
	 * frame. */
	if (wlr_output_is_headless(wlr_output)) {
		wlr_output_lock_software_cursors(wlr_output, true);
	}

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
	output->zoom = 1;

	output->frame.notify = output_frame;
	wl_signal_add(&wlr_output->events.frame, &output->frame);

	output->request_state.notify = output_request_state;
	wl_signal_add(&wlr_output->events.request_state, &output->request_state);

	output->needs_frame.notify = output_handle_needs_frame;
	wl_signal_add(&wlr_output->events.needs_frame, &output->needs_frame);

	output->destroy.notify = output_destroy;
	wl_signal_add(&wlr_output->events.destroy, &output->destroy);

	wl_list_insert(&server->outputs, &output->link);
	shale_session_lock_output_init(output);
	shale_mirror_output_init(output); /* it shows the frame, so it comes first */
	shale_private_output_init(output);

	struct wlr_output_layout_output *l_output =
	    wlr_output_layout_add_auto(server->output_layout, wlr_output);
	output->scene_output = wlr_scene_output_create(server->scene, wlr_output);
	wlr_scene_output_layout_add_output(server->scene_layout, l_output, output->scene_output);
	struct wlr_box rect;
	wlr_output_layout_get_box(server->output_layout, wlr_output, &rect);
	shale_monitor_attach_output(server, output, wlr_output->name, rect);
	char profile_err[256];
	if (!shale_monitor_profile_apply(server, output->monitor, profile_err,
					 sizeof(profile_err))) {
		shale_log_error("monitor profile: %s", profile_err);
	}
	shale_fx_blur_output_create(output);

	if (output->monitor != NULL) {
		shale_monitor_place(server, output->monitor);
	}

	shale_layer_configure_all(server);
	shale_tree_relayout_monitor(server, output->monitor);
	shale_session_lock_output_update(output);
	if (output->monitor != NULL && !output->monitor_resumed) {
		emit_monitor_hotplug(server, EVENT_MONITOR_CONNECT, wlr_output,
				     output->monitor->id);
	} else if (output->monitor != NULL) {
		shale_log_debug("output %s resumed on preserved monitor %s", wlr_output->name,
				output->monitor->identity);
	}
	shale_mirror_reconcile(server);
	/* A default-profile output may never call the reconfiguration path.
	 * Publish it immediately so newly bound output managers see heads. */
	shale_output_management_update(server);
}

/* wlroots re-places auto-positioned outputs when another output moves; follow every one. */
static void handle_output_layout_change(struct wl_listener *listener, void *data) {
	(void)data;
	struct shale_server *server = wl_container_of(listener, server, output_layout_change);
	struct shale_output *output;
	wl_list_for_each(output, &server->outputs, link) {
		if (output->monitor == NULL ||
		    wlr_output_layout_get(server->output_layout, output->wlr_output) == NULL) {
			continue;
		}
		struct wlr_box box;
		wlr_output_layout_get_box(server->output_layout, output->wlr_output, &box);
		if (!wlr_box_equal(&box, &output->monitor->rectangle)) {
			shale_output_update_monitor_rect(server, output);
		}
	}
}

void shale_output_init(struct shale_server *server) {
	wl_list_init(&server->outputs);
	server->output_layout_change.notify = handle_output_layout_change;
	wl_signal_add(&server->output_layout->events.change, &server->output_layout_change);
	server->new_output.notify = server_new_output;
	wl_signal_add(&server->backend->events.new_output, &server->new_output);
	if (server->session != NULL) {
		server->session_active.notify = handle_session_active;
		wl_signal_add(&server->session->events.active, &server->session_active);
		server->session_listener_attached = true;
	}
}

void shale_output_finish(struct shale_server *server) {
	if (server->session_resume_idle != NULL) {
		wl_event_source_remove(server->session_resume_idle);
		server->session_resume_idle = NULL;
	}
	if (server->session_listener_attached) {
		wl_list_remove(&server->session_active.link);
		server->session_listener_attached = false;
	}
	wl_list_remove(&server->new_output.link);
	wl_list_remove(&server->output_layout_change.link);
}
