// SPDX-License-Identifier: BSD-2-Clause
#define _GNU_SOURCE
#include <fcntl.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>
#include <unistd.h>
#include <wayland-client.h>

#include "pointer_log.h"
#include "xdg-shell-client-protocol.h"

struct zwlr_layer_shell_v1;
struct zwlr_layer_surface_v1;

static struct wl_compositor *compositor;
static struct wl_subcompositor *subcompositor;
static struct wl_shm *shm;
static struct xdg_wm_base *wm_base;
static struct zwlr_layer_shell_v1 *layer_shell;
static struct wl_output *outputs[8];
static int output_count;
static bool configured;
static bool running = true;
static uint32_t configured_width = 1280;
static uint32_t configured_height = 32;
static uint32_t buffer_color = 0xff204860;

enum zwlr_layer_shell_v1_layer {
	ZWLR_LAYER_SHELL_V1_LAYER_BACKGROUND = 0,
	ZWLR_LAYER_SHELL_V1_LAYER_BOTTOM = 1,
	ZWLR_LAYER_SHELL_V1_LAYER_TOP = 2,
	ZWLR_LAYER_SHELL_V1_LAYER_OVERLAY = 3,
};

enum zwlr_layer_surface_v1_anchor {
	ZWLR_LAYER_SURFACE_V1_ANCHOR_TOP = 1,
	ZWLR_LAYER_SURFACE_V1_ANCHOR_BOTTOM = 2,
	ZWLR_LAYER_SURFACE_V1_ANCHOR_LEFT = 4,
	ZWLR_LAYER_SURFACE_V1_ANCHOR_RIGHT = 8,
};

static const struct wl_interface zwlr_layer_surface_v1_interface;
static const struct wl_interface *layer_shell_types[] = {
    NULL,
    NULL,
    NULL,
    NULL,
    &zwlr_layer_surface_v1_interface,
    &wl_surface_interface,
    &wl_output_interface,
    NULL,
    NULL,
};
static const struct wl_message zwlr_layer_shell_v1_requests[] = {
    {"get_layer_surface", "no?ous", layer_shell_types + 4},
    {"destroy", "3", layer_shell_types + 0},
};
const struct wl_interface zwlr_layer_shell_v1_interface = {
    "zwlr_layer_shell_v1", 5, 2, zwlr_layer_shell_v1_requests, 0, NULL,
};
static const struct wl_message zwlr_layer_surface_v1_requests[] = {
    {"set_size", "uu", layer_shell_types + 0},
    {"set_anchor", "u", layer_shell_types + 0},
    {"set_exclusive_zone", "i", layer_shell_types + 0},
    {"set_margin", "iiii", layer_shell_types + 0},
    {"set_keyboard_interactivity", "u", layer_shell_types + 0},
    {"get_popup", "o", layer_shell_types + 0},
    {"ack_configure", "u", layer_shell_types + 0},
    {"destroy", "", layer_shell_types + 0},
    {"set_layer", "2u", layer_shell_types + 0},
    {"set_exclusive_edge", "5u", layer_shell_types + 0},
};
static const struct wl_message zwlr_layer_surface_v1_events[] = {
    {"configure", "uuu", layer_shell_types + 0},
    {"closed", "", layer_shell_types + 0},
};
static const struct wl_interface zwlr_layer_surface_v1_interface = {
    "zwlr_layer_surface_v1", 5, 10, zwlr_layer_surface_v1_requests, 2, zwlr_layer_surface_v1_events,
};

struct zwlr_layer_surface_v1_listener {
	void (*configure)(void *data, struct zwlr_layer_surface_v1 *surface, uint32_t serial,
			  uint32_t width, uint32_t height);
	void (*closed)(void *data, struct zwlr_layer_surface_v1 *surface);
};

