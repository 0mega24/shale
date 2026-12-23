// SPDX-License-Identifier: BSD-2-Clause
#include <signal.h>
#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <xcb/xcb.h>

static volatile sig_atomic_t running = 1;
static xcb_window_t kept_tool;

static void handle_signal(int signal_number) {
	(void)signal_number;
	running = 0;
}

static void set_string_property(xcb_connection_t *conn, xcb_window_t win, xcb_atom_t atom,
				const char *value) {
	xcb_change_property(conn, XCB_PROP_MODE_REPLACE, win, atom, XCB_ATOM_STRING, 8,
			    strlen(value), value);
}

static xcb_atom_t atom(xcb_connection_t *c, const char *name) {
	xcb_intern_atom_reply_t *r =
	    xcb_intern_atom_reply(c, xcb_intern_atom(c, 0, strlen(name), name), NULL);
	if (!r) {
		exit(2);
	}
	xcb_atom_t value = r->atom;
	free(r);
	return value;
}
struct state_request {
	xcb_window_t root;
	xcb_window_t win;
	xcb_atom_t state;
	bool enable;
};

static void send_state(xcb_connection_t *c, struct state_request req) {
	xcb_window_t root = req.root, win = req.win;
	xcb_atom_t state = req.state;
	bool enable = req.enable;
	xcb_client_message_event_t e = {.response_type = XCB_CLIENT_MESSAGE,
					.format = 32,
					.window = win,
					.type = atom(c, "_NET_WM_STATE")};
	e.data.data32[0] = enable;
	e.data.data32[1] = state;
	if (state == atom(c, "_NET_WM_STATE_MAXIMIZED_HORZ")) {
		e.data.data32[2] = atom(c, "_NET_WM_STATE_MAXIMIZED_VERT");
	}
	e.data.data32[3] = 1;
	xcb_send_event(c, 0, root,
		       XCB_EVENT_MASK_SUBSTRUCTURE_REDIRECT | XCB_EVENT_MASK_SUBSTRUCTURE_NOTIFY,
		       (char *)&e);
	xcb_flush(c);
}

/* Waits until _NET_WM_STATE has the state, or does not have it. */
static bool wait_state(xcb_connection_t *c, struct state_request req) {
	xcb_atom_t type = atom(c, "_NET_WM_STATE");
	for (int i = 0; i < 300; i++) {
		xcb_get_property_reply_t *r = xcb_get_property_reply(
		    c, xcb_get_property(c, 0, req.win, type, XCB_ATOM_ATOM, 0, 64), NULL);
		bool found = false;
		if (r) {
			xcb_atom_t *a = xcb_get_property_value(r);
			for (int j = 0; j < xcb_get_property_value_length(r) / 4; j++) {
				found |= a[j] == req.state;
			}
			free(r);
		}
		if (found == req.enable) {
			return true;
		}
		usleep(10000);
	}
	fprintf(stderr, "state %u enable %d timed out\n", req.state, req.enable);
	return false;
}

static void request_state(xcb_connection_t *c, struct state_request req) {
	send_state(c, req);
	if (!wait_state(c, req)) {
		exit(3);
	}
}

struct geometry {
	int x;
	int y;
	int width;
	int height;
	int border;
};

static bool extents_are(xcb_connection_t *c, xcb_window_t win, struct geometry want) {
	xcb_get_property_reply_t *r = xcb_get_property_reply(
	    c, xcb_get_property(c, 0, win, atom(c, "_NET_FRAME_EXTENTS"), XCB_ATOM_CARDINAL, 0, 4),
	    NULL);
	bool ok = r && xcb_get_property_value_length(r) == 16;
	for (int i = 0; ok && i < 4; i++) {
		ok = ((uint32_t *)xcb_get_property_value(r))[i] == (uint32_t)want.border;
	}
	free(r);
	return ok;
}

/* True when the window has the geometry and frame extents in want. Prints the mismatch when
 * report is set. */
