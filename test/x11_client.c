#include <signal.h>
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
