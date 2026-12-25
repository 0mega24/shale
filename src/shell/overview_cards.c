// SPDX-License-Identifier: BSD-2-Clause
#include <limits.h>
#include <math.h>
#include <stdlib.h>
#include <string.h>
#include <wlr/types/wlr_xdg_toplevel_icon_v1.h>

#include "base/geometry.h"
#include "overview_cards.h"
#include "render/fx/scene.h"

struct shale_overview_buffer {
	struct wl_list link;
	struct wlr_scene_buffer *scene_buffer;
	int x, y, width, height;
	struct wlr_fbox source; /* of the window: the copy can be cut at the edge of its monitor */
	int buffer_width, buffer_height;
	struct fx_corner_radii corners;
};

static void set_content(struct wlr_scene_buffer *copy, struct wlr_scene_buffer *source,
			const pixman_region32_t *damage) {
	shale_scene_buffer_share_texture(copy, false);
	shale_scene_buffer_copy_buffer(copy, source, damage);
	shale_scene_buffer_share_texture(copy, true);
}

static void card_buffers_clear(struct shale_overview_card *card) {
	struct shale_overview_buffer *buffer, *tmp;
	wl_list_for_each_safe(buffer, tmp, &card->buffers, link) {
		shale_scene_buffer_share_texture(buffer->scene_buffer, false);
		wl_list_remove(&buffer->link);
		free(buffer);
	}
	if (card->preview != NULL) {
		wlr_scene_node_destroy(&card->preview->node);
		card->preview = NULL;
	}
}

struct shale_toplevel *shale_overview_card_window(struct shale_server *server,
						  const struct shale_overview_card *card) {
	return shale_placement_window(server, card->window_id);
}

/* A window that is gone has the id 0, and so has a card without one. */
static bool shows_window(const struct shale_overview_card *card,
			 const struct shale_toplevel *toplevel) {
	return toplevel->id != 0 && card->window_id == toplevel->id;
}

void shale_overview_forget_window(struct shale_toplevel *toplevel) {
	struct shale_overview_card *card;
	wl_list_for_each(card, &toplevel->server->overview.cards, link) {
		if (shows_window(card, toplevel)) {
			shale_toplevel_demand(toplevel, -1);
			card->window_id = 0;
		}
	}
}

void shale_overview_card_free(struct shale_server *server, struct shale_overview_card *card) {
	struct shale_toplevel *toplevel = shale_overview_card_window(server, card);
	if (toplevel != NULL) {
		shale_toplevel_demand(toplevel, -1);
	}
	card_buffers_clear(card);
	if (card->tree != NULL) {
		wlr_scene_node_destroy(&card->tree->node);
	}
	pixman_region32_fini(&card->damage);
	free(card);
}

/* A card shows all of a window, also what the edge of its monitor cuts off. */
static struct shale_whole_buffer whole_of(struct wlr_scene_buffer *source) {
	struct shale_whole_buffer whole;
	if (!shale_scene_buffer_get_whole(source, &whole)) {
		whole.box = (struct wlr_box){source->node.x, source->node.y, source->dst_width,
					     source->dst_height};
		whole.source = source->src_box;
		whole.corners = fx_buffer_corners(source);
	}
	if (whole.box.width <= 0 && source->buffer != NULL) {
		whole.box.width = source->buffer->width;
	}
	if (whole.box.height <= 0 && source->buffer != NULL) {
		whole.box.height = source->buffer->height;
	}
	return whole;
}

static bool is_on(struct wlr_scene_node *node) {
	struct shale_whole_buffer whole;
	return node->enabled ||
	       (node->type == WLR_SCENE_NODE_BUFFER &&
		shale_scene_buffer_get_whole(wlr_scene_buffer_from_node(node), &whole));
}

/* What the client says about the pixels is of the cropped buffer. */
static void copy_opaque(struct wlr_scene_buffer *copy, struct wlr_scene_buffer *source) {
	struct shale_whole_buffer whole;
	pixman_region32_t none;
	pixman_region32_init(&none);
	fx_buffer_set_opaque(
	    copy, shale_scene_buffer_get_whole(source, &whole) ? &none : fx_buffer_opaque(source));
	pixman_region32_fini(&none);
}

