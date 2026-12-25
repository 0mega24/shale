// SPDX-License-Identifier: BSD-2-Clause
#include <math.h>
#include <stdlib.h>
#include <wlr/types/wlr_cursor.h>
#include <wlr/types/wlr_pointer.h>
#include <wlr/types/wlr_pointer_gestures_v1.h>
#include "shale.h"
#include "pointer-gestures-unstable-v1-protocol.h"

struct gesture_target {
	struct shale_gestures *owner;
	struct wl_client *client;
	struct wlr_surface *surface;
	struct wl_listener client_destroy;
	unsigned kind;
};
struct gesture_listener {
	struct wl_listener listener;
	struct shale_gestures *owner;
	unsigned kind;
};
/* shortcut: guesses for how far a gesture() goes, in the units of libinput. Settings if they do not
 * fit a real touchpad. */
#define SWIPE_DISTANCE 80
#define PINCH_CHANGE 0.2
#define FOLLOW_DISTANCE 10 /* so short that the picture seems to move at once */
#define FOLLOW_FINGERS 3

enum hold_back {
	PASSING, /* it is for the window */
	WAITING, /* a gesture() or the workspaces can take it: the direction is not known yet */
	TAKEN,
	FOLLOWED, /* the workspaces move with the fingers */
};

/* Targets map to swipe, pinch and hold; listeners follow signal order. From state on it is the
 * gesture that runs, for gesture(). */
struct shale_gestures {
	struct shale_server *server;
	struct wlr_pointer_gestures_v1 *manager;
	struct gesture_listener listeners[8];
	struct gesture_target targets[3];
	struct wl_listener pointer_focus;
	enum hold_back state;
	unsigned fingers;
	const struct wlr_input_device *touchpad; /* of the swipe that is followed */
	bool can_follow;
	double dx, dy, scale, rotation;
};

static bool allowed(struct shale_server *server) {
	return !shale_input_is_modal(server) && server->cursor_mode == SHALE_CURSOR_PASSTHROUGH;
}
static struct wl_list *resources(struct gesture_target *target) {
	struct wlr_pointer_gestures_v1 *manager = target->owner->manager;
	return target->kind == 0   ? &manager->swipes
	       : target->kind == 1 ? &manager->pinches
				   : &manager->holds;
}
static void end(struct gesture_target *target, uint32_t time, bool cancelled) {
	if (target->client == NULL) {
		return;
	}
	struct shale_server *server = target->owner->server;
	uint32_t serial = wl_display_next_serial(server->wl_display);
	struct wl_resource *resource;
	wl_resource_for_each(resource, resources(target)) {
		if (wl_resource_get_client(resource) != target->client ||
		    wl_resource_get_user_data(resource) != server->seat) {
			continue;
		}
		if (target->kind == 0) {
			zwp_pointer_gesture_swipe_v1_send_end(resource, serial, time, cancelled);
		} else if (target->kind == 1) {
			zwp_pointer_gesture_pinch_v1_send_end(resource, serial, time, cancelled);
		} else {
			zwp_pointer_gesture_hold_v1_send_end(resource, serial, time, cancelled);
		}
	}
	wl_list_remove(&target->client_destroy.link);
	wl_list_init(&target->client_destroy.link);
	target->client = NULL;
	target->surface = NULL;
}
static void client_destroy(struct wl_listener *listener, void *data) {
	(void)data;
	struct gesture_target *target = wl_container_of(listener, target, client_destroy);
	wl_list_remove(&target->client_destroy.link);
	wl_list_init(&target->client_destroy.link);
	target->client = NULL;
	target->surface = NULL;
}
void shale_gestures_cancel(struct shale_server *server) {
	if (server->gestures == NULL) {
		return;
	}
	for (unsigned i = 0; i < 3; i++) {
		end(&server->gestures->targets[i], shale_now_msec(), true);
	}
}
void shale_gestures_forget_device(struct shale_server *server,
				  const struct wlr_input_device *device) {
	struct shale_gestures *g = server->gestures;
	if (g != NULL && g->state == FOLLOWED && g->touchpad == device) {
		g->state = PASSING;
		shale_workspace_change_release(server, shale_now_msec());
	}
}
static void focus_changed(struct wl_listener *listener, void *data) {
	struct shale_gestures *gestures = wl_container_of(listener, gestures, pointer_focus);
	struct wlr_seat_pointer_focus_change_event *event = data;
	for (unsigned i = 0; i < 3; i++) {
		if (gestures->targets[i].surface != event->new_surface) {
			end(&gestures->targets[i], shale_now_msec(), true);
		}
	}
}
static void begin(struct gesture_target *target, uint32_t time, uint32_t fingers) {
	struct shale_server *server = target->owner->server;
	shale_gestures_cancel(server);
	if (!allowed(server) || !server->seat->pointer_state.focused_surface ||
	    !server->seat->pointer_state.focused_client) {
		return;
	}
	target->surface = server->seat->pointer_state.focused_surface;
	target->client = server->seat->pointer_state.focused_client->client;
	target->client_destroy.notify = client_destroy;
	wl_client_add_destroy_listener(target->client, &target->client_destroy);
	if (target->kind == 0) {
		wlr_pointer_gestures_v1_send_swipe_begin(target->owner->manager, server->seat, time,
							 fingers);
	} else if (target->kind == 1) {
		wlr_pointer_gestures_v1_send_pinch_begin(target->owner->manager, server->seat, time,
							 fingers);
	} else {
		wlr_pointer_gestures_v1_send_hold_begin(target->owner->manager, server->seat, time,
							fingers);
	}
}
static bool is_bound(struct shale_gestures *g, enum shale_gesture gesture) {
	return shale_bindings_have_alone(g->server, shale_gesture_sym(gesture, g->fingers));
}

