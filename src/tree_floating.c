// SPDX-License-Identifier: BSD-2-Clause
#include <scenefx/types/wlr_scene.h>

#include "geometry.h"
#include "shale.h"

static double clamp_ratio(double ratio, double fallback) {
	if (ratio <= 0.0 || ratio > 1.0) {
		return fallback;
	}
	return ratio;
}

struct wlr_box fit_box_to_bounds(struct wlr_box box, struct wlr_box bounds) {
	if (box.width > bounds.width) {
		box.width = bounds.width;
	}
	if (box.height > bounds.height) {
		box.height = bounds.height;
	}
	if (box.width < 1) {
		box.width = 1;
	}
	if (box.height < 1) {
		box.height = 1;
	}
	if (box.x < bounds.x) {
		box.x = bounds.x;
	}
	if (box.y < bounds.y) {
		box.y = bounds.y;
	}
	if (box.x + box.width > bounds.x + bounds.width) {
		box.x = bounds.x + bounds.width - box.width;
	}
	if (box.y + box.height > bounds.y + bounds.height) {
		box.y = bounds.y + bounds.height - box.height;
	}
	return box;
}

static struct wlr_box floating_bounds(struct shale_server *server,
				      struct shale_toplevel *toplevel) {
	struct shale_monitor *m = shale_toplevel_monitor(server, toplevel);
	if (m != NULL) {
		return m->rectangle;
	}
	return shale_desktop_layout_rect(shale_focused_desktop(server));
}

struct wlr_box default_floating_box(struct shale_server *server, struct shale_toplevel *toplevel,
				    struct shale_desktop *d) {
	struct wlr_box bounds = floating_bounds(server, toplevel);
	if (d != NULL) {
		bounds = shale_desktop_layout_rect(d);
	}
	double width_ratio = clamp_ratio(
	    shale_config_get_double_for_desktop(server, d, "floating.width_ratio", 0.5), 0.5);
	double height_ratio = clamp_ratio(
	    shale_config_get_double_for_desktop(server, d, "floating.height_ratio", 0.6), 0.6);
	int width = (int)((double)bounds.width * width_ratio);
	int height = (int)((double)bounds.height * height_ratio);
	struct wlr_box box = {
	    .x = bounds.x + (bounds.width - width) / 2,
	    .y = bounds.y + (bounds.height - height) / 2,
	    .width = width,
	    .height = height,
	};
	return fit_box_to_bounds(box, bounds);
}