static void copy_scene_buffer(struct shale_overview_card *card, struct wlr_scene_buffer *source,
			      struct shale_ipoint pos) {
	const struct shale_whole_buffer whole = whole_of(source);
	int x = pos.x + whole.box.x, y = pos.y + whole.box.y;
	if (source->buffer == NULL) {
		return;
	}
	struct shale_overview_buffer *record = shale_xcalloc(1, sizeof(*record));
	struct wlr_scene_buffer *copy = wlr_scene_buffer_create(card->preview, NULL);
	if (copy == NULL) {
		card->capture_failed = true;
		free(record);
		return;
	}
	int w = whole.box.width, h = whole.box.height;
	wlr_scene_buffer_set_dest_size(copy, w, h);
	copy_opaque(copy, source);
	/* Not the live opacity: a hide animation leaves it at 0. The card has its own. */
	wlr_scene_buffer_set_opacity(copy, 1.0f);
	wlr_scene_buffer_set_filter_mode(copy, source->filter_mode);
	wlr_scene_buffer_set_transfer_function(copy, source->transfer_function);
	wlr_scene_buffer_set_primaries(copy, source->primaries);
	wlr_scene_buffer_set_source_box(copy, &whole.source);
	wlr_scene_buffer_set_transform(copy, source->transform);
	set_content(copy, source, NULL);
	fx_buffer_set_corner_radii(copy, whole.corners);
	record->scene_buffer = copy;
	record->x = x;
	record->y = y;
	record->width = w;
	record->height = h;
	record->source = whole.source;
	record->buffer_width = source->buffer->width;
	record->buffer_height = source->buffer->height;
	record->corners = whole.corners;
	/* Without the invisible margins of the client: the captured buffer is cropped already. */
	wl_list_insert(card->buffers.prev, &record->link);
	if (!card->have_bounds) {
		card->min_x = x;
		card->min_y = y;
		card->max_x = x + w;
		card->max_y = y + h;
		card->have_bounds = true;
	} else {
		if (x < card->min_x) {
			card->min_x = x;
		}
		if (y < card->min_y) {
			card->min_y = y;
		}
		if (x + w > card->max_x) {
			card->max_x = x + w;
		}
		if (y + h > card->max_y) {
			card->max_y = y + h;
		}
	}
}

static void capture_node(struct shale_overview_card *card, struct wlr_scene_node *node, int x,
			 int y, bool root) {
	if (!root && !is_on(node)) {
		return;
	}
	if (node->type == WLR_SCENE_NODE_BUFFER) {
		copy_scene_buffer(card, wlr_scene_buffer_from_node(node),
				  (struct shale_ipoint){x, y});
		return;
	}
	if (node->type != WLR_SCENE_NODE_TREE) {
		return;
	}
	x += node->x;
	y += node->y;
	struct wlr_scene_tree *tree = wlr_scene_tree_from_node(node);
	struct wlr_scene_node *child;
	wl_list_for_each(child, &tree->children, link) {
		capture_node(card, child, x, y, false);
	}
}

/* New content in the scene buffers that the card has. False: the window has another form now. */
static bool update_card_node(struct shale_server *server, struct shale_overview_card *card,
			     struct wlr_scene_node *node, struct shale_ipoint parent,
			     struct wl_list **next) {
	if (node->type == WLR_SCENE_NODE_TREE) {
		const struct shale_ipoint pos = {parent.x + node->x, parent.y + node->y};
		struct wlr_scene_node *child;
		wl_list_for_each(child, &wlr_scene_tree_from_node(node)->children, link) {
			if (is_on(child) && !update_card_node(server, card, child, pos, next)) {
				return false;
			}
		}
		return true;
	}
	if (node->type != WLR_SCENE_NODE_BUFFER) {
		return true;
	}
	struct wlr_scene_buffer *source = wlr_scene_buffer_from_node(node);
	if (source->buffer == NULL) {
		return true;
	}
	if (*next == &card->buffers) {
		return false;
	}
	struct shale_overview_buffer *record = wl_container_of(*next, record, link);
	struct wlr_scene_buffer *copy = record->scene_buffer;
	const struct shale_whole_buffer whole = whole_of(source);
	if (record->x + card->min_x != parent.x + whole.box.x ||
	    record->y + card->min_y != parent.y + whole.box.y || record->width != whole.box.width ||
	    record->height != whole.box.height || copy->transform != source->transform ||
	    copy->filter_mode != source->filter_mode ||
	    copy->transfer_function != source->transfer_function ||
	    copy->primaries != source->primaries ||
	    !wlr_fbox_equal(&record->source, &whole.source) ||
	    record->buffer_width != source->buffer->width ||
	    record->buffer_height != source->buffer->height ||
	    !fx_corner_radii_eq(record->corners, whole.corners)) {
		return false;
	}
	server->perf.card_textures += copy->buffer != source->buffer;
	copy_opaque(copy, source);
	bool part = card->drawn == source && !card->all_drawn;
	set_content(copy, source, part ? &card->damage : NULL);
	*next = record->link.next;
	return true;
}

