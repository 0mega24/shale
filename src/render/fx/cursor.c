// SPDX-License-Identifier: BSD-2-Clause
/* The pointer on a cursor plane that takes only linear buffers, of a renderer that cannot draw into
 * them: NVIDIA. wlroots finds no format there and draws the pointer into each frame. But it looks
 * for a format only when it makes the buffers of the plane, so we make them: memory of the card
 * that the CPU can write, each with a buffer that the renderer can draw into. After a pass the GPU
 * copies to memory of the CPU, and once it is done the CPU copies to the plane. On a busy card that
 * takes 100 ms and more, so nothing waits for it: until then the plane has the picture before, at
 * its own hot spot. */
#include <EGL/egl.h>
#include <EGL/eglext.h>
#include <GLES3/gl3.h>

#include <GLES2/gl2ext.h>
#include <drm_fourcc.h>
#include <fcntl.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>
#include <unistd.h>
#include <wlr/backend.h>
#include <wlr/interfaces/wlr_buffer.h>
#include <wlr/interfaces/wlr_output.h>
#include <wlr/render/allocator.h>
#include <wlr/render/swapchain.h>
#include <wlr/util/transform.h>
#include <xf86drm.h>
#include <xf86drmMode.h>

#include "render/fx/fx.h"
#include "shale.h"

struct picture {
	uint64_t number; /* 0: none */
	int hot_x, hot_y;
};

struct cursor_plane {
	struct wlr_output *output;
	uint32_t resets; /* of the renderer, when the copy began */
	int width, height;
	int buffers;		      /* that are alive */
	struct cursor_buffer *newest; /* the last one drawn into, so the one on the plane */
	struct picture drawn, read, shown;
	uint32_t *pixels; /* of the one shown: the memory of the card is slow to read */
	GLuint copy;	  /* of the one that is read, 0: the GPU copies nothing */
	int fence;
	struct wl_event_source *done;
	struct wl_listener gone; /* the output, while something still holds a buffer */
};

struct cursor_buffer {
	struct wlr_buffer base;
	struct cursor_plane *plane;
	struct wlr_buffer *drawn;
	void *data;
	size_t size;
	struct wlr_dmabuf_attributes dmabuf;
};

static const struct wlr_buffer_impl buffer_impl;

static struct cursor_buffer *from_buffer(struct wlr_buffer *base) {
	struct cursor_buffer *buffer = NULL;
	return base->impl == &buffer_impl ? wl_container_of(base, buffer, base) : NULL;
}

static void fence_close(struct cursor_plane *plane) {
	if (plane->done != NULL) {
		wl_event_source_remove(plane->done);
		plane->done = NULL;
		close(plane->fence);
	}
}

static void handle_gone(struct wl_listener *listener, void *data) {
	(void)data;
	struct cursor_plane *plane = wl_container_of(listener, plane, gone);
	fence_close(plane);
	wl_list_remove(&plane->gone.link);
	wl_list_init(&plane->gone.link);
}

/* shortcut: without a context a copy that is under way stays until the end of the context, 256 KiB
 * for a monitor that leaves at that moment. */
static void plane_destroy(struct cursor_plane *plane) {
	fence_close(plane);
	wl_list_remove(&plane->gone.link);
	free(plane->pixels);
	free(plane);
}

static void buffer_destroy(struct wlr_buffer *base) {
	struct cursor_buffer *buffer = from_buffer(base);
	struct cursor_plane *plane = buffer->plane;
	wlr_buffer_finish(base);
	if (plane->newest == buffer) {
		plane->newest = NULL;
	}
	if (--plane->buffers == 0) {
		plane_destroy(plane);
	}
	wlr_buffer_drop(buffer->drawn);
	munmap(buffer->data, buffer->size);
	wlr_dmabuf_attributes_finish(&buffer->dmabuf);
	free(buffer);
}

