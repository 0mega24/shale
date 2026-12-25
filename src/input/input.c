// SPDX-License-Identifier: BSD-2-Clause
#include <stdbool.h>
#include <errno.h>
#include <stdio.h>
#include <string.h>
#include <wlr/interfaces/wlr_keyboard.h>
#include <wlr/types/wlr_virtual_keyboard_v1.h>
#include <stdlib.h>
#include <wlr/backend.h>
#include <wlr/backend/session.h>
#include <wlr/types/wlr_cursor.h>
#include <wlr/types/wlr_idle_notify_v1.h>
#include <wlr/types/wlr_input_device.h>
#include <wlr/types/wlr_keyboard.h>
#include <wlr/types/wlr_seat.h>
#include <wlr/util/log.h>
#include <xkbcommon/xkbcommon.h>

#include "input_devices.h"
#include "shale.h"

void shale_input_count_action(struct shale_server *s) {
	s->last_user_action_msec = shale_now_msec();
	s->user_actions++;
	shale_workspace_change_finish(s);
}

void shale_input_activity(struct shale_server *s, struct wlr_seat *seat) {
	shale_input_rest(s, seat);
	shale_output_wake_all(s);
}
void shale_input_rest(struct shale_server *s, struct wlr_seat *seat) {
	if (s->idle_notifier != NULL) {
		wlr_idle_notifier_v1_notify_activity(s->idle_notifier, seat);
	}
	shale_idle_notify_activity(s);
}
static const char *config_value(void *ctx, const char *key) { return shale_config_get(ctx, key); }
/* The settings that one keyboard gets. */
struct device_values {
	struct shale_server *server;
	struct shale_config_device device;
};
static const char *device_value(void *ctx, const char *key) {
	const struct device_values *values = ctx;
	return shale_config_get_for_device(values->server, values->device, key);
}
static const char *xkb_option(shale_setting_get get, void *ctx, const char *key) {
	const char *value = get(ctx, key);
	return value && value[0] ? value : NULL;
}
static bool repeat_value(shale_setting_get get, void *ctx, const char *key, int fallback, int *out,
			 int max) {
	const char *text = get(ctx, key);
	if (!text || !text[0]) {
		*out = fallback;
		return true;
	}
	errno = 0;
	char *end;
	long value = strtol(text, &end, 10);
	if (errno || *end || end == text || value < 0 || value > max) {
		return false;
	}
	*out = (int)value;
	return true;
}
static struct xkb_keymap *keymap_from(shale_setting_get get, void *ctx) {
	struct xkb_rule_names names = {.rules = xkb_option(get, ctx, "keyboard.rules"),
				       .model = xkb_option(get, ctx, "keyboard.model"),
				       .layout = xkb_option(get, ctx, "keyboard.layout"),
				       .variant = xkb_option(get, ctx, "keyboard.variant"),
				       .options = xkb_option(get, ctx, "keyboard.options")};
	struct xkb_context *context = xkb_context_new(XKB_CONTEXT_NO_FLAGS);
	if (!context) {
		return NULL;
	}
	struct xkb_keymap *keymap =
	    xkb_keymap_new_from_names(context, &names, XKB_KEYMAP_COMPILE_NO_FLAGS);
	xkb_context_unref(context);
	return keymap;
}
/* Checks the input settings read through get and compiles their keymap; the caller unrefs it. */
static bool input_settings(shale_setting_get get, void *ctx, int *rate, int *delay,
			   struct xkb_keymap **keymap) {
	if (!repeat_value(get, ctx, "keyboard.repeat_rate", 25, rate, 1000) ||
	    !repeat_value(get, ctx, "keyboard.repeat_delay_ms", 600, delay, 60000)) {
		return false;
	}
	*keymap = keymap_from(get, ctx);
	return *keymap != NULL;
}
bool shale_input_settings_valid(shale_setting_get get, void *ctx) {
	int rate, delay;
	struct xkb_keymap *keymap = NULL;
	bool ok = input_settings(get, ctx, &rate, &delay, &keymap);
	xkb_keymap_unref(keymap);
	return ok;
}
bool shale_input_keymap_compiles(struct shale_server *server, const char *match) {
	struct device_values values = {server, {.name = match}};
	struct xkb_keymap *keymap = keymap_from(device_value, &values);
	xkb_keymap_unref(keymap);
	return keymap != NULL;
}

