// SPDX-License-Identifier: BSD-2-Clause
/* A new configuration for one or more outputs: all of it or nothing. */
#include <stdio.h>
#include <stdlib.h>
#include <wlr/backend.h>
#include <wlr/render/pass.h>
#include <wlr/render/swapchain.h>
#include <wlr/types/wlr_output.h>
#include <wlr/types/wlr_output_layout.h>
#include <wlr/types/wlr_output_swapchain_manager.h>

#include "shale.h"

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

void shale_output_set_mode(struct wlr_output_state *state, struct wlr_output *output,
			   const struct shale_output_config *config) {
	struct wlr_output_mode *match = find_mode(output, config);
	if (match != NULL) {
		wlr_output_state_set_mode(state, match);
	} else {
		wlr_output_state_set_custom_mode(state, config->width, config->height,
						 config->refresh_mhz);
	}
}

static void bind_enabled_output(struct shale_server *server, struct shale_output *output,
				bool has_position, int x, int y) {
	struct wlr_output_layout_output *layout_output =
	    wlr_output_layout_get(server->output_layout, output->wlr_output);
	if (layout_output == NULL && !has_position && output->place_chosen) {
		has_position = true;
		x = output->place_x;
		y = output->place_y;
	}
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
			shale_log_error("no memory for the scene of a monitor");
			abort();
		}
	}
	wlr_scene_output_layout_add_output(server->scene_layout, layout_output,
					   output->scene_output);
	shale_zoom_monitors_changed(server);
	struct wlr_box rect;
	wlr_output_layout_get_box(server->output_layout, output->wlr_output, &rect);
	/* A profile applied by server_new_output also lands here; it restores after the profile. */
	bool bound_here = output->monitor == 0;
	if (bound_here) {
		shale_monitor_attach_output(server, output, output->wlr_output->name, rect);
	}
	if (output->monitor == 0) {
		return;
	}
	if (bound_here) {
		shale_monitors_place(server);
	}
	shale_output_update_monitor_rect(server, output);
}

void shale_output_leave_layout(struct shale_server *server, struct shale_output *output) {
	if (output->monitor != 0) {
		shale_id monitor = output->monitor;
		snprintf(output->name, sizeof(output->name), "%s",
			 shale_monitor_label(server, monitor));
		shale_monitor_unbind_output(server, monitor);
	}
	shale_fx_blur_output_update(output);
	const struct wlr_output_layout_output *place =
	    wlr_output_layout_get(server->output_layout, output->wlr_output);
	if (place != NULL) {
		output->place_x = place->x;
		output->place_y = place->y;
		output->place_chosen = !place->auto_configured;
	}
	wlr_output_layout_remove(server->output_layout, output->wlr_output);
	shale_output_management_update(server);
	shale_session_lock_output_update(output);
	shale_session_lock_maybe_acknowledge(server);
}

void shale_output_apply_configuration(struct shale_server *server, struct shale_output *output,
				      bool enabled, bool has_position, int x, int y) {
	if (!enabled) {
		shale_mirror_end(output);
		shale_output_leave_layout(server, output);
	}
	if (!enabled || output->mirror_source != NULL) {
		/* It is not in the layout. The overlap reconcile looks at the new place of one that
		 * shows a part. */
		if (has_position) {
			output->place_x = x;
			output->place_y = y;
			output->place_chosen = true;
		}
		shale_output_management_update(server);
		return;
	}
	bind_enabled_output(server, output, has_position, x, y);
}

static void place_auto(struct shale_server *server, struct shale_output *output) {
	output->place_chosen = false;
	if (output->mirror_region) {
		shale_output_unmirror(server, output);
	}
	if (wlr_output_layout_get(server->output_layout, output->wlr_output) != NULL) {
		wlr_output_layout_add_auto(server->output_layout, output->wlr_output);
	}
}

/* An output that sleeps and that the configuration does not disable stays asleep. */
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

/* wlr_output_commit_state brings a buffer when a monitor lights up or gets another mode, and
 * wlr_backend_commit does not: the kernel then has no picture, or one that is too small. */
static bool needs_buffer(const struct wlr_backend_output_state *change) {
	const struct wlr_output *output = change->output;
	const struct wlr_output_state *state = &change->base;
	if ((state->committed & WLR_OUTPUT_STATE_ENABLED) != 0 ? !state->enabled
							       : !output->enabled) {
		return false;
	}
	if (output->renderer == NULL) { /* as wlroots does, and a unit test has none */
		return false;
	}
	if (!output->enabled) {
		return true;
	}
	if ((state->committed & WLR_OUTPUT_STATE_MODE) == 0) {
		return false;
	}
	if (state->mode_type == WLR_OUTPUT_STATE_MODE_FIXED) {
		return state->mode != output->current_mode;
	}
	return state->custom_mode.width != output->width ||
	       state->custom_mode.height != output->height ||
	       state->custom_mode.refresh != output->refresh;
}

