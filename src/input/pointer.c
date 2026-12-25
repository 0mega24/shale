// SPDX-License-Identifier: BSD-2-Clause
#include <linux/input-event-codes.h>
#include <stdlib.h>
#include <string.h>
#include <wlr/types/wlr_cursor.h>
#include <wlr/types/wlr_data_device.h>
#include <wlr/xwayland.h>

#include "shale.h"

enum shale_pointer_action {
	POINTER_ACTION_NONE,
	POINTER_ACTION_FOCUS,
	POINTER_ACTION_MOVE,
	POINTER_ACTION_RESIZE_SIDE,
	POINTER_ACTION_RESIZE_CORNER,
};

/* By the picture on the monitor. */
static struct shale_toplevel *drawn_toplevel_at(struct shale_server *server, struct wlr_seat *seat,
						double lx, double ly, struct wlr_surface **surface,
						double *sx, double *sy) {
	*sx = 0.0;
	*sy = 0.0;
	if (server->session_locked) {
		*surface = NULL;
		struct wlr_scene_node *node =
		    wlr_scene_node_at(&server->session_lock_tree->node, lx, ly, sx, sy);
		if (node != NULL && node->type == WLR_SCENE_NODE_BUFFER) {
			struct wlr_scene_surface *scene_surface =
			    wlr_scene_surface_try_from_buffer(wlr_scene_buffer_from_node(node));
			if (scene_surface != NULL &&
			    shale_session_lock_surface_allowed(server, scene_surface->surface)) {
				*surface = scene_surface->surface;
			}
		}
		return NULL;
	}
	/* A commit puts a bar that opens back to its own size until the next step of the animation.
	 */
	struct shale_layer_surface *layer;
	wl_list_for_each(layer, &server->layer_surfaces, link) {
		shale_layer_animation_apply(layer);
	}
	struct wlr_scene_node *node = shale_dnd_scene_at_for_seat(server, seat, lx, ly, sx, sy);
	if (node == NULL) {
		return NULL;
	}

	if (node->type == WLR_SCENE_NODE_BUFFER) {
		struct wlr_scene_buffer *scene_buffer = wlr_scene_buffer_from_node(node);
		struct wlr_scene_surface *scene_surface =
		    wlr_scene_surface_try_from_buffer(scene_buffer);
		if (!scene_surface) {
			return NULL;
		}
		*surface = scene_surface->surface;
	} else {
		*surface = NULL;
	}

	struct wlr_scene_node *cur = node;
	while (cur != NULL && cur->data == NULL) {
		if (cur->parent != NULL) {
			cur = &cur->parent->node;
		} else {
			cur = NULL;
		}
	}
	struct shale_toplevel *toplevel = NULL;
	if (cur != NULL) {
		toplevel = cur->data;
	}
	if (toplevel != NULL && shale_toplevel_hiding(toplevel)) { /* its popup or shadow */
		*surface = NULL;
		return NULL;
	}
	/* A click on the black around a small fullscreen client focuses it, and it gets no point.
	 */
	if (*surface == NULL && toplevel != NULL &&
	    (toplevel->backdrop == NULL || node != &toplevel->backdrop->node)) {
		*surface = shale_toplevel_surface(toplevel);
	}

	return toplevel;
}

/* NULL: no surface. In a menu that opened with a press the held button stays pressed, so the item
 * gets its release: the enter of wlroots goes to the grab too, but forgets the button. */
void shale_pointer_enter(struct shale_server *server, struct wlr_surface *surface, double sx,
			 double sy) {
	struct wlr_seat_pointer_grab *grab = server->seat->pointer_state.grab;
	if (surface != server->seat->pointer_state.focused_surface) {
		server->pointer_was_locked = false;
		shale_xwayland_order_for_pointer(server);
	}
	if (surface == NULL) {
		shale_xwayland_end_hold(server);
		wlr_seat_pointer_notify_clear_focus(server->seat);
	} else if (shale_seat_open_menu(server) != NULL) {
		grab->interface->enter(grab, surface, sx, sy);
	} else {
		wlr_seat_pointer_notify_enter(server->seat, surface, sx, sy);
	}
}

static struct wlr_surface *pointer_enter_at_cursor(struct shale_server *server, double *sx,
						   double *sy, struct shale_toplevel **toplevel) {
	struct wlr_surface *surface = NULL;
	*toplevel = shale_subspace_toplevel_at(server, server->cursor->x, server->cursor->y,
					       &surface, sx, sy);
	if (*toplevel == NULL || surface == NULL) {
		shale_session_lock_default_cursor(server);
	}
	shale_pointer_enter(server, surface, *sx, *sy);
	return surface;
}

