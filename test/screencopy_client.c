#define _GNU_SOURCE
#include <fcntl.h>
#include <math.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>
#include <unistd.h>
#include <wayland-client.h>

#include "wlr-screencopy-unstable-v1-client-protocol.h"

/*
 * Phase 1 exit-test evidence (docs/roadmap.md): "the blur behind a
 * transparent client is visible." grim can't be used on real DRM here
 * (upstream wl_output teardown bug, see docs/phase-audit.md) and Xephyr
 * can't be used here (host X server has no DRI3). This client drives
 * wlr-screencopy-v1 directly against shale's headless GLES2 backend: it
 * captures one real rendered frame of an output and reports basic pixel
 * statistics (mean, stddev, min/max) so a caller can assert the frame is
 * neither blank nor a single flat color -- i.e. that real GPU rendering
 * (not a stub) produced it.
 *
 * Usage: screencopy_client [output-name]
 * Prints on success: "captured <w>x<h> mean=<m> stddev=<s> min=<lo> max=<hi>"
 * and exits 0. Exits 1 on any protocol/setup failure, 2 if the frame event
 * reports "failed".
 */

static struct wl_shm *shm;
static struct zwlr_screencopy_manager_v1 *screencopy_manager;
static struct wl_output *target_output;
static char *want_output_name;
static int output_count;

static bool have_buffer_info;
static uint32_t buf_format, buf_width, buf_height, buf_stride;
static bool frame_ready;
static bool frame_failed;

static void output_handle_geometry(void *data, struct wl_output *wl_output,
				   int32_t x, int32_t y, int32_t phys_w,
				   int32_t phys_h, int32_t subpixel,
				   const char *make, const char *model,
				   int32_t transform) {
	(void)data;
	(void)wl_output;
	(void)x;
	(void)y;
	(void)phys_w;
	(void)phys_h;
	(void)subpixel;
	(void)make;
	(void)model;
	(void)transform;
}
static void output_handle_mode(void *data, struct wl_output *wl_output,
			       uint32_t flags, int32_t w, int32_t h,
			       int32_t refresh) {
	(void)data;
	(void)wl_output;
	(void)flags;
	(void)w;
	(void)h;
	(void)refresh;
}
static void output_handle_done(void *data, struct wl_output *wl_output) {
	(void)data;
	(void)wl_output;
}
static void output_handle_scale(void *data, struct wl_output *wl_output,
				int32_t factor) {
	(void)data;
	(void)wl_output;
	(void)factor;
}
static void output_handle_name(void *data, struct wl_output *wl_output,
			       const char *name) {
	(void)wl_output;
	if (want_output_name != NULL && strcmp(name, want_output_name) == 0) {
		target_output = data;
	}
}
static void output_handle_description(void *data, struct wl_output *wl_output,
				      const char *description) {
	(void)data;
	(void)wl_output;
	(void)description;
}
static const struct wl_output_listener output_listener = {
    .geometry = output_handle_geometry,
    .mode = output_handle_mode,
    .done = output_handle_done,
    .scale = output_handle_scale,
    .name = output_handle_name,
    .description = output_handle_description,
};

static void registry_global_remove(void *data, struct wl_registry *registry,
				   uint32_t name) {
	(void)data;
	(void)registry;
	(void)name;
}

static void registry_global(void *data, struct wl_registry *registry,
			    uint32_t name, const char *interface,
			    uint32_t version) {
	(void)data;
	(void)version;
	if (strcmp(interface, wl_shm_interface.name) == 0) {
		shm = wl_registry_bind(registry, name, &wl_shm_interface, 1);
	} else if (strcmp(interface,
			  zwlr_screencopy_manager_v1_interface.name) == 0) {
		screencopy_manager = wl_registry_bind(
		    registry, name, &zwlr_screencopy_manager_v1_interface, 1);
	} else if (strcmp(interface, wl_output_interface.name) == 0) {
		output_count++;
		struct wl_output *output =
		    wl_registry_bind(registry, name, &wl_output_interface, 4);
		if (target_output == NULL && want_output_name == NULL) {
			target_output = output;
		}
		wl_output_add_listener(output, &output_listener, output);
	}
}

static const struct wl_registry_listener registry_listener = {
    .global = registry_global,
    .global_remove = registry_global_remove,
};

