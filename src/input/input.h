// SPDX-License-Identifier: BSD-2-Clause
#ifndef SHALE_INPUT_INPUT_H
#define SHALE_INPUT_INPUT_H

#include "output/output.h"

struct wlr_cursor;
struct wlr_touch;

enum shale_cursor_mode {
	SHALE_CURSOR_PASSTHROUGH,
	SHALE_CURSOR_MOVE,
	SHALE_CURSOR_RESIZE,
	SHALE_CURSOR_MOVE_TILED,
	SHALE_CURSOR_RESIZE_TILED,
};

/* The edges beside and above or below the window, which follow the pointer. The tree can change in
 * between, so an edge is kept as a split and a side of its child that has the window. */
struct shale_tiled_resize {
	shale_id window;
	bool holds[2];
	shale_id splits[2]; /* 0 = a column alone in its row, or a window on a canvas */
	enum shale_direction sides[2];
	double offsets[2]; /* from the pointer to the edge */
	shale_id monitor;
};

enum shale_chord_flag {
	CHORD_REPLAY = 1 << 0,	/* '~': also forward the event to the client */
	CHORD_RELEASE = 1 << 1, /* '@': trigger on key release, not press */
};

#define SHALE_MAX_CHAIN_LEN 8

#define SHALE_MAX_BIND_ARGS 16

struct shale_chord {
	uint32_t modifiers;
	xkb_keysym_t keysym;
	unsigned int flags; /* enum shale_chord_flag bitmask */
};

/* What bind() takes in its table and wm --bind as flags. */
struct shale_bind_options {
	int repeat_delay_ms;	/* -1: bindings.repeat_delay_ms when the key fires */
	int repeat_interval_ms; /* -1: bindings.repeat_interval_ms when it repeats */
	bool while_locked;	/* it runs under a lock too */
	char label[128];	/* for people, or empty */
};
#define SHALE_BIND_OPTIONS_NONE                                                                    \
	((struct shale_bind_options){.repeat_delay_ms = -1, .repeat_interval_ms = -1})

/* One already brace-expanded binding (Lua's bind() stages one entry per call
 * directly). */
struct shale_binding {
	char combo[256];
	struct shale_chord chords[SHALE_MAX_CHAIN_LEN];
	bool table_after[SHALE_MAX_CHAIN_LEN]; /* ':' follows this chord */
	int chord_count;
	char command_argv[SHALE_MAX_BIND_ARGS][256];
	int command_argc;
	bool from_lua;
	struct shale_bind_options options;
	int lua_function; /* what bind() got in place of a command, or 0 */
	struct wl_list link;
};

struct shale_binds {
	struct wl_list bindings; /* shale_binding.link */
	int depth;		 /* 0 = idle, no chain in progress */
	int table_depth;	 /* -1 = not locked; else the frozen chain depth */
	uint32_t chain_changes;	 /* goes up when a chain starts, goes on or ends */
	struct shale_binding **candidates;
	int candidate_count;
	struct shale_binding **table_candidates;
	int table_candidate_count;
	struct wl_event_source *chain_timeout;
	struct wl_event_source *repeat_timer;
	struct shale_binding *repeat_binding;
};

/* What bindings have of a scroll on one axis. */
struct shale_trigger_scroll {
	xkb_keysym_t sym;
	double sum; /* moved since the last step */
	bool taken; /* a finger movement that no window gets the rest of */
};

struct shale_triggers {
	uint32_t buttons; /* held, and no window got the press: bits from BTN_LEFT */
	struct shale_trigger_scroll scroll[2];
};

struct shale_pick_place {
	bool active;
	shale_id window; /* window being moved */

	/* chosen drop target, 0 before the first key */
	shale_id target_id;

	/* chosen empty subspace on another monitor */
	shale_id target_monitor; /* it shows no tile */

	struct wlr_box preview; /* the place that shows, once there is a target */
};

struct shale_keyboard {
	struct wl_list link;
	struct shale_server *server;
	struct wlr_keyboard *wlr_keyboard;
	const struct input_record *record;

	uint32_t group, locked; /* what the event stream knows of */
	uint8_t forwarded_keycodes[32];
	struct wlr_input_method_keyboard_grab_v2 *ime_key_grabs[256];

