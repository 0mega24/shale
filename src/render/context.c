// SPDX-License-Identifier: BSD-2-Clause
/* The EGL context of the renderer stays current. The renderer gives back the context that was
 * current before each upload. If there was none, NVIDIA finishes the whole copy before it lets go:
 * 0.6 ms for each frame of a shm window. But it also frees the memory of its copies only then, so
 * shale gives the context back once GIVE_BACK bytes were uploaded. docs/performance.md has the
 * numbers. */
#include "shale.h"

#include <GLES3/gl3.h>
#include <inttypes.h>
#include <string.h>
#include <wlr/render/egl.h>
#include <wlr/render/gles2.h>
#include <wlr/render/swapchain.h>
#include <wlr/xwayland.h>

#define GIVE_BACK (16 << 20)

struct uploading_surface {
	struct shale_server *server;
	struct wl_listener commit, destroy;
	bool ignores_alpha; /* a texture of it did once */
};

static void give_back(void *data) {
	struct shale_server *server = data;
	server->uploads.idle = NULL;
	server->uploads.bytes = 0;
	server->perf.context_returns++;
	EGLDisplay display = eglGetCurrentDisplay();
	EGLContext context = eglGetCurrentContext();
	if (context != EGL_NO_CONTEXT) {
		eglMakeCurrent(display, EGL_NO_SURFACE, EGL_NO_SURFACE, EGL_NO_CONTEXT);
		eglMakeCurrent(display, EGL_NO_SURFACE, EGL_NO_SURFACE, context);
	}
}

/* A client can say that all of its surface is opaque and leave alpha below 1 in the pixels, as
 * Minecraft does. The scene then draws nothing below it, but blends a window with round corners, so
 * it would blend with the last frame. Such a texture reads alpha as 1. The client uses its buffers
 * again, so each commit says it for its own. */
static void surface_alpha_update(struct uploading_surface *entry, struct wlr_surface *surface) {
	struct wlr_texture *texture = wlr_surface_get_texture(surface);
	pixman_box32_t all = {.x2 = surface->current.width, .y2 = surface->current.height};
	bool opaque =
	    pixman_region32_contains_rectangle(&surface->opaque_region, &all) == PIXMAN_REGION_IN;
	/* shortcut: without a context it waits for the next commit, a list of the surfaces for
	 * shale_context_keep if a still window ever shows it. */
	if (texture == NULL || !wlr_texture_is_gles2(texture) ||
	    (!opaque && !entry->ignores_alpha) || eglGetCurrentContext() == EGL_NO_CONTEXT) {
		return;
	}
	struct wlr_gles2_texture_attribs attribs;
	wlr_gles2_texture_get_attribs(texture, &attribs);
	const char *version = (const char *)glGetString(GL_VERSION);
	if (!attribs.has_alpha || version == NULL || strncmp(version, "OpenGL ES 2", 11) == 0) {
		return;
	}
	if (!entry->ignores_alpha) {
		struct wlr_dmabuf_attributes dmabuf = {0};
		bool gpu = wlr_buffer_get_dmabuf(&surface->buffer->base, &dmabuf);
		shale_log_debug("alpha reads as 1: texture %s, %s, modifier 0x%" PRIx64,
				attribs.target == GL_TEXTURE_2D ? "2D" : "EXTERNAL_OES",
				gpu ? "dmabuf" : "shared memory", dmabuf.modifier);
	}
	entry->ignores_alpha = true;
	glBindTexture(attribs.target, attribs.tex);
	glTexParameteri(attribs.target, GL_TEXTURE_SWIZZLE_A, opaque ? GL_ONE : GL_ALPHA);
	glBindTexture(attribs.target, 0);
}

static void surface_commit(struct wl_listener *listener, void *data) {
	struct uploading_surface *entry = wl_container_of(listener, entry, commit);
	struct wlr_surface *surface = data;
	struct shale_uploads *uploads = &entry->server->uploads;
	struct wlr_shm_attributes shm;
	surface_alpha_update(entry, surface);
	if (!(surface->current.committed & WLR_SURFACE_STATE_BUFFER) || surface->buffer == NULL) {
		return;
	}
	/* wlroots lets go of a buffer that it copied into the texture it has. A new texture takes
	 * all of a shm buffer, and nothing of a buffer of the GPU. */
	pixman_box32_t box = *pixman_region32_extents(&surface->buffer_damage);
	if (surface->current.buffer != NULL) {
		if (!wlr_buffer_get_shm(surface->current.buffer, &shm)) {
			return;
		}
		box = (pixman_box32_t){.x2 = shm.width, .y2 = shm.height};
	}
	uploads->bytes += (size_t)(box.x2 - box.x1) * (size_t)(box.y2 - box.y1) * 4;
	if (uploads->bytes >= GIVE_BACK && uploads->idle == NULL) {
		uploads->idle = wl_event_loop_add_idle(
		    wl_display_get_event_loop(entry->server->wl_display), give_back, entry->server);
	}
}

static void surface_destroy(struct wl_listener *listener, void *data) {
	(void)data;
	struct uploading_surface *entry = wl_container_of(listener, entry, destroy);
	wl_list_remove(&entry->commit.link);
	wl_list_remove(&entry->destroy.link);
	free(entry);
}

static void new_surface(struct wl_listener *listener, void *data) {
	struct shale_server *server = wl_container_of(listener, server, uploads.new_surface);
	struct wlr_surface *surface = data;
	struct uploading_surface *entry = shale_xcalloc(1, sizeof(*entry));
	entry->server = server;
	entry->commit.notify = surface_commit;
	wl_signal_add(&surface->events.commit, &entry->commit);
	entry->destroy.notify = surface_destroy;
	wl_signal_add(&surface->events.destroy, &entry->destroy);
}

void shale_context_init(struct shale_server *server) {
	server->uploads.new_surface.notify = new_surface;
	wl_signal_add(&server->compositor->events.new_surface, &server->uploads.new_surface);
}

void shale_context_finish(struct shale_server *server) {
	wl_list_remove(&server->uploads.new_surface.link);
	if (server->uploads.idle != NULL) {
		wl_event_source_remove(server->uploads.idle);
	}
}

/* Only a render pass shows the context, and this one draws nothing. A GPU that comes or goes takes
 * the context away, so each drawn frame looks. */
void shale_context_keep(struct wlr_output *output) {
	if (eglGetCurrentContext() != EGL_NO_CONTEXT || output->swapchain == NULL) {
		return;
	}
	struct wlr_buffer *buffer = wlr_swapchain_acquire(output->swapchain);
	struct wlr_render_pass *pass =
	    buffer != NULL ? wlr_renderer_begin_buffer_pass(output->renderer, buffer, NULL) : NULL;
	if (pass != NULL) {
		EGLDisplay display = eglGetCurrentDisplay();
		EGLContext context = eglGetCurrentContext();
		wlr_render_pass_submit(pass);
		eglMakeCurrent(display, EGL_NO_SURFACE, EGL_NO_SURFACE, context);
	}
	wlr_buffer_unlock(buffer);
}
