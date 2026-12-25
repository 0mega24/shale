// SPDX-License-Identifier: BSD-2-Clause
/* The libinput side of the pointers in fake_input.c: a touchpad and a mouse with the options that
 * such a device has. Each function takes the place of the one in libinput. */
#include <string.h>

#include <libudev.h>
#include <linux/input.h>

#include <wlr/backend/libinput.h>
#include <wlr/types/wlr_input_device.h>
#include <wlr/types/wlr_keyboard.h>

enum option {
	TAP,
	DRAG_LOCK,
	NATURAL,
	LEFT,
	PROFILE,
	SCROLL,
	CLICK,
	MIDDLE,
	TYPING,
	SENDS,
	OPTIONS
};

/* takes: the values that an option can have besides 0, as bits; 0 when the device lacks it. */
struct libinput_device {
	const char *name;
	unsigned vendor, product;
	const char *uniq; /* the serial number, over Bluetooth the address */
	uint32_t takes[OPTIONS];
	int defaults[OPTIONS];
	int values[OPTIONS];
	double speed;
};

static struct libinput_device devices[] = {
    {.name = "fake touchpad",
     .takes = {[TAP] = 1,
	       [DRAG_LOCK] = 1,
	       [NATURAL] = 1,
	       [LEFT] = 1,
	       [PROFILE] =
		   LIBINPUT_CONFIG_ACCEL_PROFILE_FLAT | LIBINPUT_CONFIG_ACCEL_PROFILE_ADAPTIVE,
	       [SCROLL] = LIBINPUT_CONFIG_SCROLL_2FG | LIBINPUT_CONFIG_SCROLL_EDGE,
	       [CLICK] = LIBINPUT_CONFIG_CLICK_METHOD_BUTTON_AREAS |
			 LIBINPUT_CONFIG_CLICK_METHOD_CLICKFINGER,
	       [MIDDLE] = 1,
	       [TYPING] = 1,
	       [SENDS] = LIBINPUT_CONFIG_SEND_EVENTS_DISABLED},
     .defaults = {[PROFILE] = LIBINPUT_CONFIG_ACCEL_PROFILE_ADAPTIVE,
		  [SCROLL] = LIBINPUT_CONFIG_SCROLL_2FG,
		  [CLICK] = LIBINPUT_CONFIG_CLICK_METHOD_BUTTON_AREAS,
		  [TYPING] = 1}},
    {.name = "fake mouse",
     .takes = {[NATURAL] = 1,
	       [LEFT] = 1,
	       [PROFILE] =
		   LIBINPUT_CONFIG_ACCEL_PROFILE_FLAT | LIBINPUT_CONFIG_ACCEL_PROFILE_ADAPTIVE,
	       [SCROLL] = LIBINPUT_CONFIG_SCROLL_ON_BUTTON_DOWN,
	       [MIDDLE] = 1,
	       [SENDS] = LIBINPUT_CONFIG_SEND_EVENTS_DISABLED},
     .defaults = {[PROFILE] = LIBINPUT_CONFIG_ACCEL_PROFILE_ADAPTIVE}},
    {.name = "fake wheel"},
    {.name = "fake keys", .takes = {[SENDS] = LIBINPUT_CONFIG_SEND_EVENTS_DISABLED}},
};

/* The keyboards of fake_input.c, as the kernel names them: with a word more where one interface of
 * the board has several parts. QMK has one for six keys at once, and one for any number of them.
 * All boards of ZMK have the numbers of ZMK, and Corne is there over USB and over Bluetooth. */
static struct libinput_device fake_boards[] = {
    {.name = "Keychron Keychron Q1", .vendor = 0x3434, .product = 0x0100, .uniq = ""},
    {.name = "Keychron Keychron Q1 Keyboard", .vendor = 0x3434, .product = 0x0100, .uniq = ""},
    {.name = "Keychron Keychron Q1 Consumer Control",
     .vendor = 0x3434,
     .product = 0x0100,
     .uniq = ""},
    {.name = "ZMK Project Corne Keyboard", .vendor = 0x1d50, .product = 0x615e, .uniq = "0A1B2C3D"},
    {.name = "Corne Keyboard", .vendor = 0x1d50, .product = 0x615e, .uniq = "c1:23:45:67:89:ab"},
    {.name = "ZMK Project Corne Keyboard", .vendor = 0x1d50, .product = 0x615e, .uniq = "FFFFFFFF"},
    {.name = "ZMK Project Sofle Keyboard", .vendor = 0x1d50, .product = 0x615e, .uniq = "11223344"},
};

struct wlr_keyboard fake_board_keys[sizeof(fake_boards) / sizeof(fake_boards[0])];

const char *fake_board_name(int number) { return fake_boards[number].name; }

static struct libinput_device *find(const struct wlr_input_device *input) {
	for (size_t i = 0; i < sizeof(fake_boards) / sizeof(fake_boards[0]); i++) {
		if (input == &fake_board_keys[i].base) {
			return &fake_boards[i];
		}
	}
	for (size_t i = 0; i < sizeof(devices) / sizeof(devices[0]); i++) {
		if (input->name != NULL && strcmp(input->name, devices[i].name) == 0) {
			return &devices[i];
		}
	}
	return NULL;
}

/* A device that comes back starts with its defaults. */
void fake_libinput_plug(const struct wlr_input_device *input) {
	struct libinput_device *device = find(input);
	if (device != NULL) {
		memcpy(device->values, device->defaults, sizeof(device->values));
		device->speed = 0;
	}
}

bool wlr_input_device_is_libinput(struct wlr_input_device *input) { return find(input) != NULL; }

struct libinput_device *wlr_libinput_get_device_handle(struct wlr_input_device *input) {
	return find(input);
}

