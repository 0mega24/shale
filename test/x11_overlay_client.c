#define _GNU_SOURCE
#include <assert.h>
#include <stdbool.h>
#include <poll.h>
#include <stdio.h>
#include <stdlib.h>
#include <unistd.h>
#include <xcb/xcb.h>
int main(void) {
	int screen_number;
	xcb_connection_t *c = xcb_connect(NULL, &screen_number);
	assert(!xcb_connection_has_error(c));
	xcb_screen_t *s = xcb_setup_roots_iterator(xcb_get_setup(c)).data;
	xcb_window_t w = xcb_generate_id(c);
	uint32_t values[] = {
	    0x00ff00, 1,
	    XCB_EVENT_MASK_BUTTON_PRESS | XCB_EVENT_MASK_BUTTON_RELEASE |
		XCB_EVENT_MASK_POINTER_MOTION | XCB_EVENT_MASK_KEY_PRESS};
	xcb_create_window(c, s->root_depth, w, s->root, 1200, 50, 320, 240, 0,
			  XCB_WINDOW_CLASS_INPUT_OUTPUT, s->root_visual,
			  XCB_CW_BACK_PIXEL | XCB_CW_OVERRIDE_REDIRECT |
			      XCB_CW_EVENT_MASK,
			  values);
	const char name[] = "OverlayProbe\0OverlayProbe";
	xcb_change_property(c, XCB_PROP_MODE_REPLACE, w, XCB_ATOM_WM_CLASS,
			    XCB_ATOM_STRING, 8, sizeof(name), name);
	xcb_intern_atom_reply_t *type = xcb_intern_atom_reply(
	    c,
	    xcb_intern_atom(c, 0, sizeof("_NET_WM_WINDOW_TYPE") - 1,
			    "_NET_WM_WINDOW_TYPE"),
	    NULL);
	xcb_intern_atom_reply_t *utility = xcb_intern_atom_reply(
	    c,
	    xcb_intern_atom(c, 0, sizeof("_NET_WM_WINDOW_TYPE_UTILITY") - 1,
			    "_NET_WM_WINDOW_TYPE_UTILITY"),
	    NULL);
	assert(type && utility);
	xcb_change_property(c, XCB_PROP_MODE_REPLACE, w, type->atom,
			    XCB_ATOM_ATOM, 32, 1, &utility->atom);
	free(type);
	free(utility);
	xcb_map_window(c, w);
	xcb_flush(c);
	puts("ready");
	fflush(stdout);
	unsigned presses = 0, motions = 0;
	bool down = false;
	for (;;) {
		struct pollfd p = {.fd = xcb_get_file_descriptor(c),
				   .events = POLLIN};
		assert(poll(&p, 1, 10000) > 0);
		xcb_generic_event_t *e;
		while ((e = xcb_poll_for_event(c))) {
			unsigned event_type = e->response_type & 127;
			if (event_type == XCB_KEY_PRESS) {
				puts("keyboard verified");
				fflush(stdout);
			}
			if (event_type == XCB_BUTTON_PRESS) {
				xcb_button_press_event_t *b = (void *)e;
				assert(b->event_x == 30 && b->event_y == 30);
				down = true;
				presses++;
			}
			if (event_type == XCB_MOTION_NOTIFY && down)
				motions++;
			if (event_type == XCB_BUTTON_RELEASE) {
				xcb_button_release_event_t *b = (void *)e;
				assert(presses == 1 && motions > 0 &&
				       b->event_x == 130 && b->event_y == 110);
				puts("drag verified");
				fflush(stdout);
				down = false;
			}
			free(e);
		}
	}
}
