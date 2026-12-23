// SPDX-License-Identifier: BSD-2-Clause
#include <ctype.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "json_parse.h"
#include "base/log.h"

/* Bounds for untrusted input: recursion depth and total memory. */
#define JSON_MAX_DEPTH 64
#define JSON_MAX_NODES 1000000

struct parser {
	const char *p;
	char *err;
	size_t errlen;
	bool failed;
	unsigned int depth;
	size_t nodes;
};

static void fail(struct parser *ps, const char *msg) {
	if (!ps->failed) {
		snprintf(ps->err, ps->errlen, "%s", msg);
		ps->failed = true;
	}
}

static void skip_ws(struct parser *ps) {
	while (*ps->p == ' ' || *ps->p == '\t' || *ps->p == '\n' || *ps->p == '\r') {
		ps->p++;
	}
}

static struct json_value *new_value(enum json_type type) {
	struct json_value *v = shale_xcalloc(1, sizeof(*v));
	v->type = type;
	return v;
}

static struct json_value *parse_value(struct parser *ps);

static void append_utf8(char **buf, size_t *len, size_t *cap, unsigned int cp) {
	char enc[4];
	int n = 0;
	if (cp <= 0x7F) {
		enc[n++] = (char)cp;
	} else if (cp <= 0x7FF) {
		enc[n++] = (char)(0xC0 | (cp >> 6));
		enc[n++] = (char)(0x80 | (cp & 0x3F));
	} else if (cp <= 0xFFFF) {
		enc[n++] = (char)(0xE0 | (cp >> 12));
		enc[n++] = (char)(0x80 | ((cp >> 6) & 0x3F));
		enc[n++] = (char)(0x80 | (cp & 0x3F));
	} else {
		enc[n++] = (char)(0xF0 | (cp >> 18));
		enc[n++] = (char)(0x80 | ((cp >> 12) & 0x3F));
		enc[n++] = (char)(0x80 | ((cp >> 6) & 0x3F));
		enc[n++] = (char)(0x80 | (cp & 0x3F));
	}
	if (*len + (size_t)n + 1 > *cap) {
		*cap = (*len + n + 1) * 2;
		*buf = shale_xrealloc(*buf, *cap);
	}
	memcpy(*buf + *len, enc, n);
	*len += n;
}

/* Reads the 4 hex digits of a unicode escape. */
static bool read_hex4(struct parser *ps, unsigned int *cp) {
	*cp = 0;
	for (int i = 0; i < 4; i++) {
		unsigned char h = (unsigned char)ps->p[i];
		if (!isxdigit(h)) {
			fail(ps, "invalid \\u escape");
			return false;
		}
		*cp = (*cp << 4) | (unsigned int)(isdigit(h) ? h - '0' : (tolower(h) - 'a' + 10));
	}
	ps->p += 4;
	return true;
}

/* Reads a unicode escape after the 'u': a surrogate pair gives one code point. NUL and lone
 * surrogates are refused, so an escape never ends a C string early or encodes a lone half. */
static bool read_unicode_escape(struct parser *ps, unsigned int *cp) {
	if (!read_hex4(ps, cp)) {
		return false;
	}
	if (*cp == 0) {
		fail(ps, "\\u0000 is not allowed");
		return false;
	}
	if (*cp >= 0xDC00 && *cp <= 0xDFFF) {
		fail(ps, "lone low surrogate");
		return false;
	}
	if (*cp < 0xD800 || *cp > 0xDBFF) {
		return true;
	}
	unsigned int low;
	if (ps->p[0] != '\\' || ps->p[1] != 'u') {
		fail(ps, "lone high surrogate");
		return false;
	}
	ps->p += 2;
	if (!read_hex4(ps, &low)) {
		return false;
	}
	if (low < 0xDC00 || low > 0xDFFF) {
		fail(ps, "lone high surrogate");
		return false;
	}
	*cp = 0x10000 + ((*cp - 0xD800) << 10) + (low - 0xDC00);
	return true;
}

