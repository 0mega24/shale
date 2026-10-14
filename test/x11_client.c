#include <signal.h>
#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <xcb/xcb.h>

static volatile sig_atomic_t running = 1;

static void handle_signal(int signal_number) {
	(void)signal_number;
	running = 0;
}

static void set_string_property(xcb_connection_t *conn, xcb_window_t win,
				xcb_atom_t atom, const char *value) {
	xcb_change_property(conn, XCB_PROP_MODE_REPLACE, win, atom,
			    XCB_ATOM_STRING, 8, strlen(value), value);
}

static xcb_atom_t atom(xcb_connection_t *c, const char *name) {
	xcb_intern_atom_reply_t *r = xcb_intern_atom_reply(
	    c, xcb_intern_atom(c, 0, strlen(name), name), NULL);
	if (!r)
		exit(2);
	xcb_atom_t value = r->atom;
	free(r);
	return value;
}
static void request_state(xcb_connection_t *c, xcb_window_t root,
			  xcb_window_t win, xcb_atom_t state, bool enable) {
	xcb_client_message_event_t e = {.response_type = XCB_CLIENT_MESSAGE,
					.format = 32,
					.window = win,
					.type = atom(c, "_NET_WM_STATE")};
	e.data.data32[0] = enable;
	e.data.data32[1] = state;
	if (state == atom(c, "_NET_WM_STATE_MAXIMIZED_HORZ"))
		e.data.data32[2] = atom(c, "_NET_WM_STATE_MAXIMIZED_VERT");
	e.data.data32[3] = 1;
	xcb_send_event(c, 0, root,
		       XCB_EVENT_MASK_SUBSTRUCTURE_REDIRECT |
			   XCB_EVENT_MASK_SUBSTRUCTURE_NOTIFY,
		       (char *)&e);
	xcb_flush(c);
	for (int i = 0; i < 300; i++) {
		xcb_get_property_reply_t *r = xcb_get_property_reply(
		    c,
		    xcb_get_property(c, 0, win, e.type, XCB_ATOM_ATOM, 0, 64),
		    NULL);
		bool found = false;
		if (r) {
			xcb_atom_t *a = xcb_get_property_value(r);
			for (int j = 0;
			     j < xcb_get_property_value_length(r) / 4; j++)
				found |= a[j] == state;
			free(r);
		}
		if (found == enable)
			return;
		usleep(10000);
	}
	fprintf(stderr, "state %u enable %d timed out\n", state, enable);
	exit(3);
}

int main(void) {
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
	xcb_window_t win = xcb_generate_id(conn);
	uint32_t values[] = {
	    screen->black_pixel,
	    XCB_EVENT_MASK_EXPOSURE | XCB_EVENT_MASK_STRUCTURE_NOTIFY,
	};
	xcb_create_window(conn, XCB_COPY_FROM_PARENT, win, screen->root, 40, 50,
			  200, 120, 0, XCB_WINDOW_CLASS_INPUT_OUTPUT,
			  screen->root_visual,
			  XCB_CW_BACK_PIXEL | XCB_CW_EVENT_MASK, values);

	set_string_property(conn, win, XCB_ATOM_WM_NAME, "xwayland-contract");
	const char wm_class[] = "XProbe\0XProbe";
	xcb_change_property(conn, XCB_PROP_MODE_REPLACE, win, XCB_ATOM_WM_CLASS,
			    XCB_ATOM_STRING, 8, sizeof(wm_class), wm_class);

	xcb_map_window(conn, win);
	xcb_flush(conn);

	usleep(300000);
	request_state(conn, screen->root, win,
		      atom(conn, "_NET_WM_STATE_MAXIMIZED_HORZ"), true);
	request_state(conn, screen->root, win,
		      atom(conn, "_NET_WM_STATE_MAXIMIZED_HORZ"), false);
	request_state(conn, screen->root, win,
		      atom(conn, "_NET_WM_STATE_FULLSCREEN"), true);
	request_state(conn, screen->root, win,
		      atom(conn, "_NET_WM_STATE_FULLSCREEN"), false);
	xcb_window_t menu = xcb_generate_id(conn);
	uint32_t popup_values[] = {screen->white_pixel, 1};
	xcb_create_window(
	    conn, XCB_COPY_FROM_PARENT, menu, screen->root, 10, 15, 80, 60, 0,
	    XCB_WINDOW_CLASS_INPUT_OUTPUT, screen->root_visual,
	    XCB_CW_BACK_PIXEL | XCB_CW_OVERRIDE_REDIRECT, popup_values);
	xcb_map_window(conn, menu);
	xcb_flush(conn);
	usleep(50000);
	uint32_t coords[] = {120, 130};
	xcb_configure_window(conn, menu,
			     XCB_CONFIG_WINDOW_X | XCB_CONFIG_WINDOW_Y, coords);
	xcb_flush(conn);
	usleep(50000);
	xcb_destroy_window(conn, menu);
	xcb_flush(conn);
	printf("x11 maximize/fullscreen round trips and override-redirect "
	       "lifecycle passed\n");
	printf("mapped\n");
	fflush(stdout);

	while (running) {
		xcb_generic_event_t *event = xcb_poll_for_event(conn);
		free(event);
		usleep(10000);
	}

	xcb_destroy_window(conn, win);
	xcb_flush(conn);
	xcb_disconnect(conn);
	return 0;
}
