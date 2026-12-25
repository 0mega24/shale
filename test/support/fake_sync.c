// SPDX-License-Identifier: BSD-2-Clause
/* LD_PRELOAD shim: explicit sync on headless monitors, as shale has it on a TTY. The headless
 * backend gets the DRM device $SYNC_DEVICE. A fence of a frame goes the way of a monitor: the one
 * to wait for is dropped, for nobody looks, and the one that says "shown" comes at once. While the
 * file $GPU_BUSY has something in it, the GPU ends no frame. $GPU_WAITS gets a byte for each time
 * that a frame waits for the fence of a client. */
#define _GNU_SOURCE
#include <dlfcn.h>
#include <fcntl.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>

#include <wlr/backend.h>
#include <wlr/render/allocator.h>
#include <wlr/render/drm_syncobj.h>
#include <wlr/render/wlr_renderer.h>
#include <wlr/types/wlr_output.h>

typedef bool (*state_fn)(struct wlr_output *, const struct wlr_output_state *);

static bool in_allocator, has_allocator;

static int device(void) {
	static int fd = -2;
	if (fd == -2) {
		const char *path = getenv("SYNC_DEVICE");
		fd = path != NULL ? open(path, O_RDWR | O_CLOEXEC) : -1;
	}
	return fd;
}

/* The software renderer takes the device for its fences, but its memory is not of the device. */
static bool is_software(void) {
	const char *software = getenv("WLR_RENDERER_FORCE_SOFTWARE");
	return software != NULL && strcmp(software, "1") == 0;
}

struct wlr_allocator *wlr_allocator_autocreate(struct wlr_backend *backend,
					       struct wlr_renderer *renderer) {
	struct wlr_allocator *(*real)(struct wlr_backend *, struct wlr_renderer *);
	*(void **)&real = dlsym(RTLD_NEXT, "wlr_allocator_autocreate");
	in_allocator = true;
	struct wlr_allocator *allocator = real(backend, renderer);
	in_allocator = false;
	has_allocator = true;
	return allocator;
}

int wlr_renderer_get_drm_fd(struct wlr_renderer *renderer) {
	int (*real)(struct wlr_renderer *);
	*(void **)&real = dlsym(RTLD_NEXT, "wlr_renderer_get_drm_fd");
	int fd = real(renderer);
	return fd >= 0 || (in_allocator && is_software()) ? fd : device();
}

int wlr_backend_get_drm_fd(struct wlr_backend *backend) {
	(void)backend;
	return is_software() && !has_allocator ? -1 : device();
}

static struct wlr_drm_syncobj_timeline *frames[2]; /* of each monitor: the renderer is done */

static bool is_frame(const struct wlr_drm_syncobj_timeline *timeline) {
	return timeline == frames[0] || timeline == frames[1];
}

static bool is_busy(const struct wlr_drm_syncobj_timeline *timeline) {
	struct stat file;
	const char *path = getenv("GPU_BUSY");
	return is_frame(timeline) && path != NULL && stat(path, &file) == 0 && file.st_size > 0;
}

/* The next point says that the ones before it are reached as well, so a lost one comes later. */
bool wlr_drm_syncobj_timeline_import_sync_file(struct wlr_drm_syncobj_timeline *timeline,
					       uint64_t point, int file) {
	bool (*real)(struct wlr_drm_syncobj_timeline *, uint64_t, int);
	*(void **)&real = dlsym(RTLD_NEXT, "wlr_drm_syncobj_timeline_import_sync_file");
	return is_busy(timeline) || real(timeline, point, file);
}

int wlr_drm_syncobj_timeline_export_sync_file(struct wlr_drm_syncobj_timeline *timeline,
					      uint64_t point) {
	int (*real)(struct wlr_drm_syncobj_timeline *, uint64_t);
	*(void **)&real = dlsym(RTLD_NEXT, "wlr_drm_syncobj_timeline_export_sync_file");
	const char *path = getenv("GPU_WAITS");
	FILE *file = path != NULL && !is_frame(timeline) ? fopen(path, "a") : NULL;
	if (file != NULL) {
		fputc('.', file);
		fclose(file);
	}
	return real(timeline, point);
}

static bool run(const char *name, struct wlr_output *output, const struct wlr_output_state *state) {
	state_fn next;
	*(void **)&next = dlsym(RTLD_NEXT, name);
	struct wlr_output_state rest = *state; /* headless knows no timeline */
	rest.committed &=
	    ~(uint32_t)(WLR_OUTPUT_STATE_WAIT_TIMELINE | WLR_OUTPUT_STATE_SIGNAL_TIMELINE);
	return next(output, &rest);
}

bool wlr_output_test_state(struct wlr_output *output, const struct wlr_output_state *state) {
	return run("wlr_output_test_state", output, state);
}

bool wlr_output_commit_state(struct wlr_output *output, const struct wlr_output_state *state) {
	bool ok = run("wlr_output_commit_state", output, state);
	if (ok && (state->committed & WLR_OUTPUT_STATE_WAIT_TIMELINE) != 0) {
		frames[strcmp(output->name, "HEADLESS-1") != 0] = state->wait_timeline;
	}
	if (ok && (state->committed & WLR_OUTPUT_STATE_SIGNAL_TIMELINE) != 0) {
		wlr_drm_syncobj_timeline_signal(state->signal_timeline, state->signal_point);
	}
	return ok;
}
