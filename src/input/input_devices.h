// SPDX-License-Identifier: BSD-2-Clause
/* One input device and what is in effect for it. For input.c, input_devices.c and the query. */
#ifndef SHALE_INPUT_DEVICES_H
#define SHALE_INPUT_DEVICES_H

#include "shale.h"

/* Where a touch screen or a tablet is. */
struct shale_input_map {
	bool is_set, has_part, is_actual;
	struct wlr_output *output; /* NULL: a tablet has the whole layout */
	struct wlr_box all, part;  /* the monitor or the layout, and what the device covers of it */
	struct shale_dpoint
	    scale; /* above 1: the rest of the device is past the edge of the part */
};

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
	bool map_keep_shape, told_glass;
	char map_size[32]; /* empty, "actual" or a size */
	struct shale_length map_position[2];
	char map_shown[SHALE_MONITOR_IDENTITY_SIZE + 64]; /* the settings that the outline is for */
	struct shale_input_map map; /* from when the pen comes near until it goes */
	uint32_t
	    lacks;     /* the options that input() asks for and the device does not have, as bits */
	uint32_t told; /* those of them that the log has */
};

struct shale_input_state {
	struct wl_list devices;
	struct wl_list map_places; /* by wm --map-position */
	bool outline;		   /* the drop preview shows the part of a device */
	struct wl_event_source *outline_timer;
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

struct input_record *shale_input_record(struct shale_server *server,
					const struct wlr_input_device *device);
/* Whether input(match) is for the device. */
bool shale_input_matches(struct input_record *record, const char *match);

/* input_map.c */
/* A touch screen or a tablet, and whether it says its size in mm. */
bool shale_input_has_place(const struct wlr_input_device *device);
bool shale_input_has_size(struct wlr_input_device *device);
/* The settings were read: shows the part if it changed. */
void shale_input_map_configured(struct input_record *record);
/* The part of the monitor that the next stroke gets. False: the whole one. */
bool shale_input_map_box(struct input_record *record, struct wlr_box *box);
struct shale_input_map shale_input_map_of(struct shale_server *server,
					  const struct wlr_input_device *device);
/* From 0 to 1 on the device to the layout. NAN stays. */
struct shale_dpoint shale_input_map_point(const struct shale_input_map *map,
					  struct shale_dpoint at);
/* The pen came near or left, or the first finger is down: the settings count from here on. */
void shale_input_map_renew(struct shale_server *server, const struct wlr_input_device *device);
void shale_input_map_finish(struct shale_server *server);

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
