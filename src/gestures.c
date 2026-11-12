#include <stdlib.h>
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
/* Targets map to swipe, pinch and hold; listeners follow signal order. */
struct shale_gestures {
	struct shale_server *server;
	struct wlr_pointer_gestures_v1 *manager;
	struct gesture_listener listeners[8];
	struct gesture_target targets[3];
	struct wl_listener pointer_focus;
};

static bool allowed(struct shale_server *server) {
	return !server->session_locked && !server->easymotion.active &&
	       server->overview.phase == SHALE_OVERVIEW_HIDDEN &&
	       server->cursor_mode == SHALE_CURSOR_PASSTHROUGH;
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
			zwp_pointer_gesture_swipe_v1_send_end(resource, serial,
							      time, cancelled);
		} else if (target->kind == 1) {
			zwp_pointer_gesture_pinch_v1_send_end(resource, serial,
							      time, cancelled);
		} else {
			zwp_pointer_gesture_hold_v1_send_end(resource, serial,
							     time, cancelled);
		}
	}
	wl_list_remove(&target->client_destroy.link);
	wl_list_init(&target->client_destroy.link);
	target->client = NULL;
	target->surface = NULL;
}
static void client_destroy(struct wl_listener *listener, void *data) {
	(void)data;
	struct gesture_target *target =
	    wl_container_of(listener, target, client_destroy);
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
static void focus_changed(struct wl_listener *listener, void *data) {
	struct shale_gestures *gestures =
	    wl_container_of(listener, gestures, pointer_focus);
	struct wlr_seat_pointer_focus_change_event *event = data;
	for (unsigned i = 0; i < 3; i++) {
		if (gestures->targets[i].surface != event->new_surface) {
			end(&gestures->targets[i], shale_now_msec(), true);
		}
	}
}
static void begin(struct gesture_target *target, uint32_t time,
		  uint32_t fingers) {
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
		wlr_pointer_gestures_v1_send_swipe_begin(
		    target->owner->manager, server->seat, time, fingers);
	} else if (target->kind == 1) {
		wlr_pointer_gestures_v1_send_pinch_begin(
		    target->owner->manager, server->seat, time, fingers);
	} else {
		wlr_pointer_gestures_v1_send_hold_begin(
		    target->owner->manager, server->seat, time, fingers);
	}
}
static void event(struct wl_listener *listener, void *data) {
	struct gesture_listener *bridge =
	    wl_container_of(listener, bridge, listener);
	struct shale_gestures *g = bridge->owner;
	shale_input_activity(g->server, g->server->seat);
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
			wlr_pointer_gestures_v1_send_swipe_update(
			    g->manager, g->server->seat, e->time_msec, e->dx,
			    e->dy);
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
			wlr_pointer_gestures_v1_send_pinch_update(
			    g->manager, g->server->seat, e->time_msec, e->dx,
			    e->dy, e->scale, e->rotation);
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
		    &server->cursor->events.swipe_begin,
		    &server->cursor->events.swipe_update,
		    &server->cursor->events.swipe_end,
		    &server->cursor->events.pinch_begin,
		    &server->cursor->events.pinch_update,
		    &server->cursor->events.pinch_end,
		    &server->cursor->events.hold_begin,
		    &server->cursor->events.hold_end};
		for (unsigned i = 0; i < 8; i++) {
			wl_signal_add(signals[i], &g->listeners[i].listener);
		}
	}
	g->pointer_focus.notify = focus_changed;
	wl_signal_add(&server->seat->pointer_state.events.focus_change,
		      &g->pointer_focus);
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
