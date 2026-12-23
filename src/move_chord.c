// SPDX-License-Identifier: BSD-2-Clause
/* Keyboard drag-and-drop for tiled windows. The first direction picks the
 * drop target the way pointer travel would, the second picks the zone on it
 * (an edge, or Space/Enter for the centre swap). Both stages show the same
 * preview rectangle as a pointer drag and commit through the shared drop. */
#include <scenefx/types/wlr_scene.h>
#include <xkbcommon/xkbcommon.h>

#include "geometry.h"
#include "shale.h"

static const enum shale_dir all_dirs[] = {DIR_WEST, DIR_SOUTH, DIR_NORTH, DIR_EAST};

static bool keysym_dir(xkb_keysym_t sym, enum shale_dir *dir) {
	switch (sym) {
	case XKB_KEY_h:
	case XKB_KEY_Left:
		*dir = DIR_WEST;
		return true;
	case XKB_KEY_j:
	case XKB_KEY_Down:
		*dir = DIR_SOUTH;
		return true;
	case XKB_KEY_k:
	case XKB_KEY_Up:
		*dir = DIR_NORTH;
		return true;
	case XKB_KEY_l:
	case XKB_KEY_Right:
		*dir = DIR_EAST;
		return true;
	default:
		return false;
	}
}

static enum shale_tiled_drop_zone dir_zone(enum shale_dir dir) {
	switch (dir) {
	case DIR_WEST:
		return SHALE_DROP_WEST;
	case DIR_EAST:
		return SHALE_DROP_EAST;
	case DIR_NORTH:
		return SHALE_DROP_NORTH;
	case DIR_SOUTH:
	default:
		return SHALE_DROP_SOUTH;
	}
}

static struct shale_toplevel *mover(struct shale_server *server) {
	struct shale_node *n = shale_tree_find_node(server, server->move_chord.node_id);
	return n != NULL ? n->client : NULL;
}

static char dir_key(enum shale_dir dir) {
	switch (dir) {
	case DIR_WEST:
		return 'h';
	case DIR_SOUTH:
		return 'j';
	case DIR_NORTH:
		return 'k';
	case DIR_EAST:
	default:
		return 'l';
	}
}

/* The letters of the hints. A lit cell is a scene rectangle, so it is sharp at each scale. */
#define GLYPH_ROWS 7
#define GLYPH_COLUMNS 5
#define GLYPH_CELL 2
#define BADGE_SIZE 30
#define BADGE_RADIUS 5
#define BADGE_BORDER 1

static const struct glyph {
	char key;
	const char *rows[GLYPH_ROWS];
} glyphs[] = {
    {'h', {"X....", "X....", "X.XX.", "XX..X", "X...X", "X...X", "X...X"}},
    {'j', {"...X.", ".....", "..XX.", "...X.", "...X.", "X..X.", ".XX.."}},
    {'k', {"X....", "X....", "X..X.", "X.X..", "XX...", "X.X..", "X..X."}},
    {'l', {".XX..", "..X..", "..X..", "..X..", "..X..", "..X..", ".XXX."}},
    {' ', {".....", ".....", ".....", ".....", "X...X", "X...X", "XXXXX"}},
};

static void clear_hints(struct shale_server *server) {
	if (server->move_chord.hints != NULL) {
		wlr_scene_node_destroy(&server->move_chord.hints->node);
		server->move_chord.hints = NULL;
	}
}

static struct wlr_scene_tree *hints_tree(struct shale_server *server) {
	clear_hints(server);
	server->move_chord.hints = wlr_scene_tree_create(shale_fx_layer(server, SHALE_FX_UI));
	if (server->move_chord.hints != NULL) {
		wlr_scene_node_raise_to_top(&server->move_chord.hints->node);
	}
	return server->move_chord.hints;
}

static void fill(struct wlr_scene_tree *tree, struct wlr_box box, int radius,
		 const float color[4]) {
	struct wlr_scene_rect *rect = wlr_scene_rect_create(tree, box.width, box.height, color);
	if (rect == NULL) {
		return;
	}
	rect->accepts_input = false;
	wlr_scene_rect_set_corner_radius(rect, radius);
	wlr_scene_node_set_position(&rect->node, box.x, box.y);
}

