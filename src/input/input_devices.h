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
	double scroll_speed;
	char monitor[SHALE_MONITOR_IDENTITY_SIZE]; /* of a touch screen or a tablet, or empty */
	bool lost_touch;			   /* the log says that no monitor is known */
	uint32_t
	    lacks;     /* the options that input() asks for and the device does not have, as bits */
	uint32_t told; /* those of them that the log has */
};

struct shale_input_state {
	struct wl_list devices;
	struct shale_keyboard *last_typed; /* no virtual one; NULL: no key yet */
	struct xkb_keymap *shown_keymap;   /* that of the event stream */
	uint32_t shown_keymaps;		   /* how many there were */
};

/* One option as the query shows it. */
struct shale_input_setting {
	const char *name; /* without "input." */
	bool has;	  /* the device has it, and text is its value */
	bool lacks;
	bool is_word; /* text is a string, not a number or a boolean */
	char text[SHALE_MONITOR_IDENTITY_SIZE];
};

/* A word of the type: of input(). */
const char *shale_input_device_type(struct wlr_input_device *device);
/* The type of the device with this name, or NULL. */
const char *shale_input_type_of(struct shale_server *server, const char *name);
void shale_input_device_configure(struct input_record *record);
/* Reads option number index. False after the last one. */
bool shale_input_device_setting(struct input_record *record, size_t index,
				struct shale_input_setting *out);

#endif
