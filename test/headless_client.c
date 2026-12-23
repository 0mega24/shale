// SPDX-License-Identifier: BSD-2-Clause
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

#include "pointer-constraints-unstable-v1-client-protocol.h"
#include "pointer_log.h"
#include "xdg-decoration-unstable-v1-client-protocol.h"
#include "xdg-shell-client-protocol.h"

static struct wl_compositor *compositor;
static struct wl_subcompositor *subcompositor;
static struct xdg_wm_base *wm_base;
static struct wl_shm *shm;
static bool configured;
static bool child_configured;
static bool running = true;
static bool suspended;
static double pointer_x, pointer_y;
static int configured_width, configured_height;
static struct wl_surface *resizing_surface; /* draws at each configured size */
static struct xdg_surface *resizing_xdg;
static struct xdg_toplevel *resizing_toplevel;
static struct wl_seat *seat;
static struct wl_pointer *seat_pointer;
static const char *pointer_action; /* SHALE_HEADLESS_POINTER */
static struct zwp_pointer_constraints_v1 *constraints;
static struct zxdg_decoration_manager_v1 *decoration_manager;

static void benchmark_frame_done(void *data, struct wl_callback *callback, uint32_t time) {
	(void)time;
	*(bool *)data = true;
	wl_callback_destroy(callback);
}

static const struct wl_callback_listener benchmark_frame_listener = {
    .done = benchmark_frame_done,
};

static void registry_global_remove(void *data, struct wl_registry *registry, uint32_t name) {
	(void)data;
	(void)registry;
	(void)name;
}

static void draw_configured_size(void);
static struct wl_buffer *make_buffer(int width, int height);

static void xdg_surface_handle_configure(void *data, struct xdg_surface *xdg_surface,
					 uint32_t serial) {
	xdg_surface_ack_configure(xdg_surface, serial);
	*(bool *)data = true;
	draw_configured_size();
}

static const struct xdg_surface_listener xdg_surface_listener = {
    .configure = xdg_surface_handle_configure,
};

/* NOLINTBEGIN(bugprone-easily-swappable-parameters): fixed by libwayland */
static void xdg_toplevel_handle_configure(void *data, struct xdg_toplevel *xdg_toplevel,
					  int32_t width, int32_t height, struct wl_array *states) {
	/* NOLINTEND(bugprone-easily-swappable-parameters) */
	(void)xdg_toplevel;
	int *child_size = data;
	if (child_size != NULL) {
		child_size[0] = width;
		child_size[1] = height;
	} else {
		configured_width = width;
		configured_height = height;
	}
	bool now = false;
	uint32_t *state;
	wl_array_for_each(state, states) {
		now |= *state == XDG_TOPLEVEL_STATE_SUSPENDED;
	}
	if (now != suspended) {
		suspended = now;
		puts(now ? "suspended" : "resumed");
		fflush(stdout);
	}
}

/* NOLINTBEGIN(bugprone-easily-swappable-parameters): fixed by libwayland */
static void xdg_toplevel_handle_bounds(void *data, struct xdg_toplevel *xdg_toplevel, int32_t width,
				       int32_t height) {
	/* NOLINTEND(bugprone-easily-swappable-parameters) */
	(void)data;
	(void)xdg_toplevel;
	(void)width;
	(void)height;
}

static void xdg_toplevel_handle_capabilities(void *data, struct xdg_toplevel *xdg_toplevel,
					     struct wl_array *capabilities) {
	(void)data;
	(void)xdg_toplevel;
	(void)capabilities;
}

static void xdg_toplevel_handle_close(void *data, struct xdg_toplevel *xdg_toplevel) {
	(void)data;
	(void)xdg_toplevel;
	running = false;
}

static const struct xdg_toplevel_listener xdg_toplevel_listener = {
    .configure = xdg_toplevel_handle_configure,
    .close = xdg_toplevel_handle_close,
    .configure_bounds = xdg_toplevel_handle_bounds,
    .wm_capabilities = xdg_toplevel_handle_capabilities,
};

static void wm_base_ping(void *data, struct xdg_wm_base *base, uint32_t serial) {
	(void)data;
	xdg_wm_base_pong(base, serial);
}