static enum shale_gesture direction(const struct shale_gestures *g, unsigned kind) {
	if (kind == 1 && g->scale < 1) {
		return SHALE_PINCH_IN;
	}
	if (kind == 1) {
		return SHALE_PINCH_OUT;
	}
	if (fabs(g->dx) > fabs(g->dy)) {
		return SHALE_SWIPE_LEFT + (g->dx > 0);
	}
	return SHALE_SWIPE_UP + (g->dy > 0);
}

/* The window gets the start and all of the movement so far. */
static void hand_over(struct gesture_target *target, uint32_t time) {
	struct shale_gestures *g = target->owner;
	g->state = PASSING;
	begin(target, time, g->fingers);
	if (target->client != NULL && target->kind == 0) {
		wlr_pointer_gestures_v1_send_swipe_update(g->manager, g->server->seat, time, g->dx,
							  g->dy);
	} else if (target->client != NULL) {
		wlr_pointer_gestures_v1_send_pinch_update(g->manager, g->server->seat, time, g->dx,
							  g->dy, g->scale, g->rotation);
	}
}

static void hold_back_begin(struct shale_gestures *g, unsigned kind) {
	g->dx = g->dy = g->rotation = 0;
	g->scale = 1;
	bool any = false;
	for (int i = 0; i < SHALE_GESTURES; i++) {
		any |= (i >= SHALE_PINCH_IN) == (kind == 1) && is_bound(g, (enum shale_gesture)i);
	}
	g->can_follow = kind == 0 && g->fingers == FOLLOW_FINGERS && allowed(g->server) &&
			shale_config_get_bool(g->server, "gestures.follow_fingers", false);
	g->state = PASSING;
	if ((any || g->can_follow) && !shale_protocols_shortcuts_inhibited(g->server)) {
		g->state = WAITING;
		shale_gestures_cancel(g->server);
	}
}

/* The direction is known once the fingers went far enough. */
static void hold_back_update(struct shale_gestures *g, unsigned kind, uint32_t time) {
	double way = fmax(fabs(g->dx), fabs(g->dy));
	if (g->state == WAITING && g->can_follow && way >= FOLLOW_DISTANCE &&
	    !is_bound(g, direction(g, kind))) {
		if (direction(g, kind) >= SHALE_SWIPE_UP &&
		    !shale_workspace_change_pans(g->server)) {
			hand_over(&g->targets[kind], time);
			return;
		}
		g->state = FOLLOWED;
		shale_workspace_change_start(g->server, g->dx < 0);
		shale_workspace_change_move(g->server, (struct shale_dpoint){g->dx, g->dy}, time);
		return;
	}
	bool far = way >= SWIPE_DISTANCE;
	if (kind == 1) {
		far = fabs(g->scale - 1) >= PINCH_CHANGE;
	}
	if (g->state != WAITING || !far) {
		return;
	}
	enum shale_gesture gesture = direction(g, kind);
	if (!is_bound(g, gesture)) {
		hand_over(&g->targets[kind], time);
		return;
	}
	g->state = TAKEN;
	shale_bindings_run_alone(g->server, shale_gesture_sym(gesture, g->fingers));
}

/* A short gesture runs nothing. It is for the window when its direction is not bound. libinput also
 * cancels a swipe when the number of fingers changes, so for one that is followed each end is one.
 */
static void hold_back_end(struct shale_gestures *g, unsigned kind, uint32_t time) {
	if (g->state == FOLLOWED) {
		shale_workspace_change_release(g->server, time);
	} else if (g->state == WAITING && !is_bound(g, direction(g, kind))) {
		hand_over(&g->targets[kind], time);
	}
}