static struct zwlr_layer_surface_v1 *
layer_shell_get_layer_surface(struct zwlr_layer_shell_v1 *shell, struct wl_surface *surface,
			      struct wl_output *output, uint32_t layer, const char *namespace) {
	struct wl_proxy *proxy = wl_proxy_marshal_constructor_versioned(
	    (struct wl_proxy *)shell, 0, &zwlr_layer_surface_v1_interface,
	    wl_proxy_get_version((struct wl_proxy *)shell), NULL, surface, output, layer,
	    namespace);
	return (struct zwlr_layer_surface_v1 *)proxy;
}

static void layer_surface_add_listener(struct zwlr_layer_surface_v1 *surface,
				       const struct zwlr_layer_surface_v1_listener *listener,
				       void *data) {
	wl_proxy_add_listener((struct wl_proxy *)surface, (void (**)(void))listener, data);
}

static void layer_surface_ack_configure(struct zwlr_layer_surface_v1 *surface, uint32_t serial) {
	wl_proxy_marshal_flags((struct wl_proxy *)surface, 6, NULL,
			       wl_proxy_get_version((struct wl_proxy *)surface), 0, serial);
}

static void layer_surface_set_size(struct zwlr_layer_surface_v1 *surface, uint32_t width,
				   uint32_t height) {
	wl_proxy_marshal_flags((struct wl_proxy *)surface, 0, NULL,
			       wl_proxy_get_version((struct wl_proxy *)surface), 0, width, height);
}

static void layer_surface_set_anchor(struct zwlr_layer_surface_v1 *surface, uint32_t anchor) {
	wl_proxy_marshal_flags((struct wl_proxy *)surface, 1, NULL,
			       wl_proxy_get_version((struct wl_proxy *)surface), 0, anchor);
}

static void layer_surface_set_exclusive_zone(struct zwlr_layer_surface_v1 *surface, int32_t zone) {
	wl_proxy_marshal_flags((struct wl_proxy *)surface, 2, NULL,
			       wl_proxy_get_version((struct wl_proxy *)surface), 0, zone);
}

static void layer_surface_set_keyboard_exclusive(struct zwlr_layer_surface_v1 *surface) {
	wl_proxy_marshal_flags((struct wl_proxy *)surface, 4, NULL,
			       wl_proxy_get_version((struct wl_proxy *)surface), 0, 1);
}

static void layer_surface_get_popup(struct zwlr_layer_surface_v1 *surface,
				    struct xdg_popup *popup) {
	wl_proxy_marshal_flags((struct wl_proxy *)surface, 5, NULL,
			       wl_proxy_get_version((struct wl_proxy *)surface), 0, popup);
}

static void layer_surface_destroy(struct zwlr_layer_surface_v1 *surface) {
	wl_proxy_marshal_flags((struct wl_proxy *)surface, 7, NULL,
			       wl_proxy_get_version((struct wl_proxy *)surface),
			       WL_MARSHAL_FLAG_DESTROY);
}

static void frame_done(void *data, struct wl_callback *callback, uint32_t time) {
	(void)time;
	*(bool *)data = true;
	wl_callback_destroy(callback);
}

static const struct wl_callback_listener frame_listener = {
    .done = frame_done,
};

static void registry_global_remove(void *data, struct wl_registry *registry, uint32_t name) {
	(void)data;
	(void)registry;
	(void)name;
}

/* NOLINTBEGIN(bugprone-easily-swappable-parameters): fixed by libwayland */
static void layer_surface_configure(void *data, struct zwlr_layer_surface_v1 *layer_surface,
				    uint32_t serial, uint32_t width, uint32_t height) {
	/* NOLINTEND(bugprone-easily-swappable-parameters) */
	(void)data;
	layer_surface_ack_configure(layer_surface, serial);
	configured_width = width > 0 ? width : configured_width;
	configured_height = height > 0 ? height : configured_height;
	configured = true;
}

static void layer_surface_closed(void *data, struct zwlr_layer_surface_v1 *layer_surface) {
	(void)data;
	(void)layer_surface;
	running = false;
}

static const struct zwlr_layer_surface_v1_listener layer_surface_listener = {
    .configure = layer_surface_configure,
    .closed = layer_surface_closed,
};