static const struct xdg_wm_base_listener wm_base_listener = {
    .ping = wm_base_ping,
};

/* SHALE_HEADLESS_POINTER: draw at the configured size, and print each enter, leave, release and the
 * place of each press. With the value "maximize" each press also maximizes or restores the window,
 * with "resize" it starts a resize of the bottom right corner. With "lock" the client locks the
 * pointer. */
static void note(const char *event) {
	puts(event);
	fflush(stdout);
}

/* NOLINTBEGIN(bugprone-easily-swappable-parameters): fixed by libwayland */
static void pointer_enter(void *data, struct wl_pointer *pointer, uint32_t serial,
			  struct wl_surface *surface, wl_fixed_t x, wl_fixed_t y) {
	(void)data;
	(void)pointer;
	(void)serial;
	pointer_x = wl_fixed_to_double(x);
	pointer_y = wl_fixed_to_double(y);
	if (surface != NULL) {
		note("enter");
	}
}

static void pointer_leave(void *data, struct wl_pointer *pointer, uint32_t serial,
			  struct wl_surface *surface) {
	(void)data;
	(void)pointer;
	(void)serial;
	(void)surface;
	note("leave");
}

static void pointer_motion(void *data, struct wl_pointer *pointer, uint32_t time, wl_fixed_t x,
			   wl_fixed_t y) {
	pointer_enter(data, pointer, time, NULL, x, y);
}

static struct xdg_popup *menu;
static struct xdg_surface *menu_xdg;
static struct wl_surface *menu_surface;

static void menu_configure(void *data, struct xdg_surface *xdg, uint32_t serial) {
	(void)data;
	xdg_surface_ack_configure(xdg, serial);
	wl_surface_attach(menu_surface, make_buffer(40, 40), 0, 0);
	wl_surface_commit(menu_surface);
	wl_display_roundtrip(wl_proxy_get_display((struct wl_proxy *)xdg));
	note("menu");
}

static const struct xdg_surface_listener menu_xdg_listener = {.configure = menu_configure};

static void menu_place(void *data, struct xdg_popup *popup, int32_t x, int32_t y, int32_t w,
		       int32_t h) {
	(void)data, (void)popup, (void)x, (void)y, (void)w, (void)h;
}

static void menu_done(void *data, struct xdg_popup *popup) {
	(void)data;
	xdg_popup_destroy(popup);
	xdg_surface_destroy(menu_xdg);
	wl_surface_destroy(menu_surface);
	menu = NULL;
	note("menu closed");
}

static const struct xdg_popup_listener menu_listener = {.configure = menu_place,
							.popup_done = menu_done};

/* A 40x40 menu with a grab, in the corner of the window; it closes when the compositor says so. */
static void menu_open(uint32_t serial) {
	struct xdg_positioner *positioner = xdg_wm_base_create_positioner(wm_base);
	xdg_positioner_set_size(positioner, 40, 40);
	xdg_positioner_set_anchor_rect(positioner, 0, 0, 1, 1);
	xdg_positioner_set_anchor(positioner, XDG_POSITIONER_ANCHOR_TOP_LEFT);
	xdg_positioner_set_gravity(positioner, XDG_POSITIONER_GRAVITY_BOTTOM_RIGHT);
	menu_surface = wl_compositor_create_surface(compositor);
	menu_xdg = xdg_wm_base_get_xdg_surface(wm_base, menu_surface);
	xdg_surface_add_listener(menu_xdg, &menu_xdg_listener, NULL);
	menu = xdg_surface_get_popup(menu_xdg, resizing_xdg, positioner);
	xdg_popup_add_listener(menu, &menu_listener, NULL);
	xdg_popup_grab(menu, seat, serial);
	xdg_positioner_destroy(positioner);
	wl_surface_commit(menu_surface);
}

