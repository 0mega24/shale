// SPDX-License-Identifier: BSD-2-Clause
#include <stdlib.h>
#include <string.h>
#include <wlr/types/wlr_ext_foreign_toplevel_list_v1.h>
#include <wlr/types/wlr_foreign_toplevel_management_v1.h>
#include <wlr/xwayland.h>

#include "shale.h"

static bool foreign_toplevel_update_output(struct shale_toplevel *toplevel) {
	if (toplevel == NULL || toplevel->foreign_handle == NULL) {
		return false;
	}
	bool changed = false;
	struct wlr_foreign_toplevel_handle_v1 *handle = toplevel->foreign_handle;
	struct wlr_foreign_toplevel_handle_v1_output *entry, *tmp;
	struct wlr_box box =
	    shale_toplevel_subspace(toplevel) ? toplevel->box : (struct wlr_box){0};
	bool visible = shale_toplevel_is_visible(toplevel);
	wl_list_for_each_safe(entry, tmp, &handle->outputs, link) {
		struct wlr_box ob, intersection;
		wlr_output_layout_get_box(toplevel->server->output_layout, entry->output, &ob);
		if (!visible || !wlr_box_intersection(&intersection, &box, &ob)) {
			wlr_foreign_toplevel_handle_v1_output_leave(handle, entry->output);
			changed = true;
		}
	}
	shale_for_each_monitor(m, toplevel->server) {
		struct wlr_box intersection, on = shale_monitor_box(toplevel->server, m);
		const struct shale_output *output = shale_monitor_output(toplevel->server, m);
		if (visible && output && wlr_box_intersection(&intersection, &box, &on)) {
			int entered = wl_list_length(&handle->outputs);
			wlr_foreign_toplevel_handle_v1_output_enter(handle, output->wlr_output);
			changed |= wl_list_length(&handle->outputs) != entered;
		}
	}
	return changed;
}

const char *shale_protocol_string(const char *s, char buf[SHALE_PROTOCOL_STRING_MAX + 1]) {
	if (s == NULL) {
		return "";
	}
	size_t len = strnlen(s, SHALE_PROTOCOL_STRING_MAX + 1);
	if (len <= SHALE_PROTOCOL_STRING_MAX) {
		return s;
	}
	len = SHALE_PROTOCOL_STRING_MAX;
	/* A continuation byte at s[len] means a character straddles the cut. */
	while (len > 0 && ((unsigned char)s[len] & 0xC0) == 0x80) {
		len--;
	}
	memcpy(buf, s, len);
	buf[len] = '\0';
	return buf;
}

static bool foreign_str_changed(const char *current, const char *next) {
	return current == NULL || strcmp(current, next) != 0;
}

/* wlroots sends title and app_id again whenever they are set, so set them only on a change. The
 * other setters ignore unchanged state. */
