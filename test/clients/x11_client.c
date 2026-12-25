// SPDX-License-Identifier: BSD-2-Clause
/* The X11 client of the tests. client_loop.h describes how a test talks to it.
 *
 * - open NAME [KIND...] [child PARENT]: a window with this class; fixed: of one size, so it floats;
 * menu: override-redirect; still: a menu that asks for no keyboard, as in Wine; utility: a menu of
 * that type; bare: without a border (Motif); fullscreen, maximized: it opens so; child: a dialog of
 * the window PARENT (WM_TRANSIENT_FOR); answers: it says that it answers a ping (_NET_WM_PING), and
 * does. Says mapped NAME.
 * - box NAME X Y WIDTH HEIGHT: asks for this place and size.
 * - color NAME RRGGBB
 * - maximize NAME: asks for it.
 * - id NAME: says id NAME ID, for xprop and xdotool.
 * - stack: says stack NAME X Y WIDTH HEIGHT for each mapped window of this client, the lowest
 * first.
 * - unmap NAME: takes the window off the monitor; open shows it again.
 * - close NAME: destroys it, as an answer to WM_DELETE_WINDOW too. Says closed NAME.
 * - activate NAME: asks for the focus.
 * - grab NAME, ungrab NAME: this window gets the keyboard and the pointer of all of X11.
 * - turn NAME [raw]: as a game with the view: it hides the pointer, grabs it and puts it in the
 * middle, so Xwayland locks it. Each new place is then a turn: turn NAME X Y. raw: it reads the raw
 * motion instead: raw DX DY. ungrab ends it.
 *
 * With listen, each event: press|release NAME X Y [MODIFIERS], wheel NAME 4|5|6|7 for a step up,
 * down, left or right, focus|unfocus NAME, key NAME CODE STATE; with listen order also above NAME
 * BELOW, when a window goes on top of another. X11 tells the window manager later: after ok the
 * test waits until shale has the window. */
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
static xcb_atom_t protocols, delete_window, active_window, ping;
static bool listening, says_order, raw;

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

static void set_property(const struct window *w, xcb_atom_t property, xcb_atom_t type,
			 uint32_t count, const uint32_t *values) {
	xcb_change_property(connection, XCB_PROP_MODE_REPLACE, w->id, property, type, 32, count,
			    values);
}

/* What the window is before it is mapped. False: no such kind, or no such parent. */
static bool window_kind(struct window *w, const char *kind, const struct window *parent) {
	if (strcmp(kind, "child") == 0) {
		if (parent != NULL) {
			set_property(w, XCB_ATOM_WM_TRANSIENT_FOR, XCB_ATOM_WINDOW, 1, &parent->id);
		}
		return parent != NULL;
	}
	uint32_t size[4] = {200, 150, 200, 150}; /* the least, the most */
	if (strcmp(kind, "fixed") == 0 ||
	    sscanf(kind, "size=%u,%u,%u,%u", &size[0], &size[1], &size[2], &size[3]) == 4) {
		const uint32_t flags = (size[0] != 0 ? 1u << 4 : 0) | (size[2] != 0 ? 1u << 5 : 0);
		const uint32_t hints[18] = {flags, 0, 0, 0, 0, size[0], size[1], size[2], size[3]};
		set_property(w, XCB_ATOM_WM_NORMAL_HINTS, XCB_ATOM_WM_SIZE_HINTS, 18, hints);
		return true;
	}
	if (strcmp(kind, "answers") == 0) {
		set_property(w, protocols, XCB_ATOM_ATOM, 2, (xcb_atom_t[]){delete_window, ping});
		return true;
	}
	if (strcmp(kind, "bare") == 0) {
		const uint32_t hints[5] = {2};
		set_property(w, atom("_MOTIF_WM_HINTS"), atom("_MOTIF_WM_HINTS"), 5, hints);
		return true;
	}
	if (strcmp(kind, "fullscreen") == 0 || strcmp(kind, "maximized") == 0) {
		const xcb_atom_t state = atom(kind[0] == 'f' ? "_NET_WM_STATE_FULLSCREEN"
							     : "_NET_WM_STATE_MAXIMIZED_HORZ");
		set_property(w, atom("_NET_WM_STATE"), XCB_ATOM_ATOM, 1, &state);
		return true;
	}
	if (strcmp(kind, "urgent") == 0) {
		const uint32_t hints[9] = {1u << 8};
		set_property(w, XCB_ATOM_WM_HINTS, XCB_ATOM_WM_HINTS, 9, hints);
		return true;
	}
	if (strcmp(kind, "still") == 0) {
		const uint32_t hints[9] = {1}; /* the input hint is there, and says no */
		set_property(w, XCB_ATOM_WM_HINTS, XCB_ATOM_WM_HINTS, 9, hints);
	} else if (strcmp(kind, "utility") == 0) {
		const xcb_atom_t type = atom("_NET_WM_WINDOW_TYPE_UTILITY");
		set_property(w, atom("_NET_WM_WINDOW_TYPE"), XCB_ATOM_ATOM, 1, &type);
	} else if (strcmp(kind, "menu") != 0) {
		return false;
	}
	xcb_change_window_attributes(connection, w->id, XCB_CW_OVERRIDE_REDIRECT, (uint32_t[]){1});
	return true;
}

