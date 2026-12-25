// SPDX-License-Identifier: BSD-2-Clause
/* The layout that the user types with: which one it is, and a command for another one. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <wlr/interfaces/wlr_keyboard.h>
#include <wlr/types/wlr_keyboard.h>
#include <wlr/types/wlr_virtual_keyboard_v1.h>
#include <xkbcommon/xkbcommon.h>

#include "input_devices.h"
#include "shale.h"

static bool has_layouts(const struct shale_keyboard *keyboard) {
	return keyboard->wlr_keyboard->xkb_state != NULL &&
	       wlr_input_device_get_virtual_keyboard(&keyboard->wlr_keyboard->base) == NULL;
}

/* The one with the last key, else the last one that was plugged in. NULL: only virtual ones. */
static struct shale_keyboard *user_keyboard(struct shale_server *server) {
	struct shale_keyboard *keyboard;
	if (server->input_state == NULL) {
		return NULL;
	}
	if (server->input_state->last_typed != NULL) {
		return server->input_state->last_typed;
	}
	wl_list_for_each(keyboard, &server->keyboards, link) {
		if (has_layouts(keyboard)) {
			return keyboard;
		}
	}
	return NULL;
}

static const char *layout_name(struct xkb_keymap *keymap, xkb_layout_index_t index) {
	const char *name = xkb_keymap_layout_get_name(keymap, index);
	return name != NULL ? name : "";
}

static bool same_layouts(struct xkb_keymap *a, struct xkb_keymap *b) {
	if (a == b) {
		return true;
	}
	if (a == NULL || b == NULL || xkb_keymap_num_layouts(a) != xkb_keymap_num_layouts(b)) {
		return false;
	}
	for (xkb_layout_index_t i = 0; i < xkb_keymap_num_layouts(a); i++) {
		if (strcmp(layout_name(a, i), layout_name(b, i)) != 0) {
			return false;
		}
	}
	return true;
}

void shale_keyboard_typed(struct shale_keyboard *keyboard) {
	struct shale_input_state *state = keyboard->server->input_state;
	if (state->last_typed != keyboard && has_layouts(keyboard)) {
		state->last_typed = keyboard;
		shale_events_changed(keyboard->server, SHALE_EVENTS_SESSION);
	}
}

void shale_keyboard_modifiers_changed(struct shale_keyboard *keyboard) {
	const struct wlr_keyboard_modifiers *now = &keyboard->wlr_keyboard->modifiers;
	if (keyboard->group != now->group || keyboard->locked != now->locked) {
		keyboard->group = now->group;
		keyboard->locked = now->locked;
		shale_events_changed(keyboard->server, SHALE_EVENTS_SESSION);
	}
}

struct shale_keyboard_shown shale_keyboard_shown(struct shale_server *server) {
	struct shale_input_state *state = server->input_state;
	const struct shale_keyboard *keyboard = user_keyboard(server);
	if (keyboard == NULL) {
		return (struct shale_keyboard_shown){0};
	}
	struct wlr_keyboard *wlr_keyboard = keyboard->wlr_keyboard;
	if (!same_layouts(state->shown_keymap, wlr_keyboard->keymap)) {
		xkb_keymap_unref(state->shown_keymap);
		state->shown_keymap = xkb_keymap_ref(wlr_keyboard->keymap);
		state->shown_keymaps++;
	}
	return (struct shale_keyboard_shown){
	    .keymap = state->shown_keymaps,
	    .layout = wlr_keyboard->modifiers.group,
	    .capslock =
		xkb_state_led_name_is_active(wlr_keyboard->xkb_state, XKB_LED_NAME_CAPS) > 0,
	    .numlock = xkb_state_led_name_is_active(wlr_keyboard->xkb_state, XKB_LED_NAME_NUM) > 0,
	};
}

struct xkb_keymap *shale_keyboard_shown_keymap(struct shale_server *server) {
	return server->input_state != NULL ? server->input_state->shown_keymap : NULL;
}

/* The place of a name of the keymap, or of a code of keyboard.layout such as `us`. */
static bool find_layout(const struct shale_keyboard *keyboard, const char *name,
			xkb_layout_index_t *index) {
	struct xkb_keymap *keymap = keyboard->wlr_keyboard->keymap;
	xkb_layout_index_t count = xkb_keymap_num_layouts(keymap);
	for (*index = 0; *index < count; (*index)++) {
		if (strcmp(layout_name(keymap, *index), name) == 0) {
			return true;
		}
	}
	const char *codes = shale_config_get_for_device(
	    keyboard->server, shale_input_config_device(keyboard->record), "keyboard.layout");
	if (codes == NULL || codes[0] == '\0') {
		codes = getenv("XKB_DEFAULT_LAYOUT");
	}
	size_t length = strlen(name);
	for (*index = 0; codes != NULL && *index < count; (*index)++) {
		if (strncmp(codes, name, length) == 0 &&
		    (codes[length] == ',' || codes[length] == '\0')) {
			return true;
		}
		codes = strchr(codes, ',');
		codes = codes != NULL ? codes + 1 : NULL;
	}
	return false;
}

static void choose_layout(struct shale_keyboard *keyboard, xkb_layout_index_t layout) {
	const struct wlr_keyboard_modifiers *m = &keyboard->wlr_keyboard->modifiers;
	wlr_keyboard_notify_modifiers(keyboard->wlr_keyboard, m->depressed, m->latched, m->locked,
				      layout);
}

static void list_layouts(struct xkb_keymap *keymap, char *text, size_t size) {
	size_t used = 0;
	text[0] = '\0';
	for (xkb_layout_index_t i = 0; i < xkb_keymap_num_layouts(keymap) && used < size; i++) {
		used += (size_t)snprintf(text + used, size - used, "%s'%s'", i > 0 ? ", " : "",
					 layout_name(keymap, i));
	}
}

bool shale_keyboard_choose_layout(struct shale_server *server, const char *name, char *err,
				  size_t errlen) {
	struct shale_keyboard *user = user_keyboard(server);
	if (user == NULL) {
		snprintf(err, errlen, "there is no keyboard with a layout");
		return false;
	}
	struct xkb_keymap *keymap = user->wlr_keyboard->keymap;
	xkb_layout_index_t count = xkb_keymap_num_layouts(keymap), layout = 0;
	bool next = strcmp(name, "next") == 0;
	if (next || strcmp(name, "prev") == 0) {
		if (count < 2) {
			snprintf(
			    err, errlen,
			    "the keyboard has one layout, '%s'; keyboard.layout can name more, "
			    "as in 'us,de'",
			    layout_name(keymap, 0));
			return false;
		}
		layout = (user->wlr_keyboard->modifiers.group + (next ? 1 : count - 1)) % count;
	} else if (!find_layout(user, name, &layout)) {
		char names[512];
		list_layouts(keymap, names, sizeof(names));
		snprintf(err, errlen, "the keyboard has no layout '%s'; it has %s", name, names);
		return false;
	}
	struct shale_keyboard *keyboard;
	wl_list_for_each(keyboard, &server->keyboards, link) {
		if (keyboard != user && has_layouts(keyboard) &&
		    same_layouts(keyboard->wlr_keyboard->keymap, keymap)) {
			choose_layout(keyboard, layout);
		}
	}
	choose_layout(user, layout); /* the last one: the seat takes it */
	return true;
}
