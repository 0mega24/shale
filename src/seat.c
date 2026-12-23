// SPDX-License-Identifier: BSD-2-Clause
#include <linux/input-event-codes.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <wlr/types/wlr_compositor.h>
#include <wlr/types/wlr_cursor.h>
#include <wlr/types/wlr_cursor_shape_v1.h>
#include <wlr/types/wlr_data_device.h>
#include <wlr/types/wlr_idle_notify_v1.h>
#include <wlr/types/wlr_keyboard.h>
#include <wlr/types/wlr_output_layout.h>
#include <scenefx/types/wlr_scene.h>
#include <wlr/types/wlr_seat.h>
#include <wlr/types/wlr_tablet_v2.h>
#include <wlr/types/wlr_xcursor_manager.h>

#include <wlr/types/wlr_xdg_dialog_v1.h>
#include "geometry.h"
#include "shale.h"

enum shale_pointer_action {
	POINTER_ACTION_NONE,
	POINTER_ACTION_FOCUS,
	POINTER_ACTION_MOVE,
	POINTER_ACTION_RESIZE_SIDE,
	POINTER_ACTION_RESIZE_CORNER,
};

static void emit_pointer_action(struct shale_server *server, struct shale_node *n,
				const char *action) {
	if (n == NULL) {
		return;
	}
	struct shale_event e = shale_node_event(server, EVENT_POINTER_ACTION, n);
	snprintf(e.str_val, sizeof(e.str_val), "%s", action);
	shale_ipc_emit(server, &e);
}

void shale_tiled_move_preview_end(struct shale_server *server) {
	server->tiled_move_target_node_id = 0;
	server->tiled_move_target_desktop_id = 0;
	server->tiled_move_target_zone = SHALE_DROP_CENTER;
	server->tiled_move_preview_anim.active = false;
	server->tiled_move_preview_fade_anim.active = false;
	if (server->tiled_move_preview != NULL) {
		wlr_scene_node_destroy(&server->tiled_move_preview->node);
		server->tiled_move_preview = NULL;
	}
}

void shale_tiled_move_preview_hide(struct shale_server *server) {
	server->tiled_move_target_node_id = 0;
	server->tiled_move_target_desktop_id = 0;
	server->tiled_move_target_zone = SHALE_DROP_CENTER;
	server->tiled_move_preview_anim.active = false;
	server->tiled_move_preview_fade_anim.active = false;
	if (server->tiled_move_preview != NULL) {
		wlr_scene_node_set_enabled(&server->tiled_move_preview->node, false);
	}
}

static void tiled_move_preview_apply(struct shale_server *server, struct wlr_box box,
				     float opacity) {
	if (server->tiled_move_preview == NULL) {
		return;
	}
	float color[4];
	memcpy(color, server->tiled_move_preview_color, sizeof(color));
	color[3] *= opacity;
	/* Scene rect colours are premultiplied. */
	for (int i = 0; i < 3; i++) {
		color[i] *= color[3];
	}
	wlr_scene_rect_set_color(server->tiled_move_preview, color);
	wlr_scene_rect_set_size(server->tiled_move_preview, box.width, box.height);
	wlr_scene_node_set_position(&server->tiled_move_preview->node, box.x, box.y);
	server->tiled_move_preview_box = box;
}

void shale_tiled_move_preview_begin(struct shale_server *server) {
	if (server->tiled_move_preview != NULL) {
		return;
	}
	float transparent[4] = {0};
	server->tiled_move_preview =
	    wlr_scene_rect_create(shale_fx_layer(server, SHALE_FX_UI), 0, 0, transparent);
	if (server->tiled_move_preview != NULL) {
		server->tiled_move_preview->accepts_input = false;
		wlr_scene_node_set_enabled(&server->tiled_move_preview->node, false);
	}
}

bool shale_tiled_move_preview_tick(struct shale_server *server, uint32_t now) {
	if (server == NULL || server->tiled_move_preview == NULL ||
	    (!server->tiled_move_preview_anim.active &&
	     !server->tiled_move_preview_fade_anim.active)) {
		return false;
	}

	struct wlr_box box = server->tiled_move_preview_box;
	struct shale_animation_state *geometry = &server->tiled_move_preview_anim;
	if (geometry->active) {
		double progress = 1.0;
		if (geometry->duration_ms > 0) {
			uint32_t elapsed = now - geometry->start_ms;
			progress = elapsed >= geometry->duration_ms
				       ? 1.0
				       : (double)elapsed / geometry->duration_ms;
		}
		double eased = shale_curve_eval(geometry->curve, progress);
		box = lerp_box(geometry->box_from, geometry->box_to, eased);
		if (progress >= 1.0) {
			geometry->active = false;
		}
	}
	if (box.width < 1) {
		box.width = 1;
	}
	if (box.height < 1) {
		box.height = 1;
	}
	float opacity = 1.0f;
	struct shale_animation_state *fade = &server->tiled_move_preview_fade_anim;
	if (fade->active) {
		double progress = 1.0;
		if (fade->duration_ms > 0) {
			uint32_t elapsed = now - fade->start_ms;
			progress = elapsed >= fade->duration_ms
				       ? 1.0
				       : (double)elapsed / fade->duration_ms;
		}
		double eased = shale_curve_eval(fade->curve, progress);
		opacity =
		    (float)(fade->opacity_from + (fade->opacity_to - fade->opacity_from) * eased);
		if (progress >= 1.0) {
			fade->active = false;
		}
	}
	tiled_move_preview_apply(server, box, opacity);
	return geometry->active || fade->active;
}

void shale_tiled_move_preview_show(struct shale_server *server, struct shale_desktop *d,
				   struct wlr_box box, bool empty_target) {
	if (server->tiled_move_preview == NULL || box.width < 1 || box.height < 1) {
		return;
	}

	float color[4];
	shale_config_get_color_for_desktop(server, d, "pointer_move_preview_color", color);
	const char *alpha_key = empty_target ? "pointer_move_preview_empty_fill_alpha"
					     : "pointer_move_preview_fill_alpha";
	double alpha =
	    shale_config_get_double_for_desktop(server, d, alpha_key, empty_target ? 0.14 : 0.35);
	if (alpha < 0.0) {
		alpha = 0.0;
	} else if (alpha > 1.0) {
		alpha = 1.0;
	}
	color[3] *= (float)alpha;
	memcpy(server->tiled_move_preview_color, color, sizeof(color));

	bool was_visible = server->tiled_move_preview->node.enabled;
	uint32_t now = shale_now_msec();
	if (server->tiled_move_preview_anim.active || server->tiled_move_preview_fade_anim.active) {
		shale_tiled_move_preview_tick(server, now);
	}
	struct wlr_box current_target = server->tiled_move_preview_anim.active
					    ? server->tiled_move_preview_anim.box_to
					    : server->tiled_move_preview_box;
	if (!was_visible) {
		int fade_duration = shale_config_get_int_for_desktop(
		    server, d, "pointer_move_preview_fade_duration_ms", 100);
		if (fade_duration < 0) {
			fade_duration = 0;
		} else if (fade_duration > 500) {
			fade_duration = 500;
		}
		server->tiled_move_preview_anim.active = false;
		server->tiled_move_preview_anim.box_from = box;
		server->tiled_move_preview_anim.box_to = box;
		server->tiled_move_preview_fade_anim = (struct shale_animation_state){
		    .active = fade_duration > 0,
		    .tracks = SHALE_ANIM_TRACK_OPACITY,
		    .start_ms = now,
		    .duration_ms = (uint32_t)fade_duration,
		    .curve = {.kind = SHALE_CURVE_EASE_OUT_SMOOTHSTEP},
		    .opacity_from = 0.0,
		    .opacity_to = 1.0,
		};
		tiled_move_preview_apply(server, box, fade_duration > 0 ? 0.0f : 1.0f);
	} else if (!wlr_box_equal(&current_target, &box)) {
		int duration = shale_config_get_int_for_desktop(
		    server, d, "pointer_move_preview_duration_ms", 120);
		if (duration < 0) {
			duration = 0;
		} else if (duration > 500) {
			duration = 500;
		}
		server->tiled_move_preview_anim = (struct shale_animation_state){
		    .active = duration > 0,
		    .tracks = SHALE_ANIM_TRACK_SCALE,
		    .start_ms = now,
		    .duration_ms = (uint32_t)duration,
		    .curve = {.kind = SHALE_CURVE_EASE_OUT_SMOOTHSTEP},
		    .box_from = server->tiled_move_preview_box,
		    .box_to = box,
		};
		if (duration == 0) {
			server->tiled_move_preview_box = box;
			if (server->tiled_move_preview_fade_anim.active) {
				shale_tiled_move_preview_tick(server, now);
			} else {
				tiled_move_preview_apply(server, box, 1.0f);
			}
		}
	}
	int radius = shale_config_get_int_for_desktop(server, d, "corner.radius", 0);
	if (radius < 0) {
		radius = 0;
	}
	if (radius > box.width / 2) {
		radius = box.width / 2;
	}
	if (radius > box.height / 2) {
		radius = box.height / 2;
	}
	wlr_scene_rect_set_corner_radius(server->tiled_move_preview, radius);
	wlr_scene_node_set_enabled(&server->tiled_move_preview->node, true);
	wlr_scene_node_raise_to_top(&server->tiled_move_preview->node);
	if (server->tiled_move_preview_anim.active || server->tiled_move_preview_fade_anim.active) {
		shale_animation_kick(server);
	}
}

