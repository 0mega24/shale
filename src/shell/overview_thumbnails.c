// SPDX-License-Identifier: BSD-2-Clause
/* The workspaces in the Overview: each one is a small copy of its monitor, with the wallpaper. */
#include <limits.h>
#include <math.h>
#include <stdlib.h>
#include <string.h>

#include "base/geometry.h"
#include "overview_cards.h"
#include "overview_layout.h"

#define PANEL_RADIUS 16

/* A part of the wallpaper. */
struct picture {
	struct wl_list link;
	struct wlr_scene_buffer *copy;
	struct wlr_box box; /* on the monitor */
};

bool shale_overview_wants_thumbnails(const struct shale_server *server) {
	return strcmp(server->overview.style, "workspaces") == 0;
}

struct fx_corner_radii shale_overview_corners(struct wlr_box box, struct wlr_box limits,
					      int radius) {
	bool left = box.x >= limits.x, top = box.y >= limits.y;
	bool right = box.x + box.width <= limits.x + limits.width;
	bool bottom = box.y + box.height <= limits.y + limits.height;
	return corner_radii_new(left && top ? radius : 0, right && top ? radius : 0,
				right && bottom ? radius : 0, left && bottom ? radius : 0);
}

struct picture_ctx {
	struct shale_overview_thumbnail *thumbnail;
	bool failed;
};

static void add_picture(struct wlr_scene_buffer *source, int x, int y, void *data) {
	struct picture_ctx *ctx = data;
	struct shale_overview_thumbnail *thumbnail = ctx->thumbnail;
	if (source->buffer == NULL) {
		return;
	}
	struct wlr_box box = {x, y, source->dst_width, source->dst_height}, part;
	if (box.width == 0 || box.height == 0) {
		box.width = source->buffer->width;
		box.height = source->buffer->height;
	}
	if (!wlr_box_intersection(&part, &box, &thumbnail->monitor)) {
		return;
	}
	struct wlr_scene_buffer *copy = wlr_scene_buffer_create(thumbnail->tree, NULL);
	if (copy == NULL) {
		ctx->failed = true;
		return;
	}
	wlr_scene_buffer_set_filter_mode(copy, WLR_SCALE_FILTER_BILINEAR);
	wlr_scene_buffer_set_transfer_function(copy, source->transfer_function);
	wlr_scene_buffer_set_primaries(copy, source->primaries);
	wlr_scene_buffer_set_source_box(copy, &source->src_box);
	wlr_scene_buffer_set_transform(copy, source->transform);
	wlr_scene_buffer_set_opaque_region(copy, fx_buffer_opaque(source));
	shale_scene_buffer_copy_buffer(copy, source, NULL);
	struct picture *picture = shale_xcalloc(1, sizeof(*picture));
	picture->copy = copy;
	picture->box = box;
	picture->box.x -= thumbnail->monitor.x;
	picture->box.y -= thumbnail->monitor.y;
	wl_list_insert(thumbnail->pictures.prev, &picture->link);
}

static void thumbnail_free(struct shale_server *server,
			   struct shale_overview_thumbnail *thumbnail) {
	struct shale_overview_card *card;
	wl_list_for_each(card, &server->overview.cards, link) {
		if (card->thumbnail == thumbnail) {
			card->thumbnail = NULL;
		}
	}
	struct picture *picture, *tmp;
	wl_list_for_each_safe(picture, tmp, &thumbnail->pictures, link) {
		free(picture);
	}
	wlr_scene_node_destroy(&thumbnail->tree->node);
	wl_list_remove(&thumbnail->link);
	free(thumbnail);
}

void shale_overview_thumbnails_free(struct shale_server *server) {
	struct shale_overview_thumbnail *thumbnail, *tmp;
	wl_list_for_each_safe(thumbnail, tmp, &server->overview.thumbnails, link) {
		thumbnail_free(server, thumbnail);
	}
}

/* shortcut: the wallpaper is the one of the open; an animated one stands still on the thumbnails.
 */
