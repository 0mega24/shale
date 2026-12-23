// SPDX-License-Identifier: BSD-2-Clause
/* Input only in the isolated display provided by the test harness. */
#define _GNU_SOURCE
#include <assert.h>
#include <fcntl.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>
#include <unistd.h>
#include <wayland-client.h>
#include <xkbcommon/xkbcommon.h>
#include "wlr-virtual-pointer-unstable-v1-client-protocol.h"
#include "virtual-keyboard-unstable-v1-client-protocol.h"
static struct zwlr_virtual_pointer_manager_v1 *pointer_manager;
static struct zwp_virtual_keyboard_manager_v1 *keyboard_manager;
static struct wl_seat *seat;
static void global(void *data, struct wl_registry *r, uint32_t id, const char *name,
		   uint32_t version) {
	(void)data;
	(void)version;
	if (!strcmp(name, "zwlr_virtual_pointer_manager_v1")) {
		pointer_manager =
		    wl_registry_bind(r, id, &zwlr_virtual_pointer_manager_v1_interface, 1);
	} else if (!strcmp(name, "zwp_virtual_keyboard_manager_v1")) {
		keyboard_manager =
		    wl_registry_bind(r, id, &zwp_virtual_keyboard_manager_v1_interface, 1);
	} else if (!strcmp(name, "wl_seat") && !seat) {
		seat = wl_registry_bind(r, id, &wl_seat_interface, 1);
	}
}
static void removed(void *d, struct wl_registry *r, uint32_t id) {
	(void)d;
	(void)r;
	(void)id;
}
static const struct wl_registry_listener listener = {.global = global, .global_remove = removed};
int main(void) {
	struct wl_display *display = wl_display_connect(NULL);
	assert(display);
	struct wl_registry *registry = wl_display_get_registry(display);
	wl_registry_add_listener(registry, &listener, NULL);
	assert(wl_display_roundtrip(display) >= 0 && pointer_manager && keyboard_manager && seat);
	struct zwlr_virtual_pointer_v1 *pointer =
	    zwlr_virtual_pointer_manager_v1_create_virtual_pointer(pointer_manager, seat);
	struct zwp_virtual_keyboard_v1 *keyboard =
	    zwp_virtual_keyboard_manager_v1_create_virtual_keyboard(keyboard_manager, seat);
	struct xkb_context *context = xkb_context_new(XKB_CONTEXT_NO_FLAGS);
	struct xkb_rule_names names = {.layout = "us"};
	struct xkb_keymap *map =
	    xkb_keymap_new_from_names(context, &names, XKB_KEYMAP_COMPILE_NO_FLAGS);
	char *text = xkb_keymap_get_as_string(map, XKB_KEYMAP_FORMAT_TEXT_V1);
	size_t size = strlen(text) + 1;
	int fd = memfd_create("input-driver-keymap", MFD_CLOEXEC);
	assert(fd >= 0 && write(fd, text, size) == (ssize_t)size);
	zwp_virtual_keyboard_v1_keymap(keyboard, WL_KEYBOARD_KEYMAP_FORMAT_XKB_V1, fd, size);
	close(fd);
	free(text);
	xkb_keymap_unref(map);
	xkb_context_unref(context);
	assert(wl_display_roundtrip(display) >= 0);
	puts("ready");
	fflush(stdout);
	char line[128];
	uint32_t time = 1;
	while (fgets(line, sizeof(line), stdin)) {
		unsigned x, y, w, h, key, state, n;
		if (sscanf(line, "move %u %u %u %u", &x, &y, &w, &h) == 4) {
			zwlr_virtual_pointer_v1_motion_absolute(pointer, time++, x, y, w, h);
			zwlr_virtual_pointer_v1_frame(pointer);
		} else if (sscanf(line, "flood %u %u %u %u %u", &n, &x, &y, &w, &h) == 5) {
			for (unsigned i = 0; i < n; i++) {
				zwlr_virtual_pointer_v1_motion_absolute(pointer, time++, x + i % 2,
									y, w, h);
				zwlr_virtual_pointer_v1_frame(pointer);
				if (i % 128 == 0) {
					assert(wl_display_roundtrip(display) >= 0);
				}
			}
		} else if (sscanf(line, "button %u", &state) == 1) {
			zwlr_virtual_pointer_v1_button(pointer, time++, 272, state);
			zwlr_virtual_pointer_v1_frame(pointer);
		} else if (sscanf(line, "key %u %u", &key, &state) == 2) {
			zwp_virtual_keyboard_v1_key(keyboard, time++, key, state);
		} else if (sscanf(line, "modifiers %u", &state) == 1) {
			zwp_virtual_keyboard_v1_modifiers(keyboard, state, 0, 0, 0);
		} else if (!strcmp(line, "quit\n")) {
			break;
		} else {
			return 2;
		}
		assert(wl_display_roundtrip(display) >= 0);
		printf("done %s", line);
		fflush(stdout);
	}
	zwp_virtual_keyboard_v1_destroy(keyboard);
	zwlr_virtual_pointer_v1_destroy(pointer);
	wl_display_roundtrip(display);
	wl_display_disconnect(display);
	return 0;
}
