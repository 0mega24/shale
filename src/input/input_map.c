// SPDX-License-Identifier: BSD-2-Clause
/* Where a touch screen or a tablet is on the monitors: input.monitor and input.map_*. */
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <wlr/types/wlr_cursor.h>
#include <wlr/types/wlr_output.h>
#include <wlr/types/wlr_output_layout.h>
#include <wlr/types/wlr_tablet_tool.h>
#include <wlr/types/wlr_tablet_v2.h>
#include <wlr/types/wlr_touch.h>

#include "base/geometry.h"
#include "input_devices.h"

#define OUTLINE_MS 1000

/* Where `wm --map-position` put the part of a device. It stays when the device or the monitor goes.
 */
struct map_place {
	struct wl_list link;
	char identity[SHALE_MONITOR_IDENTITY_SIZE];
	struct shale_dpoint
	    middle; /* as a share of the monitor, so another mode or scale keeps it */
};

static struct shale_dpoint device_size(struct wlr_input_device *device) {
	if (device->type == WLR_INPUT_DEVICE_TOUCH) {
		const struct wlr_touch *touch = wlr_touch_from_input_device(device);
		return (struct shale_dpoint){touch->width_mm, touch->height_mm};
	}
	const struct wlr_tablet *tablet = wlr_tablet_from_input_device(device);
	return (struct shale_dpoint){tablet->width_mm, tablet->height_mm};
}

bool shale_input_has_place(const struct wlr_input_device *device) {
	return device->type == WLR_INPUT_DEVICE_TOUCH || device->type == WLR_INPUT_DEVICE_TABLET;
}

bool shale_input_has_size(struct wlr_input_device *device) {
	struct shale_dpoint size = device_size(device);
	return size.x > 0 && size.y > 0;
}

static struct shale_dpoint turn_size(struct shale_dpoint size, const struct wlr_output *output) {
	bool on_side = output != NULL && output->transform % 2 != 0;
	return on_side ? (struct shale_dpoint){size.y, size.x} : size;
}

static const char *tablet_monitor(const struct input_record *record) {
	return record->monitor[0] != '\0'
		   ? record->monitor
		   : shale_config_get(record->server, "input.tablet_monitor");
}

static struct wlr_output *tablet_output(struct input_record *record) {
	struct shale_server *server = record->server;
	const char *name = tablet_monitor(record);
	shale_for_each_monitor(m, server) {
		const struct shale_output *output = shale_monitor_output(server, m);
		if (name[0] != '\0' && output != NULL &&
		    shale_monitor_matches_name(server, m, name)) {
			return output->wlr_output;
		}
	}
	return NULL;
}

static struct wlr_output *output_of(struct input_record *record) {
	return record->device->type == WLR_INPUT_DEVICE_TOUCH
		   ? shale_touch_output(record->server, wlr_touch_from_input_device(record->device))
		   : tablet_output(record);
}

/* A part is of one monitor: that of the device, or the only one if the user named none. */
static struct wlr_output *part_output(struct input_record *record, struct wlr_output *output) {
	struct shale_server *server = record->server;
	if (output != NULL || tablet_monitor(record)[0] != '\0' ||
	    wl_list_length(&server->output_layout->outputs) != 1) {
		return output;
	}
	struct wlr_output_layout_output *only =
	    wl_container_of(server->output_layout->outputs.next, only, link);
	return only->output;
}

static struct map_place *place_of(struct input_record *record) {
	struct map_place *place;
	wl_list_for_each(place, &record->server->input_state->map_places, link) {
		if (strcmp(place->identity, record->identity) == 0) {
			return place;
		}
	}
	return NULL;
}

static struct wlr_box place_part(struct input_record *record, struct wlr_box part,
				 struct wlr_box all) {
	const struct map_place *place = place_of(record);
	if (place == NULL) {
		return shale_box_move(part, record->map_position, all);
	}
	part.x = all.x + (int)lround(place->middle.x * all.width - part.width / 2.0);
	part.y = all.y + (int)lround(place->middle.y * all.height - part.height / 2.0);
	return fit_box_to_bounds(part, all);
}