	struct wl_listener modifiers;
	struct wl_listener key;
	struct wl_listener destroy;
};

/* Mirrors X11 touch delivery: clients that bound wl_touch receive every
 * contact as wl_touch; clients without it get one pointer-emulating contact.
 * See docs/architecture.md (Windows).
 */
enum shale_touch_contact_mode {
	SHALE_TOUCH_CONTACT_PENDING,  /* emulating, tap-vs-drag undecided */
	SHALE_TOUCH_CONTACT_DRAGGING, /* emulating, pointer button held */
	SHALE_TOUCH_CONTACT_REAL,     /* delivered as wl_touch */
	SHALE_TOUCH_CONTACT_OVERVIEW, /* what the pointer button does there */
	SHALE_TOUCH_CONTACT_IGNORED,  /* extra contact on a non-touch client */
};

/* One tablet-v2 bridge per WLR_INPUT_DEVICE_TABLET input device. */
struct shale_tablet {
	struct wl_list link; /* server->tablets */
	struct shale_server *server;
	struct wlr_tablet *wlr_tablet;
	struct wlr_tablet_v2_tablet *tablet_v2;
	struct wl_listener destroy;
};

/* Lazily-created tablet tool, cached in wlr_tablet_tool->data. */
struct shale_tablet_tool {
	struct shale_server *server;
	struct shale_tablet *tablet;
	bool fallback, fallback_down;
	bool holds_card; /* in the Overview */
	uint32_t fallback_buttons;
	struct shale_dpoint origin; /* of the surface with the pen: a press keeps it */
	struct wl_listener set_cursor;
	struct wl_list link; /* server->tablet_tools */
	struct wlr_tablet_tool *wlr_tool;
	struct wlr_tablet_v2_tablet_tool *tool_v2;
	struct wl_listener destroy;
};

#define SHALE_BINDING_COMMAND_SIZE ((size_t)SHALE_MAX_BIND_ARGS * 256)

enum shale_gesture {
	SHALE_SWIPE_LEFT,
	SHALE_SWIPE_RIGHT,
	SHALE_SWIPE_UP,
	SHALE_SWIPE_DOWN,
	SHALE_PINCH_IN,
	SHALE_PINCH_OUT,
	SHALE_GESTURES,
};

/* constraints.c */
bool shale_constraints_init(struct shale_server *server);
void shale_constraints_finish(struct shale_server *server);
void shale_constraints_release(struct shale_server *server);
bool shale_constraints_active(struct shale_server *server);
/* Whether a window has a pointer lock, and where its client has the pointer: Xwayland keeps the
 * place of X in the hint of the lock. */
bool shale_constraints_locked_place(struct shale_server *server, struct shale_dpoint *place);
bool shale_constraints_motion(struct shale_server *server, double *dx, double *dy);

/* dnd.c */
bool shale_dnd_init(struct shale_server *server);
void shale_dnd_finish(struct shale_server *server);
void shale_dnd_update(struct shale_server *server);
void shale_drag_cancel(struct wlr_drag *drag);
void shale_dnd_cancel(struct shale_server *server);
bool shale_dnd_touch_motion(struct shale_server *server, uint32_t time, struct shale_dpoint pos,
			    int32_t id);
bool shale_dnd_attach_seat(struct shale_server *server, struct wlr_seat *seat,
			   struct wlr_cursor *cursor);
void shale_dnd_detach_seat(struct shale_server *server, struct wlr_seat *seat);
void shale_dnd_position_for_seat(struct shale_server *server, struct wlr_seat *seat, double *x,
				 double *y);
struct wlr_scene_node *shale_dnd_scene_at_for_seat(struct shale_server *server,
						   struct wlr_seat *seat, double lx, double ly,
						   double *sx, double *sy);

/* focus.c */
/* Core decides which window has the focus. After each change that can move it, one of these takes
 * that over: the focused monitor and its subspace, and then the keyboard. */
