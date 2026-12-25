// SPDX-License-Identifier: BSD-2-Clause
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#include <wlr/render/gles2.h>
#include <wlr/render/pixman.h>
#include <wlr/types/wlr_layer_shell_v1.h>
#include <wlr/types/wlr_output.h>
#include <wlr/types/wlr_xdg_shell.h>

#include "base/geometry.h"
#include "input/input_devices.h"
#include "ipc.h"
#include "strbuf.h"
#include "render/fx/scene.h"

/* A cell without a window shows the settings of its subspace. */
static void append_effects(struct strbuf *sb, struct shale_server *server,
			   struct shale_node_ref part, struct shale_toplevel *window) {
	shale_id d = shale_node_ref_subspace(server, part);
	const char *animation_profile = "default";
	double opacity = subspace_effective_opacity(server, d);
	int corner = shale_config_get_int_for_subspace(server, d, "corner.radius", 0);
	if (window != NULL) {
		animation_profile = shale_toplevel_resolved_profile(window);
		opacity = shale_toplevel_effective_opacity(window);
		corner = shale_toplevel_effective_corner_radius(window);
	}
	sb_appendf(sb,
		   "\"effects\":{\"opacity\":%.4f,\"corner\":%d,\"blur\":%s,"
		   "\"animation\":{\"profile\":",
		   opacity, positive_or_zero(corner),
		   shale_toplevel_effective_blur(window) ? "true" : "false");
	json_escape_append(sb, animation_profile);
	sb_append(sb, "}},");
}

static void append_window(struct strbuf *sb, struct shale_toplevel *window) {
	sb_append(sb, "\"window\":{\"app_id\":");
	const char *app_id = shale_toplevel_app_id(window);
	if (app_id == NULL) {
		app_id = "";
	}
	json_escape_append(sb, app_id);
	sb_append(sb, ",\"title\":");
	const char *title = shale_toplevel_title(window);
	if (title == NULL) {
		title = "";
	}
	json_escape_append(sb, title);
	sb_append(sb, "}");
	/* What the client committed last. Shale scales it to fit the box
	 * without the borders, so another size is a distortion. */
	int width = 0, height = 0;
	struct wlr_surface *surface = shale_toplevel_surface(window);
	if (window->xdg_toplevel != NULL) {
		width = window->xdg_toplevel->base->geometry.width;
		height = window->xdg_toplevel->base->geometry.height;
	} else if (surface != NULL) {
		width = surface->current.width;
		height = surface->current.height;
	}
	sb_appendf(sb, ",\"content_size\":{\"width\":%d,\"height\":%d}", width, height);
}

static void append_tabs(struct strbuf *sb, const struct shale_server *server,
			struct shale_node_ref part) {
	const struct shale_model *model = &server->model;
	if (part.window == 0 || !shale_node_has_tabs(model, part.node)) {
		return;
	}
	const char *start = "\"tabs\":[";
	shale_id tab = shale_node_next_tab(model, part.node, 0, true);
	for (; tab != 0; tab = shale_node_next_tab(model, part.node, tab, true)) {
		sb_appendf(sb, "%s\"0x%x\"", start, tab);
		start = ",";
	}
	sb_append(sb, "],");
}