/* The size that the device really has. What is larger than the monitor is cut, and the rest of the
 * device holds the pen at the edge. */
static bool take_actual_size(struct shale_input_map *map, struct shale_dpoint size,
			     const struct wlr_output *output) {
	struct shale_dpoint glass =
	    turn_size((struct shale_dpoint){output->phys_width, output->phys_height}, output);
	if (glass.x <= 0 || glass.y <= 0 || size.x <= 0 || size.y <= 0) {
		return false;
	}
	struct shale_dpoint px = {size.x * map->all.width / glass.x,
				  size.y * map->all.height / glass.y};
	map->part.width = (int)clamp_double(px.x, 1, map->all.width);
	map->part.height = (int)clamp_double(px.y, 1, map->all.height);
	map->scale = (struct shale_dpoint){px.x / map->part.width, px.y / map->part.height};
	return true;
}

static void say_no_glass(struct input_record *record, const struct wlr_output *output) {
	if (!record->told_glass) {
		record->told_glass = true;
		shale_log_warn("input: '%s' covers the whole monitor: input.map_size = actual "
			       "needs the monitor's size in mm, and '%s' does not report it",
			       record->device->name != NULL ? record->device->name : "",
			       output->name);
	}
}

static struct shale_input_map map_now(struct input_record *record, struct wlr_output *output) {
	struct shale_server *server = record->server;
	struct shale_input_map map = {.is_set = true, .output = output, .scale = {1, 1}};
	wlr_output_layout_get_box(server->output_layout, output, &map.all);
	map.part = map.all;
	const struct wlr_output *shown = part_output(record, output);
	struct shale_dpoint size = turn_size(device_size(record->device), output);
	struct shale_length wanted[2];
	if (wlr_box_empty(&map.all)) {
		return map;
	}
	if (record->map_size[0] != '\0' && shown != NULL) {
		if (shale_size_parse(record->map_size, wanted)) {
			map.part = shale_box_resize(map.part, wanted, map.all);
			map.has_part = true;
		} else if (take_actual_size(&map, size, shown)) {
			map.has_part = map.is_actual = true;
		} else {
			say_no_glass(record, shown);
		}
	}
	if (map.has_part) {
		map.part = place_part(record, map.part, map.all);
	}
	if (record->map_keep_shape && !map.is_actual) {
		/* How much wider the device is than the part. */
		double wider = size.x * map.part.height / (size.y * map.part.width);
		if (wider > 1) {
			map.scale.x = wider;
		} else {
			map.scale.y = 1 / wider;
		}
	}
	return map;
}

/* The monitor can go or get another mode while the pen is near. */
static bool map_holds(struct shale_server *server, const struct shale_input_map *map) {
	bool is_here = map->output == NULL; /* wlroots reads it, and it is freed when it goes */
	const struct wlr_output_layout_output *shown;
	wl_list_for_each(shown, &server->output_layout->outputs, link) {
		is_here = is_here || shown->output == map->output;
	}
	if (!map->is_set || !is_here) {
		return false;
	}
	struct wlr_box all;
	wlr_output_layout_get_box(server->output_layout, map->output, &all);
	return wlr_box_equal(&all, &map->all);
}

struct shale_input_map shale_input_map_of(struct shale_server *server,
					  const struct wlr_input_device *device) {
	struct input_record *record = shale_input_record(server, device);
	if (record == NULL) {
		return (struct shale_input_map){0};
	}
	if (!map_holds(server, &record->map)) {
		record->map = map_now(record, output_of(record));
	}
	return record->map;
}

void shale_input_map_renew(struct shale_server *server, const struct wlr_input_device *device) {
	struct input_record *record = shale_input_record(server, device);
	if (record != NULL) {
		record->map.is_set = false;
	}
}

