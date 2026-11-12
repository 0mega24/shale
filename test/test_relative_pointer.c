#define _GNU_SOURCE
#include <string.h>
/* Actual client/server wire test: relative payload, focus and modal guards. */
#include <fcntl.h>
#include <poll.h>
#include <stdio.h>
#include <stdlib.h>
#include <sys/socket.h>
#include <sys/wait.h>
#include <unistd.h>
#include <wayland-client.h>
#include <wlr/types/wlr_compositor.h>
#include <wlr/types/wlr_idle_notify_v1.h>
#include "shale.h"
#include "relative-pointer-unstable-v1-client-protocol.h"

static struct wl_compositor *client_compositor;
static struct wl_seat *client_seat;
static struct zwp_relative_pointer_manager_v1 *manager;
static struct wlr_surface *server_surface;
static unsigned events;
static bool valid;
static void motion(void *data, struct zwp_relative_pointer_v1 *relative,
		   uint32_t hi, uint32_t lo, wl_fixed_t dx, wl_fixed_t dy,
		   wl_fixed_t raw_dx, wl_fixed_t raw_dy) {
	(void)data;
	(void)relative;
	events++;
	valid = hi == 0 && lo == 123000 && wl_fixed_to_double(dx) == 2.5 &&
		wl_fixed_to_double(dy) == -1.0 &&
		wl_fixed_to_double(raw_dx) == 5.0 &&
		wl_fixed_to_double(raw_dy) == -2.0;
}
static const struct zwp_relative_pointer_v1_listener relative_listener = {
    .relative_motion = motion};
/* NOLINTBEGIN(bugprone-easily-swappable-parameters): fixed by libwayland */
static void pointer_enter(void *d, struct wl_pointer *p, uint32_t serial,
			  struct wl_surface *s, wl_fixed_t x, wl_fixed_t y) {
	/* NOLINTEND(bugprone-easily-swappable-parameters) */
	(void)d;
	(void)p;
	(void)serial;
	(void)s;
	(void)x;
	(void)y;
}
static void pointer_leave(void *d, struct wl_pointer *p, uint32_t serial,
			  struct wl_surface *s) {
	(void)d;
	(void)p;
	(void)serial;
	(void)s;
}
static const struct wl_pointer_listener pointer_listener = {
    .enter = pointer_enter, .leave = pointer_leave};
static void caps(void *d, struct wl_seat *s, uint32_t c) {
	(void)d;
	(void)s;
	(void)c;
}
static const struct wl_seat_listener seat_listener = {.capabilities = caps};
static void global(void *data, struct wl_registry *registry, uint32_t id,
		   const char *name, uint32_t version) {
	(void)data;
	(void)version;
	if (!strcmp(name, "wl_compositor")) {
		client_compositor =
		    wl_registry_bind(registry, id, &wl_compositor_interface, 1);
	} else if (!strcmp(name, "wl_seat")) {
		client_seat =
		    wl_registry_bind(registry, id, &wl_seat_interface, 1);
		wl_seat_add_listener(client_seat, &seat_listener, NULL);
	} else if (!strcmp(name, "zwp_relative_pointer_manager_v1")) {
		manager = wl_registry_bind(
		    registry, id, &zwp_relative_pointer_manager_v1_interface,
		    1);
	}
}
static void remove_global(void *d, struct wl_registry *r, uint32_t id) {
	(void)d;
	(void)r;
	(void)id;
}
static const struct wl_registry_listener registry_listener = {
    .global = global, .global_remove = remove_global};
static void new_surface(struct wl_listener *listener, void *data) {
	(void)listener;
	server_surface = data;
}
struct child_fds {
	int display;
	int ready;
	int go;
};

