// SPDX-License-Identifier: BSD-2-Clause
#ifndef SHALE_BASE_PROCESS_H
#define SHALE_BASE_PROCESS_H

#include <stdbool.h>
#include <sys/types.h>

/* A list of processes that shale started, each with a process group of its own. It starts as NULL.
 */
struct shale_child {
	struct shale_child *next;
	pid_t pid;
	bool exited;	/* its group can go on */
	char command[]; /* for the log */
};

/* child.c */
void shale_child_reset_signals(void);
void shale_child_watch(struct shale_child **children, pid_t pid, const char *command);
void shale_child_reap(struct shale_child **children);
void shale_child_terminate_all(struct shale_child **children);
pid_t shale_spawn_command(struct shale_child **children, const char *cmd);
/* Whether the process comes from the child: it, or a parent of it, is in its session. */
bool shale_child_started(pid_t child, pid_t pid);

/* session_environment.c */
bool shale_session_import_environment(void);
void shale_session_start(void);

#endif /* SHALE_BASE_PROCESS_H */