static bool buffer_get_dmabuf(struct wlr_buffer *base, struct wlr_dmabuf_attributes *dmabuf) {
	*dmabuf = from_buffer(base)->dmabuf;
	return true;
}

static const struct wlr_buffer_impl buffer_impl = {
    .destroy = buffer_destroy,
    .get_dmabuf = buffer_get_dmabuf,
};

/* Memory of the card. The mapping and the file keep it, so its handle goes at once: wlroots makes
 * and closes its own on the same fd. */
static bool allocate(struct cursor_buffer *buffer, int fd, int width, int height) {
	uint32_t handle, stride;
	uint64_t size, offset;
	int prime = -1;
	if (drmModeCreateDumbBuffer(fd, (uint32_t)width, (uint32_t)height, 32, 0, &handle, &stride,
				    &size) != 0) {
		return false;
	}
	void *data = drmModeMapDumbBuffer(fd, handle, &offset) == 0
			 ? mmap(NULL, size, PROT_READ | PROT_WRITE, MAP_SHARED, fd, (off_t)offset)
			 : MAP_FAILED;
	bool ok = data != MAP_FAILED && drmPrimeHandleToFD(fd, handle, DRM_CLOEXEC, &prime) == 0;
	drmModeDestroyDumbBuffer(fd, handle);
	if (!ok) {
		if (data != MAP_FAILED) {
			munmap(data, size);
		}
		return false;
	}
	buffer->data = data;
	buffer->size = size;
	buffer->dmabuf = (struct wlr_dmabuf_attributes){
	    .width = width,
	    .height = height,
	    .format = DRM_FORMAT_ARGB8888,
	    .modifier = DRM_FORMAT_MOD_LINEAR,
	    .n_planes = 1,
	    .stride = {stride},
	    .fd = {prime},
	};
	return true;
}

static struct wlr_buffer *buffer_create(struct cursor_plane *plane, int fd,
					const struct wlr_drm_format *format) {
	struct cursor_buffer *buffer = shale_xcalloc(1, sizeof(*buffer));
	buffer->drawn = wlr_allocator_create_buffer(plane->output->allocator, plane->width,
						    plane->height, format);
	if (buffer->drawn == NULL || !allocate(buffer, fd, plane->width, plane->height)) {
		wlr_buffer_drop(buffer->drawn);
		free(buffer);
		return NULL;
	}
	wlr_buffer_init(&buffer->base, &buffer_impl, plane->width, plane->height);
	buffer->plane = plane;
	plane->buffers++;
	return &buffer->base;
}

/* In no public header. */
const struct wlr_drm_format_set *wlr_renderer_get_render_formats(struct wlr_renderer *renderer);

void shale_fx_cursor_plane(struct wlr_output *output) {
	const struct wlr_output_impl *impl = output->impl;
	int fd = wlr_backend_get_drm_fd(output->backend);
	if (fx_renderer_from(output->renderer) == NULL || impl->get_cursor_formats == NULL ||
	    impl->get_cursor_sizes == NULL || fd < 0) {
		return;
	}
	const struct wlr_drm_format_set *taken =
	    impl->get_cursor_formats(output, output->allocator->buffer_caps);
	const struct wlr_drm_format *drawn = wlr_drm_format_set_get(
	    wlr_renderer_get_render_formats(output->renderer), DRM_FORMAT_ARGB8888);
	if (taken == NULL || drawn == NULL ||
	    !wlr_drm_format_set_has(taken, DRM_FORMAT_ARGB8888, DRM_FORMAT_MOD_LINEAR)) {
		return;
	}
	for (size_t i = 0; i < drawn->len; i++) {
		if (wlr_drm_format_set_has(taken, DRM_FORMAT_ARGB8888, drawn->modifiers[i])) {
			return; /* wlroots can do it */
		}
	}
	/* shortcut: the first size, for NVIDIA has one. wlroots draws a larger pointer into the
	 * frame. */
	size_t count = 0;
	const struct wlr_output_cursor_size *size = impl->get_cursor_sizes(output, &count);
	if (count == 0) {
		return;
	}
	struct wlr_swapchain *chain =
	    wlr_swapchain_create(output->allocator, size->width, size->height, drawn);
	if (chain == NULL) {
		return;
	}
	struct cursor_plane *plane = shale_xcalloc(1, sizeof(*plane));
	*plane = (struct cursor_plane){
	    .output = output,
	    .width = size->width,
	    .height = size->height,
	    .pixels = shale_xcalloc((size_t)size->width * (size_t)size->height, 4),
	};
	plane->gone.notify = handle_gone;
	wl_signal_add(&output->events.destroy, &plane->gone);
	for (int i = 0; i < WLR_SWAPCHAIN_CAP; i++) {
		chain->slots[i].buffer = buffer_create(plane, fd, drawn);
		if (chain->slots[i].buffer == NULL) {
			shale_log_error(
			    "monitor %s: no memory for the cursor plane, so each move of "
			    "the pointer draws a frame",
			    output->name);
			if (i == 0) {
				plane_destroy(plane);
			}
			wlr_swapchain_destroy(chain);
			return;
		}
	}
	wlr_swapchain_destroy(output->cursor_swapchain);
	output->cursor_swapchain = chain;
	shale_log_debug("monitor %s: the CPU copies the pointer to the cursor plane", output->name);
}

