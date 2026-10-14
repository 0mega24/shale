#include <stdbool.h>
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

#include "shale.h"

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

static bool handle_vt_switch(struct shale_server *server, uint32_t modifiers,
			     xkb_keysym_t keysym, bool released) {
	if (released ||
	    !shale_config_get_bool(server, "session.vt_switching", true)) {
		return false;
	}
	uint32_t mask =
	    modifiers & ~(uint32_t)(WLR_MODIFIER_CAPS | WLR_MODIFIER_MOD2);
	if (mask != (WLR_MODIFIER_CTRL | WLR_MODIFIER_ALT)) {
		return false;
	}
	unsigned vt = vt_from_keysym(keysym);
	if (vt == 0) {
		return false;
	}
	if (server->session == NULL) {
		shale_log_error(
		    "VT switch to %u requested, but no wlroots session exists",
		    vt);
		return true;
	}
	if (!wlr_session_change_vt(server->session, vt)) {
		shale_log_error("VT switch to %u failed", vt);
		return true;
	}
	shale_log_info("VT switch to %u requested", vt);
	return true;
}

static void keyboard_handle_modifiers(struct wl_listener *listener,
				      void *data) {
	(void)data;
	struct shale_keyboard *keyboard =
	    wl_container_of(listener, keyboard, modifiers);

	if (!shale_session_lock_surface_allowed(
		keyboard->server,
		keyboard->server->seat->keyboard_state.focused_surface)) {
		return;
	}
	wlr_seat_set_keyboard(keyboard->server->seat, keyboard->wlr_keyboard);
	if (shale_input_method_modifiers(keyboard->server,
					 keyboard->wlr_keyboard))
		return;
	wlr_seat_keyboard_notify_modifiers(keyboard->server->seat,
					   &keyboard->wlr_keyboard->modifiers);
}

static void keyboard_handle_key(struct wl_listener *listener, void *data) {
	struct shale_keyboard *keyboard =
	    wl_container_of(listener, keyboard, key);
	struct shale_server *server = keyboard->server;
	struct wlr_keyboard_key_event *event = data;
	struct wlr_seat *seat = server->seat;

	if (server->idle_notifier != NULL) {
		wlr_idle_notifier_v1_notify_activity(server->idle_notifier,
						     seat);
	}
	shale_idle_notify_activity(server);

	/* sxhkd matches keycode + modifier mask, not the shift-applied keysym;
	 * use level 0. */
	uint32_t keycode = event->keycode + 8;
	struct xkb_keymap *keymap =
	    xkb_state_get_keymap(keyboard->wlr_keyboard->xkb_state);
	xkb_layout_index_t layout = xkb_state_key_get_layout(
	    keyboard->wlr_keyboard->xkb_state, keycode);
	const xkb_keysym_t *syms;
	int nsyms =
	    xkb_keymap_key_get_syms_by_level(keymap, keycode, layout, 0, &syms);

	uint32_t modifiers = wlr_keyboard_get_modifiers(keyboard->wlr_keyboard);
	bool released = event->state == WL_KEYBOARD_KEY_STATE_RELEASED;
	/* Modal handlers run before the binding matcher and intentionally
	 * consume releases. Stop repeat here so entering a modal command can
	 * never leave its launcher repeating indefinitely. */
	if (released) {
		shale_bindings_stop_repeat(server);
	}

	if (server->session_locked) {
		bool vt_handled = false;
		for (int i = 0; i < nsyms; i++) {
			vt_handled |= handle_vt_switch(server, modifiers,
						       syms[i], released);
		}
		if (!vt_handled &&
		    shale_session_lock_surface_allowed(
			server, seat->keyboard_state.focused_surface)) {
			wlr_seat_set_keyboard(seat, keyboard->wlr_keyboard);
			wlr_seat_keyboard_notify_key(seat, event->time_msec,
						     event->keycode,
						     event->state);
		}
		return;
	}

	/* Both press and release: @-release chords and the mid-chain Escape
	 * abort need release events too. */
	bool inhibited = shale_protocols_shortcuts_inhibited(server);
	bool handled = false;
	bool forward = false;
	for (int i = 0; i < nsyms; i++) {
		bool replay = false;
		if (released && syms[i] == server->suppress_grab_release) {
			server->suppress_grab_release = XKB_KEY_NoSymbol;
			handled = true;
		} else if (!released && syms[i] == XKB_KEY_Escape &&
			   (modifiers &
			    ~(WLR_MODIFIER_CAPS | WLR_MODIFIER_MOD2)) ==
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
		} else if (handle_vt_switch(server, modifiers, syms[i],
					    released)) {
			handled = true;
		} else if (shale_overview_handle_key(server, syms[i],
						     released)) {
			handled = true;
		} else if (shale_easymotion_handle_key(server, syms[i],
						       released)) {
			handled = true;
		} else if (!inhibited &&
			   shale_bindings_handle_key(server, modifiers, syms[i],
						     released, &replay)) {
			handled = true;
			forward = forward || replay;
		}
	}

	uint32_t raw_keycode =
	    event->keycode % (sizeof(keyboard->forwarded_keycodes) * 8);
	uint8_t *byte = &keyboard->forwarded_keycodes[raw_keycode / 8];
	uint8_t bit = 1 << (raw_keycode % 8);
	bool was_forwarded = (*byte & bit) != 0;

	bool send = !handled || forward;
	if (released && was_forwarded) {
		send = true;
	}

	if (send && !(released && was_forwarded) &&
	    shale_input_method_key(server, keyboard, event)) {
		*byte &= ~bit;
		return;
	}
	if (released) {
		*byte &= ~bit;
	} else if (send) {
		*byte |= bit;
	} else {
		*byte &= ~bit;
	}

	if (send) {
		wlr_seat_set_keyboard(seat, keyboard->wlr_keyboard);
		wlr_seat_keyboard_notify_key(seat, event->time_msec,
					     event->keycode, event->state);
	}
}