void shale_refocus(struct shale_server *server);
/* After a window moved: the focused monitor stays, also when the focused window left it. */
void shale_refocus_monitor(struct shale_server *server);
/* Only the monitor and the subspace. */
void shale_focus_update_monitor(struct shale_server *server);
/* Only the keyboard. A layer surface that shares it loses it. */
void shale_focus_give(struct shale_server *server);
struct wlr_surface *shale_popup_owner(struct wlr_surface *surface);
void shale_keyboard_enter(struct shale_server *server, struct wlr_surface *surface);
/* False: its monitor is disconnected, and shale_focus_toplevel leaves the focus where it is. */
bool shale_toplevel_has_monitor(struct shale_toplevel *toplevel);
/* Before an explicit request for the focus. False: a layer surface holds the keyboard, and the
 * request is done when it lets go. A choice of shale itself never shows a minimized window, and
 * shale_focus_toplevel leaves the focus where it is. */
bool shale_toplevel_show_for_focus(struct shale_toplevel *toplevel);
/* The request for one window. False: it does not get the keyboard now. */
bool shale_focus_toplevel(struct shale_toplevel *toplevel, struct wlr_surface *surface);
/* The pointer moved into the window. */
bool shale_focus_toplevel_in_place(struct shale_toplevel *toplevel, struct wlr_surface *surface);
/* A swipe along a row of columns ended there. */
bool shale_focus_toplevel_by_swipe(struct shale_toplevel *toplevel);
/* A key, the wheel or a move of the pointer went to the surface. When it is of the window with the
 * focus, the user has seen that one, and it is not urgent any more. */
void shale_focus_used(struct shale_server *server, struct wlr_surface *surface);
struct wlr_xdg_popup *shale_seat_open_menu(struct shale_server *server);

/* gestures.c */
bool shale_gestures_init(struct shale_server *server);
void shale_gestures_finish(struct shale_server *server);
void shale_gestures_cancel(struct shale_server *server);
/* A swipe that is followed does not get its end from a touchpad that is gone. */
void shale_gestures_forget_device(struct shale_server *server,
				  const struct wlr_input_device *device);

/* input.c */
void shale_input_init(struct shale_server *server);
void shale_input_add_device(struct shale_server *server, struct wlr_input_device *device);
void shale_input_finish(struct shale_server *server);
/* Whether a pointer button, or a touch or pen press that emulates one, is held. */
bool shale_input_press_held(struct shale_server *server);
size_t shale_input_forwarded_keys(struct shale_server *server, struct wlr_keyboard *wlr_keyboard,
				  uint32_t keycodes[WLR_KEYBOARD_KEYS_CAP]);
bool shale_input_is_modal(const struct shale_server *server);
/* Whether the serial is of the press on the surface. A touch or pen press ends for the client and
 * goes on as an emulated one. */
bool shale_input_claim_press(struct shale_server *server, struct wlr_surface *surface,
			     uint32_t serial);
/* Call after a press of a pen or a finger: the last one ends a window move or resize. */
void shale_input_press_ended(struct shale_server *server);
/* True when the input and keyboard settings read through get are valid and their keymap
 * compiles: the same checks shale_input_apply_keyboard makes. */
bool shale_input_settings_valid(shale_setting_get get, void *ctx);
bool shale_input_apply_keyboard(struct shale_server *server);
/* Those of one device, by any of its names. It can be one that is not there. */
bool shale_input_keymap_compiles(struct shale_server *server, const char *match);
void shale_input_configure_devices(struct shale_server *server);
void shale_input_apply_startup_numlock(struct shale_server *server);
void shale_input_update_capabilities(struct shale_server *server);
void shale_input_count_action(struct shale_server *server);
/* A press or key in the last 5 seconds that a client can have got: it may ask for something. */
bool shale_input_user_acted(const struct shale_server *server);
/* Report seat input to idle-notify clients and shale's idle stages. */
void shale_input_activity(struct shale_server *server, struct wlr_seat *seat);
/* The end of a press or a gesture that began before. It counts as activity, but does not wake the
 * monitors that this press turned off. */
void shale_input_rest(struct shale_server *server, struct wlr_seat *seat);

/* keyboard_layout.c */
struct shale_keyboard_shown {
	uint32_t keymap; /* another number: other layouts. 0: no keyboard */
	uint32_t layout;
	uint32_t capslock, numlock;
};
void shale_keyboard_typed(struct shale_keyboard *keyboard);
void shale_keyboard_modifiers_changed(struct shale_keyboard *keyboard);
struct shale_keyboard_shown shale_keyboard_shown(struct shale_server *server);
struct xkb_keymap *shale_keyboard_shown_keymap(struct shale_server *server);
/* next, prev, or a layout by its name or its code. All keyboards with these layouts follow. */
bool shale_keyboard_choose_layout(struct shale_server *server, const char *name, char *err,
				  size_t errlen);

