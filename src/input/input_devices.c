// SPDX-License-Identifier: BSD-2-Clause
/* The settings of each input device: input() of its name wins over input() of its type, and that
 * over the global input.* setting. An empty value is the default of the device. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <libudev.h>
#include <linux/input.h>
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
	OPTION_MAP_KEEP_SHAPE,
	OPTION_MAP_SIZE,
	OPTION_MAP_POSITION,
	OPTION_ENABLED,
	OPTION_DISABLE_WITH_MOUSE,
	OPTION_LAYOUT,
	OPTION_VARIANT,
	OPTION_XKB_OPTIONS,
	OPTION_MODEL,
	OPTION_RULES,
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
    [OPTION_MAP_KEEP_SHAPE] = {.key = "input.map_keep_shape"},
    [OPTION_MAP_SIZE] = {.key = "input.map_size"},
    [OPTION_MAP_POSITION] = {.key = "input.map_position"},
    [OPTION_ENABLED] = {.key = "input.enabled"},
    [OPTION_DISABLE_WITH_MOUSE] = {.key = "input.disable_with_mouse"},
    [OPTION_LAYOUT] = {.key = "keyboard.layout"},
    [OPTION_VARIANT] = {.key = "keyboard.variant"},
    [OPTION_XKB_OPTIONS] = {.key = "keyboard.options"},
    [OPTION_MODEL] = {.key = "keyboard.model"},
    [OPTION_RULES] = {.key = "keyboard.rules"},
};

#define WORD_COUNT (sizeof(options[0].words) / sizeof(options[0].words[0]))

static bool is_pointer(const struct wlr_input_device *device) {
	return device->type == WLR_INPUT_DEVICE_POINTER;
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

/* The kernel makes a device for each part of a USB or Bluetooth board, and adds such a word when
 * one interface has several of them (hidinput_allocate). The letters can come from two of them: QMK
 * sends more than six keys at once from a part of its own. */
static void cut_part_words(char *name) {
	static const char *const words[] = {" Keyboard",
					    " Keypad",
					    " Mouse",
					    " Stylus",
					    " Pen",
					    " Touchscreen",
					    " Touchpad",
					    " System Control",
					    " Consumer Control",
					    " Wireless Radio Control",
					    " System Multi Axis"};
	bool cut;
	do { /* a board can have such a name itself */
		cut = false;
		for (size_t i = 0; i < sizeof(words) / sizeof(words[0]); i++) {
			size_t length = strlen(name), word = strlen(words[i]);
			if (length > word && strcmp(name + length - word, words[i]) == 0) {
				name[length - word] = '\0';
				cut = true;
			}
		}
	} while (cut);
}

void shale_input_device_identify(struct input_record *record) {
	const char *name = record->device->name != NULL ? record->device->name : "";
	snprintf(record->board, sizeof(record->board), "%s", name);
	cut_part_words(record->board);
	struct libinput_device *libinput = libinput_of(record->device);
	unsigned int vendor = libinput != NULL ? libinput_device_get_id_vendor(libinput) : 0;
	unsigned int product = libinput != NULL ? libinput_device_get_id_product(libinput) : 0;
	if (vendor == 0 && product == 0) {
		snprintf(record->identity, sizeof(record->identity), "unknown:unknown:%s",
			 record->board);
		return;
	}
	/* uniq is the serial number of USB, and over Bluetooth the address. */
	struct udev_device *node = libinput_device_get_udev_device(libinput);
	struct udev_device *input =
	    node != NULL ? udev_device_get_parent_with_subsystem_devtype(node, "input", NULL)
			 : NULL;
	const char *serial = input != NULL ? udev_device_get_sysattr_value(input, "uniq") : NULL;
	if (node != NULL && (serial == NULL || serial[0] == '\0')) {
		serial = udev_device_get_property_value(node, "ID_SERIAL_SHORT");
	}
	bool has_serial = serial != NULL && serial[0] != '\0';
	snprintf(record->identity, sizeof(record->identity), "%04x:%04x:%s%s%s", vendor, product,
		 record->board, has_serial ? ":" : "", has_serial ? serial : "");
	udev_device_unref(node);
}

struct shale_config_device shale_input_config_device(const struct input_record *record) {
	return (struct shale_config_device){
	    .identity = record->identity,
	    .name = record->device->name != NULL ? record->device->name : "",
	    .board = record->board,
	    .type = shale_input_device_type(record->device)};
}

struct shale_config_device shale_input_find_config_device(struct shale_server *server,
							  const char *match) {
	const struct input_record *record;
	wl_list_for_each_reverse(record, &server->input_state->devices, link) {
		const char *name = record->device->name;
		if (strcmp(record->identity, match) == 0 || strcmp(record->board, match) == 0 ||
		    (name != NULL && strcmp(name, match) == 0)) {
			return shale_input_config_device(record);
		}
	}
	return (struct shale_config_device){.name = match};
}