/* The keymap of its own settings, else the one of all keyboards, or NULL. The caller unrefs it. */
static struct xkb_keymap *keymap_of(const struct input_record *record, struct xkb_keymap *common) {
	struct shale_server *server = record->server;
	struct device_values values = {server, shale_input_config_device(record)};
	bool own = false;
	for (size_t i = 0; i < SHALE_KEYMAP_KEYS; i++) {
		own = own || device_value(&values, shale_keymap_keys[i]) !=
				 shale_config_get(server, shale_keymap_keys[i]);
	}
	struct xkb_keymap *keymap = own ? keymap_from(device_value, &values) : NULL;
	if (own && keymap == NULL) {
		shale_log_error("input: the keyboard settings of '%s' do not produce a "
				"valid keymap; it uses the settings for all keyboards",
				values.device.name);
	}
	/* Those can make none either, and xkb_keymap_ref reads what it gets. */
	if (keymap == NULL && common != NULL) {
		keymap = xkb_keymap_ref(common);
	}
	return keymap;
}

void shale_input_update_capabilities(struct shale_server *s) {
	if (!s->input_state) {
		return;
	}
	uint32_t caps = 0;
	struct wlr_keyboard *fallback = NULL;
	struct shale_keyboard *keyboard;
	wl_list_for_each(keyboard, &s->keyboards, link) {
		caps |= WL_SEAT_CAPABILITY_KEYBOARD;
		if (!fallback) {
			fallback = keyboard->wlr_keyboard;
		}
	}
	struct input_record *record;
	wl_list_for_each(record, &s->input_state->devices, link) {
		if (record->device->type == WLR_INPUT_DEVICE_POINTER ||
		    record->device->type == WLR_INPUT_DEVICE_TOUCH ||
		    record->device->type == WLR_INPUT_DEVICE_TABLET) {
			caps |= WL_SEAT_CAPABILITY_POINTER;
		}
		if (record->device->type == WLR_INPUT_DEVICE_TOUCH) {
			caps |= WL_SEAT_CAPABILITY_TOUCH;
		}
	}
	struct wlr_keyboard *current = wlr_seat_get_keyboard(s->seat);
	bool current_present = false;
	wl_list_for_each(keyboard, &s->keyboards, link) {
		if (current == keyboard->wlr_keyboard) {
			current_present = true;
		}
	}
	if (!current_present) {
		wlr_seat_set_keyboard(s->seat, fallback);
	}
	wlr_seat_set_capabilities(s->seat, caps);
	if (!(caps & WL_SEAT_CAPABILITY_POINTER)) {
		wlr_seat_pointer_notify_clear_focus(s->seat);
	}
}
static void record_destroyed(struct wl_listener *listener, void *data) {
	(void)data;
	struct input_record *record = wl_container_of(listener, record, destroy);
	struct shale_server *s = record->server;
	wl_list_remove(&record->destroy.link);
	wl_list_remove(&record->link);
	shale_gestures_forget_device(s, record->device);
	free(record);
	shale_events_changed(s, SHALE_EVENTS_DEVICES);
	shale_input_update_active(s);
	shale_input_update_capabilities(s);
}
void shale_input_configure_devices(struct shale_server *s) {
	struct input_record *record;
	if (s->input_state != NULL) {
		wl_list_for_each(record, &s->input_state->devices, link) {
			shale_input_device_configure(record);
		}
		shale_input_update_active(s);
	}
}
bool shale_input_apply_keyboard(struct shale_server *s) {
	if (!s->input_state) {
		return true;
	}
	int rate, delay;
	struct xkb_keymap *keymap = NULL;
	if (!input_settings(config_value, s, &rate, &delay, &keymap)) {
		xkb_keymap_unref(keymap);
		return false;
	}
	struct shale_keyboard *keyboard;
	wl_list_for_each(keyboard, &s->keyboards, link) {
		if (!wlr_input_device_get_virtual_keyboard(&keyboard->wlr_keyboard->base)) {
			// Setting a keymap clears the locks and the layout; a reload must not undo
			// the user's own.
			struct wlr_keyboard_modifiers *m = &keyboard->wlr_keyboard->modifiers;
			uint32_t locked = m->locked, layout = m->group;
			struct xkb_keymap *own = keymap_of(keyboard->record, keymap);
			wlr_keyboard_set_keymap(keyboard->wlr_keyboard, own);
			wlr_keyboard_notify_modifiers(
			    keyboard->wlr_keyboard, m->depressed, m->latched, locked,
			    layout < xkb_keymap_num_layouts(own) ? layout : 0);
			xkb_keymap_unref(own);
		}
		wlr_keyboard_set_repeat_info(keyboard->wlr_keyboard, rate, delay);
		shale_events_changed(s, SHALE_EVENTS_SESSION);
	}
	xkb_keymap_unref(keymap);
	shale_transient_seats_apply_repeat(s);
	shale_input_configure_devices(s);
	return true;
}