void shale_pointer_send_point(struct shale_server *server, double sx, double sy) {
	double dx = 0, dy = 0;
	struct wlr_surface *surface = server->seat->pointer_state.focused_surface;
	if (!shale_constraints_motion(server, &dx, &dy)) {
		wlr_seat_pointer_warp(server->seat, sx, sy); /* a pointer lock: only shale knows */
		return;
	}
	if (surface != NULL && wlr_xwayland_surface_try_from_wlr_surface(surface) != NULL) {
		wlr_seat_pointer_warp(server->seat, sx - 1, sy); /* wlroots drops an equal point */
	}
	wlr_seat_pointer_notify_motion(server->seat, shale_now_msec(), sx, sy);
	wlr_seat_pointer_notify_frame(server->seat);
}

struct settle_search {
	double x, y;
	struct wlr_surface *focused;	/* root of the surface that has the pointer */
	struct shale_toplevel *hit;	/* what the lookup found */
	struct wlr_scene_tree *dragged; /* a window on the pointer is never under it */
	bool focused_shown;		/* its window is still on the monitor */
	bool animated;			/* only a window that an animation moves can be next */
	struct shale_toplevel *next;	/* another window that will be under the point soon */
};

/* Whether the window is drawn above the node. */
static bool window_above(struct shale_toplevel *top, struct wlr_scene_node *b) {
	struct wlr_scene_node *a = &top->scene_tree->node;
	for (; a->parent != NULL; a = &a->parent->node) {
		for (struct wlr_scene_node *c = b; c->parent != NULL; c = &c->parent->node) {
			if (a->parent != c->parent || a == c) {
				continue;
			}
			struct wlr_scene_node *node;
			wl_list_for_each(node, &a->parent->children, link) {
				if (node == a || node == c) {
					return node == c;
				}
			}
		}
	}
	return false;
}

static void settle_visit(struct shale_toplevel *top, struct settle_search *search) {
	int x, y;
	if (top->scene_tree == NULL || !wlr_scene_node_coords(&top->scene_tree->node, &x, &y) ||
	    top->scene_tree == search->dragged || shale_toplevel_hiding(top)) {
		return;
	}
	search->focused_shown |= search->focused == shale_toplevel_surface(top);
	bool settles = search->animated ? shale_toplevel_slides_to(top, search->x, search->y)
					: shale_toplevel_settles_at(top, search->x, search->y);
	struct shale_toplevel *above = search->next != NULL ? search->next : search->hit;
	if (top != search->hit && settles &&
	    (above == NULL || !window_above(above, &top->scene_tree->node))) {
		search->next = top;
	}
}

/* Visits the windows on the monitor; surface is what the lookup found there. */
static void settle_find(struct shale_server *server, struct wlr_seat *seat,
			struct wlr_surface *surface, struct settle_search *search) {
	search->dragged = shale_toplevel_drag_tree(server, seat);
	/* Only a window and the layers below it give way. A popup and a menu do not. */
	struct wlr_surface *root = surface != NULL ? wlr_surface_get_root_surface(surface) : NULL;
	if (root != NULL && (search->hit == NULL || root != shale_toplevel_surface(search->hit))) {
		struct wlr_layer_surface_v1 *layer =
		    wlr_layer_surface_v1_try_from_wlr_surface(root);
		if (layer == NULL || layer->current.layer >= ZWLR_LAYER_SHELL_V1_LAYER_TOP) {
			return;
		}
	}
	if (server->session_locked || server->overview.active) {
		return; /* the windows are covered */
	}
	struct shale_toplevel *top;
	wl_list_for_each(top, &server->capture_toplevels, capture_link) {
		settle_visit(top, search);
	}
}

/* X has a window at its new place while an animation still moves the picture there. So the place at
 * the end counts, for the choice of the window and for the point in it, and for Wayland too. */
