// SPDX-License-Identifier: BSD-2-Clause
/* Idle policy is driven by wlroots activity notifications. */
#include <stdlib.h>
#include <string.h>

#include "shale.h"

static void animate_dim(struct shale_server *server, double target) {
	struct shale_idle_state *idle = &server->idle;
	uint32_t now = shale_now_msec();
	double from = shale_animation_opacity_at(&idle->dim_animation, now);
	int duration = shale_config_get_int(server, "idle.fade_ms", 500);
	if (duration > 60000) {
		duration = 60000;
	}
	idle->dim_animation = (struct shale_animation_state){
	    .active = true,
	    .start_ms = now,
	    .duration_ms = (uint32_t)duration,
	    .curve = {.kind = SHALE_CURVE_EASE_OUT_SMOOTHSTEP},
	    .opacity_from = from,
	    .opacity_to = target,
	};
	shale_idle_tick(server, now);
	shale_output_schedule_all_frames(server);
}

static void exit_dim(struct shale_server *server) {
	struct shale_idle_state *idle = &server->idle;
	if (!idle->dim_active) {
		return;
	}
	idle->dim_active = false;
	animate_dim(server, 0.0);
}

bool shale_idle_tick(struct shale_server *server, uint32_t now) {
	struct shale_idle_state *idle = &server->idle;
	if (idle->dim_overlay == NULL) {
		return false;
	}
	float color[4];
	memcpy(color, idle->dim_color, sizeof(color));
	scene_rect_color_apply_opacity(color,
				       shale_animation_opacity_at(&idle->dim_animation, now));
	wlr_scene_rect_set_color(idle->dim_overlay, color);
	if (!idle->dim_animation.active && !idle->dim_active) {
		wlr_scene_node_destroy(&idle->dim_overlay->node);
		idle->dim_overlay = NULL;
	}
	return idle->dim_animation.active;
}

static void enter_dim(struct shale_server *server) {
	struct shale_idle_state *idle = &server->idle;
	if (idle->dim_active) {
		return;
	}
	struct wlr_box bounds = {0};
	bool have_bounds = false;
	shale_for_each_monitor(m, server) {
		if (shale_monitor_output(server, m) == NULL) {
			continue;
		}
		const struct wlr_box box = shale_monitor_box(server, m);
		if (!have_bounds) {
			bounds = box;
			have_bounds = true;
			continue;
		}
		int x2 = bounds.x + bounds.width, y2 = bounds.y + bounds.height;
		int mx2 = box.x + box.width, my2 = box.y + box.height;
		if (box.x < bounds.x) {
			bounds.x = box.x;
		}
		if (box.y < bounds.y) {
			bounds.y = box.y;
		}
		if (mx2 > x2) {
			x2 = mx2;
		}
		if (my2 > y2) {
			y2 = my2;
		}
		bounds.width = x2 - bounds.x;
		bounds.height = y2 - bounds.y;
	}
	if (!have_bounds) {
		return;
	}
	bounds.width++; /* a scaled monitor can end in the middle of a logical pixel */
	bounds.height++;
	shale_config_get_color(server, "idle.dim_color", idle->dim_color);
	if (idle->dim_overlay == NULL) {
		idle->dim_overlay =
		    wlr_scene_rect_create(shale_fx_layer(server, SHALE_FX_UI), bounds.width,
					  bounds.height, (float[4]){0});
	}
	if (idle->dim_overlay == NULL) {
		return;
	}
	fx_rect_ignore_input(idle->dim_overlay);
	wlr_scene_rect_set_size(idle->dim_overlay, bounds.width, bounds.height);
	wlr_scene_node_set_position(&idle->dim_overlay->node, bounds.x, bounds.y);
	idle->dim_active = true;
	animate_dim(server, 1.0);
	shale_session_lock_restack(server);
}

static void run_stage(struct shale_server *server, int stage) {
	struct shale_idle_state *idle = &server->idle;
	const struct shale_idle_entry *entry = &idle->entries[stage];
	idle->current_stage = stage;
	shale_events_changed(server, SHALE_EVENTS_SESSION);
	if (strcmp(entry->action, "dim") == 0) {
		enter_dim(server);
	} else if (strcmp(entry->action, "off") == 0) {
		struct shale_output *output;
		wl_list_for_each(output, &server->outputs, link) {
			shale_output_sleep(output);
		}
	} else {
		shale_spawn_command(&server->children, entry->action);
	}
}

