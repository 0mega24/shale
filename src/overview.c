#include <ctype.h>
#include <limits.h>
#include <linux/input-event-codes.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <scenefx/types/wlr_scene.h>
#include <wlr/types/wlr_buffer.h>
#include <wlr/util/log.h>
#include <xkbcommon/xkbcommon.h>

#include "ipc.h"
#include "overview_layout.h"

#define DEFAULT_ACTION "node -f {}"

struct shale_overview_buffer {
	struct wl_list link;
	struct wlr_scene_buffer *scene_buffer;
	int x, y, width, height;
	float opacity;
};

struct shale_overview_card {
	struct wl_list link;
	uint32_t node_id, desktop_id;
	struct wlr_scene_tree *tree, *preview;
	struct wlr_scene_rect *highlight;
	struct wlr_scene_shadow *shadow;
	struct wl_list buffers;
	struct wlr_box source, target, current, transition_from;
	bool source_visible, dirty, seen, have_bounds, capture_failed;
	int min_x, min_y, max_x, max_y;
};

struct collect_ctx {
	struct shale_server *server;
	struct shale_desktop *desktop;
	const char *app_id;
	int count;
	bool failed;
};

static int clamp_int(int v, int lo, int hi) {
	return v < lo ? lo : v > hi ? hi : v;
}

static double clamp_double(double v, double lo, double hi) {
	return v < lo ? lo : v > hi ? hi : v;
}

static double lerp(double a, double b, double t) { return a + (b - a) * t; }

static struct wlr_box lerp_box(struct wlr_box a, struct wlr_box b, double t) {
	return (struct wlr_box){
	    .x = (int)lround(lerp(a.x, b.x, t)),
	    .y = (int)lround(lerp(a.y, b.y, t)),
	    .width = (int)lround(lerp(a.width, b.width, t)),
	    .height = (int)lround(lerp(a.height, b.height, t)),
	};
}

static struct wlr_box centered_scale(struct wlr_box box, double scale) {
	int w = clamp_int((int)lround(box.width * scale), 1, box.width);
	int h = clamp_int((int)lround(box.height * scale), 1, box.height);
	return (struct wlr_box){box.x + (box.width - w) / 2,
		box.y + (box.height - h) / 2, w, h};
}

static void card_buffers_clear(struct shale_overview_card *card) {
	struct shale_overview_buffer *buffer, *tmp;
	wl_list_for_each_safe(buffer, tmp, &card->buffers, link) {
		wl_list_remove(&buffer->link);
		free(buffer);
	}
	if (card->preview != NULL) {
		wlr_scene_node_destroy(&card->preview->node);
		card->preview = NULL;
	}
}

static void card_free(struct shale_overview_card *card) {
	card_buffers_clear(card);
	if (card->tree != NULL)
		wlr_scene_node_destroy(&card->tree->node);
	free(card);
}

static int split_words(char *buffer, char **argv, int max) {
	int argc = 0;
	char *p = buffer;
	while (*p != '\0' && argc < max) {
		while (isspace((unsigned char)*p)) p++;
		if (*p == '\0') break;
		argv[argc++] = p;
		while (*p != '\0' && !isspace((unsigned char)*p)) p++;
		if (*p != '\0') *p++ = '\0';
	}
	return argc;
}

static bool build_action(const char *tmpl, uint32_t id, char *out, size_t len) {
	const char *needle = strstr(tmpl, "{}");
	if (needle == NULL) return false;
	char node[32];
	snprintf(node, sizeof(node), "0x%x", id);
	size_t prefix = (size_t)(needle - tmpl);
	if (prefix + strlen(node) + strlen(needle + 2) + 1 > len) return false;
	memcpy(out, tmpl, prefix);
	out[prefix] = '\0';
	strcat(out, node);
	strcat(out, needle + 2);
	return true;
}

static void dispatch_action(struct shale_server *server, const char *tmpl,
			    uint32_t node_id) {
	char action[768];
	if (!build_action(tmpl, node_id, action, sizeof(action))) {
		shale_log_error("overview action is invalid");
		return;
	}
	char *argv[64];
	int argc = split_words(action, argv, 64);
	struct ipc_command command;
	char err[256];
	if (argc == 0 || !ipc_parse(argc, argv, &command, err, sizeof(err))) {
		shale_log_error("overview action parse failed: %s", err);
		return;
	}
	struct ipc_response response = ipc_exec(server, &command, NULL);
	if (response.status != IPC_OK)
		shale_log_error("overview action failed: %s",
			response.payload != NULL ? response.payload : "error");
	free(response.payload);
}