static void pointer_button(void *data, struct wl_pointer *pointer, uint32_t serial, uint32_t time,
			   uint32_t button, uint32_t state) {
	(void)data;
	(void)pointer;
	(void)time;
	(void)button;
	if (state == WL_POINTER_BUTTON_STATE_PRESSED) {
		printf("press %g %g\n", pointer_x, pointer_y);
		fflush(stdout);
		static bool maximized;
		if (strcmp(pointer_action, "resize") == 0) {
			xdg_toplevel_resize(resizing_toplevel, seat, serial,
					    XDG_TOPLEVEL_RESIZE_EDGE_BOTTOM_RIGHT);
		} else if (strcmp(pointer_action, "maximize") == 0) {
			maximized = !maximized;
			(maximized ? xdg_toplevel_set_maximized
				   : xdg_toplevel_unset_maximized)(resizing_toplevel);
		} else if (strcmp(pointer_action, "menu") == 0 && menu == NULL) {
			menu_open(serial);
		}
	} else {
		note("release");
	}
}

static void pointer_axis(void *data, struct wl_pointer *pointer, uint32_t time, uint32_t axis,
			 wl_fixed_t value) {
	(void)data;
	(void)pointer;
	(void)time;
	(void)axis;
	(void)value;
}
/* NOLINTEND(bugprone-easily-swappable-parameters) */

static void pointer_locked(void *data, struct zwp_locked_pointer_v1 *lock) {
	(void)data;
	(void)lock;
	note("locked");
}

static void pointer_unlocked(void *data, struct zwp_locked_pointer_v1 *lock) {
	(void)data;
	(void)lock;
	note("unlocked");
}

static const struct zwp_locked_pointer_v1_listener lock_listener = {
    .locked = pointer_locked,
    .unlocked = pointer_unlocked,
};

static const struct wl_pointer_listener pointer_listener = {
    .enter = pointer_enter,
    .leave = pointer_leave,
    .motion = pointer_motion,
    .button = pointer_button,
    .axis = pointer_axis,
};

static void registry_global(void *data, struct wl_registry *registry, uint32_t name,
			    const char *interface, uint32_t version) {
	(void)data;
	if (strcmp(interface, wl_subcompositor_interface.name) == 0) {
		subcompositor = wl_registry_bind(registry, name, &wl_subcompositor_interface, 1);
	} else if (strcmp(interface, wl_compositor_interface.name) == 0) {
		compositor = wl_registry_bind(registry, name, &wl_compositor_interface, 4);
	} else if (strcmp(interface, xdg_wm_base_interface.name) == 0) {
		/* Version 6 has the suspended state. */
		wm_base = wl_registry_bind(registry, name, &xdg_wm_base_interface,
					   version < 6 ? version : 6);
		xdg_wm_base_add_listener(wm_base, &wm_base_listener, NULL);
	} else if (strcmp(interface, wl_shm_interface.name) == 0) {
		shm = wl_registry_bind(registry, name, &wl_shm_interface, 1);
	} else if (strcmp(interface, wl_seat_interface.name) == 0 && pointer_action != NULL) {
		seat = wl_registry_bind(registry, name, &wl_seat_interface, 1);
		seat_pointer = wl_seat_get_pointer(seat);
		wl_pointer_add_listener(seat_pointer, &pointer_listener, NULL);
		wl_seat_get_keyboard(seat); /* WAYLAND_DEBUG shows its events */
	} else if (strcmp(interface, zwp_pointer_constraints_v1_interface.name) == 0) {
		constraints =
		    wl_registry_bind(registry, name, &zwp_pointer_constraints_v1_interface, 1);
	} else if (strcmp(interface, zxdg_decoration_manager_v1_interface.name) == 0) {
		decoration_manager =
		    wl_registry_bind(registry, name, &zxdg_decoration_manager_v1_interface, 1);
	}
}

static const struct wl_registry_listener registry_listener = {
    .global = registry_global,
    .global_remove = registry_global_remove,
};

struct benchmark_buffer {
	struct wl_buffer *buffer;
	uint32_t *pixels;
	size_t size;
	bool released;
};

static void benchmark_buffer_released(void *data, struct wl_buffer *buffer) {
	(void)buffer;
	((struct benchmark_buffer *)data)->released = true;
}

static const struct wl_buffer_listener benchmark_buffer_listener = {
    .release = benchmark_buffer_released,
};

