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

#include "ext-foreign-toplevel-list-v1-client-protocol.h"
#include "ext-image-capture-source-v1-client-protocol.h"
#include "ext-image-copy-capture-v1-client-protocol.h"

struct advertised_toplevel {
	struct ext_foreign_toplevel_handle_v1 *handle;
	char *app_id;
	struct advertised_toplevel *next;
};

static struct wl_shm *shm;
static struct wl_output *output;
static struct ext_output_image_capture_source_manager_v1 *output_source_manager;
static struct ext_foreign_toplevel_list_v1 *toplevel_list;
static struct ext_foreign_toplevel_image_capture_source_manager_v1 *foreign_source_manager;
static struct ext_image_copy_capture_manager_v1 *capture_manager;
static struct advertised_toplevel *toplevels;
static uint32_t width, height, shm_format;
static bool have_format, constraints_done, frame_ready, frame_failed;

static void handle_title(void *data, struct ext_foreign_toplevel_handle_v1 *handle,
			 const char *title) {
	(void)data;
	(void)handle;
	(void)title;
}

static void handle_app_id(void *data, struct ext_foreign_toplevel_handle_v1 *handle,
			  const char *app_id) {
	(void)handle;
	struct advertised_toplevel *toplevel = data;
	free(toplevel->app_id);
	toplevel->app_id = strdup(app_id);
}

static void handle_identifier(void *data, struct ext_foreign_toplevel_handle_v1 *handle,
			      const char *identifier) {
	(void)data;
	(void)handle;
	(void)identifier;
}

static void handle_done(void *data, struct ext_foreign_toplevel_handle_v1 *handle) {
	(void)data;
	(void)handle;
}

static void handle_closed(void *data, struct ext_foreign_toplevel_handle_v1 *handle) {
	struct advertised_toplevel *toplevel = data;
	(void)handle;
	toplevel->handle = NULL;
}

static const struct ext_foreign_toplevel_handle_v1_listener toplevel_listener = {
    .closed = handle_closed,
    .done = handle_done,
    .title = handle_title,
    .app_id = handle_app_id,
    .identifier = handle_identifier,
};

static void list_handle_toplevel(void *data, struct ext_foreign_toplevel_list_v1 *list,
				 struct ext_foreign_toplevel_handle_v1 *handle) {
	(void)data;
	(void)list;
	struct advertised_toplevel *toplevel = calloc(1, sizeof(*toplevel));
	if (toplevel == NULL) {
		exit(1);
	}
	toplevel->handle = handle;
	toplevel->next = toplevels;
	toplevels = toplevel;
	ext_foreign_toplevel_handle_v1_add_listener(handle, &toplevel_listener, toplevel);
}

static void list_handle_finished(void *data, struct ext_foreign_toplevel_list_v1 *list) {
	(void)data;
	(void)list;
}

static const struct ext_foreign_toplevel_list_v1_listener list_listener = {
    .toplevel = list_handle_toplevel,
    .finished = list_handle_finished,
};

static void registry_global(void *data, struct wl_registry *registry, uint32_t name,
			    const char *interface, uint32_t version) {
	(void)data;
	(void)version;
	if (!strcmp(interface, "wl_output") && !output) {
		output = wl_registry_bind(registry, name, &wl_output_interface, 1);
	} else if (!strcmp(interface, "ext_output_image_capture_source_manager_v1")) {
		output_source_manager = wl_registry_bind(
		    registry, name, &ext_output_image_capture_source_manager_v1_interface, 1);
	} else if (strcmp(interface, wl_shm_interface.name) == 0) {
		shm = wl_registry_bind(registry, name, &wl_shm_interface, 1);
	} else if (strcmp(interface, ext_foreign_toplevel_list_v1_interface.name) == 0) {
		toplevel_list =
		    wl_registry_bind(registry, name, &ext_foreign_toplevel_list_v1_interface, 1);
		ext_foreign_toplevel_list_v1_add_listener(toplevel_list, &list_listener, NULL);
	} else if (strcmp(interface,
			  ext_foreign_toplevel_image_capture_source_manager_v1_interface.name) ==
		   0) {
		foreign_source_manager = wl_registry_bind(
		    registry, name, &ext_foreign_toplevel_image_capture_source_manager_v1_interface,
		    1);
	} else if (strcmp(interface, ext_image_copy_capture_manager_v1_interface.name) == 0) {
		capture_manager = wl_registry_bind(registry, name,
						   &ext_image_copy_capture_manager_v1_interface, 1);
	}
}

static void registry_global_remove(void *data, struct wl_registry *registry, uint32_t name) {
	(void)data;
	(void)registry;
	(void)name;
}

static const struct wl_registry_listener registry_listener = {
    .global = registry_global,
    .global_remove = registry_global_remove,
};