bool shale_input_matches(struct input_record *record, const char *match) {
	const struct shale_config_device all = shale_input_config_device(record);
	return strcmp(all.identity, match) == 0 || strcmp(all.name, match) == 0 ||
	       strcmp(all.board, match) == 0 ||
	       (strncmp(match, "type:", 5) == 0 && strcmp(all.type, match + 5) == 0);
}

/* A line for a board is for the devices of it that have the option. */
static bool is_for_board(struct input_record *record, const char *key, const char *text) {
	const struct shale_config_device all = shale_input_config_device(record);
	struct shale_config_device whole = {.identity = all.identity};
	if (strcmp(all.board, all.name) != 0) {
		whole.board = all.board;
	}
	return shale_config_get_for_device(record->server, whole, key) == text;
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
	case OPTION_MAP_KEEP_SHAPE:
	case OPTION_MAP_SIZE:
	case OPTION_MAP_POSITION:
	case OPTION_ENABLED:
	case OPTION_DISABLE_WITH_MOUSE:
	case OPTION_LAYOUT: /* and these of xkb */
	case OPTION_VARIANT:
	case OPTION_XKB_OPTIONS:
	case OPTION_MODEL:
	case OPTION_RULES:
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

/* Not one with keys: it is the way back, and the one into a locked session. */
static bool can_be_off(struct wlr_input_device *device) {
	struct libinput_device *libinput = libinput_of(device);
	return libinput != NULL && device->type != WLR_INPUT_DEVICE_SWITCH &&
	       !libinput_device_has_capability(libinput, LIBINPUT_DEVICE_CAP_KEYBOARD) &&
	       (libinput_device_config_send_events_get_modes(libinput) &
		LIBINPUT_CONFIG_SEND_EVENTS_DISABLED) != 0;
}

/* The pointer inside a laptop, such as a trackpoint, is on no such bus. The media keys of a
 * keyboard are a pointer with a wheel and no button. */
static bool is_mouse(struct wlr_input_device *device) {
	struct libinput_device *libinput = libinput_of(device);
	if (libinput == NULL || strcmp(shale_input_device_type(device), "pointer") != 0) {
		return false;
	}
	unsigned int bus = libinput_device_get_id_bustype(libinput);
	return (bus == BUS_USB || bus == BUS_BLUETOOTH) &&
	       libinput_device_pointer_has_button(libinput, BTN_LEFT) == 1;
}

void shale_input_update_active(struct shale_server *server) {
	bool mouse = false;
	struct input_record *record;
	wl_list_for_each(record, &server->input_state->devices, link) {
		mouse = mouse || (is_mouse(record->device) && !record->disabled);
	}
	wl_list_for_each(record, &server->input_state->devices, link) {
		bool active = !record->disabled && !(record->disabled_with_mouse && mouse);
		if (active != record->active) {
			record->active = active;
			libinput_device_config_send_events_set_mode(
			    libinput_of(record->device),
			    active ? LIBINPUT_CONFIG_SEND_EVENTS_ENABLED
				   : LIBINPUT_CONFIG_SEND_EVENTS_DISABLED);
			shale_events_changed(server, SHALE_EVENTS_DEVICES);
		}
	}
}

static bool is_map_option(enum device_option option) {
	return option == OPTION_MAP_KEEP_SHAPE || option == OPTION_MAP_SIZE ||
	       option == OPTION_MAP_POSITION;
}

/* Some of these need the mm of the device. */
static bool apply_map_option(struct input_record *record, enum device_option option,
			     const char *text) {
	if (!shale_input_has_place(record->device)) {
		return false;
	}
	bool sized = shale_input_has_size(record->device);
	if (option == OPTION_MAP_KEEP_SHAPE) {
		bool on = text[0] != '\0' && parse_value(option, text) != 0;
		record->map_keep_shape = on && sized;
		return sized || !on;
	}
	if (option == OPTION_MAP_SIZE) {
		bool lacks = strcmp(text, "actual") == 0 && !sized;
		snprintf(record->map_size, sizeof(record->map_size), "%s", lacks ? "" : text);
		return !lacks;
	}
	return shale_position_parse(text, record->map_position);
}

/* Sets the option to the text of the config; empty is the default. False if the device cannot. */
static bool apply_option(struct input_record *record, enum device_option option, const char *text) {
	if (option >= OPTION_LAYOUT) { /* shale_input_apply_keyboard sets them all at once */
		return record->device->type == WLR_INPUT_DEVICE_KEYBOARD && !record->is_virtual;
	}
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
		return shale_input_has_place(record->device);
	}
	if (is_map_option(option)) {
		return apply_map_option(record, option, text);
	}
	if (option == OPTION_ENABLED) {
		bool off = text[0] != '\0' && parse_value(option, text) == 0;
		record->disabled = off && can_be_off(record->device);
		return record->disabled == off;
	}
	if (option == OPTION_DISABLE_WITH_MOUSE) {
		bool off = text[0] != '\0' && parse_value(option, text) != 0;
		record->disabled_with_mouse =
		    off && can_be_off(record->device) && !is_mouse(record->device);
		return record->disabled_with_mouse == off;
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
	const struct shale_config_device device = shale_input_config_device(record);
	record->lacks = 0;
	for (int i = 0; i < OPTION_COUNT; i++) {
		const char *global = shale_config_get(server, options[i].key);
		const char *text = shale_config_get_for_device(server, device, options[i].key);
		bool lacks_size =
		    is_map_option((enum device_option)i) && shale_input_has_place(record->device);
		/* A global setting is for the devices that have it. */
		if (apply_option(record, (enum device_option)i, text) ||
		    (text == global && !lacks_size) || text[0] == '\0') {
			continue;
		}
		record->lacks |= 1U << i;
		if ((record->told & (1U << i)) == 0 &&
		    !is_for_board(record, options[i].key, text)) {
			shale_log_warn("input: '%s' does not support %s = %s%s", device.name,
				       options[i].key, text,
				       lacks_size ? ": it does not report its size in mm" : "");
		}
	}
	record->told = record->lacks;
	if (shale_input_has_place(record->device)) {
		shale_input_map_configured(record);
	}
}

bool shale_input_device_setting(struct input_record *record, size_t index,
				struct shale_input_setting *out) {
	if (index >= OPTION_COUNT) {
		return false;
	}
	enum device_option option = (enum device_option)index;
	*out = (struct shale_input_setting){.name = strchr(options[option].key, '.') + 1,
					    .lacks = (record->lacks & (1U << index)) != 0};
	if (option >= OPTION_LAYOUT) {
		out->has = record->device->type == WLR_INPUT_DEVICE_KEYBOARD && !record->is_virtual;
		out->is_word = true;
		snprintf(out->text, sizeof(out->text), "%s",
			 shale_config_get_for_device(record->server,
						     shale_input_config_device(record),
						     options[option].key));
		return true;
	}
	if (option == OPTION_SCROLL_SPEED) {
		out->has = is_pointer(record->device);
		snprintf(out->text, sizeof(out->text), "%g", record->scroll_speed);
		return true;
	}
	if (option == OPTION_MONITOR) {
		out->has = shale_input_has_place(record->device);
		out->is_word = true;
		snprintf(out->text, sizeof(out->text), "%s", record->monitor);
		return true;
	}
	if (is_map_option(option)) {
		out->has = shale_input_has_place(record->device);
		out->is_word = option != OPTION_MAP_KEEP_SHAPE;
		const char *text = shale_config_get_for_device(
		    record->server, shale_input_config_device(record), options[option].key);
		if (option == OPTION_MAP_KEEP_SHAPE) {
			text = record->map_keep_shape ? "true" : "false";
		} else if (option == OPTION_MAP_SIZE) {
			text = record->map_size;
		}
		snprintf(out->text, sizeof(out->text), "%s", text);
		return true;
	}
	if (option == OPTION_ENABLED || option == OPTION_DISABLE_WITH_MOUSE) {
		bool value =
		    option == OPTION_ENABLED ? !record->disabled : record->disabled_with_mouse;
		out->has = can_be_off(record->device) &&
			   (option == OPTION_ENABLED || !is_mouse(record->device));
		snprintf(out->text, sizeof(out->text), "%s", value ? "true" : "false");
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

struct input_record *shale_input_record(struct shale_server *server,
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
	const struct input_record *record = shale_input_record(server, &pointer->base);
	return record != NULL ? record->scroll_speed : 1;
}

const char *shale_input_monitor(struct shale_server *server,
				const struct wlr_input_device *device) {
	const struct input_record *record = shale_input_record(server, device);
	return record != NULL ? record->monitor : "";
}

void shale_input_touch_is_lost(struct shale_server *server, const struct wlr_input_device *device) {
	struct input_record *record = shale_input_record(server, device);
	if (record != NULL && !record->lost_touch) {
		record->lost_touch = true;
		shale_log_warn("input: '%s' is ignored: there are several monitors and none is "
			       "assigned to it; set input.monitor for this device",
			       device->name != NULL ? device->name : "");
	}
}