void apply_outer_box_with_border(struct shale_toplevel *toplevel, struct wlr_box box, int bw) {
	if (toplevel == NULL || toplevel->node == NULL || toplevel->scene_tree == NULL) {
		return;
	}
	if (box.width < 1) {
		box.width = 1;
	}
	if (box.height < 1) {
		box.height = 1;
	}
	if (bw < 0) {
		bw = 0;
	}
	bool box_changed =
	    toplevel->has_outer_box &&
	    (toplevel->last_outer_box.x != box.x || toplevel->last_outer_box.y != box.y ||
	     toplevel->last_outer_box.width != box.width ||
	     toplevel->last_outer_box.height != box.height);
	bool animate = box_changed;
	if (animate) {
		struct shale_animation_effect legacy =
		    shale_node_effective_animation(toplevel->server, toplevel->node);
		bool resized = box.width != toplevel->last_outer_box.width ||
			       box.height != toplevel->last_outer_box.height;
		int legacy_duration = legacy.move;
		if (resized) {
			legacy_duration = legacy.resize;
		}
		struct shale_anim_kind_spec spec =
		    shale_animation_resolve(SHALE_ANIM_KIND_GEOMETRY, toplevel, legacy_duration);
		if (spec.duration_ms > 0 && (spec.tracks & SHALE_ANIM_TRACK_SCALE)) {
			/* Retarget from current rendered geometry to avoid
			 * snapping. */
			struct wlr_box from =
			    shale_toplevel_current_animated_box(toplevel, toplevel->last_outer_box);
			shale_toplevel_start_geometry_animation(toplevel, from, box,
								spec.duration_ms, spec.curve);
		} else {
			animate = false;
		}
	}

	shale_xwayland_frame_extents(toplevel, bw);
	toplevel->applied_border_width = bw;
	toplevel->node->rectangle = box;
	int width = positive_or_one(box.width - bw * 2);
	int height = positive_or_one(box.height - bw * 2);
	if (!animate) {
		if (box_changed) {
			toplevel->anim.box_to = box; /* a running open must end at the new box */
		}
		wlr_scene_node_set_position(&toplevel->scene_tree->node, box.x + bw, box.y + bw);
	}
	bool is_tiled_state = toplevel->node->state == NODE_TILED ||
			      toplevel->node->state == NODE_PSEUDO_TILED ||
			      toplevel->node->state == NODE_FULLSCREEN;
	if (toplevel->xdg_toplevel != NULL) {
		uint32_t want_tiled_edges =
		    is_tiled_state
			? (WLR_EDGE_TOP | WLR_EDGE_BOTTOM | WLR_EDGE_LEFT | WLR_EDGE_RIGHT)
			: WLR_EDGE_NONE;
		if (toplevel->last_tiled_edges_sent != (int32_t)want_tiled_edges) {
			wlr_xdg_toplevel_set_tiled(toplevel->xdg_toplevel, want_tiled_edges);
			toplevel->last_tiled_edges_sent = (int32_t)want_tiled_edges;
		}
	}
	if (is_tiled_state) {
		shale_toplevel_request_tiled_size(toplevel, width, height);
	} else {
		shale_toplevel_set_size(toplevel, width, height);
	}
	schedule_toplevel_frame(toplevel);
	toplevel->last_outer_box = box;
	toplevel->has_outer_box = true;
	if (toplevel->node->state == NODE_FLOATING) {
		struct wlr_surface *surface = shale_toplevel_surface(toplevel);
		if (surface != NULL && surface->current.width > 0 && surface->current.height > 0) {
			toplevel->last_synced_content_w = surface->current.width;
			toplevel->last_synced_content_h = surface->current.height;
		}
	}
}

void shale_toplevel_apply_outer_box(struct shale_toplevel *toplevel, struct wlr_box box) {
	apply_outer_box_with_border(toplevel, box, shale_toplevel_border_width(toplevel));
}

void shale_toplevel_apply_outer_box_immediate(struct shale_toplevel *toplevel, struct wlr_box box) {
	bool fading = false;
	if (toplevel != NULL) {
		fading =
		    toplevel->anim.active && (toplevel->anim.tracks & SHALE_ANIM_TRACK_OPACITY);
		if (toplevel->anim.active) {
			shale_toplevel_finish_animation(toplevel); /* a hide disables the window */
		}
		toplevel->has_outer_box = false;
	}
	shale_toplevel_apply_outer_box(toplevel, box);
	if (fading) {
		shale_effects_apply_toplevel(toplevel); /* the full opacity */
	}
}

void shale_floating_update_desktop(struct shale_toplevel *toplevel) {
	if (toplevel == NULL || toplevel->server == NULL || toplevel->node == NULL ||
	    toplevel->floating_entry == NULL || toplevel->node->state != NODE_FLOATING) {
		return;
	}
	struct shale_server *server = toplevel->server;
	struct wlr_box box = toplevel->node->rectangle;
	struct shale_monitor *monitor =
	    shale_monitor_at(server, box.x + box.width / 2.0, box.y + box.height / 2.0);
	if (monitor == NULL || monitor->desk == NULL) {
		return;
	}
	if (toplevel->floating_entry->desktop != monitor->desk) {
		toplevel->floating_entry->desktop = monitor->desk;
		toplevel->node->home = (struct shale_node_home){0}; /* the user moved it */
		/* Its old desktop may be hidden, and the window with it. */
		shale_toplevel_set_visible(toplevel, !(toplevel->node->flags & NODE_FLAG_HIDDEN));
	}
	if (server->focused_toplevel == toplevel) {
		server->mon = monitor;
	}
}
