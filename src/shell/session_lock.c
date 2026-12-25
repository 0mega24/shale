// SPDX-License-Identifier: BSD-2-Clause
#include <stdlib.h>
#include <string.h>
#include <wlr/backend/session.h>
#include <wlr/types/wlr_output.h>
#include <wlr/types/wlr_cursor.h>
#include <wlr/types/wlr_output_layout.h>
#include <wlr/types/wlr_seat.h>
#include <wlr/types/wlr_session_lock_v1.h>

#include "shale.h"
#include "render/fx/scene.h"

struct shale_session_lock_surface {
	struct wl_list link;
	struct shale_server *server;
	struct wlr_session_lock_surface_v1 *lock_surface;
	struct wlr_scene_tree *scene_tree;
	int configured_width, configured_height;
	struct wl_listener map;
	struct wl_listener unmap;
	struct wl_listener commit;
	struct wl_listener destroy;
};

static void configure_lock_surface(struct shale_session_lock_surface *surface);

void shale_session_lock_maybe_acknowledge(struct shale_server *server) {
	if (!server->session_locked || server->session_lock == NULL ||
	    server->session_lock_acknowledged) {
		return;
	}
	/* With another console on the monitors none of them shows a window. */
	bool shown = server->session == NULL || server->session->active;
	struct shale_output *output;
	wl_list_for_each(output, &server->outputs, link) {
		if (shown && output->wlr_output->enabled && !output->lock_presented) {
			return;
		}
	}
	server->session_lock_acknowledged = true;
	shale_events_changed(server, SHALE_EVENTS_SESSION);
	wlr_session_lock_v1_send_locked(server->session_lock);
}

static void lock_output_present(struct wl_listener *listener, void *data) {
	struct shale_output *output = wl_container_of(listener, output, lock_present);
	struct wlr_output_event_present *event = data;
	if (!output->server->session_locked || !output->lock_frame_pending || !event->presented ||
	    (int32_t)(event->commit_seq - output->lock_commit_seq) < 0) {
		return;
	}
	output->lock_frame_pending = false;
	if (!shale_context_works(output->wlr_output)) {
		return; /* the cover may not show: the next frame counts */
	}
	output->lock_presented = true;
	shale_session_lock_maybe_acknowledge(output->server);
}

void shale_session_lock_output_init(struct shale_output *output) {
	output->lock_present.notify = lock_output_present;
	wl_signal_add(&output->wlr_output->events.present, &output->lock_present);
}

void shale_session_lock_output_finish(struct shale_output *output) {
	wl_list_remove(&output->lock_present.link);
	if (output->lock_cover != NULL) {
		wlr_scene_node_destroy(&output->lock_cover->node);
		output->lock_cover = NULL;
	}
}

void shale_session_lock_output_update(struct shale_output *output) {
	struct shale_server *server = output->server;
	if (!server->session_locked || !output->wlr_output->enabled) {
		if (output->lock_cover != NULL) {
			wlr_scene_node_set_enabled(&output->lock_cover->node, false);
		}
		output->lock_presented = false;
		output->lock_frame_pending = false;
		return;
	}
	/* Mirrors have no logical scene output. Their render path presents
	 * black until the source has presented a lock-covered frame. */
	if (output->mirror_source != NULL) {
		if (output->lock_cover != NULL) {
			wlr_scene_node_set_enabled(&output->lock_cover->node, false);
		}
		return;
	}
	struct wlr_box box;
	wlr_output_layout_get_box(server->output_layout, output->wlr_output, &box);
	wlr_output_effective_resolution(output->wlr_output, &box.width, &box.height);
	box.width++; /* the size is rounded down: the last pixel can be half in the next one */
	box.height++;
	if (output->scene_output != NULL) {
		box.x = output->scene_output->x;
		box.y = output->scene_output->y;
	}
	bool changed = output->lock_cover == NULL || !output->lock_cover->node.enabled ||
		       output->lock_cover_box.x != box.x || output->lock_cover_box.y != box.y ||
		       output->lock_cover_box.width != box.width ||
		       output->lock_cover_box.height != box.height;
	if (output->lock_cover == NULL) {
		const float black[4] = {0.0f, 0.0f, 0.0f, 1.0f};
		output->lock_cover =
		    wlr_scene_rect_create(server->session_lock_tree, box.width, box.height, black);
		if (output->lock_cover == NULL) {
			shale_log_error("cannot allocate session-lock cover");
			abort();
		}
		wlr_scene_node_lower_to_bottom(&output->lock_cover->node);
	}
	wlr_scene_rect_set_size(output->lock_cover, box.width, box.height);
	wlr_scene_node_set_position(&output->lock_cover->node, box.x, box.y);
	wlr_scene_node_set_enabled(&output->lock_cover->node, true);
	if (changed) {
		output->lock_cover_box = box;
		output->lock_presented = false;
		output->lock_frame_pending = false;
		wlr_output_schedule_frame(output->wlr_output);
	}
	struct shale_session_lock_surface *surface;
	wl_list_for_each(surface, &server->session_lock_surfaces, link) {
		if (surface->lock_surface->output == output->wlr_output) {
			configure_lock_surface(surface);
		}
	}
}

