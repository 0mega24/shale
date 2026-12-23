// SPDX-License-Identifier: BSD-2-Clause
#include <assert.h>
#include <linux/input-event-codes.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <wlr/backend/interface.h>
#include <wlr/interfaces/wlr_keyboard.h>
#include <wlr/interfaces/wlr_pointer.h>
#include "shale.h"
/* Each state that takes the input from the windows, alone. */
static void test_modal_states(void) {
	static const struct {
		const char *name;
		bool locked, labels;
		enum shale_overview_phase phase;
		bool modal;
	} rows[] = {
	    {"desktop", false, false, SHALE_OVERVIEW_HIDDEN, false},
	    {"locked", true, false, SHALE_OVERVIEW_HIDDEN, true},
	    {"labels", false, true, SHALE_OVERVIEW_HIDDEN, true},
	    {"overview opening", false, false, SHALE_OVERVIEW_OPENING, true},
	    {"overview open", false, false, SHALE_OVERVIEW_ACTIVE, true},
	    {"overview closing", false, false, SHALE_OVERVIEW_CLOSING, true},
	};
	for (size_t i = 0; i < sizeof(rows) / sizeof(rows[0]); i++) {
		struct shale_server server = {.session_locked = rows[i].locked,
					      .easymotion.active = rows[i].labels,
					      .overview.phase = rows[i].phase};
		if (shale_input_is_modal(&server) != rows[i].modal) {
			fprintf(stderr, "wrong modal state: %s\n", rows[i].name);
			abort();
		}
	}
}

int main(void) {
	test_modal_states();
	const struct wlr_backend_impl backend_impl = {0};
	struct wlr_backend backend;
	wlr_backend_init(&backend, &backend_impl);
	struct shale_server server = {.backend = &backend};
	server.wl_display = wl_display_create();
	server.seat = wlr_seat_create(server.wl_display, "input-unit");
	server.cursor = wlr_cursor_create();
	shale_config_init(&server);
	shale_input_init(&server);
	const struct wlr_keyboard_impl keyboard_impl = {.name = "test"};
	struct wlr_keyboard first, second;
	wlr_keyboard_init(&first, &keyboard_impl, "first");
	wlr_keyboard_init(&second, &keyboard_impl, "second");
	shale_input_add_device(&server, &first.base);
	shale_input_add_device(&server, &second.base);
	assert(server.seat->capabilities == WL_SEAT_CAPABILITY_KEYBOARD);
	assert(wlr_seat_get_keyboard(server.seat) == &second);
	assert(shale_config_set(&server, "keyboard.repeat_rate", "37"));
	assert(shale_config_set(&server, "keyboard.repeat_delay_ms", "240"));
	assert(first.repeat_info.rate == 37 && second.repeat_info.delay == 240);
	assert(shale_config_set(&server, "keyboard.layout", "de"));
	assert(xkb_state_key_get_one_sym(first.xkb_state, KEY_Y + 8) == XKB_KEY_z);
	assert(!shale_config_set(&server, "keyboard.repeat_rate", "-1"));
	assert(first.repeat_info.rate == 37);
	assert(!shale_config_set(&server, "keyboard.layout", "no-such-shale-layout"));
	assert(xkb_state_key_get_one_sym(first.xkb_state, KEY_Y + 8) == XKB_KEY_z);
	assert(!shale_config_set(&server, "input.accel_speed", "nan"));
	assert(shale_config_set(&server, "input.tap_to_click", "true"));
	assert(shale_config_set(&server, "input.natural_scroll", "true"));
	assert(strcmp(shale_config_get(&server, "cursor.theme"), "") == 0);
	assert(strcmp(shale_config_get(&server, "cursor.size"), "24") == 0);
	assert(!shale_config_set(&server, "cursor.size", "7"));
	assert(!shale_config_set(&server, "cursor.size", "257"));
	assert(shale_config_set(&server, "cursor.size", "256"));
	assert(shale_config_set(&server, "cursor.theme", "Adwaita"));
	// keyboard.numlock locks Num Lock on keyboards that appear later, never on the ones already
	// there.
	assert(shale_config_set(&server, "keyboard.numlock", "true"));
	struct wlr_keyboard third;
	wlr_keyboard_init(&third, &keyboard_impl, "third");
	shale_input_add_device(&server, &third.base);
	xkb_mod_index_t num = xkb_keymap_mod_get_index(third.keymap, XKB_MOD_NAME_NUM);
	assert(num != XKB_MOD_INVALID && (third.modifiers.locked & (1u << num)));
	assert(!(first.modifiers.locked & (1u << num)));
	// A reload sets the keymap again: each keyboard keeps its own locks.
	assert(shale_input_reconfigure(&server));
	assert(third.modifiers.locked & (1u << num));
	assert(!(first.modifiers.locked & (1u << num)));
	// At startup the keyboards are there before the config: they get it after the load.
	shale_input_apply_startup_numlock(&server);
	assert(first.modifiers.locked & (1u << num));
	wlr_keyboard_finish(&third);
	wlr_keyboard_finish(&second);
	assert(wlr_seat_get_keyboard(server.seat) == &first);
	const struct wlr_pointer_impl pointer_impl = {.name = "test"};
	struct wlr_pointer pointer;
	wlr_pointer_init(&pointer, &pointer_impl, "pointer");
	shale_input_add_device(&server, &pointer.base);
	assert(server.seat->capabilities ==
	       (WL_SEAT_CAPABILITY_KEYBOARD | WL_SEAT_CAPABILITY_POINTER));
	wlr_pointer_finish(&pointer);
	assert(server.seat->capabilities == WL_SEAT_CAPABILITY_KEYBOARD);
	wlr_keyboard_finish(&first);
	assert(server.seat->capabilities == 0 && !wlr_seat_get_keyboard(server.seat));
	shale_input_finish(&server);
	wlr_cursor_destroy(server.cursor);
	wl_display_destroy(server.wl_display);
	wlr_backend_finish(&backend);
	struct shale_config_entry *entry, *tmp;
	wl_list_for_each_safe(entry, tmp, &server.config.entries, link) {
		wl_list_remove(&entry->link);
		free(entry);
	}
	puts("input: live layout/repeat, numlock on hotplug, invalid-setting rollback, keyboard "
	     "fallback and capability hot-removal PASS; libinput hardware "
	     "settings untested");
	return 0;
}