static enum libinput_config_status set(struct libinput_device *device, enum option option,
				       uint32_t value) {
	if (device->takes[option] == 0 || (value & ~device->takes[option]) != 0) {
		return LIBINPUT_CONFIG_STATUS_UNSUPPORTED;
	}
	device->values[option] = (int)value;
	return LIBINPUT_CONFIG_STATUS_SUCCESS;
}

/* NOLINTBEGIN(bugprone-macro-parentheses): a type has none */
#define OPTION(option, type, set_name, get_name, default_name)                                     \
	enum libinput_config_status libinput_device_config_##set_name(                             \
	    struct libinput_device *device, type value) {                                          \
		return set(device, option, (uint32_t)value);                                       \
	}                                                                                          \
	type libinput_device_config_##get_name(struct libinput_device *device) {                   \
		return (type)device->values[option];                                               \
	}                                                                                          \
	type libinput_device_config_##default_name(struct libinput_device *device) {               \
		return (type)device->defaults[option];                                             \
	}
#define TAKES(option, type, name)                                                                  \
	type libinput_device_config_##name(struct libinput_device *device) {                       \
		return (type)device->takes[option];                                                \
	}
/* NOLINTEND(bugprone-macro-parentheses) */

OPTION(TAP, enum libinput_config_tap_state, tap_set_enabled, tap_get_enabled,
       tap_get_default_enabled)
TAKES(TAP, int, tap_get_finger_count)
OPTION(DRAG_LOCK, enum libinput_config_drag_lock_state, tap_set_drag_lock_enabled,
       tap_get_drag_lock_enabled, tap_get_default_drag_lock_enabled)
OPTION(NATURAL, int, scroll_set_natural_scroll_enabled, scroll_get_natural_scroll_enabled,
       scroll_get_default_natural_scroll_enabled)
TAKES(NATURAL, int, scroll_has_natural_scroll)
OPTION(LEFT, int, left_handed_set, left_handed_get, left_handed_get_default)
TAKES(LEFT, int, left_handed_is_available)
OPTION(PROFILE, enum libinput_config_accel_profile, accel_set_profile, accel_get_profile,
       accel_get_default_profile)
TAKES(PROFILE, uint32_t, accel_get_profiles)
TAKES(PROFILE, int, accel_is_available)
OPTION(SCROLL, enum libinput_config_scroll_method, scroll_set_method, scroll_get_method,
       scroll_get_default_method)
TAKES(SCROLL, uint32_t, scroll_get_methods)
OPTION(CLICK, enum libinput_config_click_method, click_set_method, click_get_method,
       click_get_default_method)
TAKES(CLICK, uint32_t, click_get_methods)
OPTION(MIDDLE, enum libinput_config_middle_emulation_state, middle_emulation_set_enabled,
       middle_emulation_get_enabled, middle_emulation_get_default_enabled)
TAKES(MIDDLE, int, middle_emulation_is_available)
OPTION(TYPING, enum libinput_config_dwt_state, dwt_set_enabled, dwt_get_enabled,
       dwt_get_default_enabled)
TAKES(TYPING, int, dwt_is_available)

OPTION(SENDS, uint32_t, send_events_set_mode, send_events_get_mode, send_events_get_default_mode)
TAKES(SENDS, uint32_t, send_events_get_modes)

/* libinput sends nothing of a device that is off. */
bool fake_libinput_sends(const struct wlr_input_device *input) {
	const struct libinput_device *device = find(input);
	return device == NULL || device->values[SENDS] == LIBINPUT_CONFIG_SEND_EVENTS_ENABLED;
}

int libinput_device_has_capability(struct libinput_device *device,
				   enum libinput_device_capability capability) {
	bool is_keyboard = device->vendor != 0 || strcmp(device->name, "fake keys") == 0;
	return capability == LIBINPUT_DEVICE_CAP_KEYBOARD ? is_keyboard : !is_keyboard;
}

int libinput_device_pointer_has_button(struct libinput_device *device, uint32_t code) {
	return code == BTN_LEFT && strcmp(device->name, "fake wheel") != 0;
}

unsigned int libinput_device_get_id_vendor(struct libinput_device *device) {
	return device->vendor;
}

unsigned int libinput_device_get_id_product(struct libinput_device *device) {
	return device->product;
}

/* A device of udev, and the one above it, are the device itself here. */
struct udev_device *libinput_device_get_udev_device(struct libinput_device *device) {
	return (struct udev_device *)device;
}

struct udev_device *udev_device_get_parent_with_subsystem_devtype(struct udev_device *device,
								  const char *subsystem,
								  const char *devtype) {
	(void)subsystem, (void)devtype;
	return device;
}

const char *udev_device_get_sysattr_value(struct udev_device *device, const char *name) {
	(void)name;
	return ((struct libinput_device *)device)->uniq;
}

const char *udev_device_get_property_value(struct udev_device *device, const char *name) {
	(void)device, (void)name;
	return NULL;
}

struct udev_device *udev_device_unref(struct udev_device *device) {
	(void)device;
	return NULL;
}

unsigned int libinput_device_get_id_bustype(struct libinput_device *device) {
	return strcmp(device->name, "fake touchpad") == 0 ? BUS_I2C : BUS_USB;
}

enum libinput_config_status libinput_device_config_accel_set_speed(struct libinput_device *device,
								   double speed) {
	device->speed = speed;
	return LIBINPUT_CONFIG_STATUS_SUCCESS;
}

double libinput_device_config_accel_get_speed(struct libinput_device *device) {
	return device->speed;
}

double libinput_device_config_accel_get_default_speed(struct libinput_device *device) {
	(void)device;
	return 0;
}
