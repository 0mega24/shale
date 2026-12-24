// SPDX-License-Identifier: BSD-2-Clause
/* Windows of wayland_client.c whose content is a dmabuf. All pixels have a color and alpha 0. */
#define _GNU_SOURCE
#include <EGL/egl.h>
#include <EGL/eglext.h>
#include <GLES2/gl2.h>
#include <fcntl.h>
#include <linux/udmabuf.h>
#include <sys/ioctl.h>
#include <sys/mman.h>
#include <unistd.h>
#include <wayland-egl.h>

#include "client_loop.h"
#include "linux-dmabuf-v1-client-protocol.h"
#include "wayland_client.h"

#define ARGB8888 0x34325241 /* DRM_FORMAT_ARGB8888; its linear modifier is 0 */

struct zwp_linux_dmabuf_v1 *linux_dmabuf;
static EGLDisplay egl;
static EGLConfig config;
static EGLContext context;

/* NVIDIA reads such memory past the cache of the CPU and finds what the RAM held before, also after
 * DMA_BUF_IOCTL_SYNC, which does nothing on x86. */
static void flush_cache(UNUSED const char *at, UNUSED size_t size) {
#ifdef __x86_64__
	for (size_t i = 0; i < size; i += 64) {
		__builtin_ia32_clflush(at + i);
	}
	__builtin_ia32_mfence();
#endif
}

/* Memory of the CPU as a linear dmabuf, as from another GPU. NULL: the kernel gives none. */
static struct zwp_linux_buffer_params_v1 *linear_params(int width, int height) {
	size_t size = ((size_t)width * (size_t)height * 4 + 4095) & ~(size_t)4095;
	int memory = memfd_create("shale-test", MFD_CLOEXEC | MFD_ALLOW_SEALING);
	int device = open("/dev/udmabuf", O_RDWR | O_CLOEXEC);
	struct zwp_linux_buffer_params_v1 *params = NULL;
	if (memory >= 0 && device >= 0 && ftruncate(memory, (off_t)size) == 0 &&
	    fcntl(memory, F_ADD_SEALS, F_SEAL_SHRINK) == 0) {
		uint32_t *pixels = mmap(NULL, size, PROT_WRITE, MAP_SHARED, memory, 0);
		if (pixels != MAP_FAILED) {
			for (int i = 0; i < width * height; i++) {
				pixels[i] = 0x808080;
			}
			flush_cache((const char *)pixels, size);
			munmap(pixels, size);
		}
		struct udmabuf_create create = {.memfd = (uint32_t)memory, .size = size};
		int dmabuf = ioctl(device, UDMABUF_CREATE, &create);
		if (dmabuf >= 0) {
			params = zwp_linux_dmabuf_v1_create_params(linux_dmabuf);
			zwp_linux_buffer_params_v1_add(params, dmabuf, 0, 0, (uint32_t)width * 4, 0,
						       0);
			close(dmabuf);
		}
	}
	close(device);
	close(memory);
	return params;
}

static void linear_created(void *data, UNUSED struct zwp_linux_buffer_params_v1 *params,
			   struct wl_buffer *buffer) {
	*(bool *)data = true;
	wl_buffer_destroy(buffer);
}

static void linear_failed(UNUSED void *data, UNUSED struct zwp_linux_buffer_params_v1 *params) {}

static const struct zwp_linux_buffer_params_v1_listener linear_listener = {
    .created = linear_created,
    .failed = linear_failed,
};

/* A refused create_immed ends the connection, so the first buffer asks. */
static bool server_takes_linear(void) {
	struct zwp_linux_buffer_params_v1 *params = linear_params(256, 256);
	bool taken = false;
	if (params != NULL) {
		zwp_linux_buffer_params_v1_add_listener(params, &linear_listener, &taken);
		zwp_linux_buffer_params_v1_create(params, 256, 256, ARGB8888, 0);
		wl_display_roundtrip(display);
		zwp_linux_buffer_params_v1_destroy(params);
	}
	return taken;
}

static bool egl_start(void) {
	const EGLint wanted[] = {EGL_ALPHA_SIZE, 8, EGL_RED_SIZE, 8, EGL_NONE};
	const EGLint version[] = {EGL_CONTEXT_CLIENT_VERSION, 2, EGL_NONE};
	EGLint count = 0;
	egl = eglGetPlatformDisplay(EGL_PLATFORM_WAYLAND_KHR, display, NULL);
	if (!eglInitialize(egl, NULL, NULL) || !eglBindAPI(EGL_OPENGL_ES_API) ||
	    !eglChooseConfig(egl, wanted, &config, 1, &count) || count == 0) {
		return false;
	}
	context = eglCreateContext(egl, config, EGL_NO_CONTEXT, version);
	return context != EGL_NO_CONTEXT;
}

bool gpu_start(struct window *w, bool linear) {
	w->linear = linear;
	w->gpu = linux_dmabuf != NULL &&
		 (linear ? server_takes_linear() : context != EGL_NO_CONTEXT || egl_start());
	return w->gpu;
}

static void linear_release(UNUSED void *data, struct wl_buffer *buffer) {
	wl_buffer_destroy(buffer);
}

static const struct wl_buffer_listener linear_buffer_listener = {.release = linear_release};

void gpu_draw(struct window *w, struct wl_surface *surface, int width, int height) {
	if (w->linear) {
		struct zwp_linux_buffer_params_v1 *params = must(linear_params(width, height));
		struct wl_buffer *buffer =
		    zwp_linux_buffer_params_v1_create_immed(params, width, height, ARGB8888, 0);
		zwp_linux_buffer_params_v1_destroy(params);
		wl_buffer_add_listener(buffer, &linear_buffer_listener, NULL);
		wl_surface_attach(surface, buffer, 0, 0);
		wl_surface_damage(surface, 0, 0, INT32_MAX, INT32_MAX);
		wl_surface_commit(surface);
		return;
	}
	if (w->egl_window == NULL) {
		w->egl_window = must(wl_egl_window_create(surface, width, height));
		w->egl_surface =
		    must(eglCreatePlatformWindowSurface(egl, config, w->egl_window, NULL));
	}
	wl_egl_window_resize(w->egl_window, width, height, 0, 0);
	eglMakeCurrent(egl, w->egl_surface, w->egl_surface, context);
	eglSwapInterval(egl, 0);
	const float grey = 128 / 255.0F;
	glClearColor(grey, grey, grey, 0);
	glClear(GL_COLOR_BUFFER_BIT);
	if (!eglSwapBuffers(egl, w->egl_surface)) {
		fail("eglSwapBuffers: error 0x%x", (unsigned)eglGetError());
	}
}

void gpu_forget(struct window *w) {
	if (w->egl_window != NULL) {
		eglMakeCurrent(egl, EGL_NO_SURFACE, EGL_NO_SURFACE, EGL_NO_CONTEXT);
		eglDestroySurface(egl, w->egl_surface);
		wl_egl_window_destroy(w->egl_window);
	}
}