static bool geometry_is(xcb_connection_t *c, xcb_window_t win, struct geometry want, bool report) {
	xcb_get_geometry_reply_t *g = xcb_get_geometry_reply(c, xcb_get_geometry(c, win), NULL);
	bool ok = g && g->x == want.x && g->y == want.y && g->width == want.width &&
		  g->height == want.height && g->border_width == 0;
	if (!ok && report) {
		fprintf(stderr, "client geometry expected %d,%d %dx%d; got %d,%d %dx%d\n", want.x,
			want.y, want.width, want.height, g ? g->x : 0, g ? g->y : 0,
			g ? g->width : 0, g ? g->height : 0);
	}
	free(g);
	if (!ok) {
		return false;
	}
	ok = extents_are(c, win, want);
	if (!ok && report) {
		fprintf(stderr, "frame extents missing or not %d\n", want.border);
	}
	return ok;
}

/* The WM answers at its own pace, so poll (up to 5 s) instead of a fixed sleep (shale-37h). */
static void assert_geometry(xcb_connection_t *c, xcb_window_t win, struct geometry want) {
	for (int i = 0; i < 100; i++) {
		if (geometry_is(c, win, want, false)) {
			return;
		}
		usleep(50000);
	}
	geometry_is(c, win, want, true);
	exit(5);
}

static void set_motif(xcb_connection_t *c, xcb_window_t win, bool border) {
	uint32_t hints[5] = {2, 0, border ? 1 : 0, 0, 0};
	xcb_atom_t a = atom(c, "_MOTIF_WM_HINTS");
	xcb_change_property(c, XCB_PROP_MODE_REPLACE, win, a, a, 32, 5, hints);
	xcb_flush(c);
}

/* Sends a configure the WM must answer, and waits (up to 5 s) for its ConfigureNotify, real or
 * synthetic. A check that the WM refused a change is only valid after this answer. */
static void configure_and_wait(xcb_connection_t *c, xcb_window_t win, uint16_t mask,
			       const uint32_t *values) {
	xcb_generic_event_t *event;
	while ((event = xcb_poll_for_event(c)) != NULL) {
		free(event);
	}
	xcb_configure_window(c, win, mask, values);
	xcb_flush(c);
	for (int i = 0; i < 500; i++) {
		while ((event = xcb_poll_for_event(c)) != NULL) {
			bool answered = (event->response_type & 0x7f) == XCB_CONFIGURE_NOTIFY &&
					((xcb_configure_notify_event_t *)event)->window == win;
			free(event);
			if (answered) {
				return;
			}
		}
		usleep(10000);
	}
	fprintf(stderr, "WM did not answer a configure request\n");
	exit(4);
}