/* `share`: of the split above, for a child of one that is in the answer. */
static void append_part(struct strbuf *sb, struct shale_server *server, struct shale_node_ref part,
			const double *share) {
	if (part.id == 0) {
		sb_append(sb, "null");
		return;
	}
	struct shale_toplevel *window = shale_placement_window(server, part.window);
	struct wlr_box box = shale_node_ref_rect(server, part);
	sb_append(sb, "{");
	if (part.kind != SHALE_NODE_REF_SPLIT) {
		sb_appendf(sb, "\"id\":\"0x%x\",", part.id);
	}
	if (share != NULL) {
		sb_appendf(sb, "\"share\":%.4f,", *share);
	}
	sb_appendf(sb, "\"box\":{\"x\":%d,\"y\":%d,\"width\":%d,\"height\":%d},", box.x, box.y,
		   box.width, box.height);
	append_tabs(sb, server, part);
	/* A split and an empty cell show as a normal tiled window. */
	enum shale_window_state state = SHALE_WINDOW_TILED;
	enum shale_level level = SHALE_LEVEL_NORMAL;
	unsigned int flags = 0;
	if (window != NULL) {
		state = shale_toplevel_window(window)->state;
		level = window->level;
		flags = shale_toplevel_flags(window);
	}
	sb_appendf(sb, "\"state\":\"%s\",\"fullscreen\":%s,\"maximized\":%s,\"level\":\"%s\",",
		   ipc_name_of(ipc_window_states, (int)state, "tiled"),
		   window != NULL && shale_toplevel_is_fullscreen(window) ? "true" : "false",
		   window != NULL && shale_toplevel_is_maximized(window) ? "true" : "false",
		   ipc_name_of(ipc_levels, level, "normal"));
	append_effects(sb, server, part, window);
	sb_append(sb, "\"flags\":[");
	bool first = true;
	for (const struct ipc_name *f = ipc_node_flags; f->name != NULL; f++) {
		if (flags & (unsigned int)f->value) {
			if (!first) {
				sb_append(sb, ",");
			}
			json_escape_append(sb, f->name);
			first = false;
		}
	}
	sb_append(sb, "],");

	if (part.kind != SHALE_NODE_REF_SPLIT) {
		sb_append(sb, "\"type\":\"cell\",");
		if (window != NULL) {
			append_window(sb, window);
		} else {
			sb_append(sb, "\"window\":null");
		}
	} else {
		const struct shale_node *node = shale_node_find(&server->model, part.node);
		bool of_space = node->first == 0; /* the split that a preselected space makes */
		bool top_bottom = of_space ? node->preselect_direction == SHALE_NORTH ||
						 node->preselect_direction == SHALE_SOUTH
					   : node->top_bottom;
		sb_appendf(sb, "\"type\":\"split\",\"split\":\"%s\",\"children\":[",
			   top_bottom ? "horizontal" : "vertical");
		struct shale_node_ref child;
		double part_share = 0;
		for (int i = 0;
		     (child = shale_node_ref_find_child(&server->model, part, i, &part_share)).id !=
		     0;
		     i++) {
			sb_append(sb, i > 0 ? "," : "");
			append_part(sb, server, child, &part_share);
		}
		sb_append(sb, "]");
	}
	sb_append(sb, "}");
}

char *ipc_json_tree(struct shale_server *server, struct shale_node_ref root) {
	struct strbuf sb;
	sb_init(&sb);
	sb_append(&sb, "{\"version\":6,\"type\":\"tree\",\"root\":");
	append_part(&sb, server, root, NULL);
	sb_append(&sb, "}");
	return sb.data;
}

static void append_device(struct strbuf *sb, struct input_record *record) {
	const char *name = record->device->name;
	if (name == NULL) {
		name = "";
	}
	sb_append(sb, "{\"name\":");
	json_escape_append(sb, name);
	sb_append(sb, ",\"identity\":");
	json_escape_append(sb, record->identity);
	sb_appendf(sb, ",\"type\":\"%s\",\"settings\":{", shale_input_device_type(record->device));
	struct shale_input_setting setting;
	const char *comma = "";
	for (size_t i = 0; shale_input_device_setting(record, i, &setting); i++) {
		if (setting.has) {
			sb_appendf(sb, "%s\"%s\":", comma, setting.name);
			if (setting.is_word) {
				json_escape_append(sb, setting.text);
			} else {
				sb_append(sb, setting.text);
			}
			comma = ",";
		}
	}
	sb_append(sb, "},\"unsupported\":[");
	comma = "";
	for (size_t i = 0; shale_input_device_setting(record, i, &setting); i++) {
		if (setting.lacks) {
			sb_appendf(sb, "%s\"%s\"", comma, setting.name);
			comma = ",";
		}
	}
	sb_append(sb, "]");
	struct wlr_box map;
	if (shale_input_has_place(record->device)) {
		if (shale_input_map_box(record, &map)) {
			sb_appendf(sb, ",\"map\":{\"x\":%d,\"y\":%d,\"width\":%d,\"height\":%d}",
				   map.x, map.y, map.width, map.height);
		} else {
			sb_append(sb, ",\"map\":null");
		}
	}
	sb_append(sb, "}");
}

char *ipc_json_devices(struct shale_server *server) {
	struct strbuf sb;
	sb_init(&sb);
	sb_append(&sb, "[");
	const char *comma = "";
	struct input_record *record;
	wl_list_for_each_reverse(record, &server->input_state->devices, link) {
		sb_append(&sb, comma);
		append_device(&sb, record);
		comma = ",";
	}
	sb_append(&sb, "]");
	return sb.data;
}

