// SPDX-License-Identifier: BSD-2-Clause
/* Growable string buffer and JSON string writer for IPC output. */
#ifndef SHALE_IPC_STRBUF_H
#define SHALE_IPC_STRBUF_H

#include <stddef.h>

struct shale_config_errors;

struct strbuf {
	char *data;
	size_t len;
	size_t cap;
};

void sb_init(struct strbuf *sb);
void sb_append(struct strbuf *sb, const char *s);
void sb_appendf(struct strbuf *sb, const char *fmt, ...) __attribute__((format(printf, 2, 3)));
void json_escape_append(struct strbuf *sb, const char *s);
void ipc_json_append_config_errors(struct strbuf *sb, const struct shale_config_errors *errors);

#endif