static void
/* NOLINTBEGIN(bugprone-easily-swappable-parameters): fixed by libwayland */
session_buffer_size(void *data, struct ext_image_copy_capture_session_v1 *session,
		    uint32_t new_width, uint32_t new_height) {
	/* NOLINTEND(bugprone-easily-swappable-parameters) */
	(void)data;
	(void)session;
	width = new_width;
	height = new_height;
}

static void session_shm_format(void *data, struct ext_image_copy_capture_session_v1 *session,
			       uint32_t format) {
	(void)data;
	(void)session;
	if (!have_format) {
		shm_format = format;
		have_format = true;
	}
}

static void session_dmabuf_device(void *data, struct ext_image_copy_capture_session_v1 *session,
				  struct wl_array *device) {
	(void)data;
	(void)session;
	(void)device;
}

static void session_dmabuf_format(void *data, struct ext_image_copy_capture_session_v1 *session,
				  uint32_t format, struct wl_array *modifiers) {
	(void)data;
	(void)session;
	(void)format;
	(void)modifiers;
}

static void session_done(void *data, struct ext_image_copy_capture_session_v1 *session) {
	(void)data;
	(void)session;
	constraints_done = true;
}

static void session_stopped(void *data, struct ext_image_copy_capture_session_v1 *session) {
	(void)data;
	(void)session;
	frame_failed = true;
}

static const struct ext_image_copy_capture_session_v1_listener session_listener = {
    .buffer_size = session_buffer_size,
    .shm_format = session_shm_format,
    .dmabuf_device = session_dmabuf_device,
    .dmabuf_format = session_dmabuf_format,
    .done = session_done,
    .stopped = session_stopped,
};

static void frame_transform(void *data, struct ext_image_copy_capture_frame_v1 *frame,
			    uint32_t transform) {
	(void)data;
	(void)frame;
	(void)transform;
}

/* NOLINTBEGIN(bugprone-easily-swappable-parameters): fixed by libwayland */
static void frame_damage(void *data, struct ext_image_copy_capture_frame_v1 *frame, int32_t x,
			 int32_t y, int32_t damage_width, int32_t damage_height) {
	/* NOLINTEND(bugprone-easily-swappable-parameters) */
	(void)data;
	(void)frame;
	(void)x;
	(void)y;
	(void)damage_width;
	(void)damage_height;
}

/* NOLINTBEGIN(bugprone-easily-swappable-parameters): fixed by libwayland */
static void frame_presentation_time(void *data, struct ext_image_copy_capture_frame_v1 *frame,
				    uint32_t tv_sec_hi, uint32_t tv_sec_lo, uint32_t tv_nsec) {
	/* NOLINTEND(bugprone-easily-swappable-parameters) */
	(void)data;
	(void)frame;
	(void)tv_sec_hi;
	(void)tv_sec_lo;
	(void)tv_nsec;
}

static void frame_handle_ready(void *data, struct ext_image_copy_capture_frame_v1 *frame) {
	(void)data;
	(void)frame;
	frame_ready = true;
}

static void frame_handle_failed(void *data, struct ext_image_copy_capture_frame_v1 *frame,
				uint32_t reason) {
	(void)data;
	(void)frame;
	fprintf(stderr, "ext_image_copy_client: frame failed (%u)\n", reason);
	frame_failed = true;
}

static const struct ext_image_copy_capture_frame_v1_listener frame_listener = {
    .transform = frame_transform,
    .damage = frame_damage,
    .presentation_time = frame_presentation_time,
    .ready = frame_handle_ready,
    .failed = frame_handle_failed,
};

static struct wl_buffer *make_buffer(size_t size, int *fd_out, uint32_t stride,
				     uint8_t **pixels_out) {
	int fd = memfd_create("shale-ext-capture", 0);
	if (fd < 0 || ftruncate(fd, (off_t)size) != 0) {
		return NULL;
	}
	uint8_t *pixels = mmap(NULL, size, PROT_READ | PROT_WRITE, MAP_SHARED, fd, 0);
	if (pixels == MAP_FAILED) {
		close(fd);
		return NULL;
	}
	memset(pixels, 0, size);
	struct wl_shm_pool *pool = wl_shm_create_pool(shm, fd, (int32_t)size);
	struct wl_buffer *buffer = wl_shm_pool_create_buffer(
	    pool, 0, (int32_t)width, (int32_t)height, (int32_t)stride, shm_format);
	wl_shm_pool_destroy(pool);
	*fd_out = fd;
	*pixels_out = pixels;
	return buffer;
}