bool shale_session_lock_surface_allowed(struct shale_server *server, struct wlr_surface *surface) {
	if (!server->session_locked) {
		return true;
	}
	if (surface == NULL) {
		return false;
	}
	struct wlr_surface *root = wlr_surface_get_root_surface(surface);
	struct shale_session_lock_surface *lock_surface;
	wl_list_for_each(lock_surface, &server->session_lock_surfaces, link) {
		if (lock_surface->lock_surface->surface == root && root->mapped) {
			return true;
		}
	}
	return false;
}

/* The arrow where no client sets a cursor. A lock with no mapped surface leaves the monitor black
 * (fail closed), so it shows no cursor either. */
void shale_session_lock_default_cursor(struct shale_server *server) {
	if (server->cursor == NULL || server->cursor_mgr == NULL) {
		return;
	}
	bool hidden = server->session_locked;
	struct shale_session_lock_surface *surface;
	wl_list_for_each(surface, &server->session_lock_surfaces, link) {
		if (surface->lock_surface->surface->mapped) {
			hidden = false;
			break;
		}
	}
	if (hidden) {
		shale_cursor_hide(server);
	} else {
		shale_cursor_set_xcursor(server, "default");
	}
}

static void clear_lock_input(struct shale_server *server) {
	shale_dnd_cancel(server);
	shale_transient_seats_update(server);
	shale_bindings_cancel(server);
	shale_reset_cursor_mode(server);
	server->suppress_grab_release = XKB_KEY_NoSymbol;
	shale_session_lock_default_cursor(server);
	shale_touch_cancel_all(server);
	shale_tablet_cancel_all(server);
	wlr_seat_pointer_end_grab(server->seat);
	wlr_seat_keyboard_end_grab(server->seat);
	wlr_seat_pointer_clear_focus(server->seat);
	shale_keyboard_enter(server, NULL);
	struct shale_keyboard *keyboard;
	wl_list_for_each(keyboard, &server->keyboards, link) {
		memset(keyboard->forwarded_keycodes, 0, sizeof(keyboard->forwarded_keycodes));
	}
	if (server->focused_toplevel != NULL) {
		shale_toplevel_set_activated(server->focused_toplevel, false);
		shale_border_update(server->focused_toplevel, false);
		server->focused_toplevel = NULL;
	}
}

static struct shale_output *
output_for_lock_surface(struct shale_server *server,
			struct wlr_session_lock_surface_v1 *lock_surface) {
	struct shale_output *output;
	wl_list_for_each(output, &server->outputs, link) {
		if (output->wlr_output == lock_surface->output) {
			return output;
		}
	}
	return NULL;
}

void shale_session_lock_restack(struct shale_server *server) {
	if (server == NULL || !server->session_locked || server->session_lock_tree == NULL) {
		return;
	}
	wlr_scene_node_raise_to_top(&shale_fx_layer(server, SHALE_FX_LOCK)->node);
	wlr_scene_node_raise_to_top(&server->session_lock_tree->node);
}

/* For the time of one frame. A live blur would also draw the windows that a cover hides. What else
 * asks the scene still finds them, as the order of the X11 windows does. */
void shale_session_lock_leave_out_windows(struct shale_server *server, bool out) {
	for (int i = 0; i < SHALE_FX_LOCK; i++) {
		shale_fx_layer(server, i)->node.enabled = !(out && server->session_locked);
	}
}

static void configure_lock_surface(struct shale_session_lock_surface *surface) {
	struct shale_output *output =
	    output_for_lock_surface(surface->server, surface->lock_surface);
	if (output == NULL || !output->wlr_output->enabled || output->scene_output == NULL) {
		return;
	}
	struct wlr_box box = {.x = output->scene_output->x, .y = output->scene_output->y};
	wlr_output_effective_resolution(output->wlr_output, &box.width, &box.height);
	if (surface->scene_tree != NULL) {
		wlr_scene_node_set_position(&surface->scene_tree->node, box.x, box.y);
	}
	if (box.width > 0 && box.height > 0 &&
	    (surface->configured_width != box.width || surface->configured_height != box.height)) {
		wlr_session_lock_surface_v1_configure(surface->lock_surface, box.width, box.height);
		surface->configured_width = box.width;
		surface->configured_height = box.height;
	}
}

