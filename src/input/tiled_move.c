// SPDX-License-Identifier: BSD-2-Clause
#include <stdlib.h>
#include <string.h>
#include <wlr/types/wlr_cursor.h>

#include "base/geometry.h"
#include "shale.h"

void shale_tiled_move_preview_end(struct shale_server *server) {
	server->tiled_move_target_id = 0;
	server->tiled_move_target_monitor = 0;
	server->tiled_move_target_zone = SHALE_DROP_CENTER;
	server->tiled_move_preview_anim.active = false;
	server->tiled_move_preview_fade_anim.active = false;
	if (server->tiled_move_preview != NULL) {
		wlr_scene_node_destroy(&server->tiled_move_preview->node);
		server->tiled_move_preview = NULL;
	}
}

void shale_tiled_move_preview_hide(struct shale_server *server) {
	server->tiled_move_target_id = 0;
	server->tiled_move_target_monitor = 0;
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
	scene_rect_color_apply_opacity(color, opacity);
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
		fx_rect_ignore_input(server->tiled_move_preview);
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
	struct shale_animation_state *fade = &server->tiled_move_preview_fade_anim;
	if (fade->active) {
		double progress = shale_animation_progress(fade, now);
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

void shale_tiled_move_preview_show(struct shale_server *server, shale_id d, struct wlr_box box,
				   bool empty_target) {
	if (server->tiled_move_preview == NULL || box.width < 1 || box.height < 1) {
		return;
	}

	float color[4];
	shale_config_get_color_for_subspace(server, d, "pointer_move_preview_color", color);
	const char *alpha_key = empty_target ? "pointer_move_preview_empty_fill_alpha"
					     : "pointer_move_preview_fill_alpha";
	double alpha =
	    shale_config_get_double_for_subspace(server, d, alpha_key, empty_target ? 0.14 : 0.35);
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
		int fade_duration = shale_config_get_int_for_subspace(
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
		int duration = shale_config_get_int_for_subspace(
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
	int radius = shale_config_get_int_for_subspace(server, d, "corner.radius", 0);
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

struct wlr_box shale_tiled_empty_drop_box(struct shale_server *server, shale_id m) {
	double scale = shale_config_get_double_for_subspace(
	    server, shale_monitor_subspace(server, m), "pointer_move_preview_empty_scale", 0.72);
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

/* Tiled drags preview a target without mutating the BSP tree; release commits
 * the move through the normal animated geometry path. */
void shale_tiled_move_handle_motion(struct shale_server *server) {
	struct shale_toplevel *dragged = server->grabbed_toplevel;
	if (dragged == NULL || shale_toplevel_subspace(dragged) == 0) {
		shale_reset_cursor_mode(server);
		return;
	}

	double sx, sy;
	struct wlr_surface *surface = NULL;
	struct shale_toplevel *other = shale_subspace_toplevel_at(
	    server, server->cursor->x, server->cursor->y, &surface, &sx, &sy);
	if (other != NULL && other != dragged && shale_toplevel_is_tiled(other)) {
		server->tiled_move_target_id = other->id;
		server->tiled_move_target_monitor = 0;
		struct wlr_box preview;
		server->tiled_move_target_zone =
		    shale_tiled_drop_box(shale_toplevel_shown_box(other), server->cursor->x,
					 server->cursor->y, &preview);
		shale_id d = shale_toplevel_subspace(other);
		if (server->model.now.subspaces[shale_id_row(d)].arranged) {
			/* No window can go beside another one there: each place is a swap. */
			server->tiled_move_target_zone = SHALE_DROP_CENTER;
			preview = shale_tiled_zone_box(shale_toplevel_shown_box(other),
						       SHALE_DROP_CENTER);
		}
		if (server->tiled_move_target_zone != SHALE_DROP_CENTER &&
		    !shale_tree_can_move_toplevel_to_edge(server, dragged, other,
							  server->tiled_move_target_zone)) {
			shale_tiled_move_preview_hide(server);
			return;
		}
		shale_tiled_move_preview_show(server, d, preview, false);
		return;
	}

	/* A monitor without a tile is a target as a whole. */
	shale_id m = shale_monitor_at(server, server->cursor->x, server->cursor->y);
	shale_id dest = shale_monitor_subspace(server, m);
	if (m != 0 && (dest == 0 || (!shale_subspace_shows_tiles(server, dest) &&
				     dest != shale_toplevel_subspace(dragged)))) {
		server->tiled_move_target_id = 0;
		server->tiled_move_target_monitor = m;
		server->tiled_move_target_zone = SHALE_DROP_CENTER;
		shale_tiled_move_preview_show(server, dest, shale_tiled_empty_drop_box(server, m),
					      true);
		return;
	}

	shale_tiled_move_preview_hide(server);
}

void shale_tiled_move_finish(struct shale_server *server) {
	struct shale_toplevel *dragged = server->grabbed_toplevel;
	if (dragged == NULL || shale_toplevel_subspace(dragged) == 0) {
		return;
	}

	struct shale_toplevel *target =
	    shale_placement_window(server, server->tiled_move_target_id);
	if (target != NULL) {
		shale_tree_drop_toplevel(server, dragged, target, server->tiled_move_target_zone);
	} else {
		shale_tree_drop_on_monitor(server, dragged, server->tiled_move_target_monitor);
	}

	shale_focus_moved_toplevel(server, dragged);
}

void shale_focus_moved_toplevel(struct shale_server *server, struct shale_toplevel *moved) {
	shale_focus_toplevel(moved, shale_toplevel_surface(moved));
	shale_refocus(server);
}