static void overview_destroy(struct shale_server *server) {
	struct shale_overview_card *card, *tmp;
	wl_list_for_each_safe(card, tmp, &server->overview.cards, link) {
		wl_list_remove(&card->link);
		card_free(card);
	}
	if (server->overview.scene_tree != NULL) {
		wlr_scene_node_destroy(&server->overview.scene_tree->node);
		server->overview.scene_tree = NULL;
	}
	server->overview.active = false;
	server->overview.phase = SHALE_OVERVIEW_HIDDEN;
	server->overview.blur = NULL;
	server->overview.dim = NULL;
	server->overview.selected = NULL;
	server->overview.monitor_id = 0;
	server->overview.action_pending = false;
	server->overview.pending_node_id = 0;
	server->overview.layout_animating = false;
	server->overview.rebuild_pending = false;
	shale_output_schedule_all_frames(server);
}

static void copy_scene_buffer(struct shale_overview_card *card,
			      struct wlr_scene_buffer *source, int x, int y) {
	if (source->buffer == NULL) return;
	struct shale_overview_buffer *record = shale_xcalloc(1, sizeof(*record));
	if (record == NULL) { card->capture_failed = true; return; }
	struct wlr_scene_buffer *copy = wlr_scene_buffer_create(card->preview, NULL);
	if (copy == NULL) { card->capture_failed = true; free(record); return; }
	int w = source->dst_width > 0 ? source->dst_width : source->buffer->width;
	int h = source->dst_height > 0 ? source->dst_height : source->buffer->height;
	wlr_scene_buffer_set_dest_size(copy, w, h);
	wlr_scene_buffer_set_opaque_region(copy, &source->opaque_region);
	wlr_scene_buffer_set_opacity(copy, source->opacity);
	wlr_scene_buffer_set_filter_mode(copy, source->filter_mode);
	wlr_scene_buffer_set_transfer_function(copy, source->transfer_function);
	wlr_scene_buffer_set_primaries(copy, source->primaries);
	wlr_scene_buffer_set_source_box(copy, &source->src_box);
	wlr_scene_buffer_set_transform(copy, source->transform);
	wlr_scene_buffer_set_buffer(copy, source->buffer);
	wlr_scene_buffer_set_corner_radii(copy, source->corners);
	record->scene_buffer = copy;
	record->x = x; record->y = y; record->width = w; record->height = h;
	record->opacity = source->opacity;
	wl_list_insert(card->buffers.prev, &record->link);
	if (!card->have_bounds) {
		card->min_x = x; card->min_y = y;
		card->max_x = x + w; card->max_y = y + h;
		card->have_bounds = true;
	} else {
		if (x < card->min_x) card->min_x = x;
		if (y < card->min_y) card->min_y = y;
		if (x + w > card->max_x) card->max_x = x + w;
		if (y + h > card->max_y) card->max_y = y + h;
	}
}

static void capture_node(struct shale_overview_card *card,
			 struct wlr_scene_node *node, int x, int y, bool root) {
	if (!root && !node->enabled) return;
	x += node->x; y += node->y;
	if (node->type == WLR_SCENE_NODE_BUFFER) {
		copy_scene_buffer(card, wlr_scene_buffer_from_node(node), x, y);
		return;
	}
	if (node->type != WLR_SCENE_NODE_TREE) return;
	struct wlr_scene_tree *tree = wlr_scene_tree_from_node(node);
	struct wlr_scene_node *child;
	wl_list_for_each(child, &tree->children, link)
		capture_node(card, child, x, y, false);
}

static bool capture_card(struct shale_overview_card *card,
			 struct shale_toplevel *toplevel) {
	card_buffers_clear(card);
	wl_list_init(&card->buffers);
	card->preview = wlr_scene_tree_create(card->tree);
	if (card->preview == NULL) return false;
	card->have_bounds = false;
	card->capture_failed = false;
	capture_node(card, &toplevel->scene_tree->node, 0, 0, true);
	if (card->capture_failed || !card->have_bounds) return false;
	card->source = (struct wlr_box){card->min_x, card->min_y,
		card->max_x - card->min_x, card->max_y - card->min_y};
	struct shale_overview_buffer *buffer;
	wl_list_for_each(buffer, &card->buffers, link) {
		buffer->x -= card->min_x;
		buffer->y -= card->min_y;
	}
	card->dirty = false;
	return true;
}

static bool app_matches(struct shale_toplevel *toplevel, const char *app_id) {
	if (app_id == NULL) return true;
	const char *candidate = shale_toplevel_app_id(toplevel);
	return candidate != NULL && strcmp(candidate, app_id) == 0;
}