static void check_floating_geometry(xcb_connection_t *c, xcb_screen_t *screen,
				    xcb_window_t parent) {
	xcb_window_t tool = xcb_generate_id(c);
	uint32_t attributes[] = {0x00ff00, XCB_EVENT_MASK_STRUCTURE_NOTIFY};
	xcb_create_window(c, XCB_COPY_FROM_PARENT, tool, screen->root, 80, 90, 196, 116, 0,
			  XCB_WINDOW_CLASS_INPUT_OUTPUT, screen->root_visual,
			  XCB_CW_BACK_PIXEL | XCB_CW_EVENT_MASK, attributes);
	xcb_change_property(c, XCB_PROP_MODE_REPLACE, tool, XCB_ATOM_WM_TRANSIENT_FOR,
			    XCB_ATOM_WINDOW, 32, 1, &parent);
	uint32_t hints[18] = {0};
	hints[0] = (1u << 4) | (1u << 5); /* PMinSize | PMaxSize */
	hints[5] = hints[7] = 200;
	hints[6] = hints[8] = 120;
	xcb_change_property(c, XCB_PROP_MODE_REPLACE, tool, XCB_ATOM_WM_NORMAL_HINTS,
			    XCB_ATOM_WM_SIZE_HINTS, 32, 18, hints);
	xcb_map_window(c, tool);
	xcb_flush(c);
	/* The fixed hints win over the 196x116 the window asked for; poll, the WM answers at its
	 * own pace (shale-37h). */
	bool fixed = false;
	for (int i = 0; i < 100 && !fixed; i++) {
		usleep(50000);
		xcb_get_geometry_reply_t *g =
		    xcb_get_geometry_reply(c, xcb_get_geometry(c, tool), NULL);
		fixed = g && g->width == 200 && g->height == 120;
		free(g);
	}
	if (!fixed) {
		fprintf(stderr, "initial client size did not recover to fixed hints\n");
		exit(8);
	}
	for (int i = 0; i < 4; i++) {
		uint32_t geometry[] = {80, 90, 210, 130};
		configure_and_wait(c, tool,
				   XCB_CONFIG_WINDOW_X | XCB_CONFIG_WINDOW_Y |
				       XCB_CONFIG_WINDOW_WIDTH | XCB_CONFIG_WINDOW_HEIGHT,
				   geometry);
		assert_geometry(c, tool, (struct geometry){80, 90, 200, 120, 2});
	}
	uint32_t move_x = 100;
	xcb_configure_window(c, tool, XCB_CONFIG_WINDOW_X, &move_x);
	xcb_flush(c);
	assert_geometry(c, tool, (struct geometry){100, 90, 200, 120, 2});
	uint32_t height = 130;
	configure_and_wait(c, tool, XCB_CONFIG_WINDOW_HEIGHT, &height);
	assert_geometry(c, tool, (struct geometry){100, 90, 200, 120, 2});
	uint32_t move_y = 110;
	xcb_configure_window(c, tool, XCB_CONFIG_WINDOW_Y, &move_y);
	xcb_flush(c);
	assert_geometry(c, tool, (struct geometry){100, 110, 200, 120, 2});
	set_motif(c, tool, false);
	assert_geometry(c, tool, (struct geometry){100, 110, 200, 120, 0});
	set_motif(c, tool, true);
	assert_geometry(c, tool, (struct geometry){100, 110, 200, 120, 2});
	set_motif(c, tool, false);
	assert_geometry(c, tool, (struct geometry){100, 110, 200, 120, 0});
	uint32_t final[] = {80, 90, 210, 130};
	xcb_configure_window(c, tool,
			     XCB_CONFIG_WINDOW_X | XCB_CONFIG_WINDOW_Y | XCB_CONFIG_WINDOW_WIDTH |
				 XCB_CONFIG_WINDOW_HEIGHT,
			     final);
	xcb_flush(c);
	assert_geometry(c, tool, (struct geometry){80, 90, 200, 120, 0});
	if (getenv("SHALE_KEEP_TOOL")) {
		kept_tool = tool;
		uint32_t mask = XCB_EVENT_MASK_BUTTON_PRESS;
		xcb_change_window_attributes(c, tool, XCB_CW_EVENT_MASK, &mask);
		xcb_flush(c);
		printf("tool-ready %u\n", tool);
		fflush(stdout);
		return;
	}
	xcb_destroy_window(c, tool);
	xcb_flush(c);
	printf("floating client content geometry preserved across four "
	       "requests\n");
}

static bool parse_int(const char *text, int *value) {
	char *end;
	long v = strtol(text, &end, 10);
	*value = (int)v;
	return *text != '\0' && *end == '\0';
}

static bool wait_extents(xcb_connection_t *c, xcb_window_t win, struct geometry want) {
	for (int i = 0; i < 100; i++) {
		if (extents_are(c, win, want)) {
			return true;
		}
		usleep(50000);
	}
	return false;
}

/* An empty cursor, or none: the window then shows the cursor of the root window. */
static void set_cursor(xcb_connection_t *c, xcb_window_t win, bool hidden) {
	xcb_cursor_t cursor = XCB_CURSOR_NONE;
	if (hidden) {
		xcb_pixmap_t empty = xcb_generate_id(c);
		xcb_gcontext_t gc = xcb_generate_id(c);
		xcb_rectangle_t pixel = {0, 0, 1, 1};
		cursor = xcb_generate_id(c);
		xcb_create_pixmap(c, 1, empty, win, 1, 1);
		xcb_create_gc(c, gc, empty, 0, NULL); /* the default foreground is 0 */
		xcb_poly_fill_rectangle(c, empty, gc, 1, &pixel);
		xcb_create_cursor(c, cursor, empty, empty, 0, 0, 0, 0, 0, 0, 0, 0);
	}
	xcb_change_window_attributes(c, win, XCB_CW_CURSOR, &cursor);
}

