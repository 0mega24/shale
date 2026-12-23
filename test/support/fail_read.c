// SPDX-License-Identifier: BSD-2-Clause
/* LD_PRELOAD shim for cli_contract.sh: read number FAIL_READ_AT on a socket fails once with the
 * errno FAIL_READ_ERRNO (shale-y41.6.1). */
#define _GNU_SOURCE
#include <errno.h>
#include <stdlib.h>
#include <sys/stat.h>
#include <sys/syscall.h>
#include <unistd.h>

static int env_number(const char *name) {
	const char *text = getenv(name);
	return text != NULL ? atoi(text) : 0;
}

ssize_t read(int fd, void *buf, size_t len) {
	static int count;
	struct stat st;
	if (fstat(fd, &st) == 0 && S_ISSOCK(st.st_mode) && ++count == env_number("FAIL_READ_AT")) {
		errno = env_number("FAIL_READ_ERRNO");
		return -1;
	}
	return syscall(SYS_read, fd, buf, len);
}
