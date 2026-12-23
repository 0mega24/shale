// SPDX-License-Identifier: BSD-2-Clause
#include <errno.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <sys/un.h>
#include <unistd.h>

#include "ipc/socket_path.h"
#include "ipc/wire.h"

static bool write_all(int fd, const void *buf, size_t len) {
	const char *p = buf;
	size_t left = len;
	while (left > 0) {
		ssize_t n = write(fd, p, left);
		if (n < 0) {
			if (errno == EINTR) {
				continue;
			}
			return false;
		}
		if (n == 0) {
			return false;
		}
		p += n;
		left -= (size_t)n;
	}
	return true;
}

static ssize_t read_some(int fd, void *buf, size_t len) {
	ssize_t n;
	do {
		n = read(fd, buf, len);
	} while (n < 0 && errno == EINTR);
	return n;
}

/* On false, errno is 0 when the stream ended. */
static bool read_all(int fd, void *buf, size_t len) {
	char *p = buf;
	size_t left = len;
	while (left > 0) {
		ssize_t n = read_some(fd, p, left);
		if (n < 0) {
			return false;
		}
		if (n == 0) {
			errno = 0;
			return false;
		}
		p += n;
		left -= (size_t)n;
	}
	return true;
}

static void report_read_failure(const char *program, const char *at_end) {
	if (errno == 0) {
		fprintf(stderr, "%s: %s\n", program, at_end);
	} else {
		perror("read");
	}
}

/* The event stream or the command socket: where the environment says, else in the runtime folder.
 * -1 when it does not answer. */
static int connect_to_shale(bool stream) {
	const char *name = IPC_SOCKET_NAME, *from_env = getenv("SHALE_SOCKET");
	if (stream) {
		name = STREAM_SOCKET_NAME;
		from_env = getenv("SHALE_STREAM");
	}
	char path[256];
	int length;
	if (from_env != NULL && from_env[0] != '\0') {
		length = snprintf(path, sizeof(path), "%s", from_env);
	} else {
		length = snprintf(path, sizeof(path), "%s/%s", ipc_runtime_dir(), name);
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
		perror("connect");
		close(fd);
		return -1;
	}
	return fd;
}

/* Prints each line of the event stream until shale ends. */
static int watch(void) {
	static const char request[] = "{\"type\":\"watch\"}\n", error[] = "{\"type\":\"error\"";
	int fd = connect_to_shale(true);
	if (fd < 0) {
		return 1;
	}
	/* When this fails, shale has closed the connection, and the lines below have the reason. */
	(void)!send(fd, request, sizeof(request) - 1, MSG_NOSIGNAL);
	FILE *stream = fdopen(fd, "r");
	if (stream == NULL) {
		perror("fdopen");
		close(fd);
		return 1;
	}
	char *line = NULL;
	size_t capacity = 0;
	int status = 0;
	while (getline(&line, &capacity, stream) > 0) {
		fputs(line, stdout);
		fflush(stdout);
		if (strncmp(line, error, sizeof(error) - 1) == 0) {
			status = 1;
		}
	}
	if (ferror(stream)) {
		perror("read");
		status = 1;
	}
	free(line);
	fclose(stream);
	return status;
}

int main(int argc, char **argv) {
	if (argc < 2) {
		fprintf(stderr, "usage: %s SUBJECT [ARGS...]\n", argv[0]);
		return 2;
	}
	if (strcmp(argv[1], "-h") == 0 || strcmp(argv[1], "--help") == 0) {
		printf("usage: %s SUBJECT [ARGS...]\n"
		       "Send a command to the running shale compositor.\n"
		       "Subjects: node desktop workspace monitor query config "
		       "rule wm\n"
		       "          overview scratchpad lua subscribe\n"
		       "watch prints the state and each change, one JSON object on a line.\n"
		       "See the shale IPC reference for each subject's "
		       "flags.\n"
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
		if (argc > 2) {
			fprintf(stderr, "%s: watch takes no arguments\n", argv[0]);
			return 2;
		}
		return watch();
	}

	int fd = connect_to_shale(false);
	if (fd < 0) {
		return 1;
	}

	size_t payload_len = 0;
	for (int i = 1; i < argc; i++) {
		size_t arg_len = strlen(argv[i]) + 1;
		if (arg_len > IPC_MAX_MESSAGE_SIZE - payload_len) {
			fprintf(stderr, "%s: request too large\n", argv[0]);
			close(fd);
			return 1;
		}
		payload_len += arg_len;
	}
	char *payload = malloc(payload_len);
	if (payload == NULL) {
		fprintf(stderr, "%s: out of memory building request\n", argv[0]);
		close(fd);
		return 1;
	}
	size_t off = 0;
	for (int i = 1; i < argc; i++) {
		size_t l = strlen(argv[i]) + 1;
		memcpy(payload + off, argv[i], l);
		off += l;
	}

	unsigned char len_le[4];
	ipc_put_le32(len_le, (uint32_t)payload_len);
	if (!write_all(fd, len_le, sizeof(len_le)) || !write_all(fd, payload, payload_len)) {
		fprintf(stderr, "%s: failed to send request\n", argv[0]);
		free(payload);
		close(fd);
		return 1;
	}
	free(payload);

	uint8_t status;
	unsigned char resp_len_le[4];
	if (!read_all(fd, &status, sizeof(status)) ||
	    !read_all(fd, resp_len_le, sizeof(resp_len_le))) {
		report_read_failure(argv[0], "connection closed before response");
		close(fd);
		return 1;
	}
	uint32_t resp_len = ipc_get_le32(resp_len_le);
	if (resp_len > IPC_MAX_MESSAGE_SIZE) {
		fprintf(stderr, "%s: response too large\n", argv[0]);
		close(fd);
		return 1;
	}

	char *resp_payload = NULL;
	if (resp_len > 0) {
		resp_payload = malloc((size_t)resp_len + 1);
		if (resp_payload == NULL) {
			fprintf(stderr, "%s: out of memory reading response\n", argv[0]);
			close(fd);
			return 1;
		}
		if (!read_all(fd, resp_payload, resp_len)) {
			report_read_failure(argv[0], "connection closed while reading response");
			free(resp_payload);
			close(fd);
			return 1;
		}
		/* Buffer has size + 1 bytes. */
		/* NOLINTNEXTLINE(clang-analyzer-security.ArrayBound) */
		resp_payload[resp_len] = '\0';
	}

	bool is_subscribe = strcmp(argv[1], "subscribe") == 0;

	if (status != 0) {
		fprintf(stderr, "%s\n", resp_payload != NULL ? resp_payload : "error");
		free(resp_payload);
		close(fd);
		return 1;
	}

	if (resp_payload != NULL) {
		fputs(resp_payload, stdout);
	}
	free(resp_payload);

	if (is_subscribe) {
		char buf[4096];
		ssize_t n;
		while ((n = read_some(fd, buf, sizeof(buf))) > 0) {
			fwrite(buf, 1, (size_t)n, stdout);
			fflush(stdout);
		}
		if (n < 0) {
			perror("read");
			close(fd);
			return 1;
		}
	}

	close(fd);
	return 0;
}
