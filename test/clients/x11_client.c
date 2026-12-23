// SPDX-License-Identifier: BSD-2-Clause
/* The X11 client of the tests. client_loop.h describes how a test talks to it.
 *   open NAME [fixed]   a window with this class; fixed: of one size, so it floats    -> mapped
 * NAME unmap NAME          takes the window off the screen; open shows it again close NAME destroys
 * it, as an answer to WM_DELETE_WINDOW too              -> closed NAME X11 tells the window manager
 * later: after ok the test waits until shale has the window. */
#include <stdlib.h>
#include <string.h>
#include <xcb/xcb.h>

#include "client_loop.h"

struct window {
	struct window *next;
	xcb_window_t id;
	char name[64];
};

static xcb_connection_t *connection;
static xcb_screen_t *screen;
static struct window *windows;
static xcb_atom_t protocols, delete_window;

static xcb_atom_t atom(const char *name) {
	xcb_intern_atom_reply_t *reply = xcb_intern_atom_reply(
	    connection, xcb_intern_atom(connection, 0, (uint16_t)strlen(name), name), NULL);
	if (reply == NULL) {
		fail("no atom %s", name);
	}
	xcb_atom_t value = reply->atom;
	free(reply);
	return value;
}

static struct window **find_window(const char *name, xcb_window_t id) {
	struct window **w = &windows;
	while (*w != NULL && (name != NULL ? strcmp((*w)->name, name) != 0 : (*w)->id != id)) {
		w = &(*w)->next;
	}
	return w;
}

static void window_destroy(struct window **at) {
	struct window *w = *at;
	xcb_destroy_window(connection, w->id);
	say("closed %s", w->name);
	*at = w->next;
	free(w);
}

static void window_create(const char *name, bool fixed) {
	struct window *w = calloc(1, sizeof(*w));
	if (w == NULL) {
		fail("out of memory");
	}
	strncpy(w->name, name, sizeof(w->name) - 1);
	w->id = xcb_generate_id(connection);
	w->next = windows;
	windows = w;
	const uint32_t values[] = {screen->white_pixel, XCB_EVENT_MASK_STRUCTURE_NOTIFY};
	xcb_create_window(connection, XCB_COPY_FROM_PARENT, w->id, screen->root, 40, 50, 200, 150,
			  0, XCB_WINDOW_CLASS_INPUT_OUTPUT, screen->root_visual,
			  XCB_CW_BACK_PIXEL | XCB_CW_EVENT_MASK, values);
	/* WM_CLASS is the instance and the class, each with its end. */
	char class[2 * sizeof(w->name)];
	size_t length = strlen(w->name) + 1;
	memcpy(class, w->name, length);
	memcpy(class + length, w->name, length);
	xcb_change_property(connection, XCB_PROP_MODE_REPLACE, w->id, XCB_ATOM_WM_CLASS,
			    XCB_ATOM_STRING, 8, (uint32_t)(2 * length), class);
	xcb_change_property(connection, XCB_PROP_MODE_REPLACE, w->id, protocols, XCB_ATOM_ATOM, 32,
			    1, &delete_window);
	if (fixed) {
		uint32_t hints[18] = {[0] = 1u << 4 | 1u << 5, /* minimum and maximum size */
				      [5] = 200,
				      [6] = 150,
				      [7] = 200,
				      [8] = 150};
		xcb_change_property(connection, XCB_PROP_MODE_REPLACE, w->id,
				    XCB_ATOM_WM_NORMAL_HINTS, XCB_ATOM_WM_SIZE_HINTS, 32, 18,
				    hints);
	}
}

static bool run_command(int argc, char **argv) {
	if (argc < 2) {
		return strcmp(argv[0], "sync") == 0;
	}
	if (strcmp(argv[0], "open") == 0) {
		if (*find_window(argv[1], 0) == NULL) {
			window_create(argv[1], argc > 2);
		}
		xcb_map_window(connection, (*find_window(argv[1], 0))->id);
		return true;
	}
	struct window **w = find_window(argv[1], 0);
	if (*w == NULL) {
		return false;
	}
	if (strcmp(argv[0], "unmap") == 0) {
		xcb_unmap_window(connection, (*w)->id);
	} else if (strcmp(argv[0], "close") == 0) {
		window_destroy(w);
	} else {
		return false;
	}
	return true;
}

static void prepare(void) {
	xcb_generic_event_t *event;
	while ((event = xcb_poll_for_event(connection)) != NULL) {
		int type = event->response_type & 0x7f;
		if (type == 0) {
			fail("X11 error %u", ((xcb_generic_error_t *)event)->error_code);
		}
		if (type == XCB_MAP_NOTIFY) {
			struct window *w =
			    *find_window(NULL, ((xcb_map_notify_event_t *)event)->window);
			if (w != NULL) {
				say("mapped %s", w->name);
			}
		} else if (type == XCB_CLIENT_MESSAGE) {
			xcb_client_message_event_t *message = (void *)event;
			struct window **w = find_window(NULL, message->window);
			if (*w != NULL && message->data.data32[0] == delete_window) {
				window_destroy(w);
			}
		}
		free(event);
	}
	if (xcb_connection_has_error(connection)) {
		fail("X11 connection lost");
	}
	xcb_flush(connection);
}

static void receive(void) {} /* prepare reads the events */

static void roundtrip(void) {
	free(xcb_get_input_focus_reply(connection, xcb_get_input_focus(connection), NULL));
	prepare();
}

int main(void) {
	connection = xcb_connect(NULL, NULL);
	if (xcb_connection_has_error(connection)) {
		fail("no X11 display");
	}
	screen = xcb_setup_roots_iterator(xcb_get_setup(connection)).data;
	protocols = atom("WM_PROTOCOLS");
	delete_window = atom("WM_DELETE_WINDOW");
	say("ok");
	client_loop_run(&(struct client_loop){.fd = xcb_get_file_descriptor(connection),
					      .prepare = prepare,
					      .receive = receive,
					      .command = run_command,
					      .roundtrip = roundtrip});
	xcb_disconnect(connection);
	return 0;
}