struct shale_toplevel *shale_subspace_toplevel_at_for_seat(struct shale_server *server,
							   struct wlr_seat *seat, double lx,
							   double ly, struct wlr_surface **surface,
							   double *sx, double *sy) {
	struct shale_toplevel *hit = drawn_toplevel_at(server, seat, lx, ly, surface, sx, sy);
	struct settle_search search = {.x = lx, .y = ly, .hit = hit, .animated = true};
	settle_find(server, seat, *surface, &search);
	struct shale_toplevel *top = search.next;
	if (top == NULL) {
		if (hit == NULL || !shale_toplevel_scale_animating(hit) || *surface == NULL ||
		    wlr_surface_get_root_surface(*surface) != shale_toplevel_surface(hit)) {
			return hit;
		}
		top = hit;
	}
	struct shale_dpoint point = shale_toplevel_rest_point(top, lx, ly);
	struct wlr_surface *root = shale_toplevel_surface(top);
	*surface = wlr_surface_surface_at(root, point.x, point.y, sx, sy);
	if (*surface == NULL) { /* not drawn there yet */
		*surface = root;
		*sx = point.x;
		*sy = point.y;
	}
	return top;
}

struct shale_toplevel *shale_subspace_toplevel_at(struct shale_server *server, double lx, double ly,
						  struct wlr_surface **surface, double *sx,
						  double *sy) {
	return shale_subspace_toplevel_at_for_seat(server, server->seat, lx, ly, surface, sx, sy);
}

/* Puts the pointer at this point of the window, or in the middle when the window does not show the
 * point at rest: a game has its pointer there, and turns by the difference. */
static void put_pointer_in(struct shale_server *server, struct shale_toplevel *window,
			   struct shale_dpoint place) {
	int border = shale_toplevel_border_width(window);
	struct wlr_box box = window->box;
	box = (struct wlr_box){box.x + border, box.y + border, box.width - 2 * border,
			       box.height - 2 * border};
	const struct wlr_box shown = shale_toplevel_shown_box(window);
	if (!wlr_box_intersection(&box, &box, &shown)) {
		return;
	}
	double x = box.x + box.width / 2.0, y = box.y + box.height / 2.0;
	struct shale_dpoint middle = shale_toplevel_rest_point(window, x, y);
	double same_x = x + place.x - middle.x, same_y = y + place.y - middle.y;
	if (wlr_box_contains_point(&box, same_x, same_y)) {
		x = same_x;
		y = same_y;
	}
	wlr_cursor_warp_closest(server->cursor, NULL, x, y);
	shale_zoom_follow(server);
}

/* True: a window holds the pointer, and keeps it when shale moves the window away from under it. So
 * does one that held it when the session was locked: a game can need a frame to take it again. */
static bool follow_held_window(struct shale_server *server) {
	struct shale_toplevel *window = server->focused_toplevel;
	struct wlr_seat_pointer_state *pointer = &server->seat->pointer_state;
	if (window == NULL || pointer->focused_surface == NULL ||
	    (!shale_constraints_active(server) &&
	     shale_toplevel_surface(window) != server->locked_from) ||
	    wlr_surface_get_root_surface(pointer->focused_surface) !=
		shale_toplevel_surface(window) ||
	    shale_monitor_showing(server, window) == 0) {
		return false;
	}
	struct wlr_box box = window->box;
	if (!wlr_box_contains_point(&box, server->cursor->x, server->cursor->y)) {
		put_pointer_in(server, window, (struct shale_dpoint){pointer->sx, pointer->sy});
	}
	return true;
}

void shale_pointer_return(struct shale_server *server) {
	struct shale_toplevel *window = server->focused_toplevel;
	if (window != NULL && shale_toplevel_surface(window) == server->locked_from &&
	    shale_monitor_showing(server, window) != 0) {
		put_pointer_in(server, window, server->locked_from_place);
	} else {
		server->locked_from = NULL;
	}
}

/* Looks under the pointer if that is due. It stays due while a button or a grab holds the pointer:
 * the window that got the press must also get its release, even when it is hidden by then. Until
 * the window under the pointer has settled, a shown window keeps the pointer: it may be the same
 * one, and no click is lost. A press is for the window on the monitor, drawn or not, and waits for
 * X in shale_xwayland_hold_press. */