/* NOLINTNEXTLINE(bugprone-easily-swappable-parameters) */
static bool add_thumbnail(struct shale_server *server, shale_id monitor, uint32_t subspace_id) {
	struct wlr_scene_tree *parent =
	    subspace_id == 0 ? server->overview.backdrop_tree : server->overview.thumbnail_tree;
	struct wlr_scene_tree *tree = wlr_scene_tree_create(parent);
	if (tree == NULL) {
		return false;
	}
	struct shale_overview_thumbnail *thumbnail = shale_xcalloc(1, sizeof(*thumbnail));
	wl_list_init(&thumbnail->pictures);
	wl_list_insert(server->overview.thumbnails.prev, &thumbnail->link);
	thumbnail->tree = tree;
	thumbnail->subspace_id = subspace_id;
	thumbnail->monitor_id = monitor;
	thumbnail->monitor = shale_monitor_box(server, monitor);
	thumbnail->target = thumbnail->away = thumbnail->transition_from = thumbnail->current =
	    thumbnail->monitor;
	thumbnail->fresh = thumbnail->seen = true;
	const float dark[4] = {0.1f, 0.1f, 0.1f, 1.0f}, black[4] = {0.0f, 0.0f, 0.0f, 1.0f};
	thumbnail->ground = wlr_scene_rect_create(tree, 1, 1, subspace_id == 0 ? black : dark);
	struct picture_ctx ctx = {.thumbnail = thumbnail};
	wlr_scene_node_for_each_buffer(&shale_fx_layer(server, SHALE_FX_BACKGROUND)->node,
				       add_picture, &ctx);
	return thumbnail->ground != NULL && !ctx.failed;
}

static struct shale_overview_thumbnail *find_thumbnail(struct shale_server *server,
						       shale_id monitor, uint32_t subspace_id) {
	struct shale_overview_thumbnail *thumbnail;
	const struct wlr_box box = shale_monitor_box(server, monitor);
	wl_list_for_each(thumbnail, &server->overview.thumbnails, link) {
		if (thumbnail->subspace_id == subspace_id && thumbnail->monitor_id == monitor &&
		    wlr_box_equal(&thumbnail->monitor, &box)) {
			return thumbnail;
		}
	}
	return NULL;
}

/* At the end of the list, so that the list gets the order of these calls. */
static bool keep_thumbnail(struct shale_server *server, shale_id monitor, uint32_t subspace_id) {
	struct shale_overview_thumbnail *thumbnail = find_thumbnail(server, monitor, subspace_id);
	if (thumbnail == NULL) {
		return add_thumbnail(server, monitor, subspace_id);
	}
	thumbnail->seen = true;
	wl_list_remove(&thumbnail->link);
	wl_list_insert(server->overview.thumbnails.prev, &thumbnail->link);
	return true;
}

static bool has_card(struct shale_server *server, shale_id subspace) {
	struct shale_overview_card *card;
	wl_list_for_each(card, &server->overview.cards, link) {
		if (card->subspace_id == subspace) {
			return true;
		}
	}
	return false;
}

/* The empty workspace to drop a window on: the first one after the last that has a window. */
static shale_id find_free(struct shale_server *server, shale_id monitor) {
	shale_id found = 0;
	bool after_window = true;
	shale_for_each_subspace(subspace, server, monitor) {
		bool empty = !has_card(server, subspace);
		if (empty && after_window) {
			found = subspace;
		}
		after_window = !empty;
	}
	return found;
}

static bool update_monitor_thumbnails(struct shale_server *server, shale_id monitor) {
	bool only_shown = strcmp(server->overview.filter, "current-workspace") == 0;
	bool all = shale_config_get_bool(server, "overview.empty_workspaces", false);
	/* While it closes, what is there flies away. */
	bool closing = server->overview.phase == SHALE_OVERVIEW_CLOSING;
	shale_id free_one = find_free(server, monitor);
	if (!keep_thumbnail(server, monitor, 0)) {
		return false;
	}
	if (!shale_overview_wants_thumbnails(server)) {
		return true; /* the cards are in rows, on the wallpaper alone */
	}
	shale_for_each_subspace(subspace, server, monitor) {
		bool wanted =
		    shale_subspace_shown(server, subspace) ||
		    (!only_shown && (all || subspace == free_one || has_card(server, subspace))) ||
		    (closing && find_thumbnail(server, monitor, subspace) != NULL);
		if (wanted && !keep_thumbnail(server, monitor, subspace)) {
			return false;
		}
	}
	return true;
}