/* Owns the clipboard until one client has read text (up to 10 s). The NUL goes along, as in
 * desktop_protocol_client. */
static bool copy_text(xcb_connection_t *c, xcb_window_t win, const char *text) {
	xcb_atom_t targets = atom(c, "TARGETS"), text_type = atom(c, "TEXT");
	xcb_set_selection_owner(c, win, atom(c, "CLIPBOARD"), XCB_CURRENT_TIME);
	xcb_flush(c);
	bool sent = false;
	for (int i = 0; i < 1000 && !sent; i++) {
		xcb_generic_event_t *event = xcb_poll_for_event(c);
		if (event == NULL) {
			usleep(10000);
			continue;
		}
		if ((event->response_type & 0x7f) == XCB_SELECTION_REQUEST) {
			xcb_selection_request_event_t *r = (void *)event;
			xcb_selection_notify_event_t reply = {.response_type = XCB_SELECTION_NOTIFY,
							      .time = r->time,
							      .requestor = r->requestor,
							      .selection = r->selection,
							      .target = r->target,
							      .property = r->property};
			sent = r->target == text_type;
			if (sent) {
				xcb_change_property(c, XCB_PROP_MODE_REPLACE, r->requestor,
						    r->property, text_type, 8, strlen(text) + 1,
						    text);
			} else if (r->target == targets) {
				xcb_change_property(c, XCB_PROP_MODE_REPLACE, r->requestor,
						    r->property, XCB_ATOM_ATOM, 32, 1, &text_type);
			} else {
				reply.property = XCB_ATOM_NONE;
			}
			xcb_send_event(c, 0, r->requestor, 0, (char *)&reply);
			xcb_flush(c);
		}
		free(event);
	}
	return sent;
}

/* Asks for the clipboard until it holds text (up to 5 s): the WM takes it over at its own pace. */
static bool paste_text(xcb_connection_t *c, xcb_window_t win, const char *text) {
	xcb_atom_t text_type = atom(c, "TEXT");
	for (int i = 0; i < 100; i++) {
		xcb_convert_selection(c, win, atom(c, "CLIPBOARD"), text_type, text_type,
				      XCB_CURRENT_TIME);
		xcb_flush(c);
		usleep(50000);
		xcb_get_property_reply_t *r = xcb_get_property_reply(
		    c, xcb_get_property(c, 1, win, text_type, XCB_ATOM_ANY, 0, 64), NULL);
		int size = (int)strlen(text) + 1;
		bool same = r && xcb_get_property_value_length(r) == size &&
			    memcmp(xcb_get_property_value(r), text, size) == 0;
		free(r);
		if (same) {
			return true;
		}
	}
	return false;
}

/* Prints each mapped window, bottom to top, as the X server has it: id and geometry. */
static bool print_stack(xcb_connection_t *c, xcb_window_t root) {
	xcb_query_tree_reply_t *tree = xcb_query_tree_reply(c, xcb_query_tree(c, root), NULL);
	if (tree == NULL) {
		return false;
	}
	xcb_window_t *windows = xcb_query_tree_children(tree);
	for (int i = 0; i < xcb_query_tree_children_length(tree); i++) {
		xcb_get_window_attributes_reply_t *state = xcb_get_window_attributes_reply(
		    c, xcb_get_window_attributes(c, windows[i]), NULL);
		xcb_get_geometry_reply_t *box =
		    xcb_get_geometry_reply(c, xcb_get_geometry(c, windows[i]), NULL);
		if (state != NULL && box != NULL && state->map_state == XCB_MAP_STATE_VIEWABLE) {
			printf("stack %u %d %d %u %u\n", windows[i], box->x, box->y, box->width,
			       box->height);
		}
		free(state);
		free(box);
	}
	free(tree);
	return true;
}

