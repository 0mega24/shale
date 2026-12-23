// SPDX-License-Identifier: BSD-2-Clause
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "../support/json_parse.h"
#include "ipc/strbuf.h"

static int failures = 0;

#define CHECK(cond)                                                                                \
	do {                                                                                       \
		if (!(cond)) {                                                                     \
			fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond);            \
			failures++;                                                                \
		}                                                                                  \
	} while (0)

#define FFFD "\xef\xbf\xbd" /* U+FFFD is written as its 3 UTF-8 bytes, not as \ufffd */

/* in: raw bytes; json: exact json_escape_append output; decoded: what json_parse gives back. */
struct escape_case {
	const char *in;
	const char *json;
	const char *decoded;
};

/* Escape in, compare the JSON text, then parse it back and compare the decoded string. */
static void check_escape(const struct escape_case *c) {
	const char *in = c->in;
	const char *json = c->json;
	const char *decoded = c->decoded;
	struct strbuf sb;
	sb_init(&sb);
	json_escape_append(&sb, in);
	if (strcmp(sb.data, json) != 0) {
		fprintf(stderr, "FAIL escape: got [%s] want [%s]\n", sb.data, json);
		failures++;
	}
	CHECK(sb.len == strlen(sb.data));
	char err[128];
	struct json_value *v = json_parse(sb.data, err, sizeof(err));
	CHECK(v != NULL && v->type == JSON_STRING && strcmp(v->string, decoded) == 0);
	json_free(v);
	free(sb.data);
}

static void test_appendf_long(void) {
	char *big = malloc(2001);
	memset(big, 'x', 2000);
	big[2000] = '\0';
	struct strbuf sb;
	sb_init(&sb);
	sb_appendf(&sb, "<%s>%d", big, 7);
	CHECK(sb.len == 2003);
	CHECK(strlen(sb.data) == 2003);
	CHECK(sb.data[0] == '<' && memcmp(sb.data + 1, big, 2000) == 0);
	CHECK(strcmp(sb.data + 2001, ">7") == 0);
	free(sb.data);
	free(big);
}

static void test_control_bytes(void) {
	for (int c = 0x01; c < 0x20; c++) {
		char in[2] = {(char)c, '\0'};
		char json[16];
		if (c == '\n') {
			snprintf(json, sizeof(json), "\"\\n\"");
		} else {
			snprintf(json, sizeof(json), "\"\\u%04x\"", c);
		}
		check_escape(&(struct escape_case){in, json, in});
	}
	check_escape(&(struct escape_case){"a\"b\\c", "\"a\\\"b\\\\c\"", "a\"b\\c"});
}

static void test_utf8(void) {
	/* Valid multi-byte text: 2, 3 and 4 byte forms, plus the U+10FFFF limit. */
	const char *ok = "\xc3\xa9 \xe2\x82\xac \xf0\x9f\x98\x80 \xf4\x8f\xbf\xbf";
	char ok_json[64];
	snprintf(ok_json, sizeof(ok_json), "\"%s\"", ok);
	check_escape(&(struct escape_case){ok, ok_json, ok});

	/* One U+FFFD per maximal invalid subpart (Unicode 3.9, the same as Python "replace"). */
	static const struct escape_case bad[] = {
	    {"a\xff"
	     "b",
	     "\"a" FFFD "b\"", "a" FFFD "b"},
	    {"\xc3"
	     "A",
	     "\"" FFFD "A\"", FFFD "A"},
	    {"x\xc3", "\"x" FFFD "\"", "x" FFFD},
	    {"\xe2\x82"
	     "A",
	     "\"" FFFD "A\"", FFFD "A"},
	    {"\xc0\x80", "\"" FFFD FFFD "\"", FFFD FFFD},
	    {"\xed\xa0\x80", "\"" FFFD FFFD FFFD "\"", FFFD FFFD FFFD},
	    {"\xf4\x90\x80\x80", "\"" FFFD FFFD FFFD FFFD "\"", FFFD FFFD FFFD FFFD},
	    {"\x80\"", "\"" FFFD "\\\"\"", FFFD "\""},
	};
	for (size_t i = 0; i < sizeof(bad) / sizeof(bad[0]); i++) {
		check_escape(&bad[i]);
	}
}

static void test_long_string(void) {
	size_t n = 5000;
	char *in = malloc(n + 1);
	for (size_t i = 0; i < n; i++) {
		in[i] = (char)('a' + i % 26);
	}
	in[n] = '\0';
	struct strbuf sb;
	sb_init(&sb);
	sb_appendf(&sb, "{\"title\":");
	json_escape_append(&sb, in);
	sb_append(&sb, "}");
	char err[128];
	struct json_value *v = json_parse(sb.data, err, sizeof(err));
	CHECK(v != NULL);
	const char *title = json_object_get_string(v, "title");
	CHECK(title != NULL && strcmp(title, in) == 0);
	json_free(v);
	free(sb.data);
	free(in);
}

int main(void) {
	test_appendf_long();
	test_control_bytes();
	test_utf8();
	test_long_string();
	if (failures > 0) {
		fprintf(stderr, "%d failure(s)\n", failures);
		return 1;
	}
	printf("json_writer: all passed\n");
	return 0;
}