char *ipc_json_layer_surfaces(struct shale_server *server, shale_id m) {
	static const char *const layers[] = {"background", "bottom", "top", "overlay"};
	struct strbuf sb;
	sb_init(&sb);
	sb_append(&sb, "[");
	const char *comma = "";
	struct shale_layer_surface *layer;
	wl_list_for_each_reverse(layer, &server->layer_surfaces, link) { /* the oldest one first */
		const struct wlr_layer_surface_v1 *surface = layer->layer_surface;
		const shale_id on = shale_layer_monitor(layer);
		if (on == 0 || (m != 0 && on != m)) {
			continue;
		}
		const struct wlr_box box = shale_layer_box(layer);
		sb_appendf(&sb, "%s{\"namespace\":", comma);
		json_escape_append(&sb, surface->namespace);
		sb_appendf(&sb, ",\"layer\":\"%s\",\"monitor\":", layers[surface->current.layer]);
		json_escape_append(&sb, shale_monitor_label(server, on));
		sb_appendf(&sb, ",\"box\":{\"x\":%d,\"y\":%d,\"width\":%d,\"height\":%d}}", box.x,
			   box.y, box.width, box.height);
		comma = ",";
	}
	sb_append(&sb, "]");
	return sb.data;
}

static void append_blur_stats(struct strbuf *sb, struct shale_server *server, struct fx_blur *blur,
			      const struct shale_blur_stats *stats) {
	char blocker[160];
	shale_fx_blur_describe_blocker(server, stats, blocker, sizeof(blocker));
	sb_appendf(sb,
		   "\"path\":\"%s\",\"live\":%s,\"blocked_by\":", shale_blur_path_name(stats->path),
		   shale_blur_path_is_live(stats->path) ? "true" : "false");
	if (stats->blocker) {
		json_escape_append(sb, blocker);
	} else {
		sb_append(sb, "null");
	}
	const struct fx_rect *fx = fx_rect_get(blur);
	sb_appendf(sb,
		   ",\"strength\":%.3f,\"alpha\":%.3f,\"bottom_layer_only\":%s,"
		   "\"size\":[%d,%d],\"frames\":{\"live\":%llu,\"cached\":%llu}}",
		   fx->strength, fx->alpha, fx->background_only ? "true" : "false", blur->width,
		   blur->height, (unsigned long long)stats->live_frames,
		   (unsigned long long)stats->cached_frames);
}

char *ipc_json_blur(struct shale_server *server) {
	struct strbuf sb;
	sb_init(&sb);
	struct blur_data *k = shale_fx_blur_kernel(server);
	sb_appendf(&sb,
		   "{\"version\":6,\"type\":\"blur\",\"kernel\":{"
		   "\"folded_strength\":%.3f,\"passes\":%d,\"radius\":%.3f,"
		   "\"reach_px\":%d,\"noise\":%.4f,\"brightness\":%.4f,"
		   "\"contrast\":%.4f,\"saturation\":%.4f},\"outputs\":[",
		   server->blur_kernel_strength, k->num_passes, k->radius, blur_data_calc_size(k),
		   k->noise, k->brightness, k->contrast, k->saturation);
	bool first = true;
	struct shale_output *output;
	wl_list_for_each(output, &server->outputs, link) {
		sb_append(&sb, first ? "{" : ",{");
		first = false;
		sb_append(&sb, "\"name\":");
		json_escape_append(&sb, output->wlr_output->name);
		bool cache = output->optimized_blur && output->optimized_blur->node.enabled;
		sb_appendf(&sb,
			   ",\"background_cache\":%s,\"background_dirty\":%s,"
			   "\"frames\":%llu,\"background_rebuilds\":%llu}",
			   cache ? "true" : "false",
			   cache && fx_rect_get(output->optimized_blur)->dirty ? "true" : "false",
			   (unsigned long long)output->blur_frames,
			   (unsigned long long)output->blur_cache_rebuilds);
	}
	sb_append(&sb, "],\"nodes\":[");
	first = true;
	int x, y; /* wlr_scene_node_coords is false when the node or an ancestor is disabled. */
	struct shale_toplevel *top;
	wl_list_for_each(top, &server->capture_toplevels, capture_link) {
		if (!top->blur || !wlr_scene_node_coords(&top->blur->node, &x, &y)) {
			continue;
		}
		sb_append(&sb, first ? "{" : ",{");
		first = false;
		sb_appendf(&sb, "\"kind\":\"window\",\"id\":\"0x%x\"", top->id);
		const char *app_id = shale_toplevel_app_id(top);
		sb_append(&sb, ",\"app_id\":");
		json_escape_append(&sb, app_id ? app_id : "");
		sb_append(&sb, ",");
		append_blur_stats(&sb, server, top->blur, &top->blur_stats);
	}
	struct shale_layer_surface *layer;
	wl_list_for_each(layer, &server->layer_surfaces, link) {
		if (!layer->blur || !wlr_scene_node_coords(&layer->blur->node, &x, &y)) {
			continue;
		}
		sb_append(&sb, first ? "{" : ",{");
		first = false;
		sb_append(&sb, "\"kind\":\"layer\",\"namespace\":");
		json_escape_append(&sb, layer->layer_surface->namespace);
		sb_append(&sb, ",");
		append_blur_stats(&sb, server, layer->blur, &layer->blur_stats);
	}
	sb_append(&sb, "]}");
	return sb.data;
}