struct wlr_box shale_tiled_empty_drop_box(struct wlr_box box, double scale) {
	if (scale < 0.1) {
		scale = 0.1;
	} else if (scale > 1.0) {
		scale = 1.0;
	}
	int width = (int)(box.width * scale);
	int height = (int)(box.height * scale);
	if (width < 1) {
		width = 1;
	}
	if (height < 1) {
		height = 1;
	}
	return (struct wlr_box){
	    .x = box.x + (box.width - width) / 2,
	    .y = box.y + (box.height - height) / 2,
	    .width = width,
	    .height = height,
	};
}

enum shale_tiled_drop_zone shale_tiled_drop_box(struct wlr_box target, double lx, double ly,
						struct wlr_box *preview) {
	int thickness = target.width < target.height ? target.width : target.height;
	thickness = thickness * 3 / 10;
	if (thickness < 1) {
		thickness = 1;
	}

	double distances[4] = {
	    ly - target.y,
	    lx - target.x,
	    target.x + target.width - lx,
	    target.y + target.height - ly,
	};
	enum shale_tiled_drop_zone zones[4] = {
	    SHALE_DROP_NORTH,
	    SHALE_DROP_WEST,
	    SHALE_DROP_EAST,
	    SHALE_DROP_SOUTH,
	};
	int closest = 0;
	for (int i = 1; i < 4; i++) {
		if (distances[i] < distances[closest]) {
			closest = i;
		}
	}
	enum shale_tiled_drop_zone zone =
	    distances[closest] <= thickness ? zones[closest] : SHALE_DROP_CENTER;
	if (preview == NULL) {
		return zone;
	}
	*preview = target;
	switch (zone) {
	case SHALE_DROP_NORTH:
		preview->height = thickness;
		break;
	case SHALE_DROP_EAST:
		preview->x += preview->width - thickness;
		preview->width = thickness;
		break;
	case SHALE_DROP_SOUTH:
		preview->y += preview->height - thickness;
		preview->height = thickness;
		break;
	case SHALE_DROP_WEST:
		preview->width = thickness;
		break;
	case SHALE_DROP_CENTER:
		preview->x += thickness;
		preview->y += thickness;
		preview->width -= thickness * 2;
		preview->height -= thickness * 2;
		if (preview->width < 1) {
			preview->width = 1;
		}
		if (preview->height < 1) {
			preview->height = 1;
		}
		break;
	}
	return zone;
}

struct shale_desktop *shale_desktop_find_by_id(struct shale_server *server, uint32_t id) {
	if (id == 0) {
		return NULL;
	}
	for (struct shale_monitor *m = server->mon_head; m != NULL; m = m->next) {
		if (m->desk == NULL && m->blank.id == id) {
			return &m->blank;
		}
		for (struct shale_desktop *d = m->desk_head; d != NULL; d = d->next) {
			if (d->id == id) {
				return d;
			}
		}
	}
	return NULL;
}

/* Record a successful focus on the window's desktop, so a desktop switch can return to it. */
void shale_desktop_note_focus(struct shale_server *server, struct shale_toplevel *toplevel) {
	shale_history_add(server, toplevel->node);
	shale_events_mark(server, SHALE_EVENTS_FOCUS);
	if (toplevel->node != NULL && toplevel->floating_entry == NULL) {
		struct shale_desktop *d = shale_node_owning_desktop(server, toplevel->node);
		if (d == NULL) {
			d = shale_focused_desktop(server);
		}
		if (d != NULL && d->monitor != NULL) {
			shale_desktop_set_current(server, d);
		}
		if (d != NULL) {
			d->focus = toplevel->node;
			d->focus_floating = false;
		}
	} else if (toplevel->floating_entry != NULL) {
		if (toplevel->floating_entry->desktop != NULL) {
			toplevel->floating_entry->desktop->focus_floating = true;
		}
		wl_list_remove(&toplevel->floating_entry->link);
		wl_list_insert(server->floating.entries.prev, &toplevel->floating_entry->link);
		struct shale_monitor *m = shale_toplevel_monitor(server, toplevel);
		if (toplevel->floating_entry->desktop != NULL &&
		    toplevel->floating_entry->desktop->monitor == m) {
			shale_desktop_set_current(server, toplevel->floating_entry->desktop);
		} else if (m != NULL) {
			server->mon = m;
		}
	}
}

/* The window or layer surface that a popup, or a popup of a popup, belongs to. */
struct wlr_surface *shale_popup_owner(struct wlr_surface *surface) {
	struct wlr_surface *root = wlr_surface_get_root_surface(surface);
	struct wlr_xdg_popup *popup;
	while ((popup = wlr_xdg_popup_try_from_wlr_surface(root)) != NULL &&
	       popup->parent != NULL) {
		root = wlr_surface_get_root_surface(popup->parent);
	}
	return root;
}

/* The open menu: the top popup of the keyboard grab. */
static struct wlr_xdg_popup *open_menu(struct shale_server *server) {
	if (!wlr_seat_keyboard_has_grab(server->seat)) {
		return NULL;
	}
	struct wlr_xdg_popup_grab *grab;
	wl_list_for_each(grab, &server->xdg_shell->popup_grabs, link) {
		if (server->seat->keyboard_state.grab == &grab->keyboard_grab &&
		    !wl_list_empty(&grab->popups)) {
			struct wlr_xdg_popup *popup =
			    wl_container_of(grab->popups.next, popup, grab_link);
			return popup;
		}
	}
	return NULL;
}

/* Each change of the keyboard focus goes through here; NULL: no surface. wlroots ignores an enter
 * while a menu has its grab: the menu of another window closes first, its own window gets the
 * keyboard past the grab. */
