// SPDX-License-Identifier: BSD-2-Clause
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <unistd.h>
#include <wayland-server-core.h>
#include <wlr/backend/headless.h>
#include <wlr/interfaces/wlr_keyboard.h>
#include <wlr/types/wlr_cursor.h>
#include <wlr/types/wlr_output_layout.h>
#include <wlr/types/wlr_seat.h>
#include <wlr/types/wlr_session_lock_v1.h>
#include <scenefx/types/wlr_scene.h>

#include "shale.h"
#include "ext-session-lock-v1-client-protocol.h"

static int failures;
#define CHECK(cond)                                                                                \
	do {                                                                                       \
		if (!(cond)) {                                                                     \
			fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond);            \
			failures++;                                                                \
		}                                                                                  \
	} while (0)
#define REQUIRE(cond)                                                                              \
	do {                                                                                       \
		if (!(cond)) {                                                                     \
			fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond);            \
			failures++;                                                                \
			return 1;                                                                  \
		}                                                                                  \
	} while (0)

static void prepare_lock(struct wlr_session_lock_v1 *lock, struct wl_client *client) {
	memset(lock, 0, sizeof(*lock));
	lock->resource = wl_resource_create(client, &ext_session_lock_v1_interface, 1, 0);
	CHECK(lock->resource != NULL);
	wl_list_init(&lock->surfaces);
	wl_signal_init(&lock->events.new_surface);
	wl_signal_init(&lock->events.unlock);
	wl_signal_init(&lock->events.destroy);
}

static void present(struct shale_output *output, uint32_t sequence, bool shown) {
	struct wlr_output_event_present event = {
	    .output = output->wlr_output,
	    .commit_seq = sequence,
	    .presented = shown,
	};
	wl_signal_emit_mutable(&output->wlr_output->events.present, &event);
}

