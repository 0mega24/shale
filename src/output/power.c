// SPDX-License-Identifier: BSD-2-Clause
/* The power of a monitor: it goes to black before it is off, and comes back from black. */
#include <wlr/types/wlr_output.h>
#include <wlr/types/wlr_output_layout.h>

#include "shale.h"

static bool commit_enabled(struct shale_output *output, bool enabled, bool with_mode) {
	struct wlr_output_state state;
	wlr_output_state_init(&state);
	wlr_output_state_set_enabled(&state, enabled);
	if (with_mode) {
		shale_output_set_mode(
		    &state, output->wlr_output,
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

/* With the mode that it was given while it slept. If the monitor refuses that, with the old one.
 */
static bool wake(struct shale_output *output) {
	bool with_mode = output->wake_width > 0;
	bool ok = commit_enabled(output, true, with_mode);
	if (!ok && with_mode) {
		shale_config_report_error(output->server, "monitor %s refuses the mode %dx%d",
					  output->wlr_output->name, output->wake_width,
					  output->wake_height);
		ok = commit_enabled(output, true, false);
	}
	if (ok) {
		output->wake_width = 0;
	}
	if (ok && with_mode) {
		/* The layout follows a new size by itself; a new refresh rate alone is no change to
		 * it. */
		shale_output_management_update(output->server);
	}
	if (ok) {
		/* One that sleeps is not made a mirror. */
		shale_mirror_update_all(output->server);
		shale_mirror_update_overlap(output->server);
	}
	return ok;
}

static bool commit_power(struct shale_output *output, bool enabled) {
	bool ok = enabled ? wake(output) : commit_enabled(output, false, false);
	output->wake_failed = enabled && !ok;
	output->wake_tried_ms = shale_now_msec();
	if (!ok) {
		shale_log_error("monitor %s rejected the power change", output->wlr_output->name);
	} else {
		shale_session_lock_output_update(output);
		shale_session_lock_maybe_acknowledge(
		    output->server); /* one that sleeps shows nothing */
	}
	shale_events_changed(output->server, SHALE_EVENTS_MONITORS);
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
	output->sleeps_until_input = false;
	output->wake_failed = false;
	output->power_off_pending = false;
	output->power_animation.active = false;
	output->wake_width = 0;
	if (output->power_overlay != NULL) {
		wlr_scene_node_destroy(&output->power_overlay->node);
		output->power_overlay = NULL;
	}
}

void shale_output_set_power(struct shale_output *output, bool enabled) {
	output->wake_failed = false;
	if ((!enabled && (output->power_off_pending || !output->wlr_output->enabled)) ||
	    (enabled && output->wlr_output->enabled && !output->power_off_pending &&
	     output->power_overlay == NULL)) {
		return;
	}
	uint32_t now = shale_now_msec();
	double from = output->wlr_output->enabled
			  ? shale_animation_opacity_at(&output->power_animation, now)
			  : 1.0;
	int duration = shale_config_get_int(output->server, "idle.power_fade_ms", 500);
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
		fx_rect_ignore_input(output->power_overlay);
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

void shale_output_sleep(struct shale_output *output) {
	if (output->wake_failed) { /* it stays asleep until an input */
		output->wake_failed = false;
	} else if (output->wlr_output->enabled && !output->power_off_pending) {
		shale_output_set_power(output, false);
	} else {
		return;
	}
	output->sleeps_until_input = true;
}

void shale_output_wake_all(struct shale_server *server) {
	struct shale_output *output;
	wl_list_for_each(output, &server->outputs, link) {
		if (output->sleeps_until_input) {
			output->sleeps_until_input = false;
			shale_output_set_power(output, true);
		}
	}
}

void shale_output_wake_again(struct shale_server *server, uint32_t pause_ms) {
	struct shale_output *output;
	wl_list_for_each(output, &server->outputs, link) {
		if (output->wake_failed && shale_now_msec() - output->wake_tried_ms >= pause_ms) {
			shale_output_set_power(output, true);
		}
	}
}
