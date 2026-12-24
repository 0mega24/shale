// SPDX-License-Identifier: BSD-2-Clause
/* LD_PRELOAD shim: the headless monitors have the cursor plane of NVIDIA. It takes one size and
 * only linear buffers of the card, and the renderer cannot draw into those. The picture on the
 * plane goes to the file $CURSOR_PLANE with each frame: width, height and hot spot, and then its
 * pixels. A pipe $CURSOR_PLANE.busy is a busy GPU: a fence made now is done once the pipe has data.
 */
#define _GNU_SOURCE
#include <EGL/egl.h>
#include <EGL/eglext.h>
#include <dlfcn.h>
#include <drm_fourcc.h>
#include <fcntl.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>
#include <unistd.h>
#include <wlr/backend.h>
#include <wlr/backend/headless.h>
#include <wlr/interfaces/wlr_output.h>
#include <wlr/render/drm_format_set.h>
#include <wlr/render/wlr_renderer.h>
#include <wlr/types/wlr_buffer.h>
#include <xf86drm.h>
#include <xf86drmMode.h>

enum { SIZE = 64, STRIDE = 4 * SIZE + 256 };
static const size_t BYTES = (size_t)SIZE * STRIDE;

static struct wlr_output_impl impl;
static struct wlr_backend *headless;
static int card = -1; /* the memory of the newest buffer */
static int hot_x, hot_y;
static bool (*next_commit)(struct wlr_output *, const struct wlr_output_state *);

/* NOLINTNEXTLINE(bugprone-easily-swappable-parameters): as wlroots has it */
static bool set_cursor(struct wlr_output *output, struct wlr_buffer *buffer, int x, int y) {
	(void)output;
	hot_x = x;
	hot_y = y;
	struct wlr_dmabuf_attributes a;
	return buffer == NULL || (wlr_buffer_get_dmabuf(buffer, &a) && a.width == SIZE &&
				  a.height == SIZE && a.format == DRM_FORMAT_ARGB8888 &&
				  a.modifier == DRM_FORMAT_MOD_LINEAR && a.stride[0] == STRIDE);
}

static bool commit(struct wlr_output *output, const struct wlr_output_state *state) {
	const char *path = getenv("CURSOR_PLANE");
	char next[256];
	snprintf(next, sizeof(next), "%s.new", path);
	FILE *f = fopen(next, "w");
	struct wlr_dmabuf_attributes a;
	if (f != NULL && output->cursor_front_buffer != NULL &&
	    wlr_buffer_get_dmabuf(output->cursor_front_buffer, &a)) {
		char *data = mmap(NULL, BYTES, PROT_READ, MAP_SHARED, a.fd[0], a.offset[0]);
		fprintf(f, "%d %d %d %d\n", SIZE, SIZE, hot_x, hot_y);
		for (int row = 0; data != MAP_FAILED && row < SIZE; row++) {
			fwrite(data + (size_t)row * STRIDE, 4, SIZE, f);
		}
		if (data != MAP_FAILED) {
			munmap(data, BYTES);
		}
	}
	return f != NULL && fclose(f) == 0 && rename(next, path) == 0 && next_commit(output, state);
}

static PFNEGLDUPNATIVEFENCEFDANDROIDPROC next_fence;

static EGLint fence(EGLDisplay display, EGLSyncKHR sync) {
	char busy[256];
	snprintf(busy, sizeof(busy), "%s.busy", getenv("CURSOR_PLANE"));
	int fd = open(busy, O_RDONLY | O_NONBLOCK | O_CLOEXEC);
	return fd >= 0 ? fd : next_fence(display, sync);
}

__eglMustCastToProperFunctionPointerType eglGetProcAddress(const char *name) {
	__eglMustCastToProperFunctionPointerType (*next)(const char *);
	*(void **)&next = dlsym(RTLD_NEXT, "eglGetProcAddress");
	if (strcmp(name, "eglDupNativeFenceFDANDROID") != 0) {
		return next(name);
	}
	next_fence = (void *)next(name);
	return (void *)fence;
}

static const struct wlr_drm_format_set *cursor_formats(struct wlr_output *output, uint32_t caps) {
	(void)output;
	static struct wlr_drm_format_set set;
	if (set.len == 0) {
		wlr_drm_format_set_add(&set, DRM_FORMAT_ARGB8888, DRM_FORMAT_MOD_LINEAR);
	}
	return caps & WLR_BUFFER_CAP_DMABUF ? &set : NULL;
}

