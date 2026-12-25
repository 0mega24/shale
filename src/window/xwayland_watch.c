// SPDX-License-Identifier: BSD-2-Clause
/* wlroots and xcb wait for X without a limit: for an answer, or for room in the socket. When X
 * hangs then, shale would stand for good. So a thread looks at the main one while an X server runs,
 * and ends an X server that does not answer.
 *
 * The main thread tells it nothing, so it costs the main thread nothing. xcb waits in a poll() of
 * the socket of the xwm alone, which nothing else in shale does, and the kernel shows that call. A
 * thread that got no processor time between two looks is still in the same wait. The looks are
 * counted, not the time: there are none while shale is stopped, by a debugger or in a sleep. */
#define _GNU_SOURCE /* process_vm_readv */
#include <dirent.h>
#include <fcntl.h>
#include <poll.h>
#include <pthread.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/eventfd.h>
#include <sys/socket.h>
#include <sys/syscall.h>
#include <sys/uio.h>
#include <time.h>
#include <unistd.h>
#include <wlr/xwayland.h>
#include <xcb/xcb.h>

#include "shale.h"

#define LOOK_MS 2000
#define LOOKS 5 /* after the first one that sees the wait: 10 to 12 s */

struct shale_x11_watch {
	struct shale_server *server;
	struct wl_listener client_destroy; /* the end of this X server */
	struct wl_event_source *hung;
	pthread_t thread;
	clockid_t main_time; /* the processor time of the main thread */
	int number;	     /* the socket of the xwm, as xcb polls it */
	int socket;	     /* the same one: xcb can close its own at any time */
	int stop;	     /* an eventfd: the thread ends */
	int ended;	     /* an eventfd: the thread has ended X */
	char listens[64];    /* "socket:[NUMBER]" that shale gives to each X server */
};

static bool main_waits_for_x(const struct shale_x11_watch *watch) {
	char path[64], text[256];
	snprintf(path, sizeof(path), "/proc/self/task/%d/syscall", (int)getpid());
	int file = open(path, O_RDONLY | O_CLOEXEC);
	ssize_t size = file < 0 ? -1 : read(file, text, sizeof(text) - 1);
	if (file >= 0) {
		close(file);
	}
	if (size <= 0) {
		return false;
	}
	text[size] = '\0'; /* the number of the call and its arguments, or "running" */
	char *end;
	long call = strtol(text, &end, 10);
	uintptr_t address = strtoul(end, &end, 16);
	unsigned long count = strtoul(end, NULL, 16);
	bool polls = call == SYS_ppoll || call == SYS_restart_syscall; /* the latter after a stop */
#ifdef SYS_poll
	polls = polls || call == SYS_poll;
#endif
	/* The main thread can go on at any time. A read by the kernel fails when the address is no
	 * longer good, and does not crash. */
	struct pollfd polled;
	struct iovec here = {&polled, sizeof(polled)};
	struct iovec there = {(void *)address, sizeof(polled)}; // NOLINT(performance-no-int-to-ptr)
	return polls && count == 1 &&
	       process_vm_readv(getpid(), &here, 1, &there, 1, 0) == sizeof(polled) &&
	       polled.fd == watch->number;
}

/* X is no child of shale, and its pid is not known: wlroots forks twice. It has the sockets that
 * wlroots listens on, and no other program has them. */
static bool has_socket(int fds, const char *socket) {
	DIR *dir = fdopendir(fds);
	bool found = false;
	for (struct dirent *entry; dir != NULL && !found && (entry = readdir(dir)) != NULL;) {
		char link[64];
		ssize_t size = readlinkat(fds, entry->d_name, link, sizeof(link) - 1);
		if (size > 0) {
			link[size] = '\0';
			found = strcmp(link, socket) == 0;
		}
	}
	if (dir != NULL) {
		closedir(dir);
	} else {
		close(fds);
	}
	return found;
}

static void kill_x(const struct shale_x11_watch *watch) {
	DIR *proc = opendir("/proc");
	for (struct dirent *entry; proc != NULL && (entry = readdir(proc)) != NULL;) {
		pid_t pid = (pid_t)strtol(entry->d_name, NULL, 10);
		char path[32];
		snprintf(path, sizeof(path), "/proc/%d/fd", (int)pid);
		int fds = pid <= 0 || pid == getpid()
			      ? -1
			      : open(path, O_RDONLY | O_DIRECTORY | O_CLOEXEC);
		if (fds >= 0 && has_socket(fds, watch->listens)) {
			kill(pid, SIGKILL);
		}
	}
	if (proc != NULL) {
		closedir(proc);
	}
}