void shale_keyboard_enter(struct shale_server *server, struct wlr_surface *surface) {
	struct wlr_seat *seat = server->seat;
	struct wlr_xdg_popup *menu = open_menu(server);
	struct wlr_surface *owner = menu != NULL ? shale_popup_owner(menu->base->surface) : NULL;
	double dx = 0, dy = 0;
	server->pointer_was_locked |= !shale_constraints_motion(server, &dx, &dy);
	shale_events_mark(server, SHALE_EVENTS_FOCUS);
	if (owner != NULL && owner != surface) {
		wlr_seat_keyboard_end_grab(seat);
	}
	if (surface == NULL) {
		shale_xwayland_end_hold(server);
		wlr_seat_keyboard_clear_focus(seat);
		return;
	}
	struct wlr_keyboard *keyboard = wlr_seat_get_keyboard(seat);
	uint32_t keys[WLR_KEYBOARD_KEYS_CAP];
	size_t count = shale_input_forwarded_keys(server, keyboard, keys);
	(owner == surface ? wlr_seat_keyboard_enter : wlr_seat_keyboard_notify_enter)(
	    seat, surface, keys, count, keyboard != NULL ? &keyboard->modifiers : NULL);
}

bool shale_toplevel_has_screen(struct shale_toplevel *toplevel) {
	/* A scratchpad window or an X11 menu has no desktop: it shows on the focused monitor. */
	struct shale_desktop *d = shale_toplevel_desktop(toplevel);
	struct shale_monitor *m = d != NULL ? d->monitor : shale_focused_monitor(toplevel->server);
	return m == NULL || shale_monitor_live(m);
}

static bool toplevel_hidden(struct shale_toplevel *toplevel) {
	return toplevel->node != NULL && (toplevel->flags & NODE_FLAG_HIDDEN);
}

bool shale_toplevel_show_for_focus(struct shale_toplevel *toplevel) {
	struct shale_server *server = toplevel->server;
	if (shale_layer_defer_activation(toplevel)) {
		return false;
	}
	struct shale_desktop *desktop = shale_toplevel_desktop(toplevel);
	if (!toplevel_hidden(toplevel) || desktop == NULL ||
	    !shale_monitor_live(desktop->monitor) || server->session_locked) {
		return true;
	}
	shale_scratchpad_show_family(toplevel);
	shale_toplevel_set_minimized(toplevel, false);
	shale_tree_set_flag(toplevel, NODE_FLAG_HIDDEN, false);
	struct shale_event e = shale_node_event(server, EVENT_NODE_FLAG, toplevel->node);
	snprintf(e.str_val, sizeof(e.str_val), "hidden");
	shale_ipc_emit(server, &e);
	return true;
}

void shale_focus_toplevel(struct shale_toplevel *toplevel, struct wlr_surface *surface) {
	if (toplevel == NULL || !shale_toplevel_has_screen(toplevel) || toplevel_hidden(toplevel)) {
		return;
	}
	struct shale_server *server = toplevel->server;
	if (server->session_locked) {
		return;
	}
	if (shale_layer_focus_exclusive(server)) {
		return;
	}
	/* Menus/tooltips inherit their X11 owner's keyboard focus/grab. Moving
	 * seat focus to an unfocusable OR popup deactivates the owner and makes
	 * Wine dismiss the menu on the opening click's release. */
	if (!shale_xwayland_wants_focus(toplevel)) {
		return;
	}
	shale_layer_forget_focus(server);
	shale_toplevel_set_minimized(toplevel, false);
	/* A modal xdg child receives attempts to focus its parent. Nesting is
	 * bounded even though wlroots rejects parent cycles. */
	for (unsigned depth = 0; depth < 64 && toplevel->xdg_toplevel != NULL; depth++) {
		struct shale_toplevel *child, *modal = NULL;
		wl_list_for_each(child, &server->capture_toplevels, capture_link) {
			if (child->xdg_toplevel == NULL ||
			    child->xdg_toplevel->parent != toplevel->xdg_toplevel ||
			    !shale_toplevel_surface(child)->mapped ||
			    !shale_toplevel_has_screen(child) || toplevel_hidden(child)) {
				continue;
			}
			struct wlr_xdg_dialog_v1 *dialog =
			    wlr_xdg_dialog_v1_try_from_wlr_xdg_toplevel(child->xdg_toplevel);
			if (dialog != NULL && dialog->modal) {
				modal = child;
				break;
			}
		}
		if (modal == NULL) {
			break;
		}
		toplevel = modal;
		surface = shale_toplevel_surface(modal);
	}
	struct shale_monitor *previous_monitor = shale_focused_monitor(server);
	struct shale_desktop *previous_desktop = shale_focused_desktop(server);
	struct shale_desktop *owner = shale_toplevel_desktop(toplevel);
	/* Explicit focus may target an inactive workspace (IPC or a taskbar).
	 * Make that workspace visible before delivering keyboard focus. */
	shale_desktop_show(server, owner);
	struct wlr_seat *seat = server->seat;
	struct wlr_surface *prev_surface = seat->keyboard_state.focused_surface;
	struct wlr_surface *prev_root = NULL;
	if (prev_surface != NULL) {
		prev_root = wlr_surface_get_root_surface(prev_surface);
	}
	struct wlr_surface *root_surface = shale_toplevel_surface(toplevel);
	/* A click on an xdg popup keeps keyboard focus on its toplevel.
	 * Chrome menus take no grab and close on wl_keyboard.leave. */
	if (surface != NULL &&
	    wlr_xdg_popup_try_from_wlr_surface(wlr_surface_get_root_surface(surface)) == NULL) {
		root_surface = wlr_surface_get_root_surface(surface);
	}
	struct shale_toplevel *prev_toplevel = server->focused_toplevel;
	bool same_surface = prev_root == root_surface;
	/* In a drag the seat keeps its surface, also when another window got the focus. */
	if (prev_toplevel != NULL && (!same_surface || prev_toplevel != toplevel)) {
		shale_toplevel_set_activated(prev_toplevel, false);
	}
	if (toplevel->node == NULL && toplevel->scratchpad_entry == NULL) {
		wlr_scene_node_raise_to_top(&toplevel->scene_tree->node); /* not in the restack */
	}
	shale_toplevel_set_activated(toplevel, true);
	if (!same_surface) {
		shale_keyboard_enter(server, root_surface);
	}
	server->focused_toplevel = toplevel;
	/* Successful user focus acknowledges attention, including a repeat
	 * focus request for the already focused surface. Denied focus above
	 * must leave attention untouched. */
	if (toplevel->node && (toplevel->flags & NODE_FLAG_URGENT)) {
		shale_tree_set_flag(toplevel, NODE_FLAG_URGENT, false);
	}
	if (prev_toplevel != NULL && prev_toplevel != toplevel) {
		shale_border_update(prev_toplevel, false);
		shale_effects_apply_toplevel(prev_toplevel);
	}
	shale_border_update(toplevel, true);
	shale_effects_apply_toplevel(toplevel);

	shale_desktop_note_focus(server, toplevel);
	shale_pointer_follow(server, false);

	shale_scratchpad_hide_others(server, toplevel);

	shale_scene_restack(server);
	/* Pointer and protocol focus must notify workspace bars too, rather
	 * than relying on the IPC command dispatcher to publish the change. */
	struct shale_monitor *monitor = shale_focused_monitor(server);
	struct shale_desktop *desktop = shale_focused_desktop(server);
	if (monitor != previous_monitor && monitor != NULL) {
		struct shale_event e = {.type = EVENT_MONITOR_FOCUS, .monitor_id = monitor->id};
		shale_ipc_emit(server, &e);
	}
	if (desktop != NULL && monitor != NULL &&
	    (desktop != previous_desktop || monitor != previous_monitor)) {
		struct shale_event e = {.type = EVENT_DESKTOP_FOCUS,
					.monitor_id = monitor->id,
					.desktop_id = desktop->id};
		shale_ipc_emit(server, &e);
	}
	if (toplevel->node != NULL) {
		struct shale_event e = shale_node_event(server, EVENT_NODE_FOCUS, toplevel->node);
		shale_ipc_emit(server, &e);
	}
}