#ifndef XKB_KEY_Switch_VT_1
#define XKB_KEY_Switch_VT_1 0x1008fe01
#endif
#ifndef XKB_KEY_Switch_VT_12
#define XKB_KEY_Switch_VT_12 0x1008fe0c
#endif

static unsigned vt_from_keysym(xkb_keysym_t keysym) {
	if (keysym >= XKB_KEY_F1 && keysym <= XKB_KEY_F12) {
		return (unsigned)(keysym - XKB_KEY_F1 + 1);
	}
	if (keysym >= XKB_KEY_Switch_VT_1 && keysym <= XKB_KEY_Switch_VT_12) {
		return (unsigned)(keysym - XKB_KEY_Switch_VT_1 + 1);
	}
	return 0;
}

static bool handle_vt_switch(struct shale_server *server, uint32_t modifiers, bool released,
			     xkb_keysym_t keysym) {
	if (released || !shale_config_get_bool(server, "session.vt_switching", true)) {
		return false;
	}
	uint32_t mask = modifiers & ~(uint32_t)(WLR_MODIFIER_CAPS | WLR_MODIFIER_MOD2);
	if (mask != (WLR_MODIFIER_CTRL | WLR_MODIFIER_ALT)) {
		return false;
	}
	unsigned vt = vt_from_keysym(keysym);
	if (vt == 0) {
		return false;
	}
	if (server->session == NULL) {
		shale_log_error("VT switch to %u requested, but no wlroots session exists", vt);
		return true;
	}
	if (!wlr_session_change_vt(server->session, vt)) {
		shale_log_error("VT switch to %u failed", vt);
		return true;
	}
	shale_log_info("VT switch to %u requested", vt);
	return true;
}

static void keyboard_handle_modifiers(struct wl_listener *listener, void *data) {
	(void)data;
	struct shale_keyboard *keyboard = wl_container_of(listener, keyboard, modifiers);

	shale_keyboard_modifiers_changed(keyboard);
	if (!shale_session_lock_surface_allowed(
		keyboard->server, keyboard->server->seat->keyboard_state.focused_surface)) {
		return;
	}
	wlr_seat_set_keyboard(keyboard->server->seat, keyboard->wlr_keyboard);
	if (shale_input_method_modifiers(keyboard->server, keyboard->wlr_keyboard)) {
		return;
	}
	wlr_seat_keyboard_notify_modifiers(keyboard->server->seat,
					   &keyboard->wlr_keyboard->modifiers);
}

