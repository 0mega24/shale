// SPDX-License-Identifier: BSD-2-Clause
/* LD_PRELOAD shim: tells where the pixels are that a monitor shows now, so a test can compare them
 * with what a capture client gets. $MONITOR_MEMORY/NAME has the path of the memory, its offset,
 * the stride, the width and the height. It needs the udmabuf buffers of the software renderer.
 * A real monitor waits for the GPU, and a frame is in the memory only then, so it waits here too.
 * While $MONITOR_MEMORY/no-second is there, the scene draws into no buffer but the next of the
 * monitor. */
#define _GNU_SOURCE
#include <dlfcn.h>
#include <stdio.h>
#include <stdlib.h>
#include <unistd.h>

#include <wlr/types/wlr_buffer.h>
#include <wlr/types/wlr_output.h>
#include <wlr/types/wlr_scene.h>

bool wlr_output_commit_state(struct wlr_output *output, const struct wlr_output_state *state) {
	bool (*commit)(struct wlr_output *, const struct wlr_output_state *);
	*(void **)&commit = dlsym(RTLD_NEXT, "wlr_output_commit_state");
	void (*finish)(void);
	*(void **)&finish = dlsym(RTLD_DEFAULT, "glFinish");
	finish();
	if (!commit(output, state)) {
		return false;
	}
	const char *directory = getenv("MONITOR_MEMORY");
	struct wlr_shm_attributes shm;
	if (directory == NULL || !(state->committed & WLR_OUTPUT_STATE_BUFFER) ||
	    !wlr_buffer_get_shm(state->buffer, &shm)) {
		return true;
	}
	char path[512], new_path[520];
	snprintf(path, sizeof(path), "%s/%s", directory, output->name);
	snprintf(new_path, sizeof(new_path), "%s.new", path);
	FILE *f = fopen(new_path, "w");
	if (f != NULL) {
		fprintf(f, "/proc/%d/fd/%d %ld %d %d %d\n", (int)getpid(), shm.fd, (long)shm.offset,
			shm.stride, shm.width, shm.height);
		fclose(f);
		rename(new_path, path);
	}
	return true;
}

bool wlr_scene_output_build_state(struct wlr_scene_output *output, struct wlr_output_state *state,
				  const struct wlr_scene_output_state_options *options) {
	bool (*build)(struct wlr_scene_output *, struct wlr_output_state *,
		      const struct wlr_scene_output_state_options *);
	*(void **)&build = dlsym(RTLD_NEXT, "wlr_scene_output_build_state");
	const char *directory = getenv("MONITOR_MEMORY");
	char path[512];
	snprintf(path, sizeof(path), "%s/no-second", directory != NULL ? directory : "");
	bool second = options != NULL && options->swapchain != NULL &&
		      options->swapchain != output->output->swapchain;
	return !(second && access(path, F_OK) == 0) && build(output, state, options);
}