struct wlr_buffer *fx_cursor_drawn(struct wlr_buffer *base) {
	struct cursor_buffer *buffer = from_buffer(base);
	return buffer != NULL ? buffer->drawn : base;
}

/* The picture that shows, so that its hot spot is where the one of the drawn picture is. */
static void show(struct cursor_plane *plane) {
	struct cursor_buffer *buffer = plane->newest;
	int stride = (int)buffer->dmabuf.stride[0], width = plane->width;
	int dx = plane->drawn.hot_x - plane->shown.hot_x,
	    dy = plane->drawn.hot_y - plane->shown.hot_y;
	int left = clamp_int(dx, 0, width), right = clamp_int(width + dx, 0, width);
	for (int y = 0; y < plane->height; y++) {
		uint32_t *row = (void *)((char *)buffer->data + (ptrdiff_t)y * stride);
		int from = y - dy;
		if (plane->shown.number == 0 || from < 0 || from >= plane->height) {
			memset(row, 0, (size_t)width * 4);
			continue;
		}
		/* The monitor can read this row now, so nothing is empty that has a color after. */
		memset(row, 0, (size_t)left * 4);
		memcpy(row + left, plane->pixels + (ptrdiff_t)from * width + (left - dx),
		       (size_t)(right - left) * 4);
		memset(row + right, 0, (size_t)(width - right) * 4);
	}
}

/* A file that is readable once the GPU has done all so far, or -1. */
static int fence_create(void) {
	PFNEGLCREATESYNCKHRPROC create = (void *)eglGetProcAddress("eglCreateSyncKHR");
	PFNEGLDESTROYSYNCKHRPROC destroy = (void *)eglGetProcAddress("eglDestroySyncKHR");
	PFNEGLDUPNATIVEFENCEFDANDROIDPROC get_fd =
	    (void *)eglGetProcAddress("eglDupNativeFenceFDANDROID");
	EGLDisplay display = eglGetCurrentDisplay();
	EGLSyncKHR sync = create != NULL && destroy != NULL && get_fd != NULL
			      ? create(display, EGL_SYNC_NATIVE_FENCE_ANDROID, NULL)
			      : EGL_NO_SYNC_KHR;
	if (sync == EGL_NO_SYNC_KHR) {
		return -1;
	}
	glFlush();
	int fd = get_fd(display, sync);
	destroy(display, sync);
	return fd;
}

static int handle_done(int fd, uint32_t mask, void *data);

