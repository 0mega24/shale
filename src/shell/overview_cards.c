// SPDX-License-Identifier: BSD-2-Clause
#include <limits.h>
#include <math.h>
#include <scenefx/types/fx/clipped_region.h>
#include <stdlib.h>
#include <string.h>
#include <wlr/types/wlr_xdg_toplevel_icon_v1.h>

#include "base/geometry.h"
#include "overview_cards.h"

struct shale_overview_buffer {
	struct wl_list link;
	struct wlr_scene_buffer *scene_buffer;
	int x, y, width, height;
	float opacity;
	struct fx_corner_radii corners;
	struct wlr_box clip;
};

static void set_content(struct wlr_scene_buffer *copy, struct wlr_scene_buffer *source) {
	shale_scene_buffer_share_texture(copy, false);
	shale_scene_buffer_copy_buffer(copy, source);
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

/* The window unmaps: its id ends. The card goes at the next rebuild. */
void shale_overview_forget_window(struct shale_toplevel *toplevel) {
	struct shale_overview_card *card;
	wl_list_for_each(card, &toplevel->server->overview.cards, link) {
		if (card->window_id == toplevel->id) {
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
	free(card);
}

static void copy_scene_buffer(struct shale_overview_card *card, struct wlr_scene_buffer *source,
			      struct shale_ipoint pos) {
	int x = pos.x, y = pos.y;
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
	int w = source->dst_width > 0 ? source->dst_width : source->buffer->width;
	int h = source->dst_height > 0 ? source->dst_height : source->buffer->height;
	wlr_scene_buffer_set_dest_size(copy, w, h);
	wlr_scene_buffer_set_opaque_region(copy, &source->opaque_region);
	/* Ignore the source's live opacity: hidden-subspace toplevels have it
	 * permanently baked to 0 by their hide animation, and the overview has
	 * its own opacity animation (source_visible fade, open/close
	 * transitions) layered on top in shale_overview_card_apply_box(). Capturing at full
	 * opacity keeps those independent. */
	wlr_scene_buffer_set_opacity(copy, 1.0f);
	wlr_scene_buffer_set_filter_mode(copy, source->filter_mode);
	wlr_scene_buffer_set_transfer_function(copy, source->transfer_function);
	wlr_scene_buffer_set_primaries(copy, source->primaries);
	wlr_scene_buffer_set_source_box(copy, &source->src_box);
	wlr_scene_buffer_set_transform(copy, source->transform);
	set_content(copy, source);
	wlr_scene_buffer_set_corner_radii(copy, source->corners);
	record->scene_buffer = copy;
	record->x = x;
	record->y = y;
	record->width = w;
	record->height = h;
	record->opacity = 1.0f;
	record->corners = source->corners;
	/* Captured buffer is already cropped. */
	record->clip = (struct wlr_box){0};
	struct wlr_box bounds = {.width = w, .height = h};
	if (!wlr_box_empty(&record->clip) &&
	    !wlr_box_intersection(&bounds, &bounds, &record->clip)) {
		wlr_scene_node_destroy(&copy->node);
		free(record);
		return;
	}
	/* Invisible CSD margins must not enlarge the preview layout. */
	x += bounds.x;
	y += bounds.y;
	w = bounds.width;
	h = bounds.height;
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
	if (!root && !node->enabled) {
		return;
	}
	x += node->x;
	y += node->y;
	if (node->type == WLR_SCENE_NODE_BUFFER) {
		copy_scene_buffer(card, wlr_scene_buffer_from_node(node),
				  (struct shale_ipoint){x, y});
		return;
	}
	if (node->type != WLR_SCENE_NODE_TREE) {
		return;
	}
	struct wlr_scene_tree *tree = wlr_scene_tree_from_node(node);
	struct wlr_scene_node *child;
	wl_list_for_each(child, &tree->children, link) {
		capture_node(card, child, x, y, false);
	}
}

/* New content in the scene buffers that the card has. False: the window has another form now. */
static bool refresh_node(struct shale_server *server, struct shale_overview_card *card,
			 struct wlr_scene_node *node, struct shale_ipoint parent,
			 struct wl_list **next) {
	struct shale_ipoint pos = {parent.x + node->x, parent.y + node->y};
	if (node->type == WLR_SCENE_NODE_TREE) {
		struct wlr_scene_node *child;
		wl_list_for_each(child, &wlr_scene_tree_from_node(node)->children, link) {
			if (child->enabled && !refresh_node(server, card, child, pos, next)) {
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
	int w = source->dst_width > 0 ? source->dst_width : source->buffer->width;
	int h = source->dst_height > 0 ? source->dst_height : source->buffer->height;
	if (record->x + card->min_x != pos.x || record->y + card->min_y != pos.y ||
	    record->width != w || record->height != h || copy->transform != source->transform ||
	    copy->filter_mode != source->filter_mode ||
	    copy->transfer_function != source->transfer_function ||
	    copy->primaries != source->primaries ||
	    !wlr_fbox_equal(&copy->src_box, &source->src_box) ||
	    !fx_corner_radii_eq(record->corners, source->corners)) {
		return false;
	}
	server->perf.card_textures += copy->buffer != source->buffer;
	wlr_scene_buffer_set_opaque_region(copy, &source->opaque_region);
	set_content(copy, source);
	*next = record->link.next;
	return true;
}

bool shale_overview_card_refresh(struct shale_server *server, struct shale_overview_card *card,
				 struct shale_toplevel *toplevel) {
	struct wl_list *next = card->buffers.next;
	card->dirty = !refresh_node(server, card, &toplevel->scene_tree->node,
				    (struct shale_ipoint){0, 0}, &next) ||
		      next != &card->buffers;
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
	if (card->capture_failed || !card->have_bounds) {
		return false;
	}
	card->source = (struct wlr_box){card->min_x, card->min_y, card->max_x - card->min_x,
					card->max_y - card->min_y};
	struct shale_overview_buffer *buffer;
	wl_list_for_each(buffer, &card->buffers, link) {
		buffer->x -= card->min_x;
		buffer->y -= card->min_y;
	}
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

void shale_overview_card_add(struct shale_overview_collect *ctx, struct shale_toplevel *toplevel) {
	if (ctx->failed || toplevel == NULL || toplevel->scene_tree == NULL ||
	    toplevel->scratchpad_entry != NULL || toplevel->hidden_with != 0 ||
	    !app_matches(toplevel, ctx->app_id) ||
	    !is_found(toplevel, ctx->server->overview.search)) {
		return;
	}
	struct shale_overview_card *card;
	wl_list_for_each(card, &ctx->server->overview.cards, link) {
		if (card->window_id == toplevel->id) {
			card->seen = true;
			/* The order is that of a new Overview, also when a card comes back. */
			wl_list_remove(&card->link);
			wl_list_insert(ctx->server->overview.cards.prev, &card->link);
			card->subspace_id = ctx->subspace->id;
			card->monitor_id = ctx->subspace->monitor->id;
			card->corner_radius = shale_toplevel_effective_corner_radius(toplevel);
			return;
		}
	}
	card = shale_xcalloc(1, sizeof(*card));
	wl_list_init(&card->buffers);
	card->subspace_id = ctx->subspace->id;
	card->monitor_id = ctx->subspace->monitor->id;
	card->corner_radius = shale_toplevel_effective_corner_radius(toplevel);
	card->seen = true;
	card->source_visible = toplevel->scene_tree->node.enabled;
	card->tree = wlr_scene_tree_create(ctx->server->overview.scene_tree);
	if (card->tree == NULL) {
		shale_overview_card_free(ctx->server, card);
		ctx->failed = true;
		return;
	}
	float shadow_color[4] = {0.0f, 0.0f, 0.0f, 0.55f};
	card->shadow = wlr_scene_shadow_create(card->tree, 1, 1, 12, 18.0f, shadow_color);
	card->highlight = wlr_scene_rect_create(card->tree, 1, 1, (float[4]){0});
	if (card->shadow == NULL || card->highlight == NULL ||
	    !shale_overview_card_capture(card, toplevel)) {
		shale_overview_card_free(ctx->server, card);
		ctx->failed = true;
		return;
	}
	card->icon = wlr_scene_buffer_create(card->tree, NULL);
	wlr_scene_node_set_enabled(&card->highlight->node, false);
	wl_list_insert(ctx->server->overview.cards.prev, &card->link);
	card->window_id = toplevel->id;
	shale_private_mark(&card->private_mark, &card->tree->node, toplevel->is_private);
	shale_toplevel_demand(toplevel, 1);
}

void shale_overview_mark_private(struct shale_server *server, struct shale_toplevel *toplevel) {
	struct shale_overview_card *card;
	wl_list_for_each(card, &server->overview.cards, link) {
		if (card->window_id == toplevel->id) {
			shale_private_mark(&card->private_mark, &card->tree->node,
					   toplevel->is_private);
		}
	}
}

void shale_overview_card_apply_box(struct shale_server *server, struct shale_overview_card *card,
				   struct wlr_box box, double opacity) {
	if (box.width < 1) {
		box.width = 1;
	}
	if (box.height < 1) {
		box.height = 1;
	}
	card->current = box;
	const struct shale_toplevel *toplevel = shale_overview_card_window(server, card);
	struct wlr_buffer *icon_buffer = NULL;
	if (toplevel != NULL && toplevel->icon != NULL &&
	    !wl_list_empty(&toplevel->icon->buffers)) {
		struct wlr_xdg_toplevel_icon_v1_buffer *icon =
		    wl_container_of(toplevel->icon->buffers.next, icon, link);
		icon_buffer = icon->buffer;
	}
	if (card->icon) {
		if (card->icon->buffer != icon_buffer) {
			wlr_scene_buffer_set_buffer(card->icon, icon_buffer);
		}
		int size = clamp_int(box.width < box.height ? box.width : box.height, 1, 32);
		wlr_scene_buffer_set_dest_size(card->icon, size, size);
		wlr_scene_node_set_position(&card->icon->node, box.x, box.y + box.height - size);
		wlr_scene_buffer_set_opacity(card->icon, (float)opacity);
		wlr_scene_node_raise_to_top(&card->icon->node);
	}
	double sx = (double)box.width / card->source.width;
	double sy = (double)box.height / card->source.height;
	struct shale_overview_buffer *buffer;
	wl_list_for_each(buffer, &card->buffers, link) {
		int x = (int)lround(buffer->x * sx);
		int y = (int)lround(buffer->y * sy);
		int w = clamp_int((int)lround(buffer->width * sx), 1, INT_MAX);
		int h = clamp_int((int)lround(buffer->height * sy), 1, INT_MAX);
		shale_scene_buffer_restore_clip(buffer->scene_buffer);
		wlr_scene_node_set_position(&buffer->scene_buffer->node, x, y);
		wlr_scene_buffer_set_dest_size(buffer->scene_buffer, w, h);

		double corner_scale = sx < sy ? sx : sy;
		wlr_scene_buffer_set_corner_radii(
		    buffer->scene_buffer,
		    corner_radii_new((int)lround(buffer->corners.top_left * corner_scale),
				     (int)lround(buffer->corners.top_right * corner_scale),
				     (int)lround(buffer->corners.bottom_right * corner_scale),
				     (int)lround(buffer->corners.bottom_left * corner_scale)));
		if (!wlr_box_empty(&buffer->clip)) {
			int left = (int)lround((buffer->x + buffer->clip.x) * sx);
			int top = (int)lround((buffer->y + buffer->clip.y) * sy);
			shale_scene_buffer_set_corner_clip(
			    buffer->scene_buffer,
			    &(struct wlr_box){
				.x = left - x,
				.y = top - y,
				.width =
				    clamp_int((int)lround(buffer->clip.width * sx), 1, INT_MAX),
				.height =
				    clamp_int((int)lround(buffer->clip.height * sy), 1, INT_MAX),
			    },
			    buffer->scene_buffer->corners);
		}
		wlr_scene_buffer_set_opacity(
		    buffer->scene_buffer, (float)clamp_double(buffer->opacity * opacity, 0.0, 1.0));
	}
	wlr_scene_node_set_position(&card->preview->node, box.x, box.y);
	int border = clamp_int(shale_config_get_int(server, "overview.selection_width", 4), 1, 32);
	int radius =
	    clamp_int((int)lround(card->corner_radius * (box.width / (double)card->source.width)),
		      0, (box.width < box.height ? box.width : box.height) / 2);
	wlr_scene_rect_set_size(card->highlight, box.width + border * 2, box.height + border * 2);
	wlr_scene_rect_set_corner_radius(card->highlight, radius + border);
	/* A ring: nothing of it shows through the content of a transparent window. */
	wlr_scene_rect_set_clipped_region(card->highlight,
					  (struct clipped_region){
					      .corners = corner_radii_all(radius),
					      .area = {border, border, box.width, box.height},
					  });
	wlr_scene_node_set_position(&card->highlight->node, box.x - border, box.y - border);
	wlr_scene_shadow_set_size(card->shadow, box.width, box.height);
	wlr_scene_shadow_set_corner_radius(card->shadow, radius);
	wlr_scene_node_set_position(&card->shadow->node, box.x, box.y);
	float shadow_color[4] = {0.0f, 0.0f, 0.0f, (float)(0.55 * opacity)};
	wlr_scene_shadow_set_color(card->shadow, shadow_color);
	float selection[4];
	shale_config_get_color(server, "overview.selection_color", selection);
	scene_rect_color_apply_opacity(selection, opacity);
	wlr_scene_rect_set_color(card->highlight, selection);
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

/* Hidden windows draw for the Overview alone, so preview.max_fps limits them. */
static void arm_previews(struct shale_server *server) {
	struct shale_overview *overview = &server->overview;
	if (overview->preview_armed) {
		return;
	}
	if (overview->preview_timer == NULL) {
		overview->preview_timer = wl_event_loop_add_timer(
		    wl_display_get_event_loop(server->wl_display), show_hidden, server);
	}
	int fps = shale_config_get_int(server, "preview.max_fps", 30);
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
	if (!server->overview.active || output->monitor == NULL) {
		return;
	}
	struct shale_overview_card *card;
	wl_list_for_each(card, &server->overview.cards, link) {
		struct shale_toplevel *toplevel = shale_overview_card_window(server, card);
		if (card->monitor_id != output->monitor->id || toplevel == NULL ||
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