static char *parse_string_raw(struct parser *ps) {
	if (*ps->p != '"') {
		fail(ps, "expected string");
		return NULL;
	}
	ps->p++;
	size_t cap = 32, len = 0;
	char *buf = shale_xmalloc(cap);
	while (*ps->p != '"') {
		if (*ps->p == '\0') {
			fail(ps, "unterminated string");
			free(buf);
			return NULL;
		}
		unsigned char c = (unsigned char)*ps->p;
		if (c < 0x20) {
			fail(ps, "unescaped control character in string");
			free(buf);
			return NULL;
		}
		if (c == '\\') {
			ps->p++;
			switch (*ps->p) {
			case '"':
				append_utf8(&buf, &len, &cap, '"');
				ps->p++;
				break;
			case '\\':
				append_utf8(&buf, &len, &cap, '\\');
				ps->p++;
				break;
			case '/':
				append_utf8(&buf, &len, &cap, '/');
				ps->p++;
				break;
			case 'b':
				append_utf8(&buf, &len, &cap, '\b');
				ps->p++;
				break;
			case 'f':
				append_utf8(&buf, &len, &cap, '\f');
				ps->p++;
				break;
			case 'n':
				append_utf8(&buf, &len, &cap, '\n');
				ps->p++;
				break;
			case 'r':
				append_utf8(&buf, &len, &cap, '\r');
				ps->p++;
				break;
			case 't':
				append_utf8(&buf, &len, &cap, '\t');
				ps->p++;
				break;
			case 'u': {
				ps->p++;
				unsigned int cp;
				if (!read_unicode_escape(ps, &cp)) {
					free(buf);
					return NULL;
				}
				append_utf8(&buf, &len, &cap, cp);
				break;
			}
			default:
				fail(ps, "invalid escape sequence");
				free(buf);
				return NULL;
			}
		} else {
			if (len + 1 > cap) {
				cap *= 2;
				buf = shale_xrealloc(buf, cap);
			}
			buf[len++] = (char)c;
			ps->p++;
		}
	}
	ps->p++;
	if (len + 1 > cap) {
		buf = shale_xrealloc(buf, len + 1);
	}
	buf[len] = '\0';
	return buf;
}

static struct json_value *parse_object(struct parser *ps) {
	struct json_value *v = new_value(JSON_OBJECT);
	ps->p++;
	skip_ws(ps);
	if (*ps->p == '}') {
		ps->p++;
		return v;
	}
	size_t cap = 4;
	v->keys = (char **)shale_xcalloc(cap, sizeof(char *));
	v->items = (struct json_value **)shale_xcalloc(cap, sizeof(struct json_value *));
	while (true) {
		skip_ws(ps);
		char *key = parse_string_raw(ps);
		if (ps->failed) {
			free(key);
			return v;
		}
		skip_ws(ps);
		if (*ps->p != ':') {
			fail(ps, "expected ':' in object");
			free(key);
			return v;
		}
		ps->p++;
		skip_ws(ps);
		struct json_value *val = parse_value(ps);
		if (v->count == cap) {
			cap *= 2;
			v->keys = (char **)shale_xrealloc((void *)v->keys, cap * sizeof(char *));
			v->items = (struct json_value **)shale_xrealloc(
			    (void *)v->items, cap * sizeof(struct json_value *));
		}
		v->keys[v->count] = key;
		v->items[v->count] = val;
		v->count++;
		if (ps->failed) {
			return v;
		}
		skip_ws(ps);
		if (*ps->p == ',') {
			ps->p++;
			continue;
		}
		if (*ps->p == '}') {
			ps->p++;
			return v;
		}
		fail(ps, "expected ',' or '}' in object");
		return v;
	}
}

static struct json_value *parse_array(struct parser *ps) {
	struct json_value *v = new_value(JSON_ARRAY);
	ps->p++;
	skip_ws(ps);
	if (*ps->p == ']') {
		ps->p++;
		return v;
	}
	size_t cap = 4;
	v->items = (struct json_value **)shale_xcalloc(cap, sizeof(struct json_value *));
	while (true) {
		skip_ws(ps);
		struct json_value *val = parse_value(ps);
		if (v->count == cap) {
			cap *= 2;
			v->items = (struct json_value **)shale_xrealloc(
			    (void *)v->items, cap * sizeof(struct json_value *));
		}
		v->items[v->count++] = val;
		if (ps->failed) {
			return v;
		}
		skip_ws(ps);
		if (*ps->p == ',') {
			ps->p++;
			continue;
		}
		if (*ps->p == ']') {
			ps->p++;
			return v;
		}
		fail(ps, "expected ',' or ']' in array");
		return v;
	}
}

