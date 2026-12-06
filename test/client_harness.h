#ifndef SHALE_TEST_CLIENT_HARNESS_H
#define SHALE_TEST_CLIENT_HARNESS_H

/* Fork a Wayland client process for a unit test: socketpairs, a ready/go pipe
 * handshake and a reaped child. An exit from the parent before
 * harness_finish() kills and reaps the child. */
#include <stdbool.h>
#include <stdint.h>
#include <sys/types.h>
#include <wayland-client.h>
#include "shale.h"

#define HARNESS_MAX_CLIENTS 2

/* One client connection: wl_compositor, wl_seat, an optional extra global
 * and one surface. */
struct harness_conn {
	struct wl_display *display;
	struct wl_compositor *compositor;
	struct wl_seat *seat;
	struct wl_surface *surface;
	const struct wl_interface *extra_interface;
	uint32_t extra_version;
	void *extra;
	uint32_t seat_version;
};

/* Parent side: the child pid, the parent pipe ends and the surfaces that
 * clients created, in creation order. */
struct client_harness {
	pid_t pid;
	int ready;
	int go;
	struct wl_listener new_surface;
	struct wlr_surface *surfaces[HARNESS_MAX_CLIENTS];
	unsigned surface_count;
};

/* The child's ends: one display fd per client and the ready/go pipe ends. */
struct harness_fds {
	int displays[HARNESS_MAX_CLIENTS];
	int ready;
	int go;
};

/* Runs in the child; its result is the exit status. */
typedef int (*harness_child_fn)(struct harness_fds fds);

/* Binds wl_compositor, wl_seat at seat_version and extra (when not NULL) at
 * extra_version, then creates one surface. */
bool harness_conn_open(struct harness_conn *c, int fd, uint32_t seat_version,
		       const struct wl_interface *extra, uint32_t extra_version);

bool harness_start(struct client_harness *h, struct shale_server *server, unsigned clients,
		   harness_child_fn child);
bool harness_wait_ready(struct client_harness *h, struct wl_display *display);
bool harness_go(struct client_harness *h, struct wl_display *display);

/* Waits for the child (SIGKILL after 5 s), closes the pipes and removes the
 * surface listener. True when the child exited with status 0. */
bool harness_finish(struct client_harness *h, struct wl_display *display);

#endif