static void frame_handle_buffer(void *data,
				struct zwlr_screencopy_frame_v1 *frame,
				uint32_t format, uint32_t width,
				uint32_t height, uint32_t stride) {
	(void)data;
	(void)frame;
	buf_format = format;
	buf_width = width;
	buf_height = height;
	buf_stride = stride;
	have_buffer_info = true;
}
static void frame_handle_flags(void *data,
			       struct zwlr_screencopy_frame_v1 *frame,
			       uint32_t flags) {
	(void)data;
	(void)frame;
	(void)flags;
}
static void frame_handle_ready(void *data,
			       struct zwlr_screencopy_frame_v1 *frame,
			       uint32_t tv_sec_hi, uint32_t tv_sec_lo,
			       uint32_t tv_nsec) {
	(void)data;
	(void)frame;
	(void)tv_sec_hi;
	(void)tv_sec_lo;
	(void)tv_nsec;
	frame_ready = true;
}
static void frame_handle_failed(void *data,
				struct zwlr_screencopy_frame_v1 *frame) {
	(void)data;
	(void)frame;
	frame_failed = true;
}
static void frame_handle_damage(void *data,
				struct zwlr_screencopy_frame_v1 *frame,
				uint32_t x, uint32_t y, uint32_t w,
				uint32_t h) {
	(void)data;
	(void)frame;
	(void)x;
	(void)y;
	(void)w;
	(void)h;
}
static void frame_handle_linux_dmabuf(void *data,
				      struct zwlr_screencopy_frame_v1 *frame,
				      uint32_t format, uint32_t width,
				      uint32_t height) {
	(void)data;
	(void)frame;
	(void)format;
	(void)width;
	(void)height;
}
static void frame_handle_buffer_done(void *data,
				     struct zwlr_screencopy_frame_v1 *frame) {
	(void)data;
	(void)frame;
}
static const struct zwlr_screencopy_frame_v1_listener frame_listener = {
    .buffer = frame_handle_buffer,
    .flags = frame_handle_flags,
    .ready = frame_handle_ready,
    .failed = frame_handle_failed,
    .damage = frame_handle_damage,
    .linux_dmabuf = frame_handle_linux_dmabuf,
    .buffer_done = frame_handle_buffer_done,
};

int main(int argc, char **argv) {
	if (argc > 1) {
		want_output_name = argv[1];
	}

	struct wl_display *display = wl_display_connect(NULL);
	if (display == NULL) {
		fprintf(stderr, "screencopy_client: failed to connect to "
				"Wayland display\n");
		return 1;
	}

	struct wl_registry *registry = wl_display_get_registry(display);
	wl_registry_add_listener(registry, &registry_listener, NULL);
	wl_display_roundtrip(display);
	/* A second roundtrip lets wl_output.name/description events (needed for
	 * name-based selection) arrive before we decide which output to use. */
	wl_display_roundtrip(display);

	if (shm == NULL || screencopy_manager == NULL ||
	    target_output == NULL) {
		fprintf(stderr,
			"screencopy_client: missing wl_shm=%p "
			"zwlr_screencopy_manager_v1=%p "
			"target output=%p (outputs seen=%d)\n",
			(void *)shm, (void *)screencopy_manager,
			(void *)target_output, output_count);
		return 1;
	}

	struct zwlr_screencopy_frame_v1 *frame =
	    zwlr_screencopy_manager_v1_capture_output(screencopy_manager, 0,
						      target_output);
	zwlr_screencopy_frame_v1_add_listener(frame, &frame_listener, NULL);

	while (!have_buffer_info && !frame_failed) {
		if (wl_display_dispatch(display) == -1) {
			fprintf(stderr, "screencopy_client: display dispatch "
					"failed waiting for buffer info\n");
			return 1;
		}
	}
	if (frame_failed) {
		fprintf(stderr,
			"screencopy_client: frame failed before buffer info\n");
		return 2;
	}

	size_t size = (size_t)buf_stride * buf_height;
	int fd = memfd_create("shale-screencopy", 0);
	if (fd < 0 || ftruncate(fd, (off_t)size) != 0) {
		fprintf(stderr,
			"screencopy_client: memfd_create/ftruncate failed\n");
		return 1;
	}
	uint8_t *pixels =
	    mmap(NULL, size, PROT_READ | PROT_WRITE, MAP_SHARED, fd, 0);
	if (pixels == MAP_FAILED) {
		fprintf(stderr, "screencopy_client: mmap failed\n");
		return 1;
	}

	struct wl_shm_pool *pool = wl_shm_create_pool(shm, fd, (int32_t)size);
	struct wl_buffer *buffer = wl_shm_pool_create_buffer(
	    pool, 0, (int32_t)buf_width, (int32_t)buf_height,
	    (int32_t)buf_stride, buf_format);
	wl_shm_pool_destroy(pool);
	close(fd);

	zwlr_screencopy_frame_v1_copy(frame, buffer);

	while (!frame_ready && !frame_failed) {
		if (wl_display_dispatch(display) == -1) {
			fprintf(stderr, "screencopy_client: display dispatch "
					"failed waiting for ready\n");
			return 1;
		}
	}
	if (frame_failed) {
		fprintf(stderr, "screencopy_client: frame copy failed\n");
		return 2;
	}

	/* Basic pixel statistics over all bytes (all common shm formats here
	 * are 4 bytes/pixel BGRx/ARGB variants; treating them as a flat byte
	 * stream is enough to detect "blank" or "single flat color", which is
	 * all this test needs to prove). */
	double sum = 0, sumsq = 0;
	uint8_t lo = 255, hi = 0;
	size_t n = (size_t)buf_stride * buf_height;
	for (size_t i = 0; i < n; i++) {
		uint8_t v = pixels[i];
		sum += v;
		sumsq += (double)v * v;
		if (v < lo)
			lo = v;
		if (v > hi)
			hi = v;
	}
	double mean = sum / (double)n;
	double variance = sumsq / (double)n - mean * mean;
	double stddev = variance > 0 ? sqrt(variance) : 0;

	printf("captured %ux%u mean=%.3f stddev=%.3f min=%u max=%u\n",
	       buf_width, buf_height, mean, stddev, lo, hi);
	fflush(stdout);

	munmap(pixels, size);
	wl_buffer_destroy(buffer);
	zwlr_screencopy_frame_v1_destroy(frame);
	wl_display_disconnect(display);
	return 0;
}
