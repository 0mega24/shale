// SPDX-License-Identifier: BSD-2-Clause
/* The X11 client of the tests. client_loop.h describes how a test talks to it.
 *
 * - open NAME [fixed|menu]: a window with this class; fixed: of one size, so it floats; menu:
 * override-redirect. Says mapped NAME.
 * - open NAME child PARENT: a dialog of the window PARENT (WM_TRANSIENT_FOR).
 * - unmap NAME: takes the window off the monitor; open shows it again.
 * - close NAME: destroys it, as an answer to WM_DELETE_WINDOW too. Says closed NAME.
 * - activate NAME: asks for the focus.
 * - grab NAME, ungrab NAME: this window gets the keyboard and the pointer of all of X11.
 * - turn NAME [raw]: as a game with the view: it hides the pointer, grabs it and puts it in the
 * middle, so Xwayland locks it. Each new place is then a turn: turn NAME X Y. raw: it reads the raw
 * motion instead: raw DX DY. ungrab ends it.
 *
 * With listen, each event: press|release NAME X Y, focus|unfocus NAME, key NAME
 * CODE STATE. X11 tells the window manager later: after ok the test waits until shale has the
 * window. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <xcb/xcb.h>
#include <xcb/xinput.h>

#include "client_loop.h"

struct window {
	struct window *next;
	xcb_window_t id;
	char name[64];
};

static xcb_connection_t *connection, *second;
static xcb_screen_t *monitor;
static struct window *windows;
static xcb_atom_t protocols, delete_window, active_window;
static bool listening, raw;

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

static void window_create(const char *name, const xcb_window_t *parent, const char *kind) {
	struct window *w = calloc(1, sizeof(*w));
	if (w == NULL) {
		fail("out of memory");
	}
	snprintf(w->name, sizeof(w->name), "%s", name);
	w->id = xcb_generate_id(connection);
	w->next = windows;
	windows = w;
	const uint32_t values[] = {
	    monitor->white_pixel, kind[0] == 'm',
	    XCB_EVENT_MASK_STRUCTURE_NOTIFY |
		(listening ? XCB_EVENT_MASK_BUTTON_PRESS | XCB_EVENT_MASK_BUTTON_RELEASE |
				 XCB_EVENT_MASK_KEY_PRESS | XCB_EVENT_MASK_KEY_RELEASE |
				 XCB_EVENT_MASK_FOCUS_CHANGE
			   : 0)};
	xcb_create_window(connection, XCB_COPY_FROM_PARENT, w->id, monitor->root, 40, 50, 200, 150,
			  0, XCB_WINDOW_CLASS_INPUT_OUTPUT, monitor->root_visual,
			  XCB_CW_BACK_PIXEL | XCB_CW_OVERRIDE_REDIRECT | XCB_CW_EVENT_MASK, values);
	/* WM_CLASS is the instance and the class, each with its end. */
	char class[2 * sizeof(w->name)];
	size_t length = strlen(w->name) + 1;
	memcpy(class, w->name, length);
	memcpy(class + length, w->name, length);
	xcb_change_property(connection, XCB_PROP_MODE_REPLACE, w->id, XCB_ATOM_WM_CLASS,
			    XCB_ATOM_STRING, 8, (uint32_t)(2 * length), class);
	xcb_change_property(connection, XCB_PROP_MODE_REPLACE, w->id, protocols, XCB_ATOM_ATOM, 32,
			    1, &delete_window);
	if (parent != NULL) {
		xcb_change_property(connection, XCB_PROP_MODE_REPLACE, w->id,
				    XCB_ATOM_WM_TRANSIENT_FOR, XCB_ATOM_WINDOW, 32, 1, parent);
	}
	if (kind[0] == 'f') {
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
		listening = listening || strcmp(argv[0], "listen") == 0;
		return listening || strcmp(argv[0], "sync") == 0;
	}
	if (strcmp(argv[0], "open") == 0) {
		if (*find_window(argv[1], 0) == NULL) {
			struct window *parent = argc > 3 ? *find_window(argv[3], 0) : NULL;
			if (argc > 3 && parent == NULL) {
				return false;
			}
			window_create(argv[1], parent != NULL ? &parent->id : NULL,
				      argc > 2 ? argv[2] : "");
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
	} else if (strcmp(argv[0], "activate") == 0) {
		xcb_client_message_event_t event = {.response_type = XCB_CLIENT_MESSAGE,
						    .format = 32,
						    .window = (*w)->id,
						    .type = active_window,
						    .data.data32 = {1}};
		xcb_send_event(connection, 0, monitor->root,
			       XCB_EVENT_MASK_SUBSTRUCTURE_NOTIFY |
				   XCB_EVENT_MASK_SUBSTRUCTURE_REDIRECT,
			       (const char *)&event);
	} else if (strcmp(argv[0], "grab") == 0) {
		xcb_grab_pointer(connection, 1, (*w)->id,
				 XCB_EVENT_MASK_BUTTON_PRESS | XCB_EVENT_MASK_BUTTON_RELEASE,
				 XCB_GRAB_MODE_ASYNC, XCB_GRAB_MODE_ASYNC, XCB_NONE, XCB_NONE,
				 XCB_CURRENT_TIME);
		xcb_grab_keyboard(connection, 1, (*w)->id, XCB_CURRENT_TIME, XCB_GRAB_MODE_ASYNC,
				  XCB_GRAB_MODE_ASYNC);
	} else if (strcmp(argv[0], "turn") == 0) {
		xcb_pixmap_t blank = xcb_generate_id(connection);
		xcb_cursor_t cursor = xcb_generate_id(connection);
		xcb_create_pixmap(connection, 1, blank, monitor->root, 1, 1);
		xcb_gcontext_t gc = xcb_generate_id(connection);
		xcb_create_gc(connection, gc, blank, XCB_GC_FOREGROUND, (uint32_t[]){0});
		xcb_poly_fill_rectangle(connection, blank, gc, 1, &(xcb_rectangle_t){0, 0, 1, 1});
		xcb_create_cursor(connection, cursor, blank, blank, 0, 0, 0, 0, 0, 0, 0, 0);
		xcb_grab_pointer(connection, 1, (*w)->id,
				 XCB_EVENT_MASK_BUTTON_PRESS | XCB_EVENT_MASK_POINTER_MOTION,
				 XCB_GRAB_MODE_ASYNC, XCB_GRAB_MODE_ASYNC, (*w)->id, cursor,
				 XCB_CURRENT_TIME);
		xcb_warp_pointer(connection, XCB_NONE, (*w)->id, 0, 0, 0, 0, 100, 75);
		raw = argc > 2;
		struct {
			xcb_input_event_mask_t head;
			uint32_t mask;
		} events = {{XCB_INPUT_DEVICE_ALL_MASTER, 1},
			    raw ? XCB_INPUT_XI_EVENT_MASK_RAW_MOTION : 0};
		xcb_input_xi_query_version(connection, 2, 0); /* 2.1 says it twice in a grab */
		xcb_input_xi_select_events(connection, monitor->root, 1, &events.head);
	} else if (strcmp(argv[0], "ungrab") == 0) {
		xcb_ungrab_pointer(connection, XCB_CURRENT_TIME);
		xcb_ungrab_keyboard(connection, XCB_CURRENT_TIME);
	} else {
		return false;
	}
	return true;
}

