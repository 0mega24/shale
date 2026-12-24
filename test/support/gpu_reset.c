// SPDX-License-Identifier: BSD-2-Clause
/* LD_PRELOAD shim: a reset of the GPU. When there is a number in the file $GPU_RESET, the context
 * that shale draws with next is lost for good, and each pass with it says so. As many new contexts
 * as the number says are refused, as while a driver starts again. While there is a file
 * $GPU_RESET.import, no buffer of the size of a monitor becomes a texture.
 * While there is a file $GPU_RESET.modes, a new monitor starts as one of the kernel does: with a
 * list of modes and no size until it lights up.
 * $GPU_RESET.shown becomes $GPU_RESET after the second frame from then on, before the monitor
 * tells that it shows it. */
#define _GNU_SOURCE
#include <dlfcn.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#include <EGL/egl.h>
#include <GLES2/gl2.h>
#include <GLES2/gl2ext.h>
#include <wlr/types/wlr_output.h>
#include <wlr/render/wlr_texture.h>
#include <wlr/types/wlr_buffer.h>

struct wlr_texture *wlr_texture_from_buffer(struct wlr_renderer *renderer,
					    struct wlr_buffer *buffer) {
	struct wlr_texture *(*next)(struct wlr_renderer *, struct wlr_buffer *);
	*(void **)&next = dlsym(RTLD_NEXT, "wlr_texture_from_buffer");
	char fails[256];
	snprintf(fails, sizeof(fails), "%s.import", getenv("GPU_RESET"));
	return buffer->width == 1280 && access(fails, F_OK) == 0 ? NULL : next(renderer, buffer);
}

bool wlr_output_init_render(struct wlr_output *output, struct wlr_allocator *allocator,
			    struct wlr_renderer *renderer) {
	bool (*next)(struct wlr_output *, struct wlr_allocator *, struct wlr_renderer *);
	*(void **)&next = dlsym(RTLD_NEXT, "wlr_output_init_render");
	char modes[256];
	snprintf(modes, sizeof(modes), "%s.modes", getenv("GPU_RESET"));
	static struct wlr_output_mode mode; /* one new monitor at a time */
	if (access(modes, F_OK) == 0) {
		mode = (struct wlr_output_mode){
		    .width = 1400, .height = 800, .refresh = 60000, .preferred = true};
		wl_list_insert(&output->modes, &mode.link);
		output->width = output->height = 0;
	}
	return next(output, allocator, renderer);
}

bool wlr_output_commit_state(struct wlr_output *output, const struct wlr_output_state *state) {
	bool (*next)(struct wlr_output *, const struct wlr_output_state *);
	*(void **)&next = dlsym(RTLD_NEXT, "wlr_output_commit_state");
	struct wlr_output_state custom = *state; /* a headless monitor takes no other mode */
	if ((state->committed & WLR_OUTPUT_STATE_MODE) != 0 &&
	    state->mode_type == WLR_OUTPUT_STATE_MODE_FIXED) {
		custom.mode_type = WLR_OUTPUT_STATE_MODE_CUSTOM;
		custom.custom_mode.width = state->mode->width;
		custom.custom_mode.height = state->mode->height;
		custom.custom_mode.refresh = state->mode->refresh;
	}
	bool ok = next(output, &custom);
	char waits[256];
	snprintf(waits, sizeof(waits), "%s.shown", getenv("GPU_RESET"));
	static int times;
	if (ok && access(waits, F_OK) == 0 && ++times == 2) {
		(void)rename(waits, getenv("GPU_RESET"));
	}
	return ok;
}

static EGLContext lost;
static int refusals;

static GLenum reset_status(void) {
	const char *path = getenv("GPU_RESET");
	FILE *f = path != NULL ? fopen(path, "r") : NULL;
	int number;
	if (f != NULL) {
		if (fscanf(f, "%d", &number) == 1) {
			lost = eglGetCurrentContext();
			refusals = number;
			(void)truncate(path, 0);
		}
		fclose(f);
	}
	return lost != EGL_NO_CONTEXT && eglGetCurrentContext() == lost
		   ? GL_UNKNOWN_CONTEXT_RESET_KHR
		   : GL_NO_ERROR;
}

__eglMustCastToProperFunctionPointerType eglGetProcAddress(const char *name) {
	__eglMustCastToProperFunctionPointerType (*next)(const char *);
	*(void **)&next = dlsym(RTLD_NEXT, "eglGetProcAddress");
	return strcmp(name, "glGetGraphicsResetStatusKHR") == 0
		   ? (__eglMustCastToProperFunctionPointerType)reset_status
		   : next(name);
}

EGLContext eglCreateContext(EGLDisplay display, EGLConfig config, EGLContext share,
			    const EGLint *attributes) {
	EGLContext (*next)(EGLDisplay, EGLConfig, EGLContext, const EGLint *);
	*(void **)&next = dlsym(RTLD_NEXT, "eglCreateContext");
	if (refusals > 0) {
		refusals--;
		/* As when wlroots gives up later, with a context of its own. */
		eglMakeCurrent(display, EGL_NO_SURFACE, EGL_NO_SURFACE, EGL_NO_CONTEXT);
		return EGL_NO_CONTEXT;
	}
	EGLContext made = next(display, config, share, attributes);
	lost = made == lost ? EGL_NO_CONTEXT : lost;
	return made;
}
