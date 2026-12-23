// SPDX-License-Identifier: BSD-2-Clause
#include <errno.h>
#include <scenefx/types/wlr_scene.h>
#include <stdlib.h>

#include "base/geometry.h"
#include "shale.h"

#define MAX_LENGTH 1000000 /* px, as for node --move */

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
	return shale_subspace_layout_rect(shale_focused_subspace(server));
}

static bool parse_length(const char **text, struct shale_length *length) {
	char *end;
	errno = 0;
	long value = strtol(*text, &end, 10);
	if (end == *text || errno != 0 || value < -MAX_LENGTH || value > MAX_LENGTH) {
		return false;
	}
	length->value = (int)value;
	length->percent = *end == '%';
	*text = end + (length->percent ? 1 : 0);
	return !length->percent || (value >= 0 && value <= 100);
}

static bool parse_pair(const char *text, char separator, struct shale_length pair[2]) {
	if (!parse_length(&text, &pair[0]) || *text != separator) {
		return false;
	}
	text++;
	return parse_length(&text, &pair[1]) && *text == '\0';
}

bool shale_size_parse(const char *text, struct shale_length size[2]) {
	return parse_pair(text, 'x', size) && size[0].value > 0 && size[1].value > 0;
}

bool shale_position_parse(const char *text, struct shale_length position[2]) {
	return parse_pair(text, ',', position);
}

static int resolve_size(struct shale_length length, int room) {
	return length.percent ? (int)((long)room * length.value / 100) : length.value;
}

bool shale_rule_get_size(struct shale_toplevel *toplevel, struct shale_length size[2]) {
	char value[32];
	return !shale_toplevel_has_fixed_size(toplevel) &&
	       shale_rule_match_option(toplevel->server, toplevel, "size", value, sizeof(value)) &&
	       shale_size_parse(value, size);
}

bool shale_rule_get_position(struct shale_toplevel *toplevel, struct shale_length position[2]) {
	char value[32];
	return shale_rule_match_option(toplevel->server, toplevel, "position", value,
				       sizeof(value)) &&
	       shale_position_parse(value, position);
}

/* From the left or top edge of the free room, or from the other one if it is negative. */
static int resolve_offset(struct shale_length length, int free_room) {
	if (length.percent) {
		return (int)((long)free_room * length.value / 100);
	}
	return length.value < 0 ? free_room + length.value : length.value;
}

struct wlr_box shale_rule_place(struct shale_toplevel *toplevel, struct wlr_box box,
				struct wlr_box bounds) {
	struct shale_length size[2], position[2];
	if (toplevel == NULL) {
		return box;
	}
	if (shale_rule_get_size(toplevel, size)) {
		box.width = resolve_size(size[0], bounds.width);
		box.height = resolve_size(size[1], bounds.height);
		box = fit_box_to_bounds(box_center_in(box, bounds), bounds);
	}
	if (shale_rule_get_position(toplevel, position)) {
		box.x = bounds.x + resolve_offset(position[0], bounds.width - box.width);
		box.y = bounds.y + resolve_offset(position[1], bounds.height - box.height);
		box = fit_box_to_bounds(box, bounds);
	}
	return box;
}

struct wlr_box default_floating_box(struct shale_server *server, struct shale_toplevel *toplevel,
				    struct shale_subspace *d) {
	struct wlr_box bounds = floating_bounds(server, toplevel);
	if (d != NULL) {
		bounds = shale_subspace_layout_rect(d);
	}
	double width_ratio = clamp_ratio(
	    shale_config_get_double_for_subspace(server, d, "floating.width_ratio", 0.5), 0.5);
	double height_ratio = clamp_ratio(
	    shale_config_get_double_for_subspace(server, d, "floating.height_ratio", 0.6), 0.6);
	struct wlr_box box = {.width = (int)((double)bounds.width * width_ratio),
			      .height = (int)((double)bounds.height * height_ratio)};
	return shale_rule_place(toplevel, fit_box_to_bounds(box_center_in(box, bounds), bounds),
				bounds);
}

