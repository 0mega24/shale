// SPDX-License-Identifier: BSD-2-Clause
/* LD_PRELOAD shim: no frame reaches the monitor whose name is in the file $FAIL_COMMIT, as when the
 * GPU refuses the commit, and each frame has new damage. It does not light up either. With "once"
 * after the name it is one frame, and with "busy" one that the kernel refuses because of the one
 * before. An empty file: every monitor works. */
#define _GNU_SOURCE
#include <dlfcn.h>
#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#include <wlr/types/wlr_output.h>
#include <wlr/util/log.h>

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