int main(void) {
	struct shale_server server = {0};
	server.wl_display = wl_display_create();
	CHECK(server.wl_display != NULL);
	struct wl_event_loop *loop = wl_display_get_event_loop(server.wl_display);
	server.backend = wlr_headless_backend_create(loop);
	server.scene = wlr_scene_create();
	CHECK(shale_fx_scene_init(&server));
	server.output_layout = wlr_output_layout_create(server.wl_display);
	server.seat = wlr_seat_create(server.wl_display, "lock-unit");
	wl_list_init(&server.outputs);
	wl_list_init(&server.capture_toplevels);
	wl_list_init(&server.touch_points);
	wl_list_init(&server.tablet_tools);
	wl_list_init(&server.tablet_pads);
	wl_list_init(&server.children);
	wl_list_init(&server.ipc.connections);
	shale_config_init(&server);
	shale_bindings_init(&server);
	shale_easymotion_init(&server);
	shale_overview_init(&server);
	shale_input_init(&server);
	server.session_lock_manager = wlr_session_lock_manager_v1_create(server.wl_display);
	shale_session_lock_init(&server);

	struct shale_output outputs[3] = {0};
	for (int i = 0; i < 2; i++) {
		struct shale_output *output = &outputs[i];
		output->server = &server;
		output->wlr_output = wlr_headless_add_output(server.backend, 120, 80);
		CHECK(output->wlr_output != NULL);
		/* No backend is started and no frame is rendered. Model enabled
		 * outputs and deliver explicit presentation events to test
		 * ordering. */
		output->wlr_output->enabled = true;
		wlr_output_layout_add(server.output_layout, output->wlr_output, i * 120, 0);
		output->scene_output = wlr_scene_output_create(server.scene, output->wlr_output);
		wlr_scene_output_set_position(output->scene_output, i * 120, 0);
		wl_list_insert(server.outputs.prev, &output->link);
		shale_session_lock_output_init(output);
	}

	struct wlr_keyboard keyboard;
	const struct wlr_keyboard_impl keyboard_impl = {.name = "lock-unit"};
	wlr_keyboard_init(&keyboard, &keyboard_impl, "lock-unit");
	wl_signal_emit_mutable(&server.backend->events.new_input, &keyboard.base);
	char marker[] = "/tmp/shale-lock-key-XXXXXX";
	int marker_fd = mkstemp(marker);
	CHECK(marker_fd >= 0);
	close(marker_fd);
	unlink(marker);
	char *command[] = {"touch", marker};
	char err[256];
	CHECK(shale_bindings_add(&server, "a", command, 2, err, sizeof(err)));

	int fds[2];
	CHECK(socketpair(AF_UNIX, SOCK_STREAM, 0, fds) == 0);
	struct wl_client *client = wl_client_create(server.wl_display, fds[0]);
	if (client == NULL) {
		perror("wl_client_create");
		return 1;
	}
	struct wlr_session_lock_v1 first;
	prepare_lock(&first, client);
	wl_signal_emit_mutable(&server.session_lock_manager->events.new_lock, &first);
	CHECK(server.session_locked);
	CHECK(!server.session_lock_acknowledged);
	CHECK(server.session_lock == &first);
	CHECK(server.seat->keyboard_state.focused_surface == NULL);
	for (size_t i = 0; i < 2; i++) {
		REQUIRE(outputs[i].lock_cover != NULL);
		CHECK(outputs[i].lock_cover->node.enabled);
		CHECK(outputs[i].lock_cover->width == 120);
		CHECK(outputs[i].lock_cover->height == 80);
		CHECK(outputs[i].lock_cover->color[0] == 0.0f);
		CHECK(outputs[i].lock_cover->color[3] == 1.0f);
	}
	/* Stale and failed presentation notifications cannot acknowledge lock.
	 */
	outputs[0].lock_frame_pending = true;
	outputs[0].lock_commit_seq = 10;
	present(&outputs[0], 9, true);
	present(&outputs[0], 10, false);
	CHECK(!outputs[0].lock_presented);
	present(&outputs[0], 10, true);
	CHECK(outputs[0].lock_presented);
	CHECK(!server.session_lock_acknowledged);
	outputs[1].lock_frame_pending = true;
	outputs[1].lock_commit_seq = 20;
	present(&outputs[1], 20, true);
	CHECK(server.session_lock_acknowledged);

	struct wlr_keyboard_key_event key = {
	    .keycode = 30, /* evdev KEY_A */
	    .state = WL_KEYBOARD_KEY_STATE_PRESSED,
	    .update_state = true,
	};
	wlr_keyboard_notify_key(&keyboard, &key);
	wl_event_loop_dispatch(loop, 0);
	usleep(30000);
	CHECK(access(marker, F_OK) != 0);
	CHECK(!shale_session_lock_surface_allowed(&server, NULL));
	struct shale_toplevel ordinary = {.server = &server};
	shale_focus_toplevel(&ordinary, NULL);
	CHECK(server.focused_toplevel == NULL);
	CHECK(!shale_easymotion_begin(&server, NULL, err, sizeof(err)));
	CHECK(!shale_overview_open_with_options(&server, NULL, err, sizeof(err)));

	/* Lock hit-testing must not interpret cover nodes as desktop clients.
	 */
	struct wlr_surface *surface = NULL;
	double sx, sy;
	CHECK(shale_desktop_toplevel_at(&server, 5, 5, &surface, &sx, &sy) == NULL);
	CHECK(surface == NULL);

	wl_signal_emit_mutable(&first.events.destroy, NULL);
	CHECK(server.session_lock == NULL);
	CHECK(server.session_locked);
	CHECK(outputs[0].lock_cover->node.enabled);
	CHECK(!shale_overview_open_with_options(&server, NULL, err, sizeof(err)));
	CHECK(!shale_easymotion_begin(&server, NULL, err, sizeof(err)));
	key.state = WL_KEYBOARD_KEY_STATE_RELEASED;
	wlr_keyboard_notify_key(&keyboard, &key);
	key.state = WL_KEYBOARD_KEY_STATE_PRESSED;
	wlr_keyboard_notify_key(&keyboard, &key);
	usleep(30000);
	CHECK(access(marker, F_OK) != 0);

	/* New outputs receive a cover even when the lock client is gone. */
	outputs[2].server = &server;
	outputs[2].wlr_output = wlr_headless_add_output(server.backend, 200, 150);
	outputs[2].wlr_output->enabled = true;
	wlr_output_layout_add(server.output_layout, outputs[2].wlr_output, 240, 0);
	outputs[2].scene_output = wlr_scene_output_create(server.scene, outputs[2].wlr_output);
	wlr_scene_output_set_position(outputs[2].scene_output, 240, 0);
	wl_list_insert(server.outputs.prev, &outputs[2].link);
	shale_session_lock_output_init(&outputs[2]);
	shale_session_lock_output_update(&outputs[2]);
	CHECK(outputs[2].lock_cover->width == 200);
	CHECK(outputs[2].lock_cover->node.x == 240);
	CHECK(!outputs[2].lock_presented);
	outputs[2].wlr_output->scale = 2;
	outputs[2].wlr_output->transform = WL_OUTPUT_TRANSFORM_90;
	shale_session_lock_output_update(&outputs[2]);
	CHECK(outputs[2].lock_cover->width == 75);
	CHECK(outputs[2].lock_cover->height == 100);

	struct wlr_session_lock_v1 recovery;
	prepare_lock(&recovery, client);
	wl_signal_emit_mutable(&server.session_lock_manager->events.new_lock, &recovery);
	CHECK(!server.session_lock_acknowledged);
	outputs[2].lock_frame_pending = true;
	outputs[2].lock_commit_seq = 30;
	present(&outputs[2], 30, true);
	CHECK(server.session_lock_acknowledged);
	wl_signal_emit_mutable(&recovery.events.unlock, NULL);
	CHECK(!server.session_locked);
	CHECK(!server.session_lock_tree->node.enabled);
	CHECK(!outputs[0].lock_cover->node.enabled);
	wl_signal_emit_mutable(&recovery.events.destroy, NULL);
	CHECK(server.session_lock == NULL);
	CHECK(!server.session_locked);

	/* Verify input resumes after explicit unlock. */
	key.state = WL_KEYBOARD_KEY_STATE_RELEASED;
	wlr_keyboard_notify_key(&keyboard, &key);
	key.state = WL_KEYBOARD_KEY_STATE_PRESSED;
	wlr_keyboard_notify_key(&keyboard, &key);
	for (int i = 0; i < 100 && access(marker, F_OK) != 0; i++) {
		usleep(10000);
	}
	CHECK(access(marker, F_OK) == 0);
	/* touch can create the marker before it exits; reap until its entry is gone. */
	for (int i = 0; i < 100 && !wl_list_empty(&server.children); i++) {
		shale_child_reap(&server);
		usleep(10000);
	}
	CHECK(wl_list_empty(&server.children));
	unlink(marker);

	for (size_t i = 0; i < 3; i++) {
		shale_session_lock_output_finish(&outputs[i]);
		wl_list_remove(&outputs[i].link);
	}
	wlr_keyboard_finish(&keyboard);
	shale_input_finish(&server);
	shale_session_lock_finish(&server);
	shale_easymotion_finish(&server);
	shale_overview_finish(&server);
	shale_bindings_finish(&server);
	wl_client_destroy(client);
	close(fds[1]);
	wlr_backend_destroy(server.backend);
	wlr_scene_node_destroy(&server.scene->tree.node);
	shale_config_finish(&server);
	wl_display_destroy(server.wl_display);
	if (failures != 0) {
		return 1;
	}
	puts("test_session_lock: lifecycle, presentation, covers and keyboard "
	     "isolation passed");
	return 0;
}
