#include <stdio.h>
#include <string.h>
#include <wlr/backend/interface.h>
#include <wlr/types/wlr_output.h>
#include "shale.h"

static struct wlr_output_mode *expected_mode;
static int expected_width, expected_height, expected_refresh;
static unsigned observed;
static bool inspect_state(struct wlr_backend *backend,
			  const struct wlr_backend_output_state *states,
			  size_t len) {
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
	struct wlr_output_mode preferred = {
	    .width = 2560, .height = 1440, .refresh = 60000, .preferred = true};
	struct wlr_output_mode fast = {
	    .width = 2560, .height = 1440, .refresh = 144000};
	wl_list_insert(&output.modes, &preferred.link);
	wl_list_insert(&output.modes, &fast.link);
	struct shale_output wrapper = {.wlr_output = &output};
	wl_list_insert(&server.outputs, &wrapper.link);
	struct shale_output_config config = {
	    .has_mode = true, .width = 2560, .height = 1440};
	char err[128];
	expected_mode = &preferred;
	if (shale_output_configure(&server, &wrapper, &config, err,
				   sizeof(err))) {
		return 1;
	}
	expected_mode = &fast;
	config.refresh_mhz = 144000;
	if (shale_output_configure(&server, &wrapper, &config, err,
				   sizeof(err))) {
		return 1;
	}
	preferred.preferred = false;
	config.refresh_mhz = 0;
	if (shale_output_configure(&server, &wrapper, &config, err,
				   sizeof(err))) {
		return 1;
	}
	expected_mode = NULL;
	expected_width = 2560;
	expected_height = 1440;
	expected_refresh = 75000;
	config.refresh_mhz = 75000;
	if (shale_output_configure(&server, &wrapper, &config, err,
				   sizeof(err))) {
		return 1;
	}
	expected_width = 1920;
	expected_height = 1080;
	expected_refresh = 0;
	config.width = 1920;
	config.height = 1080;
	config.refresh_mhz = 0;
	if (shale_output_configure(&server, &wrapper, &config, err,
				   sizeof(err))) {
		return 1;
	}
	wl_list_remove(&wrapper.link);
	wl_list_remove(&preferred.link);
	wl_list_remove(&fast.link);
	wlr_backend_finish(&backend);
	if (observed != 5) {
		fprintf(stderr,
			"mode preparation: %u/5 expected states observed\n",
			observed);
		return 1;
	}
	puts("output modes: advertised identity, preferred/highest refresh and "
	     "custom fallback PASS");
	return 0;
}
