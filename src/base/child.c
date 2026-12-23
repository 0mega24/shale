// SPDX-License-Identifier: BSD-2-Clause
#include <errno.h>
#include <signal.h>
#include <stdlib.h>
#include <sys/wait.h>
#include <unistd.h>

#include "shale.h"

struct shale_child {
	pid_t pid;
	pid_t pgid;
	bool exited;
	struct wl_list link;
};

/* Runs in a forked child: exec keeps the signal mask and ignored signals, and shale blocks its
 * event-loop signals and ignores SIGPIPE. */
void shale_child_reset_signals(void) {
	sigset_t none;
	sigemptyset(&none);
	sigprocmask(SIG_SETMASK, &none, NULL);
	signal(SIGPIPE, SIG_DFL);
}

pid_t shale_spawn_command(struct shale_server *server, const char *cmd) {
	pid_t pid = fork();
	if (pid == 0) {
		setsid();
		shale_child_reset_signals();
		execl("/bin/sh", "sh", "-c", cmd, (void *)NULL);
		_exit(1);
	} else if (pid > 0) {
		shale_child_watch(server, pid);
	}
	return pid;
}

void shale_child_watch(struct shale_server *server, pid_t pid) {
	if (pid <= 0) {
		return;
	}
	struct shale_child *child = shale_xcalloc(1, sizeof(*child));
	child->pid = pid;
	child->pgid = pid;
	wl_list_insert(&server->children, &child->link);
}

static bool child_group_alive(struct shale_child *child) {
	if (child->pgid <= 0) {
		return false;
	}
	if (kill(-child->pgid, 0) == 0) {
		return true;
	}
	return errno == EPERM;
}

void shale_child_reap(struct shale_server *server) {
	struct shale_child *child, *tmp;
	/* The list unlink in the loop body is invisible to the analyzer. */
	/* NOLINTNEXTLINE(clang-analyzer-unix.Malloc) */
	wl_list_for_each_safe(child, tmp, &server->children, link) {
		int status;
		pid_t rv = -1;
		if (!child->exited) {
			rv = waitpid(child->pid, &status, WNOHANG);
		}
		if (rv == child->pid || (rv < 0 && errno == ECHILD)) {
			child->exited = true;
		}
		if (child->exited && !child_group_alive(child)) {
			wl_list_remove(&child->link);
			free(child);
		}
	}
}

void shale_child_terminate_all(struct shale_server *server) {
	struct shale_child *child;
	wl_list_for_each(child, &server->children, link) {
		if (child->pgid > 0) {
			kill(-child->pgid, SIGTERM);
		}
	}

	/* Reap every 25 ms for up to 500 ms after each signal. */
	for (int i = 0; i < 20 && !wl_list_empty(&server->children); i++) {
		shale_child_reap(server);
		usleep(25000);
	}

	wl_list_for_each(child, &server->children, link) {
		/* The list unlink in the loop body is invisible to the
		 * analyzer. */
		/* NOLINTNEXTLINE(clang-analyzer-unix.Malloc) */
		if (child->pgid > 0) {
			kill(-child->pgid, SIGKILL);
		}
	}

	for (int i = 0; i < 20 && !wl_list_empty(&server->children); i++) {
		shale_child_reap(server);
		usleep(25000);
	}
}
