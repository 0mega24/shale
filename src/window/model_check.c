// SPDX-License-Identifier: BSD-2-Clause
#include "shale.h"

#include <wlr/render/egl.h>

/* Each check logs the first broken rule and returns false. */

static bool check_monitors(struct shale_server *server) {
	if (server->focused_monitor != 0 &&
	    !shale_monitor_has_place(server, server->focused_monitor)) {
		shale_log_error("model: focused monitor %u is away and has no subspace",
				server->focused_monitor);
		return false;
	}
	return true;
}

/* The keyboard is with the window that core says, or with none: a thumbnail, the lock or an X11
 * menu can have it. */
static bool check_focus(struct shale_server *server) {
	shale_id m = shale_placement_focused(server);
	if (m != 0 && m != server->focused_monitor) {
		shale_log_error("model: the focused monitor is not the one of core, %u", m);
		return false;
	}
	const struct shale_toplevel *focused = server->focused_toplevel;
	if (server->seat != NULL && focused != NULL && focused->id != 0 &&
	    focused->id != server->model.now.focus) {
		shale_log_error("model: window %u has the keyboard, against core", focused->id);
		return false;
	}
	return true;
}

static bool is_drawn(struct shale_toplevel *toplevel) {
	return shale_toplevel_is_visible(toplevel) && !shale_toplevel_hiding(toplevel);
}

static bool fill_changed(const struct shale_server *server) {
	for (uint32_t row = 0; row < server->window_count; row++) {
		const struct shale_toplevel *toplevel = server->windows[row];
		if (toplevel != NULL && toplevel->behind != shale_toplevel_is_behind(toplevel)) {
			return true;
		}
	}
	return false;
}

/* The window that has the focus in core is on its monitor for the user to see, and a scratchpad
 * window is drawn exactly while core shows it. */
static bool check_drawn(struct shale_server *server) {
	if (server->model.now.focus_monitor == 0 || server->session_locked) {
		return true;
	}
	struct shale_toplevel *focus = shale_placement_window(server, server->model.now.focus);
	if (focus != NULL && focus->scene_tree != NULL) { /* a unit test can have none */
		struct wlr_box part, on = shale_monitor_box(server, server->focused_monitor);
		if (!is_drawn(focus) || !wlr_box_intersection(&part, &focus->box, &on)) {
			shale_log_error("model: window %u has the focus and is not %s", focus->id,
					is_drawn(focus) ? "on its monitor" : "drawn");
			return false;
		}
	}
	struct shale_toplevel *waits;
	wl_list_for_each(waits, &server->capture_toplevels, capture_link) {
		/* Its animation ends the wait, so that it cannot hold its client for ever. */
		if (waits->resize.waits &&
		    (!waits->scene_tree->node.enabled || !waits->anim.active)) {
			shale_log_error("model: window %u waits and is %s", waits->id,
					waits->scene_tree->node.enabled ? "at rest" : "hidden");
			return false;
		}
	}
	if (fill_changed(server)) {
		shale_log_error("model: a tile did not follow a maximized one");
		return false;
	}
	struct shale_toplevel *scratch;
	wl_list_for_each(scratch, &server->scratchpad.windows, scratchpad_link) {
		if (is_drawn(scratch) != shale_placement_is_visible(scratch)) {
			shale_log_error("model: scratchpad window %u is %sdrawn, against core",
					scratch->id, is_drawn(scratch) ? "" : "not ");
			return false;
		}
		if (is_drawn(scratch) && scratch->scratchpad_monitor != server->focused_monitor) {
			shale_log_error("model: scratchpad window %u stayed on monitor %u",
					scratch->id, scratch->scratchpad_monitor);
			return false;
		}
	}
	return true;
}

bool shale_model_check(struct shale_server *server) {
	/* After a reset of the GPU there can be none for a while. */
	if (server->perf.frames_rendered > 0 && server->uploads.recovery == NULL &&
	    eglGetCurrentContext() == EGL_NO_CONTEXT) {
		shale_log_error("model: the context of the renderer is not current");
		return false;
	}
	if (!check_monitors(server)) {
		return false;
	}
	return check_focus(server) && check_drawn(server);
}
