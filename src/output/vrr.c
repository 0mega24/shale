// SPDX-License-Identifier: BSD-2-Clause
/* The variable refresh rate of a monitor. A change goes with a frame: a commit of its own would
 * cost the monitor one. */
#include <wlr/types/wlr_output.h>

#include "shale.h"
#include "shale.h"

bool shale_vrr_is_active(const struct shale_output *output) {
	return output->wlr_output->adaptive_sync_status != WLR_OUTPUT_ADAPTIVE_SYNC_DISABLED;
}

struct shale_vrr_state shale_vrr_get_state(const struct shale_output *output) {
	if (output == NULL) {
		return (struct shale_vrr_state){0};
	}
	return (struct shale_vrr_state){.supported = output->wlr_output->adaptive_sync_supported,
					.setting = output->vrr,
					.active = shale_vrr_is_active(output)};
}

/* The home of the window counts: one that hangs over from the next monitor is not in front here. */
static bool has_fullscreen(struct shale_server *server, const struct shale_monitor *m) {
	struct shale_toplevel *toplevel;
	wl_list_for_each(toplevel, &server->capture_toplevels, capture_link) {
		if (shale_toplevel_subspace(toplevel) != NULL &&
		    toplevel->state == NODE_FULLSCREEN &&
		    shale_monitor_showing(server, toplevel) == m) {
			return true;
		}
	}
	return false;
}

static bool is_wanted(const struct shale_output *output) {
	struct shale_server *server = output->server;
	const struct shale_monitor *m = output->monitor; /* a mirror has none */
	if (output->vrr != SHALE_VRR_FULLSCREEN) {
		return output->vrr == SHALE_VRR_ON;
	}
	bool overview =
	    server->overview.active && m != NULL && server->overview.monitor_id == m->id;
	return m != NULL && !server->session_locked && !overview && has_fullscreen(server, m);
}

bool shale_vrr_update(struct shale_output *output) {
	bool wanted = is_wanted(output);
	if (wanted != output->vrr_wanted) {
		output->vrr_wanted = wanted;
		output->vrr_refused = false;
	}
	return output->wlr_output->adaptive_sync_supported && !output->vrr_refused &&
	       wanted != shale_vrr_is_active(output);
}

bool shale_vrr_commit(struct shale_output *output, struct wlr_output_state *state) {
	struct wlr_output *wlr_output = output->wlr_output;
	if (!shale_vrr_update(output)) {
		return wlr_output_commit_state(wlr_output, state);
	}
	wlr_output_state_set_adaptive_sync_enabled(state, output->vrr_wanted);
	if (wlr_output_test_state(wlr_output, state) &&
	    wlr_output_commit_state(wlr_output, state)) {
		shale_events_mark(output->server, SHALE_EVENTS_MONITORS);
		shale_output_management_update(output->server);
		return true;
	}
	state->committed &= ~(uint32_t)WLR_OUTPUT_STATE_ADAPTIVE_SYNC_ENABLED;
	if (!wlr_output_commit_state(wlr_output, state)) {
		return false; /* so it was not the refresh rate */
	}
	output->vrr_refused = true;
	shale_log_warn("output %s refuses a %s refresh rate, and keeps the other one",
		       wlr_output->name, output->vrr_wanted ? "variable" : "fixed");
	return true;
}

void shale_vrr_set(struct shale_output *output, enum shale_vrr setting) {
	if (setting != SHALE_VRR_OFF && !output->wlr_output->adaptive_sync_supported) {
		shale_log_warn("output %s has no variable refresh rate", output->wlr_output->name);
	}
	output->vrr = setting;
	output->vrr_refused = false;
	output->mirror_stale = true; /* else a mirror draws no frame */
	shale_events_mark(output->server, SHALE_EVENTS_MONITORS);
	wlr_output_schedule_frame(output->wlr_output);
}