static bool add_card(struct collect_ctx *ctx, struct shale_node *node) {
	if (node == NULL || node->client == NULL || node->client->scene_tree == NULL ||
	    (node->flags & NODE_FLAG_HIDDEN) || node->client->scratchpad_entry != NULL ||
	    !app_matches(node->client, ctx->app_id)) return true;
	struct shale_overview_card *card;
	wl_list_for_each(card, &ctx->server->overview.cards, link) {
		if (card->node_id == node->id) {
			card->seen = true;
			card->desktop_id = ctx->desktop->id;
			return true;
		}
	}
	card = shale_xcalloc(1, sizeof(*card));
	if (card == NULL) return false;
	wl_list_init(&card->buffers);
	card->node_id = node->id;
	card->desktop_id = ctx->desktop->id;
	card->seen = true;
	card->source_visible = node->client->scene_tree->node.enabled;
	card->tree = wlr_scene_tree_create(ctx->server->overview.scene_tree);
	if (card->tree == NULL) { card_free(card); return false; }
	float shadow_color[4] = {0.0f, 0.0f, 0.0f, 0.55f};
	card->shadow = wlr_scene_shadow_create(card->tree, 1, 1, 12, 18.0f,
		shadow_color);
	float selection[4];
	shale_config_get_color(ctx->server, "overview.selection_color", selection);
	card->highlight = wlr_scene_rect_create(card->tree, 1, 1, selection);
	if (card->shadow == NULL || card->highlight == NULL ||
	    !capture_card(card, node->client)) {
		card_free(card);
		return false;
	}
	wlr_scene_node_set_enabled(&card->highlight->node, false);
	wl_list_insert(ctx->server->overview.cards.prev, &card->link);
	ctx->count++;
	return true;
}

static void collect_leaf(struct shale_node *node, void *data) {
	struct collect_ctx *ctx = data;
	if (!ctx->failed && !add_card(ctx, node)) ctx->failed = true;
}

static void apply_card_box(struct shale_server *server,
			   struct shale_overview_card *card,
			   struct wlr_box box, double opacity) {
	if (box.width < 1) box.width = 1;
	if (box.height < 1) box.height = 1;
	card->current = box;
	double sx = (double)box.width / card->source.width;
	double sy = (double)box.height / card->source.height;
	struct shale_overview_buffer *buffer;
	wl_list_for_each(buffer, &card->buffers, link) {
		int x = (int)lround(buffer->x * sx);
		int y = (int)lround(buffer->y * sy);
		int w = clamp_int((int)lround(buffer->width * sx), 1, INT_MAX);
		int h = clamp_int((int)lround(buffer->height * sy), 1, INT_MAX);
		wlr_scene_node_set_position(&buffer->scene_buffer->node, x, y);
		wlr_scene_buffer_set_dest_size(buffer->scene_buffer, w, h);
		wlr_scene_buffer_set_opacity(buffer->scene_buffer,
			(float)clamp_double(buffer->opacity * opacity, 0.0, 1.0));
	}
	wlr_scene_node_set_position(&card->preview->node, box.x, box.y);
	int border = clamp_int(shale_config_get_int(server,
		"overview.selection_width", 4), 1, 32);
	wlr_scene_rect_set_size(card->highlight, box.width + border * 2,
		box.height + border * 2);
	wlr_scene_node_set_position(&card->highlight->node,
		box.x - border, box.y - border);
	wlr_scene_shadow_set_size(card->shadow, box.width, box.height);
	wlr_scene_shadow_set_corner_radius(card->shadow, 12);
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
	wl_list_for_each(card, &server->overview.cards, link) count++;
	return count;
}