static struct window *window_create(const char *name) {
	struct window *w = calloc(1, sizeof(*w));
	if (w == NULL) {
		fail("out of memory");
	}
	snprintf(w->name, sizeof(w->name), "%s", name);
	w->id = xcb_generate_id(connection);
	w->next = windows;
	windows = w;
	const uint32_t values[] = {
	    monitor->white_pixel,
	    XCB_EVENT_MASK_STRUCTURE_NOTIFY |
		(listening ? XCB_EVENT_MASK_BUTTON_PRESS | XCB_EVENT_MASK_BUTTON_RELEASE |
				 XCB_EVENT_MASK_KEY_PRESS | XCB_EVENT_MASK_KEY_RELEASE |
				 XCB_EVENT_MASK_FOCUS_CHANGE
			   : 0)};
	xcb_create_window(connection, XCB_COPY_FROM_PARENT, w->id, monitor->root, 40, 50, 200, 150,
			  0, XCB_WINDOW_CLASS_INPUT_OUTPUT, monitor->root_visual,
			  XCB_CW_BACK_PIXEL | XCB_CW_EVENT_MASK, values);
	/* WM_CLASS is the instance and the class, each with its end. */
	char class[2 * sizeof(w->name)];
	size_t length = strlen(w->name) + 1;
	memcpy(class, w->name, length);
	memcpy(class + length, w->name, length);
	xcb_change_property(connection, XCB_PROP_MODE_REPLACE, w->id, XCB_ATOM_WM_CLASS,
			    XCB_ATOM_STRING, 8, (uint32_t)(2 * length), class);
	set_property(w, protocols, XCB_ATOM_ATOM, 1, &delete_window);
	return w;
}

/* A message to the window manager about this window. */
static void ask_manager(const struct window *w, xcb_atom_t type, const uint32_t *data) {
	xcb_client_message_event_t event = {
	    .response_type = XCB_CLIENT_MESSAGE, .format = 32, .window = w->id, .type = type};
	memcpy(event.data.data32, data, sizeof(event.data.data32));
	xcb_send_event(connection, 0, monitor->root,
		       XCB_EVENT_MASK_SUBSTRUCTURE_NOTIFY | XCB_EVENT_MASK_SUBSTRUCTURE_REDIRECT,
		       (const char *)&event);
}

static void say_stack(void) {
	xcb_query_tree_reply_t *tree =
	    xcb_query_tree_reply(connection, xcb_query_tree(connection, monitor->root), NULL);
	const xcb_window_t *there = tree != NULL ? xcb_query_tree_children(tree) : NULL;
	for (int i = 0; tree != NULL && i < xcb_query_tree_children_length(tree); i++) {
		const struct window *w = *find_window(NULL, there[i]);
		if (w == NULL) {
			continue;
		}
		xcb_get_window_attributes_reply_t *state = xcb_get_window_attributes_reply(
		    connection, xcb_get_window_attributes(connection, w->id), NULL);
		xcb_get_geometry_reply_t *box =
		    xcb_get_geometry_reply(connection, xcb_get_geometry(connection, w->id), NULL);
		if (state != NULL && box != NULL && state->map_state == XCB_MAP_STATE_VIEWABLE) {
			say("stack %s %d %d %u %u", w->name, box->x, box->y, box->width,
			    box->height);
		}
		free(state);
		free(box);
	}
	free(tree);
}

