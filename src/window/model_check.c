// SPDX-License-Identifier: BSD-2-Clause
#include "shale.h"

#include <wlr/render/egl.h>

/* Each check logs the first broken rule and returns false. */

static bool check_monitors(struct shale_server *server) {
	if (server->mon != NULL && !shale_monitor_has_place(server->mon)) {
		shale_log_error("model: focused monitor %u is away and has no subspace",
				server->mon->id);
		return false;
	}
	return true;
}

/* The keyboard is with the window that core says, or with none: a panel, the lock or an X11 menu
 * can have it. An open Overview and a grab keep it with the window that has it, until they end. */
static bool check_focus(struct shale_server *server) {
	const struct shale_monitor *m = shale_placement_focused(server);
	if (m != NULL && m != server->mon) {
		shale_log_error("model: the focused monitor is not the one of core, %u", m->id);
		return false;
	}
	const struct shale_toplevel *focused = server->focused_toplevel;
	if (server->seat != NULL && focused != NULL && focused->id != 0 &&
	    focused->id != server->model.now.focus && !server->overview.active &&
	    server->cursor_mode == SHALE_CURSOR_PASSTHROUGH) {
		shale_log_error("model: window %u has the keyboard, against core", focused->id);
		return false;
	}
	return true;
}

static bool is_drawn(struct shale_toplevel *toplevel) {
	return shale_toplevel_is_visible(toplevel) && !shale_toplevel_hiding(toplevel);
}

/* The window that has the focus in core is on its monitor for the user to see, and a scratchpad
 * window is drawn exactly while core shows it. */
static bool check_drawn(struct shale_server *server) {
	if (server->model.now.focus_monitor == 0 || server->session_locked) {
		return true;
	}
	struct shale_toplevel *focus = shale_placement_window(server, server->model.now.focus);
	if (focus != NULL && focus->scene_tree != NULL) { /* a unit test can have none */
		const struct wlr_box *box =
		    shale_toplevel_subspace(focus) != NULL ? &focus->box : &focus->scratchpad_box;
		struct wlr_box part;
		if (!is_drawn(focus) ||
		    !wlr_box_intersection(&part, box, &server->mon->rectangle)) {
			shale_log_error("model: window %u has the focus and is not %s", focus->id,
					is_drawn(focus) ? "on its monitor" : "drawn");
			return false;
		}
	}
	struct shale_scratchpad_entry *entry;
	wl_list_for_each(entry, &server->scratchpad.entries, link) {
		uint32_t row = shale_id_row(entry->toplevel->id);
		if (is_drawn(entry->toplevel) != server->model.now.windows[row].visible) {
			shale_log_error("model: scratchpad window %u is %sdrawn, against core",
					entry->toplevel->id,
					is_drawn(entry->toplevel) ? "" : "not ");
			return false;
		}
	}
	return true;
}

bool shale_model_check(struct shale_server *server) {
	if (server->perf.frames_rendered > 0 && eglGetCurrentContext() == EGL_NO_CONTEXT) {
		shale_log_error("model: the context of the renderer is not current");
		return false;
	}
	if (!check_monitors(server)) {
		return false;
	}
	return check_focus(server) && check_drawn(server) && shale_placement_check(server);
}