/* True when the window does not get this event. The overview has gestures too: one can close it. */
static bool hold_back(struct shale_gestures *g, unsigned event_kind, void *data) {
	if (g->server->session_locked || g->server->cursor_mode != SHALE_CURSOR_PASSTHROUGH) {
		if (g->state == FOLLOWED) {
			shale_workspace_change_release(g->server, shale_now_msec());
		}
		g->state = PASSING;
		return false;
	}
	bool held = g->state != PASSING;
	switch (event_kind) {
	case 0:
		g->fingers = ((struct wlr_pointer_swipe_begin_event *)data)->fingers;
		hold_back_begin(g, 0);
		return g->state != PASSING;
	case 3:
		g->fingers = ((struct wlr_pointer_pinch_begin_event *)data)->fingers;
		hold_back_begin(g, 1);
		return g->state != PASSING;
	case 1: {
		const struct wlr_pointer_swipe_update_event *e = data;
		if (g->state == FOLLOWED) {
			shale_workspace_change_move(g->server, (struct shale_dpoint){e->dx, e->dy},
						    e->time_msec);
			return true;
		}
		g->touchpad = &e->pointer->base;
		g->dx += e->dx;
		g->dy += e->dy;
		hold_back_update(g, 0, e->time_msec);
		return held;
	}
	case 4: {
		const struct wlr_pointer_pinch_update_event *e = data;
		g->dx += e->dx;
		g->dy += e->dy;
		g->scale = e->scale;
		g->rotation += e->rotation;
		hold_back_update(g, 1, e->time_msec);
		return held;
	}
	case 2:
		hold_back_end(g, 0, ((struct wlr_pointer_swipe_end_event *)data)->time_msec);
		break;
	case 5:
		hold_back_end(g, 1, ((struct wlr_pointer_pinch_end_event *)data)->time_msec);
		break;
	default: /* a hold */
		return false;
	}
	held = g->state != PASSING;
	g->state = PASSING;
	return held;
}

static void event(struct wl_listener *listener, void *data) {
	struct gesture_listener *bridge = wl_container_of(listener, bridge, listener);
	struct shale_gestures *g = bridge->owner;
	if (g->state == TAKEN) {
		shale_input_rest(g->server, g->server->seat);
	} else {
		shale_input_activity(g->server, g->server->seat);
	}
	if (hold_back(g, bridge->kind, data)) {
		return;
	}
	if (!allowed(g->server)) {
		shale_gestures_cancel(g->server);
		return;
	}
	switch (bridge->kind) {
	case 0: {
		struct wlr_pointer_swipe_begin_event *e = data;
		begin(&g->targets[0], e->time_msec, e->fingers);
		break;
	}
	case 1: {
		struct wlr_pointer_swipe_update_event *e = data;
		if (g->targets[0].client) {
			wlr_pointer_gestures_v1_send_swipe_update(g->manager, g->server->seat,
								  e->time_msec, e->dx, e->dy);
		}
		break;
	}
	case 2: {
		struct wlr_pointer_swipe_end_event *e = data;
		end(&g->targets[0], e->time_msec, e->cancelled);
		break;
	}
	case 3: {
		struct wlr_pointer_pinch_begin_event *e = data;
		begin(&g->targets[1], e->time_msec, e->fingers);
		break;
	}
	case 4: {
		struct wlr_pointer_pinch_update_event *e = data;
		if (g->targets[1].client) {
			wlr_pointer_gestures_v1_send_pinch_update(g->manager, g->server->seat,
								  e->time_msec, e->dx, e->dy,
								  e->scale, e->rotation);
		}
		break;
	}
	case 5: {
		struct wlr_pointer_pinch_end_event *e = data;
		end(&g->targets[1], e->time_msec, e->cancelled);
		break;
	}
	case 6: {
		struct wlr_pointer_hold_begin_event *e = data;
		begin(&g->targets[2], e->time_msec, e->fingers);
		break;
	}
	case 7: {
		struct wlr_pointer_hold_end_event *e = data;
		end(&g->targets[2], e->time_msec, e->cancelled);
		break;
	}
	default:
		break;
	}
}
bool shale_gestures_init(struct shale_server *server) {
	struct shale_gestures *g = shale_xcalloc(1, sizeof(*g));
	g->server = server;
	g->manager = wlr_pointer_gestures_v1_create(server->wl_display);
	if (!g->manager) {
		free(g);
		return false;
	}
	server->gestures = g;
	for (unsigned i = 0; i < 3; i++) {
		g->targets[i].owner = g;
		g->targets[i].kind = i;
	}
	for (unsigned i = 0; i < 8; i++) {
		g->listeners[i].owner = g;
		g->listeners[i].kind = i;
		g->listeners[i].listener.notify = event;
		wl_list_init(&g->listeners[i].listener.link);
	}
	if (server->cursor) {
		struct wl_signal *signals[] = {
		    &server->cursor->events.swipe_begin,  &server->cursor->events.swipe_update,
		    &server->cursor->events.swipe_end,	  &server->cursor->events.pinch_begin,
		    &server->cursor->events.pinch_update, &server->cursor->events.pinch_end,
		    &server->cursor->events.hold_begin,	  &server->cursor->events.hold_end};
		for (unsigned i = 0; i < 8; i++) {
			wl_signal_add(signals[i], &g->listeners[i].listener);
		}
	}
	g->pointer_focus.notify = focus_changed;
	wl_signal_add(&server->seat->pointer_state.events.focus_change, &g->pointer_focus);
	return true;
}
void shale_gestures_finish(struct shale_server *server) {
	struct shale_gestures *g = server->gestures;
	if (!g) {
		return;
	}
	shale_gestures_cancel(server);
	wl_list_remove(&g->pointer_focus.link);
	for (unsigned i = 0; i < 8; i++) {
		wl_list_remove(&g->listeners[i].listener.link);
	}
	free(g);
	server->gestures = NULL;
}
