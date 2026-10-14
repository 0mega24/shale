#include <wlr/types/wlr_cursor.h>
#include <wlr/types/wlr_idle_notify_v1.h>
#include <wlr/types/wlr_input_device.h>
#include <wlr/types/wlr_seat.h>
#include <wlr/types/wlr_tablet_tool.h>
#include <wlr/types/wlr_tablet_v2.h>

#include "shale.h"

static void tablet_tool_destroy(struct wl_listener *listener, void *data) {
	(void)data;
	struct shale_tablet_tool *tool =
	    wl_container_of(listener, tool, destroy);
	wl_list_remove(&tool->destroy.link);
	wl_list_remove(&tool->link);
	tool->wlr_tool->data = NULL;
	free(tool);
}

static struct shale_tablet_tool *
tablet_tool_for(struct shale_server *server, struct shale_tablet *tablet,
		struct wlr_tablet_tool *wlr_tool) {
	(void)tablet;
	if (wlr_tool->data != NULL) {
		return wlr_tool->data;
	}

	struct shale_tablet_tool *tool = shale_xcalloc(1, sizeof(*tool));
	tool->wlr_tool = wlr_tool;
	wl_list_insert(&server->tablet_tools, &tool->link);
	if (server->tablet_manager != NULL) {
		tool->tool_v2 = wlr_tablet_tool_create(server->tablet_manager,
						       server->seat, wlr_tool);
	}
	tool->destroy.notify = tablet_tool_destroy;
	wl_signal_add(&wlr_tool->events.destroy, &tool->destroy);
	wlr_tool->data = tool;
	return tool;
}

static struct shale_tablet *tablet_find(struct shale_server *server,
					struct wlr_tablet *wlr_tablet) {
	struct shale_tablet *tablet;
	wl_list_for_each(tablet, &server->tablets, link) {
		if (tablet->wlr_tablet == wlr_tablet) {
			return tablet;
		}
	}
	return NULL;
}

static void cursor_tablet_tool_proximity(struct wl_listener *listener,
					 void *data) {
	struct shale_server *server =
	    wl_container_of(listener, server, cursor_tablet_tool_proximity);
	struct wlr_tablet_tool_proximity_event *event = data;
	if (server->session_locked) {
		return;
	}

	struct shale_tablet *tablet = tablet_find(server, event->tablet);
	if (tablet == NULL || tablet->tablet_v2 == NULL) {
		return;
	}
	struct shale_tablet_tool *tool =
	    tablet_tool_for(server, tablet, event->tool);
	if (tool->tool_v2 == NULL) {
		return;
	}

	if (server->idle_notifier != NULL) {
		wlr_idle_notifier_v1_notify_activity(server->idle_notifier,
						     server->seat);
	}
	shale_idle_notify_activity(server);

	if (event->state == WLR_TABLET_TOOL_PROXIMITY_OUT) {
		wlr_tablet_v2_tablet_tool_notify_proximity_out(tool->tool_v2);
		return;
	}

	double lx, ly;
	wlr_cursor_absolute_to_layout_coords(
	    server->cursor, &event->tablet->base, event->x, event->y, &lx, &ly);
	double sx, sy;
	struct wlr_surface *surface = NULL;
	shale_desktop_toplevel_at(server, lx, ly, &surface, &sx, &sy);
	if (surface == NULL ||
	    !wlr_surface_accepts_tablet_v2(surface, tablet->tablet_v2)) {
		return;
	}

	wlr_tablet_v2_tablet_tool_notify_proximity_in(
	    tool->tool_v2, tablet->tablet_v2, surface);
	wlr_tablet_v2_tablet_tool_notify_motion(tool->tool_v2, sx, sy);
}

static void cursor_tablet_tool_axis(struct wl_listener *listener, void *data) {
	struct shale_server *server =
	    wl_container_of(listener, server, cursor_tablet_tool_axis);
	struct wlr_tablet_tool_axis_event *event = data;
	if (server->session_locked) {
		return;
	}

	struct shale_tablet *tablet = tablet_find(server, event->tablet);
	if (tablet == NULL || tablet->tablet_v2 == NULL) {
		return;
	}
	struct shale_tablet_tool *tool =
	    tablet_tool_for(server, tablet, event->tool);
	if (tool->tool_v2 == NULL) {
		return;
	}

	if (server->idle_notifier != NULL) {
		wlr_idle_notifier_v1_notify_activity(server->idle_notifier,
						     server->seat);
	}
	shale_idle_notify_activity(server);

	if (event->updated_axes &
	    (WLR_TABLET_TOOL_AXIS_X | WLR_TABLET_TOOL_AXIS_Y)) {
		double lx, ly;
		wlr_cursor_absolute_to_layout_coords(
		    server->cursor, &event->tablet->base, event->x, event->y,
		    &lx, &ly);
		double sx, sy;
		struct wlr_surface *surface = NULL;
		shale_desktop_toplevel_at(server, lx, ly, &surface, &sx, &sy);
		if (surface != NULL) {
			wlr_tablet_v2_tablet_tool_notify_motion(tool->tool_v2,
								sx, sy);
		}
	}
	if (event->updated_axes & WLR_TABLET_TOOL_AXIS_PRESSURE) {
		wlr_tablet_v2_tablet_tool_notify_pressure(tool->tool_v2,
							  event->pressure);
	}
	if (event->updated_axes & WLR_TABLET_TOOL_AXIS_DISTANCE) {
		wlr_tablet_v2_tablet_tool_notify_distance(tool->tool_v2,
							  event->distance);
	}
	if (event->updated_axes &
	    (WLR_TABLET_TOOL_AXIS_TILT_X | WLR_TABLET_TOOL_AXIS_TILT_Y)) {
		wlr_tablet_v2_tablet_tool_notify_tilt(
		    tool->tool_v2, event->tilt_x, event->tilt_y);
	}
	if (event->updated_axes & WLR_TABLET_TOOL_AXIS_ROTATION) {
		wlr_tablet_v2_tablet_tool_notify_rotation(tool->tool_v2,
							  event->rotation);
	}
}