bool shale_foreign_toplevel_update(struct shale_toplevel *toplevel) {
	if (toplevel == NULL) {
		return false;
	}
	bool changed = false;
	char title_buf[SHALE_PROTOCOL_STRING_MAX + 1];
	char app_id_buf[SHALE_PROTOCOL_STRING_MAX + 1];
	const char *safe_title = shale_protocol_string(shale_toplevel_title(toplevel), title_buf);
	const char *safe_app_id =
	    shale_protocol_string(shale_toplevel_app_id(toplevel), app_id_buf);
	if (toplevel->foreign_handle != NULL) {
		uint32_t state = toplevel->foreign_handle->state;
		struct wlr_foreign_toplevel_handle_v1 *old_parent =
		    toplevel->foreign_handle->parent;
		if (foreign_str_changed(toplevel->foreign_handle->title, safe_title)) {
			changed = true;
			wlr_foreign_toplevel_handle_v1_set_title(toplevel->foreign_handle,
								 safe_title);
		}
		if (foreign_str_changed(toplevel->foreign_handle->app_id, safe_app_id)) {
			changed = true;
			wlr_foreign_toplevel_handle_v1_set_app_id(toplevel->foreign_handle,
								  safe_app_id);
		}
		wlr_foreign_toplevel_handle_v1_set_activated(
		    toplevel->foreign_handle,
		    shale_toplevel_is_focused(toplevel->server, toplevel));
		wlr_foreign_toplevel_handle_v1_set_fullscreen(
		    toplevel->foreign_handle, shale_toplevel_is_fullscreen(toplevel));
		wlr_foreign_toplevel_handle_v1_set_maximized(toplevel->foreign_handle,
							     toplevel->maximized);
		wlr_foreign_toplevel_handle_v1_set_minimized(toplevel->foreign_handle,
							     toplevel->minimized);
		struct shale_toplevel *parent = NULL;
		if (toplevel->xdg_toplevel && toplevel->xdg_toplevel->parent) {
			struct wlr_scene_tree *tree = toplevel->xdg_toplevel->parent->base->data;
			if (tree) {
				parent = tree->node.data;
			}
		} else if (toplevel->xwayland_surface && toplevel->xwayland_surface->parent) {
			parent = toplevel->xwayland_surface->parent->data;
		}
		wlr_foreign_toplevel_handle_v1_set_parent(toplevel->foreign_handle,
							  parent ? parent->foreign_handle : NULL);
		changed |= foreign_toplevel_update_output(toplevel);
		changed |= toplevel->foreign_handle->state != state ||
			   toplevel->foreign_handle->parent != old_parent;
	}
	if (toplevel->ext_foreign_handle != NULL &&
	    (foreign_str_changed(toplevel->ext_foreign_handle->title, safe_title) ||
	     foreign_str_changed(toplevel->ext_foreign_handle->app_id, safe_app_id))) {
		struct wlr_ext_foreign_toplevel_handle_v1_state state = {
		    .title = safe_title,
		    .app_id = safe_app_id,
		};
		wlr_ext_foreign_toplevel_handle_v1_update_state(toplevel->ext_foreign_handle,
								&state);
		changed = true;
	}
	return changed;
}

static void foreign_unlink_listeners(struct shale_toplevel *toplevel) {
	wl_list_remove(&toplevel->foreign_request_activate.link);
	wl_list_remove(&toplevel->foreign_request_close.link);
	wl_list_remove(&toplevel->foreign_request_fullscreen.link);
	wl_list_remove(&toplevel->foreign_request_maximize.link);
	wl_list_remove(&toplevel->foreign_request_minimize.link);
	wl_list_remove(&toplevel->foreign_handle_destroy.link);
}

static void ext_foreign_unlink_listener(struct shale_toplevel *toplevel) {
	wl_list_remove(&toplevel->ext_foreign_handle_destroy.link);
}

void shale_foreign_toplevel_destroy(struct shale_toplevel *toplevel) {
	if (toplevel == NULL) {
		return;
	}
	/* Detach listeners before handle destruction emits a signal. */
	if (toplevel->foreign_handle != NULL) {
		foreign_unlink_listeners(toplevel);
		wlr_foreign_toplevel_handle_v1_destroy(toplevel->foreign_handle);
		toplevel->foreign_handle = NULL;
	}
	if (toplevel->ext_foreign_handle != NULL) {
		ext_foreign_unlink_listener(toplevel);
		wlr_ext_foreign_toplevel_handle_v1_destroy(toplevel->ext_foreign_handle);
		toplevel->ext_foreign_handle = NULL;
	}
}

static void foreign_handle_destroy(struct wl_listener *listener, void *data) {
	(void)data;
	struct shale_toplevel *toplevel =
	    wl_container_of(listener, toplevel, foreign_handle_destroy);
	foreign_unlink_listeners(toplevel);
	toplevel->foreign_handle = NULL;
}

static void ext_foreign_handle_destroy(struct wl_listener *listener, void *data) {
	(void)data;
	struct shale_toplevel *toplevel =
	    wl_container_of(listener, toplevel, ext_foreign_handle_destroy);
	ext_foreign_unlink_listener(toplevel);
	toplevel->ext_foreign_handle = NULL;
}

static void foreign_request_activate(struct wl_listener *listener, void *data) {
	(void)data;
	struct shale_toplevel *toplevel =
	    wl_container_of(listener, toplevel, foreign_request_activate);
	struct wlr_foreign_toplevel_handle_v1_activated_event *event = data;
	if (event->seat == toplevel->server->seat) {
		shale_toplevel_activate_visible(toplevel);
		shale_focus_used(toplevel->server, shale_toplevel_surface(toplevel));
	}
	shale_foreign_toplevel_update(toplevel);
}