static const char *renderer_name(struct wlr_renderer *renderer) {
	if (renderer == NULL) {
		return "none";
	}
	if (wlr_renderer_is_pixman(renderer)) {
		return "pixman";
	}
	if (wlr_renderer_is_gles2(renderer)) {
		return "gles2";
	}
	if (fx_get_renderer(renderer) != NULL) {
		return "gles2";
	}
	return "unknown";
}

static bool is_managed(const struct shale_toplevel *toplevel) { return toplevel->id != 0; }

struct blur_tally {
	int active;

	/* Showing the blur of the background instead of one of its
	 * own. */
	int cached;
};

static void tally_blur(struct fx_blur *blur, struct blur_tally *t) {
	int x, y;
	if (blur == NULL || !wlr_scene_node_coords(&blur->node, &x, &y)) {
		return;
	}
	t->active++;
	const struct fx_rect *fx = fx_rect_get(blur);
	if (fx->background_only && fx->strength >= 1.0f) {
		t->cached++;
	}
}

static struct blur_tally count_active_blur_nodes(struct shale_server *server) {
	struct blur_tally t = {0};
	struct shale_toplevel *toplevel;
	wl_list_for_each(toplevel, &server->capture_toplevels, capture_link) {
		if (is_managed(toplevel)) {
			tally_blur(toplevel->blur, &t);
		}
	}
	struct shale_layer_surface *layer;
	wl_list_for_each(layer, &server->layer_surfaces, link) {
		tally_blur(layer->blur, &t);
	}
	return t;
}

char *ipc_json_effects(struct shale_server *server, shale_id d) {
	const char *rname = renderer_name(server->renderer);
	shale_id focused_subspace = shale_focused_subspace(server);
	bool opacity_enabled =
	    shale_config_get_bool_for_subspace(server, focused_subspace, "opacity.enabled", true);
	double opacity_default =
	    shale_config_get_double_for_subspace(server, focused_subspace, "opacity.default", 1.0);
	if (opacity_default < 0.0) {
		opacity_default = 0.0;
	}
	if (opacity_default > 1.0) {
		opacity_default = 1.0;
	}
	int corner_radius = shale_config_get_int_for_subspace(server, d, "corner.radius", 0);
	bool blur_enabled = shale_config_get_bool_for_subspace(server, d, "blur.enabled", false);
	int blur_strength = shale_config_get_int_for_subspace(server, d, "blur.strength", -1);
	/* -1 (the default) renders at full strength. */
	if (blur_strength < 0 || blur_strength > 10) {
		blur_strength = 10;
	}
	const char *animation_profile =
	    shale_config_get_for_subspace(server, d, "animation.profile");
	if (animation_profile == NULL || animation_profile[0] == '\0') {
		animation_profile = "default";
	}
	const char *opacity_text = "false";
	if (opacity_enabled) {
		opacity_text = "true";
	}
	const char *blur_text = "false";
	if (blur_enabled) {
		blur_text = "true";
	}
	const char *animation_text = "false";
	if (shale_anim_profile_is_animated(server, animation_profile)) {
		animation_text = "true";
	}
	struct strbuf sb;
	sb_init(&sb);
	sb_appendf(&sb,
		   "{\"version\":6,\"type\":\"effects\",\"renderer\":\"%s\","
		   "\"opacity\":{\"enabled\":%s,\"default\":%.4f},"
		   "\"blur\":{\"enabled\":%s,\"strength\":%d},"
		   "\"corner\":{\"configured_radius\":%d},"
		   "\"animation\":{\"enabled\":%s,\"profile\":",
		   rname, opacity_text, opacity_default, blur_text, blur_strength, corner_radius,
		   animation_text);
	json_escape_append(&sb, animation_profile);
	sb_append(&sb, "}}");
	return sb.data;
}