bool shale_overview_thumbnails_update(struct shale_server *server) {
	struct shale_overview_thumbnail *thumbnail, *tmp;
	wl_list_for_each(thumbnail, &server->overview.thumbnails, link) {
		thumbnail->seen = false;
	}
	bool wanted = strcmp(server->overview.style, "switcher") != 0;
	shale_for_each_monitor(monitor, server) {
		if (wanted && shale_overview_uses_monitor(server, monitor) &&
		    !update_monitor_thumbnails(server, monitor)) {
			return false;
		}
	}
	wl_list_for_each_safe(thumbnail, tmp, &server->overview.thumbnails, link) {
		if (!thumbnail->seen) {
			thumbnail_free(server, thumbnail);
		}
	}
	return true;
}

static struct shale_overview_rect to_rect(struct wlr_box box) {
	return (struct shale_overview_rect){box.x, box.y, box.width, box.height};
}

static struct wlr_box to_box(struct shale_overview_rect rect) {
	return (struct wlr_box){rect.x, rect.y, rect.width, rect.height};
}

/* The place on the thumbnail of a box on its monitor. A scale for each side: the size of the
 * thumbnail is whole pixels, and what fills the monitor fills the thumbnail. */
static struct wlr_box on_thumbnail(const struct shale_overview_thumbnail *thumbnail,
				   struct wlr_box thumbnail_box, struct wlr_box box) {
	double sx = (double)thumbnail_box.width / thumbnail->monitor.width;
	double sy = (double)thumbnail_box.height / thumbnail->monitor.height;
	int left = (int)lround((box.x - thumbnail->monitor.x) * sx);
	int top = (int)lround((box.y - thumbnail->monitor.y) * sy);
	int right = (int)lround((box.x + box.width - thumbnail->monitor.x) * sx);
	int bottom = (int)lround((box.y + box.height - thumbnail->monitor.y) * sy);
	return (struct wlr_box){thumbnail_box.x + left, thumbnail_box.y + top,
				max_int(right - left, 1), max_int(bottom - top, 1)};
}

/* Where the window is. When it has another place than at its last picture, that place counts. */
struct wlr_box shale_overview_window_box(struct shale_server *server,
					 const struct shale_overview_card *card) {
	struct shale_toplevel *toplevel = shale_overview_card_window(server, card);
	struct wlr_box rest = card->rest;
	if (toplevel != NULL && shale_toplevel_subspace(toplevel) != 0) {
		rest = box_inset(toplevel->box, shale_toplevel_border_width(toplevel));
	}
	return wlr_box_equal(&rest, &card->rest) ? card->source : rest;
}

/* A maximized tile is at its place in the layout, as large as its picture fits there. */
static struct wlr_box rest_place(struct shale_server *server,
				 const struct shale_overview_card *card, struct wlr_box box) {
	struct shale_toplevel *toplevel = shale_overview_card_window(server, card);
	if (toplevel == NULL || !shale_toplevel_is_tiled(toplevel) ||
	    !shale_toplevel_is_maximized(toplevel)) {
		return box;
	}
	const struct wlr_box cell =
	    box_inset(shale_toplevel_tile_box(toplevel), shale_toplevel_border_width(toplevel));
	double scale = fmin((double)cell.width / box.width, (double)cell.height / box.height);
	const struct wlr_box small = {.width = positive_or_one((int)lround(box.width * scale)),
				      .height = positive_or_one((int)lround(box.height * scale))};
	return box_center_in(small, cell);
}

/* A layout that is larger than its subspace is on the thumbnail as a whole, so it is smaller. */
static struct wlr_box fit_all(struct shale_server *server, const struct shale_overview_card *card,
			      struct wlr_box box) {
	const struct shale_toplevel *toplevel = shale_overview_card_window(server, card);
	struct shale_box all, view;
	if (toplevel == NULL || shale_toplevel_is_floating(toplevel) ||
	    shale_toplevel_is_fullscreen(toplevel) ||
	    !shale_subspace_find_part(&server->model, card->subspace_id, card->monitor_id, &all,
				      &view)) {
		return box;
	}
	double scale = fmin((double)view.width / all.width, (double)view.height / all.height);
	double x =
	    view.x + (view.width - all.width * scale) / 2; /* in the middle of the thumbnail */
	double y = view.y + (view.height - all.height * scale) / 2;
	if (scale >= 1) { /* where it is, but not over an edge */
		scale = 1;
		x = fmax(fmin(all.x, view.x + view.width - all.width), view.x);
		y = fmax(fmin(all.y, view.y + view.height - all.height), view.y);
	}
	int left = (int)lround(x + (box.x - all.x) * scale);
	int right = (int)lround(x + (box.x + box.width - all.x) * scale);
	int top = (int)lround(y + (box.y - all.y) * scale);
	int bottom = (int)lround(y + (box.y + box.height - all.y) * scale);
	return (struct wlr_box){left, top, right - left, bottom - top};
}

