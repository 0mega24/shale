/*
 * Phase 4 Stage 4c: idle policy (docs/roadmap.md). The ext-idle-notify-v1
 * global and the activity notifications that feed it are already wired
 * (wlr_idle_notifier_v1_create in src/main.c; wlr_idle_notifier_v1_notify_
 * activity called from pointer motion/button and keyboard key handling in
 * src/input.c and src/seat.c) -- this file adds the timer/notification
 * CONSUMPTION side: shale's own idle{} timeout/action chain, driven off the
 * exact same activity signal via shale_idle_notify_activity(), called
 * alongside every existing notify_activity call site.
 *
 * Entries are ordered by ascending timeout_ms and measured from the same
 * last-activity instant (absolute idle duration, not incremental deltas):
 * entry[0] fires at timeout_ms since last activity, entry[1] at its own
 * (later) timeout_ms since the SAME last activity, and so on. One re-armed
 * wl_event_source timer, always scheduled for the next stage's remaining
 * delay, implements this without polling.
 */
#include <stdlib.h>
#include <string.h>

#include "shale.h"

static void exit_dim(struct shale_server *server) {
	struct shale_idle_state *idle = &server->idle;
	if (!idle->dim_active) {
		return;
	}
	idle->dim_active = false;
	if (idle->dim_overlay != NULL) {
		wlr_scene_node_destroy(&idle->dim_overlay->node);
		idle->dim_overlay = NULL;
	}
}

static void enter_dim(struct shale_server *server) {
	struct shale_idle_state *idle = &server->idle;
	if (idle->dim_active) {
		return;
	}
	struct wlr_box bounds = {0};
	bool have_bounds = false;
	for (struct shale_monitor *m = server->mon_head; m != NULL;
	     m = m->next) {
		if (m->output == NULL) {
			continue;
		}
		if (!have_bounds) {
			bounds = m->rectangle;
			have_bounds = true;
			continue;
		}
		int x2 = bounds.x + bounds.width, y2 = bounds.y + bounds.height;
		int mx2 = m->rectangle.x + m->rectangle.width,
		    my2 = m->rectangle.y + m->rectangle.height;
		bounds.x =
		    bounds.x < m->rectangle.x ? bounds.x : m->rectangle.x;
		bounds.y =
		    bounds.y < m->rectangle.y ? bounds.y : m->rectangle.y;
		x2 = x2 > mx2 ? x2 : mx2;
		y2 = y2 > my2 ? y2 : my2;
		bounds.width = x2 - bounds.x;
		bounds.height = y2 - bounds.y;
	}
	if (!have_bounds) {
		return;
	}
	float color[4];
	shale_config_get_color(server, "idle.dim_color", color);
	idle->dim_overlay = wlr_scene_rect_create(
	    &server->scene->tree, bounds.width, bounds.height, color);
	wlr_scene_node_set_position(&idle->dim_overlay->node, bounds.x,
				    bounds.y);
	idle->dim_active = true;
	/* Never fight ext-session-lock-v1's lock surfaces for stacking (docs/
	 * ipc.md's session-lock section, Phase 6 exit test) -- the dim overlay
	 * must sit below them regardless of which entered first. */
	shale_session_lock_restack(server);
}

static void emit_idle_state(struct shale_server *server, const char *state) {
	struct shale_event e = {0};
	e.type = EVENT_IDLE_STATE;
	snprintf(e.str_val, sizeof(e.str_val), "%s", state);
	shale_ipc_emit(server, &e);
}

static void run_stage(struct shale_server *server, int stage) {
	struct shale_idle_state *idle = &server->idle;
	const struct shale_idle_entry *entry = &idle->entries[stage];
	idle->current_stage = stage;
	if (strcmp(entry->action, "dim") == 0) {
		enter_dim(server);
	} else {
		shale_spawn_command(server, entry->action);
	}
	emit_idle_state(server, entry->action);
}

static int idle_timer_cb(void *data) {
	struct shale_server *server = data;
	struct shale_idle_state *idle = &server->idle;
	int next = idle->current_stage + 1;
	if (next >= idle->entry_count) {
		return 0;
	}
	run_stage(server, next);
	if (next + 1 < idle->entry_count) {
		uint32_t delay = idle->entries[next + 1].timeout_ms -
				 idle->entries[next].timeout_ms;
		wl_event_source_timer_update(idle->timer, delay);
	}
	return 0;
}

void shale_idle_init(struct shale_server *server) {
	struct shale_idle_state *idle = &server->idle;
	idle->entry_count = 0;
	idle->current_stage = -1;
	idle->dim_active = false;
	idle->dim_overlay = NULL;
	struct wl_event_loop *loop =
	    wl_display_get_event_loop(server->wl_display);
	idle->timer = wl_event_loop_add_timer(loop, idle_timer_cb, server);
}

void shale_idle_finish(struct shale_server *server) {
	exit_dim(server);
	if (server->idle.timer != NULL) {
		wl_event_source_remove(server->idle.timer);
		server->idle.timer = NULL;
	}
}

/* Lua-owned wholesale replace (idle{} is re-evaluated in full on every Lua
 * apply, same as bind()/rule()/config()): restarts the idle clock from
 * active with the new chain, per docs/roadmap.md Stage 4c. */
void shale_idle_set_entries(struct shale_server *server,
			    const struct shale_idle_entry *entries,
			    int entry_count) {
	struct shale_idle_state *idle = &server->idle;
	if (entry_count > SHALE_MAX_IDLE_ENTRIES) {
		entry_count = SHALE_MAX_IDLE_ENTRIES;
	}
	memcpy(idle->entries, entries, (size_t)entry_count * sizeof(*entries));
	idle->entry_count = entry_count;
	shale_idle_notify_activity(server);
}

void shale_idle_notify_activity(struct shale_server *server) {
	struct shale_idle_state *idle = &server->idle;
	if (idle->current_stage >= 0) {
		exit_dim(server);
		idle->current_stage = -1;
		emit_idle_state(server, "active");
	}
	if (idle->timer == NULL) {
		return;
	}
	if (idle->entry_count > 0) {
		wl_event_source_timer_update(idle->timer,
					     idle->entries[0].timeout_ms);
	} else {
		wl_event_source_timer_update(idle->timer, 0);
	}
}
