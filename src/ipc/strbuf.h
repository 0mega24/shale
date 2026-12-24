// SPDX-License-Identifier: BSD-2-Clause
/* Growable string buffer and JSON string writer for IPC output. */
#ifndef SHALE_IPC_STRBUF_H
#define SHALE_IPC_STRBUF_H

#include <stddef.h>

struct strbuf {
	char *data;
	size_t len;
	size_t cap;
};

void sb_init(struct strbuf *sb);
void sb_append(struct strbuf *sb, const char *s);
void sb_appendf(struct strbuf *sb, const char *fmt, ...) __attribute__((format(printf, 2, 3)));
/* Length of the valid UTF-8 sequence at p (RFC 3629), or 0 with *bad set to the length of the
 * maximal invalid subpart, so each one becomes one U+FFFD (Unicode 3.9, Python "replace"). */
size_t shale_utf8_length(const unsigned char *p, size_t *bad);
void json_escape_append(struct strbuf *sb, const char *s);

#endif
