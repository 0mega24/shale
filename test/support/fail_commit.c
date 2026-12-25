// SPDX-License-Identifier: BSD-2-Clause
/* LD_PRELOAD shim: no frame reaches the monitor whose name is in the file $FAIL_COMMIT, as when the
 * GPU refuses the commit, and each frame has new damage. It does not light up either. With "once"
 * after the name it is one frame, and with "busy" one that the kernel refuses because of the one
 * before. With "mode" it only takes no new mode. An empty file: every monitor works. */
#define _GNU_SOURCE
#include <dlfcn.h>
#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#include <wlr/backend.h>
#include <wlr/types/wlr_output.h>
#include <wlr/util/log.h>

static bool takes_modes(const struct wlr_output *output, const struct wlr_output_state *state) {
	const char *path = getenv("FAIL_COMMIT");
	FILE *f = path != NULL ? fopen(path, "r") : NULL;
	char name[32] = "", word[8] = "";
	if (f != NULL) {
		(void)!fscanf(f, "%31s %7s", name, word);
		fclose(f);
	}
	return strcmp(word, "mode") != 0 || strcmp(name, output->name) != 0 ||
	       !(state->committed & WLR_OUTPUT_STATE_MODE);
}

bool wlr_backend_test(struct wlr_backend *backend, const struct wlr_backend_output_state *states,
		      size_t count) {
	bool (*test)(struct wlr_backend *, const struct wlr_backend_output_state *, size_t);
	*(void **)&test = dlsym(RTLD_NEXT, "wlr_backend_test");
	for (size_t i = 0; i < count; i++) {
		if (!takes_modes(states[i].output, &states[i].base)) {
			return false;
		}
	}
	return test(backend, states, count);
}

bool wlr_output_commit_state(struct wlr_output *output, const struct wlr_output_state *state) {
	bool (*commit)(struct wlr_output *, const struct wlr_output_state *);
	*(void **)&commit = dlsym(RTLD_NEXT, "wlr_output_commit_state");
	const char *path = getenv("FAIL_COMMIT");
	FILE *f = path != NULL ? fopen(path, "r") : NULL;
	char name[32] = "", once[8] = "";
	if (f != NULL) {
		if (fscanf(f, "%31s %7s", name, once) < 1) {
			name[0] = '\0';
		}
		fclose(f);
	}
	if (strcmp(once, "mode") == 0) {
		return !takes_modes(output, state) ? false : commit(output, state);
	}
	bool wakes = (state->committed & WLR_OUTPUT_STATE_ENABLED) && state->enabled;
	if (((state->committed & WLR_OUTPUT_STATE_BUFFER) || wakes) &&
	    strcmp(output->name, name) == 0) {
		if (once[0] != '\0') {
			(void)truncate(path, 0);
		}
		if (strcmp(once, "busy") == 0) { /* as wlroots does */
			struct wlr_output_event_precommit event = {.output = output,
								   .state = state};
			wl_signal_emit_mutable(&output->events.precommit, &event);
			errno = EBUSY;
			wlr_log_errno(WLR_ERROR, "connector %s: Atomic commit failed",
				      output->name);
		}
		wlr_output_schedule_frame(output); /* what damage in this frame does */
		return false;
	}
	return commit(output, state);
}
