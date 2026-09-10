#include <linux/input-event-codes.h>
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
#include <wlr/types/wlr_xcursor_manager.h>

#include "shale.h"

static void emit_pointer_action(struct shale_server *server,
				struct shale_node *n, const char *action) {
	if (n == NULL) {
		return;
	}
	struct shale_desktop *d = shale_node_owning_desktop(server, n);
	struct shale_event e = {0};
	struct shale_monitor *focused_monitor = shale_focused_monitor(server);
	struct shale_desktop *focused_desktop = shale_focused_desktop(server);
	e.type = EVENT_POINTER_ACTION;
	if (d != NULL && d->monitor != NULL) {
		e.monitor_id = d->monitor->id;
	} else if (focused_monitor != NULL) {
		e.monitor_id = focused_monitor->id;
	}
	if (d != NULL) {
		e.desktop_id = d->id;
	} else if (focused_desktop != NULL) {
		e.desktop_id = focused_desktop->id;
	}
	e.node_id = n->id;
	snprintf(e.str_val, sizeof(e.str_val), "%s", action);
	shale_ipc_emit(server, &e);
}

static void tiled_move_preview_clear(struct shale_server *server) {
	server->tiled_move_target_node_id = 0;
	server->tiled_move_target_desktop_id = 0;
	server->tiled_move_target_zone = SHALE_DROP_CENTER;
	if (server->tiled_move_preview != NULL) {
		wlr_scene_node_destroy(&server->tiled_move_preview->node);
		server->tiled_move_preview = NULL;
	}
}

static void tiled_move_preview_hide(struct shale_server *server) {
	server->tiled_move_target_node_id = 0;
	server->tiled_move_target_desktop_id = 0;
	server->tiled_move_target_zone = SHALE_DROP_CENTER;
	if (server->tiled_move_preview != NULL) {
		wlr_scene_node_set_enabled(&server->tiled_move_preview->node,
					   false);
	}
}

static void tiled_move_preview_show(struct shale_server *server,
				    struct shale_desktop *d,
				    struct wlr_box box) {
	if (server->tiled_move_preview == NULL || box.width < 1 ||
	    box.height < 1) {
		return;
	}

	float color[4];
	shale_config_get_color_for_desktop(server, d,
					   "pointer_move_preview_color", color);
	double alpha = shale_config_get_double_for_desktop(
	    server, d, "pointer_move_preview_fill_alpha", 0.35);
	if (alpha < 0.0) {
		alpha = 0.0;
	} else if (alpha > 1.0) {
		alpha = 1.0;
	}
	color[3] *= (float)alpha;

	wlr_scene_rect_set_color(server->tiled_move_preview, color);
	wlr_scene_rect_set_size(server->tiled_move_preview, box.width,
				box.height);
	wlr_scene_node_set_position(&server->tiled_move_preview->node, box.x,
				    box.y);
	int radius = shale_config_get_int_for_desktop(server, d,
					      "corner.radius", 0);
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
}

