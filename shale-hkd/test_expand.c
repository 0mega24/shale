#include <stdio.h>
#include <string.h>

#include "expand.h"

static int failures = 0;

#define CHECK(cond) do { \
	if (!(cond)) { \
		fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond); \
		failures++; \
	} \
} while (0)

static char last_warning[512];
static int warning_count;

static void capture_warning(const char *msg, void *ud) {
	(void)ud;
	warning_count++;
	snprintf(last_warning, sizeof(last_warning), "%s", msg);
}

static struct hkd_binding *find(struct hkd_binding_list *list, const char *combo) {
	for (int i = 0; i < list->count; i++) {
		if (strcmp(list->items[i].combo, combo) == 0) {
			return &list->items[i];
		}
	}
	return NULL;
}

static void test_comments_and_blank_lines(void) {
	const char *content =
		"# a comment\n"
		"\n"
		"super + q\n"
		"    shalec wm -q\n"
		"\n"
		"# trailing comment\n";
	struct hkd_binding_list list;
	hkd_list_init(&list);
	warning_count = 0;
	hkd_parse(content, &list, capture_warning, NULL);

	CHECK(list.count == 1);
	struct hkd_binding *b = find(&list, "super+q");
	CHECK(b != NULL);
	CHECK(b != NULL && strcmp(b->command, "shalec wm -q") == 0);
	CHECK(warning_count == 0);

	hkd_list_free(&list);
}

static void test_multiline_command(void) {
	const char *content =
		"super + t\n"
		"    line one\n"
		"    line two\n";
	struct hkd_binding_list list;
	hkd_list_init(&list);
	hkd_parse(content, &list, capture_warning, NULL);

	CHECK(list.count == 1);
	struct hkd_binding *b = find(&list, "super+t");
	CHECK(b != NULL && strcmp(b->command, "line one\nline two") == 0);

	hkd_list_free(&list);
}

static void test_hotkey_without_command_warns(void) {
	const char *content = "super + q\nsuper + w\n    shalec node -f next\n";
	struct hkd_binding_list list;
	hkd_list_init(&list);
	warning_count = 0;
	hkd_parse(content, &list, capture_warning, NULL);

	CHECK(warning_count == 1);
	CHECK(list.count == 1);
	CHECK(find(&list, "super+w") != NULL);

	hkd_list_free(&list);
}

static void test_numeric_range_expansion(void) {
	const char *content =
		"super + {1-3}\n"
		"    shalec desktop -f {1,2,3}\n";
	struct hkd_binding_list list;
	hkd_list_init(&list);
	hkd_parse(content, &list, capture_warning, NULL);

	CHECK(list.count == 3);
	struct hkd_binding *b1 = find(&list, "super+1");
	struct hkd_binding *b2 = find(&list, "super+2");
	struct hkd_binding *b3 = find(&list, "super+3");
	CHECK(b1 != NULL && strcmp(b1->command, "shalec desktop -f 1") == 0);
	CHECK(b2 != NULL && strcmp(b2->command, "shalec desktop -f 2") == 0);
	CHECK(b3 != NULL && strcmp(b3->command, "shalec desktop -f 3") == 0);

	hkd_list_free(&list);
}

static void test_alpha_range_expansion(void) {
	const char *content =
		"super + {a-c}\n"
		"    shalec scratchpad toggle {a,b,c}\n";
	struct hkd_binding_list list;
	hkd_list_init(&list);
	hkd_parse(content, &list, capture_warning, NULL);

	CHECK(list.count == 3);
	CHECK(find(&list, "super+a") != NULL);
	CHECK(find(&list, "super+b") != NULL);
	CHECK(find(&list, "super+c") != NULL);

	hkd_list_free(&list);
}

static void test_underscore_empty_alternative(void) {
	const char *content =
		"super + {_,shift + }q\n"
		"    shalec node {-c,-k}\n";
	struct hkd_binding_list list;
	hkd_list_init(&list);
	hkd_parse(content, &list, capture_warning, NULL);

	CHECK(list.count == 2);
	struct hkd_binding *plain = find(&list, "super+q");
	struct hkd_binding *shifted = find(&list, "super+shift+q");
	CHECK(plain != NULL && strcmp(plain->command, "shalec node -c") == 0);
	CHECK(shifted != NULL && strcmp(shifted->command, "shalec node -k") == 0);

	hkd_list_free(&list);
}

