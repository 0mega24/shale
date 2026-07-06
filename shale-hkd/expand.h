#ifndef HKD_EXPAND_H
#define HKD_EXPAND_H

#include <stdbool.h>
#include <stddef.h>

struct hkd_binding {
	char combo[256];
	char command[2048];
};

struct hkd_binding_list {
	struct hkd_binding *items;
	int count;
	int cap;
};

void hkd_list_init(struct hkd_binding_list *list);
void hkd_list_free(struct hkd_binding_list *list);

/* A malformed block is reported via `warn` (if non-NULL) and skipped, not fatal. */
void hkd_parse(const char *content, struct hkd_binding_list *out,
	void (*warn)(const char *msg, void *ud), void *ud);

#endif /* HKD_EXPAND_H */