static void forget_drawn(struct shale_overview_card *card) {
	pixman_region32_clear(&card->damage);
	card->drawn = NULL;
	card->all_drawn = false;
}

bool shale_overview_card_update(struct shale_server *server, struct shale_overview_card *card,
				struct shale_toplevel *toplevel) {
	struct wl_list *next = card->buffers.next;
	card->dirty = !update_card_node(server, card, &toplevel->scene_tree->node,
					(struct shale_ipoint){0, 0}, &next) ||
		      next != &card->buffers;
	forget_drawn(card);
	return !card->dirty;
}

bool shale_overview_card_capture(struct shale_overview_card *card,
				 struct shale_toplevel *toplevel) {
	card_buffers_clear(card);
	wl_list_init(&card->buffers);
	card->preview = wlr_scene_tree_create(card->tree);
	if (card->preview == NULL) {
		return false;
	}
	card->have_bounds = false;
	card->capture_failed = false;
	capture_node(card, &toplevel->scene_tree->node, 0, 0, true);
	if (card->capture_failed) {
		return false;
	}
	card->rest = box_inset(toplevel->box, shale_toplevel_border_width(toplevel));
	if (!card->have_bounds) { /* no picture yet, as an X11 window after a reset of the GPU */
		card->min_x = card->rest.x;
		card->min_y = card->rest.y;
		card->max_x = card->rest.x + max_int(card->rest.width, 1);
		card->max_y = card->rest.y + max_int(card->rest.height, 1);
	}
	card->source = (struct wlr_box){card->min_x, card->min_y, card->max_x - card->min_x,
					card->max_y - card->min_y};
	struct shale_overview_buffer *buffer;
	wl_list_for_each(buffer, &card->buffers, link) {
		buffer->x -= card->min_x;
		buffer->y -= card->min_y;
	}
	wlr_scene_node_place_below(&card->preview->node, &card->dim->node);
	card->placed = (struct wlr_box){0};
	card->minimized = shale_toplevel_is_minimized(toplevel);
	card->dirty = false;
	return true;
}

static bool app_matches(struct shale_toplevel *toplevel, const char *app_id) {
	if (app_id == NULL) {
		return true;
	}
	const char *candidate = shale_toplevel_app_id(toplevel);
	return candidate != NULL && strcmp(candidate, app_id) == 0;
}

/* Takes one character off the text. The same for each case of a letter, 0 at the end. A client can
 * give text that is not UTF-8: then it is some other character. */
static uint32_t take_letter(const char **text) {
	uint32_t c = (unsigned char)*(*text)++;
	int more = (c >= 0xc0) + (c >= 0xe0) + (c >= 0xf0);
	if (more > 0) {
		c &= 0x3fu >> more;
	}
	for (; more > 0 && (**text & 0xc0) == 0x80; more--) {
		c = c << 6 | (**text & 0x3f);
		(*text)++;
	}
	/* xkbcommon has the simple case mappings of Unicode. Up and down: both σ and ς have Σ. */
	xkb_keysym_t letter = xkb_keysym_to_lower(xkb_keysym_to_upper(xkb_utf32_to_keysym(c)));
	return letter != XKB_KEY_NoSymbol ? xkb_keysym_to_utf32(letter) : c;
}

static bool starts_with(const char *text, const char *part) {
	while (*part != '\0') {
		if (*text == '\0' || take_letter(&part) != take_letter(&text)) {
			return false;
		}
	}
	return true;
}

static bool has_text(const char *text, const char *part) {
	if (text == NULL) {
		return false;
	}
	for (; *text != '\0'; take_letter(&text)) {
		if (starts_with(text, part)) {
			return true;
		}
	}
	return false;
}

