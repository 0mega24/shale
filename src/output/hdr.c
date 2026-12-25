// SPDX-License-Identifier: BSD-2-Clause
/* A monitor in HDR. wlroots tells the kernel, and its GLES2 renderer converts no colors. So the
 * scene is drawn as always, into a picture that holds more light than white has, and the last pass
 * (last_pass.c) makes the signal of the monitor from it: PQ, BT.2020, 10 bit. A fullscreen window
 * that has this signal goes to the monitor without a pass, any other one is drawn by draw.c.
 * The gamma table of a night light is for the colors of the desktop, and the kernel would use it on
 * the signal. So in HDR the last pass does what it says, and the kernel has none. */
#include <drm_fourcc.h>
#include <stdlib.h>
#include <string.h>
#include <wlr/types/wlr_color_management_v1.h>
#include <wlr/types/wlr_gamma_control_v1.h>
#include <wlr/types/wlr_output.h>

#include "render/fx/scene.h"
#include "shale.h"

static bool is_able(const struct wlr_output *wo) {
	return (wo->supported_primaries & WLR_COLOR_NAMED_PRIMARIES_BT2020) != 0 &&
	       (wo->supported_transfer_functions & WLR_COLOR_TRANSFER_FUNCTION_ST2084_PQ) != 0;
}

void shale_hdr_configure(struct shale_output *output) {
	bool wanted = false;
	double white = FX_WHITE;
	if (output->monitor != 0) {
		shale_config_parse_bool(
		    shale_config_get_for_monitor(output->server, output->monitor, "hdr"), &wanted);
		white = strtod(
		    shale_config_get_for_monitor(output->server, output->monitor, "sdr_brightness"),
		    NULL);
	}
	if (wanted && !is_able(output->wlr_output)) {
		shale_log_warn("monitor %s has no HDR", output->wlr_output->name);
		wanted = false;
	}
	if (wanted != output->hdr || (wanted && white != output->sdr_brightness)) {
		output->hdr = wanted;
		output->sdr_brightness = white;
		shale_output_redraw(output); /* the buffers of the monitor have the old colors */
		shale_last_pass_update(output);
	}
}

struct wlr_gamma_control_v1 *shale_hdr_night_light(const struct shale_output *output) {
	struct wlr_gamma_control_manager_v1 *manager = output->server->gamma_control_manager;
	struct wlr_gamma_control_v1 *control =
	    manager != NULL ? wlr_gamma_control_manager_v1_get_control(manager, output->wlr_output)
			    : NULL;
	return control != NULL && control->table != NULL ? control : NULL;
}

/* What stays 0 is not known: the light of the desktop is not that of one film. A fullscreen one
 * says how bright it is, and the monitor fits its tone curve to that. shortcut: only for the main
 * surface, more when a program has its film on a subsurface. */
static struct wlr_output_image_description find_signal(const struct shale_output *output) {
	struct wlr_output_image_description signal = {
	    .primaries = WLR_COLOR_NAMED_PRIMARIES_BT2020,
	    .transfer_function = WLR_COLOR_TRANSFER_FUNCTION_ST2084_PQ,
	};
	struct shale_toplevel *film = shale_output_fullscreen(output);
	struct wlr_surface *surface = film != NULL ? shale_toplevel_surface(film) : NULL;
	const struct wlr_image_description_v1_data *says =
	    surface != NULL ? wlr_surface_get_image_description_v1_data(surface) : NULL;
	if (says != NULL && says->tf_named == WP_COLOR_MANAGER_V1_TRANSFER_FUNCTION_ST2084_PQ) {
		signal.mastering_display_primaries = says->mastering_display_primaries;
		signal.mastering_luminance.min = says->mastering_luminance.min;
		signal.mastering_luminance.max = says->mastering_luminance.max;
		signal.max_cll = says->max_cll;
		signal.max_fall = says->max_fall;
	}
	return signal;
}

/* A monitor may want a new mode for other numbers, and then it keeps the ones that it has. */
static void tell_light(struct shale_output *output, struct wlr_output_state *state) {
	const struct wlr_output_image_description signal = find_signal(output);
	/* A difference that is none costs one test. */
	/* NOLINTNEXTLINE(bugprone-suspicious-memory-comparison) */
	if (memcmp(&signal, &output->hdr_signal, sizeof(signal)) == 0) {
		return;
	}
	output->hdr_signal = signal;
	struct wlr_output_state change;
	wlr_output_state_init(&change);
	if (wlr_output_state_set_image_description(&change, &signal) &&
	    wlr_output_test_state(output->wlr_output, &change)) {
		wlr_output_state_set_image_description(state, &signal);
	}
	wlr_output_state_finish(&change);
}

/* The signal changes together with the first frame that has it. */
bool shale_hdr_switch(struct shale_output *output, struct wlr_output_state *state) {
	bool on = output->hdr && output->mirror_source == NULL;
	if (on == (output->wlr_output->image_description != NULL)) {
		if (on) {
			tell_light(output, state);
		}
		return false;
	}
	output->hdr_signal = find_signal(output);
	if (!wlr_output_state_set_image_description(state, on ? &output->hdr_signal : NULL)) {
		return false;
	}
	wlr_gamma_control_v1_apply(on ? NULL : shale_hdr_night_light(output), state);
	state->allow_reconfiguration = true; /* the cable gets more bits */
	return true;
}

bool shale_hdr_make_buffers(struct shale_output *output, struct wlr_output_state *state) {
	wlr_output_state_set_render_format(state, DRM_FORMAT_XBGR2101010);
	bool ok = wlr_output_configure_primary_swapchain(output->wlr_output, state,
							 &output->hdr_swapchain);
	state->committed &= ~(uint32_t)WLR_OUTPUT_STATE_RENDER_FORMAT;
	return ok;
}

void shale_hdr_refuse(struct shale_output *output) {
	shale_log_error("monitor %s rejected HDR and keeps its current mode",
			output->wlr_output->name);
	output->hdr = false;
	shale_output_redraw(output);
	shale_last_pass_update(output);
}