static void pointer_lookup(struct shale_server *server, bool press) {
	if ((!server->pointer_lookup_due && !press) ||
	    server->cursor_mode != SHALE_CURSOR_PASSTHROUGH ||
	    server->overview.phase != SHALE_OVERVIEW_HIDDEN || server->workspace_change.active ||
	    server->seat->pointer_state.button_count > 0) {
		return;
	}
	bool held = server->pointer_lookup_due && follow_held_window(server);
	double sx, sy;
	struct wlr_surface *surface = NULL, *focused = server->seat->pointer_state.focused_surface;
	struct shale_toplevel *toplevel = shale_subspace_toplevel_at(
	    server, server->cursor->x, server->cursor->y, &surface, &sx, &sy);
	struct settle_search search = {
	    .x = server->cursor->x,
	    .y = server->cursor->y,
	    .focused = focused != NULL ? wlr_surface_get_root_surface(focused) : NULL,
	    .hit = toplevel,
	};
	if (held && toplevel == NULL) {
		return; /* a bar over a game does not take the pointer from it */
	}
	settle_find(server, server->seat, surface, &search);
	bool x11 = toplevel != NULL && toplevel->xwayland_surface != NULL;
	if (press && search.next != NULL) {
		/* It has not drawn the point yet, and gets the focus all the same. */
		struct shale_dpoint point =
		    shale_toplevel_rest_point(search.next, search.x, search.y);
		shale_pointer_enter(server, shale_toplevel_surface(search.next), point.x, point.y);
		return;
	}
	server->pointer_was_locked &= !press;
	if (!server->pointer_lookup_due) {
		return;
	}
	bool settles = search.next != NULL || (x11 && shale_xwayland_behind(server));
	if (settles && search.focused_shown && !press) {
		return;
	}
	if (x11 && server->pointer_was_locked && surface == focused) {
		return; /* A game can still hold the pointer, and takes a point for a motion. */
	}
	server->pointer_lookup_due = settles;
	/* The same surface gets no new enter, so tell it the new point. */
	if (pointer_enter_at_cursor(server, &sx, &sy, &toplevel)) {
		shale_pointer_send_point(server, sx, sy);
	}
}

static void run_lookup(void *data) {
	struct shale_server *server = data;
	server->pointer_lookup_idle = NULL;
	pointer_lookup(server, false);
}

void shale_pointer_schedule_lookup(struct shale_server *server) {
	server->pointer_lookup_due = true;
	if (server->seat == NULL || server->cursor == NULL || server->pointer_lookup_idle != NULL) {
		return;
	}
	server->pointer_lookup_idle = wl_event_loop_add_idle(
	    wl_display_get_event_loop(server->wl_display), run_lookup, server);
}

void shale_pointer_cover_changed(struct shale_server *server, const struct wlr_surface *surface,
				 struct wlr_box now, struct wlr_box *last) {
	now.width = surface->current.width;
	now.height = surface->current.height;
	if (!wlr_box_equal(&now, last) ||
	    (surface->current.committed & WLR_SURFACE_STATE_INPUT_REGION) != 0) {
		*last = now;
		shale_pointer_schedule_lookup(server);
	}
}

void shale_pointer_schedule_lookup_if_due(struct shale_server *server) {
	if (server->pointer_lookup_due) {
		shale_pointer_schedule_lookup(server);
	}
}

void shale_toplevel_set_position(struct shale_toplevel *toplevel, int x, int y) {
	struct wlr_scene_node *node = &toplevel->scene_tree->node;
	x += toplevel->slide.x;
	y += toplevel->slide.y;
	if (node->x != x || node->y != y) {
		wlr_scene_node_set_position(node, x, y);
		shale_pointer_geometry_changed(toplevel);
		if (shale_toplevel_subspace(toplevel) != 0) {
			shale_overview_mark_dirty(toplevel->server, toplevel->id);
		}
	}
}

/* Whether the pointer may change the focus, or the focus the pointer. */
static bool pointer_focus_allowed(struct shale_server *server) {
	return !shale_input_is_modal(server) && server->cursor_mode == SHALE_CURSOR_PASSTHROUGH &&
	       !shale_input_press_held(server) && !wlr_seat_pointer_has_grab(server->seat);
}