/* differently-sized groups on one line combine as a cartesian product (2*4=8), not a lockstep zip */
static void test_pairwise_multi_group(void) {
	const char *content =
		"super + {_,shift + }{h,j,k,l}\n"
		"    shalec node -{f,s} {west,south,north,east}\n";
	struct hkd_binding_list list;
	hkd_list_init(&list);
	hkd_parse(content, &list, capture_warning, NULL);

	CHECK(list.count == 8);
	struct hkd_binding *b1 = find(&list, "super+h");
	struct hkd_binding *b2 = find(&list, "super+shift+h");
	struct hkd_binding *b3 = find(&list, "super+l");
	struct hkd_binding *b4 = find(&list, "super+shift+l");
	CHECK(b1 != NULL && strcmp(b1->command, "shalec node -f west") == 0);
	CHECK(b2 != NULL && strcmp(b2->command, "shalec node -s west") == 0);
	CHECK(b3 != NULL && strcmp(b3->command, "shalec node -f east") == 0);
	CHECK(b4 != NULL && strcmp(b4->command, "shalec node -s east") == 0);

	hkd_list_free(&list);
}

/* "1-9,0" mixes a range with a literal in one group; both must expand */
static void test_mixed_range_and_literal_segment(void) {
	const char *content =
		"super + {_,shift + }{1-9,0}\n"
		"    shalec desktop {-f,-d} '^{1-9,10}'\n";
	struct hkd_binding_list list;
	hkd_list_init(&list);
	hkd_parse(content, &list, capture_warning, NULL);

	CHECK(list.count == 20);
	struct hkd_binding *b1 = find(&list, "super+1");
	struct hkd_binding *b2 = find(&list, "super+0");
	struct hkd_binding *b3 = find(&list, "super+shift+0");
	CHECK(b1 != NULL && strcmp(b1->command, "shalec desktop -f '^1'") == 0);
	CHECK(b2 != NULL && strcmp(b2->command, "shalec desktop -f '^10'") == 0);
	CHECK(b3 != NULL && strcmp(b3->command, "shalec desktop -d '^10'") == 0);

	hkd_list_free(&list);
}

static void test_mismatched_group_count_errors(void) {
	const char *content =
		"super + {1-3}\n"
		"    shalec node -f next\n";
	struct hkd_binding_list list;
	hkd_list_init(&list);
	warning_count = 0;
	hkd_parse(content, &list, capture_warning, NULL);

	CHECK(list.count == 0);
	CHECK(warning_count == 1);

	hkd_list_free(&list);
}

static void test_mismatched_alternative_count_errors(void) {
	const char *content =
		"super + {1,2}\n"
		"    shalec desktop -f {1,2,3}\n";
	struct hkd_binding_list list;
	hkd_list_init(&list);
	warning_count = 0;
	hkd_parse(content, &list, capture_warning, NULL);

	CHECK(list.count == 0);
	CHECK(warning_count == 1);

	hkd_list_free(&list);
}

static void test_locked_and_replay_pass_through(void) {
	const char *content =
		"super + r : {h,j}\n"
		"    shalec node {-z left -20 0,-z right 20 0}\n"
		"\n"
		"~super + space\n"
		"    shalec node -t floating\n";
	struct hkd_binding_list list;
	hkd_list_init(&list);
	hkd_parse(content, &list, capture_warning, NULL);

	CHECK(list.count == 3);
	CHECK(find(&list, "super+r:h") != NULL);
	CHECK(find(&list, "super+r:j") != NULL);
	CHECK(find(&list, "~super+space") != NULL);

	hkd_list_free(&list);
}

int main(void) {
	test_comments_and_blank_lines();
	test_multiline_command();
	test_hotkey_without_command_warns();
	test_numeric_range_expansion();
	test_alpha_range_expansion();
	test_underscore_empty_alternative();
	test_pairwise_multi_group();
	test_mixed_range_and_literal_segment();
	test_mismatched_group_count_errors();
	test_mismatched_alternative_count_errors();
	test_locked_and_replay_pass_through();

	if (failures > 0) {
		fprintf(stderr, "%d failure(s)\n", failures);
		return 1;
	}
	printf("test_expand: all tests passed\n");
	return 0;
}