struct shale_dpoint shale_input_map_point(const struct shale_input_map *map,
					  struct shale_dpoint at) {
	at.x = map->part.x + at.x * map->scale.x * map->part.width;
	at.y = map->part.y + at.y * map->scale.y * map->part.height;
	if (map->has_part || map->scale.x > 1 || map->scale.y > 1) {
		wlr_box_closest_point(&map->part, at.x, at.y, &at.x, &at.y);
	}
	return at;
}

bool shale_input_map_box(struct input_record *record, struct wlr_box *box) {
	struct shale_input_map map = map_now(record, output_of(record));
	*box = map.part;
	return map.has_part;
}

/* --- the outline */

void shale_input_map_hide(struct shale_server *server) {
	if (server->input_state->outline) {
		server->input_state->outline = false;
		shale_drop_preview_end(server);
	}
}

static int outline_ends(void *data) {
	shale_input_map_hide(data);
	return 0;
}

static bool is_drawing(struct shale_server *server) {
	const struct shale_tablet_tool *tool;
	wl_list_for_each(tool, &server->tablet_tools, link) {
		if (tool->fallback_down || (tool->tool_v2 != NULL && tool->tool_v2->is_down)) {
			return true;
		}
	}
	return !wl_list_empty(&server->touch_points);
}

/* shortcut: one outline, so of several devices the last one shows. One for each when somebody has
 * parts in several places. */
static void show_outline(struct input_record *record) {
	struct shale_server *server = record->server;
	struct shale_input_state *state = server->input_state;
	struct wlr_box part;
	bool is_used = server->drop_preview != NULL && !state->outline; /* by a drag */
	if (is_used || server->session_locked || is_drawing(server) ||
	    !shale_input_map_box(record, &part)) {
		return;
	}
	if (state->outline_timer == NULL) {
		state->outline_timer = wl_event_loop_add_timer(
		    wl_display_get_event_loop(server->wl_display), outline_ends, server);
	}
	if (server->drop_preview == NULL) {
		shale_drop_preview_begin(server);
	}
	shale_id m = shale_monitor_at(server, part.x, part.y);
	shale_drop_preview_show(server, shale_monitor_subspace(server, m), part, false);
	state->outline = true;
	wl_event_source_timer_update(state->outline_timer, OUTLINE_MS);
}

void shale_input_map_configured(struct input_record *record) {
	char now[sizeof(record->map_shown)];
	snprintf(now, sizeof(now), "%s\n%s\n%s", record->monitor, record->map_size,
		 shale_config_get_for_device(record->server, shale_input_config_device(record),
					     "input.map_position"));
	bool changed = strcmp(now, record->map_shown) != 0;
	snprintf(record->map_shown, sizeof(record->map_shown), "%s", now);
	if (!changed) {
		return;
	}
	record->told_glass = false;
	/* Not at the start, and not for a device that comes. */
	if (record->id != 0 && record->server->config_loads > 0) {
		show_outline(record);
	}
}

/* --- wm --map-position */

static void set_place(struct input_record *record, const struct shale_dpoint *middle) {
	struct map_place *place = place_of(record);
	if (middle == NULL) {
		if (place != NULL) {
			wl_list_remove(&place->link);
			free(place);
		}
		return;
	}
	if (place == NULL) {
		place = shale_xcalloc(1, sizeof(*place));
		snprintf(place->identity, sizeof(place->identity), "%s", record->identity);
		wl_list_insert(&record->server->input_state->map_places, &place->link);
	}
	place->middle = *middle;
}

