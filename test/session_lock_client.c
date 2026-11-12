#define _GNU_SOURCE
#include <errno.h>
#include <poll.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>
#include <unistd.h>
#include <wayland-client.h>

#include "ext-session-lock-v1-client-protocol.h"

struct lock_output {
	struct wl_output *output;
	struct wl_surface *surface;
	struct ext_session_lock_surface_v1 *lock_surface;
};

static struct wl_compositor *compositor;
static struct wl_shm *shm;
static struct ext_session_lock_manager_v1 *manager;
static struct ext_session_lock_v1 *lock;
static struct lock_output outputs[16];
static size_t output_count;
static bool map_surfaces;
static bool locked;
static bool finished;

static void buffer_release(void *data, struct wl_buffer *buffer) {
	(void)data;
	wl_buffer_destroy(buffer);
}

static const struct wl_buffer_listener buffer_listener = {
    .release = buffer_release,
};

/* NOLINTBEGIN(bugprone-easily-swappable-parameters): fixed by libwayland */
static void configure(void *data, struct ext_session_lock_surface_v1 *surface,
		      uint32_t serial, uint32_t width, uint32_t height) {
	/* NOLINTEND(bugprone-easily-swappable-parameters) */
	struct lock_output *output = data;
	ext_session_lock_surface_v1_ack_configure(surface, serial);
	size_t size = (size_t)width * height * 4;
	int fd = memfd_create("shale-lock-test", MFD_CLOEXEC);
	if (fd < 0 || size == 0 || ftruncate(fd, (off_t)size) != 0) {
		exit(1);
	}
	uint32_t *pixels = mmap(NULL, size, PROT_WRITE, MAP_SHARED, fd, 0);
	if (pixels == MAP_FAILED) {
		exit(1);
	}
	for (size_t i = 0; i < size / 4; i++) {
		pixels[i] = 0xff183b57;
	}
	struct wl_shm_pool *pool = wl_shm_create_pool(shm, fd, (int32_t)size);
	struct wl_buffer *buffer = wl_shm_pool_create_buffer(
	    pool, 0, (int32_t)width, (int32_t)height, (int32_t)width * 4,
	    WL_SHM_FORMAT_XRGB8888);
	wl_buffer_add_listener(buffer, &buffer_listener, NULL);
	wl_shm_pool_destroy(pool);
	close(fd);
	munmap(pixels, size);
	wl_surface_attach(output->surface, buffer, 0, 0);
	wl_surface_damage(output->surface, 0, 0, (int32_t)width,
			  (int32_t)height);
	wl_surface_commit(output->surface);
	printf("mapped %ux%u\n", width, height);
	fflush(stdout);
}

static const struct ext_session_lock_surface_v1_listener surface_listener = {
    .configure = configure,
};

static void create_surface(struct lock_output *output) {
	output->surface = wl_compositor_create_surface(compositor);
	output->lock_surface = ext_session_lock_v1_get_lock_surface(
	    lock, output->surface, output->output);
	ext_session_lock_surface_v1_add_listener(output->lock_surface,
						 &surface_listener, output);
}

static void global(void *data, struct wl_registry *registry, uint32_t name,
		   const char *interface, uint32_t version) {
	(void)data;
	(void)version;
	if (strcmp(interface, wl_compositor_interface.name) == 0) {
		compositor = wl_registry_bind(registry, name,
					      &wl_compositor_interface, 4);
	} else if (strcmp(interface, wl_shm_interface.name) == 0) {
		shm = wl_registry_bind(registry, name, &wl_shm_interface, 1);
	} else if (strcmp(interface,
			  ext_session_lock_manager_v1_interface.name) == 0) {
		manager = wl_registry_bind(
		    registry, name, &ext_session_lock_manager_v1_interface, 1);
	} else if (strcmp(interface, wl_output_interface.name) == 0) {
		if (output_count == 16) {
			exit(1);
		}
		struct lock_output *output = &outputs[output_count++];
		output->output =
		    wl_registry_bind(registry, name, &wl_output_interface, 1);
		if (lock != NULL && map_surfaces) {
			create_surface(output);
		}
	}
}

static void global_remove(void *data, struct wl_registry *registry,
			  uint32_t name) {
	(void)data;
	(void)registry;
	(void)name;
}

static const struct wl_registry_listener registry_listener = {
    .global = global,
    .global_remove = global_remove,
};

static void handle_locked(void *data,
			  struct ext_session_lock_v1 *session_lock) {
	(void)data;
	(void)session_lock;
	locked = true;
	puts("locked");
	fflush(stdout);
}

static void handle_finished(void *data,
			    struct ext_session_lock_v1 *session_lock) {
	(void)data;
	(void)session_lock;
	finished = true;
	puts("finished");
	fflush(stdout);
}

static const struct ext_session_lock_v1_listener lock_listener = {
    .locked = handle_locked,
    .finished = handle_finished,
};

int main(int argc, char **argv) {
	map_surfaces = argc == 2 && strcmp(argv[1], "--map") == 0;
	struct wl_display *display = wl_display_connect(NULL);
	if (display == NULL) {
		return 1;
	}
	struct wl_registry *registry = wl_display_get_registry(display);
	wl_registry_add_listener(registry, &registry_listener, NULL);
	if (wl_display_roundtrip(display) < 0 || manager == NULL ||
	    compositor == NULL || shm == NULL || output_count == 0) {
		return 1;
	}
	lock = ext_session_lock_manager_v1_lock(manager);
	ext_session_lock_v1_add_listener(lock, &lock_listener, NULL);
	if (map_surfaces) {
		for (size_t i = 0; i < output_count; i++) {
			create_surface(&outputs[i]);
		}
	}
	while (!finished) {
		while (wl_display_prepare_read(display) != 0) {
			if (wl_display_dispatch_pending(display) < 0) {
				return 1;
			}
		}
		if (wl_display_flush(display) < 0) {
			wl_display_cancel_read(display);
			return 1;
		}
		struct pollfd fds[2] = {
		    {.fd = wl_display_get_fd(display), .events = POLLIN},
		    {.fd = STDIN_FILENO, .events = POLLIN},
		};
		int result;
		do {
			result = poll(fds, 2, -1);
		} while (result < 0 && errno == EINTR);
		if (result < 0) {
			wl_display_cancel_read(display);
			return 1;
		}
		if (fds[0].revents & POLLIN) {
			if (wl_display_read_events(display) < 0) {
				return 1;
			}
		} else {
			wl_display_cancel_read(display);
		}
		if (wl_display_dispatch_pending(display) < 0) {
			return 1;
		}
		if (fds[0].revents & (POLLHUP | POLLERR)) {
			return 1;
		}
		if (fds[1].revents & POLLIN) {
			char command[32];
			if (fgets(command, sizeof(command), stdin) != NULL &&
			    strcmp(command, "unlock\n") == 0 && locked) {
				ext_session_lock_v1_unlock_and_destroy(lock);
				if (wl_display_roundtrip(display) < 0) {
					return 1;
				}
				wl_display_disconnect(display);
				return 0;
			}
		}
	}
	ext_session_lock_v1_destroy(lock);
	wl_display_roundtrip(display);
	wl_display_disconnect(display);
	return 0;
}
