// SPDX-License-Identifier: BSD-2-Clause
#include <libinput.h>
#include <linux/input-event-codes.h>
#include <math.h>
#include <string.h>
#include <wlr/backend/libinput.h>
#include <wlr/types/wlr_cursor.h>
#include <wlr/types/wlr_idle_notify_v1.h>
#include <wlr/types/wlr_input_device.h>
#include <wlr/types/wlr_seat.h>
#include <wlr/types/wlr_tablet_pad.h>
#include <wlr/types/wlr_tablet_tool.h>
#include <wlr/types/wlr_tablet_v2.h>
#include "shale.h"

struct shale_tablet_pad {
	struct wl_list link;
	struct shale_server *server;
	struct wlr_tablet_pad *pad;
	struct wlr_tablet_v2_tablet_pad *v2;
	struct shale_tablet *tablet;
	struct wlr_surface *surface;
	struct wl_listener destroy, button, ring, strip, attach, surface_destroy;
};
static bool allowed(struct shale_server *s) { return s->cursor_mode == SHALE_CURSOR_PASSTHROUGH; }
/* Whether it still may have the pen or the pad: while the session is locked only the lock may. */
static bool may_keep(struct shale_server *s, struct wlr_surface *surface) {
	return surface == NULL || shale_session_lock_surface_allowed(s, surface);
}
static void activity(struct shale_server *s) { shale_input_activity(s, s->seat); }
static void pad_leave(struct shale_tablet_pad *p) {
	if (!p->surface) {
		return;
	}
	wlr_tablet_v2_tablet_pad_notify_leave(p->v2, p->surface);
	wl_list_remove(&p->surface_destroy.link);
	p->surface = NULL;
}
static void pad_surface_destroy(struct wl_listener *l, void *data) {
	(void)data;
	struct shale_tablet_pad *p = wl_container_of(l, p, surface_destroy);
	pad_leave(p);
}
static bool same_device(struct wlr_input_device *a, struct wlr_input_device *b) {
	return wlr_input_device_is_libinput(a) && wlr_input_device_is_libinput(b) &&
	       libinput_device_get_device_group(wlr_libinput_get_device_handle(a)) ==
		   libinput_device_get_device_group(wlr_libinput_get_device_handle(b));
}
static void pads_focus(struct shale_tablet_tool *tool, struct wlr_surface *surface) {
	struct shale_tablet_pad *p;
	wl_list_for_each(p, &tool->server->tablet_pads, link) {
		if (!p->tablet && same_device(&p->pad->base, &tool->tablet->wlr_tablet->base)) {
			p->tablet = tool->tablet;
		}
		if (p->tablet != tool->tablet || p->surface == surface) {
			continue;
		}
		pad_leave(p);
		if (surface && wlr_surface_accepts_tablet_v2(surface, p->tablet->tablet_v2)) {
			wlr_tablet_v2_tablet_pad_notify_enter(p->v2, p->tablet->tablet_v2, surface);
			p->surface = surface;
			p->surface_destroy.notify = pad_surface_destroy;
			wl_signal_add(&surface->events.destroy, &p->surface_destroy);
		}
	}
}
static void tool_out(struct shale_tablet_tool *t) {
	if (t->tool_v2) {
		if (t->tool_v2->is_down) {
			wlr_tablet_v2_tablet_tool_notify_up(t->tool_v2);
		}
		wlr_tablet_tool_v2_end_grab(t->tool_v2);
		while (t->tool_v2->num_buttons > 0) {
			wlr_send_tablet_v2_tablet_tool_button(
			    t->tool_v2, t->tool_v2->pressed_buttons[0],
			    ZWP_TABLET_PAD_V2_BUTTON_STATE_RELEASED);
		}
		wlr_tablet_v2_tablet_tool_notify_proximity_out(t->tool_v2);
	}
	if (t->fallback_down) {
		shale_pointer_button(t->server, shale_now_msec(), BTN_LEFT,
				     WL_POINTER_BUTTON_STATE_RELEASED);
		wlr_seat_pointer_notify_frame(t->server->seat);
	}
	for (unsigned bit = 0; bit < 32; bit++) {
		if (t->fallback_buttons & (1u << bit)) {
			shale_pointer_button(t->server, shale_now_msec(), BTN_MOUSE + bit,
					     WL_POINTER_BUTTON_STATE_RELEASED);
		}
	}
	if (t->fallback_buttons) {
		wlr_seat_pointer_notify_frame(t->server->seat);
	}
	if (t->holds_card) {
		shale_overview_cancel_press(t->server);
	}
	t->fallback_buttons = 0;
	t->fallback_down = t->fallback = t->holds_card = false;
	shale_input_press_ended(t->server);
	if (t->tablet) {
		pads_focus(t, NULL);
	}
}
bool shale_tablet_claim_press(struct shale_server *s, struct wlr_surface *surface,
			      uint32_t serial) {
	struct shale_tablet_tool *t;
	wl_list_for_each(t, &s->tablet_tools, link) {
		if (t->tool_v2 && t->tool_v2->is_down && t->tool_v2->focused_surface == surface &&
		    t->tool_v2->down_serial == serial) {
			tool_out(t);
			t->fallback = t->fallback_down = true;
			return true;
		}
	}
	return false;
}
static void tool_cursor(struct wl_listener *l, void *data) {
	struct shale_tablet_tool *t = wl_container_of(l, t, set_cursor);
	struct wlr_tablet_v2_event_cursor *e = data;
	if (allowed(t->server) && t->tool_v2->focused_surface &&
	    may_keep(t->server, t->tool_v2->focused_surface) &&
	    wl_resource_get_client(t->tool_v2->focused_surface->resource) ==
		e->seat_client->client &&
	    e->serial == t->tool_v2->proximity_serial) {
		wlr_cursor_set_surface(t->server->cursor, e->surface, e->hotspot_x, e->hotspot_y);
		t->server->cursor_hidden = e->surface == NULL;
	}
}
static void tablet_tool_destroy(struct wl_listener *l, void *data) {
	(void)data;
	struct shale_tablet_tool *t = wl_container_of(l, t, destroy);
	tool_out(t);
	wl_list_remove(&t->set_cursor.link);
	wl_list_remove(&t->destroy.link);
	wl_list_remove(&t->link);
	t->wlr_tool->data = NULL;
	free(t);
}
static struct shale_tablet *tablet_find(struct shale_server *s, struct wlr_tablet *w) {
	struct shale_tablet *t;
	wl_list_for_each(t, &s->tablets, link) {
		if (t->wlr_tablet == w) {
			return t;
		}
	}
	return NULL;
}
static struct shale_tablet_tool *tool_for(struct shale_server *s, struct shale_tablet *tablet,
					  struct wlr_tablet_tool *w) {
	struct shale_tablet_tool *t = w->data;
	if (t) {
		t->tablet = tablet;
		return t;
	}
	t = shale_xcalloc(1, sizeof(*t));
	t->server = s;
	t->tablet = tablet;
	t->wlr_tool = w;
	wl_list_insert(&s->tablet_tools, &t->link);
	wl_list_init(&t->set_cursor.link);
	t->destroy.notify = tablet_tool_destroy;
	wl_signal_add(&w->events.destroy, &t->destroy);
	if (s->tablet_manager) {
		t->tool_v2 = wlr_tablet_tool_create(s->tablet_manager, s->seat, w);
		t->set_cursor.notify = tool_cursor;
		wl_signal_add(&t->tool_v2->events.set_cursor, &t->set_cursor);
	}
	w->data = t;
	return t;
}
/* From here on the pen is the pointer. */
static void become_pointer(struct shale_tablet_tool *t) {
	if (t->tool_v2->focused_surface) {
		wlr_tablet_v2_tablet_tool_notify_proximity_out(t->tool_v2);
	}
	pads_focus(t, NULL);
	t->fallback = true;
}
static void tool_position(struct shale_tablet_tool *t, uint32_t time, struct shale_dpoint pos) {
	double x = pos.x, y = pos.y;
	struct shale_server *s = t->server;
	const char *name = shale_input_monitor(s, &t->tablet->wlr_tablet->base);
	if (name[0] == '\0') {
		name = shale_config_get(s, "input.tablet_monitor");
	}
	struct wlr_output *mapped = NULL;
	shale_for_each_monitor(m, s) {
		const struct shale_output *output = shale_monitor_output(s, m);
		if (name && name[0] && output && shale_monitor_matches_name(s, m, name)) {
			mapped = output->wlr_output;
			break;
		}
	}
	wlr_cursor_map_input_to_output(s->cursor, &t->tablet->wlr_tablet->base, mapped);
	wlr_cursor_warp_absolute(s->cursor, &t->tablet->wlr_tablet->base, x, y);
	/* A straight line of the hand is one on the glass. */
	const struct shale_output *output =
	    shale_monitor_output(s, shale_monitor_at(s, s->cursor->x, s->cursor->y));
	if (output != NULL && output->tilt != 0) {
		struct wlr_box box = shale_monitor_box(s, output->monitor);
		struct shale_dpoint at = {s->cursor->x - box.x, s->cursor->y - box.y};
		shale_tilt_point(output, &at);
		wlr_cursor_warp_closest(s->cursor, NULL, box.x + fmax(0, fmin(at.x, box.width - 1)),
					box.y + fmax(0, fmin(at.y, box.height - 1)));
	}
	/* shortcut: a pen display needs shale_zoom_point here, but nothing tells it from a tablet
	 * without a monitor. A setting when somebody has one. */
	shale_zoom_follow(s);
	if (shale_cursor_mode_motion(s, time) || !t->tool_v2) {
		return;
	}
	/* An implicit tablet grab keeps its original surface until tip/button
	 * release. */
	if (t->tool_v2->is_down || t->tool_v2->num_buttons) {
		wlr_tablet_v2_tablet_tool_notify_motion(t->tool_v2, s->cursor->x - t->origin.x,
							s->cursor->y - t->origin.y);
		return;
	}
	if (shale_overview_handle_motion(s)) {
		become_pointer(t);
		return;
	}
	double sx, sy;
	struct wlr_surface *surface = NULL;
	shale_window_at(s, s->cursor->x, s->cursor->y, &surface, &sx, &sy);
	shale_focus_used(s, surface);
	/* A press that began as the pointer stays with the pointer. */
	bool native = !t->fallback_down && !t->fallback_buttons && surface &&
		      wlr_surface_accepts_tablet_v2(surface, t->tablet->tablet_v2);
	if (!native) {
		become_pointer(t);
		if (!shale_pointer_hold_motion(s, time)) {
			shale_pointer_enter(s, surface, sx, sy);
			if (surface) {
				wlr_seat_pointer_notify_motion(s->seat, time, sx, sy);
			}
		}
		wlr_seat_pointer_notify_frame(s->seat);
		return;
	}
	t->fallback = false;
	t->origin = (struct shale_dpoint){s->cursor->x - sx, s->cursor->y - sy};
	if (t->tool_v2->focused_surface != surface) {
		wlr_tablet_v2_tablet_tool_notify_proximity_out(t->tool_v2);
		wlr_tablet_v2_tablet_tool_notify_proximity_in(t->tool_v2, t->tablet->tablet_v2,
							      surface);
	}
	pads_focus(t, surface);
	wlr_tablet_v2_tablet_tool_notify_motion(t->tool_v2, sx, sy);
}
/* The tool of an event on a known tablet, or NULL after it leaves: out of
 * proximity, or something else has the cursor. */
