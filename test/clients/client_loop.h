// SPDX-License-Identifier: BSD-2-Clause
#ifndef SHALE_TEST_CLIENT_LOOP_H
#define SHALE_TEST_CLIENT_LOOP_H

/* A test client reads one command per line on stdin. It answers "ok" when the server has handled
 * the command, and prints each event that it gets as one line. */
#include <stdbool.h>

struct client_loop {
	int fd;					/* the connection to the server */
	void (*prepare)(void);			/* before the wait: handle what is queued, flush */
	void (*receive)(void);			/* fd is readable */
	bool (*command)(int argc, char **argv); /* false: unknown command or bad argument */
	void (*roundtrip)(void);
};

/* Prints one line at once: the test waits for it. */
__attribute__((format(printf, 1, 2))) void say(const char *format, ...);
/* Prints the reason to stderr and ends the client. */
__attribute__((noreturn, format(printf, 1, 2))) void fail(const char *format, ...);
/* Returns at the end of stdin. */
void client_loop_run(const struct client_loop *loop);

#endif
