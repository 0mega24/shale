// SPDX-License-Identifier: BSD-2-Clause
/* One input device and what is in effect for it. For input.c, input_devices.c and the query. */
#ifndef SHALE_INPUT_DEVICES_H
#define SHALE_INPUT_DEVICES_H

#include "shale.h"

struct input_record {
	struct shale_server *server;
	struct wlr_input_device *device;
	struct wl_listener destroy;
	struct wl_list link;
	uint32_t id; /* in the event stream */
	char identity[SHALE_MONITOR_IDENTITY_SIZE];
	char board[128]; /* of all devices of one keyboard, see struct shale_config_device */
	bool is_virtual; /* of a program: it is not in the stream */
	bool disabled, disabled_with_mouse; /* by the settings; active is the result */
	bool active;
	double scroll_speed;
	char monitor[SHALE_MONITOR_IDENTITY_SIZE]; /* of a touch screen or a tablet, or empty */
	bool lost_touch;			   /* the log says that no monitor is known */
	uint32_t
	    lacks;     /* the options that input() asks for and the device does not have, as bits */
	uint32_t told; /* those of them that the log has */
};

struct shale_input_state {
	struct wl_list devices;
	uint32_t last_id;
	struct shale_keyboard *last_typed; /* no virtual one; NULL: no key yet */
	struct xkb_keymap *shown_keymap;   /* that of the event stream */
	uint32_t shown_keymaps;		   /* how many there were */
};

/* One option as the query shows it. */
struct shale_input_setting {
	const char *name; /* without "input." or "keyboard." */
	bool has;	  /* the device has it, and text is its value */
	bool lacks;
	bool is_word; /* text is a string, not a number or a boolean */
	char text[SHALE_MONITOR_IDENTITY_SIZE];
};

/* A word of the type: of input(). */
const char *shale_input_device_type(struct wlr_input_device *device);
/* Its identity and the name of its board. */
void shale_input_device_identify(struct input_record *record);
struct shale_config_device shale_input_config_device(const struct input_record *record);
/* The device that a user names so, for its settings. One that is not there has only this name. */
struct shale_config_device shale_input_find_config_device(struct shale_server *server,
							  const char *match);
/* Follow both with shale_input_update_active. */
void shale_input_device_configure(struct input_record *record);
/* After a change of a device or of its settings: turns each one on or off. */
void shale_input_update_active(struct shale_server *server);
/* Reads option number index. False after the last one. */
bool shale_input_device_setting(struct input_record *record, size_t index,
				struct shale_input_setting *out);

#endif