static bool add_black_buffer(struct wlr_backend_output_state *change,
			     struct wlr_swapchain *swapchain) {
	struct wlr_buffer *buffer = wlr_swapchain_acquire(swapchain);
	if (buffer == NULL) {
		return false;
	}
	struct wlr_render_pass *pass =
	    wlr_renderer_begin_buffer_pass(change->output->renderer, buffer, NULL);
	bool ok = pass != NULL;
	if (ok) {
		wlr_render_pass_add_rect(pass, &(struct wlr_render_rect_options){
						   .box = {0, 0, buffer->width, buffer->height},
						   .color = {0, 0, 0, 1},
						   .blend_mode = WLR_RENDER_BLEND_MODE_NONE,
					       });
		ok = wlr_render_pass_submit(pass);
	}
	if (ok) {
		wlr_output_state_set_buffer(&change->base, buffer);
	}
	wlr_buffer_unlock(buffer);
	return ok;
}

static bool test_buffers(struct wlr_output_swapchain_manager *manager,
			 const struct wlr_backend_output_state *states, size_t count) {
	for (size_t i = 0; i < count; i++) {
		if (needs_buffer(&states[i])) {
			return wlr_output_swapchain_manager_prepare(manager, states, count);
		}
	}
	return wlr_backend_test(manager->backend, states, count);
}

