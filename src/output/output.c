// SPDX-License-Identifier: BSD-2-Clause
/* An output comes and goes, also with a switch of the VT, and has its place in the layout. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <wlr/backend.h>
#include <wlr/backend/headless.h>
#include <wlr/backend/session.h>
#include <wlr/render/allocator.h>
#include <wlr/render/swapchain.h>
#include <wlr/render/wlr_renderer.h>
#include <wlr/types/wlr_output.h>
#include <wlr/types/wlr_output_layout.h>

#include "shale.h"

void shale_output_handle_session_resume(struct shale_server *server) {
	server->session_resume_idle = NULL;

	/* A connected monitor without an output now left while another console was active. */
	shale_id monitor = shale_monitor_next_placed(server, 0, true);
	while (monitor != 0) {
		shale_id next = shale_monitor_next_placed(server, monitor, true);
		if (shale_monitor_output(server, monitor) == NULL &&
		    shale_monitor_live(server, monitor)) {
			shale_events_changed(server,
					     SHALE_EVENTS_MONITORS | SHALE_EVENTS_SUBSPACES);
			shale_log_info("session resume: monitor %s did not reconnect; "
				       "treating it as unplugged",
				       shale_monitor_identity(server, monitor));
			shale_monitor_unbind_output(server, monitor);
		}
		monitor = next;
	}
	shale_output_management_update(server);
}

static void handle_session_resume(void *data) { shale_output_handle_session_resume(data); }

static void handle_session_active(struct wl_listener *listener, void *data) {
	(void)data;
	struct shale_server *server = wl_container_of(listener, server, session_active);
	if (!server->session->active) {
		if (server->session_resume_idle != NULL) {
			wl_event_source_remove(server->session_resume_idle);
			server->session_resume_idle = NULL;
		}
		shale_log_info("session inactive: keeping each monitor's subspaces "
			       "for the VT switch");
		shale_session_lock_maybe_acknowledge(server);
		return;
	}

	shale_log_info("the session is active again, and the kernel has new monitors");
	if (server->session_resume_idle == NULL) {
		server->session_resume_idle = wl_event_loop_add_idle(
		    wl_display_get_event_loop(server->wl_display), handle_session_resume, server);
	}
}

struct shale_output *shale_output_from_wlr(struct shale_server *server,
					   const struct wlr_output *wlr_output) {
	struct shale_output *output;
	wl_list_for_each(output, &server->outputs, link) {
		if (output->wlr_output == wlr_output) {
			return output;
		}
	}
	return NULL;
}

/* Also while it sleeps, by idle or by a power client: then it keeps its monitor and its windows.
 */
bool shale_output_in_use(const struct shale_output *output) {
	return output->wlr_output->enabled || output->monitor != 0 || output->mirror_source != NULL;
}

/* The kernel can refuse a monitor for a moment, and the next input tries again. A window that gets
 * no buffer never will. */
bool shale_output_none_draws(const struct shale_server *server) {
	const struct shale_output *output;
	wl_list_for_each(output, &server->outputs, link) {
		if (server->session != NULL || output->wlr_output->enabled ||
		    wlr_output_is_headless(output->wlr_output)) {
			return false;
		}
	}
	return !wl_list_empty(&server->outputs);
}

void shale_output_update_monitor_rect(struct shale_server *server, struct shale_output *output) {
	if (output->monitor == 0) {
		return;
	}
	struct wlr_box rect;
	wlr_output_layout_get_box(server->output_layout, output->wlr_output, &rect);
	shale_placement_move_monitor(server, output->monitor, rect);
	shale_events_changed(server, SHALE_EVENTS_MONITORS);
	shale_fx_blur_output_update(output);
	shale_session_lock_output_update(output);
	shale_placement_set_area(server, output->monitor, rect);
	shale_layer_configure_all(server);
	shale_placement_relayout(server); /* a row can break in two, or two become one */
	shale_output_management_update(server);
}

static void output_request_state(struct wl_listener *listener, void *data) {
	struct shale_output *output = wl_container_of(listener, output, request_state);
	const struct wlr_output_event_request_state *event = data;
	wlr_output_commit_state(output->wlr_output, event->state);
	shale_output_update_monitor_rect(output->server, output);
}