/* A rounded patch in the drag-preview colour, matching the preview itself. */
static void hint_fill(struct shale_server *server, struct shale_desktop *d, int radius,
		      struct wlr_box box, float alpha) {
	struct wlr_scene_tree *tree = server->move_chord.hints;
	if (tree == NULL || box.width < 1 || box.height < 1 || alpha <= 0) {
		return;
	}
	float color[4];
	shale_config_get_color_for_desktop(server, d, "pointer_move_preview_color", color);
	color[3] *= alpha;
	for (int i = 0; i < 3; i++) {
		color[i] *= color[3]; /* scene colours are premultiplied */
	}
	int shorter = box.width < box.height ? box.width : box.height;
	fill(tree, box, radius < shorter / 2 ? radius : shorter / 2, color);
}

/* Slide a span of `size` starting at `pos` inside [lo, lo + room). */
static int keep_inside(int pos, int size, int lo, int room) {
	if (size >= room) {
		return lo + (room - size) / 2;
	}
	if (pos < lo) {
		return lo;
	}
	if (pos + size > lo + room) {
		return lo + room - size;
	}
	return pos;
}

static void draw_glyph(struct wlr_scene_tree *tree, char key) {
	static const float color[4] = {1, 1, 1, 1};
	const int left = (BADGE_SIZE - GLYPH_COLUMNS * GLYPH_CELL) / 2;
	const int top = (BADGE_SIZE - GLYPH_ROWS * GLYPH_CELL) / 2;
	for (size_t i = 0; i < sizeof(glyphs) / sizeof(glyphs[0]); i++) {
		if (glyphs[i].key != key) {
			continue;
		}
		for (int cell = 0; cell < GLYPH_ROWS * GLYPH_COLUMNS; cell++) {
			int row = cell / GLYPH_COLUMNS, column = cell % GLYPH_COLUMNS;
			if (glyphs[i].rows[row][column] == 'X') {
				struct wlr_box lit = {left + column * GLYPH_CELL,
						      top + row * GLYPH_CELL, GLYPH_CELL,
						      GLYPH_CELL};
				fill(tree, lit, 0, color);
			}
		}
	}
}

/* The key badge, centred on (cx, cy) but kept inside `within` if given. */
static void badge(struct shale_server *server, int cx, int cy, const struct wlr_box *within,
		  char key) {
	static const float border[4] = {0.85f, 0.92f, 1, 1}, ground[4] = {0.04f, 0.05f, 0.06f, 1};
	if (server->move_chord.hints == NULL) {
		return;
	}
	struct wlr_scene_tree *tree = wlr_scene_tree_create(server->move_chord.hints);
	if (tree == NULL) {
		return;
	}
	struct wlr_box box = {0, 0, BADGE_SIZE, BADGE_SIZE};
	fill(tree, box, BADGE_RADIUS, border);
	fill(tree, box_inset(box, BADGE_BORDER), BADGE_RADIUS - BADGE_BORDER, ground);
	draw_glyph(tree, key);
	int x = cx - BADGE_SIZE / 2, y = cy - BADGE_SIZE / 2;
	if (within != NULL) {
		x = keep_inside(x, BADGE_SIZE, within->x, within->width);
		y = keep_inside(y, BADGE_SIZE, within->y, within->height);
	}
	wlr_scene_node_set_position(&tree->node, x, y);
	shale_output_schedule_all_frames(server);
}

static int desktop_radius(struct shale_server *server, struct shale_desktop *d) {
	int radius = shale_config_get_int_for_desktop(server, d, "corner.radius", 0);
	return radius > 0 ? radius : 0;
}

/* A short bar just inside the edge a key would drop onto. */
static struct wlr_box edge_bar(struct wlr_box r, enum shale_tiled_drop_zone zone) {
	const int thick = 6, inset = 12;
	int along_x = r.width / 3, along_y = r.height / 3;
	struct wlr_box b = {.x = r.x + (r.width - along_x) / 2,
			    .y = r.y + (r.height - along_y) / 2,
			    .width = along_x,
			    .height = along_y};
	switch (zone) {
	case SHALE_DROP_NORTH:
		b.y = r.y + inset;
		b.height = thick;
		break;
	case SHALE_DROP_SOUTH:
		b.y = r.y + r.height - inset - thick;
		b.height = thick;
		break;
	case SHALE_DROP_WEST:
		b.x = r.x + inset;
		b.width = thick;
		break;
	case SHALE_DROP_EAST:
		b.x = r.x + r.width - inset - thick;
		b.width = thick;
		break;
	case SHALE_DROP_CENTER:
		break;
	}
	return b;
}