static bool is_found(struct shale_toplevel *toplevel, const char *search) {
	return search[0] == '\0' || has_text(shale_toplevel_title(toplevel), search) ||
	       has_text(shale_toplevel_app_id(toplevel), search);
}

/* What can change while there is a card. */
static void card_update(struct shale_overview_card *card, shale_id subspace,
			struct shale_toplevel *toplevel, bool found) {
	card->seen = true;
	card->found = found;
	card->subspace_id = subspace;
	card->monitor_id = shale_subspace_monitor(toplevel->server, subspace);
	card->corner_radius = shale_toplevel_effective_corner_radius(toplevel);
	/* A column that ends at the edge of its monitor would come from the next one. */
	const struct wlr_box shown = shale_toplevel_shown_box(toplevel);
	card->source_visible =
	    toplevel->scene_tree->node.enabled && wlr_box_equal(&shown, &toplevel->box);
	card->minimized = shale_toplevel_is_minimized(toplevel);
}

/* From the bottom: the shadow, the border and the mark, the blur, the content, what dims it. */
static bool create_nodes(struct shale_overview_card *card) {
	const float none[4] = {0};
	card->shadow = fx_shadow_create(card->tree, 1, 1, 0, 1.0f, none);
	card->border = wlr_scene_rect_create(card->tree, 1, 1, none);
	card->highlight = wlr_scene_rect_create(card->tree, 1, 1, none);
	card->blur = fx_blur_create(card->tree, 1, 1);
	card->dim = wlr_scene_rect_create(card->tree, 1, 1, none);
	card->icon = wlr_scene_buffer_create(card->tree, NULL);
	if (card->shadow == NULL || card->border == NULL || card->highlight == NULL ||
	    card->blur == NULL || card->dim == NULL || card->icon == NULL) {
		return false;
	}
	wlr_scene_node_set_enabled(&card->highlight->node, false);
	return true;
}

void shale_overview_card_add(struct shale_overview_collect *ctx, struct shale_toplevel *toplevel) {
	struct shale_server *server = ctx->server;
	if (ctx->failed || toplevel == NULL || toplevel->scene_tree == NULL ||
	    shale_placement_is_scratchpad(toplevel) || toplevel->hidden_with != 0 ||
	    !app_matches(toplevel, ctx->app_id)) {
		return;
	}
	bool found = is_found(toplevel, server->overview.search);
	if (!found && !ctx->keep_all) {
		return;
	}
	struct shale_overview_card *card;
	wl_list_for_each(card, &server->overview.cards, link) {
		if (shows_window(card, toplevel)) {
			/* The order is that of a new Overview, also when a card comes back. */
			wl_list_remove(&card->link);
			wl_list_insert(server->overview.cards.prev, &card->link);
			card_update(card, ctx->subspace, toplevel, found);
			return;
		}
	}
	card = shale_xcalloc(1, sizeof(*card));
	wl_list_init(&card->buffers);
	pixman_region32_init(&card->damage);
	card_update(card, ctx->subspace, toplevel, found);
	card->tree = wlr_scene_tree_create(server->overview.scene_tree);
	if (card->tree == NULL || !create_nodes(card) ||
	    !shale_overview_card_capture(card, toplevel)) {
		shale_overview_card_free(server, card);
		ctx->failed = true;
		return;
	}
	wl_list_insert(server->overview.cards.prev, &card->link);
	card->window_id = toplevel->id;
	shale_private_mark(&card->private_mark, &card->tree->node, toplevel->privacy);
	shale_toplevel_demand(toplevel, 1);
}

void shale_overview_mark_private(struct shale_server *server, struct shale_toplevel *toplevel) {
	struct shale_overview_card *card;
	wl_list_for_each(card, &server->overview.cards, link) {
		if (shows_window(card, toplevel)) {
			shale_private_mark(&card->private_mark, &card->tree->node,
					   toplevel->privacy);
		}
	}
}