/* RFC 8259 number grammar; strtod alone also takes 01, 1., hex, inf and nan. */
static const char *number_end(const char *q) {
	if (*q == '-') {
		q++;
	}
	if (*q == '0') {
		q++;
	} else if (isdigit((unsigned char)*q)) {
		while (isdigit((unsigned char)*q)) {
			q++;
		}
	} else {
		return NULL;
	}
	if (*q == '.') {
		q++;
		if (!isdigit((unsigned char)*q)) {
			return NULL;
		}
		while (isdigit((unsigned char)*q)) {
			q++;
		}
	}
	if (*q == 'e' || *q == 'E') {
		q++;
		if (*q == '+' || *q == '-') {
			q++;
		}
		if (!isdigit((unsigned char)*q)) {
			return NULL;
		}
		while (isdigit((unsigned char)*q)) {
			q++;
		}
	}
	return q;
}

static struct json_value *parse_container(struct parser *ps, bool object) {
	if (ps->depth == JSON_MAX_DEPTH) {
		fail(ps, "nesting too deep");
		return new_value(JSON_NULL);
	}
	ps->depth++;
	struct json_value *v = object ? parse_object(ps) : parse_array(ps);
	ps->depth--;
	return v;
}

static struct json_value *parse_value(struct parser *ps) {
	skip_ws(ps);
	if (++ps->nodes > JSON_MAX_NODES) {
		fail(ps, "too many values");
		return new_value(JSON_NULL);
	}
	char c = *ps->p;
	if (c == '{' || c == '[') {
		return parse_container(ps, c == '{');
	}
	if (c == '"') {
		struct json_value *v = new_value(JSON_STRING);
		v->string = parse_string_raw(ps);
		return v;
	}
	if (strncmp(ps->p, "true", 4) == 0) {
		ps->p += 4;
		struct json_value *v = new_value(JSON_BOOL);
		v->boolean = true;
		return v;
	}
	if (strncmp(ps->p, "false", 5) == 0) {
		ps->p += 5;
		struct json_value *v = new_value(JSON_BOOL);
		v->boolean = false;
		return v;
	}
	if (strncmp(ps->p, "null", 4) == 0) {
		ps->p += 4;
		return new_value(JSON_NULL);
	}
	if (c == '-' || isdigit((unsigned char)c)) {
		const char *grammar_end = number_end(ps->p);
		char *end;
		double d = strtod(ps->p, &end);
		if (grammar_end == NULL || end != grammar_end) {
			fail(ps, "invalid number");
			return new_value(JSON_NULL);
		}
		if (isinf(d)) {
			fail(ps, "number out of range");
			return new_value(JSON_NULL);
		}
		ps->p = end;
		struct json_value *v = new_value(JSON_NUMBER);
		v->number = d;
		return v;
	}
	fail(ps, "unexpected token");
	return new_value(JSON_NULL);
}

struct json_value *json_parse(const char *text, char *err, size_t errlen) {
	struct parser ps = {.p = text, .err = err, .errlen = errlen, .failed = false};
	if (err != NULL && errlen > 0) {
		err[0] = '\0';
	}
	struct json_value *v = parse_value(&ps);
	if (!ps.failed) {
		skip_ws(&ps);
		if (*ps.p != '\0') {
			fail(&ps, "trailing data after JSON value");
		}
	}
	if (ps.failed) {
		json_free(v);
		return NULL;
	}
	return v;
}

void json_free(struct json_value *v) {
	if (v == NULL) {
		return;
	}
	switch (v->type) {
	case JSON_STRING:
		free(v->string);
		break;
	case JSON_ARRAY:
		for (size_t i = 0; i < v->count; i++) {
			json_free(v->items[i]);
		}
		free((void *)v->items);
		break;
	case JSON_OBJECT:
		for (size_t i = 0; i < v->count; i++) {
			free(v->keys[i]);
			json_free(v->items[i]);
		}
		free((void *)v->keys);
		free((void *)v->items);
		break;
	default:
		break;
	}
	free(v);
}

const struct json_value *json_object_get(const struct json_value *v, const char *key) {
	if (v == NULL || v->type != JSON_OBJECT) {
		return NULL;
	}
	/* Last key wins, as for callers that apply every member in order. */
	for (size_t i = v->count; i > 0; i--) {
		if (strcmp(v->keys[i - 1], key) == 0) {
			return v->items[i - 1];
		}
	}
	return NULL;
}

const char *json_object_get_string(const struct json_value *v, const char *key) {
	const struct json_value *s = json_object_get(v, key);
	if (s == NULL || s->type != JSON_STRING) {
		return NULL;
	}
	return s->string;
}
