// SPDX-License-Identifier: BSD-2-Clause
/* Desktop-wide sharp/nonrepeating pixels for capture and selection tests. */
#include <assert.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <unistd.h>
#include <xcb/xcb.h>
static void draw(xcb_connection_t *c, xcb_window_t w, xcb_gcontext_t gc, uint8_t depth) {
	uint32_t pixels[3840 * 32];
	for (unsigned y = 0; y < 720; y += 16) {
		unsigned rows = 720 - y < 16 ? 720 - y : 16;
		for (unsigned j = 0; j < rows; j++) {
			for (unsigned x = 0; x < 3840; x++) {
				unsigned r =
				    (x / 1280) * 70 + ((x / 4 + (y + j) / 4) % 2) * 30 + 20;
				pixels[j * 3840 + x] =
				    (r << 16) | (((y + j) % 256) << 8) | (x % 256);
			}
		}
		xcb_put_image(c, XCB_IMAGE_FORMAT_Z_PIXMAP, w, gc, 3840, rows, 0, (int16_t)y, 0,
			      depth, 3840 * rows * 4, (uint8_t *)pixels);
	}
	xcb_flush(c);
}

int main(int argc, char **argv) {
	int monitor_number;
	xcb_connection_t *c = xcb_connect(NULL, &monitor_number);
	assert(!xcb_connection_has_error(c));
	xcb_screen_t *s = xcb_setup_roots_iterator(xcb_get_setup(c)).data;
	xcb_window_t w = xcb_generate_id(c);
	uint32_t attributes[] = {0x101010,
				 XCB_EVENT_MASK_EXPOSURE | XCB_EVENT_MASK_STRUCTURE_NOTIFY};
	xcb_create_window(c, s->root_depth, w, s->root, 0, 0, 3840, 720, 0,
			  XCB_WINDOW_CLASS_INPUT_OUTPUT, s->root_visual,
			  XCB_CW_BACK_PIXEL | XCB_CW_EVENT_MASK, attributes);
	const char name[] = "DesktopPattern\0DesktopPattern";
	xcb_change_property(c, XCB_PROP_MODE_REPLACE, w, XCB_ATOM_WM_CLASS, XCB_ATOM_STRING, 8,
			    sizeof(name), name);
	xcb_map_window(c, w);
	xcb_flush(c);
	if (argc > 1) {
		while (access(argv[1], F_OK)) {
			usleep(10000);
		}
	} else {
		usleep(1000000);
	}
	uint32_t geometry[] = {0, 0, 3840, 720};
	xcb_gcontext_t gc = xcb_generate_id(c);
	xcb_create_gc(c, gc, w, 0, NULL);
	uint16_t asked =
	    (uint16_t)xcb_configure_window(c, w,
					   XCB_CONFIG_WINDOW_X | XCB_CONFIG_WINDOW_Y |
					       XCB_CONFIG_WINDOW_WIDTH | XCB_CONFIG_WINDOW_HEIGHT,
					   geometry)
		.sequence;
	xcb_flush(c);
	/* The window manager resizes the window when it wants, and that clears it. */
	bool ready = false;
	for (xcb_generic_event_t *e; (e = xcb_wait_for_event(c)) != NULL; free(e)) {
		int type = e->response_type & 0x7f;
		const xcb_configure_notify_event_t *size = (const xcb_configure_notify_event_t *)e;
		if (type == XCB_CONFIGURE_NOTIFY && !ready && size->width == 3840 &&
		    size->height == 720 && (int16_t)(size->sequence - asked) >= 0) {
			draw(c, w, gc, s->root_depth);
			ready = true;
			puts("pattern-ready");
			fflush(stdout);
		} else if (type == XCB_EXPOSE && ready) {
			draw(c, w, gc, s->root_depth);
		}
	}
	xcb_disconnect(c);
	return 0;
}