static void pointer_follow(void *data) {
	struct shale_server *server = data;
	server->pointer_follow_idle = NULL;
	if (server->overview.phase == SHALE_OVERVIEW_CLOSING) {
		return; /* the choice shows its window first, and calls this when it ends */
	}
	bool by_pointer = server->pointer_follow_by_pointer;
	server->pointer_follow_by_pointer = false;

	shale_id m = server->focused_monitor;
	uint32_t monitor_id = m;
	bool monitor_changed = monitor_id != server->pointer_follow_monitor_id;
	server->pointer_follow_monitor_id = monitor_id;

	struct shale_toplevel *toplevel = server->focused_toplevel;
	/* The last window may be freed: compare it, never read it. */
	bool toplevel_changed = toplevel != server->pointer_follow_toplevel;
	/* A layer surface only borrows the keyboard: when it gives it back, nothing changed. */
	if (toplevel != NULL || server->seat->keyboard_state.focused_surface == NULL) {
		server->pointer_follow_toplevel = toplevel;
	}
	if (by_pointer || !pointer_focus_allowed(server) || shale_constraints_active(server)) {
		return;
	}

	struct wlr_box box;
	if (toplevel != NULL && toplevel_changed &&
	    shale_config_get_bool(server, "pointer_follows_focus", false)) {
		box = toplevel->box;
	} else if (monitor_changed && shale_monitor_output(server, m) != NULL &&
		   shale_config_get_bool(server, "pointer_follows_monitor", false)) {
		box = shale_monitor_box(server, m);
	} else {
		return;
	}
	wlr_cursor_warp_closest(server->cursor, NULL, box.x + box.width / 2.0,
				box.y + box.height / 2.0);
	shale_zoom_follow(server);
	double sx, sy;
	if (pointer_enter_at_cursor(server, &sx, &sy, &toplevel)) {
		wlr_seat_pointer_notify_motion(server->seat, shale_now_msec(), sx, sy);
	}
	wlr_seat_pointer_notify_frame(server->seat);
}

void shale_pointer_follow(struct shale_server *server, bool by_pointer) {
	if (server->cursor == NULL) {
		return;
	}
	server->pointer_follow_by_pointer |= by_pointer;
	/* One command can pass through several windows and monitors; only the last one counts. */
	if (server->pointer_follow_idle == NULL) {
		server->pointer_follow_idle = wl_event_loop_add_idle(
		    wl_display_get_event_loop(server->wl_display), pointer_follow, server);
	}
}

/* The surface with a held button knows that the pointer is here. */
void shale_pointer_hold_here(struct shale_server *server) {
	server->hold_told = (struct shale_dpoint){server->cursor->x, server->cursor->y};
}

/* The surface that got the press keeps the pointer until the last release, also outside its box:
 * the implicit grab of wl_pointer. wlroots forgets the buttons when the focus changes, so a count
 * means that the focused surface got the press. A drag and drop enters the surfaces under it, and
 * so does a menu that opened after the press. The pointer also moves without a motion, when its
 * monitor goes. False: the motion is not for a hold. */
bool shale_pointer_hold_motion(struct shale_server *server, uint32_t time) {
	struct wlr_seat_pointer_state *state = &server->seat->pointer_state;
	struct wlr_xdg_popup *menu = shale_seat_open_menu(server);
	if (state->button_count == 0 || server->seat->drag != NULL ||
	    state->focused_surface == NULL || !state->focused_surface->mapped ||
	    (menu != NULL && menu != server->press_menu)) {
		return false;
	}
	struct shale_dpoint from = server->hold_told;
	shale_pointer_hold_here(server);
	wlr_seat_pointer_notify_motion(server->seat, time, state->sx + server->cursor->x - from.x,
				       state->sy + server->cursor->y - from.y);
	return true;
}

/* A button of the pointer, or of a pen that emulates one. The last release ends a hold: the
 * surface under the pointer gets its enter then. */
void shale_pointer_button(struct shale_server *server, uint32_t time, uint32_t button,
			  enum wl_pointer_button_state state) {
	struct wlr_seat_pointer_state *pointer = &server->seat->pointer_state;
	if (pointer->button_count == 0) {
		server->press_menu = shale_seat_open_menu(server);
		shale_pointer_hold_here(server);
	}
	struct wlr_drag *drag = server->seat->drag;
	if (drag != NULL && drag->grab_type == WLR_DRAG_GRAB_KEYBOARD_POINTER &&
	    state == WL_POINTER_BUTTON_STATE_RELEASED && button == pointer->grab_button) {
		shale_toplevel_drag_drop(server, drag);
	}
	if (state == WL_POINTER_BUTTON_STATE_PRESSED) {
		shale_xwayland_hold_press(server);
	}
	wlr_seat_pointer_notify_button(server->seat, time, button, state);
	if (state == WL_POINTER_BUTTON_STATE_RELEASED && pointer->button_count == 0) {
		wlr_seat_pointer_notify_frame(server->seat);
		shale_pointer_schedule_lookup(server);
	}
}

struct shale_toplevel *shale_window_at(struct shale_server *server, double x, double y,
				       struct wlr_surface **surface, double *sx, double *sy) {
	struct settle_search search = {.x = x, .y = y};
	search.hit = shale_subspace_toplevel_at(server, x, y, surface, sx, sy);
	settle_find(server, server->seat, *surface, &search);
	if (search.next == NULL) {
		return search.hit;
	}
	struct shale_dpoint point = shale_toplevel_rest_point(search.next, x, y);
	*surface = shale_toplevel_surface(search.next);
	*sx = point.x;
	*sy = point.y;
	return search.next;
}

