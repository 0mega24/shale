// SPDX-License-Identifier: BSD-2-Clause
#define _GNU_SOURCE
#include "client_harness.h"
#include <fcntl.h>
#include <poll.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <sys/wait.h>
#include <unistd.h>
#include <wlr/types/wlr_compositor.h>

static void global(void *data, struct wl_registry *registry, uint32_t id, const char *name,
		   uint32_t version) {
	(void)version;
	struct harness_conn *c = data;
	if (!strcmp(name, "wl_compositor")) {
		c->compositor = wl_registry_bind(registry, id, &wl_compositor_interface, 1);
	} else if (!strcmp(name, "wl_seat")) {
		c->seat = wl_registry_bind(registry, id, &wl_seat_interface, c->seat_version);
	} else if (c->extra_interface && !strcmp(name, c->extra_interface->name)) {
		c->extra = wl_registry_bind(registry, id, c->extra_interface, c->extra_version);
	}
}
static void remove_global(void *d, struct wl_registry *r, uint32_t id) {
	(void)d, (void)r, (void)id;
}
static const struct wl_registry_listener registry_listener = {.global = global,
							      .global_remove = remove_global};

/* NOLINTBEGIN(bugprone-easily-swappable-parameters): fixed by libwayland */
static void pointer_enter(void *d, struct wl_pointer *p, uint32_t serial, struct wl_surface *s,
			  wl_fixed_t x, wl_fixed_t y) {
	/* NOLINTEND(bugprone-easily-swappable-parameters) */
	(void)d;
	(void)p;
	(void)serial;
	(void)s;
	(void)x;
	(void)y;
}
static void pointer_leave(void *d, struct wl_pointer *p, uint32_t serial, struct wl_surface *s) {
	(void)d;
	(void)p;
	(void)serial;
	(void)s;
}
const struct wl_pointer_listener harness_pointer_listener = {.enter = pointer_enter,
							     .leave = pointer_leave};

bool harness_conn_open(struct harness_conn *c, int fd) {
	c->display = wl_display_connect_to_fd(fd);
	if (!c->display) {
		return false;
	}
	wl_registry_add_listener(wl_display_get_registry(c->display), &registry_listener, c);
	if (wl_display_roundtrip(c->display) < 0 || !c->compositor || !c->seat ||
	    (c->extra_interface && !c->extra)) {
		return false;
	}
	c->surface = wl_compositor_create_surface(c->compositor);
	return true;
}

/* One harness per process: the atexit hook kills and reaps its child. */
static pid_t live_child;

static void reap_live_child(void) {
	if (live_child > 0) {
		kill(live_child, SIGKILL);
		waitpid(live_child, NULL, 0);
	}
}

static void new_surface(struct wl_listener *listener, void *data) {
	struct client_harness *h = wl_container_of(listener, h, new_surface);
	if (h->surface_count < HARNESS_MAX_CLIENTS) {
		h->surfaces[h->surface_count++] = data;
	}
}

bool harness_start(struct client_harness *h, struct shale_server *server, unsigned clients,
		   harness_child_fn child) {
	*h = (struct client_harness){.pid = -1, .ready = -1, .go = -1};
	h->new_surface.notify = new_surface;
	wl_signal_add(&server->compositor->events.new_surface, &h->new_surface);
	int sockets[HARNESS_MAX_CLIENTS][2], ready[2], go[2];
	for (unsigned i = 0; i < clients; i++) {
		if (socketpair(AF_UNIX, SOCK_STREAM | SOCK_CLOEXEC, 0, sockets[i])) {
			return false;
		}
	}
	if (pipe2(ready, O_CLOEXEC) || pipe2(go, O_CLOEXEC)) {
		return false;
	}
	static bool hooked;
	if (!hooked && atexit(reap_live_child)) {
		return false;
	}
	hooked = true;
	h->pid = fork();
	if (h->pid < 0) {
		return false;
	}
	if (h->pid == 0) {
		/* Close the parent ends, so a parent that exits gives the child EOF. */
		struct harness_fds fds = {.ready = ready[1], .go = go[0]};
		for (unsigned i = 0; i < clients; i++) {
			close(sockets[i][0]);
			fds.displays[i] = sockets[i][1];
		}
		close(ready[0]);
		close(go[1]);
		_exit(child(fds));
	}
	live_child = h->pid;
	close(ready[1]);
	close(go[0]);
	h->ready = ready[0];
	h->go = go[1];
	for (unsigned i = 0; i < clients; i++) {
		close(sockets[i][1]);
		if (!wl_client_create(server->wl_display, sockets[i][0])) {
			return false;
		}
	}
	return true;
}

static void dispatch(struct wl_display *display) {
	wl_event_loop_dispatch(wl_display_get_event_loop(display), 10);
	wl_display_flush_clients(display);
}

bool harness_wait_ready(struct client_harness *h, struct wl_display *display) {
	struct pollfd pollfd = {.fd = h->ready, .events = POLLIN};
	for (unsigned i = 0; i < 500 && poll(&pollfd, 1, 0) == 0; i++) {
		dispatch(display);
	}
	char c;
	return poll(&pollfd, 1, 0) == 1 && read(h->ready, &c, 1) == 1;
}

bool harness_go(struct client_harness *h, struct wl_display *display) {
	wl_display_flush_clients(display);
	return write(h->go, "g", 1) == 1;
}

bool harness_finish(struct client_harness *h, struct wl_display *display) {
	int status = 0;
	bool exited = false;
	for (unsigned i = 0; i < 500 && !exited; i++) {
		exited = waitpid(h->pid, &status, WNOHANG) == h->pid;
		if (!exited) {
			dispatch(display);
		}
	}
	if (!exited) {
		kill(h->pid, SIGKILL);
		waitpid(h->pid, &status, 0);
	}
	live_child = 0;
	close(h->ready);
	close(h->go);
	wl_list_remove(&h->new_surface.link);
	if (!exited || !WIFEXITED(status) || WEXITSTATUS(status) != 0) {
		fprintf(stderr, "client status %d\n", status);
		return false;
	}
	return true;
}
