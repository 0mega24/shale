// SPDX-License-Identifier: BSD-2-Clause
/* LD_PRELOAD shim: tells where the pixels are that a monitor shows now, so a test can compare them
 * with what a capture client gets. $MONITOR_MEMORY/NAME has the path of the memory, its offset,
 * the stride, the width and the height. It needs the udmabuf buffers of the software renderer.
 * A real monitor waits for the GPU, and a frame is in the memory only then, so it waits here too.
 * While $MONITOR_MEMORY/row has a number, NAME.rows gets a line for each frame: the time in ms, and
 * the colors in that row of pixels with their widths.
 * While $MONITOR_MEMORY/slow has two numbers, a timer of so many ms that starts takes so many times
 * as long, so a test can tell what waits for it from what a busy machine does late. While
 * $MONITOR_MEMORY/no-second is there, the scene draws into no buffer but the next of the monitor.
 */
#define _GNU_SOURCE
#include <dlfcn.h>
#include <stdio.h>
#include <stdlib.h>
#include <sys/mman.h>
#include <time.h>
#include <unistd.h>

#include <wayland-server-core.h>
#include <wlr/types/wlr_buffer.h>
#include <wlr/types/wlr_output.h>
#include <wlr/types/wlr_scene.h>

static void write_row(const char *directory, const char *name,
		      const struct wlr_shm_attributes *shm) {
	char path[512];
	int row = -1;
	snprintf(path, sizeof(path), "%s/row", directory);
	FILE *f = fopen(path, "r");
	if (f == NULL || fscanf(f, "%d", &row) != 1 || row < 0 || row >= shm->height) {
		row = -1;
	}
	if (f != NULL) {
		fclose(f);
	}
	size_t size = (size_t)shm->offset + (size_t)shm->stride * (size_t)shm->height;
	void *map = row < 0 ? MAP_FAILED : mmap(NULL, size, PROT_READ, MAP_SHARED, shm->fd, 0);
	if (map == MAP_FAILED) {
		return;
	}
	snprintf(path, sizeof(path), "%s/%s.rows", directory, name);
	f = fopen(path, "a");
	if (f != NULL) {
		const uint32_t *pixels =
		    (const void *)((char *)map + shm->offset + (ptrdiff_t)row * shm->stride);
		struct timespec now;
		clock_gettime(CLOCK_MONOTONIC, &now);
		fprintf(f, "%ld", (long)now.tv_sec * 1000 + now.tv_nsec / 1000000);
		for (int x = 0, start = 0; x < shm->width; x++) {
			if (x + 1 == shm->width || pixels[x + 1] != pixels[start]) {
				fprintf(f, " %06x:%d", pixels[start] & 0xffffff, x + 1 - start);
				start = x + 1;
			}
		}
		fputc('\n', f);
		fclose(f);
	}
	munmap(map, size);
}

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
	write_row(directory, output->name, &shm);
	return true;
}

int wl_event_source_timer_update(struct wl_event_source *source, int ms) {
	int (*update)(struct wl_event_source *, int);
	*(void **)&update = dlsym(RTLD_NEXT, "wl_event_source_timer_update");
	const char *directory = getenv("MONITOR_MEMORY");
	char path[512];
	int slow = 0, times = 1;
	snprintf(path, sizeof(path), "%s/slow", directory != NULL ? directory : "");
	FILE *f = ms > 0 ? fopen(path, "r") : NULL;
	if (f != NULL) {
		if (fscanf(f, "%d %d", &slow, &times) != 2 || slow != ms) {
			times = 1;
		}
		fclose(f);
	}
	return update(source, ms * times);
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
