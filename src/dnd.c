#include <stdlib.h>
#include <wlr/types/wlr_data_device.h>
#include "shale.h"

struct shale_dnd {
	struct shale_server *server;
	struct wlr_drag *drag;
	struct wlr_scene_tree *icon;
	struct wl_listener request, destroy, icon_destroy;
	double x, y;
};
struct wlr_scene_node *shale_dnd_scene_at(struct shale_server *s, double lx,
					  double ly, double *sx, double *sy) {
	/* Hit-testing runs synchronously on the compositor thread. Temporarily
	 * omit drag visuals without damaging/reconfiguring the rendered scene.
	 */
	struct wlr_scene_tree *icon = s->dnd ? s->dnd->icon : NULL;
	struct wlr_scene_tree *window = s->dnd_toplevel_tree;
	bool icon_enabled = icon && icon->node.enabled;
	bool window_enabled = window && window->node.enabled;
	if (icon)
		icon->node.enabled = false;
	if (window)
		window->node.enabled = false;
	struct wlr_scene_node *node =
	    wlr_scene_node_at(&s->scene->tree.node, lx, ly, sx, sy);
	if (icon)
		icon->node.enabled = icon_enabled;
	if (window)
		window->node.enabled = window_enabled;
	return node;
}
void shale_dnd_position(struct shale_server *s, double *x, double *y) {
	if (s->dnd && s->dnd->drag &&
	    s->dnd->drag->grab_type == WLR_DRAG_GRAB_KEYBOARD_TOUCH) {
		*x = s->dnd->x;
		*y = s->dnd->y;
	} else {
		*x = s->cursor->x;
		*y = s->cursor->y;
	}
}
void shale_dnd_update(struct shale_server *s) {
	struct shale_dnd *dnd = s->dnd;
	if (!dnd || !dnd->drag)
		return;
	if (s->session_locked || s->overview.phase != SHALE_OVERVIEW_HIDDEN ||
	    s->easymotion.active) {
		shale_dnd_cancel(s);
		return;
	}
	shale_toplevel_drag_update(s);
	double x, y;
	shale_dnd_position(s, &x, &y);
	if (dnd->icon)
		wlr_scene_node_set_position(&dnd->icon->node, x, y);
}
bool shale_dnd_touch_motion(struct shale_server *s, uint32_t time, int32_t id,
			    double lx, double ly) {
	if (!s->dnd || !s->dnd->drag)
		return false;
	struct wlr_drag *drag = s->dnd->drag;
	double sx, sy;
	struct wlr_surface *surface = NULL;
	shale_desktop_toplevel_at(s, lx, ly, &surface, &sx, &sy);
	if (drag->grab_type == WLR_DRAG_GRAB_KEYBOARD_TOUCH &&
	    drag->grab_touch_id == id) {
		s->dnd->x = lx;
		s->dnd->y = ly;
		if (surface)
			wlr_seat_touch_point_focus(s->seat, surface, time, id,
						   sx, sy);
		else
			wlr_seat_touch_point_clear_focus(s->seat, time, id);
		wlr_seat_touch_notify_motion(s->seat, time, id, sx, sy);
	} else if (drag->grab_type == WLR_DRAG_GRAB_KEYBOARD_POINTER) {
		wlr_cursor_warp_closest(s->cursor, NULL, lx, ly);
		if (surface)
			wlr_seat_pointer_notify_enter(s->seat, surface, sx, sy);
		else
			wlr_seat_pointer_notify_clear_focus(s->seat);
		wlr_seat_pointer_notify_motion(s->seat, time, sx, sy);
	} else
		return false;
	shale_dnd_update(s);
	return true;
}
static void icon_destroyed(struct wl_listener *listener, void *data) {
	(void)data;
	struct shale_dnd *dnd = wl_container_of(listener, dnd, icon_destroy);
	wl_list_remove(&dnd->icon_destroy.link);
	dnd->icon = NULL;
}
static void destroyed(struct wl_listener *listener, void *data) {
	(void)data;
	struct shale_dnd *dnd = wl_container_of(listener, dnd, destroy);
	wl_list_remove(&dnd->destroy.link);
	dnd->drag = NULL;
	if (dnd->icon)
		wlr_scene_node_destroy(&dnd->icon->node);
}
void shale_dnd_cancel(struct shale_server *s) {
	if (!s->dnd || !s->dnd->drag)
		return;
	struct wlr_drag *drag = s->dnd->drag;
	if (drag->source)
		wlr_data_source_destroy(drag->source);
	else
		drag->keyboard_grab.interface->cancel(&drag->keyboard_grab);
}
static void requested(struct wl_listener *listener, void *data) {
	struct shale_dnd *dnd = wl_container_of(listener, dnd, request);
	struct shale_server *s = dnd->server;
	struct wlr_seat_request_start_drag_event *event = data;
	struct wlr_touch_point *point = NULL;
	bool allowed =
	    !s->session_locked && s->cursor_mode == SHALE_CURSOR_PASSTHROUGH &&
	    s->overview.phase == SHALE_OVERVIEW_HIDDEN && !s->easymotion.active;
	bool pointer = allowed && wlr_seat_validate_pointer_grab_serial(
				      s->seat, event->origin, event->serial);
	bool touch = !pointer && allowed &&
		     wlr_seat_validate_touch_grab_serial(s->seat, event->origin,
							 event->serial, &point);
	if (!pointer && !touch) {
		if (event->drag->source)
			wlr_data_source_destroy(event->drag->source);
		else
			event->drag->keyboard_grab.interface->cancel(
			    &event->drag->keyboard_grab);
		return;
	}
	shale_constraints_release(s);
	shale_gestures_cancel(s);
	shale_dnd_cancel(s);
	dnd->drag = event->drag;
	dnd->destroy.notify = destroyed;
	wl_signal_add(&dnd->drag->events.destroy, &dnd->destroy);
	if (dnd->drag->icon && s->scene) {
		dnd->icon = wlr_scene_drag_icon_create(
		    shale_fx_layer(s, SHALE_FX_UI), dnd->drag->icon);
		if (dnd->icon) {
			dnd->icon_destroy.notify = icon_destroyed;
			wl_signal_add(&dnd->icon->node.events.destroy,
				      &dnd->icon_destroy);
		}
	}
	if (pointer)
		wlr_seat_start_pointer_drag(s->seat, dnd->drag, event->serial);
	else
		wlr_seat_start_touch_drag(s->seat, dnd->drag, event->serial,
					  point);
	shale_dnd_update(s);
}
bool shale_dnd_init(struct shale_server *s) {
	struct shale_dnd *dnd = shale_xcalloc(1, sizeof(*dnd));
	dnd->server = s;
	s->dnd = dnd;
	dnd->request.notify = requested;
	wl_signal_add(&s->seat->events.request_start_drag, &dnd->request);
	return true;
}
void shale_dnd_finish(struct shale_server *s) {
	if (!s->dnd)
		return;
	shale_dnd_cancel(s);
	wl_list_remove(&s->dnd->request.link);
	free(s->dnd);
	s->dnd = NULL;
}