/* input_devices.c */
/* The factor for what this pointer scrolls (input.scroll_speed). */
/* The monitor that input() names for a touch screen or a tablet, or empty. */
const char *shale_input_monitor(struct shale_server *server, const struct wlr_input_device *device);

/* input_map.c */
enum shale_map_target { SHALE_MAP_TO_POINTER, SHALE_MAP_TO_WINDOW, SHALE_MAP_TO_CONFIG };
/* Puts the part of the device there, or that of all that have one. False: none moved, see err. */
bool shale_input_map_move(struct shale_server *server, enum shale_map_target target,
			  const char *match, char *err, size_t errlen);
/* Whether the devices and their monitors say the mm that the value needs. */
bool shale_input_map_check(struct shale_server *server, const char *match,
			   struct shale_config_kv kv, char *err, size_t errlen);
/* No outline from here on: somebody draws or drags. */
void shale_input_map_hide(struct shale_server *server);

/* input_devices.c */
/* The log says it once. */
void shale_input_touch_is_lost(struct shale_server *server, const struct wlr_input_device *device);
double shale_input_scroll_speed(struct shale_server *server, const struct wlr_pointer *pointer);

/* input_method.c */
bool shale_input_method_init(struct shale_server *server);
void shale_input_method_finish(struct shale_server *server);
bool shale_input_method_update_popups(struct shale_server *server); /* true: one changed */
bool shale_input_method_key(struct shale_server *server, struct shale_keyboard *keyboard,
			    struct wlr_keyboard_key_event *event);
bool shale_input_method_modifiers(struct shale_server *server, struct wlr_keyboard *keyboard);

/* keybind.c */
void shale_bindings_cancel(struct shale_server *server);
bool shale_modifier_from_name(const char *name, uint32_t *out);
void shale_bindings_init(struct shale_server *server);
void shale_bindings_finish(struct shale_server *server);
void shale_bindings_add_defaults(struct shale_server *server);
bool shale_bindings_add(struct shale_server *server, const char *combo, char **argv, int argc,
			char *err, size_t errlen);
/* True when combo parses as a binding; else false with the reason in err. */
bool shale_binding_check(const char *combo, char *err, size_t errlen);
/* Whether a bind of these keys can have the option while_locked. */
bool shale_binding_can_run_locked(const char *combo);
bool shale_bindings_add_lua(struct shale_server *server, const char *combo, char **argv, int argc,
			    char *err, size_t errlen);
bool shale_bindings_remove(struct shale_server *server, const char *combo);
struct shale_binding *shale_bindings_find(struct shale_server *server, const char *combo);
/* True when combo and a binding that Lua does not own have the same keys, or one starts the
 * chain of the other: the shorter one would hide the longer one. */
bool shale_bindings_shadow_ipc(struct shale_server *server, const char *combo);
/* JSON: [{"keys": "super+q", "command": the arguments with a space between them}, ...] */
char *shale_bindings_list(struct shale_server *server);
/* The arguments with a space between them. */
void shale_binding_command_text(const struct shale_binding *b,
				char text[SHALE_BINDING_COMMAND_SIZE]);
/* One chord as the config has it, such as "super+w". */
void shale_binding_chord_text(const struct shale_binding *b, int index, char text[256]);
bool shale_bindings_handle_key(struct shale_server *server, uint32_t modifiers, xkb_keysym_t keysym,
			       bool released, bool *out_replay);
void shale_bindings_stop_repeat(struct shale_server *server);
bool shale_bindings_want(struct shale_server *server, uint32_t modifiers, xkb_keysym_t keysym);
/* For the lid, tablet mode and gestures: they have no part in a chain. The lock does not stop them
 * here; gestures.c lets no gesture through while it is locked. */
bool shale_bindings_have_alone(struct shale_server *server, xkb_keysym_t keysym);
void shale_bindings_run_alone(struct shale_server *server, xkb_keysym_t keysym);