/* By the picture on the screen. */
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
	if (*surface == NULL && toplevel != NULL) {
		*surface = shale_toplevel_surface(toplevel);
	}

	return toplevel;
}

struct fallback_search {
	struct shale_server *server;
	struct shale_toplevel *leaving;
	struct shale_desktop *desktop;
	bool tiled_only;
	struct shale_toplevel *found;
};

static bool fallback_candidate(struct fallback_search *search, struct shale_toplevel *top) {
	return top != NULL && top != search->leaving &&
	       (top->node != NULL ||
		(top->scratchpad_entry != NULL && !shale_toplevel_hiding(top))) &&
	       !top->minimized && top->scene_tree->node.enabled &&
	       shale_toplevel_surface(top) != NULL && shale_toplevel_surface(top)->mapped;
}

static void fallback_visit(struct shale_node *n, void *data) {
	struct fallback_search *search = data;
	if (search->found != NULL || !fallback_candidate(search, n->client)) {
		return;
	}
	struct shale_floating_entry *floating = n->client->floating_entry;
	struct shale_desktop *owner =
	    floating != NULL ? floating->desktop : shale_node_owning_desktop(search->server, n);
	if (owner == search->desktop && (floating == NULL || !search->tiled_only)) {
		search->found = n->client;
	}
}

struct shale_toplevel *shale_focus_history(struct shale_server *server,
					   struct shale_desktop *desktop,
					   struct shale_toplevel *leaving, bool tiled_only) {
	struct fallback_search search = {
	    .server = server, .leaving = leaving, .desktop = desktop, .tiled_only = tiled_only};
	shale_history_for_each(server, fallback_visit, &search);
	return search.found;
}

void shale_focus_fallback(struct shale_server *server, struct shale_toplevel *leaving) {
	if (server->focused_toplevel != leaving) {
		return;
	}
	struct fallback_search search = {
	    .server = server,
	    .leaving = leaving,
	    .desktop = shale_focused_desktop(server),
	};
	/* A closing dialog hands focus back to the window that owns it. */
	struct shale_toplevel *parent = NULL;
	if (leaving->xwayland_surface != NULL && leaving->xwayland_surface->parent != NULL) {
		parent = leaving->xwayland_surface->parent->data;
	} else if (leaving->xdg_toplevel != NULL && leaving->xdg_toplevel->parent != NULL) {
		struct shale_toplevel *top;
		wl_list_for_each(top, &server->capture_toplevels, capture_link) {
			if (top->xdg_toplevel == leaving->xdg_toplevel->parent) {
				parent = top;
				break;
			}
		}
	}
	if (fallback_candidate(&search, parent)) {
		search.found = parent;
	}
	if (search.found == NULL && search.desktop != NULL) {
		search.found = shale_focus_history(server, search.desktop, leaving, false);
		/* Focus moves floating entries to the tail: newest last. */
		struct shale_floating_entry *entry;
		wl_list_for_each_reverse(entry, &server->floating.entries, link) {
			if (search.found != NULL) {
				break;
			}
			if (entry->desktop == search.desktop &&
			    fallback_candidate(&search, entry->toplevel)) {
				search.found = entry->toplevel;
			}
		}
	}
	if (search.found != NULL) {
		shale_focus_toplevel(search.found, shale_toplevel_surface(search.found));
		if (server->focused_toplevel != leaving) {
			return;
		}
	}
	server->focused_toplevel = NULL;
	shale_toplevel_set_activated(leaving, false);
	shale_border_update(leaving, false);
	shale_keyboard_enter(server, NULL);
	shale_pointer_follow(server, false);
}

void shale_cursor_set_xcursor(struct shale_server *server, const char *name) {
	wlr_cursor_set_xcursor(server->cursor, server->cursor_mgr, name);
	server->cursor_hidden = false;
}

void shale_cursor_hide(struct shale_server *server) {
	wlr_cursor_unset_image(server->cursor);
	server->cursor_hidden = true;
}

void shale_reset_cursor_mode(struct shale_server *server) {
	bool reset_drag_cursor = server->cursor_mode == SHALE_CURSOR_MOVE_TILED;
	switch (server->cursor_mode) {
	case SHALE_CURSOR_MOVE:
	case SHALE_CURSOR_MOVE_TILED: {
		struct shale_node *move_node = NULL;
		if (server->grabbed_toplevel != NULL) {
			move_node = server->grabbed_toplevel->node;
		}
		emit_pointer_action(server, move_node, "move_end");
		break;
	}
	case SHALE_CURSOR_RESIZE: {
		struct shale_node *resize_node = NULL;
		if (server->grabbed_toplevel != NULL) {
			resize_node = server->grabbed_toplevel->node;
		}
		emit_pointer_action(server, resize_node, "resize_end");
		break;
	}
	case SHALE_CURSOR_RESIZE_TILED: {
		struct shale_node *fence = server->resize_fence_h;
		if (server->resize_fence_v != NULL) {
			fence = server->resize_fence_v;
		}
		emit_pointer_action(server, fence, "resize_end");
		break;
	}
	case SHALE_CURSOR_PASSTHROUGH:
		break;
	}
	server->cursor_mode = SHALE_CURSOR_PASSTHROUGH;
	server->grabbed_toplevel = NULL;
	server->resize_fence_v = NULL;
	server->resize_fence_h = NULL;
	shale_tiled_move_preview_end(server);
	if (reset_drag_cursor) {
		shale_cursor_set_xcursor(server, "default");
	}
}

static void process_cursor_move(struct shale_server *server, uint32_t time) {
	(void)time;
	struct shale_toplevel *toplevel = server->grabbed_toplevel;
	if (toplevel == NULL || toplevel->node == NULL || toplevel->scene_tree == NULL) {
		shale_reset_cursor_mode(server);
		return;
	}
	int x = (int)(server->cursor->x - server->grab_x);
	int y = (int)(server->cursor->y - server->grab_y);
	if (toplevel->node != NULL) {
		toplevel->node->rectangle.x = x;
		toplevel->node->rectangle.y = y;
		shale_toplevel_apply_outer_box_immediate(toplevel, toplevel->node->rectangle);
		shale_floating_update_desktop(toplevel);
		shale_border_update(toplevel, shale_toplevel_is_focused(server, toplevel));
	}
}

static void process_cursor_resize(struct shale_server *server, uint32_t time) {
	(void)time;
	struct shale_toplevel *toplevel = server->grabbed_toplevel;
	double border_x = server->cursor->x - server->grab_x;
	double border_y = server->cursor->y - server->grab_y;
	int new_left = server->grab_geobox.x;
	int new_right = server->grab_geobox.x + server->grab_geobox.width;
	int new_top = server->grab_geobox.y;
	int new_bottom = server->grab_geobox.y + server->grab_geobox.height;

	if (server->resize_edges & WLR_EDGE_TOP) {
		new_top = (int)border_y;
		if (new_top >= new_bottom) {
			new_top = new_bottom - 1;
		}
	} else if (server->resize_edges & WLR_EDGE_BOTTOM) {
		new_bottom = (int)border_y;
		if (new_bottom <= new_top) {
			new_bottom = new_top + 1;
		}
	}
	if (server->resize_edges & WLR_EDGE_LEFT) {
		new_left = (int)border_x;
		if (new_left >= new_right) {
			new_left = new_right - 1;
		}
	} else if (server->resize_edges & WLR_EDGE_RIGHT) {
		new_right = (int)border_x;
		if (new_right <= new_left) {
			new_right = new_left + 1;
		}
	}

	int new_width = new_right - new_left;
	int new_height = new_bottom - new_top;

	if (toplevel->node != NULL) {
		toplevel->node->rectangle =
		    (struct wlr_box){new_left, new_top, new_width, new_height};
		shale_toplevel_apply_outer_box_immediate(toplevel, toplevel->node->rectangle);
		shale_floating_update_desktop(toplevel);
		shale_border_update(toplevel, shale_toplevel_is_focused(server, toplevel));
	}
}

