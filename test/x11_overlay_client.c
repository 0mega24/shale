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
	uint32_t values[] = {0x00ff00, 1,
			     XCB_EVENT_MASK_BUTTON_PRESS |
				 XCB_EVENT_MASK_BUTTON_RELEASE |
				 XCB_EVENT_MASK_POINTER_MOTION};
	xcb_create_window(c, s->root_depth, w, s->root, 1200, 50, 320, 240, 0,
			  XCB_WINDOW_CLASS_INPUT_OUTPUT, s->root_visual,
			  XCB_CW_BACK_PIXEL | XCB_CW_OVERRIDE_REDIRECT |
			      XCB_CW_EVENT_MASK,
			  values);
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
			unsigned type = e->response_type & 127;
			if (type == XCB_BUTTON_PRESS) {
				xcb_button_press_event_t *b = (void *)e;
				assert(b->event_x == 30 && b->event_y == 30);
				down = true;
				presses++;
			}
			if (type == XCB_MOTION_NOTIFY && down)
				motions++;
			if (type == XCB_BUTTON_RELEASE) {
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
