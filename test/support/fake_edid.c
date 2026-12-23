// SPDX-License-Identifier: BSD-2-Clause
/* LD_PRELOAD shim for contract_multimonitor.sh: a headless output gets the connector, make, model
 * and serial that the file $FAKE_EDID holds, as a real monitor on a dock does (shale-y9w.3.1). */
#define _GNU_SOURCE
#include <dlfcn.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <wlr/types/wlr_output.h>

void wlr_output_set_name(struct wlr_output *output, const char *name) {
	void (*set_name)(struct wlr_output *, const char *);
	*(void **)&set_name = dlsym(RTLD_NEXT, "wlr_output_set_name");
	const char *path = getenv("FAKE_EDID");
	FILE *f = path != NULL ? fopen(path, "r") : NULL;
	char connector[32], make[256], model[256], serial[256];
	if (f != NULL && fscanf(f, "%31s %255s %255s %255s", connector, make, model, serial) == 4) {
		output->make = strdup(make);
		output->model = strdup(model);
		output->serial = strdup(serial);
		name = connector;
	}
	if (f != NULL) {
		fclose(f);
	}
	set_name(output, name);
}
