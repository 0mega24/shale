// SPDX-License-Identifier: BSD-2-Clause
/* The settings of each input device: input() of its name wins over input() of its type, and that
 * over the global input.* setting. An empty value is the default of the device. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <wlr/backend/libinput.h>
#include <wlr/types/wlr_input_device.h>
#include <wlr/types/wlr_pointer.h>

#include "input_devices.h"

enum device_option {
	OPTION_TAP,
	OPTION_DRAG_LOCK,
	OPTION_NATURAL_SCROLL,
	OPTION_LEFT_HANDED,
	OPTION_ACCEL_SPEED,
	OPTION_ACCEL_PROFILE,
	OPTION_SCROLL_METHOD,
	OPTION_SCROLL_SPEED,
	OPTION_CLICK_METHOD,
	OPTION_MIDDLE_EMULATION,
	OPTION_TYPING,
	OPTION_MONITOR,
	OPTION_COUNT,
};

/* The words are those of choices[] in config_schema.c. An option without words is a number or a
 * boolean.
 */
static const struct {
	const char *key;
	struct {
		const char *name;
		int value;
	} words[4];
} options[OPTION_COUNT] = {
    [OPTION_TAP] = {.key = "input.tap_to_click"},
    [OPTION_DRAG_LOCK] = {.key = "input.drag_lock"},
    [OPTION_NATURAL_SCROLL] = {.key = "input.natural_scroll"},
    [OPTION_LEFT_HANDED] = {.key = "input.left_handed"},
    [OPTION_ACCEL_SPEED] = {.key = "input.accel_speed"},
    [OPTION_ACCEL_PROFILE] = {"input.accel_profile",
			      {{"adaptive", LIBINPUT_CONFIG_ACCEL_PROFILE_ADAPTIVE},
			       {"flat", LIBINPUT_CONFIG_ACCEL_PROFILE_FLAT}}},
    [OPTION_SCROLL_METHOD] = {"input.scroll_method",
			      {{"none", LIBINPUT_CONFIG_SCROLL_NO_SCROLL},
			       {"two_finger", LIBINPUT_CONFIG_SCROLL_2FG},
			       {"edge", LIBINPUT_CONFIG_SCROLL_EDGE},
			       {"on_button_down", LIBINPUT_CONFIG_SCROLL_ON_BUTTON_DOWN}}},
    [OPTION_SCROLL_SPEED] = {.key = "input.scroll_speed"},
    [OPTION_CLICK_METHOD] = {"input.click_method",
			     {{"none", LIBINPUT_CONFIG_CLICK_METHOD_NONE},
			      {"button_areas", LIBINPUT_CONFIG_CLICK_METHOD_BUTTON_AREAS},
			      {"clickfinger", LIBINPUT_CONFIG_CLICK_METHOD_CLICKFINGER}}},
    [OPTION_MIDDLE_EMULATION] = {.key = "input.middle_emulation"},
    [OPTION_TYPING] = {.key = "input.disable_while_typing"},
    [OPTION_MONITOR] = {.key = "input.monitor"},
};

#define WORD_COUNT (sizeof(options[0].words) / sizeof(options[0].words[0]))

static bool is_pointer(const struct wlr_input_device *device) {
	return device->type == WLR_INPUT_DEVICE_POINTER;
}

static bool can_have_monitor(const struct wlr_input_device *device) {
	return device->type == WLR_INPUT_DEVICE_TOUCH || device->type == WLR_INPUT_DEVICE_TABLET;
}

static struct libinput_device *libinput_of(struct wlr_input_device *device) {
	if (!wlr_input_device_is_libinput(device)) {
		return NULL;
	}
	return wlr_libinput_get_device_handle(device);
}

const char *shale_input_device_type(struct wlr_input_device *device) {
	switch (device->type) {
	case WLR_INPUT_DEVICE_KEYBOARD:
		return "keyboard";
	case WLR_INPUT_DEVICE_TOUCH:
		return "touch";
	case WLR_INPUT_DEVICE_TABLET:
		return "tablet";
	case WLR_INPUT_DEVICE_TABLET_PAD:
		return "tablet_pad";
	case WLR_INPUT_DEVICE_SWITCH:
		return "switch";
	case WLR_INPUT_DEVICE_POINTER:
		break;
	}
	struct libinput_device *libinput = libinput_of(device);
	if (libinput != NULL && libinput_device_config_tap_get_finger_count(libinput) > 0) {
		return "touchpad";
	}
	return "pointer";
}

const char *shale_input_type_of(struct shale_server *server, const char *name) {
	struct input_record *record;
	wl_list_for_each(record, &server->input_state->devices, link) {
		if (record->device->name != NULL && strcmp(record->device->name, name) == 0) {
			return shale_input_device_type(record->device);
		}
	}
	return NULL;
}

