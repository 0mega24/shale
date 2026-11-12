#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "json_parse.h"
#include "log.h"

struct parser {
	const char *p;
	char *err;
	size_t errlen;
	bool failed;
};

static void fail(struct parser *ps, const char *msg) {
	if (!ps->failed) {
		snprintf(ps->err, ps->errlen, "%s", msg);
		ps->failed = true;
	}
}

static void skip_ws(struct parser *ps) {
	while (*ps->p == ' ' || *ps->p == '\t' || *ps->p == '\n' ||
	       *ps->p == '\r') {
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
	} else {
		enc[n++] = (char)(0xE0 | (cp >> 12));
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
				unsigned int cp = 0;
				for (int i = 0; i < 4; i++) {
					if (!isxdigit(
						(unsigned char)ps->p[i])) {
						fail(ps, "invalid \\u escape");
						free(buf);
						return NULL;
					}
					char hex[2] = {ps->p[i], '\0'};
					cp = (cp << 4) | (unsigned int)strtoul(
							     hex, NULL, 16);
				}
				ps->p += 4;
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
	v->items = (struct json_value **)shale_xcalloc(
	    cap, sizeof(struct json_value *));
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
			v->keys = (char **)shale_xrealloc((void *)v->keys,
							  cap * sizeof(char *));
			v->items = (struct json_value **)shale_xrealloc(
			    (void *)v->items,
			    cap * sizeof(struct json_value *));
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
	v->items = (struct json_value **)shale_xcalloc(
	    cap, sizeof(struct json_value *));
	while (true) {
		skip_ws(ps);
		struct json_value *val = parse_value(ps);
		if (v->count == cap) {
			cap *= 2;
			v->items = (struct json_value **)shale_xrealloc(
			    (void *)v->items,
			    cap * sizeof(struct json_value *));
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

static struct json_value *parse_value(struct parser *ps) {
	skip_ws(ps);
	char c = *ps->p;
	if (c == '{') {
		return parse_object(ps);
	}
	if (c == '[') {
		return parse_array(ps);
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
		char *end;
		double d = strtod(ps->p, &end);
		if (end == ps->p) {
			fail(ps, "invalid number");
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
	struct parser ps = {
	    .p = text, .err = err, .errlen = errlen, .failed = false};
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

const struct json_value *json_object_get(const struct json_value *v,
					 const char *key) {
	if (v == NULL || v->type != JSON_OBJECT) {
		return NULL;
	}
	for (size_t i = 0; i < v->count; i++) {
		if (strcmp(v->keys[i], key) == 0) {
			return v->items[i];
		}
	}
	return NULL;
}

const char *json_object_get_string(const struct json_value *v,
				   const char *key) {
	const struct json_value *s = json_object_get(v, key);
	if (s == NULL || s->type != JSON_STRING) {
		return NULL;
	}
	return s->string;
}
