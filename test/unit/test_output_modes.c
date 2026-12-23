// SPDX-License-Identifier: BSD-2-Clause
#include <stdio.h>
#include <string.h>
#include <wlr/backend/interface.h>
#include <wlr/types/wlr_output.h>
#include "shale.h"

static struct wlr_output_mode *expected_mode;
static int expected_width, expected_height, expected_refresh;
static unsigned observed;
static bool inspect_state(struct wlr_backend *backend,
			  const struct wlr_backend_output_state *states, size_t len) {
	(void)backend;
	if (len != 1 || !(states[0].base.committed & WLR_OUTPUT_STATE_MODE)) {
		return false;
	}
	const struct wlr_output_state *state = &states[0].base;
	if (expected_mode) {
		if (state->mode_type == WLR_OUTPUT_STATE_MODE_FIXED &&
		    state->mode == expected_mode) {
			observed++;
		}
	} else if (state->mode_type == WLR_OUTPUT_STATE_MODE_CUSTOM &&
		   state->custom_mode.width == expected_width &&
		   state->custom_mode.height == expected_height &&
		   state->custom_mode.refresh == expected_refresh) {
		observed++;
	}
	/* Deliberately reject after inspecting preparation. No mock hardware
	 * acceptance or output-layout mutation is claimed by this test. */
	return false;
}
int main(void) {
	const struct wlr_backend_impl impl = {.test = inspect_state};
	struct wlr_backend backend;
	wlr_backend_init(&backend, &impl);
	struct shale_server server = {.backend = &backend};
	wl_list_init(&server.outputs);
	struct wlr_output output = {.enabled = true};
	wl_list_init(&output.modes);
	struct shale_output wrapper = {.wlr_output = &output};
	wl_list_insert(&server.outputs, &wrapper.link);
	struct wlr_output_mode modes[] = {
	    {.width = 2560, .height = 1440, .refresh = 59951, .preferred = true},
	    {.width = 2560, .height = 1440, .refresh = 50000},
	    {.width = 2560, .height = 1440, .refresh = 119999},
	    {.width = 1920, .height = 1080, .refresh = 59940},
	    {.width = 1920, .height = 1080, .refresh = 60000},
	    {.width = 1280, .height = 720, .refresh = 60000},
	    {.width = 1280, .height = 720, .refresh = 144000},
	};
	const size_t mode_count = sizeof(modes) / sizeof(modes[0]);
	for (size_t i = 0; i < mode_count; i++) {
		wl_list_insert(output.modes.prev, &modes[i].link);
	}
	const struct {
		const char *text;
		int mode;    /* index in modes, -1 = custom mode, -2 = parse error */
		int refresh; /* of the custom mode, in mHz */
	} cases[] = {
	    {"2560x1440", 0, 0}, /* preferred, not the highest rate */
	    {"1280x720", 6, 0},	 /* no preferred mode: the highest rate */
	    {"2560x1440@120", 2, 0},
	    {"2560x1440@120Hz", 2, 0},
	    {"2560x1440@119.999", 2, 0},
	    {"2560x1440@60", 0, 0},
	    {"1920x1080@59.94", 3, 0},
	    {"1920x1080@60", 4, 0},
	    {"2560x1440@75", -1, 75000}, /* no mode is near */
	    {"2560x1440@119.4", -1, 119400},
	    {"800x600", -1, 0},
	    {"2560x1440@", -2, 0},
	    {"2560x1440@Hz", -2, 0},
	    {"2560x1440@60hertz", -2, 0},
	    {"2560x1440@60 Hz", -2, 0},
	    {"2560x1440Hz", -2, 0},
	    {"0x1440", -2, 0},
	    {"2560x1440@-60", -2, 0},
	    {"2560x1440@0.0004", -2, 0}, /* would round to "no rate" */
	};
	unsigned failures = 0;
	for (size_t i = 0; i < sizeof(cases) / sizeof(cases[0]); i++) {
		struct shale_output_config config = {0};
		char err[128];
		bool parsed = shale_output_parse_mode(cases[i].text, &config);
		bool ok = parsed == (cases[i].mode != -2) && parsed == config.has_mode;
		if (ok && parsed) {
			expected_mode = cases[i].mode >= 0 ? &modes[cases[i].mode] : NULL;
			expected_width = config.width;
			expected_height = config.height;
			expected_refresh = cases[i].refresh;
			observed = 0;
			shale_output_configure(&server, &wrapper, &config, err, sizeof(err));
			ok = observed == 1;
		}
		if (!ok) {
			fprintf(stderr, "output modes: '%s' failed\n", cases[i].text);
			failures++;
		}
	}
	/* A mode that the file drops: the preferred one again, unless a command set another. */
	output.width = 1920;
	output.height = 1080;
	struct shale_monitor_profile_value file = {
	    .field = MON_PROFILE_MODE, .width = 1920, .height = 1080};
	struct shale_output_config start = {0};
	bool back = shale_monitor_profile_start_config(&wrapper, &file, &start) && start.has_mode &&
		    start.width == 2560 && start.refresh_mhz == 59951;
	file.width = 1280;
	if (!back || shale_monitor_profile_start_config(&wrapper, &file, &start)) {
		fprintf(stderr, "output modes: a dropped mode failed\n");
		failures++;
	}
	for (size_t i = 0; i < mode_count; i++) {
		wl_list_remove(&modes[i].link);
	}
	wl_list_remove(&wrapper.link);
	wlr_backend_finish(&backend);
	if (failures > 0) {
		return 1;
	}
	puts("output modes: OK");
	return 0;
}