static void say_raw(const xcb_input_raw_motion_event_t *event) {
	double by[2] = {0};
	const xcb_input_fp3232_t *value = xcb_input_raw_button_press_axisvalues_raw(event);
	for (int axis = 0; axis < 2; axis++) {
		if (xcb_input_raw_button_press_valuator_mask(event)[0] & 1u << axis) {
			by[axis] = value->integral + value->frac / 4294967296.0;
			value++;
		}
	}
	if (by[0] != 0 || by[1] != 0) {
		say("raw %g %g", by[0], by[1]);
	}
}

/* The events of the pointer and the keyboard have one shape. */
static void say_input(int type, xcb_generic_event_t *event) {
	static const char *const names[] = {
	    [XCB_BUTTON_PRESS] = "press", [XCB_BUTTON_RELEASE] = "release",
	    [XCB_KEY_PRESS] = "key",	  [XCB_KEY_RELEASE] = "key",
	    [XCB_FOCUS_IN] = "focus",	  [XCB_FOCUS_OUT] = "unfocus",
	    [XCB_MOTION_NOTIFY] = "turn"};
	const size_t count = sizeof(names) / sizeof(names[0]);
	if ((size_t)type >= count || names[type] == NULL) {
		return;
	}
	bool focus = type == XCB_FOCUS_IN || type == XCB_FOCUS_OUT;
	xcb_button_press_event_t *e = (void *)event;
	static int16_t x, y;
	if (type == XCB_MOTION_NOTIFY) {
		if (raw || (e->event_x == x && e->event_y == y)) {
			return; /* no turn: X says the place again when the pointer comes back */
		}
		x = e->event_x;
		y = e->event_y;
	}
	struct window *w =
	    *find_window(NULL, focus ? ((xcb_focus_in_event_t *)event)->event : e->event);
	if (w == NULL) {
		return;
	}
	if (focus) { /* not for a grab; as a game: also when it is only that of the pointer */
		xcb_focus_in_event_t *f = (void *)event;
		if (f->mode != XCB_NOTIFY_MODE_GRAB && f->mode != XCB_NOTIFY_MODE_UNGRAB) {
			say("%s %s", names[type], w->name);
		}
	} else if (type == XCB_KEY_PRESS || type == XCB_KEY_RELEASE) {
		say("key %s %u %d", w->name, e->detail - 8, type == XCB_KEY_PRESS);
	} else {
		say("%s %s %d %d", names[type], w->name, e->event_x, e->event_y);
	}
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
		} else if (type == XCB_GE_GENERIC) {
			say_raw((void *)event);
		} else {
			say_input(type, event);
		}
		free(event);
	}
	if (xcb_connection_has_error(connection)) {
		fail("X11 connection lost");
	}
	xcb_flush(connection);
}

static void receive(void) {} /* prepare reads the events */

static void ask(xcb_connection_t *c) {
	free(xcb_get_input_focus_reply(c, xcb_get_input_focus(c), NULL));
}

/* Xwayland can answer one client many times before it reads and writes its Wayland socket. It does
 * that before it turns to another client, so the second connection waits for it. */
static void roundtrip(void) {
	ask(connection);
	ask(second);
	ask(connection);
	prepare();
}

int main(void) {
	connection = xcb_connect(NULL, NULL);
	second = xcb_connect(NULL, NULL);
	if (xcb_connection_has_error(connection) || xcb_connection_has_error(second)) {
		fail("no X11 display");
	}
	monitor = xcb_setup_roots_iterator(xcb_get_setup(connection)).data;
	protocols = atom("WM_PROTOCOLS");
	delete_window = atom("WM_DELETE_WINDOW");
	active_window = atom("_NET_ACTIVE_WINDOW");
	say("ok");
	client_loop_run(&(struct client_loop){.fd = xcb_get_file_descriptor(connection),
					      .prepare = prepare,
					      .receive = receive,
					      .command = run_command,
					      .roundtrip = roundtrip});
	xcb_disconnect(second);
	xcb_disconnect(connection);
	return 0;
}