/* pick_place.c */
bool shale_pick_place_begin(struct shale_server *server, struct shale_toplevel *toplevel,
			    int first_dir, char *err, size_t errlen);
bool shale_pick_place_handle_key(struct shale_server *server, xkb_keysym_t sym, bool released);
void shale_pick_place_cancel(struct shale_server *server);
bool shale_pick_place_has_target(const struct shale_server *server);
/* What the key of this zone takes now: a target, then a part of it. Empty: the key does nothing. */
struct wlr_box shale_pick_place_box(struct shale_server *server, enum shale_tiled_drop_zone zone);
/* After a change of the windows or the monitors. True: the mode was behind them. */
bool shale_pick_place_update(struct shale_server *server);

/* pointer.c */
/* The session was locked while a window had a pointer lock: it gets the pointer back where it had
 * it, so the motion made since does not reach it. */
void shale_pointer_return(struct shale_server *server);
void shale_pointer_enter(struct shale_server *server, struct wlr_surface *surface, double sx,
			 double sy);
/* The same for what lies under the cursor. Returns the surface there, or NULL. */
struct wlr_surface *shale_pointer_enter_at_cursor(struct shale_server *server, double *sx,
						  double *sy, struct shale_toplevel **toplevel);
void shale_pointer_hold_here(struct shale_server *server);
bool shale_pointer_hold_motion(struct shale_server *server, uint32_t time);
void shale_pointer_button(struct shale_server *server, uint32_t time, uint32_t button,
			  enum wl_pointer_button_state state);
/* Gives pointer focus to the surface under the cursor after the scene changed
 * without pointer motion, so a hidden surface keeps no focus or constraint.
 * Runs once when the current event is done, however many windows changed. */
void shale_pointer_schedule_lookup(struct shale_server *server);
/* The lookup itself, if one is due, or for a press also when none is. */
void shale_pointer_lookup(struct shale_server *server, bool press);
/* Call at each commit of a surface that lies over windows. now has its place, last is what the
 * call before left there. */
void shale_pointer_cover_changed(struct shale_server *server, const struct wlr_surface *surface,
				 struct wlr_box now, struct wlr_box *last);
/* Call when a held button goes up or a client has drawn: runs a lookup that waited for it. */
void shale_pointer_schedule_lookup_if_due(struct shale_server *server);
/* Moves the window in the scene. */
void shale_toplevel_set_position(struct shale_toplevel *toplevel, int x, int y);
/* Call after a change of the focused window or monitor. When the current event is done, the
 * pointer moves there as pointer_follows_focus and pointer_follows_monitor say, unless a
 * pointer, touch or pen (by_pointer) made the change. */
void shale_pointer_follow(struct shale_server *server, bool by_pointer);
/* Tells the surface with the pointer its point, also when it is the last one: X may have moved the
 * window since then. */
void shale_pointer_send_point(struct shale_server *server, double sx, double sy);
struct shale_toplevel *shale_subspace_toplevel_at(struct shale_server *server, double lx, double ly,
						  struct wlr_surface **surface, double *sx,
						  double *sy);
/* The window at the point; where nothing is drawn, the one that has still to draw there. */
struct shale_toplevel *shale_window_at(struct shale_server *server, double x, double y,
				       struct wlr_surface **surface, double *sx, double *sy);
/* The tab at this place gets the focus. False: there is none. */
bool shale_press_tab(struct shale_server *server, struct shale_dpoint at);
/* The focus that a press of the pointer, a finger or a pen gives: to the window, to a layer that
 * takes the keyboard on demand, or only to the monitor. */
void shale_press_focus(struct shale_server *server, struct shale_dpoint at,
		       struct shale_toplevel *toplevel, struct wlr_surface *surface);
struct shale_toplevel *shale_subspace_toplevel_at_for_seat(struct shale_server *server,
							   struct wlr_seat *seat, double lx,
							   double ly, struct wlr_surface **surface,
							   double *sx, double *sy);
void shale_cursor_handle_motion(struct wl_listener *listener, void *data);
void shale_cursor_handle_motion_absolute(struct wl_listener *listener, void *data);
void shale_cursor_handle_axis(struct wl_listener *listener, void *data);
void shale_cursor_handle_frame(struct wl_listener *listener, void *data);