static bool run_command(int argc, char **argv) {
	if (argc < 2) {
		if (strcmp(argv[0], "stack") == 0) {
			say_stack();
		}
		listening = listening || strcmp(argv[0], "listen") == 0;
		return listening || strcmp(argv[0], "sync") == 0 || strcmp(argv[0], "stack") == 0;
	}
	if (strcmp(argv[0], "listen") == 0) {
		listening = says_order = true;
		return strcmp(argv[1], "order") == 0;
	}
	if (strcmp(argv[0], "open") == 0) {
		if (*find_window(argv[1], 0) == NULL) {
			struct window *w = window_create(argv[1]);
			for (int i = 2; i < argc; i++) {
				bool child = strcmp(argv[i], "child") == 0;
				if (!window_kind(w, argv[i],
						 i + 1 < argc ? *find_window(argv[i + 1], 0)
							      : NULL)) {
					return false;
				}
				i += child;
			}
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
		ask_manager(*w, active_window, (const uint32_t[5]){1});
	} else if (strcmp(argv[0], "maximize") == 0) {
		ask_manager(*w, atom("_NET_WM_STATE"),
			    (const uint32_t[5]){1, atom("_NET_WM_STATE_MAXIMIZED_HORZ"),
						atom("_NET_WM_STATE_MAXIMIZED_VERT"), 1});
	} else if (strcmp(argv[0], "minimize") == 0) {
		ask_manager(*w, atom("WM_CHANGE_STATE"), (const uint32_t[5]){3});
	} else if (strcmp(argv[0], "drag") == 0 &&
		   argc > 2) { /* 8: a move, 4: the lower right corner */
		ask_manager(*w, atom("_NET_WM_MOVERESIZE"),
			    (const uint32_t[5]){0, 0, (uint32_t)atoi(argv[2]), 1, 1});
	} else if (strcmp(argv[0], "id") == 0) {
		say("id %s %u", (*w)->name, (*w)->id);
	} else if (strcmp(argv[0], "color") == 0 && argc > 2) {
		const uint32_t color = (uint32_t)strtoul(argv[2], NULL, 16);
		xcb_change_window_attributes(connection, (*w)->id, XCB_CW_BACK_PIXEL, &color);
		xcb_clear_area(connection, 0, (*w)->id, 0, 0, 0, 0);
	} else if (strcmp(argv[0], "box") == 0 && argc > 5) {
		const uint32_t box[] = {(uint32_t)atoi(argv[2]), (uint32_t)atoi(argv[3]),
					(uint32_t)atoi(argv[4]), (uint32_t)atoi(argv[5])};
		xcb_configure_window(connection, (*w)->id,
				     XCB_CONFIG_WINDOW_X | XCB_CONFIG_WINDOW_Y |
					 XCB_CONFIG_WINDOW_WIDTH | XCB_CONFIG_WINDOW_HEIGHT,
				     box);
	} else if (strcmp(argv[0], "least") == 0 && argc > 3) { /* its smallest size */
		const uint32_t hints[18] = {
		    1u << 4, 0, 0, 0, 0, (uint32_t)atoi(argv[2]), (uint32_t)atoi(argv[3])};
		set_property(*w, XCB_ATOM_WM_NORMAL_HINTS, XCB_ATOM_WM_SIZE_HINTS, 18, hints);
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
	} else if (e->detail >= 4 && e->detail <= 7) {
		if (type == XCB_BUTTON_PRESS) {
			say("wheel %s %u", w->name, e->detail);
		}
	} else if ((e->state & 0xff) != 0) {
		say("%s %s %d %d %d", names[type], w->name, e->event_x, e->event_y,
		    e->state & 0xff);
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
			} else if (*w != NULL && message->data.data32[0] == ping) {
				message->window = monitor->root;
				xcb_send_event(connection, 0, monitor->root,
					       XCB_EVENT_MASK_SUBSTRUCTURE_NOTIFY |
						   XCB_EVENT_MASK_SUBSTRUCTURE_REDIRECT,
					       (const char *)message);
			}
		} else if (type == XCB_CONFIGURE_NOTIFY && says_order) {
			xcb_configure_notify_event_t *configure = (void *)event;
			struct window *w = *find_window(NULL, configure->window);
			struct window *below = *find_window(NULL, configure->above_sibling);
			if (w != NULL && below != NULL) {
				say("above %s %s", w->name, below->name);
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
	ping = atom("_NET_WM_PING");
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
