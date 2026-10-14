#include "log.h"

#include <errno.h>
#include <limits.h>
#include <stdarg.h>
#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

/* Two rotated files of this size cap total on-disk log usage at ~10MB. */
#define SHALE_LOG_ROTATE_BYTES ((size_t)5 * 1024 * 1024)

static enum shale_log_level min_level = SHALE_LOG_INFO;
static FILE *log_file = NULL;
static char log_file_path[PATH_MAX];

static const char *level_prefix(enum shale_log_level level) {
	switch (level) {
	case SHALE_LOG_ERROR:
		return "[ERROR]";
	case SHALE_LOG_WARN:
		return "[WARN ]";
	case SHALE_LOG_INFO:
		return "[INFO ]";
	case SHALE_LOG_DEBUG:
		return "[DEBUG]";
	}
	return "[UNKWN]";
}

static const char *level_color(enum shale_log_level level) {
	if (!isatty(STDERR_FILENO)) {
		return "";
	}

	switch (level) {
	case SHALE_LOG_ERROR:
		return "\033[31m";
	case SHALE_LOG_WARN:
		return "\033[33m";
	case SHALE_LOG_INFO:
		return "\033[32m";
	case SHALE_LOG_DEBUG:
		return "\033[36m";
	}
	return "";
}

void shale_log_init(enum shale_log_level level) { min_level = level; }

void shale_log_set_file(const char *path) {
	if (log_file != NULL) {
		fclose(log_file);
		log_file = NULL;
	}
	if (path == NULL) {
		return;
	}

	log_file = fopen(path, "a");
	if (log_file == NULL) {
		shale_log_error("failed to open log file %s: %s", path,
				strerror(errno));
		return;
	}

	/* Leave room to always append ".old" without truncation. */
	size_t len = strnlen(path, sizeof(log_file_path) - strlen(".old") - 1);
	memcpy(log_file_path, path, len);
	log_file_path[len] = '\0';
}

/* Rotates before writing if the incoming line would push the active file
 * past SHALE_LOG_ROTATE_BYTES, so a single file never grows unbounded. */
static void shale_log_rotate_if_needed(size_t next_line_len) {
	if (log_file == NULL) {
		return;
	}

	long size = ftell(log_file);
	if (size < 0 ||
	    (size_t)size + next_line_len <= SHALE_LOG_ROTATE_BYTES) {
		return;
	}

	fclose(log_file);
	char old_path[PATH_MAX + sizeof(".old")];
	snprintf(old_path, sizeof(old_path), "%s.old", log_file_path);
	rename(log_file_path, old_path);
	log_file = fopen(log_file_path, "w");
}

void shale_log_vlog(enum shale_log_level level, const char *fmt, va_list args) {
	if (level > min_level) {
		return;
	}

	char message[4096];
	vsnprintf(message, sizeof(message), fmt, args);

	const char *color = level_color(level);
	const char *reset = color[0] != '\0' ? "\033[0m" : "";
	fprintf(stderr, "%s%s%s %s\n", color, level_prefix(level), reset,
		message);

	if (log_file != NULL) {
		size_t line_len =
		    strlen(level_prefix(level)) + strlen(message) + 2;
		shale_log_rotate_if_needed(line_len);
		if (log_file != NULL) {
			fprintf(log_file, "%s %s\n", level_prefix(level),
				message);
			fflush(log_file);
		}
	}
}

void shale_log(enum shale_log_level level, const char *fmt, ...) {
	va_list args;
	va_start(args, fmt);
	shale_log_vlog(level, fmt, args);
	va_end(args);
}

void *shale_xcalloc(size_t nmemb, size_t size) {
	if (nmemb == 0 || size == 0) {
		nmemb = 1;
		size = 1;
	}
	void *ptr = calloc(nmemb, size);
	if (ptr == NULL) {
		shale_log_error(
		    "out of memory allocating %zu objects of %zu bytes", nmemb,
		    size);
		abort();
	}
	return ptr;
}

void *shale_xmalloc(size_t size) {
	if (size == 0) {
		size = 1;
	}
	void *ptr = malloc(size);
	if (ptr == NULL) {
		shale_log_error("out of memory allocating %zu bytes", size);
		abort();
	}
	return ptr;
}

void *shale_xrealloc(void *ptr, size_t size) {
	if (size == 0) {
		size = 1;
	}
	void *new_ptr = realloc(ptr, size);
	if (new_ptr == NULL) {
		shale_log_error(
		    "out of memory resizing allocation to %zu bytes", size);
		abort();
	}
	return new_ptr;
}