/* A reset of the GPU takes a copy that is under way. */
static struct fx_renderer *renderer_now(struct cursor_plane *plane) {
	struct fx_renderer *renderer = fx_renderer_from(plane->output->renderer);
	if (plane->resets != renderer->resets) {
		plane->resets = renderer->resets;
		plane->copy = 0;
		fence_close(plane);
	}
	return renderer;
}

/* Takes the picture that the GPU copied, if there is one, and lets it copy the newest one. */
static bool turn(struct cursor_plane *plane) {
	size_t size = (size_t)plane->width * (size_t)plane->height * 4;
	struct wlr_render_pass *pass =
	    wlr_renderer_begin_buffer_pass(renderer_now(plane)->inner, plane->newest->drawn, NULL);
	if (pass == NULL) {
		return false;
	}
	const char *version = (const char *)glGetString(GL_VERSION);
	if (version == NULL || strncmp(version, "OpenGL ES 2", 11) == 0) {
		wlr_render_pass_submit(pass);
		return false; /* no pixel buffers: wlroots draws the pointer into the frame */
	}
	do {
		if (plane->copy != 0) {
			glBindBuffer(GL_PIXEL_PACK_BUFFER, plane->copy);
			const void *pixels = glMapBufferRange(GL_PIXEL_PACK_BUFFER, 0,
							      (GLsizeiptr)size, GL_MAP_READ_BIT);
			if (pixels != NULL) {
				memcpy(plane->pixels, pixels, size);
				glUnmapBuffer(GL_PIXEL_PACK_BUFFER);
				plane->shown = plane->read;
			}
			glDeleteBuffers(1, &plane->copy);
			plane->copy = 0;
		}
		if (plane->read.number == plane->drawn.number) {
			break;
		}
		plane->read = plane->drawn;
		glGenBuffers(1, &plane->copy);
		glBindBuffer(GL_PIXEL_PACK_BUFFER, plane->copy);
		glBufferData(GL_PIXEL_PACK_BUFFER, (GLsizeiptr)size, NULL, GL_STREAM_READ);
		glReadPixels(0, 0, plane->width, plane->height, GL_BGRA_EXT, GL_UNSIGNED_BYTE,
			     NULL);
		plane->fence = fence_create();
		if (plane->fence >= 0) {
			plane->done = wl_event_loop_add_fd(plane->output->event_loop, plane->fence,
							   WL_EVENT_READABLE, handle_done, plane);
		}
	} while (plane->done == NULL); /* no fence: the map waits */
	glBindBuffer(GL_PIXEL_PACK_BUFFER, 0);
	return wlr_render_pass_submit(pass);
}

static int handle_done(int fd, uint32_t mask, void *data) {
	(void)fd, (void)mask;
	struct cursor_plane *plane = data;
	fence_close(plane);
	if (plane->newest != NULL && turn(plane)) {
		show(plane);
		wlr_output_update_needs_frame(plane->output);
	}
	return 0;
}

bool fx_cursor_copy(struct wlr_buffer *base) {
	struct cursor_buffer *buffer = from_buffer(base);
	if (buffer == NULL) {
		return true;
	}
	struct cursor_plane *plane = buffer->plane;
	struct wlr_output *output = plane->output;
	struct wlr_box hot = {0};
	struct wlr_output_cursor *cursor;
	wl_list_for_each(cursor, &output->cursors, link) {
		if (cursor->enabled &&
		    (output->hardware_cursor == NULL || output->hardware_cursor == cursor)) {
			hot = (struct wlr_box){.x = cursor->hotspot_x, .y = cursor->hotspot_y};
			break;
		}
	}
	wlr_box_transform(&hot, &hot, wlr_output_transform_invert(output->transform), plane->width,
			  plane->height);
	plane->newest = buffer;
	plane->drawn = (struct picture){plane->drawn.number + 1, hot.x, hot.y};
	if (output->cursor_front_buffer == NULL) {
		plane->shown.number = 0; /* no pointer was on the plane */
	}
	renderer_now(plane);
	bool ok = plane->copy != 0 || turn(plane);
	show(plane);
	return ok;
}
