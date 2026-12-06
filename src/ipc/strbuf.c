#include <stdarg.h>
#include <stdio.h>
#include <string.h>

#include "log.h"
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

void sb_append(struct strbuf *sb, const char *s) {
	size_t l = strlen(s);
	sb_ensure(sb, l);
	memcpy(sb->data + sb->len, s, l + 1);
	sb->len += l;
}

void sb_appendf(struct strbuf *sb, const char *fmt, ...) {
	char buf[512];
	va_list ap;
	va_start(ap, fmt);
	vsnprintf(buf, sizeof(buf), fmt, ap);
	va_end(ap);
	sb_append(sb, buf);
}

void json_escape_append(struct strbuf *sb, const char *s) {
	sb_append(sb, "\"");
	for (const char *p = s; *p != '\0'; p++) {
		if (*p == '"' || *p == '\\') {
			char e[3] = {'\\', *p, '\0'};
			sb_append(sb, e);
		} else if (*p == '\n') {
			sb_append(sb, "\\n");
		} else if ((unsigned char)*p < 0x20) {
			sb_appendf(sb, "\\u%04x", (unsigned int)(unsigned char)*p);
		} else {
			char e[2] = {*p, '\0'};
			sb_append(sb, e);
		}
	}
	sb_append(sb, "\"");
}
