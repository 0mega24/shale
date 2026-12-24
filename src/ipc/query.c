// SPDX-License-Identifier: BSD-2-Clause
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <wlr/types/wlr_layer_shell_v1.h>
#include <wlr/types/wlr_output.h>
#include <wlr/types/wlr_xdg_shell.h>

#include "base/geometry.h"
#include "input/input_devices.h"
#include "ipc.h"
#include "strbuf.h"
#include "render/fx/scene.h"

/* `share`: of the split above, for a child of one that is in the answer. */
static void append_part(struct strbuf *sb, struct shale_server *server, struct shale_part part,
			const double *share) {
	if (part.id == 0) {
		sb_append(sb, "null");
		return;
	}
	struct shale_toplevel *window = shale_placement_window(server, part.window);
	struct wlr_box box = shale_part_rect(server, part);
	sb_append(sb, "{");
	if (part.kind != SHALE_PART_SPLIT) {
		sb_appendf(sb, "\"id\":\"0x%x\",", part.id);
	}
	if (share != NULL) {
		sb_appendf(sb, "\"share\":%.4f,", *share);
	}
	sb_appendf(sb, "\"rectangle\":{\"x\":%d,\"y\":%d,\"width\":%d,\"height\":%d},", box.x,
		   box.y, box.width, box.height);
	/* A split and an empty cell show as a normal tiled window. */
	int state = SHALE_WINDOW_TILED;
	enum shale_layer layer = LAYER_NORMAL;
	unsigned int flags = 0;
	if (window != NULL) {
		state = shale_toplevel_is_fullscreen(window)
			    ? IPC_FULLSCREEN
			    : (int)shale_toplevel_window(window)->mode;
		layer = window->layer;
		flags = shale_toplevel_flags(window);
	}
	sb_appendf(sb, "\"state\":\"%s\",\"layer\":\"%s\",",
		   ipc_name_of(ipc_node_states, state, "tiled"),
		   ipc_name_of(ipc_layers, layer, "normal"));
	/* A cell without a window shows the settings of its subspace. */
	shale_id d = shale_part_subspace(server, part);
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

	if (part.kind != SHALE_PART_SPLIT) {
		sb_append(sb, "\"type\":\"leaf\",");
		if (window != NULL) {
			sb_append(sb, "\"client\":{\"app_id\":");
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
			sb_appendf(sb, ",\"content_size\":{\"width\":%d,\"height\":%d}", width,
				   height);
		} else {
			sb_append(sb, "\"client\":null");
		}
	} else {
		const struct shale_node *node = shale_node_find(&server->model, part.node);
		bool of_space = node->first == 0; /* the split that a preselected space makes */
		bool stacked = of_space ? node->preselect_direction == SHALE_NORTH ||
					      node->preselect_direction == SHALE_SOUTH
					: node->stacked;
		sb_appendf(sb, "\"type\":\"container\",\"split_type\":\"%s\",\"children\":[",
			   stacked ? "horizontal" : "vertical");
		struct shale_part child;
		double part_share = 0;
		for (int i = 0;
		     (child = shale_part_find_child(&server->model, part, i, &part_share)).id != 0;
		     i++) {
			sb_append(sb, i > 0 ? "," : "");
			append_part(sb, server, child, &part_share);
		}
		sb_append(sb, "]");
	}
	sb_append(sb, "}");
}

char *ipc_json_tree(struct shale_server *server, struct shale_part root) {
	struct strbuf sb;
	sb_init(&sb);
	sb_append(&sb, "{\"version\":5,\"type\":\"tree\",\"root\":");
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
	sb_appendf(sb, ",\"type\":\"%s\",\"settings\":{", shale_input_device_type(record->device));
	struct shale_input_setting setting;
	const char *comma = "";
	for (size_t i = 0; shale_input_device_setting(record, i, &setting); i++) {
		if (setting.has) {
			const char *quote = "";
			if (setting.is_word) {
				quote = "\"";
			}
			sb_appendf(sb, "%s\"%s\":%s%s%s", comma, setting.name, quote, setting.text,
				   quote);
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
	sb_append(sb, "]}");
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

static void append_blur_stats(struct strbuf *sb, struct shale_server *server,
			      struct wlr_scene_blur *blur, const struct shale_blur_stats *stats) {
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
		   "{\"version\":5,\"type\":\"blur\",\"kernel\":{"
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