void shale_press_focus(struct shale_server *server, struct shale_dpoint at,
		       struct shale_toplevel *toplevel, struct wlr_surface *surface) {
	if (toplevel == NULL) {
		shale_monitor_press(server, at.x, at.y);
	}
	if (!shale_layer_focus_surface(server, surface)) {
		shale_focus_toplevel(toplevel, surface);
	}
}

static void process_cursor_motion(struct shale_server *server, uint32_t time,
				  struct shale_dpoint from) {
	server->pointer_was_locked = false;
	if (!server->session_locked) {
		server->locked_from = NULL;
	}
	shale_zoom_follow(server);
	shale_dnd_update(server);
	if (shale_overview_handle_motion(server)) {
		return;
	}
	if (shale_cursor_mode_motion(server, time) || shale_pointer_hold_motion(server, time)) {
		return;
	}

	double sx, sy;
	struct shale_toplevel *toplevel;
	struct wlr_surface *surface = pointer_enter_at_cursor(server, &sx, &sy, &toplevel);
	if (surface != NULL) {
		wlr_seat_pointer_notify_motion(server->seat, time, sx, sy);
		shale_focus_used(server, surface);
	}
	/* Only a motion into a window focuses it. Both ends are looked up in the current scene: the
	 * seat's last surface is stale when a scene change put another window under the pointer. */
	if (!shale_config_get_bool(server, "focus_follows_pointer", false) ||
	    !pointer_focus_allowed(server)) {
		return;
	}
	toplevel =
	    shale_window_at(server, server->cursor->x, server->cursor->y, &surface, &sx, &sy);
	struct wlr_surface *from_surface = NULL;
	if (toplevel != NULL && toplevel != server->focused_toplevel &&
	    shale_window_at(server, from.x, from.y, &from_surface, &sx, &sy) != toplevel) {
		shale_pointer_follow(server, true);
		shale_focus_toplevel_in_place(toplevel, surface);
	}
}

void shale_cursor_handle_motion(struct wl_listener *listener, void *data) {
	struct shale_server *server = wl_container_of(listener, server, cursor_motion);
	struct wlr_pointer_motion_event *event = data;
	/* Physical motion is activity even when a lock or confinement
	 * swallows it before the cursor moves. */
	shale_input_activity(server, server->seat);
	shale_protocols_relative_motion(server, event->time_msec, event->delta_x, event->delta_y,
					event->unaccel_dx, event->unaccel_dy);
	double dx = event->delta_x, dy = event->delta_y;
	if (!shale_constraints_motion(server, &dx, &dy)) {
		shale_focus_used(server, server->seat->pointer_state.focused_surface);
		return;
	}
	struct shale_dpoint from = {server->cursor->x, server->cursor->y};
	wlr_cursor_move(server->cursor, &event->pointer->base, dx, dy);
	process_cursor_motion(server, event->time_msec, from);
}

/* A device that tells places, as the mouse of a VM, moved from its last one. The pointer does not
 * follow it in a lock, or over the edge of a confinement. It counts only when something else moved
 * it since. */
static struct shale_dpoint absolute_motion_to(const struct shale_server *server, double x,
					      double y) {
	const struct wlr_cursor *cursor = server->cursor;
	bool follows =
	    server->absolute.cursor.x == cursor->x && server->absolute.cursor.y == cursor->y;
	return (struct shale_dpoint){x - (follows ? server->absolute.told.x : cursor->x),
				     y - (follows ? server->absolute.told.y : cursor->y)};
}

void shale_cursor_handle_motion_absolute(struct wl_listener *listener, void *data) {
	struct shale_server *server = wl_container_of(listener, server, cursor_motion_absolute);
	struct wlr_pointer_motion_absolute_event *event = data;
	shale_input_activity(server, server->seat);
	double x, y;
	wlr_cursor_absolute_to_layout_coords(server->cursor, &event->pointer->base, event->x,
					     event->y, &x, &y);
	const struct shale_dpoint by = absolute_motion_to(server, x, y);
	const struct wlr_surface *surface = server->seat->pointer_state.focused_surface;
	struct shale_dpoint from = {server->cursor->x, server->cursor->y};
	double dx = x - from.x, dy = y - from.y;
	bool moves = shale_constraints_motion(server, &dx, &dy);
	if (moves) {
		wlr_cursor_warp_closest(server->cursor, &event->pointer->base, from.x + dx,
					from.y + dy);
	}
	server->absolute.told = (struct shale_dpoint){x, y};
	server->absolute.cursor = (struct shale_dpoint){server->cursor->x, server->cursor->y};
	if (moves) {
		process_cursor_motion(server, event->time_msec, from);
	}
	/* A jump to another window is no motion in one. Xwayland would keep it when the pointer
	 * leaves, and click so far beside the place where it comes in again. */
	if ((by.x != 0 || by.y != 0) && server->seat->pointer_state.focused_surface == surface) {
		shale_protocols_relative_motion(server, event->time_msec, by.x, by.y, by.x, by.y);
	}
}

