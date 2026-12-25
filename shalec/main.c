// SPDX-License-Identifier: BSD-2-Clause
#include <errno.h>
#include <fcntl.h>
#include <poll.h>
#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <sys/un.h>
#include <unistd.h>
#include <yyjson.h>

#include "events/socket_path.h"

/* Where the environment says, else in the runtime folder. -1 when it does not answer. */
static int connect_to_shale(void) {
	const char *from_env = getenv("SHALE_STREAM");
	const char *folder = getenv("XDG_RUNTIME_DIR");
	char path[256];
	int length;
	if (from_env != NULL && from_env[0] != '\0') {
		length = snprintf(path, sizeof(path), "%s", from_env);
	} else if (folder != NULL) {
		length = snprintf(path, sizeof(path), "%s/%s", folder, STREAM_SOCKET_NAME);
	} else {
		fprintf(stderr, "shalec: XDG_RUNTIME_DIR is not set\n");
		return -1;
	}
	struct sockaddr_un addr = {.sun_family = AF_UNIX};
	if (length < 0 || (size_t)length >= sizeof(addr.sun_path)) {
		fprintf(stderr, "shalec: socket path too long\n");
		return -1;
	}
	memcpy(addr.sun_path, path, (size_t)length + 1);

	int fd = socket(AF_UNIX, SOCK_STREAM, 0);
	if (fd < 0) {
		perror("socket");
		return -1;
	}
	if (connect(fd, (struct sockaddr *)&addr, sizeof(addr)) != 0) {
		fprintf(stderr, "shalec: shale is not running: %s: %s\n", path, strerror(errno));
		close(fd);
		return -1;
	}
	return fd;
}

static bool has_type(yyjson_val *message, const char *type) {
	return yyjson_equals_str(yyjson_obj_get(message, "type"), type);
}

static const char *text_of(yyjson_val *message, const char *key) {
	const char *text = yyjson_get_str(yyjson_obj_get(message, key));
	return text != NULL ? text : "";
}

enum request { COMMAND, WATCH, WATCH_ONCE };

/* Prints a line of the state. The exit status when it is the last one, else -1. */
static int print_line(const char *line, size_t length, yyjson_val *message, enum request request) {
	bool failed = has_type(message, "error");
	if (request == WATCH_ONCE && !failed && !has_type(message, "full")) {
		return -1;
	}
	fwrite(line, 1, length, stdout);
	if (fflush(stdout) != 0 || failed) {
		return 1;
	}
	return request == WATCH_ONCE ? 0 : -1;
}

/* Prints the answer to the command. The exit status, or -1 when the line is not the answer. */
static int print_answer(yyjson_val *message) {
	if (has_type(message, "error")) {
		fprintf(stderr, "%s\n", text_of(message, "message"));
		return 1;
	}
	if (!has_type(message, "done")) {
		return -1;
	}
	if (yyjson_is_true(yyjson_obj_get(message, "ok"))) {
		const char *output = text_of(message, "output");
		size_t length = strlen(output);
		fputs(output, stdout);
		if (length > 0 && output[length - 1] != '\n') {
			putchar('\n');
		}
		return fflush(stdout) == 0 ? 0 : 1;
	}
	fprintf(stderr, "%s\n", text_of(message, "error"));
	return 1;
}

/* Waits for more of shale. False when nobody reads the output any more: a watch would not see that
 * before the next change, and it would keep its place at shale. */
static bool wait_with_reader(int fd) {
	struct pollfd ends[] = {{.fd = fd, .events = POLLIN}, {.fd = STDOUT_FILENO}};
	return poll(ends, 2, -1) > 0 && ends[1].revents == 0;
}

/* Sends the request and prints what comes back: each line of a watch until shale ends, or one
 * answer. Returns the exit status. */
