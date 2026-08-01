#define _GNU_SOURCE
#include <fcntl.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>
#include <time.h>
#include <unistd.h>
#include <wayland-client.h>

#include "xdg-shell-client-protocol.h"

/*
 * The smallest possible mapped xdg-shell client: exists purely so the
 * Layer 2 contract test (docs/testing.md) has a real window for `shalec
 * node ...` to operate on. Runs until killed or sent xdg_toplevel.close.
 */

static struct wl_compositor *compositor;
static struct xdg_wm_base *wm_base;
static struct wl_shm *shm;
static bool configured;
static bool running = true;

static void registry_global_remove(void *data, struct wl_registry *registry,
				   uint32_t name) {
	(void)data;
	(void)registry;
	(void)name;
}

static void xdg_surface_handle_configure(void *data,
					 struct xdg_surface *xdg_surface,
					 uint32_t serial) {
	(void)data;
	xdg_surface_ack_configure(xdg_surface, serial);
	configured = true;
}

static const struct xdg_surface_listener xdg_surface_listener = {
    .configure = xdg_surface_handle_configure,
};

static void xdg_toplevel_handle_configure(void *data,
					  struct xdg_toplevel *xdg_toplevel,
					  int32_t width, int32_t height,
					  struct wl_array *states) {
	(void)data;
	(void)xdg_toplevel;
	(void)width;
	(void)height;
	(void)states;
}

static void xdg_toplevel_handle_close(void *data,
				      struct xdg_toplevel *xdg_toplevel) {
	(void)data;
	(void)xdg_toplevel;
	running = false;
}

static const struct xdg_toplevel_listener xdg_toplevel_listener = {
    .configure = xdg_toplevel_handle_configure,
    .close = xdg_toplevel_handle_close,
};

static void wm_base_ping(void *data, struct xdg_wm_base *base,
			 uint32_t serial) {
	(void)data;
	xdg_wm_base_pong(base, serial);
}

static const struct xdg_wm_base_listener wm_base_listener = {
    .ping = wm_base_ping,
};

static void registry_global(void *data, struct wl_registry *registry,
			    uint32_t name, const char *interface,
			    uint32_t version) {
	(void)data;
	(void)version;
	if (strcmp(interface, wl_compositor_interface.name) == 0) {
		compositor = wl_registry_bind(registry, name,
					      &wl_compositor_interface, 4);
	} else if (strcmp(interface, xdg_wm_base_interface.name) == 0) {
		wm_base =
		    wl_registry_bind(registry, name, &xdg_wm_base_interface, 1);
		xdg_wm_base_add_listener(wm_base, &wm_base_listener, NULL);
	} else if (strcmp(interface, wl_shm_interface.name) == 0) {
		shm = wl_registry_bind(registry, name, &wl_shm_interface, 1);
	}
}

static const struct wl_registry_listener registry_listener = {
    .global = registry_global,
    .global_remove = registry_global_remove,
};

static struct wl_buffer *make_buffer(int w, int h) {
	int stride = w * 4;
	int size = stride * h;

	int fd = memfd_create("shale-test-buffer", 0);
	ftruncate(fd, size);
	uint8_t *data =
	    mmap(NULL, size, PROT_READ | PROT_WRITE, MAP_SHARED, fd, 0);
	memset(data, 0x80, size);
	munmap(data, size);

	struct wl_shm_pool *pool = wl_shm_create_pool(shm, fd, size);
	struct wl_buffer *buffer = wl_shm_pool_create_buffer(
	    pool, 0, w, h, stride, WL_SHM_FORMAT_ARGB8888);
	wl_shm_pool_destroy(pool);
	close(fd);
	return buffer;
}