static const struct wlr_output_cursor_size *cursor_sizes(struct wlr_output *output, size_t *len) {
	(void)output;
	static const struct wlr_output_cursor_size size = {SIZE, SIZE};
	*len = 1;
	return &size;
}

void wlr_output_init(struct wlr_output *output, struct wlr_backend *backend,
		     const struct wlr_output_impl *real, struct wl_event_loop *loop,
		     const struct wlr_output_state *state) {
	void (*next)(struct wlr_output *, struct wlr_backend *, const struct wlr_output_impl *,
		     struct wl_event_loop *, const struct wlr_output_state *);
	*(void **)&next = dlsym(RTLD_NEXT, "wlr_output_init");
	impl = *real;
	impl.set_cursor = set_cursor;
	impl.commit = commit;
	next_commit = real->commit;
	impl.get_cursor_formats = cursor_formats;
	impl.get_cursor_sizes = cursor_sizes;
	headless = backend;
	next(output, backend, &impl, loop, state);
}

bool wlr_output_is_headless(struct wlr_output *output) { return output->impl == &impl; }

/* shale draws the pointer of a headless monitor into the frame, and says so before it lights up. */
void wlr_output_lock_software_cursors(struct wlr_output *output, bool lock) {
	void (*next)(struct wlr_output *, bool);
	*(void **)&next = dlsym(RTLD_NEXT, "wlr_output_lock_software_cursors");
	if (output->enabled) {
		next(output, lock);
	}
}

const struct wlr_drm_format_set *wlr_renderer_get_render_formats(struct wlr_renderer *renderer);
const struct wlr_drm_format_set *wlr_renderer_get_render_formats(struct wlr_renderer *renderer) {
	const struct wlr_drm_format_set *(*next)(struct wlr_renderer *);
	*(void **)&next = dlsym(RTLD_NEXT, "wlr_renderer_get_render_formats");
	const struct wlr_drm_format_set *all = next(renderer);
	static struct wlr_drm_format_set set;
	for (size_t i = 0; set.len < all->len && i < all->len; i++) {
		wlr_drm_format_set_add(&set, all->formats[i].format, DRM_FORMAT_MOD_INVALID);
	}
	return &set;
}

/* --- the card: each buffer is a file of its own. The functions are those of libdrm. */
/* NOLINTBEGIN(bugprone-easily-swappable-parameters) */
int wlr_backend_get_drm_fd(struct wlr_backend *backend) {
	int (*next)(struct wlr_backend *);
	*(void **)&next = dlsym(RTLD_NEXT, "wlr_backend_get_drm_fd");
	if (backend != headless) {
		return next(backend);
	}
	if (card < 0) {
		card = memfd_create("card", MFD_CLOEXEC);
	}
	return card;
}

int drmModeCreateDumbBuffer(int fd, uint32_t width, uint32_t height, uint32_t bpp, uint32_t flags,
			    uint32_t *handle, uint32_t *pitch, uint64_t *size) {
	(void)width, (void)bpp, (void)flags;
	int buffer = memfd_create("buffer", MFD_CLOEXEC);
	*handle = 1;
	*pitch = STRIDE;
	*size = (uint64_t)height * STRIDE;
	if (fd != card || ftruncate(buffer, (off_t)*size) != 0 ||
	    dup3(buffer, card, O_CLOEXEC) < 0) {
		return -1;
	}
	return close(buffer);
}

int drmModeMapDumbBuffer(int fd, uint32_t handle, uint64_t *offset) {
	*offset = 0;
	return fd == card && handle == 1 ? 0 : -1;
}

int drmPrimeHandleToFD(int fd, uint32_t handle, uint32_t flags, int *prime) {
	(void)flags;
	*prime = fd == card && handle == 1 ? fcntl(fd, F_DUPFD_CLOEXEC, 0) : -1;
	return *prime < 0 ? -1 : 0;
}

int drmModeDestroyDumbBuffer(int fd, uint32_t handle) { return fd == card && handle == 1 ? 0 : -1; }
/* NOLINTEND(bugprone-easily-swappable-parameters) */
