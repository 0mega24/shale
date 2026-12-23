// SPDX-License-Identifier: BSD-2-Clause
#include <limits.h>
#include <regex.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

#include "base/log.h"

static int failures;

#define CHECK(cond)                                                                                \
	do {                                                                                       \
		if (!(cond)) {                                                                     \
			printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond);                     \
			failures++;                                                                \
		}                                                                                  \
	} while (0)

static char *read_file(const char *path) {
	FILE *f = fopen(path, "r");
	if (f == NULL) {
		return NULL;
	}
	static char buf[8192];
	size_t n = fread(buf, 1, sizeof(buf) - 1, f);
	buf[n] = '\0';
	fclose(f);
	return buf;
}

static void test_line_format(const char *dir) {
	char path[PATH_MAX];
	snprintf(path, sizeof(path), "%s/format.log", dir);
	shale_log_set_file(path);
	shale_log_info("hello %d", 42);
	shale_log_set_file(NULL);
	char *text = read_file(path);
	CHECK(text != NULL);
	/* Level first (tools split on it), then a millisecond timestamp. */
	regex_t re;
	CHECK(regcomp(&re,
		      "^\\[INFO \\] [0-9]{4}-[0-9]{2}-[0-9]{2} "
		      "[0-9]{2}:[0-9]{2}:[0-9]{2}\\.[0-9]{3} hello 42\n$",
		      REG_EXTENDED) == 0);
	CHECK(text != NULL && regexec(&re, text, 0, NULL, 0) == 0);
	regfree(&re);
}

static void test_rejects_overlong_path(const char *dir) {
	char path[PATH_MAX + 16];
	int n = snprintf(path, sizeof(path), "%s/", dir);
	memset(path + n, 'x', sizeof(path) - (size_t)n - 1);
	path[sizeof(path) - 1] = '\0';
	shale_log_set_file(path);
	shale_log_info("must not crash or rotate a truncated path");
	shale_log_set_file(NULL);
}

static void test_rotation(const char *dir) {
	char path[PATH_MAX], old[PATH_MAX + 8];
	snprintf(path, sizeof(path), "%s/rotate.log", dir);
	snprintf(old, sizeof(old), "%s.old", path);
	shale_log_set_file(path);
	char chunk[3000];
	memset(chunk, 'y', sizeof(chunk) - 1);
	chunk[sizeof(chunk) - 1] = '\0';
	/* ~6 MiB of lines crosses the 5 MiB rotation threshold once. */
	for (int i = 0; i < 2100; i++) {
		shale_log_info("%s", chunk);
	}
	shale_log_set_file(NULL);
	struct stat st_old, st_cur;
	CHECK(stat(old, &st_old) == 0);
	CHECK(stat(path, &st_cur) == 0);
	CHECK(st_old.st_size <= (off_t)5 * 1024 * 1024);
	CHECK(st_cur.st_size > 0 && st_cur.st_size < st_old.st_size);
}

int main(void) {
	char dir[] = "/tmp/shale-test-log-XXXXXX";
	if (mkdtemp(dir) == NULL) {
		perror("mkdtemp");
		return 1;
	}
	/* Keep stderr quiet: the rotation test writes thousands of lines. */
	if (freopen("/dev/null", "w", stderr) == NULL) {
		return 1;
	}
	test_line_format(dir);
	test_rejects_overlong_path(dir);
	test_rotation(dir);
	char cmd[PATH_MAX + 16];
	snprintf(cmd, sizeof(cmd), "rm -rf '%s'", dir);
	if (system(cmd) != 0) {
		/* Best-effort cleanup. */
	}
	if (failures != 0) {
		printf("%d failure(s)\n", failures);
	}
	return failures == 0 ? 0 : 1;
}