static bool key_forwarded(const struct shale_keyboard *keyboard, uint32_t keycode) {
	return (keyboard->forwarded_keycodes[keycode / 8 % 32] & (1 << (keycode % 8))) != 0;
}

static void set_key_forwarded(struct shale_keyboard *keyboard, uint32_t keycode, bool forwarded) {
	uint8_t bit = 1 << (keycode % 8);
	keyboard->forwarded_keycodes[keycode / 8 % 32] &= ~bit;
	if (forwarded) {
		keyboard->forwarded_keycodes[keycode / 8 % 32] |= bit;
	}
}

/* The held keys that a window may know of: not those of a binding or of the input method. */
size_t shale_input_forwarded_keys(struct shale_server *server, struct wlr_keyboard *wlr_keyboard,
				  uint32_t keycodes[WLR_KEYBOARD_KEYS_CAP]) {
	size_t count = 0;
	struct shale_keyboard *keyboard;
	wl_list_for_each(keyboard, &server->keyboards, link) {
		if (keyboard->wlr_keyboard != wlr_keyboard) {
			continue;
		}
		for (size_t i = 0; i < wlr_keyboard->num_keycodes; i++) {
			if (key_forwarded(keyboard, wlr_keyboard->keycodes[i])) {
				keycodes[count++] = wlr_keyboard->keycodes[i];
			}
		}
	}
	return count;
}

/* To the input method or the window with the focus. A release goes only where its press went. */
static void forward_key(struct shale_keyboard *keyboard, struct wlr_keyboard_key_event *event) {
	struct shale_server *server = keyboard->server;
	bool released = event->state == WL_KEYBOARD_KEY_STATE_RELEASED;
	bool was_forwarded = key_forwarded(keyboard, event->keycode);
	set_key_forwarded(keyboard, event->keycode, false);
	if (!was_forwarded || !released) {
		if (shale_input_method_key(server, keyboard, event) || released) {
			return;
		}
		set_key_forwarded(keyboard, event->keycode, true);
		shale_ping_surface(server, server->seat->keyboard_state.focused_surface);
	}
	wlr_seat_set_keyboard(server->seat, keyboard->wlr_keyboard);
	wlr_seat_keyboard_notify_key(server->seat, event->time_msec, event->keycode, event->state);
}

/* Shift, Super and the like, also as the first key of a binding. */
static bool is_modifier(xkb_keysym_t keysym) {
	return (keysym >= XKB_KEY_Shift_L && keysym <= XKB_KEY_Hyper_R) ||
	       (keysym >= XKB_KEY_ISO_Lock && keysym <= XKB_KEY_ISO_Level5_Lock) ||
	       keysym == XKB_KEY_Num_Lock;
}