/* Of the stages that did not run and that count now, the first one; -1: none is left. */
static int next_stage(const struct shale_server *server) {
	const struct shale_idle_state *idle = &server->idle;
	const enum shale_idle_power now =
	    server->battery.in_use ? SHALE_IDLE_ON_BATTERY : SHALE_IDLE_PLUGGED_IN;
	for (int i = 0; i < idle->entry_count; i++) {
		if ((idle->ran & (1U << i)) == 0 &&
		    (idle->entries[i].power == SHALE_IDLE_ANY_POWER ||
		     idle->entries[i].power == now)) {
			return i;
		}
	}
	return -1;
}

/* A zero delay disarms the timer; equal timeouts run back to back instead of stalling the rest. */
static void wait_for_stage(struct shale_server *server) {
	struct shale_idle_state *idle = &server->idle;
	int next = next_stage(server), delay = 0;
	if (next >= 0) {
		uint32_t timeout = idle->entries[next].timeout_ms;
		delay = timeout > idle->reached_ms ? (int)(timeout - idle->reached_ms) : 1;
	}
	wl_event_source_timer_update(idle->timer, delay);
}

static int idle_timer_cb(void *data) {
	struct shale_server *server = data;
	struct shale_idle_state *idle = &server->idle;
	if (shale_protocols_idle_inhibited(server)) {
		return 0;
	}
	int next = next_stage(server);
	if (next >= 0) {
		idle->ran |= 1U << next;
		idle->reached_ms = idle->entries[next].timeout_ms;
		run_stage(server, next);
		wait_for_stage(server);
	}
	return 0;
}

void shale_idle_init(struct shale_server *server) {
	struct shale_idle_state *idle = &server->idle;
	idle->entry_count = 0;
	idle->current_stage = -1;
	idle->dim_active = false;
	idle->dim_overlay = NULL;
	struct wl_event_loop *loop = wl_display_get_event_loop(server->wl_display);
	idle->timer = wl_event_loop_add_timer(loop, idle_timer_cb, server);
}

void shale_idle_finish(struct shale_server *server) {
	struct shale_output *output;
	wl_list_for_each(output, &server->outputs, link) {
		if (output->power_overlay != NULL) {
			wlr_scene_node_destroy(&output->power_overlay->node);
			output->power_overlay = NULL;
		}
	}
	if (server->idle.dim_overlay != NULL) {
		wlr_scene_node_destroy(&server->idle.dim_overlay->node);
		server->idle.dim_overlay = NULL;
	}
	server->idle.dim_animation.active = false;
	server->idle.dim_active = false;
	if (server->idle.timer != NULL) {
		wl_event_source_remove(server->idle.timer);
		server->idle.timer = NULL;
	}
}

void shale_idle_set_entries(struct shale_server *server, const struct shale_idle_entry *entries,
			    int entry_count) {
	struct shale_idle_state *idle = &server->idle;
	if (entry_count > SHALE_MAX_IDLE_ENTRIES) {
		entry_count = SHALE_MAX_IDLE_ENTRIES;
	}
	bool same = entry_count == idle->entry_count;
	for (int i = 0; same && i < entry_count; i++) {
		same = entries[i].timeout_ms == idle->entries[i].timeout_ms &&
		       entries[i].power == idle->entries[i].power &&
		       strcmp(entries[i].action, idle->entries[i].action) == 0;
	}
	if (same) {
		return; /* the idle time goes on */
	}
	memcpy(idle->entries, entries, (size_t)entry_count * sizeof(*entries));
	idle->entry_count = entry_count;
	shale_idle_notify_activity(server);
}

void shale_idle_notify_activity(struct shale_server *server) {
	struct shale_idle_state *idle = &server->idle;
	if (idle->current_stage >= 0) {
		idle->current_stage = -1;
		shale_events_changed(server, SHALE_EVENTS_SESSION);
		exit_dim(server);
		shale_output_wake_all(server);
		shale_border_turn_start(server);
	}
	shale_output_wake_again(server, 500); /* a mouse moves a thousand times a second */
	idle->ran = 0;
	idle->reached_ms = 0;
	if (idle->timer != NULL) {
		wait_for_stage(server);
	}
}

/* Nobody is there, so what is dim or asleep stays so. The time of the other stages starts now. */
void shale_idle_power_changed(struct shale_server *server) {
	struct shale_idle_state *idle = &server->idle;
	bool differs = false;
	for (int i = 0; i < idle->entry_count; i++) {
		differs = differs || idle->entries[i].power != SHALE_IDLE_ANY_POWER;
	}
	if (differs && idle->timer != NULL) {
		idle->reached_ms = 0;
		wait_for_stage(server);
	}
}