static void registry_global(void *data, struct wl_registry *registry, uint32_t name,
			    const char *interface, uint32_t version) {
	(void)data;
	if (strcmp(interface, wl_compositor_interface.name) == 0) {
		compositor = wl_registry_bind(registry, name, &wl_compositor_interface, 4);
	} else if (strcmp(interface, wl_subcompositor_interface.name) == 0) {
		subcompositor = wl_registry_bind(registry, name, &wl_subcompositor_interface, 1);
	} else if (strcmp(interface, xdg_wm_base_interface.name) == 0) {
		wm_base = wl_registry_bind(registry, name, &xdg_wm_base_interface, 1);
	} else if (strcmp(interface, wl_shm_interface.name) == 0) {
		shm = wl_registry_bind(registry, name, &wl_shm_interface, 1);
	} else if (strcmp(interface, wl_output_interface.name) == 0) {
		if (output_count < (int)(sizeof(outputs) / sizeof(outputs[0]))) {
			outputs[output_count++] =
			    wl_registry_bind(registry, name, &wl_output_interface, 4);
		}
	} else if (strcmp(interface, zwlr_layer_shell_v1_interface.name) == 0) {
		uint32_t bind_version = version < 4 ? version : 4;
		layer_shell =
		    wl_registry_bind(registry, name, &zwlr_layer_shell_v1_interface, bind_version);
	}
}

static const struct wl_registry_listener registry_listener = {
    .global = registry_global,
    .global_remove = registry_global_remove,
};

static struct wl_buffer *make_buffer(int w, int h) {
	int stride = w * 4;
	int size = stride * h;
	int fd = memfd_create("shale-layer-test-buffer", 0);
	if (fd < 0 || ftruncate(fd, size) != 0) {
		if (fd >= 0) {
			close(fd);
		}
		return NULL;
	}
	uint32_t *data = mmap(NULL, size, PROT_READ | PROT_WRITE, MAP_SHARED, fd, 0);
	if (data == MAP_FAILED) {
		close(fd);
		return NULL;
	}
	for (int i = 0; i < w * h; i++) {
		data[i] = buffer_color;
	}
	munmap(data, size);

	struct wl_shm_pool *pool = wl_shm_create_pool(shm, fd, size);
	struct wl_buffer *buffer =
	    wl_shm_pool_create_buffer(pool, 0, w, h, stride, WL_SHM_FORMAT_ARGB8888);
	wl_shm_pool_destroy(pool);
	close(fd);
	return buffer;
}

static void popup_configure(void *data, struct xdg_surface *xdg, uint32_t serial) {
	xdg_surface_ack_configure(xdg, serial);
	wl_surface_attach(data, make_buffer(16, 16), 0, 0);
	wl_surface_commit(data);
}

static const struct xdg_surface_listener popup_listener = {.configure = popup_configure};

/* A 16x16 popup with its middle at x, y; the popup has no parent until get_popup assigns one. */
static void open_popup(struct zwlr_layer_surface_v1 *layer_surface, int x, int y) {
	struct wl_surface *surface = wl_compositor_create_surface(compositor);
	struct xdg_surface *xdg = xdg_wm_base_get_xdg_surface(wm_base, surface);
	xdg_surface_add_listener(xdg, &popup_listener, surface);
	struct xdg_positioner *positioner = xdg_wm_base_create_positioner(wm_base);
	xdg_positioner_set_size(positioner, 16, 16);
	xdg_positioner_set_anchor_rect(positioner, x, y, 1, 1);
	struct xdg_popup *popup = xdg_surface_get_popup(xdg, NULL, positioner);
	layer_surface_get_popup(layer_surface, popup);
	wl_surface_commit(surface);
}