static void keyboard_handle_key(struct wl_listener *listener, void *data) {
	struct shale_keyboard *keyboard = wl_container_of(listener, keyboard, key);
	struct shale_server *server = keyboard->server;
	if (!keyboard->wlr_keyboard->xkb_state) {
		return;
	}
	struct wlr_keyboard_key_event *event = data;
	struct wlr_seat *seat = server->seat;
	shale_keyboard_typed(keyboard);

	bool released = event->state == WL_KEYBOARD_KEY_STATE_RELEASED;
	if (released) {
		shale_input_rest(server, seat);
	} else {
		shale_input_activity(server, seat);
	}

	uint32_t keycode = event->keycode + 8; /* evdev to XKB */
	struct xkb_keymap *keymap = xkb_state_get_keymap(keyboard->wlr_keyboard->xkb_state);
	xkb_layout_index_t layout =
	    xkb_state_key_get_layout(keyboard->wlr_keyboard->xkb_state, keycode);
	const xkb_keysym_t *syms;
	/* Level 0: a bind names the key without Shift, as in super+shift+1. */
	int nsyms = xkb_keymap_key_get_syms_by_level(keymap, keycode, layout, 0, &syms);

	uint32_t modifiers = wlr_keyboard_get_modifiers(keyboard->wlr_keyboard);
	if (!released) {
		shale_input_count_action(server);
	}
	/* Modal handlers run before the binding matcher and intentionally
	 * consume releases. Stop repeat here so entering a modal command can
	 * never leave its launcher repeating indefinitely. */
	if (released) {
		shale_bindings_stop_repeat(server);
	}

	if (server->session_locked) {
		bool handled = false, forward = false;
		for (int i = 0; i < nsyms; i++) {
			bool replay = false;
			handled |= handle_vt_switch(server, modifiers, released, syms[i]) ||
				   shale_bindings_handle_key(server, modifiers, syms[i], released,
							     &replay);
			forward |= replay;
		}
		if (handled && !released) {
			set_key_forwarded(keyboard, event->keycode, false);
		}
		if ((released || !handled || forward) &&
		    shale_session_lock_surface_allowed(server,
						       seat->keyboard_state.focused_surface)) {
			forward_key(keyboard, event);
		}
		return;
	}

	/* Both press and release: @-release chords and the mid-chain Escape
	 * abort need release events too. */
	bool inhibited = shale_protocols_shortcuts_inhibited(server);
	bool handled = false;
	bool forward = false;
	bool in_overview = shale_overview_is_open(server) && !shale_layer_takes_keyboard(server);
	char typed[16];
	xkb_state_key_get_utf8(keyboard->wlr_keyboard->xkb_state, keycode, typed, sizeof(typed));
	for (int i = 0; i < nsyms; i++) {
		const char *text = i == 0 ? typed : ""; /* a key with two symbols types once */
		struct shale_overview_key key = {syms[i], modifiers, text, released};
		bool replay = false;
		if (released && syms[i] == server->suppress_grab_release) {
			server->suppress_grab_release = XKB_KEY_NoSymbol;
			handled = true;
		} else if (!released && syms[i] == XKB_KEY_Escape &&
			   (modifiers & ~(WLR_MODIFIER_CAPS | WLR_MODIFIER_MOD2)) ==
			       (WLR_MODIFIER_CTRL | WLR_MODIFIER_ALT)) {
			shale_protocols_release_shortcuts(server);
			shale_constraints_release(server);
			shale_reset_cursor_mode(server);
			handled = true;
		} else if (!released && syms[i] == XKB_KEY_Escape &&
			   server->cursor_mode != SHALE_CURSOR_PASSTHROUGH) {
			server->suppress_grab_release = syms[i];
			shale_reset_cursor_mode(server);
			handled = true;
		} else if (handle_vt_switch(server, modifiers, released, syms[i]) ||
			   shale_overview_handle_key(server, &key) ||
			   shale_pick_place_handle_key(server, syms[i], released)) {
			handled = true;
		} else if (!inhibited && shale_bindings_handle_key(server, modifiers, syms[i],
								   released, &replay)) {
			handled = true;
			forward = forward || replay;
		}
	}
	if (in_overview) { /* no window gets a key that is for the overview or a bind */
		handled = true;
		forward = false;
	}

	if (released || !handled || forward) {
		forward_key(keyboard, event);
		if (!released && !(nsyms > 0 && is_modifier(syms[0]))) {
			shale_focus_used(server, seat->keyboard_state.focused_surface);
		}
	} else {
		set_key_forwarded(keyboard, event->keycode, false);
	}
}

static void keyboard_handle_destroy(struct wl_listener *listener, void *data) {
	(void)data;
	struct shale_keyboard *keyboard = wl_container_of(listener, keyboard, destroy);
	wl_list_remove(&keyboard->modifiers.link);
	wl_list_remove(&keyboard->key.link);
	wl_list_remove(&keyboard->destroy.link);
	wl_list_remove(&keyboard->link);
	struct shale_input_state *state = keyboard->server->input_state;
	if (state != NULL && state->last_typed == keyboard) {
		state->last_typed = NULL;
	}
	shale_events_changed(keyboard->server, SHALE_EVENTS_SESSION);
	free(keyboard);
}