/* Waits for a press in the window and prints its place and the modifiers. */
static bool wait_press(xcb_connection_t *c, xcb_window_t win) {
	xcb_flush(c);
	xcb_generic_event_t *event;
	while ((event = xcb_wait_for_event(c)) != NULL) {
		xcb_button_press_event_t *press = (void *)event;
		bool found =
		    (event->response_type & 127) == XCB_BUTTON_PRESS && press->event == win;
		if (found) {
			printf("press %d %d %x\n", press->event_x, press->event_y, press->state);
			fflush(stdout);
		}
		free(event);
		if (found) {
			return true;
		}
	}
	return false;
}

/* After a round trip, an X error is in the event queue. Drops all events that came until then. */
static bool requests_worked(xcb_connection_t *c) {
	free(xcb_get_input_focus_reply(c, xcb_get_input_focus(c), NULL));
	bool worked = !xcb_connection_has_error(c);
	xcb_generic_event_t *event;
	while ((event = xcb_poll_for_event(c)) != NULL) {
		worked &= event->response_type != 0;
		free(event);
	}
	return worked;
}

/* Runs steps on one new window, so an X11 scenario needs no client of its own. */
static int run_steps(xcb_connection_t *c, xcb_screen_t *screen, int argc, char **argv) {
	xcb_window_t win = xcb_generate_id(c);
	uint32_t background = screen->black_pixel;
	xcb_create_window(c, XCB_COPY_FROM_PARENT, win, screen->root, 40, 50, 200, 120, 0,
			  XCB_WINDOW_CLASS_INPUT_OUTPUT, screen->root_visual, XCB_CW_BACK_PIXEL,
			  &background);
	const char wm_class[] = "XStep\0XStep";
	xcb_change_property(c, XCB_PROP_MODE_REPLACE, win, XCB_ATOM_WM_CLASS, XCB_ATOM_STRING, 8,
			    sizeof(wm_class), wm_class);
	for (int i = 0; i < argc; i++) {
		const char *step = argv[i];
		const char *a = i + 1 < argc ? argv[i + 1] : "";
		const char *b = i + 2 < argc ? argv[i + 2] : "";
		int x = 0, y = 0;
		bool ok = true;
		if (strcmp(step, "map") == 0) {
			xcb_map_window(c, win);
		} else if (strcmp(step, "name") == 0) {
			i++;
			set_string_property(c, win, XCB_ATOM_WM_NAME, a);
			printf("window %u\n", win);
		} else if (strcmp(step, "maximize") == 0) {
			send_state(c, (struct state_request){
					  screen->root, win,
					  atom(c, "_NET_WM_STATE_MAXIMIZED_HORZ"), true});
		} else if (strcmp(step, "maximized-is") == 0) {
			ok = wait_state(
			    c, (struct state_request){screen->root, win,
						      atom(c, "_NET_WM_STATE_MAXIMIZED_HORZ"),
						      strcmp(a, "on") == 0});
			i++;
		} else if (strcmp(step, "fullscreen") == 0 ||
			   strcmp(step, "maximized") == 0) { /* before map: it opens so */
			xcb_atom_t state = atom(c, step[0] == 'f' ? "_NET_WM_STATE_FULLSCREEN"
								  : "_NET_WM_STATE_MAXIMIZED_HORZ");
			xcb_change_property(c, XCB_PROP_MODE_REPLACE, win, atom(c, "_NET_WM_STATE"),
					    XCB_ATOM_ATOM, 32, 1, &state);
		} else if (strcmp(step, "color") == 0) {
			ok = parse_int(a, &x);
			i++;
			uint32_t values[] = {(uint32_t)x, XCB_EVENT_MASK_BUTTON_PRESS};
			xcb_change_window_attributes(c, win, XCB_CW_BACK_PIXEL | XCB_CW_EVENT_MASK,
						     values);
		} else if (strcmp(step, "press") == 0) {
			ok = wait_press(c, win);
		} else if (strcmp(step, "stack") == 0) {
			ok = print_stack(c, screen->root);
		} else if (strcmp(step, "unmap") == 0) {
			xcb_unmap_window(c, win);
		} else if (strcmp(step, "destroy") == 0) {
			xcb_destroy_window(c, win);
		} else if (strcmp(step, "override-redirect") == 0) {
			uint32_t on = strcmp(a, "on") == 0;
			ok = on || strcmp(a, "off") == 0;
			i++;
			if (ok) {
				xcb_change_window_attributes(c, win, XCB_CW_OVERRIDE_REDIRECT, &on);
			}
		} else if (strcmp(step, "move") == 0 || strcmp(step, "resize") == 0) {
			ok = parse_int(a, &x) && parse_int(b, &y);
			i += 2;
			uint32_t values[] = {(uint32_t)x, (uint32_t)y};
			uint16_t mask = XCB_CONFIG_WINDOW_X | XCB_CONFIG_WINDOW_Y;
			if (step[0] == 'r') {
				mask = XCB_CONFIG_WINDOW_WIDTH | XCB_CONFIG_WINDOW_HEIGHT;
			}
			if (ok) {
				xcb_configure_window(c, win, mask, values);
			}
		} else if (strcmp(step, "urgent") == 0) {
			uint32_t hints[9] = {1u << 8}; /* XUrgencyHint */
			xcb_change_property(c, XCB_PROP_MODE_REPLACE, win, XCB_ATOM_WM_HINTS,
					    XCB_ATOM_WM_HINTS, 32, 9, hints);
		} else if (strcmp(step, "atom") == 0) {
			ok = *a != '\0';
			i++;
			if (ok) {
				atom(c, a);
			}
		} else if (strcmp(step, "extents") == 0) {
			ok = parse_int(a, &x) &&
			     wait_extents(c, win, (struct geometry){.border = x});
			i++;
		} else if (strcmp(step, "copy") == 0) {
			ok = *a != '\0' && copy_text(c, win, a);
			i++;
		} else if (strcmp(step, "paste") == 0) {
			ok = *a != '\0' && paste_text(c, win, a);
			i++;
		} else if (strcmp(step, "hide-cursor") == 0 || strcmp(step, "show-cursor") == 0) {
			set_cursor(c, win, step[0] == 'h');
		} else if (strcmp(step, "warp") == 0) {
			ok = parse_int(a, &x) && parse_int(b, &y);
			i += 2;
			if (ok) {
				xcb_warp_pointer(c, XCB_NONE, win, 0, 0, 0, 0, (int16_t)x,
						 (int16_t)y);
			}
		} else if (strcmp(step, "sleep") == 0) {
			ok = parse_int(a, &x) && x >= 0;
			i++;
			if (ok) {
				usleep((useconds_t)x * 1000);
			}
		} else if (strcmp(step, "wait-file") == 0) {
			/* The test creates the file when it is ready for the next step. */
			ok = *a != '\0';
			i++;
			while (ok && access(a, F_OK) != 0) {
				usleep(10000);
			}
		} else {
			ok = false;
		}
		if (!ok) {
			fprintf(stderr, "x11_client: step or argument failed at '%s'\n", step);
			return 2;
		}
		/* A press step sends nothing, and the press of the next one can be in the queue. */
		if (strcmp(step, "press") != 0 && !requests_worked(c)) {
			fprintf(stderr, "x11_client: step '%s' failed\n", step);
			return 1;
		}
		printf("step %s\n", step);
		fflush(stdout);
	}
	xcb_disconnect(c);
	return 0;
}

