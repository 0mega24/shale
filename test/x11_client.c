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

static void request_state(xcb_connection_t *c, struct state_request req) {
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
	for (int i = 0; i < 300; i++) {
		xcb_get_property_reply_t *r = xcb_get_property_reply(
		    c, xcb_get_property(c, 0, win, e.type, XCB_ATOM_ATOM, 0, 64), NULL);
		bool found = false;
		if (r) {
			xcb_atom_t *a = xcb_get_property_value(r);
			for (int j = 0; j < xcb_get_property_value_length(r) / 4; j++) {
				found |= a[j] == state;
			}
			free(r);
		}
		if (found == enable) {
			return;
		}
		usleep(10000);
	}
	fprintf(stderr, "state %u enable %d timed out\n", state, enable);
	exit(3);
}

struct geometry {
	int x;
	int y;
	int width;
	int height;
	int border;
};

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
	xcb_get_property_reply_t *r = xcb_get_property_reply(
	    c, xcb_get_property(c, 0, win, atom(c, "_NET_FRAME_EXTENTS"), XCB_ATOM_CARDINAL, 0, 4),
	    NULL);
	ok = r && xcb_get_property_value_length(r) == 16;
	for (int i = 0; ok && i < 4; i++) {
		ok = ((uint32_t *)xcb_get_property_value(r))[i] == (uint32_t)want.border;
	}
	if (!ok && report) {
		fprintf(stderr, "frame extents missing or not %d\n", want.border);
	}
	free(r);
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
			fprintf(stderr, "x11_client: bad step or argument at '%s'\n", step);
			return 2;
		}
		/* After a round trip, an X error from this step is in the event queue. */
		free(xcb_get_input_focus_reply(c, xcb_get_input_focus(c), NULL));
		bool failed = xcb_connection_has_error(c);
		xcb_generic_event_t *event;
		while ((event = xcb_poll_for_event(c)) != NULL) {
			failed |= event->response_type == 0;
			free(event);
		}
		if (failed) {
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
	request_state(conn,
		      (struct state_request){screen->root, win,
					     atom(conn, "_NET_WM_STATE_MAXIMIZED_HORZ"), true});
	request_state(conn,
		      (struct state_request){screen->root, win,
					     atom(conn, "_NET_WM_STATE_MAXIMIZED_HORZ"), false});
	request_state(conn, (struct state_request){screen->root, win,
						   atom(conn, "_NET_WM_STATE_FULLSCREEN"), true});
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
	printf("x11 maximize/fullscreen round trips and override-redirect "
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
		free(event);
		usleep(10000);
	}

	xcb_destroy_window(conn, win);
	xcb_flush(conn);
	xcb_disconnect(conn);
	return 0;
}
