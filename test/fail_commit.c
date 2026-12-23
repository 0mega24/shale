// SPDX-License-Identifier: BSD-2-Clause
/* LD_PRELOAD shim: no frame reaches the screen whose name is in the file $FAIL_COMMIT, as when the
 * GPU refuses the commit, and each frame has new damage. An empty file: every screen works. */
#define _GNU_SOURCE
#include <dlfcn.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <wlr/types/wlr_output.h>

bool wlr_output_commit_state(struct wlr_output *output, const struct wlr_output_state *state) {
	bool (*commit)(struct wlr_output *, const struct wlr_output_state *);
	*(void **)&commit = dlsym(RTLD_NEXT, "wlr_output_commit_state");
	const char *path = getenv("FAIL_COMMIT");
	FILE *f = path != NULL ? fopen(path, "r") : NULL;
	char name[32] = "";
	if (f != NULL) {
		if (fscanf(f, "%31s", name) != 1) {
			name[0] = '\0';
		}
		fclose(f);
	}
	if ((state->committed & WLR_OUTPUT_STATE_BUFFER) && strcmp(output->name, name) == 0) {
		wlr_output_schedule_frame(output); /* what damage in this frame does */
		return false;
	}
	return commit(output, state);
}
