#ifndef SHALE_LOG_H
#define SHALE_LOG_H

#include <stdarg.h>
#include <stddef.h>

enum shale_log_level {
	SHALE_LOG_ERROR = 0,
	SHALE_LOG_WARN,
	SHALE_LOG_INFO,
	SHALE_LOG_DEBUG,
};

void shale_log_init(enum shale_log_level level);
void shale_log(enum shale_log_level level, const char *fmt, ...)
    __attribute__((format(printf, 2, 3)));
void shale_log_vlog(enum shale_log_level level, const char *fmt, va_list args)
    __attribute__((format(printf, 2, 0)));

/* Mirror all log output into `path` in addition to stderr, capped at
 * roughly 2x SHALE_LOG_ROTATE_BYTES on disk: once the active file crosses
 * that size it's rotated to "<path>.old" (overwriting any previous one) and
 * a fresh file is started. Pass NULL to stop file logging. */
void shale_log_set_file(const char *path);

void *shale_xcalloc(size_t nmemb, size_t size);
void *shale_xmalloc(size_t size);
void *shale_xrealloc(void *ptr, size_t size);

#define shale_log_error(fmt, ...) shale_log(SHALE_LOG_ERROR, fmt, ##__VA_ARGS__)
#define shale_log_warn(fmt, ...) shale_log(SHALE_LOG_WARN, fmt, ##__VA_ARGS__)
#define shale_log_info(fmt, ...) shale_log(SHALE_LOG_INFO, fmt, ##__VA_ARGS__)
#define shale_log_debug(fmt, ...) shale_log(SHALE_LOG_DEBUG, fmt, ##__VA_ARGS__)

#endif
