// SPDX-License-Identifier: BSD-2-Clause
/* Text to and from an output: its identity, the names of the transforms, a mode. */
#include <limits.h>
#include <math.h>
#include <stdio.h>
#include <string.h>

#include "shale.h"

static const char *text_or(const char *text, const char *fallback) {
	return text != NULL && text[0] != '\0' ? text : fallback;
}

struct shale_monitor_identity shale_output_identity_parts(const struct wlr_output *output) {
	return (struct shale_monitor_identity){
	    .make = text_or(output->make, "unknown"),
	    .model = text_or(output->model, "unknown"),
	    .serial = text_or(output->serial, text_or(output->name, "")),
	};
}

void shale_output_identity_string(const struct wlr_output *output, char *out, size_t outlen) {
	struct shale_monitor_identity id = shale_output_identity_parts(output);
	snprintf(out, outlen, "%s:%s:%s", id.make, id.model, id.serial);
}

bool shale_output_transform_parse(const char *value, enum wl_output_transform *transform) {
	static const struct {
		const char *name;
		enum wl_output_transform transform;
	} values[] = {
	    {"normal", WL_OUTPUT_TRANSFORM_NORMAL},
	    {"0", WL_OUTPUT_TRANSFORM_NORMAL},
	    {"90", WL_OUTPUT_TRANSFORM_90},
	    {"180", WL_OUTPUT_TRANSFORM_180},
	    {"270", WL_OUTPUT_TRANSFORM_270},
	    {"flipped", WL_OUTPUT_TRANSFORM_FLIPPED},
	    {"flipped-90", WL_OUTPUT_TRANSFORM_FLIPPED_90},
	    {"flipped-180", WL_OUTPUT_TRANSFORM_FLIPPED_180},
	    {"flipped-270", WL_OUTPUT_TRANSFORM_FLIPPED_270},
	};
	for (size_t i = 0; i < sizeof(values) / sizeof(values[0]); i++) {
		if (strcmp(value, values[i].name) == 0) {
			*transform = values[i].transform;
			return true;
		}
	}
	return false;
}

const char *shale_output_transform_name(enum wl_output_transform transform) {
	switch (transform) {
	case WL_OUTPUT_TRANSFORM_NORMAL:
		return "normal";
	case WL_OUTPUT_TRANSFORM_90:
		return "90";
	case WL_OUTPUT_TRANSFORM_180:
		return "180";
	case WL_OUTPUT_TRANSFORM_270:
		return "270";
	case WL_OUTPUT_TRANSFORM_FLIPPED:
		return "flipped";
	case WL_OUTPUT_TRANSFORM_FLIPPED_90:
		return "flipped-90";
	case WL_OUTPUT_TRANSFORM_FLIPPED_180:
		return "flipped-180";
	case WL_OUTPUT_TRANSFORM_FLIPPED_270:
		return "flipped-270";
	}
	return "normal";
}

bool shale_output_parse_mode(const char *text, struct shale_output_config *config) {
	int width, height, end = 0;
	double rate = 0;
	if (sscanf(text, "%dx%d%n", &width, &height, &end) != 2 || width <= 0 || height <= 0) {
		return false;
	}
	text += end;
	if (*text == '@') {
		if (sscanf(text + 1, "%lf%n", &rate, &end) != 1 || !isfinite(rate) ||
		    rate < 0.001 || rate > INT_MAX / 1000.0) {
			return false;
		}
		text += 1 + end;
		text += strcmp(text, "Hz") == 0 ? 2 : 0;
	}
	if (*text != '\0') {
		return false;
	}
	config->has_mode = true;
	config->width = width;
	config->height = height;
	config->refresh_mhz = (int)lround(rate * 1000);
	return true;
}