static void keyboard_lock_numlock(struct wlr_keyboard *wlr_keyboard) {
	if (!wlr_keyboard->keymap) {
		return;
	}
	xkb_mod_index_t num = xkb_keymap_mod_get_index(wlr_keyboard->keymap, XKB_MOD_NAME_NUM);
	if (num == XKB_MOD_INVALID) {
		return;
	}
	struct wlr_keyboard_modifiers *m = &wlr_keyboard->modifiers;
	wlr_keyboard_notify_modifiers(wlr_keyboard, m->depressed, m->latched,
				      m->locked | (1u << num), m->group);
}

/* The backend announces the first keyboards before init.lua is read, so they missed the setting. */
void shale_input_apply_startup_numlock(struct shale_server *server) {
	if (!shale_config_get_bool(server, "keyboard.numlock", false)) {
		return;
	}
	struct shale_keyboard *keyboard;
	wl_list_for_each(keyboard, &server->keyboards, link) {
		if (!wlr_input_device_get_virtual_keyboard(&keyboard->wlr_keyboard->base)) {
			keyboard_lock_numlock(keyboard->wlr_keyboard);
		}
	}
}

static void server_new_keyboard(struct input_record *record) {
	struct shale_server *server = record->server;
	struct wlr_input_device *device = record->device;
	struct wlr_keyboard *wlr_keyboard = wlr_keyboard_from_input_device(device);

	struct shale_keyboard *keyboard = shale_xcalloc(1, sizeof(*keyboard));
	keyboard->server = server;
	keyboard->wlr_keyboard = wlr_keyboard;
	keyboard->record = record;

	if (!wlr_input_device_get_virtual_keyboard(device)) {
		struct xkb_keymap *common = keymap_from(config_value, server);
		struct xkb_keymap *keymap = keymap_of(record, common);
		if (keymap) {
			wlr_keyboard_set_keymap(wlr_keyboard, keymap);
			xkb_keymap_unref(keymap);
		}
		xkb_keymap_unref(common);
		// Only when the keyboard appears: a reload must not undo the user's own toggle.
		if (shale_config_get_bool(server, "keyboard.numlock", false)) {
			keyboard_lock_numlock(wlr_keyboard);
		}
	}
	int rate = 25, delay = 600;
	repeat_value(config_value, server, "keyboard.repeat_rate", 25, &rate, 1000);
	repeat_value(config_value, server, "keyboard.repeat_delay_ms", 600, &delay, 60000);
	wlr_keyboard_set_repeat_info(wlr_keyboard, rate, delay);

	keyboard->modifiers.notify = keyboard_handle_modifiers;
	wl_signal_add(&wlr_keyboard->events.modifiers, &keyboard->modifiers);
	keyboard->key.notify = keyboard_handle_key;
	wl_signal_add(&wlr_keyboard->events.key, &keyboard->key);
	keyboard->destroy.notify = keyboard_handle_destroy;
	wl_signal_add(&device->events.destroy, &keyboard->destroy);

	wlr_seat_set_keyboard(server->seat, keyboard->wlr_keyboard);

	wl_list_insert(&server->keyboards, &keyboard->link);
	shale_events_changed(server, SHALE_EVENTS_SESSION);
}

bool shale_input_user_acted(const struct shale_server *server) {
	return server->user_actions > 0 && !shale_input_is_modal(server) &&
	       server->cursor_mode == SHALE_CURSOR_PASSTHROUGH &&
	       (uint32_t)(shale_now_msec() - server->last_user_action_msec) <= 5000;
}

/* The lock or the overview has the input, not the windows. */
bool shale_input_is_modal(const struct shale_server *server) {
	return server->session_locked || server->overview.phase != SHALE_OVERVIEW_HIDDEN;
}