static bool device_has(struct libinput_device *device, enum device_option option) {
	switch (option) {
	case OPTION_TAP:
	case OPTION_DRAG_LOCK:
		return libinput_device_config_tap_get_finger_count(device) > 0;
	case OPTION_NATURAL_SCROLL:
		return libinput_device_config_scroll_has_natural_scroll(device) != 0;
	case OPTION_LEFT_HANDED:
		return libinput_device_config_left_handed_is_available(device) != 0;
	case OPTION_ACCEL_SPEED:
	case OPTION_ACCEL_PROFILE:
		return libinput_device_config_accel_is_available(device) != 0;
	case OPTION_SCROLL_METHOD:
		return libinput_device_config_scroll_get_methods(device) != 0;
	case OPTION_CLICK_METHOD:
		return libinput_device_config_click_get_methods(device) != 0;
	case OPTION_MIDDLE_EMULATION:
		return libinput_device_config_middle_emulation_is_available(device) != 0;
	case OPTION_TYPING:
		return libinput_device_config_dwt_is_available(device) != 0;
	case OPTION_SCROLL_SPEED: /* these are of shale, not of libinput */
	case OPTION_MONITOR:
	case OPTION_COUNT:
		break;
	}
	return false;
}

/* The value in effect of an option that is no number. */
static int device_get(struct libinput_device *device, enum device_option option) {
	switch (option) {
	case OPTION_TAP:
		return libinput_device_config_tap_get_enabled(device);
	case OPTION_DRAG_LOCK:
		return libinput_device_config_tap_get_drag_lock_enabled(device);
	case OPTION_NATURAL_SCROLL:
		return libinput_device_config_scroll_get_natural_scroll_enabled(device);
	case OPTION_LEFT_HANDED:
		return libinput_device_config_left_handed_get(device);
	case OPTION_ACCEL_PROFILE:
		return libinput_device_config_accel_get_profile(device);
	case OPTION_SCROLL_METHOD:
		return libinput_device_config_scroll_get_method(device);
	case OPTION_CLICK_METHOD:
		return libinput_device_config_click_get_method(device);
	case OPTION_MIDDLE_EMULATION:
		return libinput_device_config_middle_emulation_get_enabled(device);
	case OPTION_TYPING:
		return libinput_device_config_dwt_get_enabled(device);
	default:
		return 0;
	}
}

static int device_default(struct libinput_device *device, enum device_option option) {
	switch (option) {
	case OPTION_TAP:
		return libinput_device_config_tap_get_default_enabled(device);
	case OPTION_DRAG_LOCK:
		return libinput_device_config_tap_get_default_drag_lock_enabled(device);
	case OPTION_NATURAL_SCROLL:
		return libinput_device_config_scroll_get_default_natural_scroll_enabled(device);
	case OPTION_LEFT_HANDED:
		return libinput_device_config_left_handed_get_default(device);
	case OPTION_ACCEL_PROFILE:
		return libinput_device_config_accel_get_default_profile(device);
	case OPTION_SCROLL_METHOD:
		return libinput_device_config_scroll_get_default_method(device);
	case OPTION_CLICK_METHOD:
		return libinput_device_config_click_get_default_method(device);
	case OPTION_MIDDLE_EMULATION:
		return libinput_device_config_middle_emulation_get_default_enabled(device);
	case OPTION_TYPING:
		return libinput_device_config_dwt_get_default_enabled(device);
	default:
		return 0;
	}
}

struct option_value {
	enum device_option option;
	int value;
};

static enum libinput_config_status device_set(struct libinput_device *device,
					      struct option_value set) {
	switch (set.option) {
	case OPTION_TAP:
		return libinput_device_config_tap_set_enabled(
		    device, (enum libinput_config_tap_state)set.value);
	case OPTION_DRAG_LOCK:
		return libinput_device_config_tap_set_drag_lock_enabled(
		    device, (enum libinput_config_drag_lock_state)set.value);
	case OPTION_NATURAL_SCROLL:
		return libinput_device_config_scroll_set_natural_scroll_enabled(device, set.value);
	case OPTION_LEFT_HANDED:
		return libinput_device_config_left_handed_set(device, set.value);
	case OPTION_ACCEL_PROFILE:
		return libinput_device_config_accel_set_profile(
		    device, (enum libinput_config_accel_profile)set.value);
	case OPTION_SCROLL_METHOD:
		return libinput_device_config_scroll_set_method(
		    device, (enum libinput_config_scroll_method)set.value);
	case OPTION_CLICK_METHOD:
		return libinput_device_config_click_set_method(
		    device, (enum libinput_config_click_method)set.value);
	case OPTION_MIDDLE_EMULATION:
		return libinput_device_config_middle_emulation_set_enabled(
		    device, (enum libinput_config_middle_emulation_state)set.value);
	case OPTION_TYPING:
		return libinput_device_config_dwt_set_enabled(
		    device, (enum libinput_config_dwt_state)set.value);
	default:
		return LIBINPUT_CONFIG_STATUS_UNSUPPORTED;
	}
}

