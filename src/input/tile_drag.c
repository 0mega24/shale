// SPDX-License-Identifier: BSD-2-Clause
#include <math.h>
#include <stdlib.h>
#include <string.h>
#include <wlr/types/wlr_cursor.h>

#include "base/geometry.h"
#include "shale.h"

static void forget_target(struct shale_server *server) {
	server->tile_drag_target_id = 0;
	server->tile_drag_target_monitor = 0;
	server->tile_drag_target_canvas = 0;
	server->tile_drag_target_zone = SHALE_DROP_CENTER;
	server->drop_preview_anim.active = false;
	server->drop_preview_fade_anim.active = false;
}

void shale_drop_preview_end(struct shale_server *server) {
	forget_target(server);
	if (server->drop_preview != NULL) {
		wlr_scene_node_destroy(&server->drop_preview->node);
		server->drop_preview = NULL;
	}
}

void shale_drop_preview_hide(struct shale_server *server) {
	forget_target(server);
	if (server->drop_preview != NULL) {
		wlr_scene_node_set_enabled(&server->drop_preview->node, false);
	}
}

static void drop_preview_apply(struct shale_server *server, struct wlr_box box, float opacity) {
	if (server->drop_preview == NULL) {
		return;
	}
	float color[4];
	memcpy(color, server->drop_preview_color, sizeof(color));
	scene_rect_color_apply_opacity(color, opacity);
	wlr_scene_rect_set_color(server->drop_preview, color);
	wlr_scene_rect_set_size(server->drop_preview, box.width, box.height);
	wlr_scene_node_set_position(&server->drop_preview->node, box.x, box.y);
	server->drop_preview_box = box;
}

void shale_tile_drag_begin(struct shale_toplevel *toplevel) {
	struct shale_server *server = toplevel->server;
	server->cursor_mode = SHALE_CURSOR_MOVE_TILED;
	server->grabbed_toplevel = toplevel;
	server->grab_x = server->cursor->x - toplevel->box.x;
	server->grab_y = server->cursor->y - toplevel->box.y;
	shale_drop_preview_begin(server);
	shale_cursor_set_xcursor(server, "grab");
	wlr_seat_pointer_notify_clear_focus(server->seat);
}

void shale_drop_preview_begin(struct shale_server *server) {
	shale_input_map_hide(server);
	if (server->drop_preview != NULL) {
		return;
	}
	float transparent[4] = {0};
	server->drop_preview =
	    wlr_scene_rect_create(shale_fx_layer(server, SHALE_FX_UI), 0, 0, transparent);
	if (server->drop_preview != NULL) {
		fx_rect_ignore_input(server->drop_preview);
		wlr_scene_node_set_enabled(&server->drop_preview->node, false);
	}
}