static double clamp_unit_interval(double value) {
	if (value < 0.0) {
		return 0.0;
	}
	if (value > 1.0) {
		return 1.0;
	}
	return value;
}

static void process_tiled_resize(struct shale_server *server) {
	double dx = server->cursor->x - server->tiled_grab_x;
	double dy = server->cursor->y - server->tiled_grab_y;
	server->tiled_grab_x = server->cursor->x;
	server->tiled_grab_y = server->cursor->y;

	if (server->resize_fence_v != NULL) {
		struct shale_node *f = server->resize_fence_v;
		double sr = f->split_ratio + dx / (double)f->rectangle.width;
		f->split_ratio = clamp_unit_interval(sr);
	}
	if (server->resize_fence_h != NULL) {
		struct shale_node *f = server->resize_fence_h;
		double sr = f->split_ratio + dy / (double)f->rectangle.height;
		f->split_ratio = clamp_unit_interval(sr);
	}
	shale_tree_relayout_node(server, server->resize_fence_v != NULL ? server->resize_fence_v
									: server->resize_fence_h);
}

/* Tiled drags preview a target without mutating the BSP tree; release commits
 * the move through the normal animated geometry path. */
static void process_tiled_move(struct shale_server *server) {
	struct shale_toplevel *dragged = server->grabbed_toplevel;
	struct shale_node *current = NULL;
	if (dragged != NULL) {
		current = dragged->node;
	}
	if (current == NULL) {
		shale_reset_cursor_mode(server);
		return;
	}

	double sx, sy;
	struct wlr_surface *surface = NULL;
	struct shale_toplevel *other = shale_desktop_toplevel_at(
	    server, server->cursor->x, server->cursor->y, &surface, &sx, &sy);
	if (other != NULL && other->node != NULL && other->node != current &&
	    shale_node_is_tiled(other->node)) {
		struct shale_desktop *dest_d = shale_node_owning_desktop(server, other->node);
		server->tiled_move_target_node_id = other->node->id;
		server->tiled_move_target_desktop_id = 0;
		struct wlr_box preview;
		server->tiled_move_target_zone = shale_tiled_drop_box(
		    other->node->rectangle, server->cursor->x, server->cursor->y, &preview);
		if (server->tiled_move_target_zone != SHALE_DROP_CENTER &&
		    !shale_tree_can_move_toplevel_to_edge(server, dragged, other->node,
							  server->tiled_move_target_zone)) {
			shale_tiled_move_preview_hide(server);
			return;
		}
		shale_tiled_move_preview_show(server, dest_d, preview, false);
		return;
	}

	/* An empty desktop uses its complete layout area as the drop target. */
	struct shale_desktop *dest = shale_desktop_at(server, server->cursor->x, server->cursor->y);
	if (dest != NULL && shale_first_extrema(dest->root) == NULL &&
	    dest != shale_node_owning_desktop(server, current)) {
		server->tiled_move_target_node_id = 0;
		server->tiled_move_target_desktop_id = dest->id;
		server->tiled_move_target_zone = SHALE_DROP_CENTER;
		double scale = shale_config_get_double_for_desktop(
		    server, dest, "pointer_move_preview_empty_scale", 0.72);
		struct wlr_box preview =
		    shale_tiled_empty_drop_box(shale_desktop_layout_rect(dest), scale);
		shale_tiled_move_preview_show(server, dest, preview, true);
		return;
	}

	shale_tiled_move_preview_hide(server);
}

static void finish_tiled_move(struct shale_server *server) {
	struct shale_toplevel *dragged = server->grabbed_toplevel;
	if (dragged == NULL || dragged->node == NULL) {
		return;
	}

	struct shale_node *target = shale_tree_find_node(server, server->tiled_move_target_node_id);
	if (target != NULL) {
		shale_tree_drop_toplevel(server, dragged, target, server->tiled_move_target_zone);
	} else {
		struct shale_desktop *dest =
		    shale_desktop_find_by_id(server, server->tiled_move_target_desktop_id);
		if (dest != NULL && shale_first_extrema(dest->root) == NULL) {
			shale_tree_move_toplevel_to_desktop(server, dragged, dest);
		}
	}

	shale_focus_moved_toplevel(server, dragged);
}

void shale_focus_moved_toplevel(struct shale_server *server, struct shale_toplevel *moved) {
	struct shale_desktop *owner = shale_node_owning_desktop(server, moved->node);
	if (owner != NULL && owner->monitor != NULL) {
		shale_monitor_focus(server, owner->monitor);
	}
	shale_focus_toplevel(moved, shale_toplevel_surface(moved));
	shale_refocus_hidden(server);
}

/* NULL: no surface. In a menu that opened with a press the held button stays pressed, so the item
 * gets its release: the enter of wlroots goes to the grab too, but forgets the button. */
void shale_pointer_enter(struct shale_server *server, struct wlr_surface *surface, double sx,
			 double sy) {
	struct wlr_seat_pointer_grab *grab = server->seat->pointer_state.grab;
	if (surface != server->seat->pointer_state.focused_surface) {
		server->pointer_was_locked = false;
	}
	if (surface == NULL) {
		shale_xwayland_end_hold(server);
		wlr_seat_pointer_notify_clear_focus(server->seat);
	} else if (open_menu(server) != NULL) {
		grab->interface->enter(grab, surface, sx, sy);
	} else {
		wlr_seat_pointer_notify_enter(server->seat, surface, sx, sy);
	}
}

static struct wlr_surface *pointer_enter_at_cursor(struct shale_server *server, double *sx,
						   double *sy, struct shale_toplevel **toplevel) {
	struct wlr_surface *surface = NULL;
	*toplevel = shale_desktop_toplevel_at(server, server->cursor->x, server->cursor->y,
					      &surface, sx, sy);
	if (*toplevel == NULL) {
		shale_session_lock_default_cursor(server);
	}
	shale_pointer_enter(server, surface, *sx, *sy);
	return surface;
}

