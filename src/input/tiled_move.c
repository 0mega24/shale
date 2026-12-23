// SPDX-License-Identifier: BSD-2-Clause
#include <stdlib.h>
#include <string.h>
#include <wlr/types/wlr_cursor.h>

#include "base/geometry.h"
#include "shale.h"

void shale_tiled_move_preview_end(struct shale_server *server) {
	server->tiled_move_target_node_id = 0;
	server->tiled_move_target_subspace_id = 0;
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
	server->tiled_move_target_subspace_id = 0;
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

void shale_tiled_move_preview_show(struct shale_server *server, struct shale_subspace *d,
				   struct wlr_box box, bool empty_target) {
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

/* Tiled drags preview a target without mutating the BSP tree; release commits
 * the move through the normal animated geometry path. */
void shale_tiled_move_handle_motion(struct shale_server *server) {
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
	struct shale_toplevel *other = shale_subspace_toplevel_at(
	    server, server->cursor->x, server->cursor->y, &surface, &sx, &sy);
	if (other != NULL && other->node != NULL && other->node != current &&
	    shale_node_is_tiled(other->node)) {
		struct shale_subspace *dest_d = shale_node_owning_subspace(server, other->node);
		server->tiled_move_target_node_id = other->node->id;
		server->tiled_move_target_subspace_id = 0;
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

	/* An empty subspace uses its complete layout area as the drop target. */
	struct shale_subspace *dest =
	    shale_subspace_at(server, server->cursor->x, server->cursor->y);
	if (dest != NULL && shale_first_extrema(dest->root) == NULL &&
	    dest != shale_node_owning_subspace(server, current)) {
		server->tiled_move_target_node_id = 0;
		server->tiled_move_target_subspace_id = dest->id;
		server->tiled_move_target_zone = SHALE_DROP_CENTER;
		double scale = shale_config_get_double_for_subspace(
		    server, dest, "pointer_move_preview_empty_scale", 0.72);
		struct wlr_box preview =
		    shale_tiled_empty_drop_box(shale_subspace_layout_rect(dest), scale);
		shale_tiled_move_preview_show(server, dest, preview, true);
		return;
	}

	shale_tiled_move_preview_hide(server);
}

void shale_tiled_move_finish(struct shale_server *server) {
	struct shale_toplevel *dragged = server->grabbed_toplevel;
	if (dragged == NULL || dragged->node == NULL) {
		return;
	}

	struct shale_node *target = shale_tree_find_node(server, server->tiled_move_target_node_id);
	if (target != NULL) {
		shale_tree_drop_toplevel(server, dragged, target, server->tiled_move_target_zone);
	} else {
		struct shale_subspace *dest =
		    shale_subspace_find_by_id(server, server->tiled_move_target_subspace_id);
		if (dest != NULL && shale_first_extrema(dest->root) == NULL) {
			shale_tree_move_toplevel_to_subspace(server, dragged, dest);
		}
	}

	shale_focus_moved_toplevel(server, dragged);
}

void shale_focus_moved_toplevel(struct shale_server *server, struct shale_toplevel *moved) {
	struct shale_subspace *owner = shale_node_owning_subspace(server, moved->node);
	if (owner != NULL && owner->monitor != NULL) {
		shale_monitor_focus(server, owner->monitor);
	}
	shale_focus_toplevel(moved, shale_toplevel_surface(moved));
	shale_refocus_monitor(server);
}