/* A mode is worth more than a variable refresh rate. The next frame tries to get that again. */
static bool test_states(struct shale_server *server, struct wlr_output_swapchain_manager *manager,
			struct wlr_backend_output_state *states, size_t count) {
	if (test_buffers(manager, states, count)) {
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
	return changed && test_buffers(manager, states, count);
}

/* wlroots takes a scale and a transform for an output that sleeps, but a mode only together with
 * the power. So the test has both, and the mode waits until the output wakes. */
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
	if (server->backend == NULL) {
		return false;
	}
	struct wlr_output_swapchain_manager manager;
	wlr_output_swapchain_manager_init(&manager, server->backend);
	bool ok = test_states(server, &manager, states, count);
	if (!ok || test_only) {
		wlr_output_swapchain_manager_finish(&manager);
		return ok;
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
	for (size_t i = 0; i < count && ok; i++) {
		if (needs_buffer(&states[i])) {
			ok = add_black_buffer(
			    &states[i],
			    wlr_output_swapchain_manager_get_swapchain(&manager, states[i].output));
		}
	}
	ok = ok && wlr_backend_commit(server->backend, states, count);
	if (ok) {
		wlr_output_swapchain_manager_apply(&manager);
	}
	wlr_output_swapchain_manager_finish(&manager);
	for (size_t i = 0; i < count; i++) { /* the caller of output-management only frees them */
		if ((states[i].base.committed & WLR_OUTPUT_STATE_BUFFER) != 0) {
			wlr_buffer_unlock(states[i].base.buffer);
			states[i].base.buffer = NULL;
			states[i].base.committed &= ~(uint32_t)WLR_OUTPUT_STATE_BUFFER;
		}
	}
	return ok;
}

bool shale_output_configure(struct shale_server *server, struct shale_output *output,
			    const struct shale_output_config *config, char *err, size_t errlen) {
	struct shale_output *outputs[] = {output};
	return shale_output_configure_many(server, outputs, config, 1, err, errlen);
}

static bool leaves_one_on(struct shale_server *server, struct shale_output *const *outputs,
			  const struct shale_output_config *configs, size_t count) {
	struct shale_output *output;
	wl_list_for_each(output, &server->outputs, link) {
		bool enabled = shale_output_in_use(output);
		for (size_t i = 0; i < count; i++) {
			if (outputs[i] == output && configs[i].has_enabled) {
				enabled = configs[i].enabled;
				break;
			}
		}
		if (enabled) {
			return true;
		}
	}
	return false;
}

/* What the hardware has to do for the config. */
static void init_state(struct wlr_output_state *state, struct shale_output *output,
		       const struct shale_output_config *config) {
	wlr_output_state_init(state);
	if (config->has_enabled) {
		wlr_output_state_set_enabled(state, config->enabled);
	}
	if (config->has_enabled ? !config->enabled : !shale_output_in_use(output)) {
		return;
	}
	if (config->has_mode) {
		shale_output_set_mode(state, output->wlr_output, config);
	}
	if (config->has_scale) {
		wlr_output_state_set_scale(state, (float)shale_output_scale_round(config->scale));
	}
	if (config->has_transform) {
		wlr_output_state_set_transform(state, config->transform);
	}
}

bool shale_output_configure_many(struct shale_server *server, struct shale_output **outputs,
				 const struct shale_output_config *configs, size_t count, char *err,
				 size_t errlen) {
	if (count == 0) {
		return true;
	}
	for (size_t i = 0; i < count; i++) {
		if (outputs[i] == NULL) {
			snprintf(err, errlen, "no such monitor");
			return false;
		}
	}
	if (!leaves_one_on(server, outputs, configs, count)) {
		snprintf(err, errlen, "the last monitor that is on cannot be turned off");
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
		struct wlr_backend_output_state *state = &states[state_count++];
		state->output = outputs[i]->wlr_output;
		init_state(&state->base, outputs[i], config);
	}
	bool ok = shale_output_commit_states(server, states, state_count, false);
	for (size_t i = 0; i < state_count; i++) {
		wlr_output_state_finish(&states[i].base);
	}
	free(states);
	if (!ok) {
		snprintf(err, errlen, "the monitor refuses these settings");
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
			shale_output_apply_configuration(server, outputs[i], enabled,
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
		if (configs[i].has_enabled) {
			shale_mirror_update_all(server); /* the source of one can come or go */
		}
	}
	shale_mirror_update_overlap(server);
	return true;
}

bool shale_output_config_merge(struct shale_output_config *config,
			       const struct shale_output_config *more) {
	if (more->has_position) {
		config->has_position = true;
		config->x = more->x;
		config->y = more->y;
	}
	if (more->has_mode) {
		config->has_mode = true;
		config->width = more->width;
		config->height = more->height;
		config->refresh_mhz = more->refresh_mhz;
	}
	if (more->has_scale) {
		config->has_scale = true;
		config->scale = more->scale;
	}
	if (more->has_transform) {
		config->has_transform = true;
		config->transform = more->transform;
	}
	if (more->has_vrr) {
		config->has_vrr = true;
		config->vrr = more->vrr;
	}
	if (more->has_enabled) {
		config->has_enabled = true;
		config->enabled = more->enabled;
	}
	return more->has_position || more->has_mode || more->has_scale || more->has_transform ||
	       more->has_vrr || more->has_enabled;
}

bool shale_output_config_same(const struct shale_output_config *a,
			      const struct shale_output_config *b) {
	return a->has_position == b->has_position && a->x == b->x && a->y == b->y &&
	       a->has_mode == b->has_mode && a->width == b->width && a->height == b->height &&
	       a->refresh_mhz == b->refresh_mhz && a->has_scale == b->has_scale &&
	       a->scale == b->scale && a->has_transform == b->has_transform &&
	       a->transform == b->transform && a->has_vrr == b->has_vrr && a->vrr == b->vrr &&
	       a->has_enabled == b->has_enabled && a->enabled == b->enabled;
}

static bool has_place(struct shale_output *output, const struct shale_output_config *config) {
	const struct wlr_output_layout_output *place =
	    wlr_output_layout_get(output->server->output_layout, output->wlr_output);
	if (place == NULL) {
		return output->place_chosen && output->place_x == config->x &&
		       output->place_y == config->y;
	}
	return place->x == config->x && place->y == config->y;
}

bool shale_output_config_drop(struct shale_output *output, const struct shale_output_config *file,
			      struct shale_output_config *config) {
	struct wlr_output *wlr_output = output->wlr_output;
	struct shale_output_config start = {.scale = 1, .enabled = true};
	const struct wlr_output_mode *mode = wlr_output_preferred_mode(wlr_output);
	if (file->has_mode && mode != NULL && wlr_output->width == file->width &&
	    wlr_output->height == file->height) {
		start.has_mode = true;
		start.width = mode->width;
		start.height = mode->height;
		start.refresh_mhz = mode->refresh;
	}
	start.has_scale =
	    file->has_scale && wlr_output->scale == (float)shale_output_scale_round(file->scale);
	start.has_transform = file->has_transform && wlr_output->transform == file->transform;
	start.has_vrr = file->has_vrr && output->vrr == file->vrr;
	start.has_enabled = file->has_enabled && !file->enabled && !wlr_output->enabled;
	bool auto_position = file->has_position && has_place(output, file);
	config->auto_position |= auto_position;
	return shale_output_config_merge(config, &start) || auto_position;
}
