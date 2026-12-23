// SPDX-License-Identifier: BSD-2-Clause
#define _GNU_SOURCE /* strcasestr */
#include <ctype.h>
#include <limits.h>
#include <linux/input-event-codes.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <scenefx/types/fx/clipped_region.h>
#include <scenefx/types/wlr_scene.h>
#include <wlr/types/wlr_buffer.h>
#include <wlr/util/log.h>
#include <xkbcommon/xkbcommon.h>

#include <wlr/types/wlr_xdg_toplevel_icon_v1.h>
#include "geometry.h"
#include "ipc.h"
#include "overview_layout.h"

#define ALL_RECORDS (SHALE_EVENTS_FOCUS | SHALE_EVENTS_CARDS | SHALE_EVENTS_OVERVIEW)
#define DEFAULT_ACTION "node -f {}"

struct shale_overview_buffer {
	struct wl_list link;
	struct wlr_scene_buffer *scene_buffer;
	int x, y, width, height;
	float opacity;
	struct fx_corner_radii corners;
	struct wlr_box clip;
};

struct shale_overview_card {
	struct wl_list link;
	uint32_t node_id, desktop_id, monitor_id;
	uint32_t window_id; /* the window that it asks to draw; 0: none yet */
	struct wlr_scene_tree *tree, *preview;
	struct wlr_scene_rect *highlight;
	struct wlr_scene_shadow *shadow;
	struct wlr_scene_buffer *icon;
	struct wl_list buffers;
	struct wlr_box source, target, current, transition_from;
	bool source_visible, dirty, seen, have_bounds, capture_failed;
	int min_x, min_y, max_x, max_y;
	int corner_radius;
	struct wlr_addon private_mark;
};

struct collect_ctx {
	struct shale_server *server;
	struct shale_desktop *desktop;
	const char *app_id;
	int count;
	bool failed;
};

static struct wlr_box centered_scale(struct wlr_box box, double scale) {
	int w = clamp_int((int)lround(box.width * scale), 1, box.width);
	int h = clamp_int((int)lround(box.height * scale), 1, box.height);
	return (struct wlr_box){box.x + (box.width - w) / 2, box.y + (box.height - h) / 2, w, h};
}

static bool monitor_available(const struct shale_monitor *monitor) {
	return monitor != NULL && !monitor->session_suspended && monitor->rectangle.width > 0 &&
	       monitor->rectangle.height > 0 && monitor->output != NULL;
}

static bool overview_bounds(struct shale_server *server, struct wlr_box *bounds) {
	bool have = false;
	for (struct shale_monitor *monitor = server->mon_head; monitor != NULL;
	     monitor = monitor->next) {
		if (!monitor_available(monitor)) {
			continue;
		}
		struct wlr_box box = shale_monitor_content_rect(monitor);
		if (!have) {
			*bounds = box;
			have = true;
			continue;
		}
		int right = bounds->x + bounds->width;
		int bottom = bounds->y + bounds->height;
		int box_right = box.x + box.width;
		int box_bottom = box.y + box.height;
		if (box.x < bounds->x) {
			bounds->x = box.x;
		}
		if (box.y < bounds->y) {
			bounds->y = box.y;
		}
		if (box_right > right) {
			right = box_right;
		}
		if (box_bottom > bottom) {
			bottom = box_bottom;
		}
		bounds->width = right - bounds->x;
		bounds->height = bottom - bounds->y;
	}
	return have;
}

/* wlroots writes new content of a shm client into the texture that is there, unless somebody else
 * holds the buffer: then each frame gets a new texture. A card shows the content of now, so its
 * hold does not count, as that of the window itself. */
static void share_texture(struct wlr_scene_buffer *copy, bool share) {
	struct wlr_client_buffer *client =
	    copy->buffer != NULL ? wlr_client_buffer_get(copy->buffer) : NULL;
	/* wlroots takes back a mark from a single-pixel buffer that it never marked. */
	if (client != NULL && !copy->WLR_PRIVATE.is_single_pixel_buffer) {
		client->WLR_PRIVATE.n_ignore_locks += share ? 1 : -1;
	}
}

static void set_content(struct wlr_scene_buffer *copy, struct wlr_scene_buffer *source) {
	share_texture(copy, false);
	shale_scene_buffer_copy_buffer(copy, source);
	share_texture(copy, true);
}

static void card_buffers_clear(struct shale_overview_card *card) {
	struct shale_overview_buffer *buffer, *tmp;
	wl_list_for_each_safe(buffer, tmp, &card->buffers, link) {
		share_texture(buffer->scene_buffer, false);
		wl_list_remove(&buffer->link);
		free(buffer);
	}
	if (card->preview != NULL) {
		wlr_scene_node_destroy(&card->preview->node);
		card->preview = NULL;
	}
}

/* The window goes on while a card is there; the node changes with the scratchpad. */
static struct shale_toplevel *card_window(struct shale_server *server,
					  const struct shale_overview_card *card) {
	struct shale_toplevel *toplevel;
	wl_list_for_each(toplevel, &server->capture_toplevels, capture_link) {
		if (toplevel->id == card->window_id) {
			return toplevel;
		}
	}
	return NULL;
}

static void card_free(struct shale_server *server, struct shale_overview_card *card) {
	struct shale_toplevel *toplevel = card_window(server, card);
	if (toplevel != NULL) {
		shale_toplevel_demand(toplevel, -1);
	}
	card_buffers_clear(card);
	if (card->tree != NULL) {
		wlr_scene_node_destroy(&card->tree->node);
	}
	free(card);
}

static int split_words(char *buffer, char **argv, int max) {
	int argc = 0;
	char *p = buffer;
	while (*p != '\0' && argc < max) {
		while (isspace((unsigned char)*p)) {
			p++;
		}
		if (*p == '\0') {
			break;
		}
		argv[argc++] = p;
		while (*p != '\0' && !isspace((unsigned char)*p)) {
			p++;
		}
		if (*p != '\0') {
			*p++ = '\0';
		}
	}
	return argc;
}

