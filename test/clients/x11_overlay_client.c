// SPDX-License-Identifier: BSD-2-Clause
#define _GNU_SOURCE
#include <assert.h>
#include <stdbool.h>
#include <poll.h>
#include <stdio.h>
#include <stdlib.h>
#include <unistd.h>
#include <xcb/xcb.h>
int main(void) {
	int monitor_number;
	xcb_connection_t *c = xcb_connect(NULL, &monitor_number);
	assert(!xcb_connection_has_error(c));
	xcb_screen_t *s = xcb_setup_roots_iterator(xcb_get_setup(c)).data;
	bool menu_mode = getenv("SHALE_OVERLAY_MENU") != NULL;
	xcb_window_t parent = XCB_WINDOW_NONE;
	if (menu_mode) {
		parent = xcb_generate_id(c);
		uint32_t blue = 0x0000ff;
		xcb_create_window(c, s->root_depth, parent, s->root, 0, 0, 800, 600, 0,
				  XCB_WINDOW_CLASS_INPUT_OUTPUT, s->root_visual, XCB_CW_BACK_PIXEL,
				  &blue);
		const char owner[] = "MenuOwner\0MenuOwner";
		xcb_change_property(c, XCB_PROP_MODE_REPLACE, parent, XCB_ATOM_WM_CLASS,
				    XCB_ATOM_STRING, 8, sizeof(owner), owner);
		uint32_t keys = XCB_EVENT_MASK_KEY_PRESS;
		xcb_change_window_attributes(c, parent, XCB_CW_EVENT_MASK, &keys);
		xcb_map_window(c, parent);
		xcb_flush(c);
		usleep(300000);
	}
	xcb_window_t w = xcb_generate_id(c);
	uint32_t values[] = {0x00ff00, 1,
			     XCB_EVENT_MASK_BUTTON_PRESS | XCB_EVENT_MASK_BUTTON_RELEASE |
				 XCB_EVENT_MASK_POINTER_MOTION | XCB_EVENT_MASK_KEY_PRESS};
	xcb_create_window(c, s->root_depth, w, s->root, 1200, 50, 320, 240, 0,
			  XCB_WINDOW_CLASS_INPUT_OUTPUT, s->root_visual,
			  XCB_CW_BACK_PIXEL | XCB_CW_OVERRIDE_REDIRECT | XCB_CW_EVENT_MASK, values);
	const char name[] = "OverlayProbe\0OverlayProbe";
	xcb_change_property(c, XCB_PROP_MODE_REPLACE, w, XCB_ATOM_WM_CLASS, XCB_ATOM_STRING, 8,
			    sizeof(name), name);
	if (menu_mode) {
		/* Wine menus omit a useful type but explicitly forbid
		 * activation. */
		uint32_t hints[9] = {1, 0};
		xcb_change_property(c, XCB_PROP_MODE_REPLACE, w, XCB_ATOM_WM_HINTS,
				    XCB_ATOM_WM_HINTS, 32, 9, hints);
		xcb_change_property(c, XCB_PROP_MODE_REPLACE, w, XCB_ATOM_WM_TRANSIENT_FOR,
				    XCB_ATOM_WINDOW, 32, 1, &parent);
	} else {
		xcb_intern_atom_reply_t *type = xcb_intern_atom_reply(
		    c,
		    xcb_intern_atom(c, 0, sizeof("_NET_WM_WINDOW_TYPE") - 1, "_NET_WM_WINDOW_TYPE"),
		    NULL);
		xcb_intern_atom_reply_t *utility = xcb_intern_atom_reply(
		    c,
		    xcb_intern_atom(c, 0, sizeof("_NET_WM_WINDOW_TYPE_UTILITY") - 1,
				    "_NET_WM_WINDOW_TYPE_UTILITY"),
		    NULL);
		assert(type && utility);
		xcb_change_property(c, XCB_PROP_MODE_REPLACE, w, type->atom, XCB_ATOM_ATOM, 32, 1,
				    &utility->atom);
		free(type);
		free(utility);
	}
	/* The test counts the pixels under the pointer: an empty cursor keeps them all visible. */
	xcb_pixmap_t empty = xcb_generate_id(c);
	xcb_gcontext_t gc = xcb_generate_id(c);
	xcb_cursor_t cursor = xcb_generate_id(c);
	xcb_create_pixmap(c, 1, empty, w, 1, 1);
	xcb_create_gc(c, gc, empty, 0, NULL); /* the default foreground is 0 */
	xcb_poly_fill_rectangle(c, empty, gc, 1, &(xcb_rectangle_t){0, 0, 1, 1});
	xcb_create_cursor(c, cursor, empty, empty, 0, 0, 0, 0, 0, 0, 0, 0);
	xcb_change_window_attributes(c, w, XCB_CW_CURSOR, &cursor);
	xcb_map_window(c, w);
	xcb_flush(c);
	puts("ready");
	fflush(stdout);
	unsigned presses = 0, motions = 0, remaps = 0;
	bool down = false;
	for (;;) {
		struct pollfd p = {.fd = xcb_get_file_descriptor(c), .events = POLLIN};
		assert(poll(&p, 1, 10000) > 0);
		xcb_generic_event_t *e;
		while ((e = xcb_poll_for_event(c))) {
			unsigned event_type = e->response_type & 127;
			if (event_type == XCB_KEY_PRESS) {
				xcb_key_press_event_t *key = (void *)e;
				assert(key->event == (menu_mode ? parent : w));
				if (key->detail == 65) { /* Space: same XID,
							    fresh wl_surface. */
					xcb_unmap_window(c, w);
					xcb_flush(c);
					usleep(100000);
					xcb_map_window(c, w);
					xcb_flush(c);
					printf("remapped %u\n", ++remaps);
				}
				puts("keyboard verified");
				fflush(stdout);
			}
			if (event_type == XCB_BUTTON_PRESS) {
				xcb_button_press_event_t *b = (void *)e;
				assert(b->event_x == 30 && b->event_y == 30);
				down = true;
				presses++;
			}
			if (event_type == XCB_MOTION_NOTIFY && down) {
				motions++;
			}
			if (event_type == XCB_BUTTON_RELEASE) {
				xcb_button_release_event_t *b = (void *)e;
				assert(presses == 1 && motions > 0 && b->event_x == 130 &&
				       b->event_y == 110);
				puts("drag verified");
				fflush(stdout);
				down = false;
			}
			free(e);
		}
	}
}
