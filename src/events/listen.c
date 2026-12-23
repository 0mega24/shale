// SPDX-License-Identifier: BSD-2-Clause
#define _GNU_SOURCE
#include <stdio.h>
#include <string.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <sys/un.h>
#include <unistd.h>

#include "events/events.h"
#include "ipc/socket_path.h"

static bool unix_addr(struct sockaddr_un *addr, const char *path) {
	*addr = (struct sockaddr_un){.sun_family = AF_UNIX};
	size_t len = strlen(path);
	if (len >= sizeof(addr->sun_path)) {
		return false;
	}
	memcpy(addr->sun_path, path, len + 1);
	return true;
}

/* A live shale answers connect(); a stale file left by a crash does not. */
static bool socket_answers(const char *path) {
	struct sockaddr_un addr;
	int fd = socket(AF_UNIX, SOCK_STREAM | SOCK_CLOEXEC, 0);
	bool answers = fd >= 0 && unix_addr(&addr, path) &&
		       connect(fd, (struct sockaddr *)&addr, sizeof(addr)) == 0;
	if (fd >= 0) {
		close(fd);
	}
	return answers;
}

/* bind() creates the path before listen(): a client that connects in between gets ECONNREFUSED. So
 * this binds a temporary path and renames it, and the real path always listens. */
static bool listen_at(int fd, const char *path, mode_t mode) {
	struct sockaddr_un addr;
	char tmp_path[sizeof(addr.sun_path)];
	int length = snprintf(tmp_path, sizeof(tmp_path), "%s.tmp", path);
	if (length >= (int)sizeof(tmp_path) || !unix_addr(&addr, tmp_path)) {
		return false;
	}
	unlink(tmp_path);
	/* bind() gives the file the mode of the socket, so it is never open to others. */
	if (fchmod(fd, mode) != 0 || bind(fd, (struct sockaddr *)&addr, sizeof(addr)) != 0) {
		return false;
	}
	if (listen(fd, 16) != 0 || rename(tmp_path, path) != 0) {
		unlink(tmp_path);
		return false;
	}
	return true;
}

int shale_listen(const char *name, mode_t mode, char *path, size_t path_size) {
	snprintf(path, path_size, "%s/%s", ipc_runtime_dir(), name);
	/* Another shale (a nested 'make run') owns the default path: never take it. */
	if (socket_answers(path)) {
		snprintf(path, path_size, "%s/%s-%d", ipc_runtime_dir(), name, (int)getpid());
	}
	int fd = socket(AF_UNIX, SOCK_STREAM | SOCK_CLOEXEC | SOCK_NONBLOCK, 0);
	if (fd >= 0 && !listen_at(fd, path, mode)) {
		close(fd);
		return -1;
	}
	return fd;
}