static void benchmark_buffer_init(struct benchmark_buffer *buffer, int w, int h) {
	buffer->size = (size_t)w * h * sizeof(uint32_t);
	int fd = memfd_create("shale-benchmark-buffer", 0);
	if (fd < 0 || ftruncate(fd, (off_t)buffer->size) < 0) {
		exit(1);
	}
	buffer->pixels = mmap(NULL, buffer->size, PROT_READ | PROT_WRITE, MAP_SHARED, fd, 0);
	if (buffer->pixels == MAP_FAILED) {
		exit(1);
	}
	for (int i = 0; i < w * h; i++) {
		buffer->pixels[i] = 0xff204060;
	}
	struct wl_shm_pool *pool = wl_shm_create_pool(shm, fd, (int32_t)buffer->size);
	buffer->buffer = wl_shm_pool_create_buffer(pool, 0, w, h, w * 4, WL_SHM_FORMAT_ARGB8888);
	wl_shm_pool_destroy(pool);
	close(fd);
	buffer->released = true;
	wl_buffer_add_listener(buffer->buffer, &benchmark_buffer_listener, buffer);
}

static struct wl_buffer *make_buffer(int w, int h) {
	int stride = w * 4;
	int size = stride * h;

	int fd = memfd_create("shale-test-buffer", 0);
	ftruncate(fd, size);
	uint8_t *data = mmap(NULL, size, PROT_READ | PROT_WRITE, MAP_SHARED, fd, 0);
	/* SHALE_HEADLESS_COLOR=RRGGBB tells windows apart in captures. */
	const char *color = getenv("SHALE_HEADLESS_COLOR");
	if (color != NULL && strlen(color) == 6) {
		uint32_t rgb = (uint32_t)strtoul(color, NULL, 16);
		uint32_t *px = (uint32_t *)data;
		for (int i = 0; i < w * h; i++) {
			px[i] = 0xff000000u | rgb;
		}
	} else {
		memset(data, 0x80, size);
	}
	munmap(data, size);

	struct wl_shm_pool *pool = wl_shm_create_pool(shm, fd, size);
	struct wl_buffer *buffer = wl_shm_pool_create_buffer(pool, 0, w, h, stride,
							     getenv("SHALE_HEADLESS_OPAQUE") != NULL
								 ? WL_SHM_FORMAT_XRGB8888
								 : WL_SHM_FORMAT_ARGB8888);
	wl_shm_pool_destroy(pool);
	close(fd);
	return buffer;
}

static void draw_configured_size(void) {
	static int width, height;
	static struct wl_buffer *drawn;
	if (getenv("SHALE_HEADLESS_CELLS") != NULL) { /* as a terminal with cells of 9 px */
		configured_width -= configured_width % 9;
		configured_height -= configured_height % 9;
	}
	if (resizing_surface == NULL || configured_width <= 0 || configured_height <= 0 ||
	    (configured_width == width && configured_height == height)) {
		return;
	}
	width = configured_width;
	height = configured_height;
	struct wl_buffer *old = drawn;
	drawn = make_buffer(width, height);
	wl_surface_attach(resizing_surface, drawn, 0, 0);
	wl_surface_damage(resizing_surface, 0, 0, width, height);
	wl_surface_commit(resizing_surface);
	if (old != NULL) {
		wl_buffer_destroy(old);
	}
	wl_display_flush(wl_proxy_get_display((struct wl_proxy *)resizing_surface));
	printf("size %d %d\n", width, height);
	fflush(stdout);
}