/* The devices know: the seat's button count restarts when the pointer enters another surface. */
bool shale_input_press_held(struct shale_server *server) {
	struct input_record *record;
	if (server->input_state != NULL) {
		wl_list_for_each(record, &server->input_state->devices, link) {
			if (record->device->type == WLR_INPUT_DEVICE_POINTER &&
			    wlr_pointer_from_input_device(record->device)->button_count > 0) {
				return true;
			}
		}
	}
	struct shale_tablet_tool *tool;
	wl_list_for_each(tool, &server->tablet_tools, link) {
		if (tool->fallback_down || tool->fallback_buttons != 0) {
			return true;
		}
	}
	return shale_touch_press_held(server);
}

bool shale_input_claim_press(struct shale_server *server, struct wlr_surface *surface,
			     uint32_t serial) {
	return wlr_seat_validate_pointer_grab_serial(server->seat, surface, serial) ||
	       (server->cursor_mode == SHALE_CURSOR_PASSTHROUGH &&
		!shale_input_press_held(server) &&
		(shale_touch_claim_press(server, surface, serial) ||
		 shale_tablet_claim_press(server, surface, serial)));
}

void shale_input_press_ended(struct shale_server *server) {
	if (server->grabbed_toplevel != NULL && !shale_input_press_held(server)) {
		shale_floating_drag_finish(server);
		shale_reset_cursor_mode(server);
	}
	shale_pointer_schedule_lookup_if_due(server);
}

void shale_input_add_device(struct shale_server *server, struct wlr_input_device *device) {
	struct input_record *record = shale_xcalloc(1, sizeof(*record));
	record->server = server;
	record->device = device;
	record->id = ++server->input_state->last_id;
	record->active = true;
	record->is_virtual = shale_protocols_is_virtual(server, device);
	shale_input_device_identify(record);
	switch (device->type) {
	case WLR_INPUT_DEVICE_KEYBOARD:
		server_new_keyboard(record);
		break;
	case WLR_INPUT_DEVICE_POINTER:
	case WLR_INPUT_DEVICE_TOUCH:
		wlr_cursor_attach_input_device(server->cursor, device);
		break;
	case WLR_INPUT_DEVICE_TABLET_PAD:
		shale_tablet_pad_new_input(server, device);
		break;
	case WLR_INPUT_DEVICE_TABLET:
		shale_tablet_new_input(server, device);
		break;
	case WLR_INPUT_DEVICE_SWITCH:
		shale_trigger_new_switch(server, device);
		break;
	default:
		break;
	}
	shale_input_device_configure(record);
	record->destroy.notify = record_destroyed;
	wl_signal_add(&device->events.destroy, &record->destroy);
	wl_list_insert(&server->input_state->devices, &record->link);
	shale_events_changed(server, SHALE_EVENTS_DEVICES);
	shale_input_update_active(server);
	shale_input_update_capabilities(server);
}

static void server_new_input(struct wl_listener *listener, void *data) {
	struct shale_server *server = wl_container_of(listener, server, new_input);
	shale_input_add_device(server, data);
}

void shale_input_init(struct shale_server *server) {
	server->input_state = shale_xcalloc(1, sizeof(*server->input_state));
	wl_list_init(&server->input_state->devices);
	wl_list_init(&server->input_state->map_places);
	wl_list_init(&server->keyboards);
	server->new_input.notify = server_new_input;
	wl_signal_add(&server->backend->events.new_input, &server->new_input);
}

void shale_input_finish(struct shale_server *server) {
	wl_list_remove(&server->new_input.link);
	if (server->input_state) {
		struct input_record *record, *tmp;
		wl_list_for_each_safe(record, tmp, &server->input_state->devices, link) {
			wl_list_remove(&record->destroy.link);
			wl_list_remove(&record->link);
			free(record);
		}
		xkb_keymap_unref(server->input_state->shown_keymap);
		shale_input_map_finish(server);
		free(server->input_state);
		server->input_state = NULL;
	}
}
