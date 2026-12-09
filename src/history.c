// SPDX-License-Identifier: BSD-2-Clause
#include <stdlib.h>

#include "shale.h"

static struct shale_history *history_head;
static struct shale_history *history_tail;

void shale_history_add(struct shale_node *n) {
	if (n == NULL) {
		return;
	}
	shale_history_remove(n);

	struct shale_history *h = shale_xcalloc(1, sizeof(*h));
	h->node = n;
	h->next = history_head;
	h->prev = NULL;
	if (history_head != NULL) {
		history_head->prev = h;
	}
	history_head = h;
	if (history_tail == NULL) {
		history_tail = h;
	}
}

void shale_history_remove(struct shale_node *n) {
	if (n == NULL) {
		return;
	}
	for (struct shale_history *h = history_head; h != NULL; h = h->next) {
		if (h->node != n) {
			continue;
		}
		if (h->prev != NULL) {
			h->prev->next = h->next;
		} else {
			history_head = h->next;
		}
		if (h->next != NULL) {
			h->next->prev = h->prev;
		} else {
			history_tail = h->prev;
		}
		free(h);
		return;
	}
}

struct shale_node *shale_history_last_node(struct shale_node *exclude) {
	for (struct shale_history *h = history_head; h != NULL; h = h->next) {
		if (h->node != exclude) {
			return h->node;
		}
	}
	return NULL;
}

void shale_history_for_each(void (*fn)(struct shale_node *n, void *data), void *data) {
	if (fn == NULL) {
		return;
	}
	for (struct shale_history *h = history_head; h != NULL; h = h->next) {
		fn(h->node, data);
	}
}