/* Pointer actions use conventional button1/2/3 numbering. */
static enum shale_pointer_action pointer_action_for_button(struct shale_server *server,
							   uint32_t button) {
	const char *key;
	switch (button) {
	case BTN_LEFT:
		key = "pointer.left_drag";
		break;
	case BTN_MIDDLE:
		key = "pointer.middle_drag";
		break;
	case BTN_RIGHT:
		key = "pointer.right_drag";
		break;
	default:
		return POINTER_ACTION_NONE;
	}
	const char *val = shale_config_get(server, key);
	if (val == NULL) {
		return POINTER_ACTION_NONE;
	}
	if (strcmp(val, "move") == 0) {
		return POINTER_ACTION_MOVE;
	}
	if (strcmp(val, "resize_side") == 0) {
		return POINTER_ACTION_RESIZE_SIDE;
	}
	if (strcmp(val, "resize_corner") == 0) {
		return POINTER_ACTION_RESIZE_CORNER;
	}
	if (strcmp(val, "focus") == 0) {
		return POINTER_ACTION_FOCUS;
	}
	return POINTER_ACTION_NONE;
}

static uint32_t handle_edges_for(struct wlr_box r, double lx, double ly, bool corner) {
	if (corner) {
		uint32_t edges = 0;
		if (lx > r.x + r.width / 2.0) {
			edges |= WLR_EDGE_RIGHT;
		} else {
			edges |= WLR_EDGE_LEFT;
		}
		if (ly > r.y + r.height / 2.0) {
			edges |= WLR_EDGE_BOTTOM;
		} else {
			edges |= WLR_EDGE_TOP;
		}
		return edges;
	}
	double ratio = (double)r.width / (double)r.height;
	double x = lx - r.x;
	double y = ly - r.y;
	double diag_a = ratio * y;
	double diag_b = r.width - diag_a;
	if (x < diag_a) {
		if (x < diag_b) {
			return WLR_EDGE_LEFT;
		}
		return WLR_EDGE_BOTTOM;
	}
	if (x < diag_b) {
		return WLR_EDGE_TOP;
	}
	return WLR_EDGE_RIGHT;
}

