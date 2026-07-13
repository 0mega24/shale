#include <time.h>
#include <wlr/types/wlr_output.h>
#include <wlr/types/wlr_scene.h>

#include "shale.h"

static void count_scene_buffer(struct wlr_scene_buffer *buffer,
		int sx, int sy, void *data) {
	uint64_t *count = data;
	(void)buffer;
	(void)sx;
	(void)sy;
	(*count)++;
}

void shale_render_output_frame(struct shale_output *output) {
	struct shale_server *server = output->server;
	struct wlr_scene_output *scene_output = wlr_scene_get_scene_output(
		server->scene, output->wlr_output);

	uint64_t buffer_count = 0;
	wlr_scene_output_for_each_buffer(scene_output, count_scene_buffer, &buffer_count);
	server->render_scene_last_buffers = buffer_count;
	server->render_scene_total_buffers += buffer_count;
	if (buffer_count > server->render_scene_max_buffers) {
		server->render_scene_max_buffers = buffer_count;
	}

	uint64_t damage_rects = pixman_region32_n_rects(&scene_output->damage_ring.current);
	server->render_scene_last_damage_rects = damage_rects;
	if (damage_rects > 0) {
		server->render_scene_damage_frames++;
		if (damage_rects > server->render_scene_max_damage_rects) {
			server->render_scene_max_damage_rects = damage_rects;
		}
	} else {
		server->render_scene_empty_damage_frames++;
	}

	server->render_frames++;
	struct wlr_scene_timer timer = {0};
	struct wlr_scene_output_state_options options = {0};
	struct wlr_scene_output_state_options *options_ptr = NULL;
	if (server->render_timer != NULL) {
		timer.render_timer = server->render_timer;
		options.timer = &timer;
		options_ptr = &options;
	}

	if (wlr_scene_output_commit(scene_output, options_ptr)) {
		server->render_scene_commits++;
	} else {
		server->render_scene_commit_failures++;
	}

	if (server->render_timer != NULL) {
		int64_t duration = wlr_scene_timer_get_duration_ns(&timer);
		if (duration >= 0) {
			server->render_scene_last_duration_ns = (uint64_t)duration;
			server->render_scene_total_duration_ns += (uint64_t)duration;
			server->render_scene_timer_samples++;
		}
		wlr_scene_timer_finish(&timer);
	}

	struct timespec now;
	clock_gettime(CLOCK_MONOTONIC, &now);
	wlr_scene_output_send_frame_done(scene_output, &now);
}