/* The schema has checked the text, so it is a word of the option or a boolean. */
static int parse_value(enum device_option option, const char *text) {
	for (size_t i = 0; i < WORD_COUNT && options[option].words[i].name != NULL; i++) {
		if (strcmp(options[option].words[i].name, text) == 0) {
			return options[option].words[i].value;
		}
	}
	bool value = false;
	shale_config_parse_bool(text, &value);
	return value;
}

/* Sets the option to the text of the config; empty is the default. False if the device cannot. */
static bool apply_option(struct input_record *record, enum device_option option, const char *text) {
	if (option == OPTION_SCROLL_SPEED) {
		record->scroll_speed = 1;
		if (text[0] != '\0') {
			record->scroll_speed = atof(text);
		}
		return is_pointer(record->device);
	}
	if (option == OPTION_MONITOR) {
		snprintf(record->monitor, sizeof(record->monitor), "%s", text);
		record->lost_touch = false;
		return can_have_monitor(record->device);
	}
	struct libinput_device *device = libinput_of(record->device);
	if (device == NULL || !device_has(device, option)) {
		return false;
	}
	if (option == OPTION_ACCEL_SPEED) {
		double speed = libinput_device_config_accel_get_default_speed(device);
		if (text[0] != '\0') {
			speed = atof(text);
		}
		return libinput_device_config_accel_set_speed(device, speed) ==
		       LIBINPUT_CONFIG_STATUS_SUCCESS;
	}
	struct option_value set = {option, device_default(device, option)};
	if (text[0] != '\0') {
		set.value = parse_value(option, text);
	}
	return device_set(device, set) == LIBINPUT_CONFIG_STATUS_SUCCESS;
}

void shale_input_device_configure(struct input_record *record) {
	struct shale_server *server = record->server;
	const char *name = record->device->name;
	if (name == NULL) {
		name = "";
	}
	struct shale_config_device device = {name, shale_input_device_type(record->device)};
	record->lacks = 0;
	for (int i = 0; i < OPTION_COUNT; i++) {
		const char *global = shale_config_get(server, options[i].key);
		const char *text = shale_config_get_for_device(server, device, options[i].key);
		/* A global setting is for the devices that have it. */
		if (apply_option(record, (enum device_option)i, text) || text == global ||
		    text[0] == '\0') {
			continue;
		}
		record->lacks |= 1U << i;
		if ((record->told & (1U << i)) == 0) {
			shale_log_warn("input: '%s' has no %s = %s", name, options[i].key, text);
		}
	}
	record->told = record->lacks;
}

bool shale_input_device_setting(struct input_record *record, size_t index,
				struct shale_input_setting *out) {
	if (index >= OPTION_COUNT) {
		return false;
	}
	enum device_option option = (enum device_option)index;
	*out = (struct shale_input_setting){.name = options[option].key + strlen("input."),
					    .lacks = (record->lacks & (1U << index)) != 0};
	if (option == OPTION_SCROLL_SPEED) {
		out->has = is_pointer(record->device);
		snprintf(out->text, sizeof(out->text), "%g", record->scroll_speed);
		return true;
	}
	if (option == OPTION_MONITOR) {
		out->has = can_have_monitor(record->device);
		out->is_word = true;
		snprintf(out->text, sizeof(out->text), "%s", record->monitor);
		return true;
	}
	struct libinput_device *device = libinput_of(record->device);
	out->has = device != NULL && device_has(device, option);
	if (!out->has) {
		return true;
	}
	if (option == OPTION_ACCEL_SPEED) {
		snprintf(out->text, sizeof(out->text), "%g",
			 libinput_device_config_accel_get_speed(device));
		return true;
	}
	int value = device_get(device, option);
	out->is_word = options[option].words[0].name != NULL;
	const char *text = "false";
	if (out->is_word) {
		text = "other";
	} else if (value != 0) {
		text = "true";
	}
	for (size_t i = 0; i < WORD_COUNT && options[option].words[i].name != NULL; i++) {
		if (options[option].words[i].value == value) {
			text = options[option].words[i].name;
		}
	}
	snprintf(out->text, sizeof(out->text), "%s", text);
	return true;
}

static struct input_record *record_of(struct shale_server *server,
				      const struct wlr_input_device *device) {
	struct input_record *record;
	wl_list_for_each(record, &server->input_state->devices, link) {
		if (record->device == device) {
			return record;
		}
	}
	return NULL;
}

double shale_input_scroll_speed(struct shale_server *server, const struct wlr_pointer *pointer) {
	const struct input_record *record = record_of(server, &pointer->base);
	return record != NULL ? record->scroll_speed : 1;
}

const char *shale_input_monitor(struct shale_server *server,
				const struct wlr_input_device *device) {
	const struct input_record *record = record_of(server, device);
	return record != NULL ? record->monitor : "";
}

void shale_input_touch_is_lost(struct shale_server *server, const struct wlr_input_device *device) {
	struct input_record *record = record_of(server, device);
	if (record != NULL && !record->lost_touch) {
		record->lost_touch = true;
		shale_log_warn("input: '%s' is dead: there are several monitors, and none is known "
			       "for it; input.monitor of the device names it",
			       device->name != NULL ? device->name : "");
	}
}