static void foreign_request_close(struct wl_listener *listener, void *data) {
	(void)data;
	struct shale_toplevel *toplevel =
	    wl_container_of(listener, toplevel, foreign_request_close);
	if (!toplevel->server->session_locked) {
		shale_toplevel_close(toplevel);
	}
}

static void foreign_request_fullscreen(struct wl_listener *listener, void *data) {
	struct shale_toplevel *toplevel =
	    wl_container_of(listener, toplevel, foreign_request_fullscreen);
	struct wlr_foreign_toplevel_handle_v1_fullscreen_event *event = data;
	if (!toplevel->server->session_locked) {
		shale_toplevel_request_fullscreen(toplevel, event->fullscreen, event->output);
	}
	shale_foreign_toplevel_update(toplevel);
}

static void foreign_request_maximize(struct wl_listener *listener, void *data) {
	struct shale_toplevel *toplevel =
	    wl_container_of(listener, toplevel, foreign_request_maximize);
	struct wlr_foreign_toplevel_handle_v1_maximized_event *event = data;
	if (!toplevel->server->session_locked) {
		shale_toplevel_set_maximized(toplevel, event->maximized);
	}
}

static void foreign_request_minimize(struct wl_listener *listener, void *data) {
	struct shale_toplevel *toplevel =
	    wl_container_of(listener, toplevel, foreign_request_minimize);
	struct wlr_foreign_toplevel_handle_v1_minimized_event *event = data;
	if (!toplevel->server->session_locked) {
		shale_toplevel_set_minimized(toplevel, event->minimized);
	}
}

void shale_foreign_toplevel_create(struct shale_toplevel *toplevel) {
	if (toplevel == NULL) {
		return;
	}
	if (toplevel->foreign_handle == NULL &&
	    toplevel->server->foreign_toplevel_manager != NULL) {
		toplevel->foreign_handle = wlr_foreign_toplevel_handle_v1_create(
		    toplevel->server->foreign_toplevel_manager);
		if (toplevel->foreign_handle != NULL) {
			toplevel->foreign_handle->data = toplevel;

			toplevel->foreign_request_activate.notify = foreign_request_activate;
			wl_signal_add(&toplevel->foreign_handle->events.request_activate,
				      &toplevel->foreign_request_activate);
			toplevel->foreign_request_close.notify = foreign_request_close;
			wl_signal_add(&toplevel->foreign_handle->events.request_close,
				      &toplevel->foreign_request_close);
			toplevel->foreign_request_fullscreen.notify = foreign_request_fullscreen;
			wl_signal_add(&toplevel->foreign_handle->events.request_fullscreen,
				      &toplevel->foreign_request_fullscreen);
			toplevel->foreign_request_maximize.notify = foreign_request_maximize;
			wl_signal_add(&toplevel->foreign_handle->events.request_maximize,
				      &toplevel->foreign_request_maximize);
			toplevel->foreign_request_minimize.notify = foreign_request_minimize;
			wl_signal_add(&toplevel->foreign_handle->events.request_minimize,
				      &toplevel->foreign_request_minimize);
			toplevel->foreign_handle_destroy.notify = foreign_handle_destroy;
			wl_signal_add(&toplevel->foreign_handle->events.destroy,
				      &toplevel->foreign_handle_destroy);
		}
	}
	if (toplevel->ext_foreign_handle == NULL &&
	    toplevel->server->ext_foreign_toplevel_list != NULL) {
		char title_buf[SHALE_PROTOCOL_STRING_MAX + 1];
		char app_id_buf[SHALE_PROTOCOL_STRING_MAX + 1];
		struct wlr_ext_foreign_toplevel_handle_v1_state state = {
		    .title = shale_protocol_string(shale_toplevel_title(toplevel), title_buf),
		    .app_id = shale_protocol_string(shale_toplevel_app_id(toplevel), app_id_buf),
		};
		toplevel->ext_foreign_handle = wlr_ext_foreign_toplevel_handle_v1_create(
		    toplevel->server->ext_foreign_toplevel_list, &state);
		if (toplevel->ext_foreign_handle != NULL) {
			toplevel->ext_foreign_handle->data = toplevel;
			toplevel->ext_foreign_handle_destroy.notify = ext_foreign_handle_destroy;
			wl_signal_add(&toplevel->ext_foreign_handle->events.destroy,
				      &toplevel->ext_foreign_handle_destroy);
		}
	}

	shale_foreign_toplevel_update(toplevel);
}