static void keyboard_handle_destroy(struct wl_listener *listener, void *data) {
	(void)data;
	struct shale_keyboard *keyboard =
	    wl_container_of(listener, keyboard, destroy);
	wl_list_remove(&keyboard->modifiers.link);
	wl_list_remove(&keyboard->key.link);
	wl_list_remove(&keyboard->destroy.link);
	wl_list_remove(&keyboard->link);
	free(keyboard);
}

static void server_new_keyboard(struct shale_server *server,
				struct wlr_input_device *device) {
	struct wlr_keyboard *wlr_keyboard =
	    wlr_keyboard_from_input_device(device);

	struct shale_keyboard *keyboard = shale_xcalloc(1, sizeof(*keyboard));
	keyboard->server = server;
	keyboard->wlr_keyboard = wlr_keyboard;

	struct xkb_context *context = xkb_context_new(XKB_CONTEXT_NO_FLAGS);
	struct xkb_keymap *keymap = xkb_keymap_new_from_names(
	    context, NULL, XKB_KEYMAP_COMPILE_NO_FLAGS);

	wlr_keyboard_set_keymap(wlr_keyboard, keymap);
	xkb_keymap_unref(keymap);
	xkb_context_unref(context);
	wlr_keyboard_set_repeat_info(wlr_keyboard, 25, 600);

	keyboard->modifiers.notify = keyboard_handle_modifiers;
	wl_signal_add(&wlr_keyboard->events.modifiers, &keyboard->modifiers);
	keyboard->key.notify = keyboard_handle_key;
	wl_signal_add(&wlr_keyboard->events.key, &keyboard->key);
	keyboard->destroy.notify = keyboard_handle_destroy;
	wl_signal_add(&device->events.destroy, &keyboard->destroy);

	wlr_seat_set_keyboard(server->seat, keyboard->wlr_keyboard);

	wl_list_insert(&server->keyboards, &keyboard->link);
}

static void server_new_pointer(struct shale_server *server,
			       struct wlr_input_device *device) {
	wlr_cursor_attach_input_device(server->cursor, device);
}

void shale_input_add_device(struct shale_server *server,
			    struct wlr_input_device *device) {
	switch (device->type) {
	case WLR_INPUT_DEVICE_KEYBOARD:
		server_new_keyboard(server, device);
		break;
	case WLR_INPUT_DEVICE_POINTER:
		server_new_pointer(server, device);
		break;
	case WLR_INPUT_DEVICE_TOUCH:
		shale_touch_new_input(server, device);
		break;
	case WLR_INPUT_DEVICE_TABLET:
		shale_tablet_new_input(server, device);
		break;
	default:
		break;
	}
	uint32_t caps = WL_SEAT_CAPABILITY_POINTER;
	if (!wl_list_empty(&server->keyboards)) {
		caps |= WL_SEAT_CAPABILITY_KEYBOARD;
	}
	if (server->touch_device_count > 0) {
		caps |= WL_SEAT_CAPABILITY_TOUCH;
	}
	wlr_seat_set_capabilities(server->seat, caps);
}

static void server_new_input(struct wl_listener *listener, void *data) {
	struct shale_server *server =
	    wl_container_of(listener, server, new_input);
	shale_input_add_device(server, data);
}

void shale_input_init(struct shale_server *server) {
	wl_list_init(&server->keyboards);
	server->new_input.notify = server_new_input;
	wl_signal_add(&server->backend->events.new_input, &server->new_input);
}

void shale_input_finish(struct shale_server *server) {
	wl_list_remove(&server->new_input.link);
}