/* A ring around a box: nothing of it shows through the content of a transparent window. */
static void place_ring(struct wlr_scene_rect *rect, struct wlr_box inner, int width, int radius,
		       const struct wlr_box *limits) {
	struct wlr_box outer = box_inset(inner, -width), ring = outer;
	if (limits != NULL && !wlr_box_intersection(&ring, &outer, limits)) {
		width = 0;
	}
	wlr_scene_node_set_enabled(&rect->node, width > 0);
	if (width <= 0) {
		return;
	}
	wlr_scene_node_set_position(&rect->node, ring.x, ring.y);
	wlr_scene_rect_set_size(rect, ring.width, ring.height);
	fx_rect_set_corner_radii(
	    rect, shale_overview_corners(outer, limits != NULL ? *limits : outer, radius + width));
	fx_rect_set_clipped_region(
	    rect, (struct clipped_region){
		      .corners = corner_radii_all(radius),
		      .area = {inner.x - ring.x, inner.y - ring.y, inner.width, inner.height},
		  });
}

static void place_content(struct shale_overview_card *card, struct wlr_box box,
			  struct wlr_box visible) {
	if (wlr_box_equal(&card->placed, &box) && wlr_box_equal(&card->placed_visible, &visible)) {
		return; /* no damage at rest */
	}
	card->placed = box;
	card->placed_visible = visible;
	double sx = (double)box.width / card->source.width;
	double sy = (double)box.height / card->source.height;
	double corner_scale = sx < sy ? sx : sy;
	struct shale_overview_buffer *buffer;
	wl_list_for_each(buffer, &card->buffers, link) {
		int x = (int)lround(buffer->x * sx);
		int y = (int)lround(buffer->y * sy);
		int w = clamp_int((int)lround(buffer->width * sx), 1, INT_MAX);
		int h = clamp_int((int)lround(buffer->height * sy), 1, INT_MAX);
		shale_scene_buffer_restore_clip(buffer->scene_buffer);
		wlr_scene_node_set_position(&buffer->scene_buffer->node, x, y);
		wlr_scene_buffer_set_dest_size(buffer->scene_buffer, w, h);
		fx_buffer_set_corner_radii(
		    buffer->scene_buffer,
		    corner_radii_new((int)lround(buffer->corners.top_left * corner_scale),
				     (int)lround(buffer->corners.top_right * corner_scale),
				     (int)lround(buffer->corners.bottom_right * corner_scale),
				     (int)lround(buffer->corners.bottom_left * corner_scale)));
		if (!wlr_box_equal(&visible, &box)) {
			shale_scene_buffer_set_corner_clip(
			    buffer->scene_buffer,
			    &(struct wlr_box){visible.x - box.x - x, visible.y - box.y - y,
					      visible.width, visible.height},
			    NULL, fx_buffer_corners(buffer->scene_buffer));
		}
	}
	wlr_scene_node_set_position(&card->preview->node, box.x, box.y);
}

/* The copy of the surface that fills the window: the blur looks at what of it is transparent. */
static struct wlr_scene_buffer *find_content(const struct shale_overview_card *card) {
	struct shale_overview_buffer *buffer;
	wl_list_for_each(buffer, &card->buffers, link) {
		if (buffer->width == card->source.width && buffer->height == card->source.height) {
			return buffer->scene_buffer;
		}
	}
	return NULL;
}

#define NOT_FOUND_DARK 0.6

/* The color with black over it, for a premultiplied one. */
static void darken(float color[4], double dark, bool solid) {
	for (int i = 0; i < 3; i++) {
		color[i] *= (float)(1.0 - dark);
	}
	if (!solid) {
		color[3] = (float)(1.0 - (1.0 - color[3]) * (1.0 - dark));
	}
}

struct card_place {
	struct wlr_box box, visible;
	const struct wlr_box *limits; /* NULL: none */
	double scale, opacity;	      /* the opacity has that of the window */
	double dark;		      /* a window that the search does not find */
	int radius;
};

int shale_overview_selection_width(struct shale_server *server) {
	return clamp_int(shale_config_get_int(server, "overview.selection_width", 4), 1, 32);
}

