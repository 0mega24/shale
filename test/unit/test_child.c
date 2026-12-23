// SPDX-License-Identifier: BSD-2-Clause
#include <errno.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/wait.h>
#include <sys/types.h>
#include <unistd.h>

#include "base/process.h"

static int failures = 0;

#define CHECK(cond)                                                                                \
	do {                                                                                       \
		if (!(cond)) {                                                                     \
			fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond);            \
			failures++;                                                                \
		}                                                                                  \
	} while (0)

static bool process_group_alive(pid_t pgid) {
	if (kill(-pgid, 0) == 0) {
		return true;
	}
	return errno == EPERM;
}

static void test_terminate_orphaned_process_group(void) {
	struct shale_child *children = NULL;

	pid_t pid = fork();
	if (pid == 0) {
		setsid();
		execl("/bin/sh", "sh", "-c", "sleep 30 & exit 0", (void *)NULL);
		_exit(1);
	}

	CHECK(pid > 0);
	if (pid <= 0) {
		return;
	}
	shale_child_watch(&children, pid);

	for (int i = 0; i < 100 && !process_group_alive(pid); i++) {
		usleep(10000);
	}

	for (int i = 0; i < 100; i++) {
		shale_child_reap(&children);
		if (children != NULL) {
			break;
		}
		usleep(10000);
	}

	CHECK(children != NULL);
	CHECK(process_group_alive(pid));

	shale_child_terminate_all(&children);

	CHECK(children == NULL);
	CHECK(!process_group_alive(pid));
}

/* shale-bf9.27: shale blocks its event-loop signals and ignores SIGPIPE; children must not. */
static void test_spawned_child_has_default_signals(void) {
	struct shale_child *children = NULL;
	char path[] = "/tmp/shale-child-XXXXXX";
	int fd = mkstemp(path);
	CHECK(fd >= 0);
	if (fd < 0) {
		return;
	}
	close(fd);
	sigset_t block, old;
	sigemptyset(&block);
	sigaddset(&block, SIGTERM);
	sigprocmask(SIG_BLOCK, &block, &old);
	void (*old_pipe)(int) = signal(SIGPIPE, SIG_IGN);

	char cmd[128];
	snprintf(cmd, sizeof(cmd), "exec grep -E '^Sig(Blk|Ign)' /proc/self/status > %s", path);
	pid_t pid = shale_spawn_command(&children, cmd);
	signal(SIGPIPE, old_pipe);
	sigprocmask(SIG_SETMASK, &old, NULL);
	CHECK(pid > 0 && waitpid(pid, NULL, 0) == pid);

	unsigned long long blocked = ~0ULL, ignored = ~0ULL;
	FILE *f = fopen(path, "r");
	char line[128];
	while (f != NULL && fgets(line, sizeof(line), f) != NULL) {
		sscanf(line, "SigBlk: %llx", &blocked);
		sscanf(line, "SigIgn: %llx", &ignored);
	}
	if (f != NULL) {
		fclose(f);
	}
	unlink(path);
	CHECK(blocked == 0);
	CHECK((ignored & (1ULL << (SIGPIPE - 1))) == 0);
	shale_child_reap(&children);
}

int main(void) {
	test_spawned_child_has_default_signals();
	test_terminate_orphaned_process_group();
	return failures == 0 ? 0 : 1;
}
