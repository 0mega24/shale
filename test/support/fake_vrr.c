// SPDX-License-Identifier: BSD-2-Clause
/* LD_PRELOAD shim: a headless monitor whose name is in $VRR_MONITORS has a variable refresh rate.
 * What the file $VRR_REFUSE says fails: "on" that the rate becomes variable, "commit" the same but
 * only in the commit and not in its test, "mode" a new mode while it is variable. Each commit of
 * such a monitor, and each test of a new rate, is a line in the file $VRR_LOG. */
#define _GNU_SOURCE
#include <dlfcn.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <wlr/types/wlr_output.h>

typedef bool (*state_fn)(struct wlr_output *, const struct wlr_output_state *);

static const char *path_in(const char *variable) {
	const char *path = getenv(variable);
	return path != NULL ? path : "/dev/null";
}

static bool is_refused(const char *what) {
	FILE *f = fopen(path_in("VRR_REFUSE"), "r");
	char word[16] = "";
	if (f != NULL) {
		if (fscanf(f, "%15s", word) != 1) {
			word[0] = '\0';
		}
		fclose(f);
	}
	return strcmp(word, what) == 0;
}

static bool run(const char *name, struct wlr_output *output, const struct wlr_output_state *state) {
	state_fn next;
	*(void **)&next = dlsym(RTLD_NEXT, name);
	const char *monitors = getenv("VRR_MONITORS");
	static bool
	    inside; /* wlroots tests its buffers from here, with the state that we changed */
	if (inside || monitors == NULL || strstr(monitors, output->name) == NULL) {
		return next(output, state);
	}
	output->adaptive_sync_supported = true;
	bool commits = strcmp(name, "wlr_output_commit_state") == 0;
	bool was = output->adaptive_sync_status == WLR_OUTPUT_ADAPTIVE_SYNC_ENABLED;
	bool changes = (state->committed & WLR_OUTPUT_STATE_ADAPTIVE_SYNC_ENABLED) != 0;
	bool now = changes ? state->adaptive_sync_enabled : was;
	bool new_mode = (state->committed & WLR_OUTPUT_STATE_MODE) != 0 &&
			state->mode_type == WLR_OUTPUT_STATE_MODE_CUSTOM &&
			(state->custom_mode.width != output->width ||
			 state->custom_mode.height != output->height);
	bool ok = !(now && !was && (is_refused("on") || (commits && is_refused("commit")))) &&
		  !(now && new_mode && is_refused("mode"));
	if (ok) {
		struct wlr_output_state rest = *state; /* headless knows no variable rate */
		rest.committed &= ~(uint32_t)WLR_OUTPUT_STATE_ADAPTIVE_SYNC_ENABLED;
		inside = true;
		ok = next(output, &rest);
		inside = false;
	}
	if (ok && commits && changes) {
		output->adaptive_sync_status =
		    now ? WLR_OUTPUT_ADAPTIVE_SYNC_ENABLED : WLR_OUTPUT_ADAPTIVE_SYNC_DISABLED;
	}
	FILE *f = commits || changes ? fopen(path_in("VRR_LOG"), "a") : NULL;
	if (f != NULL) {
		fprintf(f, "%s %s %s %s\n", output->name, commits ? "commit" : "test",
			changes ? (now ? "on" : "off") : "same", ok ? "ok" : "refused");
		fclose(f);
	}
	return ok;
}

bool wlr_output_test_state(struct wlr_output *output, const struct wlr_output_state *state) {
	return run("wlr_output_test_state", output, state);
}

bool wlr_output_commit_state(struct wlr_output *output, const struct wlr_output_state *state) {
	return run("wlr_output_commit_state", output, state);
}
