#include <assert.h>
#include <fcntl.h>
#include <stdio.h>
#include <unistd.h>
#include <wlr/backend/interface.h>
#include <wlr/interfaces/wlr_buffer.h>
#include <wlr/render/drm_syncobj.h>
#include <wlr/render/interface.h>
#include <wlr/types/wlr_compositor.h>
#include "shale.h"

static int drm_fd;
static bool destroyed;
static int backend_fd(struct wlr_backend *backend) {
	(void)backend;
	return drm_fd;
}
static int renderer_fd(struct wlr_renderer *renderer) {
	(void)renderer;
	return drm_fd;
}
static void buffer_destroy(struct wlr_buffer *buffer) {
	wlr_buffer_finish(buffer);
	destroyed = true;
}
int main(void) {
	drm_fd = open("/dev/dri/renderD128", O_RDWR | O_CLOEXEC);
	if (drm_fd < 0) {
		puts("SKIP: no render node for real DRM timeline test");
		return 77;
	}
	struct wlr_drm_syncobj_timeline *timeline =
	    wlr_drm_syncobj_timeline_create(drm_fd);
	if (!timeline) {
		close(drm_fd);
		return 77;
	}
	const struct wlr_backend_impl backend_impl = {.get_drm_fd = backend_fd};
	struct wlr_backend backend;
	wlr_backend_init(&backend, &backend_impl);
	const struct wlr_renderer_impl renderer_impl = {.get_drm_fd =
							    renderer_fd};
	struct wlr_renderer renderer = {0};
	renderer.WLR_PRIVATE.impl = &renderer_impl;
	struct shale_server server = {.backend = &backend,
				      .renderer = &renderer};
	server.wl_display = wl_display_create();
	server.compositor = wlr_compositor_create(server.wl_display, 5, NULL);
	server.scene = wlr_scene_create();
	assert(shale_syncobj_init(&server) && !server.syncobj);
	backend.features.timeline = renderer.features.timeline = true;
	assert(shale_syncobj_init(&server) && server.syncobj);
	const struct wlr_buffer_impl buffer_impl = {.destroy = buffer_destroy};
	struct wlr_buffer buffer;
	wlr_buffer_init(&buffer, &buffer_impl, 16, 16);
	struct wlr_scene_buffer *source =
	    wlr_scene_buffer_create(&server.scene->tree, NULL);
	struct wlr_scene_buffer *copy =
	    wlr_scene_buffer_create(&server.scene->tree, NULL);
	const struct wlr_scene_buffer_set_buffer_options options = {
	    .wait_timeline = timeline, .wait_point = 12};
	wlr_scene_buffer_set_buffer_with_options(source, &buffer, &options);
	shale_scene_buffer_copy_buffer(copy, source);
	assert(copy->WLR_PRIVATE.wait_timeline == timeline &&
	       copy->WLR_PRIVATE.wait_point == 12);
	shale_syncobj_track_scene(&server);
	for (unsigned i = 0; i < 100; i++) {
		shale_syncobj_track_scene(&server);
	}
	assert(wl_list_length(&source->events.output_sample.listener_list) ==
	       1);
	assert(wl_list_length(&copy->events.output_sample.listener_list) == 1);
	struct wlr_scene_output_sample_event sample = {
	    .release_timeline = timeline, .release_point = 20};
	wl_signal_emit_mutable(&copy->events.output_sample, &sample);
	wlr_scene_node_destroy(&copy->node);
	wlr_scene_node_destroy(&source->node);
	assert(buffer.n_locks ==
	       1); /* GPU read still owns the snapshot buffer. */
	struct wl_event_loop *loop =
	    wl_display_get_event_loop(server.wl_display);
	wl_event_loop_dispatch(loop, 0);
	assert(buffer.n_locks == 1);
	assert(wlr_drm_syncobj_timeline_signal(timeline, 20));
	for (unsigned i = 0; i < 20 && buffer.n_locks; i++) {
		wl_event_loop_dispatch(loop, 20);
	}
	assert(buffer.n_locks == 0 && !destroyed);
	wlr_buffer_drop(&buffer);
	assert(destroyed);
	/* Finishing with live nodes must detach the node-local registrations,
	 * and a new owner must be able to track the same node again. */
	struct wlr_scene_buffer *live =
	    wlr_scene_buffer_create(&server.scene->tree, NULL);
	shale_syncobj_track_scene(&server);
	assert(wl_list_length(&live->events.output_sample.listener_list) == 1);
	shale_syncobj_finish(&server);
	assert(wl_list_empty(&live->events.output_sample.listener_list));
	assert(shale_syncobj_init(&server) && server.syncobj);
	shale_syncobj_track_scene(&server);
	assert(wl_list_length(&live->events.output_sample.listener_list) == 1);
	shale_syncobj_finish(&server);
	assert(wl_list_empty(&live->events.output_sample.listener_list));
	wlr_scene_node_destroy(&server.scene->tree.node);
	wl_display_destroy(server.wl_display);
	wlr_backend_finish(&backend);
	wlr_drm_syncobj_timeline_unref(timeline);
	close(drm_fd);
	puts(
	    "syncobj: capability gate, copied acquire point, real DRM timeline "
	    "delayed snapshot release PASS; no KMS/NVIDIA rendering exercised");
	return 0;
}
