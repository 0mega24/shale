// SPDX-License-Identifier: BSD-2-Clause
#define _GNU_SOURCE /* stpcpy */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "../support/json_parse.h"

static int failures = 0;

#define CHECK(cond)                                                                                \
	do {                                                                                       \
		if (!(cond)) {                                                                     \
			fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond);            \
			failures++;                                                                \
		}                                                                                  \
	} while (0)

static bool parses(const char *text) {
	char err[128];
	struct json_value *v = json_parse(text, err, sizeof(err));
	json_free(v);
	return v != NULL;
}

static char *repeat(const char *head, const char *unit, size_t n, const char *tail) {
	char *s = malloc(strlen(head) + strlen(unit) * n + strlen(tail) + 1);
	char *p = stpcpy(s, head);
	for (size_t i = 0; i < n; i++) {
		p = stpcpy(p, unit);
	}
	stpcpy(p, tail);
	return s;
}

static void test_numbers(void) {
	static const char *const good[] = {"0", "-0", "1", "-12", "1.5", "1e3", "1E+3", "2.5e-3"};
	static const char *const bad[] = {"01", "-01",	"1.",  ".5",  "-",     "1e",	"1e+",
					  "+1", "0x10", "inf", "nan", "1e400", "-1e400"};
	for (size_t i = 0; i < sizeof(good) / sizeof(good[0]); i++) {
		if (!parses(good[i])) {
			fprintf(stderr, "FAIL good number %s\n", good[i]);
			failures++;
		}
	}
	for (size_t i = 0; i < sizeof(bad) / sizeof(bad[0]); i++) {
		if (parses(bad[i])) {
			fprintf(stderr, "FAIL bad number %s\n", bad[i]);
			failures++;
		}
	}
}

static void test_unicode(void) {
	char err[128];
	CHECK(!parses("\"a\\u0000b\""));
	CHECK(!parses("\"\\ud83d\""));	      /* lone high surrogate */
	CHECK(!parses("\"\\ude00\""));	      /* lone low surrogate */
	CHECK(!parses("\"\\ud83d\\u0041\"")); /* high surrogate, then not a low one */

	/* Non-BMP: an escaped pair and the raw UTF-8 both give U+1F600. */
	struct json_value *v =
	    json_parse("[\"\\ud83d\\ude00\", \"\xf0\x9f\x98\x80\"]", err, sizeof(err));
	CHECK(v != NULL);
	if (v != NULL) {
		CHECK(strcmp(v->items[0]->string, "\xf0\x9f\x98\x80") == 0);
		CHECK(strcmp(v->items[1]->string, "\xf0\x9f\x98\x80") == 0);
	}
	json_free(v);
}

static void test_limits(void) {
	char *ok = repeat("", "[", 64, "");
	char *ok_full = repeat(ok, "]", 64, "");
	CHECK(parses(ok_full));
	free(ok);
	free(ok_full);

	char *deep = repeat("", "[", 100000, "");
	char err[128];
	struct json_value *v = json_parse(deep, err, sizeof(err));
	CHECK(v == NULL);
	CHECK(strstr(err, "nest") != NULL);
	free(deep);

	char *wide = repeat("[0", ",0", 1000000, "]"); /* 1,000,002 nodes with the array */
	v = json_parse(wide, err, sizeof(err));
	CHECK(v == NULL);
	CHECK(strstr(err, "too many") != NULL);
	free(wide);
}

static void test_duplicate_keys(void) {
	/* Policy: the last key wins, the same as state.c loops that apply every member. */
	char err[128];
	struct json_value *v =
	    json_parse("{\"type\":\"state\",\"type\":\"other\"}", err, sizeof(err));
	CHECK(v != NULL);
	CHECK(strcmp(json_object_get_string(v, "type"), "other") == 0);
	json_free(v);
}

int main(void) {
	test_numbers();
	test_unicode();
	test_limits();
	test_duplicate_keys();
	if (failures > 0) {
		fprintf(stderr, "%d failure(s)\n", failures);
		return 1;
	}
	printf("json_parse: all passed\n");
	return 0;
}
