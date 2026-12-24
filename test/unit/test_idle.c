// SPDX-License-Identifier: BSD-2-Clause
#include <math.h>
#include <stdio.h>
#include <wayland-server-core.h>
#include <wlr/backend/headless.h>
#include <wlr/types/wlr_output_layout.h>

#include "shale.h"
#include "render/fx/scene.h"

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
#define NEAR(a, b) CHECK(fabs((a) - (b)) < .002)
/* After a reversal: the test and the product read the clock one after the other. .1 is 50 ms. */
#define NEAR_REVERSED(a, b) CHECK(fabs((a) - (b)) < .1)

static void stage(struct shale_server *server, const char *action) {
	struct shale_idle_entry entry = {.timeout_ms = 1};
	snprintf(entry.action, sizeof(entry.action), "%s", action);
	shale_idle_set_entries(server, &entry, 1);
	for (int i = 0; i < 10 && server->idle.current_stage < 0; i++) {
		wl_event_loop_dispatch(wl_display_get_event_loop(server->wl_display), 10);
	}
	CHECK(server->idle.current_stage == 0);
}

int main(void) {
	struct shale_server server = {0};
	server.wl_display = wl_display_create();
	server.backend = wlr_headless_backend_create(wl_display_get_event_loop(server.wl_display));
	server.scene = wlr_scene_create();
	server.output_layout = wlr_output_layout_create(server.wl_display);
	wl_list_init(&server.capture_toplevels);
	wl_list_init(&server.outputs);
	shale_config_init(&server);
	shale_idle_init(&server);
	struct shale_output output = {.server = &server};
	output.wlr_output = wlr_headless_add_output(server.backend, 120, 80);
	output.wlr_output->enabled = true;
	wlr_output_layout_add(server.output_layout, output.wlr_output, 0, 0);
	wl_list_insert(&server.outputs, &output.link);
	wl_list_init(&server.popups);
	wl_list_init(&server.floating.entries);
	shale_scratchpad_init(&server);
	shale_placement_init(&server);
	shale_monitor_bind_output(&server, &output, "A", (struct wlr_box){0, 0, 120, 80});

	stage(&server, "dim");
	REQUIRE(server.idle.dim_overlay != NULL);
	NEAR(server.idle.dim_overlay->color[3], 0);
	uint32_t start = server.idle.dim_animation.start_ms;
	CHECK(shale_idle_tick(&server, start + 250));
	NEAR(server.idle.dim_overlay->color[3], .5 * 144.0 / 255);
	/* Reverse halfway through without jumping to either endpoint. */
	server.idle.dim_animation.start_ms = shale_now_msec() - 250;
	shale_idle_notify_activity(&server);
	NEAR_REVERSED(server.idle.dim_overlay->color[3], .5 * 144.0 / 255);
	start = server.idle.dim_animation.start_ms;
	CHECK(shale_idle_tick(&server, start + 250));
	NEAR_REVERSED(server.idle.dim_overlay->color[3], .25 * 144.0 / 255);
	CHECK(!shale_idle_tick(&server, start + 500));
	CHECK(server.idle.dim_overlay == NULL);

	shale_output_set_power(&output, false);
	CHECK(output.wlr_output->enabled);
	NEAR(output.power_overlay->color[3], 0);
	start = output.power_animation.start_ms;
	CHECK(shale_output_power_tick(&output, start + 250));
	NEAR(output.power_overlay->color[3], .5);
	output.power_animation.start_ms = shale_now_msec() - 250;
	shale_output_set_power(&output, true);
	CHECK(!output.power_off_pending);
	NEAR_REVERSED(output.power_overlay->color[3], .5);
	start = output.power_animation.start_ms;
	shale_output_power_tick(&output, start + 500);
	CHECK(output.power_overlay == NULL);
	CHECK(output.wlr_output->enabled);

	stage(&server, "off");
	CHECK(output.idle_power_off);
	start = output.power_animation.start_ms;
	CHECK(shale_output_power_tick(&output, start + 500));
	NEAR(output.power_overlay->color[3], 1);
	CHECK(output.wlr_output->enabled);
	/* Rejected scene commits must not permit the power-off yet. */
	CHECK(shale_output_power_tick(&output, start + 501));
	CHECK(output.wlr_output->enabled);
	output.power_black_committed = true;
	CHECK(!shale_output_power_tick(&output, start + 502));
	CHECK(!output.wlr_output->enabled);
	shale_idle_notify_activity(&server);
	CHECK(!output.idle_power_off);
	CHECK(output.wlr_output->enabled);
	NEAR(output.power_overlay->color[3], 1);
	start = output.power_animation.start_ms;
	CHECK(shale_output_power_tick(&output, start + 250));
	NEAR(output.power_overlay->color[3], .5);
	shale_output_power_tick(&output, start + 500);
	CHECK(output.power_overlay == NULL);

	/* Zero duration retains immediate transitions for opt-out. */
	shale_config_set(&server, "idle.fade_duration_ms", "0");
	shale_config_set(&server, "idle.power_fade_duration_ms", "0");
	stage(&server, "dim");
	NEAR(server.idle.dim_overlay->color[3], 144.0 / 255);
	shale_idle_notify_activity(&server);
	CHECK(server.idle.dim_overlay == NULL);
	shale_output_set_power(&output, false);
	CHECK(!output.wlr_output->enabled);
	shale_output_set_power(&output, true);
	CHECK(output.wlr_output->enabled);
	CHECK(output.power_overlay == NULL);

	/* Stages sharing a timeout must all run; a zero timer delay would
	 * disarm the timer and strand the later stage. */
	struct shale_idle_entry pair[2] = {{.timeout_ms = 1}, {.timeout_ms = 1}};
	snprintf(pair[0].action, sizeof(pair[0].action), "dim");
	snprintf(pair[1].action, sizeof(pair[1].action), "off");
	shale_idle_set_entries(&server, pair, 2);
	for (int i = 0; i < 20 && server.idle.current_stage < 1; i++) {
		wl_event_loop_dispatch(wl_display_get_event_loop(server.wl_display), 10);
	}
	CHECK(server.idle.current_stage == 1);
	CHECK(output.idle_power_off);
	shale_idle_notify_activity(&server);
	CHECK(!output.idle_power_off);

	/* Off by idle and then disabled: input does not switch it on, and nothing black is left. */
	stage(&server, "off");
	CHECK(output.idle_power_off && !output.wlr_output->enabled);
	shale_output_forget_power(&output);
	CHECK(output.power_overlay == NULL);
	shale_idle_notify_activity(&server);
	CHECK(!output.wlr_output->enabled);

	shale_idle_finish(&server);
	shale_placement_finish(&server);
	shale_config_finish(&server);
	wl_list_remove(&output.link);
	wlr_output_layout_destroy(server.output_layout);
	wlr_backend_destroy(server.backend);
	wlr_scene_node_destroy(&server.scene->tree.node);
	wl_display_destroy(server.wl_display);
	return failures ? 1 : 0;
}