void shale_pointer_send_point(struct shale_server *server, double sx, double sy) {
	double dx = 0, dy = 0;
	struct wlr_surface *surface = server->seat->pointer_state.focused_surface;
	if (!shale_constraints_motion(server, &dx, &dy)) {
		return; /* a pointer lock */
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
	bool focused_shown;		/* its window is still on the screen */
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

/* Visits the windows on the screen; surface is what the lookup found there. */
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
	if (server->session_locked) {
		return;
	}
	struct shale_toplevel *top;
	wl_list_for_each(top, &server->capture_toplevels, capture_link) {
		settle_visit(top, search);
	}
}

/* X has a window at its new place while an animation still moves the picture there. So the place at
 * the end counts, for the choice of the window and for the point in it, and for Wayland too. */
struct shale_toplevel *shale_desktop_toplevel_at_for_seat(struct shale_server *server,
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

struct shale_toplevel *shale_desktop_toplevel_at(struct shale_server *server, double lx, double ly,
						 struct wlr_surface **surface, double *sx,
						 double *sy) {
	return shale_desktop_toplevel_at_for_seat(server, server->seat, lx, ly, surface, sx, sy);
}

/* Looks under the pointer if that is due. It stays due while a button or a grab holds the pointer:
 * the window that got the press must also get its release, even when it is hidden by then. Until
 * the window under the pointer has settled, a shown window keeps the pointer: it may be the same
 * one, and no click is lost. A press is for the window on the screen, drawn or not, and waits for X
 * in shale_xwayland_hold_press. */
static void pointer_lookup(struct shale_server *server, bool press) {
	if ((!server->pointer_rebase_due && !press) ||
	    server->cursor_mode != SHALE_CURSOR_PASSTHROUGH ||
	    server->overview.phase != SHALE_OVERVIEW_HIDDEN ||
	    server->seat->pointer_state.button_count > 0) {
		return;
	}
	double sx, sy;
	struct wlr_surface *surface = NULL, *focused = server->seat->pointer_state.focused_surface;
	struct shale_toplevel *toplevel = shale_desktop_toplevel_at(
	    server, server->cursor->x, server->cursor->y, &surface, &sx, &sy);
	struct settle_search search = {
	    .x = server->cursor->x,
	    .y = server->cursor->y,
	    .focused = focused != NULL ? wlr_surface_get_root_surface(focused) : NULL,
	    .hit = toplevel,
	};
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
	if (!server->pointer_rebase_due) {
		return;
	}
	bool settles = search.next != NULL || (x11 && shale_xwayland_behind(server));
	if (settles && search.focused_shown && !press) {
		return;
	}
	if (x11 && server->pointer_was_locked && surface == focused) {
		return; /* A game can still hold the pointer, and takes a point for a motion. */
	}
	server->pointer_rebase_due = settles;
	/* The same surface gets no new enter, so tell it the new point. */
	if (pointer_enter_at_cursor(server, &sx, &sy, &toplevel)) {
		shale_pointer_send_point(server, sx, sy);
	}
}

static void pointer_rebase(void *data) {
	struct shale_server *server = data;
	server->pointer_rebase_idle = NULL;
	pointer_lookup(server, false);
}

void shale_pointer_rebase(struct shale_server *server) {
	server->pointer_rebase_due = true;
	if (server->seat == NULL || server->cursor == NULL || server->pointer_rebase_idle != NULL) {
		return;
	}
	server->pointer_rebase_idle = wl_event_loop_add_idle(
	    wl_display_get_event_loop(server->wl_display), pointer_rebase, server);
}

void shale_pointer_rebase_if_due(struct shale_server *server) {
	if (server->pointer_rebase_due) {
		shale_pointer_rebase(server);
	}
}

void shale_toplevel_set_position(struct shale_toplevel *toplevel, int x, int y) {
	struct wlr_scene_node *node = &toplevel->scene_tree->node;
	if (node->x != x || node->y != y) {
		wlr_scene_node_set_position(node, x, y);
		shale_pointer_geometry_changed(toplevel);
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
	bool by_pointer = server->pointer_follow_by_pointer;
	server->pointer_follow_by_pointer = false;

	struct shale_monitor *m = server->mon;
	uint32_t monitor_id = m != NULL ? m->id : 0;
	bool monitor_changed = monitor_id != server->pointer_follow_monitor_id;
	server->pointer_follow_monitor_id = monitor_id;

	struct shale_toplevel *toplevel = server->focused_toplevel;
	/* The last window may be freed: compare it, never read it. */
	bool toplevel_changed = toplevel != server->pointer_follow_toplevel;
	/* A layer surface only borrows the keyboard: when it gives it back, nothing changed. */
	if (toplevel != NULL || server->seat->keyboard_state.focused_surface == NULL) {
		server->pointer_follow_toplevel = toplevel;
	}
	if (by_pointer || !pointer_focus_allowed(server)) {
		return;
	}

	struct wlr_box box;
	if (toplevel != NULL && toplevel_changed &&
	    shale_config_get_bool(server, "pointer_follows_focus", false)) {
		box = shale_toplevel_rest_box(toplevel);
	} else if (monitor_changed && m != NULL && m->output != NULL &&
		   shale_config_get_bool(server, "pointer_follows_monitor", false)) {
		box = m->rectangle;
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
 * screen goes. False: the motion is not for a hold. */
bool shale_pointer_hold_motion(struct shale_server *server, uint32_t time) {
	struct wlr_seat_pointer_state *state = &server->seat->pointer_state;
	struct wlr_xdg_popup *menu = open_menu(server);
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
		server->press_menu = open_menu(server);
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
		shale_pointer_rebase(server);
	}
}

struct shale_toplevel *shale_window_at(struct shale_server *server, double x, double y,
				       struct wlr_surface **surface, double *sx, double *sy) {
	struct settle_search search = {.x = x, .y = y};
	search.hit = shale_desktop_toplevel_at(server, x, y, surface, sx, sy);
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

bool shale_cursor_mode_motion(struct shale_server *server, uint32_t time) {
	switch (server->cursor_mode) {
	case SHALE_CURSOR_PASSTHROUGH:
		return false;
	case SHALE_CURSOR_MOVE:
		process_cursor_move(server, time);
		break;
	case SHALE_CURSOR_RESIZE:
		process_cursor_resize(server, time);
		break;
	case SHALE_CURSOR_RESIZE_TILED:
		process_tiled_resize(server);
		break;
	case SHALE_CURSOR_MOVE_TILED:
		process_tiled_move(server);
		break;
	}
	/* The window goes along: its point under the pointer stays. */
	shale_pointer_hold_here(server);
	return true;
}

static void process_cursor_motion(struct shale_server *server, uint32_t time,
				  struct shale_dpoint from) {
	server->pointer_was_locked = false;
	shale_zoom_follow(server);
	shale_dnd_update(server);
	shale_input_activity(server, server->seat);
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
		shale_focus_toplevel(toplevel, surface);
	}
}

static void server_cursor_motion(struct wl_listener *listener, void *data) {
	struct shale_server *server = wl_container_of(listener, server, cursor_motion);
	struct wlr_pointer_motion_event *event = data;
	/* Physical motion is activity even when a lock or confinement
	 * swallows it before the cursor moves. */
	shale_input_activity(server, server->seat);
	shale_protocols_relative_motion(server, event->time_msec, event->delta_x, event->delta_y,
					event->unaccel_dx, event->unaccel_dy);
	double dx = event->delta_x, dy = event->delta_y;
	if (!shale_constraints_motion(server, &dx, &dy)) {
		return;
	}
	struct shale_dpoint from = {server->cursor->x, server->cursor->y};
	wlr_cursor_move(server->cursor, &event->pointer->base, dx, dy);
	process_cursor_motion(server, event->time_msec, from);
}

static void server_cursor_motion_absolute(struct wl_listener *listener, void *data) {
	struct shale_server *server = wl_container_of(listener, server, cursor_motion_absolute);
	struct wlr_pointer_motion_absolute_event *event = data;
	shale_input_activity(server, server->seat);
	double x, y;
	wlr_cursor_absolute_to_layout_coords(server->cursor, &event->pointer->base, event->x,
					     event->y, &x, &y);
	double dx = x - server->cursor->x, dy = y - server->cursor->y;
	if (!shale_constraints_motion(server, &dx, &dy)) {
		return;
	}
	struct shale_dpoint from = {server->cursor->x, server->cursor->y};
	wlr_cursor_warp_closest(server->cursor, &event->pointer->base, from.x + dx, from.y + dy);
	process_cursor_motion(server, event->time_msec, from);
}

/* Pointer actions use conventional button1/2/3 numbering. */
static enum shale_pointer_action pointer_action_for_button(struct shale_server *server,
							   uint32_t button) {
	const char *key;
	switch (button) {
	case BTN_LEFT:
		key = "pointer_action1";
		break;
	case BTN_MIDDLE:
		key = "pointer_action2";
		break;
	case BTN_RIGHT:
		key = "pointer_action3";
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

static uint32_t handle_edges_for(struct shale_node *n, double lx, double ly, bool corner) {
	struct wlr_box r = n->rectangle;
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

static void server_cursor_button(struct wl_listener *listener, void *data) {
	struct shale_server *server = wl_container_of(listener, server, cursor_button);
	struct wlr_pointer_button_event *event = data;
	if (event->state == WL_POINTER_BUTTON_STATE_PRESSED) {
		shale_input_note_user_action(server);
		pointer_lookup(server, true);
	} else {
		shale_pointer_rebase_if_due(server);
	}
	shale_pointer_follow(server, true);

	shale_input_activity(server, server->seat);
	if (shale_trigger_button(server, event)) {
		return;
	}
	if (server->session_locked) {
		double sx, sy;
		struct wlr_surface *surface = NULL;
		shale_desktop_toplevel_at(server, server->cursor->x, server->cursor->y, &surface,
					  &sx, &sy);
		if (surface != NULL) {
			wlr_seat_pointer_notify_enter(server->seat, surface, sx, sy);
			wlr_seat_pointer_notify_button(server->seat, event->time_msec,
						       event->button, event->state);
		} else {
			wlr_seat_pointer_clear_focus(server->seat);
		}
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
		if (server->cursor_mode == SHALE_CURSOR_MOVE_TILED) {
			finish_tiled_move(server);
		}
		shale_reset_cursor_mode(server);
		return;
	}

	double sx, sy;
	struct wlr_surface *surface = NULL;
	struct shale_toplevel *toplevel =
	    shale_window_at(server, server->cursor->x, server->cursor->y, &surface, &sx, &sy);
	if (toplevel == NULL) {
		shale_monitor_press(server, server->cursor->x, server->cursor->y);
	}

	uint32_t mods = 0;
	struct wlr_keyboard *keyboard = wlr_seat_get_keyboard(server->seat);
	if (keyboard != NULL) {
		mods = wlr_keyboard_get_modifiers(keyboard) &
		       ~(uint32_t)(WLR_MODIFIER_CAPS | WLR_MODIFIER_MOD2);
	}
	uint32_t want_mod = 0;
	const char *modname = shale_config_get(server, "pointer_modifier");
	const char *resolved_modname = "super";
	if (modname != NULL) {
		resolved_modname = modname;
	}
	shale_modifier_from_name(resolved_modname, &want_mod);

	if (toplevel != NULL && toplevel->node != NULL && want_mod != 0 && mods == want_mod &&
	    toplevel->state != NODE_FULLSCREEN) {
		enum shale_pointer_action action = pointer_action_for_button(server, event->button);
		if (action == POINTER_ACTION_MOVE || action == POINTER_ACTION_RESIZE_SIDE ||
		    action == POINTER_ACTION_RESIZE_CORNER) {
			/* Interactive grabs require pointer focus on the target. The keyboard
			 * focus goes first: it closes a menu that keeps the pointer from it. */
			shale_focus_toplevel(toplevel, surface);
			if (surface != NULL) {
				wlr_seat_pointer_notify_enter(server->seat, surface, sx, sy);
			}
			struct shale_node *n = toplevel->node;
			if (action == POINTER_ACTION_MOVE) {
				if (toplevel->state == NODE_FLOATING) {
					shale_begin_interactive(SHALE_CURSOR_MOVE, toplevel, 0);
				} else {
					server->cursor_mode = SHALE_CURSOR_MOVE_TILED;
					server->grabbed_toplevel = toplevel;
					shale_tiled_move_preview_begin(server);
					shale_cursor_set_xcursor(server, "grab");
					wlr_seat_pointer_notify_clear_focus(server->seat);
					emit_pointer_action(server, n, "move_begin");
				}
			} else {
				bool corner = action == POINTER_ACTION_RESIZE_CORNER;
				uint32_t edges = handle_edges_for(n, server->cursor->x,
								  server->cursor->y, corner);
				if (toplevel->state == NODE_FLOATING) {
					shale_begin_interactive(SHALE_CURSOR_RESIZE, toplevel,
								edges);
				} else {
					shale_begin_tiled_resize(server, n, edges);
				}
			}
			/* The compositor owns the initiating press during a
			 * grab. */
			return;
		}
	}

	/* First the focus: with it the client gets the primary selection that a middle click
	 * pastes. */
	if (!shale_layer_focus_surface(server, surface)) {
		shale_focus_toplevel(toplevel, surface);
	}
	shale_pointer_button(server, event->time_msec, event->button, event->state);
}

static void server_cursor_axis(struct wl_listener *listener, void *data) {
	struct shale_server *server = wl_container_of(listener, server, cursor_axis);
	struct wlr_pointer_axis_event *event = data;
	shale_input_activity(server, server->seat);
	if (shale_trigger_axis(server, event)) {
		return;
	}
	double speed = shale_input_scroll_speed(server, event->pointer);
	wlr_seat_pointer_notify_axis(server->seat, event->time_msec, event->orientation,
				     event->delta * speed,
				     (int32_t)lround(event->delta_discrete * speed), event->source,
				     event->relative_direction);
}

static void server_cursor_frame(struct wl_listener *listener, void *data) {
	(void)data;
	struct shale_server *server = wl_container_of(listener, server, cursor_frame);
	wlr_seat_pointer_notify_frame(server->seat);
}

static void begin_interactive(enum shale_cursor_mode mode, struct shale_toplevel *toplevel,
			      uint32_t edges) {
	struct shale_server *server = toplevel->server;
	if (server->session_locked) {
		return;
	}
	server->grabbed_toplevel = toplevel;
	server->cursor_mode = mode;
	shale_gestures_cancel(server);
	shale_constraints_release(server);
	const char *action = "resize_begin";
	if (mode == SHALE_CURSOR_MOVE) {
		action = "move_begin";
	}
	emit_pointer_action(server, toplevel->node, action);

	if (mode == SHALE_CURSOR_MOVE) {
		server->grab_x = server->cursor->x - toplevel->node->rectangle.x;
		server->grab_y = server->cursor->y - toplevel->node->rectangle.y;
	} else {
		struct wlr_box box = toplevel->node->rectangle;

		double border_x = box.x;
		double border_y = box.y;
		if (edges & WLR_EDGE_RIGHT) {
			border_x += box.width;
		}
		if (edges & WLR_EDGE_BOTTOM) {
			border_y += box.height;
		}
		server->grab_x = server->cursor->x - border_x;
		server->grab_y = server->cursor->y - border_y;

		server->grab_geobox = box;

		server->resize_edges = edges;
	}
}

void shale_begin_interactive(enum shale_cursor_mode mode, struct shale_toplevel *toplevel,
			     uint32_t edges) {
	struct wlr_surface *focused = toplevel->server->seat->pointer_state.focused_surface;
	if (focused != NULL &&
	    shale_toplevel_surface(toplevel) == wlr_surface_get_root_surface(focused)) {
		begin_interactive(mode, toplevel, edges);
	}
}

void shale_client_interactive(enum shale_cursor_mode mode, struct shale_toplevel *toplevel,
			      uint32_t edges, struct wlr_seat_client *client, uint32_t serial) {
	struct shale_server *server = toplevel->server;
	if (client->seat == server->seat && toplevel->node != NULL &&
	    toplevel->state == NODE_FLOATING &&
	    shale_input_claim_press(server, shale_toplevel_surface(toplevel), serial)) {
		begin_interactive(mode, toplevel, edges);
	}
}

void shale_begin_tiled_resize(struct shale_server *server, struct shale_node *n, uint32_t edges) {
	server->resize_fence_v = NULL;
	server->resize_fence_h = NULL;
	if (edges & WLR_EDGE_LEFT) {
		server->resize_fence_v = shale_tree_find_fence(n, DIR_WEST);
	} else if (edges & WLR_EDGE_RIGHT) {
		server->resize_fence_v = shale_tree_find_fence(n, DIR_EAST);
	}
	if (edges & WLR_EDGE_TOP) {
		server->resize_fence_h = shale_tree_find_fence(n, DIR_NORTH);
	} else if (edges & WLR_EDGE_BOTTOM) {
		server->resize_fence_h = shale_tree_find_fence(n, DIR_SOUTH);
	}
	if (server->resize_fence_v == NULL && server->resize_fence_h == NULL) {
		return;
	}
	server->cursor_mode = SHALE_CURSOR_RESIZE_TILED;
	shale_gestures_cancel(server);
	shale_constraints_release(server);
	struct shale_node *fence = server->resize_fence_h;
	if (server->resize_fence_v != NULL) {
		fence = server->resize_fence_v;
	}
	emit_pointer_action(server, fence, "resize_begin");
	server->tiled_grab_x = server->cursor->x;
	server->tiled_grab_y = server->cursor->y;
}

static void seat_request_cursor(struct wl_listener *listener, void *data) {
	struct shale_server *server = wl_container_of(listener, server, request_cursor);
	struct wlr_seat_pointer_request_set_cursor_event *event = data;
	struct wlr_seat_client *focused_client = server->seat->pointer_state.focused_client;
	if (focused_client == event->seat_client) {
		wlr_cursor_set_surface(server->cursor, event->surface, event->hotspot_x,
				       event->hotspot_y);
		server->cursor_hidden = event->surface == NULL;
	}
}

static void seat_request_set_selection(struct wl_listener *listener, void *data) {
	struct shale_server *server = wl_container_of(listener, server, request_set_selection);
	struct wlr_seat_request_set_selection_event *event = data;
	if (!server->session_locked &&
	    shale_toplevel_drag_selection_allowed(server, event->source)) {
		wlr_seat_set_selection(server->seat, event->source, event->serial);
	}
}

static void seat_request_set_shape(struct wl_listener *listener, void *data) {
	struct shale_server *server = wl_container_of(listener, server, request_set_shape);
	struct wlr_cursor_shape_manager_v1_request_set_shape_event *event = data;
	if (shale_input_is_modal(server) || server->cursor_mode != SHALE_CURSOR_PASSTHROUGH ||
	    event->seat_client->seat != server->seat) {
		return;
	}
	bool focused = false;
	if (event->device_type == WLR_CURSOR_SHAPE_MANAGER_V1_DEVICE_TYPE_POINTER) {
		focused = server->seat->pointer_state.focused_client == event->seat_client &&
			  wlr_seat_client_validate_event_serial(event->seat_client, event->serial);
	} else if (event->device_type == WLR_CURSOR_SHAPE_MANAGER_V1_DEVICE_TYPE_TABLET_TOOL) {
		struct wlr_tablet_v2_tablet_tool *tool = event->tablet_tool;
		focused = tool && tool->focused_surface &&
			  tool->proximity_serial == event->serial &&
			  wl_resource_get_client(tool->focused_surface->resource) ==
			      event->seat_client->client;
	}
	if (focused) {
		shale_cursor_set_xcursor(server, wlr_cursor_shape_v1_name(event->shape));
	}
}

/* Recreate the xcursor manager when cursor.theme or cursor.size changed, and export both so
 * clients started later draw the same cursor. An empty theme is the libxcursor default. */
void shale_seat_cursor_configure(struct shale_server *server) {
	if (server->cursor == NULL) {
		return;
	}
	const char *theme = shale_config_get(server, "cursor.theme");
	if (theme != NULL && theme[0] == '\0') {
		theme = NULL;
	}
	uint32_t size = (uint32_t)shale_config_get_int(server, "cursor.size", 24);
	struct wlr_xcursor_manager *old = server->cursor_mgr;
	if (old != NULL && old->size == size &&
	    (old->name == NULL ? theme == NULL : theme != NULL && strcmp(old->name, theme) == 0)) {
		return;
	}
	server->cursor_mgr = wlr_xcursor_manager_create(theme, size);
	if (theme != NULL) {
		setenv("XCURSOR_THEME", theme, true);
	} else if (old != NULL && old->name != NULL) {
		/* Only drop a theme shale exported; keep one inherited from the session. */
		unsetenv("XCURSOR_THEME");
	}
	char size_text[16];
	snprintf(size_text, sizeof(size_text), "%u", size);
	setenv("XCURSOR_SIZE", size_text, true);
	if (old != NULL) {
		/* wlr_cursor keeps a pointer to its xcursor manager: move it before the free. */
		bool hidden = server->cursor_hidden;
		shale_cursor_set_xcursor(server, "default");
		if (hidden) {
			shale_cursor_hide(server);
		}
		shale_transient_seats_cursor_configure(server);
		wlr_xcursor_manager_destroy(old);
	}
	shale_xwayland_set_root_cursor(server);
}

void shale_seat_init(struct shale_server *server) {
	server->cursor = wlr_cursor_create();
	wlr_cursor_attach_output_layout(server->cursor, server->output_layout);

	shale_seat_cursor_configure(server);

	server->cursor_mode = SHALE_CURSOR_PASSTHROUGH;
	server->cursor_motion.notify = server_cursor_motion;
	wl_signal_add(&server->cursor->events.motion, &server->cursor_motion);
	server->cursor_motion_absolute.notify = server_cursor_motion_absolute;
	wl_signal_add(&server->cursor->events.motion_absolute, &server->cursor_motion_absolute);
	server->cursor_button.notify = server_cursor_button;
	wl_signal_add(&server->cursor->events.button, &server->cursor_button);
	server->cursor_axis.notify = server_cursor_axis;
	wl_signal_add(&server->cursor->events.axis, &server->cursor_axis);
	server->cursor_frame.notify = server_cursor_frame;
	wl_signal_add(&server->cursor->events.frame, &server->cursor_frame);

	server->seat = wlr_seat_create(server->wl_display, "seat0");
	server->request_cursor.notify = seat_request_cursor;
	wl_signal_add(&server->seat->events.request_set_cursor, &server->request_cursor);
	server->request_set_selection.notify = seat_request_set_selection;
	wl_signal_add(&server->seat->events.request_set_selection, &server->request_set_selection);

	if (server->cursor_shape_manager != NULL) {
		server->request_set_shape.notify = seat_request_set_shape;
		wl_signal_add(&server->cursor_shape_manager->events.request_set_shape,
			      &server->request_set_shape);
	}

	shale_touch_init(server);
	shale_tablet_init(server);
}

void shale_seat_finish(struct shale_server *server) {
	if (server->pointer_follow_idle != NULL) {
		wl_event_source_remove(server->pointer_follow_idle);
		server->pointer_follow_idle = NULL;
	}
	if (server->pointer_rebase_idle != NULL) {
		wl_event_source_remove(server->pointer_rebase_idle);
		server->pointer_rebase_idle = NULL;
	}
	shale_tablet_finish(server);
	shale_touch_finish(server);

	wl_list_remove(&server->cursor_motion.link);
	wl_list_remove(&server->cursor_motion_absolute.link);
	wl_list_remove(&server->cursor_button.link);
	wl_list_remove(&server->cursor_axis.link);
	wl_list_remove(&server->cursor_frame.link);
	wl_list_remove(&server->request_cursor.link);
	wl_list_remove(&server->request_set_selection.link);
	if (server->cursor_shape_manager != NULL) {
		wl_list_remove(&server->request_set_shape.link);
	}
}
