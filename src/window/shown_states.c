// SPDX-License-Identifier: BSD-2-Clause
/* The states of a window that its border and the event stream tell, beside its flags. They are
 * worked out in one place, once in each turn that changed something. */
#include "shale.h"

/* The window that gets the focus when the user goes to its monitor. */
static bool is_next_on_monitor(const struct shale_toplevel *toplevel) {
	const struct shale_server *server = toplevel->server;
	shale_for_each_monitor(m, toplevel->server) {
		if (m != server->focused_monitor && shale_monitor_live(server, m) &&
		    server->model.now.monitors[shale_id_row(m)].next_focus == toplevel->id) {
			return true;
		}
	}
	return false;
}

static unsigned int find_states(struct shale_toplevel *toplevel) {
	if (shale_toplevel_window(toplevel) == NULL) {
		return 0; /* not mapped */
	}
	return (shale_toplevel_is_recorded(toplevel) ? SHALE_SHOWN_RECORDING : 0) |
	       (toplevel->privacy != SHALE_PRIVATE_NO ? SHALE_SHOWN_PRIVATE : 0) |
	       (shale_protocols_grabs_keyboard(toplevel) ? SHALE_SHOWN_KEYBOARD_GRABBED : 0) |
	       (shale_toplevel_is_maximized(toplevel) ? SHALE_SHOWN_MAXIMIZED : 0) |
	       (shale_protocols_keeps_awake(toplevel) ? SHALE_SHOWN_KEEPS_AWAKE : 0) |
	       (is_next_on_monitor(toplevel) ? SHALE_SHOWN_MONITOR_FOCUSED : 0) |
	       (toplevel->unresponsive ? SHALE_SHOWN_UNRESPONSIVE : 0);
}

bool shale_shown_states_update(struct shale_server *server) {
	bool changed = false;
	struct shale_toplevel *toplevel;
	wl_list_for_each(toplevel, &server->capture_toplevels, capture_link) {
		unsigned int states = find_states(toplevel);
		if (states == toplevel->shown_states) {
			continue;
		}
		changed = true;
		toplevel->shown_states = states;
		shale_events_changed_window(toplevel);
		if (toplevel->border[0] != NULL) {
			shale_border_apply(toplevel);
		}
		shale_overview_request_rebuild(server);
	}
	shale_ping_update_logger(server);
	return changed;
}