/* The windows are where they are on the monitor. When one covers another, all are spread. */
static void arrange_cards(struct shale_server *server,
			  const struct shale_overview_thumbnail *thumbnail) {
	size_t count = 0;
	struct shale_overview_card *card;
	wl_list_for_each(card, &server->overview.cards, link) {
		count += card->subspace_id == thumbnail->subspace_id;
	}
	if (count == 0) {
		return;
	}
	struct shale_overview_card **cards = (struct shale_overview_card **)shale_xcalloc(
	    count, sizeof(struct shale_overview_card *));
	struct shale_overview_layout_item *items = shale_xcalloc(count, sizeof(*items));
	size_t i = 0;
	bool covers = false;
	wl_list_for_each(card, &server->overview.cards, link) {
		if (card->subspace_id != thumbnail->subspace_id) {
			continue;
		}
		const struct wlr_box now = shale_overview_window_box(server, card);
		const struct wlr_box box = rest_place(server, card, now);
		card->away = on_thumbnail(thumbnail, thumbnail->away, now);
		card->target = fit_all(server, card, box);
		for (size_t j = 0; j < i; j++) {
			struct wlr_box common;
			covers = covers ||
				 wlr_box_intersection(&common, &cards[j]->target, &card->target);
		}
		cards[i] = card;
		items[i++] = (struct shale_overview_layout_item){.id = card->window_id,
								 .source = to_rect(box)};
	}
	int gap = clamp_int(shale_config_get_int(server, "overview.inner_gap", 20), 0, 4096);
	const struct shale_overview_layout_options options = {
	    .bounds = to_rect(thumbnail->target),
	    .outer_gap = gap,
	    .inner_gap = gap / 2,
	    .max_card_scale = (double)thumbnail->target.width / thumbnail->monitor.width,
	};
	bool spread = covers && shale_overview_layout_spread(items, count, &options);
	for (i = 0; i < count; i++) {
		cards[i]->target =
		    spread ? to_box(items[i].target)
			   : on_thumbnail(thumbnail, thumbnail->target, cards[i]->target);
		cards[i]->thumbnail = thumbnail;
	}
	free((void *)cards);
	free(items);
}

static bool is_workspace_of(const struct shale_overview_thumbnail *thumbnail, shale_id monitor) {
	return thumbnail->monitor_id == monitor && thumbnail->subspace_id != 0;
}

/* The one in the middle: what the user chose, until the monitor shows another workspace. */
static void update_center(struct shale_server *server, shale_id monitor) {
	shale_id here = shale_monitor_subspace(server, monitor);
	struct shale_overview_thumbnail *thumbnail, *first = NULL, *chosen = NULL, *came = NULL;
	wl_list_for_each(thumbnail, &server->overview.thumbnails, link) {
		if (!is_workspace_of(thumbnail, monitor)) {
			continue;
		}
		bool shown = here != 0 && thumbnail->subspace_id == here;
		first = first == NULL ? thumbnail : first;
		chosen = thumbnail->centered ? thumbnail : chosen;
		came = shown && !thumbnail->shown ? thumbnail : came;
		thumbnail->shown = shown;
	}
	chosen = chosen == NULL ? first : chosen;
	struct shale_overview_thumbnail *center = came != NULL ? came : chosen;
	wl_list_for_each(thumbnail, &server->overview.thumbnails, link) {
		if (is_workspace_of(thumbnail, monitor)) {
			thumbnail->centered = thumbnail == center;
		}
	}
}