void shale_cursor_handle_button(struct wl_listener *listener, void *data) {
	struct shale_server *server = wl_container_of(listener, server, cursor_button);
	struct wlr_pointer_button_event *event = data;
	if (event->state == WL_POINTER_BUTTON_STATE_PRESSED) {
		shale_input_count_action(server);
		shale_workspace_change_land(server);
		pointer_lookup(server, true);
	} else {
		shale_pointer_schedule_lookup_if_due(server);
	}
	shale_pointer_follow(server, true);

	shale_input_activity(server, server->seat);
	if (shale_trigger_button(server, event)) {
		return;
	}
	if (server->session_locked) {
		/* The surface that got a press gets the release too. */
		if (server->seat->pointer_state.button_count == 0) {
			double sx, sy;
			struct shale_toplevel *toplevel;
			pointer_enter_at_cursor(server, &sx, &sy, &toplevel);
		}
		shale_pointer_button(server, event->time_msec, event->button, event->state);
		return;
	}
	if (server->seat->drag) {
		shale_pointer_button(server, event->time_msec, event->button, event->state);
		shale_input_press_ended(server); /* a move beside a drag that a finger holds */
		return;
	}
	if (shale_overview_handle_button(server, event->button,
					 event->state == WL_POINTER_BUTTON_STATE_PRESSED)) {
		return;
	}

	if (event->state == WL_POINTER_BUTTON_STATE_RELEASED) {
		shale_pointer_button(server, event->time_msec, event->button, event->state);
		if (shale_input_press_held(server)) {
			return; /* another button: the move goes on */
		}
		if (server->cursor_mode == SHALE_CURSOR_MOVE_TILED) {
			shale_tile_drag_finish(server);
		}
		shale_floating_drag_finish(server);
		shale_reset_cursor_mode(server);
		return;
	}

	if (server->cursor_mode != SHALE_CURSOR_PASSTHROUGH) {
		return;
	}

	double sx, sy;
	struct wlr_surface *surface = NULL;
	struct shale_toplevel *toplevel =
	    shale_window_at(server, server->cursor->x, server->cursor->y, &surface, &sx, &sy);

	uint32_t mods = 0;
	struct wlr_keyboard *keyboard = wlr_seat_get_keyboard(server->seat);
	if (keyboard != NULL) {
		mods = wlr_keyboard_get_modifiers(keyboard) &
		       ~(uint32_t)(WLR_MODIFIER_CAPS | WLR_MODIFIER_MOD2);
	}
	uint32_t want_mod = 0;
	const char *modname = shale_config_get(server, "pointer.modifier");
	const char *resolved_modname = "super";
	if (modname != NULL) {
		resolved_modname = modname;
	}
	shale_modifier_from_name(resolved_modname, &want_mod);

	if (toplevel != NULL && shale_toplevel_subspace(toplevel) != 0 && want_mod != 0 &&
	    mods == want_mod && !shale_toplevel_is_fullscreen(toplevel)) {
		enum shale_pointer_action action = pointer_action_for_button(server, event->button);
		if (action == POINTER_ACTION_MOVE || action == POINTER_ACTION_RESIZE_SIDE ||
		    action == POINTER_ACTION_RESIZE_CORNER) {
			/* Interactive grabs require pointer focus on the target. The keyboard
			 * focus goes first: it closes a menu that keeps the pointer from it. */
			shale_focus_toplevel(toplevel, surface);
			if (shale_toplevel_is_tiled(toplevel)) {
				shale_toplevel_end_maximized(toplevel);
			}
			if (surface != NULL) {
				wlr_seat_pointer_notify_enter(server->seat, surface, sx, sy);
			}
			if (action == POINTER_ACTION_MOVE) {
				if (shale_toplevel_is_floating(toplevel)) {
					shale_begin_interactive(SHALE_CURSOR_MOVE, toplevel, 0);
				} else {
					server->cursor_mode = SHALE_CURSOR_MOVE_TILED;
					server->grabbed_toplevel = toplevel;
					server->grab_x = server->cursor->x - toplevel->box.x;
					server->grab_y = server->cursor->y - toplevel->box.y;
					shale_drop_preview_begin(server);
					shale_cursor_set_xcursor(server, "grab");
					wlr_seat_pointer_notify_clear_focus(server->seat);
				}
			} else {
				bool corner = action == POINTER_ACTION_RESIZE_CORNER;
				uint32_t edges = handle_edges_for(toplevel->box, server->cursor->x,
								  server->cursor->y, corner);
				if (shale_toplevel_is_floating(toplevel)) {
					shale_begin_interactive(SHALE_CURSOR_RESIZE, toplevel,
								edges);
				} else {
					shale_begin_tiled_resize(toplevel, edges);
				}
			}
			/* The compositor owns the initiating press during a
			 * grab. */
			return;
		}
	}

	/* First the focus: with it the client gets the primary selection that a middle click
	 * pastes. */
	shale_press_focus(server, (struct shale_dpoint){server->cursor->x, server->cursor->y},
			  toplevel, surface);
	shale_pointer_button(server, event->time_msec, event->button, event->state);
}

void shale_cursor_handle_axis(struct wl_listener *listener, void *data) {
	struct shale_server *server = wl_container_of(listener, server, cursor_axis);
	struct wlr_pointer_axis_event *event = data;
	shale_input_activity(server, server->seat);
	if (shale_trigger_axis(server, event) || shale_overview_handle_axis(server, event)) {
		return;
	}
	double speed = shale_input_scroll_speed(server, event->pointer);
	wlr_seat_pointer_notify_axis(server->seat, event->time_msec, event->orientation,
				     event->delta * speed,
				     (int32_t)lround(event->delta_discrete * speed), event->source,
				     event->relative_direction);
	shale_focus_used(server, server->seat->pointer_state.focused_surface);
}

void shale_cursor_handle_frame(struct wl_listener *listener, void *data) {
	(void)data;
	struct shale_server *server = wl_container_of(listener, server, cursor_frame);
	wlr_seat_pointer_notify_frame(server->seat);
}