void shale_session_lock_configure_all(struct shale_server *server) {
	struct shale_session_lock_surface *surface;
	wl_list_for_each(surface, &server->session_lock_surfaces, link) {
		surface->configured_width = surface->configured_height = 0;
		configure_lock_surface(surface);
	}
}

/* The password prompt belongs on the primary monitor. Mapping order would
 * otherwise hand focus to whichever lock surface mapped last. */
void shale_session_lock_focus_primary(struct shale_server *server) {
	if (!server->session_locked) {
		return;
	}
	const struct shale_output *primary =
	    shale_monitor_output(server, shale_primary_monitor(server));
	struct wlr_output *want = primary != NULL ? primary->wlr_output : NULL;
	struct shale_session_lock_surface *surface, *best = NULL;
	wl_list_for_each(surface, &server->session_lock_surfaces, link) {
		if (!surface->lock_surface->surface->mapped) {
			continue;
		}
		if (best == NULL || surface->lock_surface->output == want) {
			best = surface;
		}
	}
	if (best == NULL) {
		shale_keyboard_enter(server, NULL);
		return;
	}
	if (server->seat->keyboard_state.focused_surface != best->lock_surface->surface) {
		shale_keyboard_enter(server, best->lock_surface->surface);
	}
}

static void lock_surface_map(struct wl_listener *listener, void *data) {
	(void)data;
	struct shale_session_lock_surface *surface = wl_container_of(listener, surface, map);
	struct shale_server *server = surface->server;
	if (!server->session_locked) {
		return;
	}
	wlr_scene_node_set_enabled(&surface->scene_tree->node, true);
	struct shale_toplevel *prev_toplevel = server->focused_toplevel;
	if (prev_toplevel != NULL) {
		shale_toplevel_set_activated(prev_toplevel, false);
		shale_border_update(prev_toplevel, false);
	}
	server->focused_toplevel = NULL;
	shale_session_lock_focus_primary(server);
	shale_session_lock_restack(server);
	shale_session_lock_default_cursor(server);
}

static void lock_surface_unmap(struct wl_listener *listener, void *data) {
	(void)data;
	struct shale_session_lock_surface *surface = wl_container_of(listener, surface, unmap);
	if (surface->scene_tree != NULL) {
		wlr_scene_node_set_enabled(&surface->scene_tree->node, false);
	}
	if (surface->server->seat->keyboard_state.focused_surface ==
	    surface->lock_surface->surface) {
		shale_keyboard_enter(surface->server, NULL);
		shale_session_lock_focus_primary(surface->server);
	}
	shale_session_lock_default_cursor(surface->server);
}

static void lock_surface_commit(struct wl_listener *listener, void *data) {
	(void)data;
	struct shale_session_lock_surface *surface = wl_container_of(listener, surface, commit);
	configure_lock_surface(surface);
}

static void lock_surface_destroy(struct wl_listener *listener, void *data) {
	(void)data;
	struct shale_session_lock_surface *surface = wl_container_of(listener, surface, destroy);
	wl_list_remove(&surface->link);
	wl_list_remove(&surface->map.link);
	wl_list_remove(&surface->unmap.link);
	wl_list_remove(&surface->commit.link);
	wl_list_remove(&surface->destroy.link);
	if (surface->scene_tree != NULL) {
		wlr_scene_node_destroy(&surface->scene_tree->node);
	}
	struct shale_server *server = surface->server;
	bool had_focus =
	    server->seat->keyboard_state.focused_surface == surface->lock_surface->surface;
	free(surface);
	if (had_focus) {
		shale_keyboard_enter(server, NULL);
		shale_session_lock_focus_primary(server);
	}
}

static void session_lock_new_surface(struct wl_listener *listener, void *data) {
	struct shale_server *server = wl_container_of(listener, server, session_lock_new_surface);
	struct wlr_session_lock_surface_v1 *lock_surface = data;
	struct shale_session_lock_surface *surface = shale_xcalloc(1, sizeof(*surface));
	surface->server = server;
	surface->lock_surface = lock_surface;
	surface->scene_tree =
	    wlr_scene_subsurface_tree_create(server->session_lock_tree, lock_surface->surface);
	if (surface->scene_tree == NULL) {
		free(surface);
		return;
	}
	wlr_scene_node_set_enabled(&surface->scene_tree->node, false);
	wl_list_insert(&server->session_lock_surfaces, &surface->link);

	surface->map.notify = lock_surface_map;
	wl_signal_add(&lock_surface->surface->events.map, &surface->map);
	surface->unmap.notify = lock_surface_unmap;
	wl_signal_add(&lock_surface->surface->events.unmap, &surface->unmap);
	surface->commit.notify = lock_surface_commit;
	wl_signal_add(&lock_surface->surface->events.commit, &surface->commit);
	surface->destroy.notify = lock_surface_destroy;
	wl_signal_add(&lock_surface->events.destroy, &surface->destroy);

	configure_lock_surface(surface);
	shale_session_lock_restack(server);
}

