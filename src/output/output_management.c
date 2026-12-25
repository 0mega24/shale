// SPDX-License-Identifier: BSD-2-Clause
#include <stdlib.h>
#include <math.h>
#include <wlr/backend.h>
#include <wlr/types/wlr_output_layout.h>
#include <wlr/types/wlr_output_management_v1.h>
#include <wlr/util/log.h>

#include "shale.h"

/* The place of a monitor that is off: no client hears it, and one that turns the monitor on without
 * a place gives it back. */
static const int32_t NO_PLACE = INT32_MIN;

void shale_output_management_update(struct shale_server *server) {
	shale_capture_answer_waiting(server);
	if (server->output_manager == NULL || wl_list_empty(&server->outputs)) {
		return;
	}

	struct wlr_output_configuration_v1 *config = wlr_output_configuration_v1_create();
	if (config == NULL) {
		shale_log_error("failed to create output-management configuration");
		return;
	}

	struct shale_output *output;
	wl_list_for_each(output, &server->outputs, link) {
		struct wlr_output_configuration_head_v1 *head =
		    wlr_output_configuration_head_v1_create(config, output->wlr_output);
		if (head == NULL) {
			wlr_output_configuration_v1_destroy(config);
			shale_log_error("failed to create output-management head");
			return;
		}
		head->state.enabled = shale_output_in_use(output);
		if (output->monitor != 0) {
			const struct wlr_box box = shale_monitor_box(server, output->monitor);
			head->state.x = box.x;
			head->state.y = box.y;
		} else if (output->mirror_source != NULL) {
			head->state.x = output->place_x;
			head->state.y = output->place_y;
		} else {
			head->state.x = NO_PLACE;
		}
	}

	wlr_output_manager_v1_set_configuration(server->output_manager, config);
}

static void apply_layout_head(struct shale_server *server,
			      struct wlr_output_configuration_head_v1 *head) {
	struct shale_output *output = shale_output_from_wlr(server, head->state.output);
	if (output == NULL) {
		return;
	}

	if (!head->state.enabled) {
		shale_output_forget_power(output);
	}
	bool was_unbound = output->monitor == 0;
	/* A client gives every value back, also the place that a mirror had. */
	bool has_position = head->state.enabled && head->state.x != NO_PLACE &&
			    (output->mirror_source == NULL || head->state.x != output->place_x ||
			     head->state.y != output->place_y);
	shale_output_apply_configuration(server, output, head->state.enabled, has_position,
					 head->state.x, head->state.y);
	if (was_unbound && output->monitor != 0) {
		shale_lua_output_bound(output);
	}
}

/* A client gives every value back, also the one it did not touch: only another one is a setting. */
static void take_vrr(struct shale_server *server,
		     const struct wlr_output_configuration_head_v1 *head) {
	struct shale_output *output = shale_output_from_wlr(server, head->state.output);
	bool on = head->state.adaptive_sync_enabled;
	if (output == NULL || !head->state.enabled || on == shale_vrr_is_active(output)) {
		return;
	}
	if (on && !output->wlr_output->adaptive_sync_supported) {
		shale_log_warn("monitor %s has no variable refresh rate", output->wlr_output->name);
		return;
	}
	shale_vrr_set(output, on ? SHALE_VRR_ON : SHALE_VRR_OFF);
}

/* Its scales and places are within the limits, and one monitor stays on. Says why not. */
static bool can_apply(struct shale_server *server,
		      const struct wlr_output_configuration_v1 *config) {
	const struct wlr_output_configuration_head_v1 *head;
	wl_list_for_each(head, &config->heads, link) {
		if (head->state.enabled && !shale_output_scale_valid(head->state.scale)) {
			shale_log_warn("output-management scale must be from %.1f to %.1f",
				       SHALE_OUTPUT_SCALE_MIN, SHALE_OUTPUT_SCALE_MAX);
			return false;
		}
		if (head->state.enabled && head->state.x != NO_PLACE &&
		    !shale_output_place_valid(head->state.x, head->state.y)) {
			shale_log_warn("output-management position must be from -%d to %d",
				       SHALE_OUTPUT_PLACE_MAX, SHALE_OUTPUT_PLACE_MAX);
			return false;
		}
	}
	const struct shale_output *output;
	wl_list_for_each(output, &server->outputs, link) {
		bool enabled = shale_output_in_use(output);
		wl_list_for_each(head, &config->heads, link) {
			if (head->state.output == output->wlr_output) {
				enabled = head->state.enabled;
				break;
			}
		}
		if (enabled) {
			return true;
		}
	}
	shale_log_warn("a client asked to turn all monitors off: refused");
	return false;
}