static bool build_layout(struct shale_server *server,
			 struct shale_monitor *monitor, bool animate) {
	int count = card_count(server);
	if (count == 0) return false;
	struct shale_overview_layout_item *items =
		shale_xcalloc((size_t)count, sizeof(*items));
	if (items == NULL) return false;
	int i = 0;
	struct shale_overview_card *card;
	wl_list_for_each(card, &server->overview.cards, link) {
		items[i++] = (struct shale_overview_layout_item){
		    .id = card->node_id, .section_id = card->desktop_id,
		    .source = {card->source.x, card->source.y,
			       card->source.width, card->source.height}};
	}
	struct shale_overview_layout_options opts = {
	    .bounds = {monitor->rectangle.x, monitor->rectangle.y,
		monitor->rectangle.width, monitor->rectangle.height},
	    .outer_gap = clamp_int(shale_config_get_int(server,
		"overview.outer_gap", 32), 0, 4096),
	    .inner_gap = clamp_int(shale_config_get_int(server,
		"overview.inner_gap", 20), 0, 4096),
	    .section_gap = clamp_int(shale_config_get_int(server,
		"overview.section_gap", 32), 0, 4096),
	    .section_label_height = clamp_int(shale_config_get_int(server,
		"overview.section_label_height", 0), 0, 4096),
	    .min_preview_short_edge = clamp_int(shale_config_get_int(server,
		"overview.min_preview_short_edge", 48), 0, 4096),
	    .max_preview_scale = shale_config_get_double(server,
		"overview.max_preview_scale", 1.0),
	};
	bool ok;
	if (strcmp(server->overview.mode, "switch") == 0)
		ok = shale_overview_layout_filmstrip(items, count, &opts);
	else if (strcmp(server->overview.layout, "natural") == 0)
		ok = shale_overview_layout_natural(items, count, &opts);
	else
		ok = shale_overview_layout_grid(items, count, &opts);
	if (!ok && opts.min_preview_short_edge > 1) {
		opts.min_preview_short_edge = 1;
		if (strcmp(server->overview.mode, "switch") == 0)
			ok = shale_overview_layout_filmstrip(items, count, &opts);
		else if (strcmp(server->overview.layout, "natural") == 0)
			ok = shale_overview_layout_natural(items, count, &opts);
		else ok = shale_overview_layout_grid(items, count, &opts);
	}
	if (ok) {
		i = 0;
		wl_list_for_each(card, &server->overview.cards, link) {
			card->target = (struct wlr_box){items[i].target.x,
				items[i].target.y, items[i].target.width,
				items[i].target.height};
			if (animate) {
				if (card->current.width <= 0 || card->current.height <= 0)
					card->current = card->source_visible ? card->source :
						centered_scale(card->target, 0.8);
				card->transition_from = card->current;
			} else {
				card->transition_from = card->source_visible ? card->source :
					centered_scale(card->target, 0.8);
				card->current = card->transition_from;
			}
			i++;
		}
		if (animate) {
			const char *profile = shale_config_get(server, "overview.animation");
			if (profile == NULL || profile[0] == '\0') profile = "skippy";
			const struct shale_anim_kind_spec *spec =
				shale_anim_profile_resolve_kind(server, profile,
					SHALE_ANIM_KIND_GEOMETRY);
			server->overview.layout_animating = spec != NULL &&
				spec->duration_ms > 0;
			server->overview.layout_start_ms = shale_now_msec();
			server->overview.layout_duration_ms = spec != NULL ?
				spec->duration_ms : 0;
			shale_animation_kick(server);
		}
	}
	free(items);
	return ok;
}

static void select_card(struct shale_server *server,
			struct shale_overview_card *selected) {
	if (selected == NULL || selected == server->overview.selected) return;
	if (server->overview.selected != NULL)
		wlr_scene_node_set_enabled(
			&server->overview.selected->highlight->node, false);
	server->overview.selected = selected;
	wlr_scene_node_set_enabled(&selected->highlight->node, true);
	wlr_scene_node_raise_to_top(&selected->tree->node);
	shale_output_schedule_all_frames(server);
}

static void select_next(struct shale_server *server, int direction) {
	struct shale_overview_card *selected = server->overview.selected;
	if (selected == NULL) return;
	struct wl_list *link = direction > 0 ? selected->link.next : selected->link.prev;
	if (link == &server->overview.cards)
		link = direction > 0 ? server->overview.cards.next :
			server->overview.cards.prev;
	select_card(server, wl_container_of(link, selected, link));
}

static bool options_valid(const char *mode, const char *filter,
			  const char *layout, const char *action,
			  char *err, size_t errlen) {
	if (strcmp(mode, "expose") != 0 && strcmp(mode, "switch") != 0) {
		snprintf(err, errlen, "invalid overview mode '%s'", mode); return false;
	}
	if (strcmp(filter, "all-desktops") != 0 &&
	    strcmp(filter, "current-desktop") != 0 &&
	    strcmp(filter, "current-app") != 0) {
		snprintf(err, errlen, "invalid overview filter '%s'", filter); return false;
	}
	if (strcmp(layout, "grid") != 0 && strcmp(layout, "natural") != 0) {
		snprintf(err, errlen, "invalid overview layout '%s'", layout); return false;
	}
	if (strstr(action, "{}") == NULL) {
		snprintf(err, errlen, "overview action must contain '{}'"); return false;
	}
	return true;
}

static void start_transition(struct shale_server *server,
			     enum shale_overview_phase phase) {
	const char *profile = shale_config_get(server, "overview.animation");
	if (profile == NULL || profile[0] == '\0') profile = "skippy";
	enum shale_anim_kind kind = phase == SHALE_OVERVIEW_OPENING ?
		SHALE_ANIM_KIND_OPEN : SHALE_ANIM_KIND_CLOSE;
	const struct shale_anim_kind_spec *spec =
		shale_anim_profile_resolve_kind(server, profile, kind);
	server->overview.phase = phase;
	server->overview.transition_start_ms = shale_now_msec();
	server->overview.transition_duration_ms = spec != NULL ? spec->duration_ms : 0;
	server->overview.transition_curve = spec != NULL ? spec->curve :
		(struct shale_curve){.kind = SHALE_CURVE_EASE_OUT_SMOOTHSTEP};
	struct shale_overview_card *card;
	wl_list_for_each(card, &server->overview.cards, link)
		card->transition_from = card->current;
	shale_animation_kick(server);
}

