// SPDX-License-Identifier: BSD-2-Clause
#include <errno.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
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
		shale_child_watch(children, pid, cmd);
	}
	return pid;
}

static pid_t find_parent(pid_t pid) {
	char path[32], line[256] = "";
	snprintf(path, sizeof(path), "/proc/%d/stat", (int)pid);
	FILE *file = fopen(path, "re");
	if (file == NULL) {
		return 0;
	}
	bool read = fgets(line, sizeof(line), file) != NULL;
	fclose(file);
	/* "PID (NAME) STATE PARENT …", and a name can hold ") " too. */
	const char *end = read ? strrchr(line, ')') : NULL;
	return end != NULL && strlen(end) > 4 ? (pid_t)strtol(end + 4, NULL, 10) : 0;
}

bool shale_child_started(pid_t child, pid_t pid) {
	for (; pid > 1; pid = find_parent(pid)) {
		if (getsid(pid) == child) {
			return true;
		}
	}
	return false;
}

void shale_child_watch(struct shale_child **children, pid_t pid, const char *command) {
	if (pid <= 0) {
		return;
	}
	const size_t size = strlen(command) + 1;
	struct shale_child *child = shale_xcalloc(1, sizeof(*child) + size);
	memcpy(child->command, command, size);
	child->pid = pid;
	child->next = *children;
	*children = child;
}

/* A child leads its own process group, see setsid(). */
static bool processes_alive(pid_t pid) { return kill(-pid, 0) == 0 || errno == EPERM; }

static void signal_processes(const struct shale_child *child, int signal_number) {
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
			int status = 0;
			pid_t rv = waitpid(child->pid, &status, WNOHANG);
			child->exited = rv == child->pid || (rv < 0 && errno == ECHILD);
			/* What a shell answers for a name that is not on PATH. */
			if (rv == child->pid && WIFEXITED(status) && WEXITSTATUS(status) == 127) {
				shale_log_error("program not found: %s", child->command);
			}
		}
		if (child->exited && !processes_alive(child->pid)) {
			*link = child->next;
			free(child);
		} else {
			link = &child->next;
		}
	}
}

void shale_child_terminate_all(struct shale_child **children) {
	signal_processes(*children, SIGTERM);
	reap_all(children);
	signal_processes(*children, SIGKILL);
	reap_all(children);
}