/* Stage one: every window (or empty desktop) a direction key would pick. */
static void show_targets(struct shale_server *server, struct shale_toplevel *moving) {
	if (hints_tree(server) == NULL) {
		return;
	}
	for (size_t i = 0; i < sizeof(all_dirs) / sizeof(all_dirs[0]); i++) {
		struct shale_desktop *empty = NULL;
		struct shale_node *target =
		    shale_tree_drop_target_toward(server, moving, all_dirs[i], &empty);
		struct shale_desktop *d = empty;
		struct wlr_box box;
		float alpha = 0.12f;
		if (target != NULL) {
			d = shale_node_owning_desktop(server, target);
			box = target->rectangle;
			alpha = 0.2f;
		} else if (empty != NULL) {
			box = shale_desktop_layout_rect(empty);
		} else {
			continue;
		}
		hint_fill(server, d, desktop_radius(server, d), box, alpha);
		badge(server, box.x + box.width / 2, box.y + box.height / 2, NULL,
		      dir_key(all_dirs[i]));
	}
}

/* Stage two: a bar on each edge that would change the layout, plus the
 * swap badge in the centre preview. */
static void show_zones(struct shale_server *server, struct shale_toplevel *moving,
		       struct shale_node *target) {
	if (hints_tree(server) == NULL) {
		return;
	}
	/* Edge badges straddle their bar; keep them clear of the border so
	 * none pokes past the window. */
	struct shale_desktop *d = shale_node_owning_desktop(server, target);
	struct wlr_box r = target->rectangle;
	struct wlr_box inner = box_inset(r, shale_desktop_border_width(server, d));
	for (size_t i = 0; i < sizeof(all_dirs) / sizeof(all_dirs[0]); i++) {
		enum shale_tiled_drop_zone zone = dir_zone(all_dirs[i]);
		if (!shale_tree_can_move_toplevel_to_edge(server, moving, target, zone)) {
			continue;
		}
		struct wlr_box bar = edge_bar(target->rectangle, zone);
		hint_fill(server, d, bar.width < bar.height ? bar.width : bar.height, bar, 0.9f);
		badge(server, bar.x + bar.width / 2, bar.y + bar.height / 2, &inner,
		      dir_key(all_dirs[i]));
	}
	badge(server, r.x + r.width / 2, r.y + r.height / 2, NULL, ' ');
}

void shale_move_chord_cancel(struct shale_server *server) {
	if (!server->move_chord.active) {
		return;
	}
	clear_hints(server);
	server->move_chord = (struct shale_move_chord){0};
	shale_tiled_move_preview_end(server);
	shale_output_schedule_all_frames(server);
}

static bool select_target(struct shale_server *server, enum shale_dir dir) {
	struct shale_move_chord *chord = &server->move_chord;
	struct shale_toplevel *moving = mover(server);
	if (moving == NULL) {
		return false;
	}
	struct shale_desktop *empty = NULL;
	struct shale_node *target = shale_tree_drop_target_toward(server, moving, dir, &empty);
	if (target != NULL) {
		struct shale_desktop *d = shale_node_owning_desktop(server, target);
		struct wlr_box preview;
		struct wlr_box r = target->rectangle;
		/* A small centred patch reads as "this window" while leaving
		 * the edge bars and their badges clear. */
		preview.width = r.width / 8;
		preview.height = r.height / 8;
		if (preview.width < 1) {
			preview.width = 1;
		}
		if (preview.height < 1) {
			preview.height = 1;
		}
		preview.x = r.x + (r.width - preview.width) / 2;
		preview.y = r.y + (r.height - preview.height) / 2;
		chord->target_id = target->id;
		chord->target_desktop_id = 0;
		shale_tiled_move_preview_show(server, d, preview, false);
		show_zones(server, moving, target);
		return true;
	}
	if (empty != NULL) {
		double scale = shale_config_get_double_for_desktop(
		    server, empty, "pointer_move_preview_empty_scale", 0.72);
		chord->target_id = 0;
		chord->target_desktop_id = empty->id;
		struct wlr_box box =
		    shale_tiled_empty_drop_box(shale_desktop_layout_rect(empty), scale);
		shale_tiled_move_preview_show(server, empty, box, true);
		if (hints_tree(server) != NULL) {
			badge(server, box.x + box.width / 2, box.y + box.height / 2, NULL, ' ');
		}
		return true;
	}
	return false;
}