/* What shale draws around and over the window, at the scale of the card. */
static void place_effects(struct shale_overview_card *card, struct shale_toplevel *toplevel,
			  const struct card_place *place) {
	struct shale_server *server = toplevel->server;
	bool focused = shale_toplevel_is_focused(server, toplevel);
	bool urgent = (toplevel->flags & SHALE_WINDOW_FLAG_URGENT) != 0;
	bool cut = !wlr_box_equal(&place->visible, &place->box);
	int width = shale_toplevel_border_width(toplevel);
	width = width > 0 ? max_int((int)lround(width * place->scale), 1) : 0;
	struct fx_paint paint = shale_toplevel_border_paint(toplevel, focused, urgent);
	shale_paint_apply_opacity(&paint, place->opacity);
	for (int i = 0; i < paint.count; i++) {
		darken(paint.colors[i], place->dark, true);
	}
	fx_rect_set_paint(card->border, &paint);
	float color[4];
	place_ring(card->border, place->box, width, place->radius, place->limits);

	struct wlr_box outer = box_inset(place->box, -width);
	/* A shadow cannot be cut, and it would lie on the next monitor. */
	bool shadow = shale_toplevel_effective_shadow(toplevel) &&
		      !(cut && card->thumbnail != NULL && card->thumbnail->touches);
	wlr_scene_node_set_enabled(&card->shadow->node, shadow);
	if (shadow) {
		shale_toplevel_place_shadow(toplevel, card->shadow, outer,
					    corner_radii_all(place->radius + width), place->scale,
					    place->opacity);
	}

	struct fx_corner_radii corners = shale_overview_corners(
	    place->box, place->limits != NULL ? *place->limits : place->box, place->radius);
	wlr_scene_node_set_position(&card->blur->node, place->visible.x, place->visible.y);
	fx_blur_set_size(card->blur, place->visible.width, place->visible.height);
	fx_blur_set_corner_radii(card->blur, corners);
	shale_fx_blur_picture_update(card->blur, toplevel, find_content(card), place->scale,
				     place->opacity);

	shale_toplevel_dim_color(toplevel, focused, urgent, color);
	scene_rect_color_apply_opacity(color, place->opacity);
	darken(color, place->dark, false);
	wlr_scene_node_set_position(&card->dim->node, place->visible.x, place->visible.y);
	wlr_scene_rect_set_size(card->dim, place->visible.width, place->visible.height);
	fx_rect_set_corner_radii(card->dim, corners);
	wlr_scene_rect_set_color(card->dim, color);

	/* The mark comes with the Overview: at the start and the end the card is the window. */
	int mark = 0;
	if (card == server->overview.selected) {
		mark = (int)lround(shale_overview_selection_width(server) * server->overview.shown);
	}
	shale_config_get_color(server, "overview.selection_color", color);
	wlr_scene_rect_set_color(card->highlight, color);
	place_ring(card->highlight, outer, mark, place->radius + width, place->limits);
}

static void place_icon(struct shale_overview_card *card, struct shale_toplevel *toplevel,
		       struct wlr_box box, double opacity) {
	struct wlr_buffer *picture = NULL;
	if (toplevel->icon != NULL && !wl_list_empty(&toplevel->icon->buffers)) {
		struct wlr_xdg_toplevel_icon_v1_buffer *icon =
		    wl_container_of(toplevel->icon->buffers.next, icon, link);
		picture = icon->buffer;
	}
	if (card->icon->buffer != picture) {
		wlr_scene_buffer_set_buffer(card->icon, picture);
	}
	int size = clamp_int(box.width < box.height ? box.width : box.height, 1, 32);
	wlr_scene_buffer_set_dest_size(card->icon, size, size);
	wlr_scene_node_set_position(&card->icon->node, box.x, box.y + box.height - size);
	wlr_scene_buffer_set_opacity(card->icon, (float)opacity);
}