enum shale_tiled_drop_zone shale_tiled_drop_box(struct wlr_box target,
						double lx, double ly,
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
	enum shale_tiled_drop_zone zone = distances[closest] <= thickness
						    ? zones[closest]
						    : SHALE_DROP_CENTER;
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

static struct shale_desktop *desktop_by_id(struct shale_server *server,
					    uint32_t id) {
	if (id == 0) {
		return NULL;
	}
	for (struct shale_monitor *m = server->mon_head; m != NULL; m = m->next) {
		for (struct shale_desktop *d = m->desk_head; d != NULL;
		     d = d->next) {
			if (d->id == id) {
				return d;
			}
		}
	}
	return NULL;
}

void shale_focus_toplevel(struct shale_toplevel *toplevel,
			  struct wlr_surface *surface) {
	if (toplevel == NULL) {
		return;
	}
	struct shale_server *server = toplevel->server;
	struct wlr_seat *seat = server->seat;
	struct wlr_surface *prev_surface = seat->keyboard_state.focused_surface;
	struct wlr_surface *prev_root = NULL;
	if (prev_surface != NULL) {
		prev_root = wlr_surface_get_root_surface(prev_surface);
	}
	struct wlr_surface *root_surface = shale_toplevel_surface(toplevel);
	if (surface != NULL) {
		root_surface = wlr_surface_get_root_surface(surface);
	}
	struct shale_toplevel *prev_toplevel = server->focused_toplevel;
	bool same_surface = prev_root == root_surface;
	if (!same_surface && prev_toplevel != NULL) {
		shale_toplevel_set_activated(prev_toplevel, false);
	}
	struct wlr_keyboard *keyboard = wlr_seat_get_keyboard(seat);
	wlr_scene_node_raise_to_top(&toplevel->scene_tree->node);
	shale_toplevel_set_activated(toplevel, true);
	if (!same_surface) {
		if (keyboard != NULL) {
			wlr_seat_keyboard_notify_enter(
			    seat, root_surface, keyboard->keycodes,
			    keyboard->num_keycodes, &keyboard->modifiers);
		} else {
			wlr_seat_keyboard_notify_enter(seat, root_surface, NULL,
						       0, NULL);
		}
	}
	server->focused_toplevel = toplevel;
	if (prev_toplevel != NULL && prev_toplevel != toplevel) {
		shale_border_update(prev_toplevel, false);
		shale_effects_apply_toplevel(prev_toplevel);
	}
	shale_border_update(toplevel, true);
	shale_effects_apply_toplevel(toplevel);

	if (toplevel->node != NULL && toplevel->floating_entry == NULL) {
		struct shale_desktop *d =
		    shale_node_owning_desktop(server, toplevel->node);
		if (d == NULL) {
			d = shale_focused_desktop(server);
		}
		if (d != NULL && d->monitor != NULL) {
			server->mon = d->monitor;
		}
		if (d != NULL) {
			d->focus = toplevel->node;
			shale_history_add(toplevel->node);
		}
	} else if (toplevel->floating_entry != NULL) {
		wl_list_remove(&toplevel->floating_entry->link);
		wl_list_insert(server->floating.entries.prev,
			       &toplevel->floating_entry->link);
		struct shale_monitor *m =
		    shale_toplevel_monitor(server, toplevel);
		if (m != NULL) {
			server->mon = m;
		}
	}

	shale_scratchpad_blur(server, prev_surface, root_surface);

	shale_scene_restack(server);
}

struct shale_toplevel *shale_desktop_toplevel_at(struct shale_server *server,
						 double lx, double ly,
						 struct wlr_surface **surface,
						 double *sx, double *sy) {
	struct wlr_scene_node *node =
	    wlr_scene_node_at(&server->scene->tree.node, lx, ly, sx, sy);
	if (node == NULL) {
		return NULL;
	}

	if (node->type == WLR_SCENE_NODE_BUFFER) {
		struct wlr_scene_buffer *scene_buffer =
		    wlr_scene_buffer_from_node(node);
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
	if (*surface == NULL && toplevel != NULL) {
		*surface = shale_toplevel_surface(toplevel);
	}

	/* sync_toplevel_content_crop() (src/surface.c) repositions a
	 * margin-padded CSD client's buffer node by (+geometry.x, +geometry.y)
	 * so it *renders* aligned with the toplevel's border box, canceling
	 * wlroots' own (-geometry.x, -geometry.y) scene-tree shift. But
	 * wlr_surface_point_accepts_input() (and the client's input_region)
	 * still expects sx/sy in full-buffer-local coordinates, i.e. relative
	 * to that uncancelled wlroots shift -- so wlr_scene_node_at()'s sx/sy
	 * here comes back short by exactly (geometry.x, geometry.y) for any
	 * such toplevel (GTK/libadwaita apps like Nemo and Firefox; plain
	 * clients with no CSD margin have geometry.x == geometry.y == 0 and
	 * are unaffected). Add the offset back so hit-testing and rendering
	 * agree on where the content actually is. */
	if (toplevel != NULL && toplevel->xdg_toplevel != NULL &&
	    *surface == shale_toplevel_surface(toplevel)) {
		struct wlr_box geo = toplevel->xdg_toplevel->base->geometry;
		if (geo.width > 0 && geo.height > 0) {
			*sx += geo.x;
			*sy += geo.y;
		}
	}

	return toplevel;
}

void shale_reset_cursor_mode(struct shale_server *server) {
	bool reset_drag_cursor =
	    server->cursor_mode == SHALE_CURSOR_MOVE_TILED;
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
	tiled_move_preview_clear(server);
	if (reset_drag_cursor) {
		wlr_cursor_set_xcursor(server->cursor, server->cursor_mgr,
				       "default");
	}
}

static void process_cursor_move(struct shale_server *server, uint32_t time) {
	(void)time;
	struct shale_toplevel *toplevel = server->grabbed_toplevel;
	int x = server->cursor->x - server->grab_x;
	int y = server->cursor->y - server->grab_y;
	if (toplevel->node != NULL) {
		toplevel->node->rectangle.x = x;
		toplevel->node->rectangle.y = y;
		shale_toplevel_apply_outer_box(toplevel,
					       toplevel->node->rectangle);
		shale_border_update(
		    toplevel, shale_toplevel_is_focused(server, toplevel));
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
		new_top = border_y;
		if (new_top >= new_bottom) {
			new_top = new_bottom - 1;
		}
	} else if (server->resize_edges & WLR_EDGE_BOTTOM) {
		new_bottom = border_y;
		if (new_bottom <= new_top) {
			new_bottom = new_top + 1;
		}
	}
	if (server->resize_edges & WLR_EDGE_LEFT) {
		new_left = border_x;
		if (new_left >= new_right) {
			new_left = new_right - 1;
		}
	} else if (server->resize_edges & WLR_EDGE_RIGHT) {
		new_right = border_x;
		if (new_right <= new_left) {
			new_right = new_left + 1;
		}
	}

	int new_width = new_right - new_left;
	int new_height = new_bottom - new_top;

	if (toplevel->node != NULL) {
		toplevel->node->rectangle =
		    (struct wlr_box){new_left, new_top, new_width, new_height};
		shale_toplevel_apply_outer_box(toplevel,
					       toplevel->node->rectangle);
		shale_border_update(
		    toplevel, shale_toplevel_is_focused(server, toplevel));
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
	shale_tree_relayout(server);
}

/* SwayFX-style deferred tiled drag: keep the BSP tree stable while the pointer
 * moves and show the location that will receive the dragged client.  The
 * actual swap/move is committed on button release, allowing the ordinary
 * geometry path to animate both clients from their current locations. */
static void process_tiled_move(struct shale_server *server) {
	struct shale_toplevel *dragged = server->grabbed_toplevel;
	struct shale_node *current = NULL;
	if (dragged != NULL) {
		current = dragged->node;
	}
	if (current == NULL) {
		return;
	}

	double sx, sy;
	struct wlr_surface *surface = NULL;
	struct shale_toplevel *other = shale_desktop_toplevel_at(
	    server, server->cursor->x, server->cursor->y, &surface, &sx, &sy);
	if (other != NULL && other->node != NULL && other->node != current &&
	    (other->node->state == NODE_TILED ||
	     other->node->state == NODE_PSEUDO_TILED)) {
		struct shale_desktop *dest_d =
		    shale_node_owning_desktop(server, other->node);
		server->tiled_move_target_node_id = other->node->id;
		server->tiled_move_target_desktop_id = 0;
		struct wlr_box preview;
		server->tiled_move_target_zone = shale_tiled_drop_box(
		    other->node->rectangle, server->cursor->x, server->cursor->y,
		    &preview);
		tiled_move_preview_show(server, dest_d, preview);
		return;
	}

	/* An empty active desktop has no surface to hit-test.  Retain SwayFX's
	 * useful empty-workspace drop by previewing its complete layout area. */
	struct shale_monitor *dest_m =
	    shale_monitor_at(server, server->cursor->x, server->cursor->y);
	struct shale_desktop *src_d =
	    shale_node_owning_desktop(server, current);
	if (dest_m != NULL && dest_m->desk != NULL && dest_m->desk->root == NULL &&
	    dest_m->desk != src_d) {
		server->tiled_move_target_node_id = 0;
		server->tiled_move_target_desktop_id = dest_m->desk->id;
		server->tiled_move_target_zone = SHALE_DROP_CENTER;
		tiled_move_preview_show(server, dest_m->desk,
					shale_desktop_layout_rect(dest_m->desk));
		return;
	}

	tiled_move_preview_hide(server);
}

static void finish_tiled_move(struct shale_server *server) {
	struct shale_toplevel *dragged = server->grabbed_toplevel;
	if (dragged == NULL || dragged->node == NULL) {
		return;
	}

	struct shale_node *target = shale_tree_find_node(
	    server, server->tiled_move_target_node_id);
	if (target != NULL && target != dragged->node && target->client != NULL &&
	    (target->state == NODE_TILED || target->state == NODE_PSEUDO_TILED)) {
		if (server->tiled_move_target_zone == SHALE_DROP_CENTER) {
			shale_tree_swap_clients(server, dragged->node, target);
		} else {
			shale_tree_move_toplevel_to_edge(
			    server, dragged, target,
			    server->tiled_move_target_zone);
		}
	} else {
		struct shale_desktop *dest = desktop_by_id(
		    server, server->tiled_move_target_desktop_id);
		if (dest != NULL && dest->root == NULL) {
			shale_tree_move_toplevel_to_desktop(server, dragged, dest);
		}
	}

	struct shale_desktop *owner =
	    shale_node_owning_desktop(server, dragged->node);
	if (owner != NULL && owner->monitor != NULL) {
		shale_monitor_focus(server, owner->monitor);
	}
	shale_focus_toplevel(dragged, shale_toplevel_surface(dragged));
}

static void process_cursor_motion(struct shale_server *server, uint32_t time) {
	if (server->idle_notifier != NULL) {
		wlr_idle_notifier_v1_notify_activity(server->idle_notifier,
						     server->seat);
	}
	shale_idle_notify_activity(server);
	if (server->cursor_mode == SHALE_CURSOR_MOVE) {
		process_cursor_move(server, time);
		return;
	} else if (server->cursor_mode == SHALE_CURSOR_RESIZE) {
		process_cursor_resize(server, time);
		return;
	} else if (server->cursor_mode == SHALE_CURSOR_RESIZE_TILED) {
		process_tiled_resize(server);
		return;
	} else if (server->cursor_mode == SHALE_CURSOR_MOVE_TILED) {
		process_tiled_move(server);
		return;
	}

	double sx, sy;
	struct wlr_seat *seat = server->seat;
	struct wlr_surface *surface = NULL;
	struct shale_toplevel *toplevel = shale_desktop_toplevel_at(
	    server, server->cursor->x, server->cursor->y, &surface, &sx, &sy);
	if (!toplevel) {
		wlr_cursor_set_xcursor(server->cursor, server->cursor_mgr,
				       "default");
	}
	if (surface) {
		wlr_seat_pointer_notify_enter(seat, surface, sx, sy);
		wlr_seat_pointer_notify_motion(seat, time, sx, sy);
	} else {
		wlr_seat_pointer_clear_focus(seat);
	}
}

static void server_cursor_motion(struct wl_listener *listener, void *data) {
	struct shale_server *server =
	    wl_container_of(listener, server, cursor_motion);
	struct wlr_pointer_motion_event *event = data;
	wlr_cursor_move(server->cursor, &event->pointer->base, event->delta_x,
			event->delta_y);
	process_cursor_motion(server, event->time_msec);
}

static void server_cursor_motion_absolute(struct wl_listener *listener,
					  void *data) {
	struct shale_server *server =
	    wl_container_of(listener, server, cursor_motion_absolute);
	struct wlr_pointer_motion_absolute_event *event = data;
	wlr_cursor_warp_absolute(server->cursor, &event->pointer->base,
				 event->x, event->y);
	process_cursor_motion(server, event->time_msec);
}

/* pointer_modifier + pointer_action1/2/3, matching bspwm's button numbering
 * (X11 button1=left, button2=middle, button3=right). */
static enum shale_pointer_action
pointer_action_for_button(struct shale_server *server, uint32_t button) {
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
	if (val == NULL)
		return POINTER_ACTION_NONE;
	if (strcmp(val, "move") == 0)
		return POINTER_ACTION_MOVE;
	if (strcmp(val, "resize_side") == 0)
		return POINTER_ACTION_RESIZE_SIDE;
	if (strcmp(val, "resize_corner") == 0)
		return POINTER_ACTION_RESIZE_CORNER;
	if (strcmp(val, "focus") == 0)
		return POINTER_ACTION_FOCUS;
	return POINTER_ACTION_NONE;
}

static uint32_t handle_edges_for(struct shale_node *n, double lx, double ly,
				 bool corner) {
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
	struct shale_server *server =
	    wl_container_of(listener, server, cursor_button);
	struct wlr_pointer_button_event *event = data;

	if (server->idle_notifier != NULL) {
		wlr_idle_notifier_v1_notify_activity(server->idle_notifier,
						     server->seat);
	}
	shale_idle_notify_activity(server);

	if (event->state == WL_POINTER_BUTTON_STATE_RELEASED) {
		wlr_seat_pointer_notify_button(server->seat, event->time_msec,
					       event->button, event->state);
		if (server->cursor_mode == SHALE_CURSOR_MOVE_TILED) {
			finish_tiled_move(server);
		}
		shale_reset_cursor_mode(server);
		return;
	}

	double sx, sy;
	struct wlr_surface *surface = NULL;
	struct shale_toplevel *toplevel = shale_desktop_toplevel_at(
	    server, server->cursor->x, server->cursor->y, &surface, &sx, &sy);
	if (toplevel == NULL) {
		struct shale_monitor *m = shale_monitor_at(
		    server, server->cursor->x, server->cursor->y);
		if (m != NULL) {
			shale_monitor_focus(server, m);
		}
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

	if (toplevel != NULL && toplevel->node != NULL && want_mod != 0 &&
	    mods == want_mod && toplevel->node->state != NODE_FULLSCREEN) {
		enum shale_pointer_action action =
		    pointer_action_for_button(server, event->button);
		if (action == POINTER_ACTION_MOVE ||
		    action == POINTER_ACTION_RESIZE_SIDE ||
		    action == POINTER_ACTION_RESIZE_CORNER) {
			/* shale_begin_interactive checks
			 * pointer_state.focused_surface; assert it here. */
			if (surface != NULL) {
				wlr_seat_pointer_notify_enter(server->seat,
							      surface, sx, sy);
			}
			shale_focus_toplevel(toplevel, surface);
			struct shale_node *n = toplevel->node;
			if (action == POINTER_ACTION_MOVE) {
				if (n->state == NODE_FLOATING) {
					shale_begin_interactive(
					    toplevel, SHALE_CURSOR_MOVE, 0);
				} else {
					server->cursor_mode =
					    SHALE_CURSOR_MOVE_TILED;
					server->grabbed_toplevel = toplevel;
					float transparent[4] = {0};
					server->tiled_move_preview =
					    wlr_scene_rect_create(
						shale_fx_layer(server, SHALE_FX_UI),
						0, 0, transparent);
					if (server->tiled_move_preview != NULL) {
						server->tiled_move_preview->accepts_input =
						    false;
						wlr_scene_node_set_enabled(
						    &server->tiled_move_preview->node,
						    false);
					}
					wlr_cursor_set_xcursor(server->cursor,
							       server->cursor_mgr,
							       "grab");
					wlr_seat_pointer_clear_focus(server->seat);
					emit_pointer_action(server, n,
							    "move_begin");
				}
			} else {
				bool corner =
				    action == POINTER_ACTION_RESIZE_CORNER;
				uint32_t edges =
				    handle_edges_for(n, server->cursor->x,
						     server->cursor->y, corner);
				if (n->state == NODE_FLOATING) {
					shale_begin_interactive(
					    toplevel, SHALE_CURSOR_RESIZE,
					    edges);
				} else {
					shale_begin_tiled_resize(server, n,
								 edges);
				}
			}
			/* swallow the press: bspwm's xcb_grab_pointer takes it
			 * exclusively too */
			return;
		}
	}

	wlr_seat_pointer_notify_button(server->seat, event->time_msec,
				       event->button, event->state);
	shale_focus_toplevel(toplevel, surface);
}

static void server_cursor_axis(struct wl_listener *listener, void *data) {
	struct shale_server *server =
	    wl_container_of(listener, server, cursor_axis);
	struct wlr_pointer_axis_event *event = data;
	wlr_seat_pointer_notify_axis(
	    server->seat, event->time_msec, event->orientation, event->delta,
	    event->delta_discrete, event->source, event->relative_direction);
}

static void server_cursor_frame(struct wl_listener *listener, void *data) {
	(void)data;
	struct shale_server *server =
	    wl_container_of(listener, server, cursor_frame);
	wlr_seat_pointer_notify_frame(server->seat);
}

void shale_begin_interactive(struct shale_toplevel *toplevel,
			     enum shale_cursor_mode mode, uint32_t edges) {
	struct shale_server *server = toplevel->server;
	struct wlr_surface *focused_surface =
	    server->seat->pointer_state.focused_surface;
	if (shale_toplevel_surface(toplevel) !=
	    wlr_surface_get_root_surface(focused_surface)) {
		return;
	}
	server->grabbed_toplevel = toplevel;
	server->cursor_mode = mode;
	const char *action = "resize_begin";
	if (mode == SHALE_CURSOR_MOVE) {
		action = "move_begin";
	}
	emit_pointer_action(server, toplevel->node, action);

	if (mode == SHALE_CURSOR_MOVE) {
		server->grab_x =
		    server->cursor->x - toplevel->node->rectangle.x;
		server->grab_y =
		    server->cursor->y - toplevel->node->rectangle.y;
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

void shale_begin_tiled_resize(struct shale_server *server, struct shale_node *n,
			      uint32_t edges) {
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
	struct shale_node *fence = server->resize_fence_h;
	if (server->resize_fence_v != NULL) {
		fence = server->resize_fence_v;
	}
	emit_pointer_action(server, fence, "resize_begin");
	server->tiled_grab_x = server->cursor->x;
	server->tiled_grab_y = server->cursor->y;
}

static void seat_request_cursor(struct wl_listener *listener, void *data) {
	struct shale_server *server =
	    wl_container_of(listener, server, request_cursor);
	struct wlr_seat_pointer_request_set_cursor_event *event = data;
	struct wlr_seat_client *focused_client =
	    server->seat->pointer_state.focused_client;
	if (focused_client == event->seat_client) {
		wlr_cursor_set_surface(server->cursor, event->surface,
				       event->hotspot_x, event->hotspot_y);
	}
}

static void seat_request_set_selection(struct wl_listener *listener,
				       void *data) {
	struct shale_server *server =
	    wl_container_of(listener, server, request_set_selection);
	struct wlr_seat_request_set_selection_event *event = data;
	wlr_seat_set_selection(server->seat, event->source, event->serial);
}

static void seat_request_set_shape(struct wl_listener *listener, void *data) {
	struct shale_server *server =
	    wl_container_of(listener, server, request_set_shape);
	struct wlr_cursor_shape_manager_v1_request_set_shape_event *event =
	    data;
	struct wlr_seat_client *focused_client =
	    server->seat->pointer_state.focused_client;
	if (focused_client == event->seat_client) {
		const char *name = wlr_cursor_shape_v1_name(event->shape);
		wlr_cursor_set_xcursor(server->cursor, server->cursor_mgr,
				       name);
	}
}

void shale_seat_init(struct shale_server *server) {
	server->cursor = wlr_cursor_create();
	wlr_cursor_attach_output_layout(server->cursor, server->output_layout);

	server->cursor_mgr = wlr_xcursor_manager_create(NULL, 24);

	server->cursor_mode = SHALE_CURSOR_PASSTHROUGH;
	server->cursor_motion.notify = server_cursor_motion;
	wl_signal_add(&server->cursor->events.motion, &server->cursor_motion);
	server->cursor_motion_absolute.notify = server_cursor_motion_absolute;
	wl_signal_add(&server->cursor->events.motion_absolute,
		      &server->cursor_motion_absolute);
	server->cursor_button.notify = server_cursor_button;
	wl_signal_add(&server->cursor->events.button, &server->cursor_button);
	server->cursor_axis.notify = server_cursor_axis;
	wl_signal_add(&server->cursor->events.axis, &server->cursor_axis);
	server->cursor_frame.notify = server_cursor_frame;
	wl_signal_add(&server->cursor->events.frame, &server->cursor_frame);

	server->seat = wlr_seat_create(server->wl_display, "seat0");
	server->request_cursor.notify = seat_request_cursor;
	wl_signal_add(&server->seat->events.request_set_cursor,
		      &server->request_cursor);
	server->request_set_selection.notify = seat_request_set_selection;
	wl_signal_add(&server->seat->events.request_set_selection,
		      &server->request_set_selection);

	if (server->cursor_shape_manager != NULL) {
		server->request_set_shape.notify = seat_request_set_shape;
		wl_signal_add(
		    &server->cursor_shape_manager->events.request_set_shape,
		    &server->request_set_shape);
	}

	shale_touch_init(server);
	shale_tablet_init(server);
}

void shale_seat_finish(struct shale_server *server) {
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