static bool commit_configuration(struct shale_server *server,
				 struct wlr_output_configuration_v1 *config, bool test_only) {
	if (server->backend == NULL) {
		return false;
	}
	if (!can_apply(server, config)) {
		return false;
	}
	struct wlr_output_configuration_head_v1 *head;
	wl_list_for_each(head, &config->heads, link) {
		head->state.scale = (float)shale_output_scale_round(head->state.scale);
	}
	size_t states_len = 0;
	struct wlr_backend_output_state *states =
	    wlr_output_configuration_v1_build_state(config, &states_len);
	if (states == NULL && states_len > 0) {
		return false;
	}

	/* The change of the refresh rate goes with the next frame, so that a mode never fails with
	 * it. A test tells whether the monitor has a variable one at all. */
	bool possible = true;
	for (size_t i = 0; i < states_len; i++) {
		struct wlr_output_state *state = &states[i].base;
		possible &=
		    !state->adaptive_sync_enabled || states[i].output->adaptive_sync_supported ||
		    states[i].output->adaptive_sync_status != WLR_OUTPUT_ADAPTIVE_SYNC_DISABLED;
		state->committed &= ~(uint32_t)WLR_OUTPUT_STATE_ADAPTIVE_SYNC_ENABLED;
	}
	bool ok = (possible || !test_only) &&
		  shale_output_commit_states(server, states, states_len, test_only);
	free(states);
	if (!ok || test_only) {
		return ok;
	}

	/* Make newly-enabled outputs available as workspace migration targets
	 * before applying disables from the same client transaction. */
	for (int enabled_pass = 1; enabled_pass >= 0; enabled_pass--) {
		wl_list_for_each(head, &config->heads, link) {
			if (head->state.enabled != (enabled_pass != 0)) {
				continue;
			}
			apply_layout_head(server, head);
		}
	}
	wl_list_for_each(head, &config->heads, link) {
		take_vrr(server, head);
	}
	shale_placement_take_monitors(server);
	shale_mirror_update_overlap(server);
	return true;
}

static void output_manager_apply(struct wl_listener *listener, void *data) {
	struct shale_server *server = wl_container_of(listener, server, output_manager_apply);
	struct wlr_output_configuration_v1 *config = data;

	if (commit_configuration(server, config, false)) {
		wlr_output_configuration_v1_send_succeeded(config);
		shale_output_management_update(server);
	} else {
		wlr_output_configuration_v1_send_failed(config);
	}
	wlr_output_configuration_v1_destroy(config);
}

static void output_manager_test(struct wl_listener *listener, void *data) {
	struct shale_server *server = wl_container_of(listener, server, output_manager_test);
	struct wlr_output_configuration_v1 *config = data;

	if (commit_configuration(server, config, true)) {
		wlr_output_configuration_v1_send_succeeded(config);
	} else {
		wlr_output_configuration_v1_send_failed(config);
	}
	wlr_output_configuration_v1_destroy(config);
}

static void output_manager_destroy(struct wl_listener *listener, void *data) {
	struct shale_server *server = wl_container_of(listener, server, output_manager_destroy);
	(void)data;

	wl_list_remove(&server->output_manager_apply.link);
	wl_list_remove(&server->output_manager_test.link);
	wl_list_remove(&server->output_manager_destroy.link);
	server->output_manager = NULL;
}

void shale_output_management_init(struct shale_server *server) {
	server->output_manager = wlr_output_manager_v1_create(server->wl_display);
	if (server->output_manager == NULL) {
		shale_log_error("failed to create wlr-output-management manager");
		return;
	}

	server->output_manager_apply.notify = output_manager_apply;
	wl_signal_add(&server->output_manager->events.apply, &server->output_manager_apply);
	server->output_manager_test.notify = output_manager_test;
	wl_signal_add(&server->output_manager->events.test, &server->output_manager_test);
	server->output_manager_destroy.notify = output_manager_destroy;
	wl_signal_add(&server->output_manager->events.destroy, &server->output_manager_destroy);

	shale_output_management_update(server);
}