void shale_toplevel_apply_outer_box(struct shale_toplevel *toplevel, struct wlr_box box) {
	if (toplevel == NULL || toplevel->node == NULL || toplevel->scene_tree == NULL) {
		return;
	}
	if (box.width < 1) {
		box.width = 1;
	}
	if (box.height < 1) {
		box.height = 1;
	}
	int bw = shale_toplevel_border_width(toplevel);
	bool box_changed =
	    toplevel->has_outer_box &&
	    (toplevel->last_outer_box.x != box.x || toplevel->last_outer_box.y != box.y ||
	     toplevel->last_outer_box.width != box.width ||
	     toplevel->last_outer_box.height != box.height);
	bool animate = box_changed;
	if (animate) {
		struct shale_anim_kind_spec spec =
		    shale_animation_resolve(SHALE_ANIM_KIND_GEOMETRY, toplevel);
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
	shale_events_mark_window(toplevel);
	struct wlr_box content = box_inset(box, bw);
	if (!animate) {
		if (box_changed) {
			toplevel->anim.box_to = box; /* a running open must end at the new box */
		}
		shale_toplevel_place_content(toplevel, content);
	}
	bool is_tiled_state = toplevel->state == NODE_TILED ||
			      toplevel->state == NODE_PSEUDO_TILED ||
			      toplevel->state == NODE_FULLSCREEN;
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
	shale_toplevel_set_size(toplevel, content.width, content.height);
	toplevel->last_outer_box = box;
	toplevel->has_outer_box = true;
	if (toplevel->state == NODE_FLOATING) {
		struct wlr_surface *surface = shale_toplevel_surface(toplevel);
		if (surface != NULL && surface->current.width > 0 && surface->current.height > 0) {
			toplevel->last_synced_content_w = surface->current.width;
			toplevel->last_synced_content_h = surface->current.height;
		}
	}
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

void shale_toplevel_apply_border_width(struct shale_toplevel *toplevel) {
	int width = shale_toplevel_border_width(toplevel);
	if (toplevel->applied_border_width == width) {
		return;
	}
	if (toplevel->node == NULL) { /* in the scratchpad */
		struct wlr_box content = box_inset(toplevel->scratchpad_box, width);
		toplevel->applied_border_width = width;
		shale_toplevel_place_content(toplevel, content);
		shale_toplevel_set_size(toplevel, content.width, content.height);
	} else if (toplevel->xwayland_surface != NULL) {
		shale_xwayland_reconfigure_decorations(toplevel); /* its content stays */
	} else {
		shale_toplevel_apply_outer_box_immediate(toplevel, toplevel->node->rectangle);
	}
}

void shale_floating_update_subspace(struct shale_toplevel *toplevel) {
	if (toplevel == NULL || toplevel->server == NULL || toplevel->node == NULL ||
	    toplevel->floating_entry == NULL || toplevel->state != NODE_FLOATING) {
		return;
	}
	struct shale_server *server = toplevel->server;
	struct wlr_box box = toplevel->node->rectangle;
	struct shale_subspace *there =
	    shale_subspace_at(server, box.x + box.width / 2.0, box.y + box.height / 2.0);
	struct shale_subspace *d = shale_placement_target(server, there);
	if (d == NULL || d->monitor != there->monitor) {
		return;
	}
	if (!wlr_box_equal(&box, &toplevel->node->rectangle)) {
		/* A workspace opened on the blank monitor, which pulled it back to its old one. */
		shale_toplevel_apply_outer_box_immediate(toplevel, box);
	}
	if (toplevel->floating_entry->subspace != d) {
		toplevel->floating_entry->subspace = d;
		shale_events_mark_window(toplevel);
		shale_placement_tell(toplevel);
		/* Its old subspace may be hidden, and the window with it. */
		shale_toplevel_set_visible(toplevel, !(toplevel->flags & NODE_FLAG_HIDDEN));
	}
	if (toplevel ==
	    (server->session_locked ? server->restore_focus : server->focused_toplevel)) {
		shale_subspace_set_current(server, d);
	}
}