static int talk(enum request request, const char *text, size_t length) {
	int fd = connect_to_shale();
	if (fd < 0) {
		return 1;
	}
	/* When this fails, shale has closed the connection, and the lines below have the reason. */
	(void)!send(fd, text, length, MSG_NOSIGNAL);
	char *buffer = NULL;
	size_t used = 0, capacity = 0;
	ssize_t n = 1;
	int status = -1;
	while (status < 0 && n > 0) {
		char *newline = used > 0 ? memchr(buffer, '\n', used) : NULL;
		if (newline == NULL) {
			if (capacity - used < 4096) {
				capacity = 2 * capacity + STREAM_MAX_LINE;
				char *larger = realloc(buffer, capacity);
				if (larger == NULL) {
					perror("realloc");
					status = 1;
					break;
				}
				buffer = larger;
			}
			if (request == WATCH && !wait_with_reader(fd)) {
				status = 1;
				break;
			}
			n = read(fd, buffer + used, capacity - used);
			used += n > 0 ? (size_t)n : 0;
			continue;
		}
		size_t line = (size_t)(newline + 1 - buffer);
		yyjson_doc *doc = yyjson_read(buffer, line, 0);
		yyjson_val *message = yyjson_doc_get_root(doc);
		status = request == COMMAND ? print_answer(message)
					    : print_line(buffer, line, message, request);
		yyjson_doc_free(doc);
		used -= line;
		memmove(buffer, newline + 1, used);
	}
	if (status < 0 && n < 0) {
		perror("read");
		status = 1;
	} else if (status < 0 && request != WATCH) {
		fprintf(stderr, "shalec: connection closed before the answer\n");
		status = 1;
	}
	free(buffer);
	close(fd);
	return status < 0 ? 0 : status;
}

static int run_command(int argc, char **argv) {
	if (argc > IPC_MAX_ARGV) {
		fprintf(stderr, "shalec: a command has at most %d words\n", IPC_MAX_ARGV);
		return 1;
	}
	yyjson_mut_doc *doc = yyjson_mut_doc_new(NULL);
	yyjson_mut_val *root = yyjson_mut_obj(doc);
	yyjson_mut_doc_set_root(doc, root);
	yyjson_mut_obj_add_str(doc, root, "type", "do");
	yyjson_mut_val *args = yyjson_mut_obj_add_arr(doc, root, "args");
	for (int i = 0; i < argc; i++) {
		yyjson_mut_arr_add_str(doc, args, argv[i]);
	}
	size_t length;
	yyjson_write_err error;
	char *request =
	    yyjson_mut_write_opts(doc, YYJSON_WRITE_NEWLINE_AT_END, NULL, &length, &error);
	yyjson_mut_doc_free(doc);
	int status = 1;
	if (request == NULL && error.code == YYJSON_WRITE_ERROR_INVALID_STRING) {
		fprintf(stderr, "shalec: an argument is not valid UTF-8\n");
	} else if (request == NULL) {
		fprintf(stderr, "shalec: %s\n", error.msg);
	} else if (length > STREAM_MAX_LINE) {
		fprintf(stderr, "shalec: the command is longer than 65535 bytes\n");
	} else {
		status = talk(COMMAND, request, length);
	}
	free(request);
	return status;
}

int main(int argc, char **argv) {
	if (fcntl(STDOUT_FILENO, F_GETFD) < 0) { /* the socket would get its number */
		fprintf(stderr, "shalec: stdout is closed\n");
		return 1;
	}
	if (argc < 2) {
		fprintf(stderr, "usage: %s SUBJECT [ARGS...]\n", argv[0]);
		return 2;
	}
	if (strcmp(argv[1], "-h") == 0 || strcmp(argv[1], "--help") == 0) {
		printf("usage: %s SUBJECT [ARGS...]\n"
		       "Send a command to the running shale compositor.\n"
		       "Subjects: node subspace workspace monitor query config "
		       "rule wm\n"
		       "          overview scratchpad lua\n"
		       "watch prints the state, then each change, one JSON object per line.\n"
		       "watch --once prints the state and exits.\n"
		       "See the shale IPC reference for the flags of each "
		       "subject.\n"
		       "  -h, --help     show this help\n"
		       "  -v, --version  show the version\n",
		       argv[0]);
		return 0;
	}
	if (strcmp(argv[1], "-v") == 0 || strcmp(argv[1], "--version") == 0) {
		printf("shalec %s\n", SHALE_VERSION);
		return 0;
	}

	if (strcmp(argv[1], "watch") == 0) {
		bool once = argc == 3 && strcmp(argv[2], "--once") == 0;
		if (argc > 2 && !once) {
			fprintf(stderr, "%s: watch takes only --once\n", argv[0]);
			return 2;
		}
		static const char request[] = "{\"type\":\"watch\"}\n";
		return talk(once ? WATCH_ONCE : WATCH, request, sizeof(request) - 1);
	}
	return run_command(argc - 1, argv + 1);
}