void shale_overview_init(struct shale_server *server) {
	wl_list_init(&server->overview.cards);
	server->overview.phase = SHALE_OVERVIEW_HIDDEN;
}

void shale_overview_finish(struct shale_server *server) { overview_destroy(server); }

void shale_overview_close(struct shale_server *server) {
	if (server == NULL || !server->overview.active ||
	    server->overview.phase == SHALE_OVERVIEW_CLOSING) return;
	start_transition(server, SHALE_OVERVIEW_CLOSING);
}

void shale_overview_abort(struct shale_server *server) {
	if (server != NULL && server->overview.active) overview_destroy(server);
}

bool shale_overview_open(struct shale_server *server, char *err, size_t errlen) {
	return shale_overview_open_with_options(server, NULL, err, errlen);
}

bool shale_overview_open_with_options(
	struct shale_server *server, const struct shale_overview_options *requested,
	char *err, size_t errlen) {
	shale_bindings_stop_repeat(server);
	const char *mode = requested != NULL && requested->mode != NULL ?
		requested->mode : shale_config_get(server, "overview.mode");
	const char *filter = requested != NULL && requested->filter != NULL ?
		requested->filter : shale_config_get(server, "overview.filter");
	const char *layout = requested != NULL && requested->layout != NULL ?
		requested->layout : shale_config_get(server, "overview.layout");
	const char *action = requested != NULL && requested->action != NULL ?
		requested->action : shale_config_get(server, "overview.action");
	if (mode == NULL || mode[0] == '\0') mode = "expose";
	if (filter == NULL || filter[0] == '\0') filter = "all-desktops";
	if (layout == NULL || layout[0] == '\0') layout = "natural";
	if (action == NULL || action[0] == '\0') action = DEFAULT_ACTION;
	if (!options_valid(mode, filter, layout, action, err, errlen)) return false;
	if (server->overview.active) {
		if (strcmp(server->overview.mode, "switch") == 0 &&
		    strcmp(mode, "switch") == 0) {
			select_next(server, requested != NULL && requested->reverse ? -1 : 1);
			return true;
		}
		if (server->overview.phase == SHALE_OVERVIEW_CLOSING)
			start_transition(server, SHALE_OVERVIEW_OPENING);
		return true;
	}
	if (server->scene == NULL) { snprintf(err, errlen, "scene is not initialized"); return false; }
	if (server->session_lock != NULL) { snprintf(err, errlen, "session is locked"); return false; }
	if (server->easymotion.active) { snprintf(err, errlen, "easymotion is active"); return false; }
	if (server->cursor_mode != SHALE_CURSOR_PASSTHROUGH) {
		snprintf(err, errlen, "interactive move or resize is active"); return false;
	}
	struct shale_monitor *monitor = shale_focused_monitor(server);
	if (monitor == NULL || monitor->rectangle.width <= 0 || monitor->rectangle.height <= 0) {
		snprintf(err, errlen, "focused monitor has no usable geometry"); return false;
	}
	snprintf(server->overview.mode, sizeof(server->overview.mode), "%s", mode);
	snprintf(server->overview.filter, sizeof(server->overview.filter), "%s", filter);
	snprintf(server->overview.layout, sizeof(server->overview.layout), "%s", layout);
	snprintf(server->overview.action, sizeof(server->overview.action), "%s", action);
	server->overview.app_id[0] = '\0';
	server->overview.reverse = requested != NULL && requested->reverse;
	server->overview.scene_tree =
		wlr_scene_tree_create(shale_fx_layer(server, SHALE_FX_UI));
	if (server->overview.scene_tree == NULL) {
		snprintf(err, errlen, "failed to create overview overlay"); return false;
	}
	if (shale_config_get_bool(server, "overview.blur", false)) {
		server->overview.blur = wlr_scene_blur_create(server->overview.scene_tree,
			monitor->rectangle.width, monitor->rectangle.height);
		if (server->overview.blur != NULL) {
			wlr_scene_node_set_position(&server->overview.blur->node,
				monitor->rectangle.x, monitor->rectangle.y);
			double strength = shale_config_get_double(
				server, "blur.strength", -1.0);
			wlr_scene_blur_set_strength(server->overview.blur,
				strength < 0.0 ? 1.0f :
				(float)clamp_double(strength / 10.0, 0.0, 1.0));
			wlr_scene_blur_set_alpha(server->overview.blur, 0.0f);
		}
	}
	float dim[4];
	shale_config_get_color(server, "overview.dim_color", dim);
	server->overview.dim_alpha = dim[3];
	dim[3] = 0.0f;
	server->overview.dim = wlr_scene_rect_create(server->overview.scene_tree,
		monitor->rectangle.width, monitor->rectangle.height, dim);
	if (server->overview.dim == NULL) {
		snprintf(err, errlen, "failed to create overview backdrop");
		overview_destroy(server); return false;
	}
	wlr_scene_node_set_position(&server->overview.dim->node,
		monitor->rectangle.x, monitor->rectangle.y);
	const char *app_id = NULL;
	if (strcmp(filter, "current-app") == 0 && server->focused_toplevel != NULL)
		app_id = shale_toplevel_app_id(server->focused_toplevel);
	if (strcmp(filter, "current-app") == 0 &&
	    (app_id == NULL || app_id[0] == '\0')) {
		snprintf(err, errlen, "current-app requires a focused app id");
		overview_destroy(server); return false;
	}
	if (app_id != NULL)
		snprintf(server->overview.app_id, sizeof(server->overview.app_id), "%s",
			 app_id);
	struct collect_ctx ctx = {.server = server, .app_id = app_id};
	for (struct shale_desktop *desktop = monitor->desk_head;
	     desktop != NULL; desktop = desktop->next) {
		if (strcmp(filter, "current-desktop") == 0 && desktop != monitor->desk)
			continue;
		ctx.desktop = desktop;
		shale_tree_for_each_leaf(desktop->root, collect_leaf, &ctx);
		struct shale_floating_entry *floating;
		wl_list_for_each(floating, &server->floating.entries, link)
			if (floating->desktop == desktop && floating->toplevel != NULL &&
			    !add_card(&ctx, floating->toplevel->node)) ctx.failed = true;
	}
	if (ctx.failed || ctx.count == 0 || !build_layout(server, monitor, false)) {
		snprintf(err, errlen, ctx.count == 0 ? "no eligible windows for overview" :
			"failed to build overview previews");
		overview_destroy(server); return false;
	}
	server->overview.active = true;
	server->overview.monitor_id = monitor->id;
	struct shale_overview_card *initial = NULL, *card;
	wl_list_for_each(card, &server->overview.cards, link) {
		if (initial == NULL) initial = card;
		if (server->focused_toplevel != NULL && server->focused_toplevel->node != NULL &&
		    card->node_id == server->focused_toplevel->node->id) initial = card;
		apply_card_box(server, card, card->current,
			card->source_visible ? 1.0 : 0.0);
	}
	select_card(server, initial);
	if (strcmp(mode, "switch") == 0) {
		select_next(server, server->overview.reverse ? -1 : 1);
		const char *release = shale_config_get(server, "overview.switch_release_key");
		if (release == NULL || release[0] == '\0') release = "Super_L";
		server->overview.release_key = xkb_keysym_from_name(release,
			XKB_KEYSYM_CASE_INSENSITIVE);
	}
	start_transition(server, SHALE_OVERVIEW_OPENING);
	wlr_scene_node_raise_to_top(&server->overview.scene_tree->node);
	wlr_seat_pointer_clear_focus(server->seat);
	return true;
}