static void session_lock_unlock(struct wl_listener *listener, void *data) {
	(void)data;
	struct shale_server *server = wl_container_of(listener, server, session_lock_unlock);
	clear_lock_input(server);
	server->session_locked = false;
	/* The monitors too: no window is suspended any more. */
	shale_events_changed(server, SHALE_EVENTS_SESSION | SHALE_EVENTS_MONITORS);
	shale_session_lock_default_cursor(server);
	wlr_scene_node_set_enabled(&server->session_lock_tree->node, false);
	struct shale_output *output;
	wl_list_for_each(output, &server->outputs, link) {
		shale_session_lock_output_update(output);
	}
	shale_toplevel_capture_set_locked(server, false);
	shale_refocus(server);
	shale_pointer_return(server);
	shale_pointer_schedule_lookup(server);
	shale_output_schedule_all_frames(server);
}

static void session_lock_destroy(struct wl_listener *listener, void *data) {
	(void)data;
	struct shale_server *server = wl_container_of(listener, server, session_lock_destroy);
	wl_list_remove(&server->session_lock_new_surface.link);
	wl_list_remove(&server->session_lock_unlock.link);
	wl_list_remove(&server->session_lock_destroy.link);
	server->session_lock = NULL;
	/* Client death is not an unlock. Covers and input policy stay active.
	 */
	if (server->session_locked) {
		clear_lock_input(server);
		shale_output_schedule_all_frames(server);
		shale_events_changed(server, SHALE_EVENTS_SESSION);
	}
}

static void new_session_lock(struct wl_listener *listener, void *data) {
	struct shale_server *server = wl_container_of(listener, server, new_session_lock);
	struct wlr_session_lock_v1 *lock = data;
	if (server->session_lock != NULL) {
		wlr_session_lock_v1_destroy(lock);
		return;
	}
	if (!server->session_locked) {
		server->locked_from =
		    shale_constraints_locked_place(server, &server->locked_from_place)
			? server->seat->pointer_state.focused_surface
			: NULL;
	}
	server->session_locked = true;
	shale_resizes_end(server);
	shale_drm_lease_lock(server);
	server->session_lock_acknowledged = false;
	/* The monitors too: each window is suspended. */
	shale_events_changed(server, SHALE_EVENTS_SESSION | SHALE_EVENTS_MONITORS);
	shale_overview_abort(server);
	shale_workspace_change_stop(server);
	shale_pick_place_cancel(server);
	clear_lock_input(server);
	shale_toplevel_capture_set_locked(server, true);
	wlr_scene_node_set_enabled(&server->session_lock_tree->node, true);
	server->session_lock = lock;
	server->session_lock_new_surface.notify = session_lock_new_surface;
	wl_signal_add(&lock->events.new_surface, &server->session_lock_new_surface);
	server->session_lock_unlock.notify = session_lock_unlock;
	wl_signal_add(&lock->events.unlock, &server->session_lock_unlock);
	server->session_lock_destroy.notify = session_lock_destroy;
	wl_signal_add(&lock->events.destroy, &server->session_lock_destroy);
	struct shale_output *output;
	wl_list_for_each(output, &server->outputs, link) {
		shale_zoom_off(output);
		shale_session_lock_output_update(output);
	}
	shale_session_lock_restack(server);
	shale_session_lock_maybe_acknowledge(server);
}

void shale_session_lock_init(struct shale_server *server) {
	wl_list_init(&server->session_lock_surfaces);
	server->session_lock_tree = wlr_scene_tree_create(shale_fx_layer(server, SHALE_FX_LOCK));
	if (server->session_lock_tree == NULL) {
		shale_log_error("cannot allocate session-lock scene");
		abort();
	}
	wlr_scene_node_set_enabled(&server->session_lock_tree->node, false);
	server->new_session_lock.notify = new_session_lock;
	wl_signal_add(&server->session_lock_manager->events.new_lock, &server->new_session_lock);
}

void shale_session_lock_finish(struct shale_server *server) {
	wl_list_remove(&server->new_session_lock.link);
}