int main(int argc, char **argv) {
	bool capture_output = argc > 1 && !strcmp(argv[1], "--output");
	const char *want_app_id = argc > 1 ? argv[1] : NULL;
	struct wl_display *display = wl_display_connect(NULL);
	if (display == NULL) {
		fprintf(stderr, "ext_image_copy_client: cannot connect\n");
		return 1;
	}
	struct wl_registry *registry = wl_display_get_registry(display);
	wl_registry_add_listener(registry, &registry_listener, NULL);
	wl_display_roundtrip(display);
	wl_display_roundtrip(display);

	if (shm == NULL || toplevel_list == NULL || foreign_source_manager == NULL ||
	    capture_manager == NULL) {
		fprintf(stderr, "ext_image_copy_client: missing capture globals\n");
		return 1;
	}

	struct advertised_toplevel *target = NULL;
	for (struct advertised_toplevel *candidate = toplevels; candidate != NULL;
	     candidate = candidate->next) {
		if (candidate->handle != NULL &&
		    (want_app_id == NULL ||
		     (candidate->app_id != NULL && strcmp(candidate->app_id, want_app_id) == 0))) {
			target = candidate;
			break;
		}
	}
	if (target == NULL && !capture_output) {
		fprintf(stderr, "ext_image_copy_client: target not found\n");
		return 1;
	}

	if (capture_output && (!output || !output_source_manager)) {
		return 1;
	}
	struct ext_image_capture_source_v1 *source =
	    capture_output ? ext_output_image_capture_source_manager_v1_create_source(
				 output_source_manager, output)
			   : ext_foreign_toplevel_image_capture_source_manager_v1_create_source(
				 foreign_source_manager, target->handle);
	struct ext_image_copy_capture_session_v1 *session =
	    ext_image_copy_capture_manager_v1_create_session(capture_manager, source, 0);
	ext_image_copy_capture_session_v1_add_listener(session, &session_listener, NULL);
	while (!constraints_done && !frame_failed) {
		if (wl_display_dispatch(display) == -1) {
			return 1;
		}
	}
	if (frame_failed || width == 0 || height == 0 || !have_format) {
		fprintf(stderr,
			"ext_image_copy_client: invalid constraints "
			"(size=%ux%u shm-format=%s stopped=%s)\n",
			width, height, have_format ? "yes" : "no", frame_failed ? "yes" : "no");
		return 2;
	}

	if (argc > 2 && strcmp(argv[2], "--wait-stopped") == 0) {
		puts("capture-session-ready");
		fflush(stdout);
		while (!frame_failed) {
			if (wl_display_dispatch(display) < 0) {
				return 1;
			}
		}
		puts("capture-session-stopped");
		wl_display_disconnect(display);
		return 0;
	}

	uint32_t stride = width * 4;
	size_t size = (size_t)stride * height;
	int fd = -1;
	uint8_t *pixels = NULL;
	struct wl_buffer *buffer = make_buffer(size, &fd, stride, &pixels);
	if (buffer == NULL) {
		return 1;
	}
	/* --frames <n>: n frames in one session. After the first, each waits for a line on stdin.
	 */
	bool many = argc > 3 && !strcmp(argv[2], "--frames");
	int frames = many ? atoi(argv[3]) : 1;
	for (int i = 0; i < frames; i++) {
		char line[8];
		if (i > 0 && fgets(line, sizeof(line), stdin) == NULL) {
			return 1;
		}
		frame_ready = false;
		struct ext_image_copy_capture_frame_v1 *frame =
		    ext_image_copy_capture_session_v1_create_frame(session);
		ext_image_copy_capture_frame_v1_add_listener(frame, &frame_listener, NULL);
		ext_image_copy_capture_frame_v1_attach_buffer(frame, buffer);
		ext_image_copy_capture_frame_v1_damage_buffer(frame, 0, 0, (int32_t)width,
							      (int32_t)height);
		ext_image_copy_capture_frame_v1_capture(frame);
		while (!frame_ready && !frame_failed) {
			if (wl_display_dispatch(display) == -1) {
				return 1;
			}
		}
		if (frame_failed) {
			return 2;
		}
		ext_image_copy_capture_frame_v1_destroy(frame);
		if (many) {
			printf("frame %d\n", i + 1);
			fflush(stdout);
		}
	}

	uint8_t lo = 255, hi = 0;
	for (size_t i = 0; i < size; i++) {
		if (pixels[i] < lo) {
			lo = pixels[i];
		}
		if (pixels[i] > hi) {
			hi = pixels[i];
		}
	}
	printf("captured-%s %ux%u min=%u max=%u\n", capture_output ? "output" : "window", width,
	       height, lo, hi);
	munmap(pixels, size);
	close(fd);
	wl_buffer_destroy(buffer);
	ext_image_copy_capture_session_v1_destroy(session);
	ext_image_capture_source_v1_destroy(source);
	wl_display_disconnect(display);
	return (many || (argc > 2 && !strcmp(argv[2], "--any-size"))) ? (width && height ? 0 : 3)
	       : capture_output ? (width > 100 && height > 100 ? 0 : 3)
				: (width == 100 && height == 100 ? 0 : 3);
}