int main(int argc, char **argv) {
	signal(SIGTERM, handle_signal);
	signal(SIGINT, handle_signal);

	int screen_num = 0;
	xcb_connection_t *conn = NULL;
	for (int i = 0; i < 500; i++) {
		conn = xcb_connect(NULL, &screen_num);
		if (conn != NULL && !xcb_connection_has_error(conn)) {
			break;
		}
		if (conn != NULL) {
			xcb_disconnect(conn);
		}
		conn = NULL;
		usleep(10000);
	}
	if (conn == NULL || xcb_connection_has_error(conn)) {
		fprintf(stderr, "x11_client: failed to connect to DISPLAY\n");
		return 1;
	}

	const xcb_setup_t *setup = xcb_get_setup(conn);
	xcb_screen_iterator_t iter = xcb_setup_roots_iterator(setup);
	for (int i = 0; i < screen_num; i++) {
		xcb_screen_next(&iter);
	}
	xcb_screen_t *screen = iter.data;
	if (argc > 1) {
		return run_steps(conn, screen, argc - 1, argv + 1);
	}
	xcb_window_t win = xcb_generate_id(conn);
	uint32_t values[] = {
	    screen->black_pixel,
	    XCB_EVENT_MASK_EXPOSURE | XCB_EVENT_MASK_STRUCTURE_NOTIFY,
	};
	xcb_create_window(conn, XCB_COPY_FROM_PARENT, win, screen->root, 40, 50, 200, 120, 0,
			  XCB_WINDOW_CLASS_INPUT_OUTPUT, screen->root_visual,
			  XCB_CW_BACK_PIXEL | XCB_CW_EVENT_MASK, values);

	set_string_property(conn, win, XCB_ATOM_WM_NAME, "xwayland-contract");
	const char wm_class[] = "XProbe\0XProbe";
	xcb_change_property(conn, XCB_PROP_MODE_REPLACE, win, XCB_ATOM_WM_CLASS, XCB_ATOM_STRING, 8,
			    sizeof(wm_class), wm_class);

	xcb_map_window(conn, win);
	xcb_flush(conn);

	usleep(300000);
	/* A tiled window is not maximized; the fullscreen answer comes after that one. */
	struct state_request maximize = {screen->root, win,
					 atom(conn, "_NET_WM_STATE_MAXIMIZED_HORZ"), true};
	send_state(conn, maximize);
	request_state(conn, (struct state_request){screen->root, win,
						   atom(conn, "_NET_WM_STATE_FULLSCREEN"), true});
	maximize.enable = false;
	if (!wait_state(conn, maximize)) {
		return 3;
	}
	request_state(conn, (struct state_request){screen->root, win,
						   atom(conn, "_NET_WM_STATE_FULLSCREEN"), false});
	xcb_window_t menu = xcb_generate_id(conn);
	uint32_t popup_values[] = {screen->white_pixel, 1};
	xcb_create_window(conn, XCB_COPY_FROM_PARENT, menu, screen->root, 10, 15, 80, 60, 0,
			  XCB_WINDOW_CLASS_INPUT_OUTPUT, screen->root_visual,
			  XCB_CW_BACK_PIXEL | XCB_CW_OVERRIDE_REDIRECT, popup_values);
	xcb_map_window(conn, menu);
	xcb_flush(conn);
	usleep(50000);
	uint32_t coords[] = {120, 130};
	xcb_configure_window(conn, menu, XCB_CONFIG_WINDOW_X | XCB_CONFIG_WINDOW_Y, coords);
	xcb_flush(conn);
	usleep(50000);
	xcb_destroy_window(conn, menu);
	xcb_flush(conn);
	check_floating_geometry(conn, screen, win);
	printf("x11 fullscreen round trips and override-redirect "
	       "lifecycle passed\n");
	printf("mapped\n");
	fflush(stdout);

	while (running) {
		xcb_generic_event_t *event = xcb_poll_for_event(conn);
		if (event && (event->response_type & 127) == XCB_BUTTON_PRESS) {
			xcb_button_press_event_t *button = (void *)event;
			if (button->event == kept_tool) {
				printf("tool-click %d %d\n", button->event_x, button->event_y);
				fflush(stdout);
			}
		}
		if (event && (event->response_type & 127) == XCB_CONFIGURE_NOTIFY) {
			xcb_configure_notify_event_t *configure = (void *)event;
			if (kept_tool && configure->above_sibling == kept_tool) {
				printf("parent-raised\n");
				fflush(stdout);
			}
		}
		free(event);
		usleep(10000);
	}

	xcb_destroy_window(conn, win);
	xcb_flush(conn);
	xcb_disconnect(conn);
	return 0;
}
