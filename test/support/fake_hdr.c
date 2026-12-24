// SPDX-License-Identifier: BSD-2-Clause
/* LD_PRELOAD shim: a headless monitor whose name is in $HDR_MONITORS can show HDR. While the file
 * $HDR_REFUSE is there, the change to it fails. Each frame of such a monitor is a line in the file
 * $HDR_LOG: "NAME hdr|sdr FORMAT WIDTH new|same BITS PASSES table|none MAX/CLL/FALL", new when the
 * frame brings the change to HDR or back, with the number of passes since the last line, if the
 * kernel has a gamma table, which has 4096 steps, and the nits that the monitor is told. The
 * bits per color of the cable come from the buffer of the last commit that may change the mode, as
 * in the DRM backend; one without a buffer gets a black one in the render format. New memory for
 * floats is full of what is no number, and so is all such memory when a new renderer comes. */
#define _GNU_SOURCE
#include <dlfcn.h>
#include <drm_fourcc.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>
#include <unistd.h>

#include <wlr/render/allocator.h>
#include <wlr/render/drm_format_set.h>
#include <wlr/render/pass.h>
#include <wlr/render/wlr_renderer.h>
#include <wlr/types/wlr_buffer.h>
#include <wlr/types/wlr_output.h>

static struct wlr_buffer *floats[32];
static struct wl_listener gone[32];

static void handle_gone(struct wl_listener *listener, void *data) {
	(void)data;
	wl_list_remove(&listener->link);
	floats[listener - gone] = NULL;
}

static void spoil(struct wlr_buffer *buffer) {
	struct wlr_shm_attributes shm;
	if (buffer == NULL || !wlr_buffer_get_shm(buffer, &shm)) {
		return;
	}
	size_t size = (size_t)shm.offset + (size_t)shm.stride * (size_t)shm.height;
	uint16_t *half = mmap(NULL, size, PROT_WRITE, MAP_SHARED, shm.fd, 0);
	if (half != MAP_FAILED) {
		memset(half, 0xff, size);
		munmap(half, size);
	}
}

struct wlr_buffer *wlr_allocator_create_buffer(struct wlr_allocator *allocator, int width,
					       int height, const struct wlr_drm_format *format) {
	struct wlr_buffer *(*next)(struct wlr_allocator *, int, int, const struct wlr_drm_format *);
	*(void **)&next = dlsym(RTLD_NEXT, "wlr_allocator_create_buffer");
	struct wlr_buffer *buffer = next(allocator, width, height, format);
	if (buffer == NULL || format->format != DRM_FORMAT_ABGR16161616F) {
		return buffer;
	}
	spoil(buffer);
	for (size_t i = 0; i < sizeof(floats) / sizeof(floats[0]); i++) {
		if (floats[i] == NULL) {
			floats[i] = buffer;
			gone[i].notify = handle_gone;
			wl_signal_add(&buffer->events.destroy, &gone[i]);
			return buffer;
		}
	}
	abort();
}

struct wlr_renderer *wlr_renderer_autocreate(struct wlr_backend *backend) {
	struct wlr_renderer *(*next)(struct wlr_backend *);
	*(void **)&next = dlsym(RTLD_NEXT, "wlr_renderer_autocreate");
	for (size_t i = 0; i < sizeof(floats) / sizeof(floats[0]); i++) {
		spoil(floats[i]);
	}
	return next(backend);
}

static unsigned passes;

struct wlr_render_pass *
wlr_renderer_begin_buffer_pass(struct wlr_renderer *renderer, struct wlr_buffer *buffer,
			       const struct wlr_buffer_pass_options *options) {
	struct wlr_render_pass *(*next)(struct wlr_renderer *, struct wlr_buffer *,
					const struct wlr_buffer_pass_options *);
	*(void **)&next = dlsym(RTLD_NEXT, "wlr_renderer_begin_buffer_pass");
	passes++;
	return next(renderer, buffer, options);
}

static bool is_fake(const struct wlr_output *output) {
	const char *monitors = getenv("HDR_MONITORS");
	return monitors != NULL && strstr(monitors, output->name) != NULL;
}

size_t wlr_output_get_gamma_size(struct wlr_output *output) { return is_fake(output) ? 4096 : 0; }

typedef bool (*state_fn)(struct wlr_output *, const struct wlr_output_state *);

static bool run(const char *name, struct wlr_output *output, const struct wlr_output_state *state) {
	state_fn next;
	*(void **)&next = dlsym(RTLD_NEXT, name);
	const char *refuse = getenv("HDR_REFUSE");
	if (!is_fake(output)) {
		return next(output, state);
	}
	output->supported_primaries = WLR_COLOR_NAMED_PRIMARIES_BT2020;
	output->supported_transfer_functions = WLR_COLOR_TRANSFER_FUNCTION_ST2084_PQ;
	bool told = (state->committed & WLR_OUTPUT_STATE_IMAGE_DESCRIPTION) != 0;
	bool changes =
	    told && (state->image_description != NULL) != (output->image_description != NULL);
	if (told && state->image_description != NULL && refuse != NULL &&
	    access(refuse, F_OK) == 0) {
		return false;
	}
	struct wlr_output_state rest = *state; /* headless knows no HDR and no table */
	rest.committed &=
	    ~(uint32_t)(WLR_OUTPUT_STATE_IMAGE_DESCRIPTION | WLR_OUTPUT_STATE_COLOR_TRANSFORM);
	bool ok = next(output, &rest);
	if (!ok || strcmp(name, "wlr_output_commit_state") != 0) {
		return ok;
	}
	if (told) {
		output->image_description = NULL;
		if (state->image_description != NULL) {
			output->WLR_PRIVATE.image_description_value = *state->image_description;
			output->image_description = &output->WLR_PRIVATE.image_description_value;
		}
	}
	/* shortcut: of one monitor, more when a test has two in HDR */
	static uint32_t bits;
	static bool table;
	if (state->committed & WLR_OUTPUT_STATE_COLOR_TRANSFORM) {
		table = state->color_transform != NULL;
	}
	struct wlr_dmabuf_attributes dmabuf;
	struct wlr_shm_attributes shm = {0};
	uint32_t format = output->render_format;
	if (state->committed & WLR_OUTPUT_STATE_BUFFER) {
		format = wlr_buffer_get_dmabuf(state->buffer, &dmabuf) ? dmabuf.format
			 : wlr_buffer_get_shm(state->buffer, &shm)     ? shm.format
								       : 0;
	}
	if (state->allow_reconfiguration) {
		bits = format == DRM_FORMAT_XBGR2101010 ? 10 : 8;
	}
	const char *log = getenv("HDR_LOG");
	FILE *f =
	    log != NULL && (state->committed & WLR_OUTPUT_STATE_BUFFER) ? fopen(log, "a") : NULL;
	if (f != NULL) {
		const struct wlr_output_image_description *is = output->image_description;
		fprintf(f, "%s %s %.4s %d %s %u %u %s %g/%g/%g\n", output->name,
			output->image_description != NULL ? "hdr" : "sdr", (const char *)&format,
			state->buffer->width, changes ? "new" : "same", bits, passes,
			table ? "table" : "none", is ? is->mastering_luminance.max : 0,
			is ? is->max_cll : 0, is ? is->max_fall : 0);
		passes = 0;
		fclose(f);
	}
	return true;
}

bool wlr_output_test_state(struct wlr_output *output, const struct wlr_output_state *state) {
	return run("wlr_output_test_state", output, state);
}

bool wlr_output_commit_state(struct wlr_output *output, const struct wlr_output_state *state) {
	return run("wlr_output_commit_state", output, state);
}
