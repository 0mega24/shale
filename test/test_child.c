#include <errno.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <sys/types.h>
#include <unistd.h>

#include "../src/shale.h"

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
	struct shale_server server = {0};
	wl_list_init(&server.children);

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
	shale_child_watch(&server, pid);

	for (int i = 0; i < 100 && !process_group_alive(pid); i++) {
		usleep(10000);
	}

	for (int i = 0; i < 100; i++) {
		shale_child_reap(&server);
		if (!wl_list_empty(&server.children)) {
			break;
		}
		usleep(10000);
	}

	CHECK(!wl_list_empty(&server.children));
	CHECK(process_group_alive(pid));

	shale_child_terminate_all(&server);

	CHECK(wl_list_empty(&server.children));
	CHECK(!process_group_alive(pid));
}

int main(void) {
	test_terminate_orphaned_process_group();
	return failures == 0 ? 0 : 1;
}
