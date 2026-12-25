// SPDX-License-Identifier: BSD-2-Clause
/* A monitor and workspace() lines for a unit test. */
#ifndef SHALE_TEST_LINES_H
#define SHALE_TEST_LINES_H

#include <assert.h>
#include <string.h>

#include "shale.h"

static inline shale_id bind_output(struct shale_server *server, struct shale_output *output,
				   const char *name, struct wlr_box rect) {
	shale_id m = shale_monitor_attach_output(server, output, name, rect);
	shale_monitors_place(server);
	return m;
}

/* "1 A,any; 1 B; 2 @A" is workspace("1", {"A", "any"}, {"B"}) and workspace("2", each("external",
 * "A")). */
static inline void set_lines(struct shale_server *server, const char *text) {
	struct shale_subspace_line lines[32] = {0};
	size_t count = 0;
	char copy[1024], *line_end, *list_end;
	int length = snprintf(copy, sizeof(copy), "%s", text);
	assert(length < (int)sizeof(copy));
	for (char *part = strtok_r(copy, ";", &line_end); part != NULL;
	     part = strtok_r(NULL, ";", &line_end)) {
		assert(count < 32);
		struct shale_subspace_line *line = &lines[count++];
		char list[512] = "";
		assert(sscanf(part, " %63s %511s", line->workspace, list) >= 1);
		line->each_external = list[0] == '@';
		int i = 0;
		for (char *name = strtok_r(list + line->each_external, ",", &list_end);
		     name != NULL; name = strtok_r(NULL, ",", &list_end)) {
			assert(i < SHALE_PREFERENCES_MAX);
			snprintf(line->monitors[i], sizeof(line->monitors[i]), "%s", name);
			i++;
		}
	}
	shale_placement_set_lines(server, lines, count);
	shale_placement_update(server);
}

#endif
