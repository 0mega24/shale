// SPDX-License-Identifier: BSD-2-Clause
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <scenefx/types/wlr_scene.h>
#include <wlr/types/wlr_layer_shell_v1.h>
#include <wlr/types/wlr_output.h>
#include <wlr/types/wlr_xdg_shell.h>

#include "base/geometry.h"
#include "input/input_devices.h"
#include "ipc.h"
#include "strbuf.h"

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
	enum shale_node_state state = NODE_TILED;
	enum shale_layer layer = LAYER_NORMAL;
	unsigned int flags = 0;
	if (window != NULL) {
		state = window->state;
		layer = window->layer;
		flags = window->flags;
	}
	sb_appendf(sb, "\"state\":\"%s\",\"layer\":\"%s\",",
		   ipc_name_of(ipc_node_states, state, "tiled"),
		   ipc_name_of(ipc_layers, layer, "normal"));
	/* A cell without a window shows the settings of its subspace. */
	struct shale_subspace *d = shale_part_subspace(server, part);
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
		} else {
			sb_append(sb, "\"client\":null");
		}
	} else {
		const struct shale_core_node *node =
		    shale_core_node_find(&server->model, part.node);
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
	sb_append(&sb, "{\"version\":4,\"type\":\"tree\",\"root\":");
	append_part(&sb, server, root, NULL);
	sb_append(&sb, "}");
	return sb.data;
}

static void append_vrr(struct strbuf *sb, const struct shale_output *output) {
	struct shale_vrr_state vrr = shale_vrr_get_state(output);
	sb_appendf(sb, ",\"vrr\":{\"supported\":%s,\"setting\":\"%s\",\"active\":%s}}",
		   vrr.supported ? "true" : "false",
		   ipc_name_of(ipc_vrr_settings, (int)vrr.setting, "off"),
		   vrr.active ? "true" : "false");
}

char *ipc_json_monitors(struct shale_server *server, struct shale_monitor *scope_m,
			struct shale_subspace *scope_d) {
	if (scope_d != NULL) {
		scope_m = scope_d->monitor;
	}
	struct strbuf sb;
	sb_init(&sb);
	sb_append(&sb, "[");
	bool first = true;
	struct shale_monitor *primary = shale_primary_monitor(server);
	for (struct shale_monitor *m = server->mon_head; m != NULL; m = m->next) {
		if (m == server->nowhere || (scope_m != NULL && m != scope_m)) {
			continue;
		}
		if (!first) {
			sb_append(&sb, ",");
		}
		first = false;
		struct wlr_box content = shale_monitor_content_rect(m);
		const char *connector = shale_monitor_connector(m);
		struct shale_monitor_identity identity = shale_monitor_identity_parts(m);
		const char *make = identity.make, *model = identity.model,
			   *serial = identity.serial;
		sb_appendf(&sb,
			   "{\"version\":4,\"type\":\"monitor\",\"id\":\"0x%"
			   "x\",\"name\":",
			   m->id);
		const char *name = connector;
		if (m->name[0] != '\0') {
			name = m->name;
		}
		json_escape_append(&sb, name);
		sb_append(&sb, ",\"connector\":");
		json_escape_append(&sb, connector);
		sb_append(&sb, ",\"identity\":{\"make\":");
		json_escape_append(&sb, make);
		sb_append(&sb, ",\"model\":");
		json_escape_append(&sb, model);
		sb_append(&sb, ",\"serial\":");
		json_escape_append(&sb, serial);
		sb_append(&sb, "},\"transform\":");
		json_escape_append(&sb, shale_output_transform_name(
					    m->output != NULL ? m->output->wlr_output->transform
							      : WL_OUTPUT_TRANSFORM_NORMAL));
		sb_appendf(&sb, ",\"primary\":%s,\"mirror_of\":null",
			   m == primary ? "true" : "false");
		sb_appendf(&sb,
			   ",\"scale\":%.4f,\"enabled\":%s,"
			   "\"rectangle\":{\"x\":%d,\"y\":%d,\"width\":%d,"
			   "\"height\":%d},\"content_rectangle\":{\"x\":%d,\"y\":%d,"
			   "\"width\":%d,\"height\":%d}",
			   m->output != NULL ? m->output->wlr_output->scale : 1.0,
			   m->output != NULL && m->output->wlr_output->enabled ? "true" : "false",
			   m->rectangle.x, m->rectangle.y, m->rectangle.width, m->rectangle.height,
			   content.x, content.y, content.width, content.height);
		append_vrr(&sb, m->output);
	}
	/* Mirrors have no logical monitor; list them so shells can tell which
	 * wl_output only clones another (`mirror_of` is the source connector).
	 */
	struct shale_output *output;
	wl_list_for_each(output, &server->outputs, link) {
		if (output->mirror_source == NULL || scope_m != NULL) {
			continue;
		}
		struct wlr_output *o = output->wlr_output;
		if (!first) {
			sb_append(&sb, ",");
		}
		first = false;
		sb_append(&sb, "{\"version\":4,\"type\":\"monitor\",\"id\":null,"
			       "\"name\":");
		json_escape_append(&sb, o->name);
		sb_append(&sb, ",\"connector\":");
		json_escape_append(&sb, o->name);
		sb_append(&sb, ",\"identity\":{\"make\":");
		json_escape_append(&sb, o->make != NULL ? o->make : "unknown");
		sb_append(&sb, ",\"model\":");
		json_escape_append(&sb, o->model != NULL ? o->model : "unknown");
		sb_append(&sb, ",\"serial\":");
		json_escape_append(&sb, o->serial != NULL ? o->serial : o->name);
		sb_append(&sb, "},\"transform\":");
		json_escape_append(&sb, shale_output_transform_name(o->transform));
		sb_append(&sb, ",\"primary\":false,\"mirror_of\":");
		json_escape_append(&sb, output->mirror_source->wlr_output->name);
		/* A region mirror reports where it was placed. */
		int x = 0, y = 0, width = o->width, height = o->height;
		if (output->mirror_region) {
			x = output->mirror_x;
			y = output->mirror_y;
			wlr_output_effective_resolution(o, &width, &height);
		}
		sb_appendf(&sb,
			   ",\"mirror_frames\":%u,\"mirror_showing\":%s,"
			   "\"mirror_region\":%s,\"scale\":%.4f,"
			   "\"enabled\":true,\"rectangle\":"
			   "{\"x\":%d,\"y\":%d,\"width\":%d,\"height\":%d}",
			   output->mirror_frames, output->mirror_showing ? "true" : "false",
			   output->mirror_region ? "true" : "false", o->scale, x, y, width, height);
		append_vrr(&sb, output);
	}
	sb_append(&sb, "]");
	return sb.data;
}