int main(void) {
	struct wl_display *display = wl_display_connect(NULL);
	if (display == NULL) {
		fprintf(stderr, "layer_shell_client: failed to connect to "
				"Wayland display\n");
		return 1;
	}

	struct wl_registry *registry = wl_display_get_registry(display);
	wl_registry_add_listener(registry, &registry_listener, NULL);
	wl_display_roundtrip(display);
	if (compositor == NULL || shm == NULL || layer_shell == NULL) {
		fprintf(stderr, "layer_shell_client: missing "
				"compositor/wl_shm/layer_shell\n");
		return 1;
	}

	const char *output_index_env = getenv("SHALE_LAYER_OUTPUT_INDEX");
	long output_index = -1;
	if (output_index_env != NULL) {
		char *end = NULL;
		output_index = strtol(output_index_env, &end, 10);
		if (end == output_index_env || *end != '\0' || output_index < 0 ||
		    output_index >= output_count ||
		    output_index >= (long)(sizeof(outputs) / sizeof(outputs[0]))) {
			fprintf(stderr, "layer_shell_client: bad "
					"SHALE_LAYER_OUTPUT_INDEX\n");
			return 1;
		}
	}
	struct wl_output *output = output_index >= 0 ? outputs[output_index] : NULL;

	pointer_log_start(display);
	struct wl_surface *surface = wl_compositor_create_surface(compositor);
	if (surface == NULL) {
		fprintf(stderr, "layer_shell_client: failed to create surface\n");
		return 1;
	}
	enum zwlr_layer_shell_v1_layer layer = ZWLR_LAYER_SHELL_V1_LAYER_TOP;
	const char *layer_env = getenv("SHALE_LAYER_LAYER");
	if (layer_env != NULL) {
		static const char *const names[] = {"background", "bottom", "top", "overlay"};
		int found = -1;
		for (int i = 0; i < 4; i++) {
			if (strcmp(layer_env, names[i]) == 0) {
				found = i;
			}
		}
		if (found < 0) {
			fprintf(stderr, "layer_shell_client: bad SHALE_LAYER_LAYER\n");
			return 1;
		}
		layer = (enum zwlr_layer_shell_v1_layer)found;
	}
	const char *height_env = getenv("SHALE_LAYER_HEIGHT");
	uint32_t height = 32;
	if (height_env != NULL) {
		char *end = NULL;
		long parsed = strtol(height_env, &end, 10);
		if (end == height_env || *end != '\0' || parsed <= 0) {
			fprintf(stderr, "layer_shell_client: bad SHALE_LAYER_HEIGHT\n");
			return 1;
		}
		height = (uint32_t)parsed;
	}

	/* SHALE_LAYER_EMPTY_COMMITS=N: recommit N times, no new buffer (blur_cache_commits.sh). */
	const char *empty_commits = getenv("SHALE_LAYER_EMPTY_COMMITS");
	/* SHALE_LAYER_FRAMES: fill the output and draw frames on command (blur_cache_commits.sh).
	 */
	bool frame_mode = getenv("SHALE_LAYER_FRAMES") != NULL;
	uint32_t anchor = ZWLR_LAYER_SURFACE_V1_ANCHOR_TOP | ZWLR_LAYER_SURFACE_V1_ANCHOR_LEFT |
			  ZWLR_LAYER_SURFACE_V1_ANCHOR_RIGHT;
	int32_t zone = (int32_t)height;
	if (frame_mode) {
		anchor |= ZWLR_LAYER_SURFACE_V1_ANCHOR_BOTTOM;
		height = 0;
		zone = -1;
	}
	struct zwlr_layer_surface_v1 *layer_surface =
	    layer_shell_get_layer_surface(layer_shell, surface, output, layer, "shale-layer-smoke");
	layer_surface_add_listener(layer_surface, &layer_surface_listener, NULL);
	layer_surface_set_size(layer_surface, 0, height);
	layer_surface_set_anchor(layer_surface, anchor);
	layer_surface_set_exclusive_zone(layer_surface, zone);
	/* SHALE_LAYER_KEYBOARD: take the keyboard, as a launcher does (x11_stack_contract.py). */
	if (getenv("SHALE_LAYER_KEYBOARD") != NULL) {
		layer_surface_set_keyboard_exclusive(layer_surface);
	}
	wl_surface_commit(surface);

	while (!configured && wl_display_dispatch(display) != -1) {
	}
	if (!configured) {
		fprintf(stderr, "layer_shell_client: never configured\n");
		return 1;
	}

	struct wl_buffer *buffer = make_buffer((int)configured_width, (int)configured_height);
	if (buffer == NULL) {
		fprintf(stderr, "layer_shell_client: failed to create buffer\n");
		return 1;
	}
	if (getenv("SHALE_LAYER_NULL_PARENT_POPUP") != NULL) {
		if (wm_base == NULL) {
			fprintf(stderr, "layer_shell_client: no xdg_wm_base\n");
			return 1;
		}
		open_popup(layer_surface, 0, 0);
	}

	if (getenv("SHALE_LAYER_SUBSURFACE") != NULL && subcompositor != NULL) {
		/* Green, 320x60 at 320,80, with a buffer of twice that size. */
		struct wl_surface *child = wl_compositor_create_surface(compositor);
		struct wl_subsurface *sub =
		    wl_subcompositor_get_subsurface(subcompositor, child, surface);
		wl_subsurface_set_position(sub, 320, 80);
		wl_surface_set_buffer_scale(child, 2);
		buffer_color = 0xff00ff00;
		wl_surface_attach(child, make_buffer(640, 120), 0, 0);
		wl_surface_damage(child, 0, 0, 320, 60);
		wl_surface_commit(child);
	}
	wl_surface_attach(surface, buffer, 0, 0);
	wl_surface_damage(surface, 0, 0, (int)configured_width, (int)configured_height);
	wl_surface_commit(surface);
	wl_display_roundtrip(display);
	if (getenv("SHALE_LAYER_POPUP") != NULL) {
		open_popup(layer_surface, 300, 16);
	}
	printf("mapped\n");
	fflush(stdout);
	/* "frames N FULL", as in headless_client.c: N frames, each with an 8x16 or a full damage.
	 */
	int frames, full;
	while (frame_mode && scanf(" frames %d %d", &frames, &full) == 2) {
		for (int i = 0; i < frames; i++) {
			bool done = false;
			wl_callback_add_listener(wl_surface_frame(surface), &frame_listener, &done);
			wl_surface_attach(surface, buffer, 0, 0);
			if (full) {
				wl_surface_damage_buffer(surface, 0, 0, (int)configured_width,
							 (int)configured_height);
			} else {
				wl_surface_damage_buffer(surface, 100, 80, 8, 16);
			}
			wl_surface_commit(surface);
			while (!done && wl_display_dispatch(display) != -1) {
			}
		}
		printf("frames done %d\n", frames);
		fflush(stdout);
	}
	struct wl_buffer *next = NULL;
	if (empty_commits != NULL) {
		/* Each step waits for a line on stdin, so the test reads the counters between them.
		 */
		getchar();
		for (int i = atoi(empty_commits); i > 0; i--) {
			wl_surface_commit(surface);
			wl_display_roundtrip(display);
		}
		printf("empty-done\n");
		fflush(stdout);
		getchar();
		next = make_buffer((int)configured_width, (int)configured_height);
		wl_surface_attach(surface, next, 0, 0);
		wl_surface_damage(surface, 0, 0, (int)configured_width, (int)configured_height);
		wl_surface_commit(surface);
		wl_display_roundtrip(display);
		printf("buffer-done\n");
		fflush(stdout);
	}

	while (running && wl_display_dispatch(display) != -1) {
	}

	wl_surface_attach(surface, NULL, 0, 0);
	wl_surface_commit(surface);
	wl_display_roundtrip(display);
	layer_surface_destroy(layer_surface);
	wl_surface_destroy(surface);
	wl_buffer_destroy(buffer);
	if (next != NULL) {
		wl_buffer_destroy(next);
	}
	wl_display_disconnect(display);
	return 0;
}