static void output_destroy(struct wl_listener *listener, void *data) {
	struct shale_output *output = wl_container_of(listener, output, destroy);
	(void)data;
	/* First: each step below can show a window. A surface that enters the output now would keep
	 * its listeners on it, because this signal does not reach listeners added while it runs. */
	if (output->scene_output != NULL) {
		wlr_scene_output_destroy(output->scene_output);
		output->scene_output = NULL;
	}
	shale_overview_abort(output->server);
	shale_fx_blur_output_destroy(output);
	if (output->power_overlay != NULL) {
		wlr_scene_node_destroy(&output->power_overlay->node);
	}
	shale_session_lock_output_finish(output);
	shale_mirror_output_finish(output);
	shale_private_output_finish(output);
	shale_last_pass_finish(output);

	if (output->monitor != 0 &&
	    shale_monitor_output(output->server, output->monitor) == output) {
		shale_id monitor = output->monitor;
		if (output->server->session != NULL && !output->server->session->active) {
			/* VT suspension destroys wlr_output objects but not
			 * logical monitors; resume reconciliation handles
			 * missing connectors. */
			output->monitor = 0;
			shale_events_changed(output->server,
					     SHALE_EVENTS_MONITORS | SHALE_EVENTS_SUBSPACES);
			shale_log_debug("monitor %s suspended; preserving monitor %s",
					output->wlr_output->name,
					shale_monitor_identity(output->server, monitor));
		} else {
			shale_monitor_unbind_output(output->server, monitor);
		}
	}
	shale_output_frame_finish(output);
	wl_list_remove(&output->request_state.link);
	wl_list_remove(&output->destroy.link);
	wl_list_remove(&output->link);
	struct shale_server *server = output->server;
	free(output);
	shale_mirror_update_all(server); /* what showed it can have another source */
	shale_mirror_update_overlap(server);
	shale_session_lock_maybe_acknowledge(server);
	shale_output_management_update(server);
}

/* wlroots numbers headless outputs from a counter that never goes back, so a headless monitor
 * that leaves and returns would get a new identity. The lowest free number keeps it, which lets
 * the contract tests reach the reconnect paths. */
static void name_headless_output(struct shale_server *server, struct wlr_output *wlr_output) {
	char name[32];
	for (int n = 1;; n++) {
		snprintf(name, sizeof(name), "HEADLESS-%d", n);
		bool taken = false;
		struct shale_output *output;
		wl_list_for_each(output, &server->outputs, link) {
			if (strcmp(output->wlr_output->name, name) == 0) {
				taken = true;
				break;
			}
		}
		if (!taken) {
			break;
		}
	}
	wlr_output_set_name(wlr_output, name);
}

