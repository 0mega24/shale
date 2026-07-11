#include <errno.h>
#include <stdlib.h>
#include <sys/wait.h>

#include "shale.h"

void shale_child_watch(struct shale_server *server, pid_t pid) {
	if (pid <= 0) {
		return;
	}
	struct shale_child *child = calloc(1, sizeof(*child));
	child->pid = pid;
	wl_list_insert(&server->children, &child->link);
}

void shale_child_reap(struct shale_server *server) {
	struct shale_child *child, *tmp;
	wl_list_for_each_safe(child, tmp, &server->children, link) {
		int status;
		pid_t rv = waitpid(child->pid, &status, WNOHANG);
		if (rv == child->pid || (rv < 0 && errno == ECHILD)) {
			wl_list_remove(&child->link);
			free(child);
		}
	}
}