static void commit_selected(struct shale_server *server) {
	if (server->overview.selected == NULL) return;
	server->overview.action_pending = true;
	server->overview.pending_node_id = server->overview.selected->node_id;
	shale_overview_close(server);
}

static void select_direction(struct shale_server *server, int dx, int dy) {
	struct shale_overview_card *from = server->overview.selected;
	if (from == NULL) return;
	double fx = from->target.x + from->target.width / 2.0;
	double fy = from->target.y + from->target.height / 2.0;
	double best_score = HUGE_VAL;
	struct shale_overview_card *best = NULL, *card;
	wl_list_for_each(card, &server->overview.cards, link) {
		if (card == from) continue;
		double cx = card->target.x + card->target.width / 2.0;
		double cy = card->target.y + card->target.height / 2.0;
		double primary = dx != 0 ? (cx - fx) * dx : (cy - fy) * dy;
		if (primary <= 0) continue;
		double secondary = dx != 0 ? fabs(cy - fy) : fabs(cx - fx);
		double score = primary + secondary * 2.0;
		if (score < best_score) { best_score = score; best = card; }
	}
	select_card(server, best);
}

bool shale_overview_handle_key(struct shale_server *server,
			       xkb_keysym_t keysym, bool released) {
	if (!server->overview.active) {
		if (released && server->overview.suppress_release == keysym) {
			server->overview.suppress_release = XKB_KEY_NoSymbol; return true;
		}
		return false;
	}
	if (released) {
		if (strcmp(server->overview.mode, "switch") == 0 &&
		    keysym == server->overview.release_key &&
		    server->overview.phase != SHALE_OVERVIEW_CLOSING)
			commit_selected(server);
		return true;
	}
	if (server->overview.phase == SHALE_OVERVIEW_CLOSING) return true;
	switch (keysym) {
	case XKB_KEY_Escape:
		server->overview.suppress_release = keysym;
		shale_overview_close(server); break;
	case XKB_KEY_Return: case XKB_KEY_KP_Enter: case XKB_KEY_space:
		server->overview.suppress_release = keysym;
		commit_selected(server); break;
	case XKB_KEY_Tab: select_next(server, 1); break;
	case XKB_KEY_Left: case XKB_KEY_h: select_direction(server, -1, 0); break;
	case XKB_KEY_Right: case XKB_KEY_l: select_direction(server, 1, 0); break;
	case XKB_KEY_Up: case XKB_KEY_k: select_direction(server, 0, -1); break;
	case XKB_KEY_Down: case XKB_KEY_j: select_direction(server, 0, 1); break;
	default: break;
	}
	return true;
}