bool shale_drop_preview_tick(struct shale_server *server, uint32_t now) {
	if (server == NULL || server->drop_preview == NULL ||
	    (!server->drop_preview_anim.active && !server->drop_preview_fade_anim.active)) {
		return false;
	}

	struct wlr_box box = server->drop_preview_box;
	struct shale_animation_state *geometry = &server->drop_preview_anim;
	if (geometry->active) {
		double progress = shale_animation_progress(geometry, now);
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
	struct shale_animation_state *fade = &server->drop_preview_fade_anim;
	if (fade->active) {
		double progress = shale_animation_progress(fade, now);
		double eased = shale_curve_eval(fade->curve, progress);
		opacity =
		    (float)(fade->opacity_from + (fade->opacity_to - fade->opacity_from) * eased);
		if (progress >= 1.0) {
			fade->active = false;
		}
	}
	drop_preview_apply(server, box, opacity);
	return geometry->active || fade->active;
}

void shale_drop_preview_show(struct shale_server *server, shale_id d, struct wlr_box box,
			     bool empty_target) {
	if (server->drop_preview == NULL || box.width < 1 || box.height < 1) {
		return;
	}

	float color[4];
	shale_config_get_color_for_subspace(server, d, "drop_preview.color", color);
	const char *alpha_key =
	    empty_target ? "drop_preview.empty_fill_alpha" : "drop_preview.fill_alpha";
	double alpha =
	    shale_config_get_double_for_subspace(server, d, alpha_key, empty_target ? 0.14 : 0.35);
	if (alpha < 0.0) {
		alpha = 0.0;
	} else if (alpha > 1.0) {
		alpha = 1.0;
	}
	color[3] *= (float)alpha;
	memcpy(server->drop_preview_color, color, sizeof(color));

	bool was_visible = server->drop_preview->node.enabled;
	uint32_t now = shale_now_msec();
	if (server->drop_preview_anim.active || server->drop_preview_fade_anim.active) {
		shale_drop_preview_tick(server, now);
	}
	struct wlr_box current_target = server->drop_preview_anim.active
					    ? server->drop_preview_anim.box_to
					    : server->drop_preview_box;
	if (!was_visible) {
		int fade_duration = shale_config_get_int_for_subspace(
		    server, d, "drop_preview.fade_duration_ms", 100);
		if (fade_duration > 500) {
			fade_duration = 500;
		}
		server->drop_preview_anim.active = false;
		server->drop_preview_anim.box_from = box;
		server->drop_preview_anim.box_to = box;
		server->drop_preview_fade_anim = (struct shale_animation_state){
		    .active = fade_duration > 0,
		    .tracks = SHALE_ANIM_TRACK_OPACITY,
		    .start_ms = now,
		    .duration_ms = (uint32_t)fade_duration,
		    .curve = {.kind = SHALE_CURVE_EASE_OUT_SMOOTHSTEP},
		    .opacity_from = 0.0,
		    .opacity_to = 1.0,
		};
		drop_preview_apply(server, box, fade_duration > 0 ? 0.0f : 1.0f);
	} else if (!wlr_box_equal(&current_target, &box)) {
		int duration =
		    shale_config_get_int_for_subspace(server, d, "drop_preview.duration_ms", 120);
		if (duration > 500) {
			duration = 500;
		}
		server->drop_preview_anim = (struct shale_animation_state){
		    .active = duration > 0,
		    .tracks = SHALE_ANIM_TRACK_SCALE,
		    .start_ms = now,
		    .duration_ms = (uint32_t)duration,
		    .curve = {.kind = SHALE_CURVE_EASE_OUT_SMOOTHSTEP},
		    .box_from = server->drop_preview_box,
		    .box_to = box,
		};
		if (duration == 0) {
			server->drop_preview_box = box;
			if (server->drop_preview_fade_anim.active) {
				shale_drop_preview_tick(server, now);
			} else {
				drop_preview_apply(server, box, 1.0f);
			}
		}
	}
	int radius = shale_config_get_int_for_subspace(server, d, "corner.radius", 0);
	if (radius > box.width / 2) {
		radius = box.width / 2;
	}
	if (radius > box.height / 2) {
		radius = box.height / 2;
	}
	if (server->tile_drag_target_zone == SHALE_DROP_TABS) {
		radius = 0; /* flat, as the row */
	}
	fx_rect_set_corner_radius(server->drop_preview, radius);
	wlr_scene_node_set_enabled(&server->drop_preview->node, true);
	wlr_scene_node_raise_to_top(&server->drop_preview->node);
	if (server->drop_preview_anim.active || server->drop_preview_fade_anim.active) {
		shale_animation_schedule(server);
	}
}

struct wlr_box shale_tiled_empty_drop_box(struct shale_server *server, shale_id m) {
	double scale = shale_config_get_double_for_subspace(
	    server, shale_monitor_subspace(server, m), "drop_preview.empty_scale", 0.72);
	if (scale < 0.1) {
		scale = 0.1;
	} else if (scale > 1.0) {
		scale = 1.0;
	}
	struct wlr_box box = shale_monitor_free_rect(server, m);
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

static int edge_thickness(struct wlr_box target) {
	int thickness = (target.width < target.height ? target.width : target.height) * 3 / 10;
	return thickness < 1 ? 1 : thickness;
}

struct wlr_box shale_tiled_zone_box(struct wlr_box target, enum shale_tiled_drop_zone zone) {
	int thickness = edge_thickness(target);
	struct wlr_box box = target;
	switch (zone) {
	case SHALE_DROP_NORTH:
		box.height = thickness;
		break;
	case SHALE_DROP_EAST:
		box.x += box.width - thickness;
		box.width = thickness;
		break;
	case SHALE_DROP_SOUTH:
		box.y += box.height - thickness;
		box.height = thickness;
		break;
	case SHALE_DROP_WEST:
		box.width = thickness;
		break;
	case SHALE_DROP_TABS: /* shale_tabs_drop_box knows it */
	case SHALE_DROP_CENTER:
		box.x += thickness;
		box.y += thickness;
		box.width -= thickness * 2;
		box.height -= thickness * 2;
		if (box.width < 1) {
			box.width = 1;
		}
		if (box.height < 1) {
			box.height = 1;
		}
		break;
	}
	return box;
}

enum shale_tiled_drop_zone shale_tiled_drop_box(struct wlr_box target, double lx, double ly,
						struct wlr_box *preview) {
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
	    distances[closest] <= edge_thickness(target) ? zones[closest] : SHALE_DROP_CENTER;
	*preview = shale_tiled_zone_box(target, zone);
	return zone;
}

/* The canvas below the pointer. One without a tile is a target as a whole, but for its own and
 * where a window can have any place. */
static shale_id find_canvas(struct shale_server *server, const struct shale_toplevel *dragged) {
	shale_id d = shale_subspace_at(server, server->cursor->x, server->cursor->y);
	bool taken = d != 0 && shale_subspace_shows_tiles(server, d);
	bool covered =
	    d != 0 &&
	    server->model.now.monitors[shale_id_row(shale_subspace_monitor(server, d))].cover != 0;
	return shale_subspace_is_canvas(server, d) && !covered &&
		       (taken || d == shale_toplevel_subspace(dragged) ||
			shale_subspace_find(&server->model, d)->settings.free_placement)
		   ? d
		   : 0;
}

/* The window as if it hung at the pointer, where the press took it. */
static struct wlr_box held_box(const struct shale_server *server) {
	struct wlr_box box = server->grabbed_toplevel->box;
	box.x = (int)lround(server->cursor->x - server->grab_x);
	box.y = (int)lround(server->cursor->y - server->grab_y);
	return box;
}

/* Which way the pointer is at the edge of a canvas: -1, 0 or 1 on each axis. Where it goes on at
 * the next monitor there is no edge. */
static struct shale_ipoint edge_way(struct shale_server *server, shale_id d) {
	static const int REACH = 24;
	const struct wlr_box view =
	    shale_columns_view(server, d, shale_subspace_monitor(server, d));
	const double x = server->cursor->x - view.x, y = server->cursor->y - view.y;
	return (struct shale_ipoint){(x >= view.width - REACH) - (x < REACH),
				     (y >= view.height - REACH) - (y < REACH)};
}

/* The preview shows what of the free place is in view, or all of it at the edge where it is. */
static void show_on_canvas(struct shale_server *server, shale_id d) {
	const struct wlr_box view = shale_subspace_layout_rect(server, d);
	struct wlr_box drop, shown;
	if (!shale_tree_find_canvas_drop(server, server->grabbed_toplevel, d, held_box(server),
					 &drop)) {
		shale_drop_preview_hide(server);
		return;
	}
	if (!wlr_box_intersection(&shown, &drop, &view)) {
		shown = fit_box_to_bounds(drop, view);
	}
	server->tile_drag_target_id = 0;
	server->tile_drag_target_monitor = 0;
	server->tile_drag_target_canvas = d;
	shale_drop_preview_show(server, d, shown, false);
	const struct shale_ipoint way = edge_way(server, d);
	if (way.x != 0 || way.y != 0) {
		shale_animation_schedule(server);
	}
}

/* A row of tabs takes the window at the place below the pointer, also its own row, and the top of a
 * window without one makes a row. */
static bool show_on_tabs(struct shale_server *server, struct shale_toplevel *other,
			 const struct wlr_surface *surface) {
	const struct shale_toplevel *dragged = server->grabbed_toplevel;
	const struct shale_dpoint at = {server->cursor->x, server->cursor->y};
	int place = -1;
	struct shale_toplevel *front =
	    other == NULL && surface == NULL ? shale_tab_row_at(server, at, &place) : NULL;
	struct wlr_box box;
	if (front != NULL) {
		int own;
		box = shale_toplevel_tabs_box(front, front->box);
		const int count = shale_toplevel_count_tabs(front, &own) +
				  (shale_toplevel_is_tab_with(front, dragged) ? 0 : 1);
		place = (int)((at.x - box.x) * count / box.width);
		box = shale_tab_box(box, place, count);
	} else if (other != NULL && other != dragged && shale_toplevel_tabs_height(other) == 0) {
		front = other;
		box = shale_tabs_drop_box(dragged, other, shale_toplevel_shown_box(other));
	}
	if (front == NULL || !wlr_box_contains_point(&box, at.x, at.y)) {
		return false;
	}
	server->tile_drag_target_id = front->id;
	server->tile_drag_target_monitor = 0;
	server->tile_drag_target_canvas = 0;
	server->tile_drag_target_zone = SHALE_DROP_TABS;
	server->tile_drag_target_place = place;
	shale_drop_preview_show(server, shale_toplevel_subspace(front), box, false);
	return true;
}

/* Tiled drags preview a target without mutating the BSP tree; release commits
 * the move through the normal animated geometry path. */
void shale_tile_drag_handle_motion(struct shale_server *server) {
	struct shale_toplevel *dragged = server->grabbed_toplevel;
	if (dragged == NULL || shale_toplevel_subspace(dragged) == 0) {
		shale_reset_cursor_mode(server);
		return;
	}

	double sx, sy;
	struct wlr_surface *surface = NULL;
	struct shale_toplevel *other = shale_subspace_toplevel_at(
	    server, server->cursor->x, server->cursor->y, &surface, &sx, &sy);
	if (show_on_tabs(server, other, surface)) {
		return;
	}
	shale_id canvas = find_canvas(server, dragged);
	if (canvas != 0) {
		show_on_canvas(server, canvas);
		return;
	}
	server->tile_drag_target_canvas = 0;

	if (other != NULL && shale_toplevel_is_tiled(other) &&
	    (other != dragged || shale_toplevel_tab_order(dragged) >= 0)) {
		server->tile_drag_target_id = other->id;
		server->tile_drag_target_monitor = 0;
		struct wlr_box preview;
		server->tile_drag_target_zone =
		    shale_tiled_drop_box(shale_toplevel_shown_box(other), server->cursor->x,
					 server->cursor->y, &preview);
		shale_id d = shale_toplevel_subspace(other);
		if (server->model.now.subspaces[shale_id_row(d)].arranged) {
			/* No window can go beside another one there: each place is a swap. */
			server->tile_drag_target_zone = SHALE_DROP_CENTER;
			preview = shale_tiled_zone_box(shale_toplevel_shown_box(other),
						       SHALE_DROP_CENTER);
		}
		const bool swaps = server->tile_drag_target_zone == SHALE_DROP_CENTER;
		if (swaps ? other == dragged
			  : !shale_tree_can_move_toplevel_to_edge(server, dragged, other,
								  server->tile_drag_target_zone)) {
			shale_drop_preview_hide(server);
			return;
		}
		shale_drop_preview_show(server, d, preview, false);
		return;
	}

	/* A monitor without a tile is a target as a whole. */
	shale_id m = shale_monitor_at(server, server->cursor->x, server->cursor->y);
	shale_id dest = shale_monitor_subspace(server, m);
	if (m != 0 && (dest == 0 || (!shale_subspace_shows_tiles(server, dest) &&
				     dest != shale_toplevel_subspace(dragged)))) {
		server->tile_drag_target_id = 0;
		server->tile_drag_target_monitor = m;
		server->tile_drag_target_zone = SHALE_DROP_CENTER;
		shale_drop_preview_show(server, dest, shale_tiled_empty_drop_box(server, m), true);
		return;
	}

	shale_drop_preview_hide(server);
}

bool shale_tile_drag_scroll_tick(struct shale_server *server, uint32_t now) {
	static const double VIEWS_PER_SECOND = 0.8;
	static const uint32_t LONGEST_STEP_MS = 50; /* a late frame is no jump */
	shale_id d = server->tile_drag_target_canvas;
	struct shale_ipoint way = {0};
	if (server->cursor_mode == SHALE_CURSOR_MOVE_TILED && d != 0) {
		way = edge_way(server, d);
	}
	const uint32_t before = server->tile_drag_scrolled_ms;
	server->tile_drag_scrolled_ms = way.x != 0 || way.y != 0 ? now : 0;
	if (server->tile_drag_scrolled_ms == 0 || before == 0) {
		return server->tile_drag_scrolled_ms != 0;
	}
	const struct wlr_box view = shale_subspace_layout_rect(server, d);
	const uint32_t gone = now - before;
	const double step = (gone < LONGEST_STEP_MS ? gone : LONGEST_STEP_MS) / 1000.0 *
			    VIEWS_PER_SECOND * view.width;
	way.x *= (int)ceil(step);
	way.y *= (int)ceil(step);
	if (step == 0) {
		return true;
	}
	if (!shale_tree_move_view(server, d, way, true)) {
		server->tile_drag_scrolled_ms = 0; /* the next motion can start it again */
		return false;
	}
	/* The place goes along with the view, so the preview does not glide after it. */
	shale_tile_drag_handle_motion(server);
	if (server->drop_preview_anim.active) {
		server->drop_preview_anim.active = false;
		drop_preview_apply(server, server->drop_preview_anim.box_to, 1.0f);
	}
	return true;
}

void shale_tile_drag_finish(struct shale_server *server) {
	struct shale_toplevel *dragged = server->grabbed_toplevel;
	if (dragged == NULL || shale_toplevel_subspace(dragged) == 0) {
		return;
	}

	struct shale_toplevel *target = shale_placement_window(server, server->tile_drag_target_id);
	if (server->tile_drag_target_canvas != 0) {
		shale_tree_drop_on_canvas(server, dragged, server->tile_drag_target_canvas,
					  held_box(server));
		if (shale_toplevel_is_placed_freely(dragged)) { /* the view stays too */
			shale_focus_toplevel_in_place(dragged, shale_toplevel_surface(dragged));
			shale_refocus(server);
			return;
		}
	} else if (target != NULL && server->tile_drag_target_zone == SHALE_DROP_TABS) {
		shale_tree_move_toplevel_to_tabs(server, dragged, target->id,
						 server->tile_drag_target_place);
	} else if (target != NULL) {
		shale_tree_drop_toplevel(server, dragged, target, server->tile_drag_target_zone);
	} else {
		shale_tree_drop_on_monitor(server, dragged, server->tile_drag_target_monitor);
	}

	shale_focus_moved_toplevel(server, dragged);
}

void shale_focus_moved_toplevel(struct shale_server *server, struct shale_toplevel *moved) {
	shale_focus_toplevel(moved, shale_toplevel_surface(moved));
	shale_refocus(server);
}
