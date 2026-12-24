// SPDX-License-Identifier: BSD-2-Clause
/* LD_PRELOAD shim for stream_connection.py: listen() waits, so a socket path that
 * exists before its socket listens refuses the first client every time (shale-70a). */
#define _GNU_SOURCE
#include <stdlib.h>
#include <sys/socket.h>
#include <sys/syscall.h>
#include <unistd.h>

/* Not for the /bin/sh of the host, which shale starts: its libc can be older. */
__attribute__((constructor)) static void keep_from_children(void) { unsetenv("LD_PRELOAD"); }

int listen(int fd, int backlog) {
	usleep(300000);
	return (int)syscall(SYS_listen, fd, backlog);
}