static void server_new_output(struct wl_listener *listener, void *data) {
	struct shale_server *server = wl_container_of(listener, server, new_output);
	struct wlr_output *wlr_output = data;
	if (wlr_output_is_headless(wlr_output)) {
		name_headless_output(server, wlr_output);
	}
	if (shale_drm_lease_offer(server, wlr_output)) {
		return;
	}
	if (!shale_syncobj_output_allowed(server, wlr_output)) {
		shale_log_error("monitor %s lacks timelines required by active "
				"explicit synchronization",
				wlr_output->name);
		return;
	}

	wlr_output_init_render(wlr_output, server->allocator, server->renderer);
	/* A headless output offers a hardware cursor with no size limit, so wlroots renders the
	 * cursor into a buffer of the cursor's own size (10x16) from the udmabuf allocator, and
	 * llvmpipe writes past its end. The fake cursor plane shows nowhere: draw it in the
	 * frame. */
	if (wlr_output_is_headless(wlr_output)) {
		wlr_output_lock_software_cursors(wlr_output, true);
	}

	struct wlr_output_state state;
	wlr_output_state_init(&state);
	wlr_output_state_set_enabled(&state, true);

	struct wlr_output_mode *mode = wlr_output_preferred_mode(wlr_output);
	if (mode != NULL) {
		wlr_output_state_set_mode(&state, mode);
	}

	bool lit = wlr_output_commit_state(wlr_output, &state);
	wlr_output_state_finish(&state);

	struct shale_output *output = shale_xcalloc(1, sizeof(*output));
	output->wlr_output = wlr_output;
	output->server = server;
	if (!lit) { /* no renderer after a reset of the GPU, or the kernel refuses */
		output->wake_failed = true;
		output->wake_tried_ms = shale_now_msec();
		if (mode != NULL) { /* it cannot light up without one */
			output->wake_width = mode->width;
			output->wake_height = mode->height;
			output->wake_refresh_mhz = mode->refresh;
		}
	}

	shale_output_frame_init(output);

	output->request_state.notify = output_request_state;
	wl_signal_add(&wlr_output->events.request_state, &output->request_state);

	output->destroy.notify = output_destroy;
	wl_signal_add(&wlr_output->events.destroy, &output->destroy);

	wl_list_insert(&server->outputs, &output->link);
	shale_session_lock_output_init(output);
	shale_last_pass_init(output); /* the others get its straight picture, so it comes first */
	shale_mirror_output_init(output); /* it shows the frame, so it comes before private.c */
	shale_private_output_init(output);

	shale_fx_cursor_plane(wlr_output); /* the layout shows the pointer on it */
	struct wlr_output_layout_output *l_output =
	    wlr_output_layout_add_auto(server->output_layout, wlr_output);
	output->scene_output = wlr_scene_output_create(server->scene, wlr_output);
	wlr_scene_output_layout_add_output(server->scene_layout, l_output, output->scene_output);
	shale_zoom_monitors_changed(server);
	struct wlr_box rect;
	wlr_output_layout_get_box(server->output_layout, wlr_output, &rect);
	shale_monitor_attach_output(server, output, wlr_output->name, rect);
	struct shale_output_config config;
	char err[256];
	if (shale_lua_output_config(output, &config) &&
	    !shale_output_configure(server, output, &config, err, sizeof(err))) {
		char identity[SHALE_MONITOR_IDENTITY_SIZE];
		shale_output_identity_string(wlr_output, identity, sizeof(identity));
		shale_config_report_error(server, "monitor('%s'): %s", identity, err);
	}
	shale_lua_output_bound(output);
	shale_fx_blur_output_create(output);

	if (output->monitor != 0) {
		shale_monitors_place(server);
	}

	shale_layer_configure_all(server);
	shale_tree_relayout_monitor(server, output->monitor);
	shale_session_lock_output_update(output);
	shale_mirror_update_all(server);
	/* A default-profile output may never call the reconfiguration path.
	 * Publish it immediately so newly bound output managers see heads. */
	shale_output_management_update(server);
}

/* wlroots re-places auto-positioned outputs when another output moves; follow every one. */
static void handle_output_layout_change(struct wl_listener *listener, void *data) {
	(void)data;
	struct shale_server *server = wl_container_of(listener, server, output_layout_change);
	struct shale_output *output;
	wl_list_for_each(output, &server->outputs, link) {
		if (output->monitor == 0 ||
		    wlr_output_layout_get(server->output_layout, output->wlr_output) == NULL) {
			continue;
		}
		struct wlr_box box, old = shale_monitor_box(server, output->monitor);
		wlr_output_layout_get_box(server->output_layout, output->wlr_output, &box);
		if (!wlr_box_equal(&box, &old)) {
			shale_output_update_monitor_rect(server, output);
		}
	}
	shale_zoom_monitors_changed(server);
}

void shale_output_init(struct shale_server *server) {
	server->zoom.level = server->zoom.to = 1;
	server->output_layout_change.notify = handle_output_layout_change;
	wl_signal_add(&server->output_layout->events.change, &server->output_layout_change);
	server->new_output.notify = server_new_output;
	wl_signal_add(&server->backend->events.new_output, &server->new_output);
	if (server->session != NULL) {
		server->session_active.notify = handle_session_active;
		wl_signal_add(&server->session->events.active, &server->session_active);
		server->session_listener_attached = true;
	}
}

void shale_output_put_primary_first(struct shale_server *server) {
	shale_id primary = shale_primary_monitor(server);
	struct shale_output *output;
	wl_list_for_each_reverse(output, &server->outputs, link) { /* the oldest one first */
		if (output->monitor != primary && output->wlr_output->global != NULL) {
			wlr_output_destroy_global(output->wlr_output);
			wlr_output_create_global(output->wlr_output, server->wl_display);
		}
	}
}

void shale_output_finish(struct shale_server *server) {
	if (server->session_resume_idle != NULL) {
		wl_event_source_remove(server->session_resume_idle);
		server->session_resume_idle = NULL;
	}
	if (server->session_listener_attached) {
		wl_list_remove(&server->session_active.link);
		server->session_listener_attached = false;
	}
	wl_list_remove(&server->new_output.link);
	wl_list_remove(&server->output_layout_change.link);
}
