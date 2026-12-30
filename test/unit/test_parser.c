// SPDX-License-Identifier: BSD-2-Clause
#include <stdio.h>
#include <string.h>

#include "ipc/ipc.h"

static int failures = 0;

#define CHECK(cond)                                                                                \
	do {                                                                                       \
		if (!(cond)) {                                                                     \
			fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond);            \
			failures++;                                                                \
		}                                                                                  \
	} while (0)

static bool parse(char **argv, int argc, struct ipc_command *out) {
	char err[256];
	return ipc_parse(argc, argv, out, err, sizeof(err));
}

static void test_monitor_position(void) {
	char *argv[] = {"monitor", "--position", "100,200"};
	struct ipc_command cmd;
	CHECK(parse(argv, 3, &cmd));
	CHECK(cmd.u.monitor.actions[0].kind == MACT_POS);
	CHECK(cmd.u.monitor.actions[0].d1 == 100);
	CHECK(cmd.u.monitor.actions[0].d2 == 200);

	const char *wrong[] = {"1,2abc",    "1",	  "1,",		 ",2",
			       "1000001,0", "0,-1000001", "4294967297,0"};
	for (size_t i = 0; i < sizeof(wrong) / sizeof(wrong[0]); i++) {
		argv[2] = (char *)wrong[i];
		CHECK(!parse(argv, 3, &cmd));
	}
}

static void test_monitor_transform_and_scale(void) {
	const char *names[] = {"normal",  "0",		"90",	       "180",	     "270",
			       "flipped", "flipped-90", "flipped-180", "flipped-270"};
	for (size_t i = 0; i < sizeof(names) / sizeof(names[0]); i++) {
		char *argv[] = {"monitor", "--transform", (char *)names[i]};
		struct ipc_command cmd;
		CHECK(parse(argv, 3, &cmd));
		CHECK(cmd.u.monitor.actions[0].kind == MACT_TRANSFORM);
	}

	const char *wrong[] = {"2junk", "0.25", "nan"};
	for (size_t i = 0; i < sizeof(wrong) / sizeof(wrong[0]); i++) {
		char *argv[] = {"monitor", "--scale", (char *)wrong[i]};
		struct ipc_command cmd;
		CHECK(!parse(argv, 3, &cmd));
	}
}

/*
 * An argument that does not fit its field, or a list longer than its array, is
 * refused; nothing runs truncated. "@" in a word becomes `limit` bytes of "a" (fill NULL), or a
 * lone
 * "@" becomes `limit` copies of fill. At the limit the parse succeeds; one over it fails.
 */
static void test_input_limits(void) {
	static const struct {
		const char *argv[7];
		int argc;
		int limit;
		const char *fill;
	} cases[] = {
	    {{"node", "@", "-f"}, 3, 255, NULL},
	    {{"monitor", "-n", "@"}, 3, 63, NULL},
	    {{"monitor", "--mode", "@"}, 3, 63, NULL},
	    {{"rule", "-a", "p", "workspace=@", "state=tiled"}, 5, 489, NULL},
	    {{"workspace", "-a", "@"}, 3, 63, NULL},
	    {{"rule", "-a", "@"}, 3, 255, NULL},
	    {{"rule", "-a", "p", "workspace=@"}, 4, 501, NULL},
	    {{"rule", "-r", "@"}, 3, 15, NULL},
	    {{"config", "@"}, 2, 127, NULL},
	    {{"config", "k", "@"}, 3, 255, NULL},
	    {{"wm", "--unbind", "@"}, 3, 255, NULL},
	    {{"wm", "--bind", "@", "--", "x"}, 5, 255, NULL},
	    {{"wm", "--bind", "c", "--", "@"}, 5, 255, NULL},
	    {{"wm", "--bind", "c", "--label", "@", "--", "x"}, 7, 127, NULL},
	    {{"wm", "--bind", "c", "--", "@"}, 5, SHALE_MAX_BIND_ARGS, "x"},
	    {{"overview", "--style", "@"}, 3, 15, NULL},
	    {{"overview", "--filter", "@"}, 3, 31, NULL},
	    {{"overview", "search", "@"}, 3, 255, NULL},
	    {{"scratchpad", "toggle", "@"}, 3, 63, NULL},
	};
	static char word[1024];
	static char token[1100];
	for (size_t i = 0; i < sizeof(cases) / sizeof(cases[0]); i++) {
		for (int over = 0; over <= 1; over++) {
			int n = cases[i].limit + over;
			char *argv[64];
			int argc = 0;
			for (int j = 0; j < cases[i].argc; j++) {
				const char *at = strchr(cases[i].argv[j], '@');
				if (at == NULL) {
					argv[argc++] = (char *)cases[i].argv[j];
				} else if (cases[i].fill == NULL) {
					memset(word, 'a', (size_t)n);
					word[n] = '\0';
					snprintf(token, sizeof(token), "%.*s%s%s",
						 (int)(at - cases[i].argv[j]), cases[i].argv[j],
						 word, at + 1);
					argv[argc++] = token;
				} else {
					for (int k = 0; k < n; k++) {
						argv[argc++] = (char *)cases[i].fill;
					}
				}
			}
			struct ipc_command cmd;
			char err[256] = "";
			bool ok = ipc_parse(argc, argv, &cmd, err, sizeof(err));
			if (ok != !over) {
				fprintf(stderr, "FAIL limit case %zu (%s %s, %d): ok=%d err='%s'\n",
					i, cases[i].argv[0], cases[i].argv[1], n, ok, err);
				failures++;
			}
		}
	}
}

int main(void) {
	test_input_limits();
	test_monitor_position();
	test_monitor_transform_and_scale();

	if (failures > 0) {
		fprintf(stderr, "%d failure(s)\n", failures);
		return 1;
	}
	printf("test_parser: all tests passed\n");
	return 0;
}
