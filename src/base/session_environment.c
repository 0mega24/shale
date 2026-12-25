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

#define LIMIT_S 5
#define HANGS (-2)

/* Returns the exit status, HANGS or -1. shale waits, and the monitor is black at the start, so a
 * program that hangs, or its session bus, gets 5 s. The child gets a clean signal mask. */
static int run(char *argv[]) {
	pid_t pid = fork();
	if (pid == 0) {
		shale_child_reset_signals();
		alarm(LIMIT_S); /* exec keeps it */
		execvp(argv[0], argv);
		_exit(127);
	}
	int status = -1;
	while (pid > 0 && waitpid(pid, &status, 0) < 0) {
		if (errno != EINTR) {
			return -1;
		}
	}
	if (pid > 0 && WIFSIGNALED(status) && WTERMSIG(status) == SIGALRM) {
		shale_log_error("%s did not exit within %d s", argv[0], LIMIT_S);
		return HANGS;
	}
	if (pid < 0 || !WIFEXITED(status)) {
		return -1;
	}
	if (WEXITSTATUS(status) == 127) {
		shale_log_error("cannot start %s", argv[0]);
	}
	return WEXITSTATUS(status);
}

static bool import_environment(bool systemd) {
	char *argv[10];
	size_t count = 0;
	argv[count++] = "dbus-update-activation-environment";
	if (systemd) {
		argv[count++] = "--systemd";
	}
	const char *variables[] = {"WAYLAND_DISPLAY", "DISPLAY", "XDG_CURRENT_DESKTOP",
				   "XDG_SESSION_DESKTOP", "XDG_SESSION_TYPE"};
	for (size_t i = 0; i < sizeof(variables) / sizeof(variables[0]); i++) {
		if (getenv(variables[i])) {
			argv[count++] = (char *)variables[i];
		} else if (!strcmp(variables[i], "DISPLAY")) {
			argv[count++] = "DISPLAY=";
		}
	}
	argv[count] = NULL;
	return run(argv) == 0;
}

/* shale-session sets SHALE_SESSION to its own pid, and exec keeps it. A shale inside a session
 * inherits the value of another process and must leave that session alone. */
static bool is_session(void) {
	const char *session = getenv("SHALE_SESSION");
	char pid[16];
	snprintf(pid, sizeof(pid), "%d", (int)getpid());
	return session != NULL && strcmp(session, pid) == 0;
}

/* Returns true when the systemd user manager has the environment too. */
bool shale_session_import_environment(void) {
	if (!is_session()) {
		return false;
	}
	/* Complete the import before launching startup clients. A non-systemd
	 * session still needs the D-Bus environment, so retry without
	 * --systemd. */
	if (import_environment(true)) {
		return true;
	}
	if (!import_environment(false)) {
		shale_log_error("session environment import failed; check D-Bus portal activation");
	}
	return false;
}

void shale_session_start(void) {
	if (!shale_session_import_environment()) {
		return;
	}
	/* Units of an earlier session hold a dead display. The start below replaces a stop that is
	 * still queued. */
	if (run((char *[]){"systemctl", "--user", "stop", "graphical-session.target", NULL}) ==
	    HANGS) {
		shale_log_error("graphical-session.target did not stop in 5 s; starting anyway");
	}
	/* No wait for the start: a unit of the target can wait for this compositor, which does not
	 * serve clients yet. */
	if (run((char *[]){"systemctl", "--user", "--no-block", "start", "shale-session.target",
			   NULL}) != 0) {
		shale_log_error("cannot start shale-session.target; portals may refuse to start");
	}
}