static void cursor_tablet_tool_tip(struct wl_listener *listener, void *data) {
	struct shale_server *server =
	    wl_container_of(listener, server, cursor_tablet_tool_tip);
	struct wlr_tablet_tool_tip_event *event = data;
	if (server->session_locked) {
		return;
	}

	struct shale_tablet *tablet = tablet_find(server, event->tablet);
	if (tablet == NULL || tablet->tablet_v2 == NULL) {
		return;
	}
	struct shale_tablet_tool *tool =
	    tablet_tool_for(server, tablet, event->tool);
	if (tool->tool_v2 == NULL) {
		return;
	}

	if (event->state == WLR_TABLET_TOOL_TIP_DOWN) {
		wlr_tablet_v2_tablet_tool_notify_down(tool->tool_v2);
		wlr_tablet_tool_v2_start_implicit_grab(tool->tool_v2);
	} else {
		wlr_tablet_v2_tablet_tool_notify_up(tool->tool_v2);
	}
}

static void cursor_tablet_tool_button(struct wl_listener *listener,
				      void *data) {
	struct shale_server *server =
	    wl_container_of(listener, server, cursor_tablet_tool_button);
	struct wlr_tablet_tool_button_event *event = data;
	if (server->session_locked) {
		return;
	}

	struct shale_tablet *tablet = tablet_find(server, event->tablet);
	if (tablet == NULL || tablet->tablet_v2 == NULL) {
		return;
	}
	struct shale_tablet_tool *tool =
	    tablet_tool_for(server, tablet, event->tool);
	if (tool->tool_v2 == NULL) {
		return;
	}

	enum zwp_tablet_pad_v2_button_state state =
	    event->state == WLR_BUTTON_PRESSED
		? ZWP_TABLET_PAD_V2_BUTTON_STATE_PRESSED
		: ZWP_TABLET_PAD_V2_BUTTON_STATE_RELEASED;
	wlr_tablet_v2_tablet_tool_notify_button(tool->tool_v2, event->button,
						state);
	wlr_tablet_tool_v2_start_implicit_grab(tool->tool_v2);
}

static void tablet_handle_destroy(struct wl_listener *listener, void *data) {
	(void)data;
	struct shale_tablet *tablet =
	    wl_container_of(listener, tablet, destroy);
	wl_list_remove(&tablet->link);
	wl_list_remove(&tablet->destroy.link);
	free(tablet);
}

void shale_tablet_new_input(struct shale_server *server,
			    struct wlr_input_device *device) {
	wlr_cursor_attach_input_device(server->cursor, device);

	struct shale_tablet *tablet = shale_xcalloc(1, sizeof(*tablet));
	tablet->server = server;
	tablet->wlr_tablet = wlr_tablet_from_input_device(device);
	if (server->tablet_manager != NULL) {
		tablet->tablet_v2 = wlr_tablet_create(server->tablet_manager,
						      server->seat, device);
	}
	tablet->destroy.notify = tablet_handle_destroy;
	wl_signal_add(&device->events.destroy, &tablet->destroy);
	wl_list_insert(&server->tablets, &tablet->link);
}

void shale_tablet_init(struct shale_server *server) {
	wl_list_init(&server->tablets);
	wl_list_init(&server->tablet_tools);

	server->cursor_tablet_tool_axis.notify = cursor_tablet_tool_axis;
	wl_signal_add(&server->cursor->events.tablet_tool_axis,
		      &server->cursor_tablet_tool_axis);
	server->cursor_tablet_tool_proximity.notify =
	    cursor_tablet_tool_proximity;
	wl_signal_add(&server->cursor->events.tablet_tool_proximity,
		      &server->cursor_tablet_tool_proximity);
	server->cursor_tablet_tool_tip.notify = cursor_tablet_tool_tip;
	wl_signal_add(&server->cursor->events.tablet_tool_tip,
		      &server->cursor_tablet_tool_tip);
	server->cursor_tablet_tool_button.notify = cursor_tablet_tool_button;
	wl_signal_add(&server->cursor->events.tablet_tool_button,
		      &server->cursor_tablet_tool_button);
}

void shale_tablet_cancel_all(struct shale_server *server) {
	struct shale_tablet_tool *tool;
	wl_list_for_each(tool, &server->tablet_tools, link) {
		if (tool->tool_v2 != NULL) {
			wlr_tablet_tool_v2_end_grab(tool->tool_v2);
			wlr_tablet_v2_tablet_tool_notify_proximity_out(
			    tool->tool_v2);
		}
	}
}

void shale_tablet_finish(struct shale_server *server) {
	wl_list_remove(&server->cursor_tablet_tool_axis.link);
	wl_list_remove(&server->cursor_tablet_tool_proximity.link);
	wl_list_remove(&server->cursor_tablet_tool_tip.link);
	wl_list_remove(&server->cursor_tablet_tool_button.link);
}
