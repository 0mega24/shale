// SPDX-License-Identifier: BSD-2-Clause
#include <errno.h>
#include <signal.h>
#include <stdlib.h>
#include <sys/wait.h>
#include <unistd.h>

#include "log.h"
#include "process.h"

/* Runs in a forked child: exec keeps the signal mask and ignored signals, and shale blocks its
 * event-loop signals and ignores SIGPIPE. */
void shale_child_reset_signals(void) {
	sigset_t none;
	sigemptyset(&none);
	sigprocmask(SIG_SETMASK, &none, NULL);
	signal(SIGPIPE, SIG_DFL);
}

pid_t shale_spawn_command(struct shale_child **children, const char *cmd) {
	pid_t pid = fork();
	if (pid == 0) {
		setsid();
		shale_child_reset_signals();
		execl("/bin/sh", "sh", "-c", cmd, (void *)NULL);
		_exit(1);
	} else if (pid > 0) {
		shale_child_watch(children, pid);
	}
	return pid;
}

void shale_child_watch(struct shale_child **children, pid_t pid) {
	if (pid <= 0) {
		return;
	}
	struct shale_child *child = shale_xcalloc(1, sizeof(*child));
	child->pid = pid;
	child->next = *children;
	*children = child;
}

/* A child leads its own process group, see setsid(). */
static bool group_alive(pid_t pid) { return kill(-pid, 0) == 0 || errno == EPERM; }

static void signal_groups(const struct shale_child *child, int signal_number) {
	for (; child != NULL; child = child->next) {
		kill(-child->pid, signal_number);
	}
}

/* Every 25 ms for up to 500 ms. */
static void reap_all(struct shale_child **children) {
	for (int i = 0; i < 20 && *children != NULL; i++) {
		shale_child_reap(children);
		usleep(25000);
	}
}

void shale_child_reap(struct shale_child **children) {
	struct shale_child **link = children;
	while (*link != NULL) {
		struct shale_child *child = *link;
		if (!child->exited) {
			pid_t rv = waitpid(child->pid, NULL, WNOHANG);
			child->exited = rv == child->pid || (rv < 0 && errno == ECHILD);
		}
		if (child->exited && !group_alive(child->pid)) {
			*link = child->next;
			free(child);
		} else {
			link = &child->next;
		}
	}
}

void shale_child_terminate_all(struct shale_child **children) {
	signal_groups(*children, SIGTERM);
	reap_all(children);
	signal_groups(*children, SIGKILL);
	reap_all(children);
}