/* No log here: it is not made for threads. */
static void *look(void *data) {
	const struct shale_x11_watch *watch = data;
	struct pollfd stop = {.fd = watch->stop, .events = POLLIN};
	struct timespec was = {0};
	int same = 0;
	while (poll(&stop, 1, LOOK_MS) <= 0) {
		struct timespec now;
		if (clock_gettime(watch->main_time, &now) != 0 || !main_waits_for_x(watch)) {
			same = 0;
			continue;
		}
		same = same > 0 && now.tv_sec == was.tv_sec && now.tv_nsec == was.tv_nsec ? same + 1
											  : 1;
		was = now;
		if (same > LOOKS) {
			/* This ends the wait, also when X hangs in the kernel and cannot die. */
			shutdown(watch->socket, SHUT_RDWR);
			kill_x(watch);
			eventfd_write(watch->ended, 1);
			break;
		}
	}
	return NULL;
}

static void free_watch(struct shale_x11_watch *watch) {
	if (watch->hung != NULL) {
		wl_event_source_remove(watch->hung);
	}
	for (int i = 0; i < 3; i++) {
		int fd = (const int[]){watch->socket, watch->stop, watch->ended}[i];
		if (fd >= 0) {
			close(fd);
		}
	}
	free(watch);
}

static void handle_client_destroy(struct wl_listener *listener, void *data) {
	(void)data;
	struct shale_x11_watch *watch = wl_container_of(listener, watch, client_destroy);
	struct shale_server *server = watch->server;
	eventfd_write(watch->stop, 1);
	pthread_join(watch->thread, NULL);
	eventfd_t ended = 0;
	if (eventfd_read(watch->ended, &ended) == 0) {
		shale_log_error(
		    "xwayland: Xwayland hangs, and shale waited %d s for it. It is ended, "
		    "with all X11 programs; the next one starts a new Xwayland",
		    LOOKS * LOOK_MS / 1000);
		server->x11_hangs++;
		shale_events_changed(server, SHALE_EVENTS_SESSION);
	}
	wl_list_remove(&watch->client_destroy.link);
	free_watch(watch);
}

/* wlroots starts a new X server only after the end of the Wayland client of the old one, and one
 * that hangs in the kernel stays. This calls handle_client_destroy. */
/* NOLINTNEXTLINE(bugprone-easily-swappable-parameters) */
static int handle_hung(int fd, uint32_t mask, void *data) {
	(void)fd;
	(void)mask;
	const struct shale_x11_watch *watch = data;
	wl_client_destroy(watch->server->xwayland->server->client);
	return 0;
}

/* From the moment that the xwm is there. Before that, wlroots does not check each answer, and the
 * end of X would end shale. */
void shale_xwayland_watch(struct shale_server *server) {
	const struct wlr_xwayland_server *x = server->xwayland->server;
	struct shale_x11_watch *watch = shale_xcalloc(1, sizeof(*watch));
	watch->server = server;
	watch->number = xcb_get_file_descriptor(wlr_xwayland_get_xwm_connection(server->xwayland));
	watch->socket = fcntl(watch->number, F_DUPFD_CLOEXEC, 0);
	watch->stop = eventfd(0, EFD_CLOEXEC);
	watch->ended = eventfd(0, EFD_CLOEXEC | EFD_NONBLOCK);
	watch->hung = wl_event_loop_add_fd(wl_display_get_event_loop(server->wl_display),
					   watch->ended, WL_EVENT_READABLE, handle_hung, watch);
	char path[32];
	snprintf(path, sizeof(path), "/proc/self/fd/%d", x->x_fd[0]);
	/* The signals are for the event loop. */
	sigset_t all, old;
	sigfillset(&all);
	pthread_sigmask(SIG_SETMASK, &all, &old);
	bool runs = watch->socket >= 0 && watch->stop >= 0 && watch->hung != NULL &&
		    readlink(path, watch->listens, sizeof(watch->listens) - 1) > 0 &&
		    pthread_getcpuclockid(pthread_self(), &watch->main_time) == 0 &&
		    pthread_create(&watch->thread, NULL, look, watch) == 0;
	pthread_sigmask(SIG_SETMASK, &old, NULL);
	if (!runs) {
		shale_log_error(
		    "xwayland: no thread watches Xwayland; if it hangs, shale can hang");
		free_watch(watch);
		return;
	}
	watch->client_destroy.notify = handle_client_destroy;
	wl_client_add_destroy_listener(x->client, &watch->client_destroy);
}