int main(void) {
	struct wl_display *display = wl_display_connect(NULL);
	if (display == NULL) {
		fprintf(stderr, "headless_client: failed to connect to Wayland display\n");
		return 1;
	}

	pointer_action = getenv("SHALE_HEADLESS_POINTER");
	struct wl_registry *registry = wl_display_get_registry(display);
	wl_registry_add_listener(registry, &registry_listener, NULL);
	wl_display_roundtrip(display);

	if (compositor == NULL || wm_base == NULL || shm == NULL) {
		fprintf(stderr, "headless_client: missing compositor/xdg_wm_base/wl_shm\n");
		return 1;
	}

	pointer_log_start(display);
	struct wl_surface *surface = wl_compositor_create_surface(compositor);
	struct xdg_surface *xdg_surface = xdg_wm_base_get_xdg_surface(wm_base, surface);
	xdg_surface_add_listener(xdg_surface, &xdg_surface_listener, &configured);
	struct xdg_toplevel *toplevel = xdg_surface_get_toplevel(xdg_surface);
	xdg_toplevel_add_listener(toplevel, &xdg_toplevel_listener, NULL);
	/* As real applications do; a client that is killed leaves it to the compositor
	 * (shale-wkgf). */
	struct zxdg_toplevel_decoration_v1 *decoration = NULL;
	if (decoration_manager != NULL) {
		decoration = zxdg_decoration_manager_v1_get_toplevel_decoration(decoration_manager,
										toplevel);
	}
	const char *title = getenv("SHALE_HEADLESS_TITLE");
	const char *app_id = getenv("SHALE_HEADLESS_APP_ID");
	xdg_toplevel_set_title(toplevel, title != NULL ? title : "shale-contract-test");
	if (app_id != NULL) {
		xdg_toplevel_set_app_id(toplevel, app_id);
	}

	wl_surface_commit(surface);
	while (!configured) {
		wl_display_dispatch(display);
	}

	int buffer_width = 100, buffer_height = 100;
	bool benchmark = getenv("SHALE_HEADLESS_BENCHMARK") != NULL;
	if (benchmark) {
		buffer_width = 1920;
		buffer_height = 1080;
		const char *size = getenv("SHALE_HEADLESS_BENCH_SIZE");
		if (size != NULL && (sscanf(size, "%dx%d", &buffer_width, &buffer_height) != 2 ||
				     buffer_width < 128 || buffer_height < 128 ||
				     buffer_width > 4096 || buffer_height > 4096)) {
			return 1;
		}
	}
	struct wl_buffer *buffer = make_buffer(buffer_width, buffer_height);
	if (pointer_action != NULL) {
		resizing_surface = surface;
		resizing_xdg = xdg_surface;
		resizing_toplevel = toplevel;
		if (configured_width <= 0 || configured_height <= 0) { /* its own choice */
			configured_width = buffer_width;
			configured_height = buffer_height;
		}
		draw_configured_size();
	} else {
		wl_surface_attach(surface, buffer, 0, 0);
		wl_surface_damage(surface, 0, 0, 100, 100);
		wl_surface_commit(surface);
	}
	wl_display_roundtrip(display);

	printf("mapped\n");
	fflush(stdout);
	if (pointer_action != NULL) {
		draw_configured_size();
		if (strcmp(pointer_action, "lock") == 0) {
			zwp_locked_pointer_v1_add_listener(
			    zwp_pointer_constraints_v1_lock_pointer(
				constraints, surface, seat_pointer, NULL,
				ZWP_POINTER_CONSTRAINTS_V1_LIFETIME_PERSISTENT),
			    &lock_listener, NULL);
		}
	}

	/* Opt-in workloads for the blur and capture tests. "frames" reuses
	 * unchanged pixels; "animate" alternates release-synchronized buffers and
	 * stops while the window is suspended, as browsers do.
	 * Frame callbacks keep both workloads paced by the compositor. */
	if (benchmark) {
		struct benchmark_buffer dynamic[2] = {0};
		unsigned animation_frame = 0;
		struct wl_surface *painted = surface;
		/* on a desynchronized subsurface */
		if (getenv("SHALE_HEADLESS_BENCH_SUB") != NULL) {
			painted = wl_compositor_create_surface(compositor);
			wl_subsurface_set_desync(
			    wl_subcompositor_get_subsurface(subcompositor, painted, surface));
			wl_surface_commit(surface);
		}
		char command[64];
		while (fgets(command, sizeof(command), stdin) != NULL) {
			int frames, full;
			bool animate = strncmp(command, "animate ", 8) == 0;
			if (sscanf(command, animate ? "animate %d %d" : "frames %d %d", &frames,
				   &full) != 2 ||
			    frames < 1 || frames > 10000) {
				break;
			}
			if (animate && dynamic[0].buffer == NULL) {
				for (int i = 0; i < 2; i++) {
					benchmark_buffer_init(&dynamic[i], buffer_width,
							      buffer_height);
				}
			}
			for (int i = 0; i < frames; i++) {
				int x = full ? 0 : animate ? buffer_width / 2 - 64 : 100;
				int y = full ? 0 : animate ? buffer_height / 2 - 64 : 80;
				int w = full ? buffer_width : animate ? 128 : 8;
				int h = full ? buffer_height : animate ? 128 : 16;
				struct wl_buffer *next_buffer = buffer;
				if (animate) {
					struct benchmark_buffer *next =
					    &dynamic[animation_frame % 2];
					while (!next->released || suspended) {
						if (wl_display_dispatch(display) < 0) {
							return 1;
						}
					}
					for (int py = y; py < y + h; py++) {
						for (int px = x; px < x + w; px++) {
							bool checker = (px / 8 + py / 8) & 1;
							next->pixels[py * buffer_width + px] =
							    animation_frame & 1
								? (checker ? 0xffe0a060
									   : 0xffc08040)
								: (checker ? 0xff204060
									   : 0xff406080);
						}
					}
					next->released = false;
					next_buffer = next->buffer;
					animation_frame++;
				}
				bool done = false;
				struct wl_callback *callback = wl_surface_frame(painted);
				wl_callback_add_listener(callback, &benchmark_frame_listener,
							 &done);
				wl_surface_attach(painted, next_buffer, 0, 0);
				wl_surface_damage_buffer(painted, x, y, w, h);
				wl_surface_commit(painted);
				while (!done) {
					if (wl_display_dispatch(display) < 0) {
						return 1;
					}
				}
			}
			printf("%s done %d\n", animate ? "animate" : "frames", frames);
			fflush(stdout);
		}
		wl_surface_attach(surface, NULL, 0, 0);
		wl_surface_commit(surface);
		wl_display_roundtrip(display);
		for (int i = 0; i < 2; i++) {
			if (dynamic[i].buffer != NULL) {
				wl_buffer_destroy(dynamic[i].buffer);
				munmap(dynamic[i].pixels, dynamic[i].size);
			}
		}
		running = false;
	}

	/* SHALE_HEADLESS_PAINT: each line on stdin, "root RRGGBB" or "sub RRGGBB", paints the
	 * window or a desynchronized subsurface, and waits for the frame callback as a video player
	 * does. */
	if (getenv("SHALE_HEADLESS_PAINT") != NULL) {
		struct wl_surface *sub = wl_compositor_create_surface(compositor);
		struct wl_subsurface *sub_role =
		    wl_subcompositor_get_subsurface(subcompositor, sub, surface);
		wl_subsurface_set_desync(sub_role);
		wl_surface_commit(surface);
		wl_display_roundtrip(display);
		printf("ready\n");
		fflush(stdout);
		char target[8], color[8], line[32];
		while (fgets(line, sizeof(line), stdin) != NULL &&
		       sscanf(line, "%7s %7s", target, color) == 2) {
			setenv("SHALE_HEADLESS_COLOR", color, 1);
			struct wl_surface *painted = strcmp(target, "sub") == 0 ? sub : surface;
			bool done = false;
			wl_callback_add_listener(wl_surface_frame(painted),
						 &benchmark_frame_listener, &done);
			wl_surface_attach(painted, make_buffer(100, 100), 0, 0);
			wl_surface_damage(painted, 0, 0, 100, 100);
			wl_surface_commit(painted);
			while (!done && wl_display_dispatch(display) >= 0) {
			}
			printf("painted %s\n", color);
			fflush(stdout);
		}
	}

	const char *recommit_after = getenv("SHALE_HEADLESS_RECOMMIT_AFTER_MS");
	if (recommit_after != NULL) {
		int ms = atoi(recommit_after);
		if (ms > 0) {
			struct timespec ts = {.tv_sec = ms / 1000,
					      .tv_nsec = (long)(ms % 1000) * 1000000L};
			nanosleep(&ts, NULL);
		}
		wl_surface_attach(surface, buffer, 0, 0);
		wl_surface_damage(surface, 0, 0, 100, 100);
		wl_surface_commit(surface);
		wl_display_roundtrip(display);
		printf("recommitted\n");
		fflush(stdout);
	}

	const char *resize_after = getenv("SHALE_HEADLESS_RESIZE_AFTER_MS");
	if (resize_after != NULL) {
		int ms = atoi(resize_after);
		if (ms > 0) {
			struct timespec ts = {.tv_sec = ms / 1000,
					      .tv_nsec = (long)(ms % 1000) * 1000000L};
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

	struct xdg_toplevel *child_toplevel = NULL;
	struct xdg_surface *child_xdg_surface = NULL;
	struct wl_surface *child_surface = NULL;
	struct wl_buffer *child_buffer = NULL;
	/* When the child gets its parent: 1 before its map, "late" after it, "answered" after it
	 * drew at the size of its tile, "wait" when a byte comes on stdin after that. "fits" is
	 * late, and its first frame has the size of its tile, until it may choose. */
	const char *child = getenv("SHALE_HEADLESS_CHILD");
	if (child != NULL) {
		child_surface = wl_compositor_create_surface(compositor);
		child_xdg_surface = xdg_wm_base_get_xdg_surface(wm_base, child_surface);
		xdg_surface_add_listener(child_xdg_surface, &xdg_surface_listener,
					 &child_configured);
		child_toplevel = xdg_surface_get_toplevel(child_xdg_surface);
		static int child_size[2];
		xdg_toplevel_add_listener(child_toplevel, &xdg_toplevel_listener, child_size);
		bool fits = strcmp(child, "fits") == 0;
		xdg_toplevel_set_title(child_toplevel, "shale-contract-test-child");
		bool waits = strcmp(child, "wait") == 0;
		bool answers = waits || strcmp(child, "answered") == 0;
		if (!answers && !fits && strcmp(child, "late") != 0) {
			xdg_toplevel_set_parent(child_toplevel, toplevel);
		}

		child_configured = false;
		wl_surface_commit(child_surface);
		while (!child_configured) {
			wl_display_dispatch(display);
		}

		child_buffer = make_buffer(80, 60);
		wl_surface_attach(child_surface,
				  fits ? make_buffer(child_size[0], child_size[1]) : child_buffer,
				  0, 0);
		wl_surface_damage(child_surface, 0, 0, 80, 60);
		/* Before the commit: the configure after it can come in any later roundtrip. */
		child_configured = false;
		wl_surface_commit(child_surface);
		if (answers) {
			while (!child_configured) {
				wl_display_dispatch(display);
			}
			wl_surface_attach(child_surface, make_buffer(200, 100), 0, 0);
			wl_surface_damage(child_surface, 0, 0, 200, 100);
			wl_surface_commit(child_surface);
			wl_display_roundtrip(display);
		}
		if (waits) {
			printf("child-answered\n");
			fflush(stdout);
			(void)getchar();
		}
		xdg_toplevel_set_parent(child_toplevel, toplevel);
		wl_display_roundtrip(display);
		if (fits) {
			while (child_size[0] != 0) {
				wl_display_dispatch(display);
			}
			wl_surface_attach(child_surface, child_buffer, 0, 0);
			wl_surface_damage(child_surface, 0, 0, 80, 60);
			wl_surface_commit(child_surface);
			wl_display_roundtrip(display);
		}

		printf("child-mapped\n");
		fflush(stdout);

		/* The child takes another size of its own, after it has the first one. */
		int child_width, child_height;
		const char *child_resize = getenv("SHALE_HEADLESS_CHILD_RESIZE");
		if (child_resize != NULL &&
		    sscanf(child_resize, "%dx%d", &child_width, &child_height) == 2) {
			while (!child_configured) {
				wl_display_dispatch(display);
			}
			struct wl_buffer *resized_buffer = make_buffer(child_width, child_height);
			wl_surface_attach(child_surface, resized_buffer, 0, 0);
			wl_surface_damage(child_surface, 0, 0, child_width, child_height);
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
	if (decoration != NULL) {
		zxdg_toplevel_decoration_v1_destroy(decoration);
	}
	xdg_toplevel_destroy(toplevel);
	xdg_surface_destroy(xdg_surface);
	wl_surface_destroy(surface);
	wl_buffer_destroy(buffer);
	wl_display_disconnect(display);
	return 0;
}
