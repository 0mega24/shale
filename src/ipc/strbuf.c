// SPDX-License-Identifier: BSD-2-Clause
#include <stdarg.h>
#include <stdio.h>
#include <string.h>

#include "base/log.h"
#include "strbuf.h"

void sb_init(struct strbuf *sb) {
	sb->cap = 256;
	sb->data = shale_xmalloc(sb->cap);
	sb->data[0] = '\0';
	sb->len = 0;
}

static void sb_ensure(struct strbuf *sb, size_t extra) {
	if (sb->len + extra + 1 > sb->cap) {
		while (sb->len + extra + 1 > sb->cap) {
			sb->cap *= 2;
		}
		sb->data = shale_xrealloc(sb->data, sb->cap);
	}
}

static void sb_append_len(struct strbuf *sb, const char *s, size_t l) {
	sb_ensure(sb, l);
	memcpy(sb->data + sb->len, s, l);
	sb->len += l;
	sb->data[sb->len] = '\0';
}

void sb_append(struct strbuf *sb, const char *s) { sb_append_len(sb, s, strlen(s)); }

void sb_appendf(struct strbuf *sb, const char *fmt, ...) {
	va_list ap;
	va_list again;
	va_start(ap, fmt);
	va_copy(again, ap);
	int n = vsnprintf(NULL, 0, fmt, ap);
	va_end(ap);
	if (n > 0) {
		sb_ensure(sb, (size_t)n);
		vsnprintf(sb->data + sb->len, (size_t)n + 1, fmt, again);
		sb->len += (size_t)n;
	}
	va_end(again);
}

/* Length of the valid UTF-8 sequence at p (RFC 3629), or 0 with *bad set to the length of the
 * maximal invalid subpart, so each one becomes one U+FFFD (Unicode 3.9, Python "replace"). */
static size_t utf8_seq(const unsigned char *p, size_t *bad) {
	unsigned char lo = 0x80;
	unsigned char hi = 0xbf;
	size_t n;
	if (p[0] < 0x80) {
		return 1;
	} else if (p[0] >= 0xc2 && p[0] <= 0xdf) {
		n = 2;
	} else if (p[0] >= 0xe0 && p[0] <= 0xef) {
		n = 3;
		lo = p[0] == 0xe0 ? 0xa0 : lo; /* overlong */
		hi = p[0] == 0xed ? 0x9f : hi; /* surrogates */
	} else if (p[0] >= 0xf0 && p[0] <= 0xf4) {
		n = 4;
		lo = p[0] == 0xf0 ? 0x90 : lo; /* overlong */
		hi = p[0] == 0xf4 ? 0x8f : hi; /* above U+10FFFF */
	} else {
		*bad = 1;
		return 0;
	}
	for (size_t i = 1; i < n; i++) {
		if (p[i] < lo || p[i] > hi) { /* also stops at the NUL terminator */
			*bad = i;
			return 0;
		}
		lo = 0x80;
		hi = 0xbf;
	}
	return n;
}

void json_escape_append(struct strbuf *sb, const char *s) {
	const unsigned char *p = (const unsigned char *)s;
	const unsigned char *run = p;
	sb_append(sb, "\"");
	while (*p != '\0') {
		size_t bad = 0;
		size_t n = (*p < 0x20 || *p == '"' || *p == '\\') ? 0 : utf8_seq(p, &bad);
		if (n > 0) {
			p += n;
			continue;
		}
		sb_append_len(sb, (const char *)run, (size_t)(p - run));
		if (bad > 0) {
			sb_append(sb, "\xef\xbf\xbd"); /* U+FFFD */
			p += bad;
		} else {
			if (*p == '\n') {
				sb_append(sb, "\\n");
			} else if (*p < 0x20) {
				sb_appendf(sb, "\\u%04x", (unsigned int)*p);
			} else {
				char e[3] = {'\\', (char)*p, '\0'};
				sb_append(sb, e);
			}
			p++;
		}
		run = p;
	}
	sb_append_len(sb, (const char *)run, (size_t)(p - run));
	sb_append(sb, "\"");
}