/* pointer_button.c */
void shale_cursor_handle_button(struct wl_listener *listener, void *data);

/* pointer_drag.c */
void shale_reset_cursor_mode(struct shale_server *server);
/* Use these, not the wlr_cursor calls: a theme or size change keeps a hidden cursor hidden. */
void shale_cursor_set_xcursor(struct shale_server *server, const char *name);
void shale_cursor_hide(struct shale_server *server);
/* The user lets go: a floating window at an edge of the monitor fills that half. */
void shale_floating_drag_finish(struct shale_server *server);
/* Moves or resizes the grabbed window to the cursor. False when none is grabbed. */
bool shale_cursor_mode_motion(struct shale_server *server, uint32_t time);
void shale_begin_interactive(enum shale_cursor_mode mode, struct shale_toplevel *toplevel,
			     uint32_t edges);
/* A client asks for a move or resize with the serial of its pointer, touch or pen press. */
void shale_client_interactive(enum shale_cursor_mode mode, struct shale_toplevel *toplevel,
			      uint32_t edges, struct wlr_seat_client *client, uint32_t serial);
void shale_begin_tiled_resize(struct shale_toplevel *toplevel, uint32_t edges);

/* protocols.c */
bool shale_protocols_update_idle(struct shale_server *server); /* true: it changed */
bool shale_protocols_idle_inhibited(struct shale_server *server);

/* A keyboard or a pointer that a program moves. */
bool shale_protocols_is_virtual(struct shale_server *server, struct wlr_input_device *device);

/* `wm --stay-awake`. As with a window, a lock lets the idle time go on. */
void shale_protocols_hold_awake(struct shale_server *server, bool hold);
bool shale_protocols_held_by_command(struct shale_server *server);
void shale_protocols_relative_motion(struct shale_server *server, uint32_t time_msec, double dx,
				     double dy, double raw_dx, double raw_dy);
bool shale_protocols_shortcuts_inhibited(struct shale_server *server);
/* The window has inhibited the shortcuts, and that counts now. */
bool shale_protocols_grabs_keyboard(struct shale_toplevel *toplevel);
/* It inhibits idle now, by itself or by the rule idle_inhibit. */
bool shale_protocols_keeps_awake(struct shale_toplevel *toplevel);
/* Its client says that it is a photo, a video or a game. */
bool shale_protocols_shows_picture(struct shale_toplevel *toplevel);
void shale_protocols_release_shortcuts(struct shale_server *server);
bool shale_protocols_init(struct shale_server *server);
void shale_protocols_finish(struct shale_server *server);
void shale_protocols_relative_motion_for_seat(struct shale_server *server, struct wlr_seat *seat,
					      uint32_t time, double dx, double dy, double raw_dx,
					      double raw_dy);

/* seat.c */
void shale_seat_init(struct shale_server *server);
void shale_seat_cursor_configure(struct shale_server *server);
void shale_seat_finish(struct shale_server *server);

/* tablet.c */
void shale_tablet_cancel_all(struct shale_server *server);
bool shale_tablet_claim_press(struct shale_server *server, struct wlr_surface *surface,
			      uint32_t serial);
void shale_tablet_new_input(struct shale_server *server, struct wlr_input_device *device);
void shale_tablet_pad_new_input(struct shale_server *server, struct wlr_input_device *device);
void shale_tablet_init(struct shale_server *server);
void shale_tablet_finish(struct shale_server *server);

/* text_input.c */
bool shale_text_input_init(struct shale_server *server);
void shale_text_input_finish(struct shale_server *server);
struct wlr_text_input_v3 *shale_text_input_active(struct shale_server *server);
struct wl_signal *shale_text_input_signal(struct shale_server *server);
void shale_text_input_update(struct shale_server *server);

/* tile_drag.c */
/* The strip along an edge of the target, or its middle. */
struct wlr_box shale_tiled_zone_box(struct wlr_box target, enum shale_tiled_drop_zone zone);
enum shale_tiled_drop_zone shale_tiled_drop_box(struct wlr_box target, double lx, double ly,
						struct wlr_box *preview);
