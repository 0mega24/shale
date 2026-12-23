// SPDX-License-Identifier: BSD-2-Clause
#define _GNU_SOURCE
#include <fcntl.h>
#include <math.h>
#include <stdatomic.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>
#include <time.h>
#include <unistd.h>
#include <wayland-client.h>

#include "wlr-export-dmabuf-unstable-v1-client-protocol.h"
#include "wlr-screencopy-unstable-v1-client-protocol.h"

static struct wl_shm *shm;
static struct zwlr_screencopy_manager_v1 *screencopy_manager;
static struct zwlr_export_dmabuf_manager_v1 *export_manager;
static int area[4], region[4];
static bool with_damage, exports;
static const char *until; /* a color */
static struct wl_output *target_output;
static char *want_output_name;
static int output_count;

static bool have_buffer_info;
static uint32_t buf_format, buf_width, buf_height, buf_stride;
static bool frame_ready;
static bool frame_failed;

/* NOLINTBEGIN(bugprone-easily-swappable-parameters): fixed by libwayland */
static void output_handle_geometry(void *data, struct wl_output *wl_output, int32_t x, int32_t y,
				   int32_t phys_w, int32_t phys_h, int32_t subpixel,
				   const char *make, const char *model, int32_t transform) {
	/* NOLINTEND(bugprone-easily-swappable-parameters) */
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
/* NOLINTBEGIN(bugprone-easily-swappable-parameters): fixed by libwayland */
static void output_handle_mode(void *data, struct wl_output *wl_output, uint32_t flags, int32_t w,
			       int32_t h, int32_t refresh) {
	/* NOLINTEND(bugprone-easily-swappable-parameters) */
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
static void output_handle_scale(void *data, struct wl_output *wl_output, int32_t factor) {
	(void)data;
	(void)wl_output;
	(void)factor;
}
static void output_handle_name(void *data, struct wl_output *wl_output, const char *name) {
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

static void registry_global_remove(void *data, struct wl_registry *registry, uint32_t name) {
	(void)data;
	(void)registry;
	(void)name;
}

static void registry_global(void *data, struct wl_registry *registry, uint32_t name,
			    const char *interface, uint32_t version) {
	(void)data;
	(void)version;
	if (strcmp(interface, wl_shm_interface.name) == 0) {
		shm = wl_registry_bind(registry, name, &wl_shm_interface, 1);
	} else if (strcmp(interface, zwlr_screencopy_manager_v1_interface.name) == 0) {
		screencopy_manager =
		    wl_registry_bind(registry, name, &zwlr_screencopy_manager_v1_interface, 2);
	} else if (strcmp(interface, zwlr_export_dmabuf_manager_v1_interface.name) == 0) {
		export_manager =
		    wl_registry_bind(registry, name, &zwlr_export_dmabuf_manager_v1_interface, 1);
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

/* NOLINTBEGIN(bugprone-easily-swappable-parameters): fixed by libwayland */
static void frame_handle_buffer(void *data, struct zwlr_screencopy_frame_v1 *frame, uint32_t format,
				uint32_t width, uint32_t height, uint32_t stride) {
	/* NOLINTEND(bugprone-easily-swappable-parameters) */
	(void)data;
	(void)frame;
	buf_format = format;
	buf_width = width;
	buf_height = height;
	buf_stride = stride;
	have_buffer_info = true;
}
static void frame_handle_flags(void *data, struct zwlr_screencopy_frame_v1 *frame, uint32_t flags) {
	(void)data;
	(void)frame;
	(void)flags;
}
/* NOLINTBEGIN(bugprone-easily-swappable-parameters): fixed by libwayland */
static void frame_handle_ready(void *data, struct zwlr_screencopy_frame_v1 *frame,
			       uint32_t tv_sec_hi, uint32_t tv_sec_lo, uint32_t tv_nsec) {
	/* NOLINTEND(bugprone-easily-swappable-parameters) */
	(void)data;
	(void)frame;
	(void)tv_sec_hi;
	(void)tv_sec_lo;
	(void)tv_nsec;
	frame_ready = true;
}
static void frame_handle_failed(void *data, struct zwlr_screencopy_frame_v1 *frame) {
	(void)data;
	(void)frame;
	frame_failed = true;
}
/* NOLINTBEGIN(bugprone-easily-swappable-parameters): fixed by libwayland */
static void frame_handle_damage(void *data, struct zwlr_screencopy_frame_v1 *frame, uint32_t x,
				uint32_t y, uint32_t w, uint32_t h) {
	/* NOLINTEND(bugprone-easily-swappable-parameters) */
	(void)data;
	(void)frame;
	(void)x;
	(void)y;
	(void)w;
	(void)h;
}
/* NOLINTBEGIN(bugprone-easily-swappable-parameters): fixed by libwayland */
static void frame_handle_linux_dmabuf(void *data, struct zwlr_screencopy_frame_v1 *frame,
				      uint32_t format, uint32_t width, uint32_t height) {
	/* NOLINTEND(bugprone-easily-swappable-parameters) */
	(void)data;
	(void)frame;
	(void)format;
	(void)width;
	(void)height;
}
static void frame_handle_buffer_done(void *data, struct zwlr_screencopy_frame_v1 *frame) {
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

/* The numbers of the whole picture, and the color of the area. */
static void report(const uint8_t *pixels) {
	double sum = 0, sumsq = 0;
	uint8_t lo = 255, hi = 0;
	size_t n = (size_t)buf_stride * buf_height;
	for (size_t i = 0; i < n; i++) {
		uint8_t v = pixels[i];
		sum += v;
		sumsq += (double)v * v;
		if (v < lo) {
			lo = v;
		}
		if (v > hi) {
			hi = v;
		}
	}
	double mean = sum / (double)n;
	double variance = sumsq / (double)n - mean * mean;
	double stddev = variance > 0 ? sqrt(variance) : 0;

	printf("captured %ux%u mean=%.3f stddev=%.3f min=%u max=%u\n", buf_width, buf_height, mean,
	       stddev, lo, hi);
	uint32_t first = 0;
	bool mixed = false;
	for (int y = area[1]; y < area[1] + area[3]; y++) {
		for (int x = area[0]; x < area[0] + area[2]; x++) {
			uint32_t pixel;
			memcpy(&pixel, pixels + (size_t)y * buf_stride + (size_t)x * 4, 4);
			pixel &= 0xffffff;
			if (x == area[0] && y == area[1]) {
				first = pixel;
			}
			mixed = mixed || pixel != first;
		}
	}
	if (mixed) {
		puts("color mixed");
	} else if (area[2] > 0) {
		printf("color %06x\n", first);
	}
	fflush(stdout);
}

/* --- wlr-export-dmabuf: the client gets the memory itself */

static int export_fd = -1;
static uint32_t export_offset;

/* NOLINTBEGIN(bugprone-easily-swappable-parameters): fixed by libwayland */
static void export_frame(void *data, struct zwlr_export_dmabuf_frame_v1 *frame, uint32_t width,
			 uint32_t height, uint32_t x, uint32_t y, uint32_t flags,
			 uint32_t frame_flags, uint32_t format, uint32_t mod_high, uint32_t mod_low,
			 uint32_t objects) {
	(void)data, (void)frame, (void)x, (void)y, (void)flags, (void)frame_flags, (void)format;
	(void)mod_high, (void)mod_low, (void)objects;
	buf_width = width;
	buf_height = height;
}
static void export_object(void *data, struct zwlr_export_dmabuf_frame_v1 *frame, uint32_t index,
			  int32_t fd, uint32_t size, uint32_t offset, uint32_t stride,
			  uint32_t plane) {
	(void)data, (void)frame, (void)index, (void)size, (void)plane;
	export_fd = fd;
	export_offset = offset;
	buf_stride = stride;
}
static void export_ready(void *data, struct zwlr_export_dmabuf_frame_v1 *frame, uint32_t high,
			 uint32_t low, uint32_t nsec) {
	(void)data, (void)frame, (void)high, (void)low, (void)nsec;
	frame_ready = true;
}
static void export_cancel(void *data, struct zwlr_export_dmabuf_frame_v1 *frame, uint32_t reason) {
	(void)data, (void)frame, (void)reason;
	frame_failed = true;
}
/* NOLINTEND(bugprone-easily-swappable-parameters) */
static const struct zwlr_export_dmabuf_frame_v1_listener export_listener = {
    .frame = export_frame,
    .object = export_object,
    .ready = export_ready,
    .cancel = export_cancel,
};

static bool area_has(const uint8_t *pixels, uint32_t color) {
	for (int y = area[1]; y < area[1] + area[3]; y++) {
		const uint32_t *row = (const uint32_t *)(pixels + (size_t)y * buf_stride);
		for (int x = area[0]; x < area[0] + area[2]; x++) {
			if ((row[x] & 0xffffff) == color) {
				return true;
			}
		}
	}
	return false;
}

static int export_one_frame(struct wl_display *display) {
	struct zwlr_export_dmabuf_frame_v1 *frame =
	    zwlr_export_dmabuf_manager_v1_capture_output(export_manager, 0, target_output);
	zwlr_export_dmabuf_frame_v1_add_listener(frame, &export_listener, NULL);
	while (!frame_ready && !frame_failed) {
		if (wl_display_dispatch(display) == -1) {
			return 1;
		}
	}
	size_t size = export_offset + (size_t)buf_stride * buf_height;
	const uint8_t *memory =
	    frame_ready ? mmap(NULL, size, PROT_READ, MAP_SHARED, export_fd, 0) : MAP_FAILED;
	if (memory == MAP_FAILED) {
		fprintf(stderr, "screencopy_client: no memory of the exported frame\n");
		return 2;
	}
	report(memory + export_offset);
	fflush(stdout);
	if (until != NULL) { /* shale can draw later frames into the same memory */
		uint32_t color = (uint32_t)strtoul(until, NULL, 16);
		while (!area_has(memory + export_offset, color)) {
			atomic_signal_fence(memory_order_seq_cst);
		}
		printf("then %s\n", until);
	}
	return 0;
}

/* Captures and copies exactly one frame from target_output, reusing the
 * connection's globals. Returns 0 on success, matching main()'s original
 * single-shot exit codes (1 = transport/setup error, 2 = frame failure). */
static int capture_one_frame(struct wl_display *display) {
	have_buffer_info = false;
	frame_ready = false;
	frame_failed = false;

	struct zwlr_screencopy_frame_v1 *frame =
	    region[2] > 0
		? zwlr_screencopy_manager_v1_capture_output_region(screencopy_manager, 0,
								   target_output, region[0],
								   region[1], region[2], region[3])
		: zwlr_screencopy_manager_v1_capture_output(screencopy_manager, 0, target_output);
	zwlr_screencopy_frame_v1_add_listener(frame, &frame_listener, NULL);

	while (!have_buffer_info && !frame_failed) {
		if (wl_display_dispatch(display) == -1) {
			fprintf(stderr, "screencopy_client: display dispatch "
					"failed waiting for buffer info\n");
			return 1;
		}
	}
	if (frame_failed) {
		fprintf(stderr, "screencopy_client: frame failed before buffer info\n");
		zwlr_screencopy_frame_v1_destroy(frame);
		return 2;
	}

	size_t size = (size_t)buf_stride * buf_height;
	int fd = memfd_create("shale-screencopy", 0);
	if (fd < 0 || ftruncate(fd, (off_t)size) != 0) {
		fprintf(stderr, "screencopy_client: memfd_create/ftruncate failed\n");
		zwlr_screencopy_frame_v1_destroy(frame);
		return 1;
	}
	uint8_t *pixels = mmap(NULL, size, PROT_READ | PROT_WRITE, MAP_SHARED, fd, 0);
	if (pixels == MAP_FAILED) {
		fprintf(stderr, "screencopy_client: mmap failed\n");
		zwlr_screencopy_frame_v1_destroy(frame);
		return 1;
	}

	struct wl_shm_pool *pool = wl_shm_create_pool(shm, fd, (int32_t)size);
	struct wl_buffer *buffer = wl_shm_pool_create_buffer(
	    pool, 0, (int32_t)buf_width, (int32_t)buf_height, (int32_t)buf_stride, buf_format);
	wl_shm_pool_destroy(pool);
	close(fd);

	if (with_damage) {
		zwlr_screencopy_frame_v1_copy_with_damage(frame, buffer);
	} else {
		zwlr_screencopy_frame_v1_copy(frame, buffer);
	}

	while (!frame_ready && !frame_failed) {
		if (wl_display_dispatch(display) == -1) {
			fprintf(stderr, "screencopy_client: display dispatch "
					"failed waiting for ready\n");
			munmap(pixels, size);
			wl_buffer_destroy(buffer);
			zwlr_screencopy_frame_v1_destroy(frame);
			return 1;
		}
	}
	if (frame_failed) {
		fprintf(stderr, "screencopy_client: frame copy failed\n");
		munmap(pixels, size);
		wl_buffer_destroy(buffer);
		zwlr_screencopy_frame_v1_destroy(frame);
		return 2;
	}

	report(pixels);

	munmap(pixels, size);
	wl_buffer_destroy(buffer);
	zwlr_screencopy_frame_v1_destroy(frame);
	return 0;
}

int main(int argc, char **argv) {
	/* OUTPUT --area X Y W H: also prints the color of this area, or mixed. --region X Y W H:
	 * asks for this part of the output only. --damage: each frame waits for a change.
	 * --export: one frame of wlr-export-dmabuf instead. --until COLOR: then reads that memory
	 * again and again, and ends when a pixel of the area has the color. */
	/* Optional trailing "--frames N [DELAY_MS]" repeats the whole
	 * capture_output/copy/ready cycle N times, each preceded by a sleep,
	 * to prove sustained capture over an otherwise-idle/undamaged scene
	 * keeps working -- the original single-shot form only ever proved
	 * the first frame, which let a "no retry after a failed output
	 * commit" bug in the compositor's frame loop go unnoticed. */
	int frame_count = 1;
	int delay_ms = 0;
	for (int i = 1; i < argc; i++) {
		if (strcmp(argv[i], "--frames") == 0 && i + 1 < argc) {
			frame_count = atoi(argv[i + 1]);
			if (i + 2 < argc && argv[i + 2][0] != '-') {
				delay_ms = atoi(argv[i + 2]);
			}
			break;
		}
		if (strcmp(argv[i], "--damage") == 0) {
			with_damage = true;
			continue;
		}
		if (strcmp(argv[i], "--until") == 0 && i + 1 < argc) {
			until = argv[++i];
			continue;
		}
		if (strcmp(argv[i], "--export") == 0) {
			exports = true;
			continue;
		}
		int *box = strcmp(argv[i], "--area") == 0     ? area
			   : strcmp(argv[i], "--region") == 0 ? region
							      : NULL;
		if (box != NULL && i + 4 < argc) {
			for (int k = 0; k < 4; k++) {
				box[k] = atoi(argv[++i]);
			}
			continue;
		}
		if (want_output_name == NULL) {
			want_output_name = argv[i];
		}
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

	if (shm == NULL || screencopy_manager == NULL || target_output == NULL) {
		fprintf(stderr,
			"screencopy_client: missing wl_shm=%p "
			"zwlr_screencopy_manager_v1=%p "
			"target output=%p (outputs seen=%d)\n",
			(void *)shm, (void *)screencopy_manager, (void *)target_output,
			output_count);
		return 1;
	}

	if (exports) {
		return export_manager != NULL ? export_one_frame(display) : 1;
	}
	for (int i = 0; i < frame_count; i++) {
		if (i > 0 && delay_ms > 0) {
			struct timespec ts = {
			    .tv_sec = delay_ms / 1000,
			    .tv_nsec = (long)(delay_ms % 1000) * 1000000L,
			};
			nanosleep(&ts, NULL);
		}
		int ret = capture_one_frame(display);
		if (ret != 0) {
			fprintf(stderr, "screencopy_client: frame %d/%d failed\n", i + 1,
				frame_count);
			return ret;
		}
	}

	wl_display_disconnect(display);
	return 0;
}
