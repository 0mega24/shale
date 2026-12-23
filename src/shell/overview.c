// SPDX-License-Identifier: BSD-2-Clause
#include <ctype.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "base/geometry.h"
#include "ipc/ipc.h"
#include "overview_cards.h"
#include "overview_layout.h"

#define ALL_RECORDS (SHALE_EVENTS_FOCUS | SHALE_EVENTS_CARDS | SHALE_EVENTS_OVERVIEW)
#define DEFAULT_ACTION "node -f {}"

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

void shale_overview_dispatch_action(struct shale_server *server, const char *tmpl,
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
	if (!ipc_parse(argc, argv, &command, err, sizeof(err))) {
		shale_log_error("overview action parse failed: %s", err);
		return;
	}
	struct ipc_response response = ipc_exec(server, &command);
	if (response.status != IPC_OK) {
		shale_log_error("overview action failed: %s",
				response.payload != NULL ? response.payload : "error");
	}
	free(response.payload);
}

void shale_overview_destroy(struct shale_server *server) {
	bool was_active = server->overview.active;
	struct shale_overview_card *card, *tmp;
	wl_list_for_each_safe(card, tmp, &server->overview.cards, link) {
		wl_list_remove(&card->link);
		shale_overview_card_free(server, card);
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
	if (was_active) {
		shale_refocus_monitor(server); /* another monitor can have the focus now */
	}
	shale_pointer_rebase(server);
	shale_output_schedule_all_frames(server);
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
	    .subspace_gap =
		clamp_int(shale_config_get_int(server, "overview.subspace_gap", 32), 0, 4096),
	    .subspace_label_height = clamp_int(
		shale_config_get_int(server, "overview.subspace_label_height", 0), 0, 4096),
	    .min_preview_short_edge = clamp_int(
		shale_config_get_int(server, "overview.min_preview_short_edge", 48), 0, 4096),
	    .max_preview_scale = shale_config_get_double(server, "overview.max_preview_scale", 1.0),
	};
	bool ok = strcmp(server->overview.mode, "switch") == 0
		      ? shale_overview_layout_filmstrip(items, count, &opts)
		      : shale_overview_layout_natural(items, count, &opts);
	if (!ok && opts.min_preview_short_edge > 1) {
		opts.min_preview_short_edge = 1;
		ok = strcmp(server->overview.mode, "switch") == 0
			 ? shale_overview_layout_filmstrip(items, count, &opts)
			 : shale_overview_layout_natural(items, count, &opts);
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
			    .subspace_id = 0,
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
				    .subspace_id = card->subspace_id,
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

void shale_overview_select_card(struct shale_server *server, struct shale_overview_card *selected) {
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

void shale_overview_select_next(struct shale_server *server, int direction) {
	struct shale_overview_card *selected = server->overview.selected;
	if (selected == NULL) {
		return;
	}
	struct wl_list *link = direction > 0 ? selected->link.next : selected->link.prev;
	if (link == &server->overview.cards) {
		link = direction > 0 ? server->overview.cards.next : server->overview.cards.prev;
	}
	shale_overview_select_card(server, wl_container_of(link, selected, link));
}

static bool options_valid(const struct shale_overview_options *options, char *err, size_t errlen) {
	const struct shale_config_kv chosen[] = {{"overview.mode", options->mode},
						 {"overview.filter", options->filter}};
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
	shale_overview_destroy(server);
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
		shale_overview_destroy(server);
	}
}

bool shale_overview_open_with_options(struct shale_server *server,
				      const struct shale_overview_options *requested, char *err,
				      size_t errlen) {
	shale_bindings_stop_repeat(server);
	shale_move_chord_cancel(server);
	const char *mode = requested != NULL && requested->mode != NULL
			       ? requested->mode
			       : shale_config_get(server, "overview.mode");
	const char *filter = requested != NULL && requested->filter != NULL
				 ? requested->filter
				 : shale_config_get(server, "overview.filter");
	const char *action = requested != NULL && requested->action != NULL
				 ? requested->action
				 : shale_config_get(server, "overview.action");
	if (mode == NULL || mode[0] == '\0') {
		mode = "expose";
	}
	if (filter == NULL || filter[0] == '\0') {
		filter = "all-workspaces";
	}
	if (action == NULL || action[0] == '\0') {
		action = DEFAULT_ACTION;
	}
	const struct shale_overview_options resolved = {
	    .mode = mode, .filter = filter, .action = action};
	if (!options_valid(&resolved, err, errlen)) {
		return false;
	}
	if (server->overview.active) {
		if (strcmp(server->overview.mode, "switch") == 0 && strcmp(mode, "switch") == 0) {
			shale_overview_select_next(
			    server, requested != NULL && requested->reverse ? -1 : 1);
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
		shale_overview_destroy(server);
		return false;
	}
	wlr_scene_node_set_position(&server->overview.dim->node, bounds.x, bounds.y);
	const char *app_id = NULL;
	if (strcmp(filter, "current-app") == 0 && server->focused_toplevel != NULL) {
		app_id = shale_toplevel_app_id(server->focused_toplevel);
	}
	if (strcmp(filter, "current-app") == 0 && (app_id == NULL || app_id[0] == '\0')) {
		snprintf(err, errlen, "current-app requires a focused app id");
		shale_overview_destroy(server);
		return false;
	}
	if (app_id != NULL) {
		snprintf(server->overview.app_id, sizeof(server->overview.app_id), "%s", app_id);
	}
	struct shale_overview_collect ctx = {.server = server, .app_id = app_id};
	for (struct shale_monitor *candidate = server->mon_head; candidate != NULL;
	     candidate = candidate->next) {
		if (!monitor_available(candidate)) {
			continue;
		}
		for (struct shale_subspace *subspace = candidate->subspace_head; subspace != NULL;
		     subspace = subspace->next) {
			if (strcmp(filter, "current-workspace") == 0 &&
			    !shale_subspace_shown(subspace)) {
				continue;
			}
			ctx.subspace = subspace;
			shale_tree_for_each_leaf(subspace->root, shale_overview_collect_leaf, &ctx);
			struct shale_floating_entry *floating;
			wl_list_for_each(floating, &server->floating.entries, link) {
				if (floating->subspace == subspace && floating->toplevel != NULL &&
				    !shale_overview_card_add(&ctx, floating->toplevel->node)) {
					ctx.failed = true;
				}
			}
		}
	}
	if (ctx.failed || ctx.count == 0 || !build_layout(server, monitor, false)) {
		snprintf(err, errlen,
			 ctx.count == 0 ? "no eligible windows for overview"
					: "failed to build overview previews");
		shale_overview_destroy(server);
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
		shale_overview_card_apply_box(server, card, card->current,
					      card->source_visible ? 1.0 : 0.0);
	}
	shale_overview_select_card(server, initial);
	if (strcmp(mode, "switch") == 0) {
		shale_overview_select_next(server, server->overview.reverse ? -1 : 1);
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

void shale_overview_request_rebuild(struct shale_server *server) {
	if (server == NULL || !server->overview.active) {
		return;
	}
	server->overview.rebuild_pending = true;
	shale_events_mark(server, SHALE_EVENTS_CARDS | SHALE_EVENTS_OVERVIEW);
	shale_animation_kick(server);
}

bool shale_overview_reconcile_cards(struct shale_server *server) {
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
	struct shale_overview_collect ctx = {
	    .server = server,
	    .app_id = server->overview.app_id[0] != '\0' ? server->overview.app_id : NULL,
	};
	for (struct shale_monitor *candidate = server->mon_head; candidate != NULL;
	     candidate = candidate->next) {
		if (!monitor_available(candidate)) {
			continue;
		}
		for (struct shale_subspace *subspace = candidate->subspace_head; subspace != NULL;
		     subspace = subspace->next) {
			if (strcmp(server->overview.filter, "current-workspace") == 0 &&
			    !shale_subspace_shown(subspace)) {
				continue;
			}
			ctx.subspace = subspace;
			shale_tree_for_each_leaf(subspace->root, shale_overview_collect_leaf, &ctx);
			struct shale_floating_entry *floating;
			wl_list_for_each(floating, &server->floating.entries, link) {
				if (floating->subspace == subspace && floating->toplevel != NULL &&
				    !shale_overview_card_add(&ctx, floating->toplevel->node)) {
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
		shale_overview_card_free(server, card);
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
			shale_overview_select_card(server, card);
		}
	}
	if (server->overview.selected == NULL && !wl_list_empty(&server->overview.cards)) {
		card = wl_container_of(server->overview.cards.next, card, link);
		shale_overview_select_card(server, card);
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
	const struct shale_toplevel *toplevel = shale_overview_card_window(server, card);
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

bool shale_overview_tick(struct shale_server *server, uint32_t now) {
	if (server == NULL || !server->overview.active) {
		return false;
	}
	if (server->overview.rebuild_pending && server->overview.phase == SHALE_OVERVIEW_ACTIVE &&
	    !shale_overview_reconcile_cards(server)) {
		shale_overview_destroy(server);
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
		shale_overview_card_apply_box(server, card, box, opacity);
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
		shale_overview_destroy(server);
		shale_pointer_follow(server, by_pointer);
		if (pending) {
			shale_overview_dispatch_action(server, action, node_id);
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
			if (shale_overview_card_refresh(server, card, node->client)) {
				continue;
			}
			server->perf.card_rebuilds++;
			if (shale_overview_card_capture(card, node->client)) {
				shale_overview_card_apply_box(server, card, card->current, 1.0);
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