static struct shale_overview_card *card_at(struct shale_server *server,
					    double x, double y) {
	struct shale_overview_card *card;
	wl_list_for_each_reverse(card, &server->overview.cards, link)
		if (x >= card->current.x && y >= card->current.y &&
		    x < card->current.x + card->current.width &&
		    y < card->current.y + card->current.height) return card;
	return NULL;
}

bool shale_overview_handle_motion(struct shale_server *server) {
	if (!server->overview.active) return false;
	if (server->overview.phase != SHALE_OVERVIEW_CLOSING &&
	    shale_config_get_bool(server, "overview.focus_follows_mouse", true))
		select_card(server, card_at(server, server->cursor->x, server->cursor->y));
	wlr_seat_pointer_clear_focus(server->seat);
	wlr_cursor_set_xcursor(server->cursor, server->cursor_mgr, "default");
	return true;
}

bool shale_overview_handle_button(struct shale_server *server,
				  uint32_t button, bool pressed) {
	if (!server->overview.active) {
		if (!pressed && server->overview.suppress_button_release == button) {
			server->overview.suppress_button_release = 0; return true;
		}
		return false;
	}
	if (pressed && server->overview.phase != SHALE_OVERVIEW_CLOSING) {
		struct shale_overview_card *card =
			card_at(server, server->cursor->x, server->cursor->y);
		if (card != NULL) select_card(server, card);
		if (button == BTN_LEFT && card != NULL) {
			server->overview.suppress_button_release = button;
			commit_selected(server);
		} else if (button == BTN_MIDDLE && card != NULL) {
			dispatch_action(server, "node -c {}", card->node_id);
			card->dirty = true;
		}
	}
	return true;
}

void shale_overview_mark_dirty(struct shale_server *server, uint32_t node_id) {
	if (server == NULL || !server->overview.active) return;
	struct shale_overview_card *card;
	wl_list_for_each(card, &server->overview.cards, link)
		if (card->node_id == node_id) { card->dirty = true; break; }
	shale_animation_kick(server);
}

void shale_overview_request_rebuild(struct shale_server *server) {
	if (server == NULL || !server->overview.active) return;
	server->overview.rebuild_pending = true;
	shale_animation_kick(server);
}

static bool reconcile_cards(struct shale_server *server) {
	struct shale_monitor *monitor = shale_focused_monitor(server);
	if (monitor == NULL || monitor->id != server->overview.monitor_id) return false;
	uint32_t selected_id = server->overview.selected != NULL ?
		server->overview.selected->node_id : 0;
	struct shale_overview_card *card, *tmp;
	wl_list_for_each(card, &server->overview.cards, link) card->seen = false;
	struct collect_ctx ctx = {
	    .server = server,
	    .app_id = server->overview.app_id[0] != '\0' ?
		server->overview.app_id : NULL,
	};
	for (struct shale_desktop *desktop = monitor->desk_head;
	     desktop != NULL; desktop = desktop->next) {
		if (strcmp(server->overview.filter, "current-desktop") == 0 &&
		    desktop != monitor->desk) continue;
		ctx.desktop = desktop;
		shale_tree_for_each_leaf(desktop->root, collect_leaf, &ctx);
		struct shale_floating_entry *floating;
		wl_list_for_each(floating, &server->floating.entries, link)
			if (floating->desktop == desktop && floating->toplevel != NULL &&
			    !add_card(&ctx, floating->toplevel->node)) ctx.failed = true;
	}
	wl_list_for_each_safe(card, tmp, &server->overview.cards, link) {
		if (card->seen) continue;
		if (server->overview.selected == card) server->overview.selected = NULL;
		wl_list_remove(&card->link);
		card_free(card);
	}
	if (ctx.failed || card_count(server) == 0 ||
	    !build_layout(server, monitor, true)) return false;
	wl_list_for_each(card, &server->overview.cards, link)
		if (card->node_id == selected_id) select_card(server, card);
	if (server->overview.selected == NULL) {
		card = wl_container_of(server->overview.cards.next, card, link);
		select_card(server, card);
	}
	server->overview.rebuild_pending = false;
	return true;
}