static void arrange_monitor(struct shale_server *server, shale_id monitor) {
	size_t count = 0, center = 0, shown = 0;
	struct shale_overview_thumbnail *thumbnail;
	update_center(server, monitor);
	wl_list_for_each(thumbnail, &server->overview.thumbnails, link) {
		if (is_workspace_of(thumbnail, monitor)) {
			center = thumbnail->centered ? count : center;
			shown = thumbnail->shown ? count : shown;
			count++;
		}
	}
	if (count == 0) {
		return;
	}
	const struct wlr_box all = shale_monitor_box(server, monitor);
	struct wlr_box area = all;
	shale_id here = shale_monitor_subspace(server, monitor);
	if (here != 0) {
		area = shale_subspace_layout_rect(server, here);
	}
	const struct shale_overview_strip strip = {
	    .bounds = to_rect(area),
	    .width = all.width,
	    .height = all.height,
	    .outer_gap = clamp_int(shale_config_get_int(server, "overview.outer_gap", 32), 0, 4096),
	    .gap = clamp_int(shale_config_get_int(server, "overview.workspace_gap", 32), 0, 4096),
	    .label_height = clamp_int(
		shale_config_get_int(server, "overview.workspace_label_height", 40), 0, 4096),
	    .min_scale =
		clamp_double(shale_config_get_double(server, "overview.min_scale", 0.5), 0.05, 1.0),
	    .vertical = strcmp(shale_config_get(server, "overview.direction"), "vertical") == 0,
	};
	struct shale_overview_rect *rects = shale_xcalloc(count, sizeof(*rects));
	double scale = shale_overview_layout_strip(rects, count, center, &strip);
	int gap = (int)lround(strip.gap / scale), i = 0;
	wl_list_for_each(thumbnail, &server->overview.thumbnails, link) {
		if (!is_workspace_of(thumbnail, monitor)) {
			continue;
		}
		struct wlr_box box = to_box(rects[i]);
		thumbnail->target = box;
		int left = area.x + strip.outer_gap;
		thumbnail->label =
		    strip.vertical
			? (struct wlr_box){left, box.y, max_int(box.x - strip.gap / 2 - left, 0),
					   box.height}
			: (struct wlr_box){box.x, box.y - strip.label_height, box.width,
					   strip.label_height};
		/* The same line at full size, with the shown workspace on the monitor. */
		thumbnail->away = thumbnail->monitor;
		int steps = i - (int)shown;
		if (strip.vertical) {
			thumbnail->away.y += steps * (thumbnail->monitor.height + gap);
		} else {
			thumbnail->away.x += steps * (thumbnail->monitor.width + gap);
		}
		if (thumbnail->fresh) {
			thumbnail->current =
			    server->overview.active ? thumbnail->target : thumbnail->away;
			thumbnail->fresh = false;
		}
		thumbnail->transition_from = thumbnail->current;
		arrange_cards(server, thumbnail);
		i++;
	}
	free(rects);
}

void shale_overview_thumbnails_arrange(struct shale_server *server) {
	struct shale_overview_card *card;
	wl_list_for_each(card, &server->overview.cards, link) {
		card->thumbnail = NULL;
	}
	shale_for_each_monitor(monitor, server) {
		if (shale_overview_uses_monitor(server, monitor)) {
			arrange_monitor(server, monitor);
		}
	}
}

/* Where another monitor touches this one, a gap is between what is cut off on both sides. */
static void update_limits(struct shale_server *server, struct shale_overview_thumbnail *thumbnail) {
	const struct wlr_box *box = &thumbnail->monitor;
	int gap = clamp_int(shale_config_get_int(server, "overview.outer_gap", 32), 0, 4096) / 2;
	gap = thumbnail->subspace_id == 0 ? 0 : (int)lround(gap * server->overview.shown);
	int left = 0, top = 0, right = 0, bottom = 0;
	thumbnail->touches = false;
	shale_for_each_monitor(other, server) {
		const struct wlr_box all = shale_monitor_box(server, other), *next = &all;
		if (other == thumbnail->monitor_id || !shale_overview_uses_monitor(server, other)) {
			continue;
		}
		bool beside = next->y < box->y + box->height && box->y < next->y + next->height;
		bool stacked = next->x < box->x + box->width && box->x < next->x + next->width;
		left = beside && next->x + next->width == box->x ? gap : left;
		right = beside && box->x + box->width == next->x ? gap : right;
		top = stacked && next->y + next->height == box->y ? gap : top;
		bottom = stacked && box->y + box->height == next->y ? gap : bottom;
		thumbnail->touches = thumbnail->touches || beside || stacked;
	}
	thumbnail->limits = (struct wlr_box){box->x + left, box->y + top, box->width - left - right,
					     box->height - top - bottom};
}