static const char *move_part(struct input_record *record, enum shale_map_target target, char *err,
			     size_t errlen) {
	struct shale_server *server = record->server;
	const char *name = record->device->name != NULL ? record->device->name : "";
	const struct wlr_output *output = part_output(record, output_of(record));
	if (record->map_size[0] == '\0') {
		snprintf(err, errlen,
			 "'%s' covers its whole monitor: input.map_size gives it a part", name);
		return err;
	}
	if (output == NULL) {
		snprintf(err, errlen, "'%s' has no monitor: input.monitor names one", name);
		return err;
	}
	struct wlr_box all, part;
	if (!shale_input_map_box(record, &part)) {
		snprintf(err, errlen,
			 "monitor '%s' does not report its size in mm: give '%s' an input.map_size "
			 "such as 800x600 or 50%%x50%%",
			 output->name, name);
		return err;
	}
	wlr_output_layout_get_box(server->output_layout, (struct wlr_output *)output, &all);
	struct shale_dpoint at = {server->cursor->x, server->cursor->y};
	const char *what = "pointer";
	if (target == SHALE_MAP_TO_WINDOW) {
		const struct shale_toplevel *window = server->focused_toplevel;
		if (window == NULL) {
			snprintf(err, errlen, "no window has the focus");
			return err;
		}
		at = (struct shale_dpoint){window->box.x + window->box.width / 2.0,
					   window->box.y + window->box.height / 2.0};
		what = "focused window";
	}
	if (target != SHALE_MAP_TO_CONFIG && !wlr_box_contains_point(&all, at.x, at.y)) {
		snprintf(err, errlen, "the %s is not on '%s', the monitor of '%s'", what,
			 output->name, name);
		return err;
	}
	struct shale_dpoint middle = {(at.x - all.x) / all.width, (at.y - all.y) / all.height};
	set_place(record, target == SHALE_MAP_TO_CONFIG ? NULL : &middle);
	show_outline(record);
	return NULL;
}

bool shale_input_map_move(struct shale_server *server, enum shale_map_target target,
			  const char *match, char *err, size_t errlen) {
	bool moved = false, found = false;
	struct input_record *record;
	wl_list_for_each(record, &server->input_state->devices, link) {
		if (!shale_input_has_place(record->device) ||
		    (match[0] != '\0' ? !shale_input_matches(record, match)
				      : record->map_size[0] == '\0')) {
			continue;
		}
		found = true;
		moved = move_part(record, target, err, errlen) == NULL || moved;
	}
	if (!found && match[0] != '\0') {
		snprintf(err, errlen, "no touch screen or tablet '%s'", match);
	} else if (!found) {
		snprintf(err, errlen, "no touch screen or tablet has an input.map_size");
	}
	return moved;
}

bool shale_input_map_check(struct shale_server *server, const char *match,
			   struct shale_config_kv kv, char *err, size_t errlen) {
	bool on = false;
	bool is_actual = strcmp(kv.key, "input.map_size") == 0 && strcmp(kv.value, "actual") == 0;
	bool keeps = strcmp(kv.key, "input.map_keep_shape") == 0 &&
		     shale_config_parse_bool(kv.value, &on) && on;
	struct input_record *record;
	wl_list_for_each(record, &server->input_state->devices, link) {
		if ((!is_actual && !keeps) || !shale_input_has_place(record->device) ||
		    !shale_input_matches(record, match)) {
			continue;
		}
		const struct wlr_output *output = part_output(record, output_of(record));
		if (!shale_input_has_size(record->device)) {
			snprintf(err, errlen,
				 "'%s' does not report its size in mm, which %s = %s needs%s",
				 record->device->name != NULL ? record->device->name : "", kv.key,
				 kv.value,
				 is_actual ? "; a size such as 800x600 or 50%x50% works" : "");
			return false;
		}
		if (is_actual && output != NULL &&
		    (output->phys_width <= 0 || output->phys_height <= 0)) {
			snprintf(
			    err, errlen,
			    "monitor '%s' does not report its size in mm, which %s = %s needs; a "
			    "size such as 800x600 or 50%%x50%% works",
			    output->name, kv.key, kv.value);
			return false;
		}
	}
	return true;
}

void shale_input_map_finish(struct shale_server *server) {
	struct shale_input_state *state = server->input_state;
	struct map_place *place, *next;
	wl_list_for_each_safe(place, next, &state->map_places, link) {
		wl_list_remove(&place->link);
		free(place);
	}
	if (state->outline_timer != NULL) {
		wl_event_source_remove(state->outline_timer);
	}
}