bool shale_overview_tick(struct shale_server *server, uint32_t now) {
	if (server == NULL || !server->overview.active) return false;
	if (server->overview.rebuild_pending &&
	    server->overview.phase == SHALE_OVERVIEW_ACTIVE &&
	    !reconcile_cards(server)) {
		overview_destroy(server);
		return false;
	}
	uint32_t duration = server->overview.transition_duration_ms;
	double raw = duration == 0 ? 1.0 :
		clamp_double((double)(now - server->overview.transition_start_ms) /
			duration, 0.0, 1.0);
	double eased = shale_curve_eval(server->overview.transition_curve, raw);
	float dim[4];
	shale_config_get_color(server, "overview.dim_color", dim);
	if (server->overview.phase == SHALE_OVERVIEW_OPENING)
		dim[3] = (float)(server->overview.dim_alpha * eased);
	else if (server->overview.phase == SHALE_OVERVIEW_CLOSING)
		dim[3] = (float)(server->overview.dim_alpha * (1.0 - eased));
	wlr_scene_rect_set_color(server->overview.dim, dim);
	if (server->overview.blur != NULL) {
		float alpha = 1.0f;
		if (server->overview.phase == SHALE_OVERVIEW_OPENING)
			alpha = (float)eased;
		else if (server->overview.phase == SHALE_OVERVIEW_CLOSING)
			alpha = (float)(1.0 - eased);
		wlr_scene_blur_set_alpha(server->overview.blur, alpha);
	}
	struct shale_overview_card *card;
	double layout_t = 1.0;
	if (server->overview.phase == SHALE_OVERVIEW_ACTIVE &&
	    server->overview.layout_animating) {
		layout_t = server->overview.layout_duration_ms == 0 ? 1.0 :
			clamp_double((double)(now - server->overview.layout_start_ms) /
				server->overview.layout_duration_ms, 0.0, 1.0);
		layout_t = shale_curve_eval(
			(struct shale_curve){.kind = SHALE_CURVE_EASE_OUT_SMOOTHSTEP},
			layout_t);
	}
	wl_list_for_each(card, &server->overview.cards, link) {
		struct wlr_box box = card->target;
		double opacity = 1.0;
		if (server->overview.phase == SHALE_OVERVIEW_OPENING) {
			box = lerp_box(card->transition_from, card->target, eased);
			if (!card->source_visible) opacity = eased;
		} else if (server->overview.phase == SHALE_OVERVIEW_CLOSING) {
			struct wlr_box dest = card->source_visible ? card->source :
				centered_scale(card->target, 0.8);
			box = lerp_box(card->transition_from, dest, eased);
			opacity = 1.0 - eased;
		} else if (server->overview.layout_animating) {
			box = lerp_box(card->transition_from, card->target, layout_t);
		}
		apply_card_box(server, card, box, opacity);
	}
	if (raw < 1.0) return true;
	if (server->overview.phase == SHALE_OVERVIEW_OPENING) {
		server->overview.phase = SHALE_OVERVIEW_ACTIVE;
		/* One settled frame also services commits/topology changes that arrived
		 * while the opening transition owned the frame loop. */
		return true;
	}
	if (server->overview.phase == SHALE_OVERVIEW_CLOSING) {
		bool pending = server->overview.action_pending;
		uint32_t node_id = server->overview.pending_node_id;
		char action[sizeof(server->overview.action)];
		snprintf(action, sizeof(action), "%s", server->overview.action);
		overview_destroy(server);
		if (pending) dispatch_action(server, action, node_id);
		return false;
	}
	if (server->overview.layout_animating) {
		if (layout_t < 1.0) return true;
		server->overview.layout_animating = false;
	}
	/* Source commits only set dirty. Reconciliation here coalesces any number of
	 * commits into one retained-buffer replacement per output frame. */
	wl_list_for_each(card, &server->overview.cards, link) {
		if (!card->dirty) continue;
		struct shale_node *node = shale_tree_find_node(server, card->node_id);
		if (node != NULL && node->client != NULL && node->client->scene_tree != NULL) {
			struct wlr_box old = card->source;
			if (capture_card(card, node->client)) {
				apply_card_box(server, card, card->current, 1.0);
				if (old.width != card->source.width || old.height != card->source.height) {
					struct shale_monitor *monitor = shale_focused_monitor(server);
					if (monitor != NULL) build_layout(server, monitor, true);
				}
			}
		}
	}
	return server->overview.layout_animating;
}

void shale_overview_ensure_on_top(struct shale_server *server) {
	if (server->overview.active && server->overview.scene_tree != NULL)
		wlr_scene_node_raise_to_top(&server->overview.scene_tree->node);
}