static void place(struct shale_overview_thumbnail *thumbnail) {
	if (wlr_box_equal(&thumbnail->placed, &thumbnail->current) &&
	    wlr_box_equal(&thumbnail->placed_limits, &thumbnail->limits)) {
		return; /* no damage at rest */
	}
	thumbnail->placed = thumbnail->current;
	thumbnail->placed_limits = thumbnail->limits;
	struct wlr_box visible;
	bool shown = wlr_box_intersection(&visible, &thumbnail->current, &thumbnail->limits);
	wlr_scene_node_set_enabled(&thumbnail->tree->node, shown);
	if (!shown) {
		return;
	}
	wlr_scene_node_set_position(&thumbnail->tree->node, visible.x, visible.y);
	double scale = (double)thumbnail->current.width / thumbnail->monitor.width;
	/* A thumbnail at full size is the monitor itself, which has no round corners. */
	int radius = (int)lround(PANEL_RADIUS * clamp_double((1.0 - scale) * 4.0, 0.0, 1.0));
	struct fx_corner_radii corners =
	    shale_overview_corners(thumbnail->current, thumbnail->limits, radius);
	wlr_scene_rect_set_size(thumbnail->ground, visible.width, visible.height);
	fx_rect_set_corner_radii(thumbnail->ground, corners);
	struct picture *picture;
	wl_list_for_each(picture, &thumbnail->pictures, link) {
		struct wlr_box box = picture->box;
		box.x += thumbnail->monitor.x;
		box.y += thumbnail->monitor.y;
		box = on_thumbnail(thumbnail, thumbnail->current, box);
		int x = box.x - visible.x, y = box.y - visible.y;
		shale_scene_buffer_restore_clip(picture->copy);
		wlr_scene_node_set_position(&picture->copy->node, x, y);
		wlr_scene_buffer_set_dest_size(picture->copy, box.width, box.height);
		shale_scene_buffer_set_corner_clip(
		    picture->copy, &(struct wlr_box){-x, -y, visible.width, visible.height}, NULL,
		    corners);
	}
}

void shale_overview_thumbnails_place(struct shale_server *server, double progress) {
	struct shale_overview_thumbnail *thumbnail;
	bool closing = server->overview.phase == SHALE_OVERVIEW_CLOSING;
	wl_list_for_each(thumbnail, &server->overview.thumbnails, link) {
		thumbnail->current =
		    lerp_box(thumbnail->transition_from,
			     closing ? thumbnail->away : thumbnail->target, progress);
		update_limits(server, thumbnail);
		place(thumbnail);
	}
}

struct shale_overview_thumbnail *shale_overview_thumbnail_at(struct shale_server *server, double x,
							     double y) {
	struct shale_overview_thumbnail *thumbnail;
	wl_list_for_each(thumbnail, &server->overview.thumbnails, link) {
		if (thumbnail->subspace_id != 0 &&
		    wlr_box_contains_point(&thumbnail->current, x, y) &&
		    wlr_box_contains_point(&thumbnail->limits, x, y)) {
			return thumbnail;
		}
	}
	return NULL;
}

static bool center_on(struct shale_server *server, struct shale_overview_thumbnail *chosen) {
	if (chosen->centered) {
		return false;
	}
	struct shale_overview_thumbnail *thumbnail;
	wl_list_for_each(thumbnail, &server->overview.thumbnails, link) {
		if (thumbnail->monitor_id == chosen->monitor_id) {
			thumbnail->centered = thumbnail == chosen;
		}
	}
	return shale_overview_arrange(server, true);
}

bool shale_overview_center(struct shale_server *server, uint32_t subspace_id) {
	struct shale_overview_thumbnail *thumbnail;
	wl_list_for_each(thumbnail, &server->overview.thumbnails, link) {
		if (thumbnail->subspace_id == subspace_id && subspace_id != 0) {
			return center_on(server, thumbnail);
		}
	}
	return false;
}

/* NOLINTNEXTLINE(bugprone-easily-swappable-parameters) */
bool shale_overview_step(struct shale_server *server, shale_id monitor, int direction) {
	struct shale_overview_thumbnail *thumbnail, *before = NULL;
	bool passed = false;
	wl_list_for_each(thumbnail, &server->overview.thumbnails, link) {
		if (!is_workspace_of(thumbnail, monitor)) {
			continue;
		}
		if (passed) {
			return center_on(server, thumbnail);
		}
		if (thumbnail->centered && direction < 0) {
			return before != NULL && center_on(server, before);
		}
		passed = thumbnail->centered;
		before = thumbnail;
	}
	return false;
}
