// SPDX-License-Identifier: BSD-2-Clause
/* LD_PRELOAD shim: the headless monitors refuse what the kernel refuses of a real one. A monitor
 * that lights up needs a buffer, and so does one that gets a mode larger than its last picture. */
#define _GNU_SOURCE
#include <dlfcn.h>

#include <wlr/backend.h>
#include <wlr/types/wlr_output.h>

typedef bool (*states_fn)(struct wlr_backend *, const struct wlr_backend_output_state *, size_t);

static bool kernel_takes(const struct wlr_output *output, const struct wlr_output_state *state) {
	int width = output->width, height = output->height;
	if ((state->committed & WLR_OUTPUT_STATE_ENABLED) ? !state->enabled : !output->enabled) {
		return true;
	}
	if (state->committed & WLR_OUTPUT_STATE_MODE) {
		bool fixed = state->mode_type == WLR_OUTPUT_STATE_MODE_FIXED;
		width = fixed ? state->mode->width : state->custom_mode.width;
		height = fixed ? state->mode->height : state->custom_mode.height;
	}
	if (state->committed & WLR_OUTPUT_STATE_BUFFER) {
		return state->buffer->width == width && state->buffer->height == height;
	}
	return output->enabled && width <= output->width && height <= output->height;
}

static bool run(const char *name, struct wlr_backend *backend,
		const struct wlr_backend_output_state *states, size_t count) {
	states_fn next;
	*(void **)&next = dlsym(RTLD_NEXT, name);
	for (size_t i = 0; i < count; i++) {
		if (!kernel_takes(states[i].output, &states[i].base)) {
			return false;
		}
	}
	return next(backend, states, count);
}

bool wlr_backend_test(struct wlr_backend *backend, const struct wlr_backend_output_state *states,
		      size_t count) {
	return run("wlr_backend_test", backend, states, count);
}

bool wlr_backend_commit(struct wlr_backend *backend, const struct wlr_backend_output_state *states,
			size_t count) {
	return run("wlr_backend_commit", backend, states, count);
}