static int child(struct child_fds fds) {
	int fd = fds.display, ready = fds.ready, go = fds.go;
	struct wl_display *display = wl_display_connect_to_fd(fd);
	if (!display) {
		return 1;
	}
	struct wl_registry *registry = wl_display_get_registry(display);
	wl_registry_add_listener(registry, &registry_listener, NULL);
	if (wl_display_roundtrip(display) < 0 || !client_compositor ||
	    !client_seat || !manager) {
		return 2;
	}
	struct wl_surface *surface =
	    wl_compositor_create_surface(client_compositor);
	(void)surface;
	struct wl_pointer *pointer = wl_seat_get_pointer(client_seat);
	wl_pointer_add_listener(pointer, &pointer_listener, NULL);
	struct zwp_relative_pointer_v1 *relative =
	    zwp_relative_pointer_manager_v1_get_relative_pointer(manager,
								 pointer);
	zwp_relative_pointer_v1_add_listener(relative, &relative_listener,
					     NULL);
	if (wl_display_roundtrip(display) < 0 || write(ready, "r", 1) != 1) {
		return 3;
	}
	char c;
	if (read(go, &c, 1) != 1) {
		return 4;
	}
	if (wl_display_roundtrip(display) < 0) {
		return 5;
	}
	wl_display_disconnect(display);
	return events == 1 && valid ? 0 : 6;
}
int main(void) {
	struct shale_server server = {0};
	server.wl_display = wl_display_create();
	server.seat = wlr_seat_create(server.wl_display, "relative-unit");
	wlr_seat_set_capabilities(server.seat, WL_SEAT_CAPABILITY_POINTER);
	server.compositor = wlr_compositor_create(server.wl_display, 5, NULL);
	server.idle_notifier = wlr_idle_notifier_v1_create(server.wl_display);
	wl_list_init(&server.capture_toplevels);
	wl_list_init(&server.outputs);
	wl_list_init(&server.ipc.connections);
	struct wl_listener surface_listener = {.notify = new_surface};
	wl_signal_add(&server.compositor->events.new_surface,
		      &surface_listener);
	if (!shale_protocols_init(&server)) {
		return 1;
	}
	int sockets[2], ready[2], go[2];
	if (socketpair(AF_UNIX, SOCK_STREAM | SOCK_CLOEXEC, 0, sockets) ||
	    pipe2(ready, O_CLOEXEC) || pipe2(go, O_CLOEXEC)) {
		return 1;
	}
	pid_t pid = fork();
	if (pid < 0) {
		return 1;
	}
	if (pid == 0) {
		close(sockets[0]);
		close(ready[0]);
		close(go[1]);
		_exit(child((struct child_fds){sockets[1], ready[1], go[0]}));
	}
	close(sockets[1]);
	close(ready[1]);
	close(go[0]);
	struct wl_client *client =
	    wl_client_create(server.wl_display, sockets[0]);
	if (!client) {
		return 1;
	}
	struct wl_event_loop *loop =
	    wl_display_get_event_loop(server.wl_display);
	struct pollfd pollfd = {.fd = ready[0], .events = POLLIN};
	for (unsigned i = 0; i < 500 && poll(&pollfd, 1, 0) == 0; i++) {
		wl_event_loop_dispatch(loop, 10);
		wl_display_flush_clients(server.wl_display);
	}
	char c;
	if (!server_surface || poll(&pollfd, 1, 0) != 1 ||
	    read(ready[0], &c, 1) != 1) {
		kill(pid, SIGKILL);
		waitpid(pid, NULL, 0);
		return 2;
	}
	/* No pointer focus: must not send to another client. */
	shale_protocols_relative_motion(&server, 123, 2.5, -1, 5, -2);
	wlr_seat_pointer_notify_enter(server.seat, server_surface, 0, 0);
	server.session_locked = true;
	shale_protocols_relative_motion(&server, 123, 2.5, -1, 5, -2);
	server.session_locked = false;
	server.overview.phase = SHALE_OVERVIEW_ACTIVE;
	shale_protocols_relative_motion(&server, 123, 2.5, -1, 5, -2);
	server.overview.phase = SHALE_OVERVIEW_HIDDEN;
	server.cursor_mode = SHALE_CURSOR_MOVE;
	shale_protocols_relative_motion(&server, 123, 2.5, -1, 5, -2);
	server.cursor_mode = SHALE_CURSOR_PASSTHROUGH;
	shale_protocols_relative_motion(&server, 123, 2.5, -1, 5, -2);
	wl_display_flush_clients(server.wl_display);
	if (write(go[1], "g", 1) != 1) {
		return 3;
	}
	int status = 0;
	bool exited = false;
	for (unsigned i = 0; i < 500; i++) {
		if (waitpid(pid, &status, WNOHANG) == pid) {
			exited = true;
			break;
		}
		wl_event_loop_dispatch(loop, 10);
		wl_display_flush_clients(server.wl_display);
	}
	if (!exited) {
		kill(pid, SIGKILL);
		waitpid(pid, &status, 0);
	}
	wl_display_destroy_clients(server.wl_display);
	shale_protocols_finish(&server);
	wl_list_remove(&surface_listener.link);
	wl_display_destroy(server.wl_display);
	close(ready[0]);
	close(go[1]);
	if (!exited || !WIFEXITED(status) || WEXITSTATUS(status) != 0) {
		fprintf(stderr, "relative client status %d\n", status);
		return 4;
	}
	puts("relative pointer: wire payload/time, focus, lock, overview and "
	     "grab guards PASS");
	return 0;
}