static void commit(struct shale_server *server, enum shale_tiled_drop_zone zone) {
	struct shale_move_chord chord = server->move_chord;
	struct shale_toplevel *moving = mover(server);
	shale_move_chord_cancel(server);
	if (moving == NULL) {
		return;
	}
	bool moved = false;
	if (chord.target_id != 0) {
		struct shale_node *target = shale_tree_find_node(server, chord.target_id);
		moved = target != NULL && shale_tree_drop_toplevel(server, moving, target, zone);
	} else {
		struct shale_desktop *dest =
		    shale_desktop_find_by_id(server, chord.target_desktop_id);
		moved = dest != NULL && shale_first_extrema(dest->root) == NULL &&
			shale_tree_move_toplevel_to_desktop(server, moving, dest);
	}
	if (moved) {
		shale_focus_moved_toplevel(server, moving);
	}
}

bool shale_move_chord_begin(struct shale_server *server, struct shale_toplevel *toplevel,
			    int first_dir, char *err, size_t errlen) {
	struct shale_node *n = toplevel != NULL ? toplevel->node : NULL;
	if (n == NULL || (n->state != NODE_TILED && n->state != NODE_PSEUDO_TILED) ||
	    shale_node_owning_desktop(server, n) == NULL) {
		snprintf(err, errlen, "chord moves need a tiled window");
		return false;
	}
	if (shale_input_is_modal(server) || server->cursor_mode != SHALE_CURSOR_PASSTHROUGH) {
		snprintf(err, errlen, "another modal interaction is active");
		return false;
	}
	shale_move_chord_cancel(server);
	shale_tiled_move_preview_begin(server);
	server->move_chord = (struct shale_move_chord){
	    .active = true,
	    .node_id = n->id,
	};
	if (first_dir >= 0 && !select_target(server, (enum shale_dir)first_dir)) {
		shale_move_chord_cancel(server);
		snprintf(err, errlen, "nothing to drop onto in that direction");
		return false;
	}
	if (first_dir < 0) {
		show_targets(server, toplevel);
	}
	return true;
}

bool shale_move_chord_handle_key(struct shale_server *server, xkb_keysym_t sym, bool released) {
	struct shale_move_chord *chord = &server->move_chord;
	if (!chord->active) {
		return false;
	}
	if (released) {
		return true;
	}
	if (mover(server) == NULL) {
		shale_move_chord_cancel(server);
		return false;
	}
	bool targeted = chord->target_id != 0 || chord->target_desktop_id != 0;
	enum shale_dir dir;
	if (sym == XKB_KEY_Escape) {
		shale_move_chord_cancel(server);
	} else if (keysym_dir(sym, &dir)) {
		/* Directions with no target and edges that would not change the
		 * layout are not offered (no badge), so they are ignored. */
		if (!targeted) {
			select_target(server, dir);
		} else if (chord->target_id == 0 ||
			   shale_tree_can_move_toplevel_to_edge(
			       server, mover(server),
			       shale_tree_find_node(server, chord->target_id), dir_zone(dir))) {
			commit(server, dir_zone(dir));
		}
	} else if (sym == XKB_KEY_space || sym == XKB_KEY_Return || sym == XKB_KEY_KP_Enter) {
		if (targeted) {
			commit(server, SHALE_DROP_CENTER);
		} else {
			shale_move_chord_cancel(server);
		}
	} else if (sym == XKB_KEY_BackSpace && targeted) {
		chord->target_id = 0;
		chord->target_desktop_id = 0;
		shale_tiled_move_preview_hide(server);
		show_targets(server, mover(server));
	}
	/* Modifiers and unrelated keys stay inside the mode. */
	return true;
}