bool shale_drop_preview_tick(struct shale_server *server, uint32_t now);
/* A tile that the pointer holds at the edge of a canvas moves its view. True while it does. */
bool shale_tile_drag_scroll_tick(struct shale_server *server, uint32_t now);
/* The drop-preview rectangle shared by pointer drags and keyboard chords. */
void shale_drop_preview_begin(struct shale_server *server);
void shale_drop_preview_show(struct shale_server *server, shale_id d, struct wlr_box box,
			     bool empty_target);
void shale_drop_preview_hide(struct shale_server *server);
void shale_drop_preview_end(struct shale_server *server);
/* Ends a move like a pointer drop: the moved window keeps focus and its
 * monitor becomes the focused one. */
void shale_focus_moved_toplevel(struct shale_server *server, struct shale_toplevel *moved);
struct wlr_box shale_tiled_empty_drop_box(struct shale_server *server, shale_id m);
void shale_tile_drag_begin(struct shale_toplevel *toplevel);
void shale_tile_drag_handle_motion(struct shale_server *server);
void shale_tile_drag_finish(struct shale_server *server);

/* toplevel_drag.c */
bool shale_toplevel_drag_init(struct shale_server *server);
void shale_toplevel_drag_finish(struct shale_server *server);
void shale_toplevel_drag_update(struct shale_server *server);
bool shale_toplevel_drag_selection_allowed(struct shale_server *server,
					   struct wlr_data_source *source);
void shale_toplevel_drag_started(struct shale_server *server, struct wlr_drag *drag);
void shale_toplevel_drag_drop(struct shale_server *server, struct wlr_drag *drag);
struct wlr_scene_tree *shale_toplevel_drag_tree(struct shale_server *server, struct wlr_seat *seat);

/* touch.c */
/* The monitor of a touch screen, or NULL: it does nothing. */
struct wlr_output *shale_touch_output(struct shale_server *server, struct wlr_touch *touch);
void shale_touch_cancel_all(struct shale_server *server);
bool shale_touch_claim_press(struct shale_server *server, struct wlr_surface *surface,
			     uint32_t serial);
bool shale_touch_press_held(struct shale_server *server);
/* Where this finger is in the layout. */
struct shale_dpoint shale_touch_place(struct shale_server *server, int32_t touch_id);
void shale_touch_init(struct shale_server *server);
void shale_touch_finish(struct shale_server *server);

/* transient_seat.c */
bool shale_transient_seats_init(struct shale_server *server);
void shale_transient_seats_finish(struct shale_server *server);
void shale_transient_seats_apply_repeat(struct shale_server *server);
/* Moves the cursors to the new server->cursor_mgr; call it before the old one is freed. */
void shale_transient_seats_cursor_configure(struct shale_server *server);
/* Gives the outputs the pictures of their cursors again. */
void shale_transient_seats_cursor_reload(struct shale_server *server);
bool shale_transient_seats_update(struct shale_server *server); /* true: one lost its focus */
bool shale_transient_seats_focuses(struct shale_server *server, struct shale_toplevel *toplevel);
bool shale_transient_seats_add_device(struct shale_server *server, struct wlr_seat *seat,
				      struct wlr_input_device *device, struct wlr_output *output);

/* triggers.c */
/* triggers.c: XKB_KEY_NoSymbol when the name is none. */
xkb_keysym_t shale_trigger_from_name(const char *name);
bool shale_trigger_has_release(xkb_keysym_t sym);
bool shale_trigger_is_switch(xkb_keysym_t sym);
/* A button, a scroll, a switch or a gesture, and no key. */
bool shale_trigger_is_other(xkb_keysym_t sym);
/* True when a binding took the event, so no window gets it. */
bool shale_trigger_button(struct shale_server *server,
			  const struct wlr_pointer_button_event *event);
bool shale_trigger_axis(struct shale_server *server, const struct wlr_pointer_axis_event *event);
void shale_trigger_new_switch(struct shale_server *server, struct wlr_input_device *input);
xkb_keysym_t shale_gesture_sym(enum shale_gesture gesture, unsigned fingers);
/* "swipe:3:left"; XKB_KEY_NoSymbol for anything else. */
xkb_keysym_t shale_gesture_from_name(const char *name);

#endif /* SHALE_INPUT_INPUT_H */
