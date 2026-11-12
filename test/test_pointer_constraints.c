#define _GNU_SOURCE
#include <string.h>
/* Test pointer constraints, focus and modal guards over client connections. */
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
#include "pointer-constraints-unstable-v1-client-protocol.h"
#include <wlr/types/wlr_pointer.h>

static struct wl_compositor *client_compositor;
static struct wl_seat *client_seat;
static struct zwp_pointer_constraints_v1 *manager;
static struct wlr_surface *server_surface;
static unsigned locks, unlocks, confines, unconfines;
static void locked(void *d, struct zwp_locked_pointer_v1 *p) {
	(void)d;
	(void)p;
	locks++;
}
static void unlocked(void *d, struct zwp_locked_pointer_v1 *p) {
	(void)d;
	(void)p;
	unlocks++;
}
static void confined(void *d, struct zwp_confined_pointer_v1 *p) {
	(void)d;
	(void)p;
	confines++;
}
static void unconfined(void *d, struct zwp_confined_pointer_v1 *p) {
	(void)d;
	(void)p;
	unconfines++;
}
static const struct zwp_locked_pointer_v1_listener lock_listener = {
    .locked = locked, .unlocked = unlocked};
static const struct zwp_confined_pointer_v1_listener confine_listener = {
    .confined = confined, .unconfined = unconfined};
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
	} else if (!strcmp(name, "zwp_pointer_constraints_v1")) {
		manager = wl_registry_bind(
		    registry, id, &zwp_pointer_constraints_v1_interface, 1);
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
	struct wl_region *region =
	    wl_compositor_create_region(client_compositor);
	wl_region_add(region, 20, 20, 20, 20);
	struct zwp_locked_pointer_v1 *lock =
	    zwp_pointer_constraints_v1_lock_pointer(
		manager, surface, pointer, region,
		ZWP_POINTER_CONSTRAINTS_V1_LIFETIME_PERSISTENT);
	zwp_locked_pointer_v1_add_listener(lock, &lock_listener, NULL);
	if (wl_display_roundtrip(display) < 0 || write(ready, "r", 1) != 1) {
		return 3;
	}
	char c;
	if (read(go, &c, 1) != 1 || wl_display_roundtrip(display) < 0) {
		return 4;
	}
	if (locks != 1 || unlocks != 1) {
		return 5;
	}
	zwp_locked_pointer_v1_destroy(lock);
	struct zwp_confined_pointer_v1 *confine =
	    zwp_pointer_constraints_v1_confine_pointer(
		manager, surface, pointer, region,
		ZWP_POINTER_CONSTRAINTS_V1_LIFETIME_ONESHOT);
	zwp_confined_pointer_v1_add_listener(confine, &confine_listener, NULL);
	if (wl_display_roundtrip(display) < 0 || write(ready, "r", 1) != 1) {
		return 6;
	}
	if (read(go, &c, 1) != 1 || wl_display_roundtrip(display) < 0) {
		return 7;
	}
	bool ok = confines == 1 && unconfines == 1;
	zwp_confined_pointer_v1_destroy(confine);
	wl_region_destroy(region);
	wl_display_roundtrip(display);
	wl_display_disconnect(display);
	return ok ? 0 : 8;
}

int main(void) {
	struct shale_server server = {0};
	server.wl_display = wl_display_create();
	server.seat = wlr_seat_create(server.wl_display, "relative-unit");
	wlr_seat_set_capabilities(server.seat, WL_SEAT_CAPABILITY_POINTER);
	server.compositor = wlr_compositor_create(server.wl_display, 5, NULL);
	server.cursor = wlr_cursor_create();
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
	pixman_region32_union_rect(&server_surface->input_region,
				   &server_surface->input_region, 0, 0, 100,
				   100);
	wlr_seat_pointer_notify_enter(server.seat, server_surface, 30, 30);
	double dx = 100, dy = 0;
	if (shale_constraints_motion(&server, &dx, &dy)) {
		return 10;
	}
	shale_constraints_release(&server);
	dx = 1;
	if (!shale_constraints_motion(&server, &dx, &dy)) {
		return 11;
	}
	wl_display_flush_clients(server.wl_display);
	if (write(go[1], "g", 1) != 1) {
		return 3;
	}
	for (unsigned i = 0; i < 500 && poll(&pollfd, 1, 0) == 0; i++) {
		wl_event_loop_dispatch(loop, 10);
		wl_display_flush_clients(server.wl_display);
	}
	if (read(ready[0], &c, 1) != 1) {
		return 12;
	}
	wlr_seat_pointer_clear_focus(server.seat);
	wlr_seat_pointer_notify_enter(server.seat, server_surface, 30, 30);
	dx = 100;
	if (!shale_constraints_motion(&server, &dx, &dy) || dx <= 0 ||
	    dx >= 10) {
		return 13;
	}
	wlr_seat_pointer_clear_focus(server.seat);
	/* One-shot constraints must not reactivate on re-entry. */
	wlr_seat_pointer_notify_enter(server.seat, server_surface, 30, 30);
	dx = 100;
	if (!shale_constraints_motion(&server, &dx, &dy) || dx != 100) {
		return 14;
	}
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
	wlr_cursor_destroy(server.cursor);
	wl_list_remove(&surface_listener.link);
	wl_display_destroy(server.wl_display);
	close(ready[0]);
	close(go[1]);
	if (!exited || !WIFEXITED(status) || WEXITSTATUS(status) != 0) {
		fprintf(stderr, "constraints client status %d\n", status);
		return 4;
	}
	puts("constraints: lock, emergency release, confinement clipping and "
	     "one-shot focus lifecycle PASS");
	return 0;
}