static bool build_action(const char *tmpl, uint32_t id, char *out, size_t len) {
	const char *needle = strstr(tmpl, "{}");
	if (needle == NULL) {
		return false;
	}
	char node[32];
	snprintf(node, sizeof(node), "0x%x", id);
	size_t prefix = (size_t)(needle - tmpl);
	if (prefix + strlen(node) + strlen(needle + 2) + 1 > len) {
		return false;
	}
	memcpy(out, tmpl, prefix);
	snprintf(out + prefix, len - prefix, "%s%s", node, needle + 2);
	return true;
}

static void dispatch_action(struct shale_server *server, const char *tmpl, uint32_t node_id) {
	char action[768];
	if (!build_action(tmpl, node_id, action, sizeof(action))) {
		shale_log_error("overview action is invalid");
		return;
	}
	char *argv[64];
	int argc = split_words(action, argv, 64);
	struct ipc_command command;
	char err[256];
	if (!ipc_parse(argc, argv, &command, err, sizeof(err))) {
		shale_log_error("overview action parse failed: %s", err);
		return;
	}
	struct ipc_response response = ipc_exec(server, &command, NULL);
	if (response.status != IPC_OK) {
		shale_log_error("overview action failed: %s",
				response.payload != NULL ? response.payload : "error");
	}
	free(response.payload);
}

static void overview_destroy(struct shale_server *server) {
	struct shale_overview_card *card, *tmp;
	wl_list_for_each_safe(card, tmp, &server->overview.cards, link) {
		wl_list_remove(&card->link);
		card_free(server, card);
	}
	if (server->overview.scene_tree != NULL) {
		wlr_scene_node_destroy(&server->overview.scene_tree->node);
		server->overview.scene_tree = NULL;
	}
	server->overview.active = false;
	server->overview.phase = SHALE_OVERVIEW_HIDDEN;
	shale_events_mark(server, ALL_RECORDS);
	server->overview.blur = NULL;
	server->overview.dim = NULL;
	server->overview.selected = NULL;
	server->overview.monitor_id = 0;
	server->overview.action_pending = false;
	server->overview.pending_by_pointer = false;
	server->overview.pending_node_id = 0;
	server->overview.layout_animating = false;
	server->overview.rebuild_pending = false;
	shale_pacing_wake(server);
	shale_pointer_rebase(server);
	shale_output_schedule_all_frames(server);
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
	/* Ignore the source's live opacity: hidden-desktop toplevels have it
	 * permanently baked to 0 by their hide animation, and the overview has
	 * its own opacity animation (source_visible fade, open/close
	 * transitions) layered on top in apply_card_box(). Capturing at full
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

static bool refresh_card(struct shale_server *server, struct shale_overview_card *card,
			 struct shale_toplevel *toplevel) {
	struct wl_list *next = card->buffers.next;
	card->dirty = !refresh_node(server, card, &toplevel->scene_tree->node,
				    (struct shale_ipoint){0, 0}, &next) ||
		      next != &card->buffers;
	return !card->dirty;
}

static bool capture_card(struct shale_overview_card *card, struct shale_toplevel *toplevel) {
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

static bool has_text(const char *text, const char *part) {
	return text != NULL && strcasestr(text, part) != NULL;
}

static bool is_found(struct shale_toplevel *toplevel, const char *search) {
	return search[0] == '\0' || has_text(shale_toplevel_title(toplevel), search) ||
	       has_text(shale_toplevel_app_id(toplevel), search);
}

static bool add_card(struct collect_ctx *ctx, struct shale_node *node) {
	if (node == NULL || node->client == NULL || node->client->scene_tree == NULL ||
	    (node->client->flags & NODE_FLAG_HIDDEN) || node->client->scratchpad_entry != NULL ||
	    !app_matches(node->client, ctx->app_id) ||
	    !is_found(node->client, ctx->server->overview.search)) {
		return true;
	}
	struct shale_overview_card *card;
	wl_list_for_each(card, &ctx->server->overview.cards, link) {
		if (card->node_id == node->id) {
			card->seen = true;
			/* The order is that of a new Overview, also when a card comes back. */
			wl_list_remove(&card->link);
			wl_list_insert(ctx->server->overview.cards.prev, &card->link);
			card->desktop_id = ctx->desktop->id;
			card->monitor_id = ctx->desktop->monitor->id;
			card->corner_radius = shale_toplevel_effective_corner_radius(node->client);
			return true;
		}
	}
	card = shale_xcalloc(1, sizeof(*card));
	wl_list_init(&card->buffers);
	card->node_id = node->id;
	card->desktop_id = ctx->desktop->id;
	card->monitor_id = ctx->desktop->monitor->id;
	card->corner_radius = shale_toplevel_effective_corner_radius(node->client);
	card->seen = true;
	card->source_visible = node->client->scene_tree->node.enabled;
	card->tree = wlr_scene_tree_create(ctx->server->overview.scene_tree);
	if (card->tree == NULL) {
		card_free(ctx->server, card);
		return false;
	}
	float shadow_color[4] = {0.0f, 0.0f, 0.0f, 0.55f};
	card->shadow = wlr_scene_shadow_create(card->tree, 1, 1, 12, 18.0f, shadow_color);
	float selection[4];
	shale_config_get_color(ctx->server, "overview.selection_color", selection);
	card->highlight = wlr_scene_rect_create(card->tree, 1, 1, selection);
	if (card->shadow == NULL || card->highlight == NULL || !capture_card(card, node->client)) {
		card_free(ctx->server, card);
		return false;
	}
	card->icon = wlr_scene_buffer_create(card->tree, NULL);
	wlr_scene_node_set_enabled(&card->highlight->node, false);
	wl_list_insert(ctx->server->overview.cards.prev, &card->link);
	card->window_id = node->client->id;
	shale_private_mark(&card->private_mark, &card->tree->node, node->client->is_private);
	shale_toplevel_demand(node->client, 1);
	ctx->count++;
	return true;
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

static void collect_leaf(struct shale_node *node, void *data) {
	struct collect_ctx *ctx = data;
	if (!ctx->failed && !add_card(ctx, node)) {
		ctx->failed = true;
	}
}