int main(void) {
	struct wl_display *display = wl_display_connect(NULL);
	if (display == NULL) {
		fprintf(
		    stderr,
		    "headless_client: failed to connect to Wayland display\n");
		return 1;
	}

	struct wl_registry *registry = wl_display_get_registry(display);
	wl_registry_add_listener(registry, &registry_listener, NULL);
	wl_display_roundtrip(display);

	if (compositor == NULL || wm_base == NULL || shm == NULL) {
		fprintf(
		    stderr,
		    "headless_client: missing compositor/xdg_wm_base/wl_shm\n");
		return 1;
	}

	struct wl_surface *surface = wl_compositor_create_surface(compositor);
	struct xdg_surface *xdg_surface =
	    xdg_wm_base_get_xdg_surface(wm_base, surface);
	xdg_surface_add_listener(xdg_surface, &xdg_surface_listener, NULL);
	struct xdg_toplevel *toplevel = xdg_surface_get_toplevel(xdg_surface);
	xdg_toplevel_add_listener(toplevel, &xdg_toplevel_listener, NULL);
	const char *title = getenv("SHALE_HEADLESS_TITLE");
	const char *app_id = getenv("SHALE_HEADLESS_APP_ID");
	xdg_toplevel_set_title(toplevel,
			       title != NULL ? title : "shale-contract-test");
	if (app_id != NULL) {
		xdg_toplevel_set_app_id(toplevel, app_id);
	}

	wl_surface_commit(surface);
	while (!configured) {
		wl_display_dispatch(display);
	}

	struct wl_buffer *buffer = make_buffer(100, 100);
	wl_surface_attach(surface, buffer, 0, 0);
	wl_surface_damage(surface, 0, 0, 100, 100);
	wl_surface_commit(surface);
	wl_display_roundtrip(display);

	printf("mapped\n");
	fflush(stdout);

	/*
	 * SHALE_HEADLESS_RECOMMIT_AFTER_MS=<n>: after mapping, sleep n
	 * milliseconds and commit an identical buffer again -- simulates a
	 * client redraw with unchanged content (e.g. a terminal recommitting
	 * because the user typed) after some settling period, so a test can
	 * compare compositor-side effects state (blur, opacity, corner
	 * masking) from right after map against state after a later, ordinary
	 * recommit. Prints "recommitted" once done.
	 */
	const char *recommit_after = getenv("SHALE_HEADLESS_RECOMMIT_AFTER_MS");
	if (recommit_after != NULL) {
		int ms = atoi(recommit_after);
		if (ms > 0) {
			struct timespec ts = {.tv_sec = ms / 1000,
					      .tv_nsec =
						  (long)(ms % 1000) * 1000000L};
			nanosleep(&ts, NULL);
		}
		wl_surface_attach(surface, buffer, 0, 0);
		wl_surface_damage(surface, 0, 0, 100, 100);
		wl_surface_commit(surface);
		wl_display_roundtrip(display);
		printf("recommitted\n");
		fflush(stdout);
	}

	/*
	 * SHALE_HEADLESS_RESIZE_AFTER_MS=<n>: after mapping at 100x100, sleep
	 * n ms then commit a *different*-sized buffer (60x45) without shale
	 * ever having requested a resize -- reproduces an ordinary (non-
	 * transient) floating window's client recommitting a smaller buffer
	 * on its own, observed with Nemo's main window across a TTY VT switch
	 * (see resync_floating_box_to_surface_size() in src/surface.c). Prints
	 * "resized" once done.
	 */
	const char *resize_after = getenv("SHALE_HEADLESS_RESIZE_AFTER_MS");
	if (resize_after != NULL) {
		int ms = atoi(resize_after);
		if (ms > 0) {
			struct timespec ts = {.tv_sec = ms / 1000,
					      .tv_nsec =
						  (long)(ms % 1000) * 1000000L};
			nanosleep(&ts, NULL);
		}
		struct wl_buffer *resized_buffer = make_buffer(60, 45);
		wl_surface_attach(surface, resized_buffer, 0, 0);
		wl_surface_damage(surface, 0, 0, 60, 45);
		wl_surface_commit(surface);
		wl_display_roundtrip(display);
		wl_buffer_destroy(buffer);
		buffer = resized_buffer;
		printf("resized\n");
		fflush(stdout);
	}

	/*
	 * SHALE_HEADLESS_CHILD=1 additionally maps a second toplevel with
	 * xdg_toplevel_set_parent() pointed at the first -- exercises the
	 * transient/dialog auto-float path (src/surface.c's
	 * toplevel_is_transient()), found missing via a real Nemo dialog
	 * getting force-tiled on a real desktop. xdg-shell's parent
	 * relationship needs both toplevels' proxies in the same client
	 * connection, so this lives here rather than as a second process.
	 */
	struct xdg_toplevel *child_toplevel = NULL;
	struct xdg_surface *child_xdg_surface = NULL;
	struct wl_surface *child_surface = NULL;
	struct wl_buffer *child_buffer = NULL;
	if (getenv("SHALE_HEADLESS_CHILD") != NULL) {
		child_surface = wl_compositor_create_surface(compositor);
		child_xdg_surface =
		    xdg_wm_base_get_xdg_surface(wm_base, child_surface);
		xdg_surface_add_listener(child_xdg_surface,
					 &xdg_surface_listener, NULL);
		child_toplevel = xdg_surface_get_toplevel(child_xdg_surface);
		xdg_toplevel_add_listener(child_toplevel,
					  &xdg_toplevel_listener, NULL);
		xdg_toplevel_set_title(child_toplevel,
				       "shale-contract-test-child");
		xdg_toplevel_set_parent(child_toplevel, toplevel);

		configured = false;
		wl_surface_commit(child_surface);
		while (!configured) {
			wl_display_dispatch(display);
		}

		child_buffer = make_buffer(80, 60);
		wl_surface_attach(child_surface, child_buffer, 0, 0);
		wl_surface_damage(child_surface, 0, 0, 80, 60);
		wl_surface_commit(child_surface);
		wl_display_roundtrip(display);

		printf("child-mapped\n");
		fflush(stdout);

		/*
		 * SHALE_HEADLESS_CHILD_RESIZE_AFTER_MS=<n>: after the child
		 * maps at 80x60, sleep n ms then commit a *different*-sized
		 * buffer (120x90) without shale ever having requested a resize
		 * -- reproduces a real Nemo confirm/delete dialog committing a
		 * placeholder size at map, then its real size once content
		 * finishes laying out (see
		 * resync_floating_box_to_surface_size() in src/surface.c).
		 * Prints "child-resized" once done.
		 */
		const char *child_resize_after =
		    getenv("SHALE_HEADLESS_CHILD_RESIZE_AFTER_MS");
		if (child_resize_after != NULL) {
			int ms = atoi(child_resize_after);
			if (ms > 0) {
				struct timespec ts = {
				    .tv_sec = ms / 1000,
				    .tv_nsec = (long)(ms % 1000) * 1000000L};
				nanosleep(&ts, NULL);
			}
			struct wl_buffer *resized_buffer = make_buffer(120, 90);
			wl_surface_attach(child_surface, resized_buffer, 0, 0);
			wl_surface_damage(child_surface, 0, 0, 120, 90);
			wl_surface_commit(child_surface);
			wl_display_roundtrip(display);
			wl_buffer_destroy(child_buffer);
			child_buffer = resized_buffer;
			printf("child-resized\n");
			fflush(stdout);
		}
	}

	while (running && wl_display_dispatch(display) != -1) {
	}
	if (child_toplevel != NULL) {
		wl_surface_attach(child_surface, NULL, 0, 0);
		wl_surface_commit(child_surface);
		wl_display_roundtrip(display);
		xdg_toplevel_destroy(child_toplevel);
		xdg_surface_destroy(child_xdg_surface);
		wl_surface_destroy(child_surface);
		wl_buffer_destroy(child_buffer);
	}
	wl_surface_attach(surface, NULL, 0, 0);
	wl_surface_commit(surface);
	wl_display_roundtrip(display);
	xdg_toplevel_destroy(toplevel);
	xdg_surface_destroy(xdg_surface);
	wl_surface_destroy(surface);
	wl_buffer_destroy(buffer);
	wl_display_disconnect(display);
	return 0;
}
