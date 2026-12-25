// SPDX-License-Identifier: BSD-2-Clause
#include "client_loop.h"

#include <errno.h>
#include <poll.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

void say(const char *format, ...) {
	va_list args;
	va_start(args, format);
	vprintf(format, args);
	va_end(args);
	putchar('\n');
	fflush(stdout);
}

void fail(const char *format, ...) {
	va_list args;
	va_start(args, format);
	vfprintf(stderr, format, args);
	va_end(args);
	fputc('\n', stderr);
	exit(1);
}

static void run_line(const struct client_loop *loop, char *line) {
	char *argv[32];
	int argc = 0;
	for (char *word = strtok(line, " \n"); word != NULL && argc < 32;
	     word = strtok(NULL, " \n")) {
		argv[argc++] = word;
	}
	if (argc == 0 || !loop->command(argc, argv)) {
		fail("bad command: %s", argc > 0 ? argv[0] : "(empty)");
	}
	loop->roundtrip();
	say("ok");
}

void client_loop_run(const struct client_loop *loop) {
	char line[4096];
	size_t used = 0;
	for (;;) {
		loop->prepare();
		struct pollfd fds[] = {{.fd = loop->fd, .events = POLLIN},
				       {.fd = STDIN_FILENO, .events = POLLIN}};
		if (poll(fds, 2, -1) < 0) {
			if (errno == EINTR) {
				continue;
			}
			fail("poll: %s", strerror(errno));
		}
		if (fds[0].revents != 0) {
			loop->receive();
		}
		if (fds[1].revents == 0) {
			continue;
		}
		ssize_t n = read(STDIN_FILENO, line + used, sizeof(line) - used - 1);
		if (n <= 0) {
			return;
		}
		used += (size_t)n;
		line[used] = '\0';
		char *end;
		while ((end = strchr(line, '\n')) != NULL) {
			*end = '\0';
			char one[sizeof(line)];
			snprintf(one, sizeof(one), "%s", line);
			used -= (size_t)(end + 1 - line);
			memmove(line, end + 1, used + 1);
			run_line(loop, one);
		}
	}
}
