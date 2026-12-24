// SPDX-License-Identifier: BSD-2-Clause
/* LD_PRELOAD shim: a headless monitor whose name is in $HDR_MONITORS can show HDR. While the file
 * $HDR_REFUSE is there, the change to it fails. Each frame of such a monitor is a line in the file
 * $HDR_LOG: "NAME hdr|sdr FORMAT WIDTH new|same", new when the frame brings the change. */
#define _GNU_SOURCE
#include <dlfcn.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#include <wlr/types/wlr_buffer.h>
#include <wlr/types/wlr_output.h>

typedef bool (*state_fn)(struct wlr_output *, const struct wlr_output_state *);

static bool run(const char *name, struct wlr_output *output, const struct wlr_output_state *state) {
	state_fn next;
	*(void **)&next = dlsym(RTLD_NEXT, name);
	const char *monitors = getenv("HDR_MONITORS"), *refuse = getenv("HDR_REFUSE");
	if (monitors == NULL || strstr(monitors, output->name) == NULL) {
		return next(output, state);
	}
	output->supported_primaries = WLR_COLOR_NAMED_PRIMARIES_BT2020;
	output->supported_transfer_functions = WLR_COLOR_TRANSFER_FUNCTION_ST2084_PQ;
	bool changes = (state->committed & WLR_OUTPUT_STATE_IMAGE_DESCRIPTION) != 0;
	if (changes && state->image_description != NULL && refuse != NULL &&
	    access(refuse, F_OK) == 0) {
		return false;
	}
	struct wlr_output_state rest = *state; /* headless knows no HDR */
	rest.committed &= ~(uint32_t)WLR_OUTPUT_STATE_IMAGE_DESCRIPTION;
	bool ok = next(output, &rest);
	if (!ok || strcmp(name, "wlr_output_commit_state") != 0) {
		return ok;
	}
	if (changes) {
		output->image_description = NULL;
		if (state->image_description != NULL) {
			output->WLR_PRIVATE.image_description_value = *state->image_description;
			output->image_description = &output->WLR_PRIVATE.image_description_value;
		}
	}
	struct wlr_dmabuf_attributes dmabuf;
	struct wlr_shm_attributes shm = {0};
	FILE *f = getenv("HDR_LOG") != NULL && (state->committed & WLR_OUTPUT_STATE_BUFFER)
		      ? fopen(getenv("HDR_LOG"), "a")
		      : NULL;
	if (f != NULL) {
		uint32_t format = wlr_buffer_get_dmabuf(state->buffer, &dmabuf) ? dmabuf.format
				  : wlr_buffer_get_shm(state->buffer, &shm)	? shm.format
										: 0;
		fprintf(f, "%s %s %.4s %d %s\n", output->name,
			output->image_description != NULL ? "hdr" : "sdr", (const char *)&format,
			state->buffer->width, changes ? "new" : "same");
		fclose(f);
	}
	return true;
}

bool wlr_output_test_state(struct wlr_output *output, const struct wlr_output_state *state) {
	return run("wlr_output_test_state", output, state);
}

bool wlr_output_commit_state(struct wlr_output *output, const struct wlr_output_state *state) {
	return run("wlr_output_commit_state", output, state);
}