void shale_overview_card_apply_box(struct shale_server *server, struct shale_overview_card *card,
				   struct wlr_box box, double opacity) {
	box.width = max_int(box.width, 1);
	box.height = max_int(box.height, 1);
	card->current = box;
	struct shale_toplevel *toplevel = shale_overview_card_window(server, card);
	struct card_place place = {.box = box, .visible = box, .opacity = opacity};
	bool dragged = server->overview.dragging && card == server->overview.pressed;
	if (card->thumbnail != NULL && !dragged) {
		place.limits = &card->thumbnail->limits;
	}
	bool shown =
	    place.limits == NULL || wlr_box_intersection(&place.visible, &box, place.limits);
	wlr_scene_node_set_enabled(&card->tree->node, shown);
	if (!shown) {
		return;
	}
	place_content(card, box, place.visible);
	if (toplevel == NULL || shale_toplevel_subspace(toplevel) == 0) {
		return; /* it is closed, and the next frame takes the card away */
	}
	place.opacity = clamp_double(opacity * shale_toplevel_effective_opacity(toplevel), 0, 1);
	struct shale_overview_buffer *buffer;
	wl_list_for_each(buffer, &card->buffers, link) {
		wlr_scene_buffer_set_opacity(buffer->scene_buffer, (float)place.opacity);
	}
	place.scale = (double)box.width / card->source.width;
	place.radius = clamp_int((int)lround(card->corner_radius * place.scale), 0,
				 (box.width < box.height ? box.width : box.height) / 2);
	place.dark = card->found ? 0.0 : NOT_FOUND_DARK * server->overview.shown;
	place_effects(card, toplevel, &place);
	place_icon(card, toplevel, box, opacity * server->overview.shown * (1.0 - place.dark));
}

struct shown_ctx {
	struct shale_server *server;
	struct timespec now;
};

static void surface_shown(struct wlr_surface *surface, int sx, int sy, void *data) {
	struct shown_ctx *ctx = data;
	(void)sx;
	(void)sy;
	wlr_surface_send_frame_done(surface, &ctx->now);
	shale_pacing_shown(ctx->server, surface);
}

static void window_shown(struct shale_server *server, struct shale_toplevel *toplevel) {
	struct shown_ctx ctx = {.server = server};
	clock_gettime(CLOCK_MONOTONIC, &ctx.now);
	struct wlr_surface *surface = shale_toplevel_surface(toplevel);
	if (surface != NULL) {
		wlr_surface_for_each_surface(surface, surface_shown, &ctx);
	}
}

static int show_hidden(void *data) {
	struct shale_server *server = data;
	server->overview.preview_armed = false;
	server->overview.preview_ms = shale_now_msec();
	struct shale_overview_card *card;
	wl_list_for_each(card, &server->overview.cards, link) {
		struct shale_toplevel *toplevel = shale_overview_card_window(server, card);
		if (toplevel != NULL && toplevel->scene_tree != NULL &&
		    !toplevel->scene_tree->node.enabled) {
			window_shown(server, toplevel);
		}
	}
	return 0;
}

/* Hidden windows draw for the Overview alone, so overview.card_fps limits them. */
static void arm_previews(struct shale_server *server) {
	struct shale_overview *overview = &server->overview;
	if (overview->preview_armed) {
		return;
	}
	if (overview->preview_timer == NULL) {
		overview->preview_timer = wl_event_loop_add_timer(
		    wl_display_get_event_loop(server->wl_display), show_hidden, server);
	}
	int fps = shale_config_get_int(server, "overview.card_fps", 30);
	uint32_t interval = (uint32_t)((999 + fps) / fps),
		 since = shale_now_msec() - overview->preview_ms;
	overview->preview_armed = true;
	wl_event_source_timer_update(overview->preview_timer,
				     since < interval ? (int)(interval - since) : 1);
}

/* The scene paces only what shows on a monitor, but the Overview can cover a window, and has cards
 * of hidden ones. A frame of the monitor with the card is the time to go on: at rest there is none.
 */
void shale_overview_send_frame_done(struct shale_output *output) {
	struct shale_server *server = output->server;
	if (!server->overview.active || output->monitor == 0) {
		return;
	}
	struct shale_overview_card *card;
	wl_list_for_each(card, &server->overview.cards, link) {
		struct shale_toplevel *toplevel = shale_overview_card_window(server, card);
		if (card->monitor_id != output->monitor || toplevel == NULL ||
		    toplevel->scene_tree == NULL) {
			continue;
		}
		if (toplevel->scene_tree->node.enabled) {
			window_shown(server, toplevel);
		} else {
			arm_previews(server);
		}
	}
}

bool shale_overview_shows(struct shale_server *server, struct wlr_surface *surface) {
	struct shale_overview_card *card;
	if (!server->overview.active) {
		return false;
	}
	surface = wlr_surface_get_root_surface(surface);
	wl_list_for_each(card, &server->overview.cards, link) {
		struct shale_toplevel *toplevel = shale_overview_card_window(server, card);
		if (toplevel != NULL && shale_toplevel_surface(toplevel) == surface) {
			return true;
		}
	}
	return false;
}
