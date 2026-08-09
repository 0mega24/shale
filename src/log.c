#include "log.h"

#include <stdarg.h>
#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#include <unistd.h>

static enum shale_log_level min_level = SHALE_LOG_INFO;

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

void shale_log(enum shale_log_level level, const char *fmt, ...) {
	if (level > min_level) {
		return;
	}

	const char *color = level_color(level);
	const char *reset = "";
	if (color[0] != '\0') {
		reset = "\033[0m";
	}
	fprintf(stderr, "%s%s%s ", color, level_prefix(level), reset);

	va_list args;
	va_start(args, fmt);
	vfprintf(stderr, fmt, args);
	va_end(args);
	fputc('\n', stderr);
}

void *shale_xcalloc(size_t nmemb, size_t size) {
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
	void *ptr = malloc(size);
	if (ptr == NULL) {
		shale_log_error("out of memory allocating %zu bytes", size);
		abort();
	}
	return ptr;
}

void *shale_xrealloc(void *ptr, size_t size) {
	void *new_ptr = realloc(ptr, size);
	if (new_ptr == NULL) {
		shale_log_error(
		    "out of memory resizing allocation to %zu bytes", size);
		abort();
	}
	return new_ptr;
}