static struct shale_tablet_tool *event_tool(struct shale_server *s, struct wlr_tablet *w,
					    struct wlr_tablet_tool *tool, bool out) {
	struct shale_tablet *tablet = tablet_find(s, w);
	if (!tablet) {
		return NULL;
	}
	struct shale_tablet_tool *t = tool_for(s, tablet, tool);
	/* A window move or resize takes only the pen that holds it. */
	bool holds = t->fallback_down || t->fallback_buttons;
	if (out || !(allowed(s) || holds)) {
		tool_out(t);
		return NULL;
	}
	if (t->tool_v2 && !may_keep(s, t->tool_v2->focused_surface)) {
		tool_out(t);
	}
	activity(s);
	return t;
}
static void cursor_tablet_tool_proximity(struct wl_listener *l, void *data) {
	struct shale_server *s = wl_container_of(l, s, cursor_tablet_tool_proximity);
	struct wlr_tablet_tool_proximity_event *e = data;
	struct shale_tablet_tool *t =
	    event_tool(s, e->tablet, e->tool, e->state == WLR_TABLET_TOOL_PROXIMITY_OUT);
	if (!t) {
		return;
	}
	tool_position(t, e->time_msec, (struct shale_dpoint){e->x, e->y});
}
static void cursor_tablet_tool_axis(struct wl_listener *l, void *data) {
	struct shale_server *s = wl_container_of(l, s, cursor_tablet_tool_axis);
	struct wlr_tablet_tool_axis_event *e = data;
	struct shale_tablet_tool *t = event_tool(s, e->tablet, e->tool, false);
	if (!t) {
		return;
	}
	if (e->updated_axes & (WLR_TABLET_TOOL_AXIS_X | WLR_TABLET_TOOL_AXIS_Y)) {
		tool_position(
		    t, e->time_msec,
		    (struct shale_dpoint){(e->updated_axes & WLR_TABLET_TOOL_AXIS_X) ? e->x : NAN,
					  (e->updated_axes & WLR_TABLET_TOOL_AXIS_Y) ? e->y : NAN});
	}
	if (!t->tool_v2 || t->fallback) {
		return;
	}
	if (e->updated_axes & WLR_TABLET_TOOL_AXIS_PRESSURE) {
		wlr_tablet_v2_tablet_tool_notify_pressure(t->tool_v2, e->pressure);
	}
	if (e->updated_axes & WLR_TABLET_TOOL_AXIS_DISTANCE) {
		wlr_tablet_v2_tablet_tool_notify_distance(t->tool_v2, e->distance);
	}
	if (e->updated_axes & (WLR_TABLET_TOOL_AXIS_TILT_X | WLR_TABLET_TOOL_AXIS_TILT_Y)) {
		wlr_tablet_v2_tablet_tool_notify_tilt(t->tool_v2, e->tilt_x, e->tilt_y);
	}
	if (e->updated_axes & WLR_TABLET_TOOL_AXIS_ROTATION) {
		wlr_tablet_v2_tablet_tool_notify_rotation(t->tool_v2, e->rotation);
	}
	if (e->updated_axes & WLR_TABLET_TOOL_AXIS_SLIDER) {
		wlr_tablet_v2_tablet_tool_notify_slider(t->tool_v2, e->slider);
	}
	if (e->updated_axes & WLR_TABLET_TOOL_AXIS_WHEEL) {
		wlr_tablet_v2_tablet_tool_notify_wheel(t->tool_v2, e->wheel_delta, 0);
	}
}
static void cursor_tablet_tool_tip(struct wl_listener *l, void *data) {
	struct shale_server *s = wl_container_of(l, s, cursor_tablet_tool_tip);
	struct wlr_tablet_tool_tip_event *e = data;
	struct shale_tablet_tool *t = event_tool(s, e->tablet, e->tool, false);
	if (!t) {
		return;
	}
	bool down = e->state == WLR_TABLET_TOOL_TIP_DOWN;
	if (down) {
		shale_workspace_change_land(s);
	}
	tool_position(t, e->time_msec, (struct shale_dpoint){e->x, e->y});
	if (down) {
		shale_input_count_action(s);
	}
	if (t->fallback && shale_overview_handle_button(s, BTN_LEFT, down)) {
		t->holds_card = s->overview.pressed != NULL;
		return;
	}
	t->holds_card = false;
	if (down && allowed(s) && !s->session_locked) {
		struct shale_dpoint at = {s->cursor->x, s->cursor->y};
		double sx, sy;
		struct wlr_surface *surface = NULL;
		struct shale_toplevel *top = shale_window_at(s, at.x, at.y, &surface, &sx, &sy);
		shale_pointer_follow(s, true);
		shale_press_focus(s, at, top, surface);
	}
	if (t->fallback) {
		shale_pointer_button(s, e->time_msec, BTN_LEFT,
				     down ? WL_POINTER_BUTTON_STATE_PRESSED
					  : WL_POINTER_BUTTON_STATE_RELEASED);
		t->fallback_down = down;
		wlr_seat_pointer_notify_frame(s->seat);
		shale_input_press_ended(s);
	} else if (t->tool_v2) {
		if (down) {
			wlr_tablet_v2_tablet_tool_notify_down(t->tool_v2);
			wlr_tablet_tool_v2_start_implicit_grab(t->tool_v2);
		} else {
			wlr_tablet_v2_tablet_tool_notify_up(t->tool_v2);
		}
	}
}
static void cursor_tablet_tool_button(struct wl_listener *l, void *data) {
	struct shale_server *s = wl_container_of(l, s, cursor_tablet_tool_button);
	struct wlr_tablet_tool_button_event *e = data;
	struct shale_tablet_tool *t = event_tool(s, e->tablet, e->tool, false);
	if (!t) {
		return;
	}
	uint32_t button = e->button == BTN_STYLUS    ? BTN_RIGHT
			  : e->button == BTN_STYLUS2 ? BTN_MIDDLE
						     : e->button;
	if (t->fallback &&
	    shale_overview_handle_button(s, button, e->state == WLR_BUTTON_PRESSED)) {
		return;
	}
	if (t->fallback) {
		if (button >= BTN_MOUSE && button < BTN_MOUSE + 32) {
			if (e->state == WLR_BUTTON_PRESSED) {
				t->fallback_buttons |= 1u << (button - BTN_MOUSE);
			} else {
				t->fallback_buttons &= ~(1u << (button - BTN_MOUSE));
			}
		}
		shale_pointer_button(s, e->time_msec, button,
				     e->state == WLR_BUTTON_PRESSED
					 ? WL_POINTER_BUTTON_STATE_PRESSED
					 : WL_POINTER_BUTTON_STATE_RELEASED);
		wlr_seat_pointer_notify_frame(s->seat);
		shale_input_press_ended(s);
	} else if (t->tool_v2) {
		wlr_tablet_v2_tablet_tool_notify_button(
		    t->tool_v2, e->button,
		    e->state == WLR_BUTTON_PRESSED ? ZWP_TABLET_PAD_V2_BUTTON_STATE_PRESSED
						   : ZWP_TABLET_PAD_V2_BUTTON_STATE_RELEASED);
		if (e->state == WLR_BUTTON_PRESSED) {
			wlr_tablet_tool_v2_start_implicit_grab(t->tool_v2);
		}
	}
}
static void tablet_destroy(struct wl_listener *l, void *data) {
	(void)data;
	struct shale_tablet *t = wl_container_of(l, t, destroy);
	struct shale_tablet_tool *tool;
	wl_list_for_each(tool, &t->server->tablet_tools, link) {
		if (tool->tablet == t) {
			tool_out(tool);
			tool->tablet = NULL;
		}
	}
	struct shale_tablet_pad *pad;
	wl_list_for_each(pad, &t->server->tablet_pads, link) {
		if (pad->tablet == t) {
			pad_leave(pad);
			pad->tablet = NULL;
		}
	}
	wl_list_remove(&t->destroy.link);
	wl_list_remove(&t->link);
	free(t);
}
static void pad_destroy(struct wl_listener *l, void *data) {
	(void)data;
	struct shale_tablet_pad *p = wl_container_of(l, p, destroy);
	/* v2's listener was registered before ours, so only detach focus
	 * bookkeeping. */
	if (p->surface) {
		wl_list_remove(&p->surface_destroy.link);
	}
	wl_list_remove(&p->button.link);
	wl_list_remove(&p->ring.link);
	wl_list_remove(&p->strip.link);
	wl_list_remove(&p->attach.link);
	wl_list_remove(&p->destroy.link);
	wl_list_remove(&p->link);
	free(p);
}
static void pad_button(struct wl_listener *l, void *data) {
	struct shale_tablet_pad *p = wl_container_of(l, p, button);
	struct wlr_tablet_pad_button_event *e = data;
	activity(p->server);
	if (!allowed(p->server) || !p->surface || !may_keep(p->server, p->surface)) {
		return;
	}
	wlr_tablet_v2_tablet_pad_notify_mode(p->v2, e->group, e->mode, e->time_msec);
	wlr_tablet_v2_tablet_pad_notify_button(p->v2, e->button, e->time_msec,
					       e->state == WLR_BUTTON_PRESSED
						   ? ZWP_TABLET_PAD_V2_BUTTON_STATE_PRESSED
						   : ZWP_TABLET_PAD_V2_BUTTON_STATE_RELEASED);
}
static void pad_ring(struct wl_listener *l, void *data) {
	struct shale_tablet_pad *p = wl_container_of(l, p, ring);
	struct wlr_tablet_pad_ring_event *e = data;
	activity(p->server);
	if (!allowed(p->server) || !p->surface || !may_keep(p->server, p->surface)) {
		return;
	}
	wlr_tablet_v2_tablet_pad_notify_ring(p->v2, e->ring, e->position,
					     e->source == WLR_TABLET_PAD_RING_SOURCE_FINGER,
					     e->time_msec);
}
static void pad_strip(struct wl_listener *l, void *data) {
	struct shale_tablet_pad *p = wl_container_of(l, p, strip);
	struct wlr_tablet_pad_strip_event *e = data;
	activity(p->server);
	if (!allowed(p->server) || !p->surface || !may_keep(p->server, p->surface)) {
		return;
	}
	wlr_tablet_v2_tablet_pad_notify_strip(p->v2, e->strip, e->position,
					      e->source == WLR_TABLET_PAD_STRIP_SOURCE_FINGER,
					      e->time_msec);
}
static void pad_attach(struct wl_listener *l, void *data) {
	struct shale_tablet_pad *p = wl_container_of(l, p, attach);
	struct wlr_tablet_tool *w = data;
	struct shale_tablet_tool *t = w->data;
	pad_leave(p);
	p->tablet = t ? t->tablet : NULL;
	if (t && t->tool_v2 && allowed(p->server)) {
		pads_focus(t, t->tool_v2->focused_surface);
	}
}
void shale_tablet_pad_new_input(struct shale_server *s, struct wlr_input_device *device) {
	if (!s->tablet_manager) {
		return;
	}
	struct shale_tablet_pad *p = shale_xcalloc(1, sizeof(*p));
	p->server = s;
	p->pad = wlr_tablet_pad_from_input_device(device);
	p->v2 = wlr_tablet_pad_create(s->tablet_manager, s->seat, device);
	p->button.notify = pad_button;
	wl_signal_add(&p->pad->events.button, &p->button);
	p->ring.notify = pad_ring;
	wl_signal_add(&p->pad->events.ring, &p->ring);
	p->strip.notify = pad_strip;
	wl_signal_add(&p->pad->events.strip, &p->strip);
	p->attach.notify = pad_attach;
	wl_signal_add(&p->pad->events.attach_tablet, &p->attach);
	p->destroy.notify = pad_destroy;
	wl_signal_add(&device->events.destroy, &p->destroy);
	wl_list_insert(&s->tablet_pads, &p->link);
}
void shale_tablet_new_input(struct shale_server *s, struct wlr_input_device *device) {
	wlr_cursor_attach_input_device(s->cursor, device);
	struct shale_tablet *t = shale_xcalloc(1, sizeof(*t));
	t->server = s;
	t->wlr_tablet = wlr_tablet_from_input_device(device);
	/* Register before wlroots so tools/pads release the tablet while v2 is
	 * alive. */
	t->destroy.notify = tablet_destroy;
	wl_signal_add(&device->events.destroy, &t->destroy);
	if (s->tablet_manager) {
		t->tablet_v2 = wlr_tablet_create(s->tablet_manager, s->seat, device);
	}
	wl_list_insert(&s->tablets, &t->link);
}
void shale_tablet_init(struct shale_server *s) {
	wl_list_init(&s->tablets);
	wl_list_init(&s->tablet_tools);
	wl_list_init(&s->tablet_pads);
	s->cursor_tablet_tool_axis.notify = cursor_tablet_tool_axis;
	wl_signal_add(&s->cursor->events.tablet_tool_axis, &s->cursor_tablet_tool_axis);
	s->cursor_tablet_tool_proximity.notify = cursor_tablet_tool_proximity;
	wl_signal_add(&s->cursor->events.tablet_tool_proximity, &s->cursor_tablet_tool_proximity);
	s->cursor_tablet_tool_tip.notify = cursor_tablet_tool_tip;
	wl_signal_add(&s->cursor->events.tablet_tool_tip, &s->cursor_tablet_tool_tip);
	s->cursor_tablet_tool_button.notify = cursor_tablet_tool_button;
	wl_signal_add(&s->cursor->events.tablet_tool_button, &s->cursor_tablet_tool_button);
}
void shale_tablet_cancel_all(struct shale_server *s) {
	struct shale_tablet_tool *t;
	wl_list_for_each(t, &s->tablet_tools, link) {
		tool_out(t);
	}
	struct shale_tablet_pad *p;
	wl_list_for_each(p, &s->tablet_pads, link) {
		pad_leave(p);
	}
}
void shale_tablet_finish(struct shale_server *s) {
	shale_tablet_cancel_all(s);
	wl_list_remove(&s->cursor_tablet_tool_axis.link);
	wl_list_remove(&s->cursor_tablet_tool_proximity.link);
	wl_list_remove(&s->cursor_tablet_tool_tip.link);
	wl_list_remove(&s->cursor_tablet_tool_button.link);
}