static void apply_card_box(struct shale_server *server, struct shale_overview_card *card,
			   struct wlr_box box, double opacity) {
	if (box.width < 1) {
		box.width = 1;
	}
	if (box.height < 1) {
		box.height = 1;
	}
	card->current = box;
	struct shale_node *node = shale_tree_find_node(server, card->node_id);
	struct wlr_buffer *icon_buffer = NULL;
	if (node && node->client && node->client->icon &&
	    !wl_list_empty(&node->client->icon->buffers)) {
		struct wlr_xdg_toplevel_icon_v1_buffer *icon =
		    wl_container_of(node->client->icon->buffers.next, icon, link);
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
	wlr_scene_node_set_position(&card->highlight->node, box.x - border, box.y - border);
	wlr_scene_shadow_set_size(card->shadow, box.width, box.height);
	wlr_scene_shadow_set_corner_radius(card->shadow, radius);
	wlr_scene_node_set_position(&card->shadow->node, box.x, box.y);
	float shadow_color[4] = {0.0f, 0.0f, 0.0f, (float)(0.55 * opacity)};
	wlr_scene_shadow_set_color(card->shadow, shadow_color);
	float selection[4];
	shale_config_get_color(server, "overview.selection_color", selection);
	selection[3] = (float)(selection[3] * opacity);
	wlr_scene_rect_set_color(card->highlight, selection);
}

static int card_count(struct shale_server *server) {
	int count = 0;
	struct shale_overview_card *card;
	wl_list_for_each(card, &server->overview.cards, link) {
		count++;
	}
	return count;
}

static void card_set_target(struct shale_overview_card *card, struct shale_overview_rect target,
			    bool animate) {
	card->target = (struct wlr_box){target.x, target.y, target.width, target.height};
	if (animate) {
		if (card->current.width <= 0 || card->current.height <= 0) {
			card->current =
			    card->source_visible ? card->source : centered_scale(card->target, 0.8);
		}
		card->transition_from = card->current;
	} else {
		card->transition_from =
		    card->source_visible ? card->source : centered_scale(card->target, 0.8);
		card->current = card->transition_from;
	}
}

static bool layout_items(struct shale_server *server, struct shale_overview_layout_item *items,
			 size_t count, struct wlr_box bounds) {
	struct shale_overview_layout_options opts = {
	    .bounds = {bounds.x, bounds.y, bounds.width, bounds.height},
	    .outer_gap = clamp_int(shale_config_get_int(server, "overview.outer_gap", 32), 0, 4096),
	    .inner_gap = clamp_int(shale_config_get_int(server, "overview.inner_gap", 20), 0, 4096),
	    .section_gap =
		clamp_int(shale_config_get_int(server, "overview.section_gap", 32), 0, 4096),
	    .section_label_height = clamp_int(
		shale_config_get_int(server, "overview.section_label_height", 0), 0, 4096),
	    .min_preview_short_edge = clamp_int(
		shale_config_get_int(server, "overview.min_preview_short_edge", 48), 0, 4096),
	    .max_preview_scale = shale_config_get_double(server, "overview.max_preview_scale", 1.0),
	};
	bool ok = strcmp(server->overview.mode, "switch") == 0
		      ? shale_overview_layout_filmstrip(items, count, &opts)
		  : strcmp(server->overview.layout, "natural") == 0
		      ? shale_overview_layout_natural(items, count, &opts)
		      : shale_overview_layout_grid(items, count, &opts);
	if (!ok && opts.min_preview_short_edge > 1) {
		opts.min_preview_short_edge = 1;
		ok = strcmp(server->overview.mode, "switch") == 0
			 ? shale_overview_layout_filmstrip(items, count, &opts)
		     : strcmp(server->overview.layout, "natural") == 0
			 ? shale_overview_layout_natural(items, count, &opts)
			 : shale_overview_layout_grid(items, count, &opts);
	}
	return ok;
}

static bool build_layout(struct shale_server *server, struct shale_monitor *monitor, bool animate) {
	(void)monitor;
	int count = card_count(server);
	if (count == 0) {
		return false;
	}
	struct shale_overview_layout_item *items = shale_xcalloc((size_t)count, sizeof(*items));
	int i = 0;
	struct shale_overview_card *card;
	bool ok = true;
	if (strcmp(server->overview.mode, "switch") == 0) {
		struct wlr_box bounds;
		if (!overview_bounds(server, &bounds)) {
			ok = false;
		}
		wl_list_for_each(card, &server->overview.cards, link) {
			items[i++] = (struct shale_overview_layout_item){
			    .id = card->node_id,
			    .section_id = 0,
			    .source = {card->source.x, card->source.y, card->source.width,
				       card->source.height}};
		}
		if (ok) {
			ok = layout_items(server, items, (size_t)count, bounds);
		}
		if (ok) {
			i = 0;
			wl_list_for_each(card, &server->overview.cards, link) {
				card_set_target(card, items[i++].target, animate);
			}
		}
	} else {
		for (struct shale_monitor *m = server->mon_head; m != NULL && ok; m = m->next) {
			if (!monitor_available(m)) {
				continue;
			}
			i = 0;
			wl_list_for_each(card, &server->overview.cards, link) {
				if (card->monitor_id != m->id) {
					continue;
				}
				items[i++] = (struct shale_overview_layout_item){
				    .id = card->node_id,
				    .section_id = card->desktop_id,
				    .source = {card->source.x, card->source.y, card->source.width,
					       card->source.height}};
			}
			if (i == 0) {
				continue;
			}
			struct wlr_box bounds = shale_monitor_content_rect(m);
			ok = layout_items(server, items, (size_t)i, bounds);
			if (!ok) {
				break;
			}
			int j = 0;
			wl_list_for_each(card, &server->overview.cards, link) {
				if (card->monitor_id == m->id) {
					card_set_target(card, items[j++].target, animate);
				}
			}
		}
	}
	free(items);
	if (!ok) {
		return false;
	}
	shale_events_mark(server, SHALE_EVENTS_CARDS);

	if (animate) {
		const char *profile = shale_config_get(server, "overview.animation");
		if (profile == NULL || profile[0] == '\0') {
			profile = "skippy";
		}
		const struct shale_anim_kind_spec *spec =
		    shale_anim_profile_resolve_kind(server, profile, SHALE_ANIM_KIND_GEOMETRY);
		server->overview.layout_animating = spec != NULL && spec->duration_ms > 0;
		server->overview.layout_start_ms = shale_now_msec();
		server->overview.layout_duration_ms = spec != NULL ? spec->duration_ms : 0;
		server->overview.move_ms = server->overview.layout_duration_ms;
		shale_events_mark(server, SHALE_EVENTS_OVERVIEW);
		shale_animation_kick(server);
	}
	return true;
}

static void select_card(struct shale_server *server, struct shale_overview_card *selected) {
	if (selected == NULL || selected == server->overview.selected) {
		return;
	}
	if (server->overview.selected != NULL) {
		wlr_scene_node_set_enabled(&server->overview.selected->highlight->node, false);
	}
	server->overview.selected = selected;
	wlr_scene_node_set_enabled(&selected->highlight->node, true);
	wlr_scene_node_raise_to_top(&selected->tree->node);
	shale_events_mark(server, SHALE_EVENTS_OVERVIEW);
	shale_output_schedule_all_frames(server);
}

static void select_next(struct shale_server *server, int direction) {
	struct shale_overview_card *selected = server->overview.selected;
	if (selected == NULL) {
		return;
	}
	struct wl_list *link = direction > 0 ? selected->link.next : selected->link.prev;
	if (link == &server->overview.cards) {
		link = direction > 0 ? server->overview.cards.next : server->overview.cards.prev;
	}
	select_card(server, wl_container_of(link, selected, link));
}

static bool options_valid(const struct shale_overview_options *options, char *err, size_t errlen) {
	const struct shale_config_kv chosen[] = {{"overview.mode", options->mode},
						 {"overview.filter", options->filter},
						 {"overview.layout", options->layout}};
	for (size_t i = 0; i < sizeof(chosen) / sizeof(chosen[0]); i++) {
		if (!shale_config_check(chosen[i], err, errlen)) {
			return false;
		}
	}
	if (strstr(options->action, "{}") == NULL) {
		snprintf(err, errlen, "overview action must contain '{}'");
		return false;
	}
	return true;
}

static void start_transition(struct shale_server *server, enum shale_overview_phase phase) {
	const char *profile = shale_config_get(server, "overview.animation");
	if (profile == NULL || profile[0] == '\0') {
		profile = "skippy";
	}
	enum shale_anim_kind kind =
	    phase == SHALE_OVERVIEW_OPENING ? SHALE_ANIM_KIND_OPEN : SHALE_ANIM_KIND_CLOSE;
	const struct shale_anim_kind_spec *spec =
	    shale_anim_profile_resolve_kind(server, profile, kind);
	server->overview.phase = phase;
	shale_events_mark(server, ALL_RECORDS); /* it takes the input: a drag ends */
	server->overview.transition_start_ms = shale_now_msec();
	server->overview.transition_duration_ms = spec != NULL ? spec->duration_ms : 0;
	server->overview.move_ms = server->overview.transition_duration_ms;
	server->overview.transition_curve =
	    spec != NULL ? spec->curve
			 : (struct shale_curve){.kind = SHALE_CURVE_EASE_OUT_SMOOTHSTEP};
	struct shale_overview_card *card;
	wl_list_for_each(card, &server->overview.cards, link) {
		card->transition_from = card->current;
	}
	shale_animation_kick(server);
}

void shale_overview_init(struct shale_server *server) {
	wl_list_init(&server->overview.cards);
	server->overview.phase = SHALE_OVERVIEW_HIDDEN;
}

void shale_overview_finish(struct shale_server *server) {
	overview_destroy(server);
	if (server->overview.preview_timer != NULL) {
		wl_event_source_remove(server->overview.preview_timer);
		server->overview.preview_timer = NULL;
	}
}

void shale_overview_close(struct shale_server *server) {
	if (server == NULL || !server->overview.active ||
	    server->overview.phase == SHALE_OVERVIEW_CLOSING) {
		return;
	}
	start_transition(server, SHALE_OVERVIEW_CLOSING);
}

void shale_overview_abort(struct shale_server *server) {
	if (server != NULL && server->overview.active) {
		overview_destroy(server);
	}
}

bool shale_overview_open_with_options(struct shale_server *server,
				      const struct shale_overview_options *requested, char *err,
				      size_t errlen) {
	shale_workspace_swipe_stop(server);
	shale_bindings_stop_repeat(server);
	shale_move_chord_cancel(server);
	const char *mode = requested != NULL && requested->mode != NULL
			       ? requested->mode
			       : shale_config_get(server, "overview.mode");
	const char *filter = requested != NULL && requested->filter != NULL
				 ? requested->filter
				 : shale_config_get(server, "overview.filter");
	const char *layout = requested != NULL && requested->layout != NULL
				 ? requested->layout
				 : shale_config_get(server, "overview.layout");
	const char *action = requested != NULL && requested->action != NULL
				 ? requested->action
				 : shale_config_get(server, "overview.action");
	if (mode == NULL || mode[0] == '\0') {
		mode = "expose";
	}
	if (filter == NULL || filter[0] == '\0') {
		filter = "all-desktops";
	}
	if (layout == NULL || layout[0] == '\0') {
		layout = "natural";
	}
	if (action == NULL || action[0] == '\0') {
		action = DEFAULT_ACTION;
	}
	const struct shale_overview_options resolved = {
	    .mode = mode, .filter = filter, .layout = layout, .action = action};
	if (!options_valid(&resolved, err, errlen)) {
		return false;
	}
	if (server->overview.active) {
		if (strcmp(server->overview.mode, "switch") == 0 && strcmp(mode, "switch") == 0) {
			select_next(server, requested != NULL && requested->reverse ? -1 : 1);
			return true;
		}
		if (server->overview.phase == SHALE_OVERVIEW_CLOSING) {
			start_transition(server, SHALE_OVERVIEW_OPENING);
		}
		return true;
	}
	if (server->scene == NULL) {
		snprintf(err, errlen, "scene is not initialized");
		return false;
	}
	if (server->session_locked) {
		snprintf(err, errlen, "session is locked");
		return false;
	}
	if (server->cursor_mode != SHALE_CURSOR_PASSTHROUGH) {
		snprintf(err, errlen, "interactive move or resize is active");
		return false;
	}
	struct shale_monitor *monitor = shale_focused_monitor(server);
	struct wlr_box bounds;
	if (monitor == NULL || !overview_bounds(server, &bounds)) {
		snprintf(err, errlen, "no connected monitor has usable geometry");
		return false;
	}
	snprintf(server->overview.mode, sizeof(server->overview.mode), "%s", mode);
	snprintf(server->overview.filter, sizeof(server->overview.filter), "%s", filter);
	snprintf(server->overview.layout, sizeof(server->overview.layout), "%s", layout);
	snprintf(server->overview.action, sizeof(server->overview.action), "%s", action);
	server->overview.app_id[0] = '\0';
	server->overview.search[0] = '\0';
	server->overview.reverse = requested != NULL && requested->reverse;
	server->overview.scene_tree = wlr_scene_tree_create(shale_fx_layer(server, SHALE_FX_MODAL));
	if (server->overview.scene_tree == NULL) {
		snprintf(err, errlen, "failed to create overview overlay");
		return false;
	}
	if (shale_config_get_bool(server, "overview.blur", false)) {
		server->overview.blur =
		    wlr_scene_blur_create(server->overview.scene_tree, bounds.width, bounds.height);
		if (server->overview.blur != NULL) {
			wlr_scene_node_set_position(&server->overview.blur->node, bounds.x,
						    bounds.y);
			wlr_scene_blur_set_strength(server->overview.blur,
						    shale_fx_blur_node_strength(server, NULL));
			wlr_scene_blur_set_alpha(server->overview.blur, 0.0f);
		}
	}
	float dim[4];
	shale_config_get_color(server, "overview.dim_color", dim);
	server->overview.dim_alpha = dim[3];
	dim[3] = 0.0f;
	server->overview.dim =
	    wlr_scene_rect_create(server->overview.scene_tree, bounds.width, bounds.height, dim);
	if (server->overview.dim == NULL) {
		snprintf(err, errlen, "failed to create overview backdrop");
		overview_destroy(server);
		return false;
	}
	wlr_scene_node_set_position(&server->overview.dim->node, bounds.x, bounds.y);
	const char *app_id = NULL;
	if (strcmp(filter, "current-app") == 0 && server->focused_toplevel != NULL) {
		app_id = shale_toplevel_app_id(server->focused_toplevel);
	}
	if (strcmp(filter, "current-app") == 0 && (app_id == NULL || app_id[0] == '\0')) {
		snprintf(err, errlen, "current-app requires a focused app id");
		overview_destroy(server);
		return false;
	}
	if (app_id != NULL) {
		snprintf(server->overview.app_id, sizeof(server->overview.app_id), "%s", app_id);
	}
	struct collect_ctx ctx = {.server = server, .app_id = app_id};
	for (struct shale_monitor *candidate = server->mon_head; candidate != NULL;
	     candidate = candidate->next) {
		if (!monitor_available(candidate)) {
			continue;
		}
		for (struct shale_desktop *desktop = candidate->desk_head; desktop != NULL;
		     desktop = desktop->next) {
			if (strcmp(filter, "current-desktop") == 0 &&
			    !shale_desktop_shown(desktop)) {
				continue;
			}
			ctx.desktop = desktop;
			shale_tree_for_each_leaf(desktop->root, collect_leaf, &ctx);
			struct shale_floating_entry *floating;
			wl_list_for_each(floating, &server->floating.entries, link) {
				if (floating->desktop == desktop && floating->toplevel != NULL &&
				    !add_card(&ctx, floating->toplevel->node)) {
					ctx.failed = true;
				}
			}
		}
	}
	if (ctx.failed || ctx.count == 0 || !build_layout(server, monitor, false)) {
		snprintf(err, errlen,
			 ctx.count == 0 ? "no eligible windows for overview"
					: "failed to build overview previews");
		overview_destroy(server);
		return false;
	}
	server->overview.active = true;
	server->overview.monitor_id = monitor->id;
	struct shale_overview_card *initial = NULL, *card;
	wl_list_for_each(card, &server->overview.cards, link) {
		if (initial == NULL) {
			initial = card;
		}
		if (server->focused_toplevel != NULL && server->focused_toplevel->node != NULL &&
		    card->node_id == server->focused_toplevel->node->id) {
			initial = card;
		}
		apply_card_box(server, card, card->current, card->source_visible ? 1.0 : 0.0);
	}
	select_card(server, initial);
	if (strcmp(mode, "switch") == 0) {
		select_next(server, server->overview.reverse ? -1 : 1);
		const char *release = shale_config_get(server, "overview.switch_release_key");
		if (release == NULL || release[0] == '\0') {
			release = "Super_L";
		}
		server->overview.release_key =
		    xkb_keysym_from_name(release, XKB_KEYSYM_CASE_INSENSITIVE);
	}
	start_transition(server, SHALE_OVERVIEW_OPENING);
	shale_pointer_enter(server, NULL, 0, 0);
	return true;
}

static void commit_selected(struct shale_server *server, bool by_pointer) {
	if (server->overview.selected == NULL) {
		return;
	}
	server->overview.action_pending = true;
	server->overview.pending_by_pointer = by_pointer;
	server->overview.pending_node_id = server->overview.selected->node_id;
	shale_overview_close(server);
}

static void select_direction(struct shale_server *server, int dx, int dy) {
	struct shale_overview_card *from = server->overview.selected;
	if (from == NULL) {
		return;
	}
	double fx = from->target.x + from->target.width / 2.0;
	double fy = from->target.y + from->target.height / 2.0;
	double best_score = HUGE_VAL;
	struct shale_overview_card *best = NULL, *card;
	wl_list_for_each(card, &server->overview.cards, link) {
		if (card == from) {
			continue;
		}
		double cx = card->target.x + card->target.width / 2.0;
		double cy = card->target.y + card->target.height / 2.0;
		double primary = dx != 0 ? (cx - fx) * dx : (cy - fy) * dy;
		if (primary <= 0) {
			continue;
		}
		double secondary = dx != 0 ? fabs(cy - fy) : fabs(cx - fx);
		double score = primary + secondary * 2.0;
		if (score < best_score) {
			best_score = score;
			best = card;
		}
	}
	select_card(server, best);
}

static bool reconcile_cards(struct shale_server *server);

/* The cards change now and not in the next frame, so that Enter takes a window that it found. */
static void change_search(struct shale_server *server, const char *search) {
	if (strcmp(server->overview.search, search) == 0) {
		return;
	}
	snprintf(server->overview.search, sizeof(server->overview.search), "%s", search);
	if (!reconcile_cards(server)) {
		overview_destroy(server);
	}
}

static bool is_switching(const struct shale_server *server) {
	return strcmp(server->overview.mode, "switch") == 0;
}

/* The arrow that a letter stands for: with ctrl, or in the switch mode, where nothing types. */
static xkb_keysym_t find_arrow(xkb_keysym_t letter) {
	switch (letter) {
	case XKB_KEY_h:
		return XKB_KEY_Left;
	case XKB_KEY_j:
		return XKB_KEY_Down;
	case XKB_KEY_k:
		return XKB_KEY_Up;
	case XKB_KEY_l:
		return XKB_KEY_Right;
	default:
		return XKB_KEY_NoSymbol;
	}
}

static void type_text(struct shale_server *server, const char *text) {
	char search[sizeof(server->overview.search)];
	int length = snprintf(search, sizeof(search), "%s%s", server->overview.search, text);
	if (length < (int)sizeof(search)) { /* else there is no room for the whole character */
		change_search(server, search);
	}
}

static void erase_character(struct shale_server *server) {
	char search[sizeof(server->overview.search)];
	size_t length = strlen(server->overview.search);
	if (length > 0) {
		length--;
	}
	/* back to the start of the UTF-8 character */
	while (length > 0 && (server->overview.search[length] & 0xc0) == 0x80) {
		length--;
	}
	snprintf(search, sizeof(search), "%.*s", (int)length, server->overview.search);
	change_search(server, search);
}

/* False when the Overview has no use for this key. */
static bool use_key(struct shale_server *server, const struct shale_overview_key *key) {
	uint32_t held = key->modifiers & (WLR_MODIFIER_CTRL | WLR_MODIFIER_ALT | WLR_MODIFIER_LOGO);
	unsigned char first = (unsigned char)key->text[0];
	if (!is_switching(server) && held == 0 && first >= ' ' && first != 0x7f) {
		type_text(server, key->text);
		return true;
	}
	xkb_keysym_t keysym = key->keysym;
	if ((is_switching(server) || held == WLR_MODIFIER_CTRL) &&
	    find_arrow(keysym) != XKB_KEY_NoSymbol) {
		keysym = find_arrow(keysym);
	}
	if (is_switching(server) && keysym == XKB_KEY_space) {
		keysym = XKB_KEY_Return;
	}
	switch (keysym) {
	case XKB_KEY_Escape:
		if (server->overview.search[0] != '\0') {
			change_search(server, "");
			break;
		}
		server->overview.suppress_release = key->keysym;
		shale_overview_close(server);
		break;
	case XKB_KEY_Return:
	case XKB_KEY_KP_Enter:
		server->overview.suppress_release = key->keysym;
		commit_selected(server, false);
		break;
	case XKB_KEY_BackSpace:
		if (is_switching(server)) {
			break;
		}
		if (held == WLR_MODIFIER_CTRL) {
			change_search(server, "");
		} else {
			erase_character(server);
		}
		break;
	case XKB_KEY_Tab:
		if (key->modifiers & WLR_MODIFIER_SHIFT) {
			select_next(server, -1);
		} else {
			select_next(server, 1);
		}
		break;
	case XKB_KEY_Left:
		select_direction(server, -1, 0);
		break;
	case XKB_KEY_Right:
		select_direction(server, 1, 0);
		break;
	case XKB_KEY_Up:
		select_direction(server, 0, -1);
		break;
	case XKB_KEY_Down:
		select_direction(server, 0, 1);
		break;
	default: /* with one of these it can be a bind, such as the one that opened it */
		return held == 0;
	}
	return true;
}

bool shale_overview_handle_key(struct shale_server *server, const struct shale_overview_key *key) {
	if (!server->overview.active) {
		if (key->released && server->overview.suppress_release == key->keysym) {
			server->overview.suppress_release = XKB_KEY_NoSymbol;
			return true;
		}
		return false;
	}
	bool closing = server->overview.phase == SHALE_OVERVIEW_CLOSING;
	if (key->released) {
		if (!closing && is_switching(server) &&
		    key->keysym == server->overview.release_key) {
			commit_selected(server, false);
		}
		return true;
	}
	return closing || use_key(server, key);
}

static struct shale_overview_card *card_at(struct shale_server *server, double x, double y) {
	struct shale_overview_card *card;
	wl_list_for_each_reverse(card, &server->overview.cards, link) {
		if (x >= card->current.x && y >= card->current.y &&
		    x < card->current.x + card->current.width &&
		    y < card->current.y + card->current.height) {
			return card;
		}
	}
	return NULL;
}

bool shale_overview_handle_motion(struct shale_server *server) {
	if (!server->overview.active) {
		return false;
	}
	if (server->overview.phase != SHALE_OVERVIEW_CLOSING &&
	    shale_config_get_bool(server, "overview.focus_follows_mouse", true)) {
		select_card(server, card_at(server, server->cursor->x, server->cursor->y));
	}
	shale_pointer_enter(server, NULL, 0, 0);
	shale_cursor_set_xcursor(server, "default");
	return true;
}

/* Only presses are consumed. A release always goes to the seat: wlr_seat
 * drops a release whose press it did not get, and a lost release leaves the
 * button held there, which drops every later press of it. */
bool shale_overview_handle_button(struct shale_server *server, uint32_t button, bool pressed) {
	if (!server->overview.active || !pressed) {
		return false;
	}
	if (server->overview.phase != SHALE_OVERVIEW_CLOSING) {
		struct shale_overview_card *card =
		    card_at(server, server->cursor->x, server->cursor->y);
		if (card != NULL) {
			select_card(server, card);
		}
		if (button == BTN_LEFT && card != NULL) {
			commit_selected(server, true);
		} else if (button == BTN_MIDDLE && card != NULL) {
			dispatch_action(server, "node -c {}", card->node_id);
			card->dirty = true;
		}
	}
	return true;
}

void shale_overview_mark_dirty(struct shale_server *server, uint32_t node_id) {
	if (server == NULL || !server->overview.active) {
		return;
	}
	struct shale_overview_card *card;
	wl_list_for_each(card, &server->overview.cards, link) {
		if (card->node_id == node_id) {
			card->dirty = true;
			break;
		}
	}
	shale_animation_kick(server);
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
		struct shale_toplevel *toplevel = card_window(server, card);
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

/* The scene paces only what shows on a screen, but the Overview can cover a window, and has cards
 * of hidden ones. A frame of the screen with the card is the time to go on: at rest there is none.
 */
void shale_overview_send_frame_done(struct shale_output *output) {
	struct shale_server *server = output->server;
	if (!server->overview.active || output->monitor == NULL) {
		return;
	}
	struct shale_overview_card *card;
	wl_list_for_each(card, &server->overview.cards, link) {
		struct shale_toplevel *toplevel = card_window(server, card);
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
		struct shale_toplevel *toplevel = card_window(server, card);
		if (toplevel != NULL && shale_toplevel_surface(toplevel) == surface) {
			return true;
		}
	}
	return false;
}

void shale_overview_request_rebuild(struct shale_server *server) {
	if (server == NULL || !server->overview.active) {
		return;
	}
	server->overview.rebuild_pending = true;
	shale_events_mark(server, SHALE_EVENTS_CARDS | SHALE_EVENTS_OVERVIEW);
	shale_animation_kick(server);
}

static bool reconcile_cards(struct shale_server *server) {
	struct shale_monitor *monitor = shale_focused_monitor(server);
	if (monitor == NULL) {
		return false;
	}
	uint32_t selected_id =
	    server->overview.selected != NULL ? server->overview.selected->node_id : 0;
	struct shale_overview_card *card, *tmp;
	wl_list_for_each(card, &server->overview.cards, link) {
		card->seen = false;
	}
	struct collect_ctx ctx = {
	    .server = server,
	    .app_id = server->overview.app_id[0] != '\0' ? server->overview.app_id : NULL,
	};
	for (struct shale_monitor *candidate = server->mon_head; candidate != NULL;
	     candidate = candidate->next) {
		if (!monitor_available(candidate)) {
			continue;
		}
		for (struct shale_desktop *desktop = candidate->desk_head; desktop != NULL;
		     desktop = desktop->next) {
			if (strcmp(server->overview.filter, "current-desktop") == 0 &&
			    !shale_desktop_shown(desktop)) {
				continue;
			}
			ctx.desktop = desktop;
			shale_tree_for_each_leaf(desktop->root, collect_leaf, &ctx);
			struct shale_floating_entry *floating;
			wl_list_for_each(floating, &server->floating.entries, link) {
				if (floating->desktop == desktop && floating->toplevel != NULL &&
				    !add_card(&ctx, floating->toplevel->node)) {
					ctx.failed = true;
				}
			}
		}
	}
	struct wl_list gone;
	wl_list_init(&gone);
	wl_list_for_each_safe(card, tmp, &server->overview.cards, link) {
		if (!card->seen) {
			wl_list_remove(&card->link);
			wl_list_insert(&gone, &card->link);
		}
	}
	wl_list_for_each_safe(card, tmp, &gone, link) {
		if (server->overview.selected == card) {
			server->overview.selected = NULL;
		}
		card_free(server, card);
	}
	/* Only a search can find nothing: then the Overview waits for the next one. */
	bool empty = wl_list_empty(&server->overview.cards);
	if (ctx.failed || (empty && server->overview.search[0] == '\0') ||
	    (!empty && !build_layout(server, monitor, true))) {
		return false;
	}
	shale_events_mark(server, SHALE_EVENTS_CARDS | SHALE_EVENTS_OVERVIEW);
	wl_list_for_each(card, &server->overview.cards, link) {
		if (card->node_id == selected_id) {
			select_card(server, card);
		}
	}
	if (server->overview.selected == NULL && !wl_list_empty(&server->overview.cards)) {
		card = wl_container_of(server->overview.cards.next, card, link);
		select_card(server, card);
	}
	server->overview.rebuild_pending = false;
	return true;
}

void shale_overview_handle_title(struct shale_server *server) {
	if (server->overview.search[0] != '\0') {
		shale_overview_request_rebuild(server);
	}
}

bool shale_overview_is_open(const struct shale_server *server) {
	return server->overview.active && server->overview.phase != SHALE_OVERVIEW_CLOSING;
}

/* The card of a closed window stays until the next frame. */
static bool has_window(struct shale_server *server, const struct shale_overview_card *card) {
	const struct shale_toplevel *toplevel = card_window(server, card);
	return toplevel != NULL && toplevel->node != NULL;
}

uint32_t shale_overview_get_selected(struct shale_server *server) {
	const struct shale_overview_card *selected = server->overview.selected;
	if (selected == NULL || !has_window(server, selected)) {
		return 0;
	}
	return selected->window_id;
}

void shale_overview_for_each_card(struct shale_server *server,
				  void (*call)(uint32_t window, const struct wlr_box *box,
					       void *data),
				  void *data) {
	if (!shale_overview_is_open(server)) {
		return;
	}
	struct shale_overview_card *card;
	wl_list_for_each(card, &server->overview.cards, link) {
		if (has_window(server, card)) {
			call(card->window_id, &card->target, data);
		}
	}
}

static bool require_open(struct shale_server *server, char *err, size_t errlen) {
	if (!shale_overview_is_open(server)) {
		snprintf(err, errlen, "the overview is not open");
		return false;
	}
	return true;
}

bool shale_overview_select(struct shale_server *server, uint32_t node_id, char *err,
			   size_t errlen) {
	if (!require_open(server, err, errlen)) {
		return false;
	}
	struct shale_overview_card *card;
	wl_list_for_each(card, &server->overview.cards, link) {
		if (card->node_id == node_id) {
			select_card(server, card);
			return true;
		}
	}
	snprintf(err, errlen, "the overview has no card for this window");
	return false;
}

bool shale_overview_set_search(struct shale_server *server, const char *search, char *err,
			       size_t errlen) {
	if (!require_open(server, err, errlen)) {
		return false;
	}
	change_search(server, search);
	return true;
}

bool shale_overview_tick(struct shale_server *server, uint32_t now) {
	if (server == NULL || !server->overview.active) {
		return false;
	}
	if (server->overview.rebuild_pending && server->overview.phase == SHALE_OVERVIEW_ACTIVE &&
	    !reconcile_cards(server)) {
		overview_destroy(server);
		return false;
	}
	uint32_t duration = server->overview.transition_duration_ms;
	double raw =
	    duration == 0
		? 1.0
		: clamp_double((double)(now - server->overview.transition_start_ms) / duration, 0.0,
			       1.0);
	double eased = shale_curve_eval(server->overview.transition_curve, raw);
	double fade = clamp_double(eased, 0.0, 1.0); /* a curve can overshoot, an opacity not */
	float dim[4];
	shale_config_get_color(server, "overview.dim_color", dim);
	if (server->overview.phase == SHALE_OVERVIEW_OPENING) {
		dim[3] = (float)(server->overview.dim_alpha * fade);
	} else if (server->overview.phase == SHALE_OVERVIEW_CLOSING) {
		dim[3] = (float)(server->overview.dim_alpha * (1.0 - fade));
	}
	wlr_scene_rect_set_color(server->overview.dim, dim);
	if (server->overview.blur != NULL) {
		float alpha = 1.0f;
		if (server->overview.phase == SHALE_OVERVIEW_OPENING) {
			alpha = (float)fade;
		} else if (server->overview.phase == SHALE_OVERVIEW_CLOSING) {
			alpha = (float)(1.0 - fade);
		}
		wlr_scene_blur_set_alpha(server->overview.blur, alpha);
	}
	struct shale_overview_card *card;
	double layout_t = 1.0;
	if (server->overview.layout_animating) {
		layout_t = server->overview.layout_duration_ms == 0
			       ? 1.0
			       : clamp_double((double)(now - server->overview.layout_start_ms) /
						  server->overview.layout_duration_ms,
					      0.0, 1.0);
		layout_t = shale_curve_eval(
		    (struct shale_curve){.kind = SHALE_CURVE_EASE_OUT_SMOOTHSTEP}, layout_t);
	}
	wl_list_for_each(card, &server->overview.cards, link) {
		struct wlr_box box = card->target;
		double opacity = 1.0;
		if (server->overview.phase == SHALE_OVERVIEW_OPENING) {
			double t = eased;
			if (server->overview.layout_animating) {
				t = layout_t; /* a search while it opens */
			}
			box = lerp_box(card->transition_from, card->target, t);
			if (!card->source_visible) {
				opacity = fade;
			}
		} else if (server->overview.phase == SHALE_OVERVIEW_CLOSING) {
			struct wlr_box dest =
			    card->source_visible ? card->source : centered_scale(card->target, 0.8);
			box = lerp_box(card->transition_from, dest, eased);
			opacity = 1.0 - fade;
		} else if (server->overview.layout_animating) {
			box = lerp_box(card->transition_from, card->target, layout_t);
		}
		apply_card_box(server, card, box, opacity);
	}
	if (raw < 1.0) {
		return true;
	}
	if (server->overview.phase == SHALE_OVERVIEW_OPENING) {
		server->overview.phase = SHALE_OVERVIEW_ACTIVE;
		/* One settled frame also services commits/topology changes that
		 * arrived while the opening transition owned the frame loop. */
		return true;
	}
	if (server->overview.phase == SHALE_OVERVIEW_CLOSING) {
		bool pending = server->overview.action_pending;
		bool by_pointer = server->overview.pending_by_pointer;
		uint32_t node_id = server->overview.pending_node_id;
		char action[sizeof(server->overview.action)];
		snprintf(action, sizeof(action), "%s", server->overview.action);
		overview_destroy(server);
		shale_pointer_follow(server, by_pointer);
		if (pending) {
			dispatch_action(server, action, node_id);
		}
		return false;
	}
	if (server->overview.layout_animating) {
		if (layout_t < 1.0) {
			return true;
		}
		server->overview.layout_animating = false;
	}
	/* A commit of a window only sets dirty, so a card takes its content once in a frame. */
	wl_list_for_each(card, &server->overview.cards, link) {
		if (!card->dirty) {
			continue;
		}
		struct shale_node *node = shale_tree_find_node(server, card->node_id);
		if (node != NULL && node->client != NULL && node->client->scene_tree != NULL) {
			struct wlr_box old = card->source;
			if (refresh_card(server, card, node->client)) {
				continue;
			}
			server->perf.card_rebuilds++;
			if (capture_card(card, node->client)) {
				apply_card_box(server, card, card->current, 1.0);
				if (old.width != card->source.width ||
				    old.height != card->source.height) {
					struct shale_monitor *monitor =
					    shale_focused_monitor(server);
					if (monitor != NULL) {
						build_layout(server, monitor, true);
					}
				}
			}
		}
	}
	return server->overview.layout_animating;
}