char *ipc_json_history(struct shale_server *server) {
	struct strbuf sb;
	sb_init(&sb);
	sb_append(&sb, "[");
	const struct shale_window *window = NULL;
	while ((window = shale_window_find_before(&server->model,
						  window != NULL ? window->focused : 0)) != NULL) {
		sb_appendf(&sb, "%s\"0x%x\"", sb.len > 1 ? "," : "", window->id);
	}
	sb_append(&sb, "]");
	return sb.data;
}

char *ipc_json_stack(struct shale_server *server) {
	struct strbuf sb;
	sb_init(&sb);
	sb_append(&sb, "[");
	bool first = true;
	for (struct shale_monitor *m = server->mon_head; m != NULL; m = m->next) {
		for (struct shale_subspace *d = m->subspace_head; d != NULL; d = d->next) {
			shale_for_each_part(part, server, d) {
				if (!first) {
					sb_append(&sb, ",");
				}
				sb_appendf(&sb, "\"0x%x\"", part.id);
				first = false;
			}
		}
	}
	struct shale_floating_entry *entry;
	wl_list_for_each(entry, &server->floating.entries, link) {
		if (entry->toplevel->subspace == NULL) {
			continue;
		}
		if (!first) {
			sb_append(&sb, ",");
		}
		sb_appendf(&sb, "\"0x%x\"", entry->toplevel->id);
		first = false;
	}
	sb_append(&sb, "]");
	return sb.data;
}

static bool window_in_scope(const struct shale_toplevel *window,
			    const struct shale_monitor *scope_m,
			    const struct shale_subspace *scope_d, shale_id only) {
	const struct shale_subspace *d = window->subspace;
	return d != NULL && (only == 0 || window->id == only) &&
	       (scope_d == NULL || d == scope_d) && (scope_m == NULL || d->monitor == scope_m);
}

static void append_window(struct strbuf *sb, struct shale_server *server,
			  struct shale_toplevel *toplevel, bool *first) {
	if (!*first) {
		sb_append(sb, ",");
	}
	*first = false;

	struct shale_subspace *d = toplevel->subspace;
	struct shale_monitor *m = d->monitor;
	const char *app_id = shale_toplevel_app_id(toplevel);
	const char *title = shale_toplevel_title(toplevel);
	bool visible = shale_toplevel_is_visible(toplevel);

	sb_appendf(sb, "{\"id\":\"0x%x\",", toplevel->id);
	sb_append(sb, "\"app_id\":");
	if (app_id == NULL) {
		app_id = "";
	}
	json_escape_append(sb, app_id);
	sb_append(sb, ",\"title\":");
	if (title == NULL) {
		title = "";
	}
	json_escape_append(sb, title);
	sb_appendf(sb, ",\"state\":\"%s\",\"layer\":\"%s\",",
		   ipc_name_of(ipc_node_states, toplevel->state, "tiled"),
		   ipc_name_of(ipc_layers, toplevel->layer, "normal"));
	const char *focused = "false";
	if (shale_toplevel_is_focused(server, toplevel)) {
		focused = "true";
	}
	const char *visible_text = "false";
	if (visible) {
		visible_text = "true";
	}
	sb_appendf(sb, "\"focused\":%s,\"visible\":%s,", focused, visible_text);
	sb_appendf(sb, "\"rectangle\":{\"x\":%d,\"y\":%d,\"width\":%d,\"height\":%d},",
		   toplevel->box.x, toplevel->box.y, toplevel->box.width, toplevel->box.height);
	/* The client's last committed window geometry.  Shale scales it to fit
	 * the box (less borders), so a mismatch here is visible distortion. */
	int content_w = 0, content_h = 0;
	if (toplevel->xdg_toplevel != NULL) {
		content_w = toplevel->xdg_toplevel->base->geometry.width;
		content_h = toplevel->xdg_toplevel->base->geometry.height;
	} else {
		struct wlr_surface *surface = shale_toplevel_surface(toplevel);
		if (surface != NULL) {
			content_w = surface->current.width;
			content_h = surface->current.height;
		}
	}
	sb_appendf(sb, "\"content_size\":{\"width\":%d,\"height\":%d},", content_w, content_h);
	sb_append(sb, "\"monitor\":");
	if (m != server->nowhere) {
		sb_appendf(sb, "{\"id\":\"0x%x\",\"name\":", m->id);
		const char *name = shale_monitor_connector(m);
		if (m->name[0] != '\0') {
			name = m->name;
		}
		json_escape_append(sb, name);
		sb_append(sb, "}");
	} else {
		sb_append(sb, "null");
	}
	sb_appendf(sb, ",\"subspace\":{\"id\":\"0x%x\",\"name\":", d->id);
	json_escape_append(sb, d->name[0] != '\0' ? d->name : "0");
	sb_append(sb, "}}");
}

