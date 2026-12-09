// SPDX-License-Identifier: BSD-2-Clause
/* LD_PRELOAD shim for contract_ipc_second_instance.sh: listen() waits, so a socket path that
 * exists before its socket listens refuses the first client every time (shale-70a). */
#define _GNU_SOURCE
#include <sys/socket.h>
#include <sys/syscall.h>
#include <unistd.h>

int listen(int fd, int backlog) {
	usleep(300000);
	return (int)syscall(SYS_listen, fd, backlog);
}
