// SPDX-License-Identifier: BSD-2-Clause
#include <errno.h>
#include <stdlib.h>

#include "base/geometry.h"
#include "shale.h"
#include "render/fx/scene.h"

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
	shale_id m = shale_toplevel_monitor(server, toplevel);
	if (m != 0) {
		return shale_monitor_box(server, m);
	}
	return shale_subspace_layout_rect(server, shale_focused_subspace(server));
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

bool shale_place_parse(const char *text, struct shale_length place[4]) {
	const char *comma = strrchr(text, ',');
	char position[32];
	if (comma == NULL || (size_t)(comma - text) >= sizeof(position)) {
		return false;
	}
	snprintf(position, sizeof(position), "%.*s", (int)(comma - text), text);
	return shale_position_parse(position, place) && shale_size_parse(comma + 1, place + 2);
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

struct wlr_box shale_box_resize(struct wlr_box box, const struct shale_length size[2],
				struct wlr_box bounds) {
	box.width = resolve_size(size[0], bounds.width);
	box.height = resolve_size(size[1], bounds.height);
	return fit_box_to_bounds(box_center_in(box, bounds), bounds);
}

struct wlr_box shale_box_move(struct wlr_box box, const struct shale_length position[2],
			      struct wlr_box bounds) {
	box.x = bounds.x + resolve_offset(position[0], bounds.width - box.width);
	box.y = bounds.y + resolve_offset(position[1], bounds.height - box.height);
	return fit_box_to_bounds(box, bounds);
}

struct wlr_box shale_rule_place(struct shale_toplevel *toplevel, struct wlr_box box,
				struct wlr_box bounds) {
	struct shale_length size[2], position[2];
	if (shale_rule_get_size(toplevel, size)) {
		box = shale_box_resize(box, size, bounds);
		box = shale_placement_limit_size(toplevel, box, bounds);
	}
	if (shale_rule_get_position(toplevel, position)) {
		box = shale_box_move(box, position, bounds);
	}
	return box;
}

struct wlr_box shale_floating_resolve_place(struct shale_toplevel *toplevel,
					    const struct shale_length place[4],
					    struct wlr_box room) {
	struct wlr_box box = toplevel->box;
	if (!shale_toplevel_has_fixed_size(toplevel)) {
		box.width = max_int(resolve_size(place[2], room.width), 1);
		box.height = max_int(resolve_size(place[3], room.height), 1);
	}
	box.x = room.x + resolve_offset(place[0], room.width - box.width);
	box.y = room.y + resolve_offset(place[1], room.height - box.height);
	return box;
}

struct wlr_box default_floating_box(struct shale_server *server, struct shale_toplevel *toplevel,
				    shale_id d) {
	struct wlr_box bounds = floating_bounds(server, toplevel);
	if (d != 0) {
		bounds = shale_subspace_layout_rect(server, d);
	}
	double width_ratio = clamp_ratio(
	    shale_config_get_double_for_subspace(server, d, "floating.width_ratio", 0.5), 0.5);
	double height_ratio = clamp_ratio(
	    shale_config_get_double_for_subspace(server, d, "floating.height_ratio", 0.6), 0.6);
	struct wlr_box box = {.width = (int)((double)bounds.width * width_ratio),
			      .height = (int)((double)bounds.height * height_ratio)};
	box = fit_box_to_bounds(box_center_in(box, bounds), bounds);
	return shale_rule_place(toplevel, shale_placement_limit_size(toplevel, box, bounds),
				bounds);
}

void shale_toplevel_apply_outer_box(struct shale_toplevel *toplevel, struct wlr_box box) {
	if (shale_toplevel_subspace(toplevel) == 0) {
		return;
	}
	if (box.width < 1) {
		box.width = 1;
	}
	if (box.height < 1) {
		box.height = 1;
	}
	if (toplevel->scene_tree == NULL) {
		toplevel->given = toplevel->box = box;
		return;
	}
	int bw = shale_toplevel_border_width(toplevel);
	const struct wlr_box asked = box_inset(box, bw);
	bool floats = shale_toplevel_is_floating(toplevel);
	toplevel->given = box;
	shale_toplevel_tell_maximized(toplevel);
	if (floats && !shale_toplevel_is_maximized(toplevel)) {
		box = shale_placement_drawn_box(toplevel, box);
	}
	bool box_changed = toplevel->has_outer_box && !wlr_box_equal(&toplevel->box, &box);
	/* A second layout in the same turn leaves the picture where it is. */
	bool waits =
	    box_changed ? shale_resize_wait(toplevel) : shale_toplevel_scale_animating(toplevel);
	shale_resize_update_filled(toplevel);
	shale_xwayland_frame_extents(toplevel, bw);
	toplevel->applied_border_width = bw;
	toplevel->box = box;
	shale_events_changed_window(toplevel);
	struct wlr_box content = box_inset(box, bw);
	if (!waits) {
		if (box_changed && shale_toplevel_scale_animating(toplevel)) {
			shale_toplevel_end_scale(toplevel);
		}
		shale_toplevel_place_content(toplevel, content);
	}
	if (toplevel->xdg_toplevel != NULL) {
		uint32_t want_tiled_edges =
		    floats ? WLR_EDGE_NONE
			   : WLR_EDGE_TOP | WLR_EDGE_BOTTOM | WLR_EDGE_LEFT | WLR_EDGE_RIGHT;
		if (toplevel->last_tiled_edges_sent != (int32_t)want_tiled_edges) {
			wlr_xdg_toplevel_set_tiled(toplevel->xdg_toplevel, want_tiled_edges);
			toplevel->last_tiled_edges_sent = (int32_t)want_tiled_edges;
		}
	}
	shale_toplevel_set_size(toplevel, asked.width, asked.height);
	shale_resize_asked(toplevel);
	toplevel->has_outer_box = true;
	if (floats) {
		struct wlr_surface *surface = shale_toplevel_surface(toplevel);
		if (surface != NULL && surface->current.width > 0 && surface->current.height > 0) {
			toplevel->last_synced_content_w = surface->current.width;
			toplevel->last_synced_content_h = surface->current.height;
		}
	}
}

void shale_toplevel_apply_outer_box_immediate(struct shale_toplevel *toplevel, struct wlr_box box) {
	bool fading = toplevel->anim.active && (toplevel->anim.tracks & SHALE_ANIM_TRACK_OPACITY);
	if (toplevel->anim.active) {
		shale_toplevel_finish_animation(toplevel); /* a hide disables the window */
	}
	toplevel->has_outer_box = false;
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
	if (shale_toplevel_subspace(toplevel) == 0) { /* in the scratchpad */
		struct wlr_box content = box_inset(toplevel->box, width);
		toplevel->applied_border_width = width;
		shale_toplevel_place_content(toplevel, content);
		shale_toplevel_set_size(toplevel, content.width, content.height);
	} else if (toplevel->xwayland_surface != NULL) {
		shale_xwayland_apply_decorations(toplevel); /* its content stays */
	} else {
		shale_toplevel_apply_outer_box_immediate(toplevel, toplevel->given);
	}
}

void shale_floating_set_box(struct shale_toplevel *toplevel, struct wlr_box box) {
	shale_placement_set_box(toplevel, box);
	shale_toplevel_apply_outer_box_immediate(toplevel, box);
}

struct wlr_box shale_floating_keep_reachable(struct shale_toplevel *toplevel, struct wlr_box box) {
	shale_id home = shale_toplevel_monitor(toplevel->server, toplevel);
	const struct wlr_box drawn = shale_placement_drawn_box(toplevel, box);
	struct wlr_box kept = drawn;
	shale_monitor_keep_reachable(toplevel->server, home, &kept);
	box.x += kept.x - drawn.x;
	box.y += kept.y - drawn.y;
	return box;
}

/* Given: its box, on the monitor of d. */
static void move_to_subspace(struct shale_toplevel *toplevel, shale_id d, struct wlr_box given) {
	struct shale_server *server = toplevel->server;
	shale_id from = shale_toplevel_subspace(toplevel);
	const bool had_focus = toplevel->id == server->model.now.focus;
	const bool was_covered = server->model.now.windows[shale_id_row(toplevel->id)].covered;
	if (from != d) {
		shale_events_changed_window(toplevel);
		shale_window_move_to_subspace(&server->model, toplevel->id, d);
		shale_placement_set_box(toplevel, given);
		shale_tree_relayout_rows(server, from, d);
		/* Its old subspace may be hidden, and the window with it. */
		shale_toplevel_set_visible(toplevel, !shale_toplevel_is_minimized(toplevel));
	}
	if (toplevel->id == server->model.now.focus) {
		shale_focus_update_monitor(server);
	} else if (was_covered && toplevel == server->grabbed_toplevel &&
		   !server->model.now.windows[shale_id_row(toplevel->id)].covered) {
		/* The one in the hand comes out from below a fullscreen window, which took it. */
		shale_focus_toplevel(toplevel, shale_toplevel_surface(toplevel));
	} else if (had_focus) { /* it is below a fullscreen window there, which has it now */
		shale_refocus(server);
	}
}

void shale_floating_snap(struct shale_toplevel *toplevel, struct shale_half half) {
	struct shale_server *server = toplevel->server;
	const shale_id d = shale_placement_open_blank(server, half.monitor);
	if (d == 0 || !shale_toplevel_is_floating(toplevel)) {
		return;
	}
	/* The pointer took a part of it over the edge: its own box is all on the monitor. */
	const struct wlr_box own =
	    fit_box_to_bounds(toplevel->given, shale_subspace_layout_rect(server, d));
	if (shale_toplevel_monitor(server, toplevel) != half.monitor) {
		move_to_subspace(toplevel, d, own);
	}
	shale_events_changed_window(toplevel);
	shale_placement_set_box(toplevel, own);
	toplevel->rounded.edges = 0; /* its client draws in the middle */
	shale_window_set_snapped(&server->model, toplevel->id, true, half.side);
	shale_placement_place(toplevel);
}

void shale_floating_end_snap(struct shale_toplevel *toplevel) {
	if (shale_window_set_snapped(&toplevel->server->model, toplevel->id, false, SHALE_NORTH)) {
		shale_placement_place(toplevel);
	}
}

void shale_floating_update_subspace(struct shale_toplevel *toplevel) {
	if (!shale_toplevel_is_floating(toplevel)) {
		return;
	}
	struct shale_server *server = toplevel->server;
	const struct wlr_box box = toplevel->box, given = toplevel->given;
	double x = box.x + box.width / 2.0, y = box.y + box.height / 2.0;
	shale_id m = shale_monitor_at(server, x, y);
	if (m == 0) { /* its middle is on none: it leaves its monitor when no part is there */
		shale_id home = shale_toplevel_monitor(server, toplevel);
		struct wlr_box part = shale_monitor_visible_part(server, home, box);
		x = part.x + part.width / 2.0;
		y = part.y + part.height / 2.0;
		m = wlr_box_empty(&part) ? 0 : shale_monitor_at(server, x, y);
		if (m == 0 || m == home) {
			return;
		}
	}
	if (m == shale_toplevel_monitor(server, toplevel) &&
	    m != shale_subspace_monitor(server, shale_toplevel_subspace(toplevel))) {
		return; /* a guest here while its own monitor is away */
	}
	shale_id d = shale_subspace_at(server, x, y);
	d = d != 0 ? d : shale_placement_open_blank(server, m);
	if (d == 0 || shale_subspace_monitor(server, d) != m) {
		return;
	}
	if (!wlr_box_equal(&given, &toplevel->given)) {
		/* A workspace opened on the blank monitor, which pulled it back to its old one. */
		shale_toplevel_apply_outer_box_immediate(toplevel, given);
	}
	move_to_subspace(toplevel, d, given);
}