char *ipc_json_windows(struct shale_server *server, struct shale_monitor *scope_m,
		       struct shale_subspace *scope_d, shale_id only) {
	struct strbuf sb;
	sb_init(&sb);
	sb_append(&sb, "[");
	bool first = true;
	for (struct shale_monitor *m = server->mon_head; m != NULL; m = m->next) {
		for (struct shale_subspace *d = m->subspace_head; d != NULL; d = d->next) {
			shale_for_each_part(part, server, d) {
				struct shale_toplevel *window =
				    shale_placement_window(server, part.window);
				if (window != NULL &&
				    window_in_scope(window, scope_m, scope_d, only)) {
					append_window(&sb, server, window, &first);
				}
			}
		}
	}
	struct shale_floating_entry *entry;
	wl_list_for_each(entry, &server->floating.entries, link) {
		if (window_in_scope(entry->toplevel, scope_m, scope_d, only)) {
			append_window(&sb, server, entry->toplevel, &first);
		}
	}
	sb_append(&sb, "]");
	return sb.data;
}

/* The first one of a workspace, in the order of the config. */
static struct shale_subspace *first_subspace(struct shale_server *server, shale_id workspace) {
	struct shale_subspace *d;
	wl_list_for_each(d, &server->subspaces, line) {
		if (shale_subspace_workspace(server, d) == workspace) {
			return d;
		}
	}
	return NULL;
}

char *ipc_json_workspaces(struct shale_server *server) {
	struct strbuf sb;
	sb_init(&sb);
	sb_append(&sb, "[");
	const char *comma = "";
	struct shale_subspace *first;
	wl_list_for_each(first, &server->subspaces, line) {
		shale_id id = shale_subspace_workspace(server, first);
		if (first_subspace(server, id) != first) {
			continue;
		}
		sb_appendf(&sb, "%s{\"version\":4,\"type\":\"workspace\",\"name\":", comma);
		comma = ",";
		json_escape_append(&sb, first->name);
		sb_append(&sb, ",\"members\":[");
		const char *separator = "";
		struct shale_subspace *d;
		wl_list_for_each(d, &server->subspaces, line) {
			if (shale_subspace_workspace(server, d) != id) {
				continue;
			}
			sb_appendf(&sb, "%s{\"subspace\":\"0x%x\",\"monitor\":", separator, d->id);
			separator = ",";
			if (d->monitor == server->nowhere) {
				sb_append(&sb, "null");
			} else {
				json_escape_append(&sb, d->monitor->name);
			}
			sb_appendf(&sb, ",\"status\":\"%s\"}",
				   shale_monitor_live(d->monitor)	    ? "live"
				   : shale_placement_is_unopened(server, d) ? "unopened"
									    : "parked");
		}
		sb_append(&sb, "]}");
	}
	sb_append(&sb, "]");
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
	sb_appendf(sb,
		   ",\"strength\":%.3f,\"alpha\":%.3f,\"bottom_layer_only\":%s,"
		   "\"size\":[%d,%d],\"frames\":{\"live\":%llu,\"cached\":%llu}}",
		   blur->strength, blur->alpha,
		   blur->should_only_blur_bottom_layer ? "true" : "false", blur->width,
		   blur->height, (unsigned long long)stats->live_frames,
		   (unsigned long long)stats->cached_frames);
}

char *ipc_json_blur(struct shale_server *server) {
	struct strbuf sb;
	sb_init(&sb);
	struct blur_data *k = shale_fx_blur_kernel(server);
	sb_appendf(&sb,
		   "{\"version\":4,\"type\":\"blur\",\"kernel\":{"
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
			   cache && output->optimized_blur->dirty ? "true" : "false",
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