char *ipc_json_perf(struct shale_server *server) {
	struct timespec now;
	clock_gettime(CLOCK_MONOTONIC, &now);
	uint64_t now_ns = (uint64_t)now.tv_sec * 1000000000ull + (uint64_t)now.tv_nsec;
	double uptime_s = 0.0;
	if (server->perf.start_ns != 0) {
		uptime_s = (double)(now_ns - server->perf.start_ns) / 1e9;
	}
	double avg_commit_us = 0.0;
	if (server->perf.frames != 0) {
		avg_commit_us =
		    (double)server->perf.commit_ns_total / (double)server->perf.frames / 1e3;
	}
	double max_commit_us = (double)server->perf.commit_ns_max / 1e3;
	double fps = 0.0;
	if (uptime_s > 0.0) {
		fps = (double)server->perf.frames / uptime_s;
	}
	struct blur_tally blur = count_active_blur_nodes(server);
	struct strbuf sb;
	sb_init(&sb);
	sb_appendf(&sb,
		   "{\"version\":6,\"type\":\"perf\","
		   "\"uptime_s\":%.2f,\"frames\":%llu,\"fps\":%.2f,"
		   "\"frames_rendered\":%llu,\"damage_px\":%llu,"
		   "\"commit_us\":{\"avg\":%.3f,\"max\":%.3f},"
		   "\"blur_nodes_active\":%d,\"blur_nodes_cached\":%d,"
		   "\"blur_renderer\":\"shale\",",
		   uptime_s, (unsigned long long)server->perf.frames, fps,
		   (unsigned long long)server->perf.frames_rendered,
		   (unsigned long long)server->perf.damage_px, avg_commit_us, max_commit_us,
		   blur.active, blur.cached);
	sb_appendf(&sb,
		   "\"card_rebuilds\":%llu,\"card_textures\":%llu,\"context_returns\":%llu,"
		   "\"monitors\":{",
		   (unsigned long long)server->perf.card_rebuilds,
		   (unsigned long long)server->perf.card_textures,
		   (unsigned long long)server->perf.context_returns);
	struct shale_output *output;
	wl_list_for_each(output, &server->outputs, link) {
		if (output->link.prev != &server->outputs) {
			sb_append(&sb, ",");
		}
		json_escape_append(&sb, output->wlr_output->name);
		sb_appendf(&sb,
			   ":{\"frames_rendered\":%u,\"commits_refused\":%u,"
			   "\"refreshes_missed\":%u",
			   output->frames_rendered, output->commits_refused,
			   output->refreshes_missed);
		if (output->mirror_source != NULL) {
			sb_append(&sb, ",\"mirror_of\":");
			json_escape_append(&sb, output->mirror_source->wlr_output->name);
			sb_appendf(&sb, ",\"mirror_showing\":%s,\"mirror_frames\":%u,",
				   output->mirror_showing ? "true" : "false",
				   output->mirror_frames);
			sb_append(&sb, "\"mirror_region\":");
			if (output->mirror_region) {
				int width, height;
				wlr_output_effective_resolution(output->wlr_output, &width,
								&height);
				sb_appendf(&sb, "{\"x\":%d,\"y\":%d,\"width\":%d,\"height\":%d}",
					   output->mirror_x, output->mirror_y, width, height);
			} else {
				sb_append(&sb, "null");
			}
		}
		sb_append(&sb, "}");
	}
	sb_append(&sb, "},\"windows\":{");
	const char *comma = "";
	struct shale_toplevel *toplevel;
	wl_list_for_each(toplevel, &server->capture_toplevels, capture_link) {
		struct wlr_surface *surface = shale_toplevel_surface(toplevel);
		if (surface != NULL && is_managed(toplevel)) {
			sb_appendf(&sb, "%s\"%u\":{\"commits\":%u}", comma, toplevel->id,
				   surface->current.seq);
			comma = ",";
		}
	}
	sb_append(&sb, "}}");
	return sb.data;
}
